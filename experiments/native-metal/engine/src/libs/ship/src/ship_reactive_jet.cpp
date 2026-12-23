#ifdef STORM_METAL_SHIP_HULL_DAMAGE
#include "seabed_collision.hpp"
#endif
#include "ship.h"
#include "ocean_floor.hpp"
#include "ship_physics_core.hpp"
#include "ship_contact_material.hpp"
#include "ship_reactive_collision.hpp"
#include "collision_triangles.hpp"
#include "core.h"
#include "controls.h"
#include "logging.hpp"
#include "math_inlines.h"
#include "shared/sea_ai/script_defines.h"
#include <bit>
#include <string>
#include <unordered_set>

namespace
{
using Parts = std::vector<std::vector<roundhouse::ReactivePoint>>;
Parts HullParts(const HULL_CONTACT_MATERIAL &material)
{
    using namespace storm::ship::contact;
    Parts result;
    if (!material.prepared) return result;
    const auto &snapshot = *material.prepared;
    const auto append = [&](const MaterialPiece &piece) {
        if (!materialSupportRetained(snapshot, piece.supportCell)) return;
        auto vertices = roundhouse::ReactivePrismVertices(piece);
        if (vertices.size() >= 6) result.push_back(std::move(vertices));
    };
    std::unordered_set<uint32_t> replacements;
    for (const auto &piece : materialRoot(snapshot).pieces)
    {
        if (const auto *changed = materialReplacement(snapshot, piece.source))
        {
            if (replacements.insert(piece.source).second) for (const auto &p : *changed) append(p);
        }
        else append(piece);
    }
    return result;
}

Parts CollisionParts(MODEL *model, uint64_t owner, const HULL_CONTACT_MATERIAL &material)
{
    auto *root = model ? model->GetNode(0) : nullptr;
    if (!root || !root->geo) return {};
    storm::ship::material::convex::ContactSnapshot snapshot;
    std::shared_ptr<const storm::ship::contact::MaterialSnapshot> prepared;
    if (!root->geo->GetHullContactSnapshot(owner, snapshot, prepared) ||
        prepared != material.prepared || snapshot.revision != material.revision) return {};
    const auto &m = root->loc_mtx;
    return roundhouse::ReactiveCollisionParts(snapshot, {m.Vx().x,m.Vx().y,m.Vx().z,
        m.Vy().x,m.Vy().y,m.Vy().z,m.Vz().x,m.Vz().y,m.Vz().z,m.Pos().x,m.Pos().y,m.Pos().z});
}

Parts SplitOuterHull(const Parts &physical)
{
    constexpr size_t slices = 12;
    double lo = INFINITY, hi = -INFINITY;
    for (const auto &part : physical) for (const auto &v : part) { lo = std::min(lo, v.z); hi = std::max(hi, v.z); }
    if (!(hi > lo)) return {};
    Parts groups[slices];
    for (const auto &part : physical) {
        if (part.empty()) continue;
        double center = 0.; for (const auto &v : part) center += v.z;
        center /= part.size();
        const size_t i = std::min(slices - 1, size_t(std::max(0., (center-lo)/(hi-lo))*slices));
        groups[i].push_back(part);
    }
    Parts result;
    for (const auto &group : groups) if (!group.empty()) {
        auto hull = roundhouse::ReactiveOuterHull(group);
        if (hull.empty()) return {};
        result.insert(result.end(), hull.begin(), hull.end());
    }
    return result;
}

#ifdef STORM_METAL_SHIP_HULL_DAMAGE
struct RetainedHullCapture
{
    CMatrix local;
    std::vector<roundhouse::ReactivePoint> vertices;
    bool valid = true;
};
thread_local RetainedHullCapture *retainedHullCapture = nullptr;

bool CollectRetainedHull(const GEOS::VERTEX *vertices, int32_t count)
{
    auto &capture = *retainedHullCapture;
    for (int32_t i = 0; i < count; ++i)
    {
        const auto p = capture.local * CVECTOR(vertices[i].x, vertices[i].y, vertices[i].z);
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
        {
            capture.valid = false;
            return false;
        }
        capture.vertices.push_back({p.x, p.y, p.z});
    }
    return true;
}

Parts PublishedRetainedHull(NODE &root)
{
    GEOS::INFO info{};
    root.geo->GetInfo(info);
    if (!(info.radius > 0.f) || !std::isfinite(info.radius)) return {};
    RetainedHullCapture capture{root.loc_mtx};
    struct RestoreCapture
    {
        RetainedHullCapture *previous;
        ~RestoreCapture() { retainedHullCapture = previous; }
    } restore{retainedHullCapture};
    retainedHullCapture = &capture;
    root.geo->Clip(nullptr, 0, info.boxcenter, info.radius + .01f, CollectRetainedHull);
    if (!capture.valid || capture.vertices.empty()) return {};
    Parts surface;
    surface.push_back(std::move(capture.vertices));
    // A conservative envelope of the *published retained collision*, not GM
    // bounds or pristine hull. Jolt still requires a valid positive-volume
    // collider. Damage still belongs to the authoritative material owner.
    return roundhouse::ReactiveOuterHull(surface);
}
#endif

CVECTOR Angles(const CMatrix &m)
{
    const float pitch = std::asin(std::clamp(-m.m[2][1], -1.f, 1.f));
    if (std::abs(std::cos(pitch)) > .0001f)
        return CVECTOR(pitch, std::atan2(m.m[2][0], m.m[2][2]), std::atan2(m.m[0][1], m.m[1][1]));
    return CVECTOR(pitch, std::atan2(-m.m[0][2], m.m[0][0]), 0.f);
}

// The deck camera is the walking view: WASD walks, Shift runs (ChrRun) and Q/E
// belong to the character. Phonk flight must not read those keys there, or
// running on deck launched the ship and walking steered the sub.
bool DeckWalkActive()
{
    auto *cameras = core.GetEntityPointer(core.GetEntityId("SEA_CAMERAS"));
    auto *attributes = cameras ? cameras->AttributesPointer : nullptr;
    auto *camera = attributes ? attributes->GetAttributeClass("Camera") : nullptr;
    return camera && camera->GetValue() == "SeaDeckCamera";
}

bool MissileViewControlled()
{
    auto *sea = core.GetEntityPointer(core.GetEntityId("sea"));
    auto *attributes = sea ? sea->AttributesPointer : nullptr;
    auto *control = attributes ? attributes->FindAClass(attributes, "Phonk.MissileView.Control") : nullptr;
    return control && control->GetAttributeAsDword("active", 0);
}

bool Held(const char *name)
{
    if (DeckWalkActive())
    {
        // Only bound controls act on deck, with no raw-key fallback. The deck
        // group binds steering to the arrows as Ship_*1 (DeckWalk_DefaultShipKeys).
        std::string control = name;
        if (control.starts_with("Ship_"))
        {
            if (MissileViewControlled()) return false;
            if (!control.ends_with('1')) control += '1';
        }
        else if (control != "Phonk_Submarine") return false;
        CONTROL_STATE state{};
        if (!core.Controls) return false;
        core.Controls->GetControlState(control.c_str(), state);
        return state.state == CST_ACTIVE || state.state == CST_ACTIVATED;
    }
    if (std::strncmp(name, "Ship_", 5) == 0 || std::strcmp(name, "ILeftShift") == 0 ||
        std::strcmp(name, "IRightShift") == 0) {
        if (MissileViewControlled()) return false;
    }
    CONTROL_STATE state{};
    if (core.Controls)
    {
        core.Controls->GetControlState(name, state);
        if (state.state == CST_ACTIVE || state.state == CST_ACTIVATED) return true;
        if (std::strcmp(name, "Phonk_Jet") == 0)
        {
            return core.Controls->GetAsyncKeyState(0x10) < 0 || core.Controls->GetDebugAsyncKeyState(0x10) < 0;
        }
        if (std::strcmp(name, "Phonk_Submarine") == 0)
        {
            return core.Controls->GetAsyncKeyState(0x11) < 0 || core.Controls->GetDebugAsyncKeyState(0x11) < 0;
        }
        if (std::strcmp(name, "Phonk_BankLeft") == 0 || std::strcmp(name, "Phonk_BankRight") == 0)
        {
            const int key = std::strcmp(name, "Phonk_BankLeft") == 0 ? 'Q' : 'E';
            return core.Controls->GetAsyncKeyState(key) < 0 || core.Controls->GetDebugAsyncKeyState(key) < 0;
        }
        if (std::strcmp(name, "Ship_SailUp") == 0 || std::strcmp(name, "Ship_SailUp1") == 0)
        {
            return core.Controls->GetAsyncKeyState('W') < 0 || core.Controls->GetDebugAsyncKeyState('W') < 0 ||
                   core.Controls->GetAsyncKeyState(0x26) < 0 || core.Controls->GetDebugAsyncKeyState(0x26) < 0;
        }
        if (std::strcmp(name, "Ship_SailDown") == 0 || std::strcmp(name, "Ship_SailDown1") == 0)
        {
            return core.Controls->GetAsyncKeyState('S') < 0 || core.Controls->GetDebugAsyncKeyState('S') < 0 ||
                   core.Controls->GetAsyncKeyState(0x28) < 0 || core.Controls->GetDebugAsyncKeyState(0x28) < 0;
        }
        if (std::strcmp(name, "Ship_TurnLeft") == 0)
        {
            return core.Controls->GetAsyncKeyState('A') < 0 || core.Controls->GetDebugAsyncKeyState('A') < 0 ||
                   core.Controls->GetAsyncKeyState(0x25) < 0 || core.Controls->GetDebugAsyncKeyState(0x25) < 0;
        }
        if (std::strcmp(name, "Ship_TurnRight") == 0)
        {
            return core.Controls->GetAsyncKeyState('D') < 0 || core.Controls->GetDebugAsyncKeyState('D') < 0 ||
                   core.Controls->GetAsyncKeyState(0x27) < 0 || core.Controls->GetDebugAsyncKeyState(0x27) < 0;
        }
    }
    return false;
}

CVECTOR WorldSpeed(const SHIP_STATE &state)
{
    const float c = std::cos(state.vAng.y), s = std::sin(state.vAng.y);
    return CVECTOR(KNOTS2METERS(state.vSpeed.x * c + state.vSpeed.z * s), state.vSpeed.y,
                   KNOTS2METERS(state.vSpeed.z * c - state.vSpeed.x * s));
}

uint64_t HashWord(uint64_t hash, uint64_t word) { return (hash ^ word) * 1099511628211ULL; }
#ifdef STORM_METAL_SHIP_HULL_DAMAGE
// PublishedRetainedHull clips only root.geo through root.loc_mtx. A moving
// child such as a mast must not invalidate/re-cook that unchanged Jolt hull.
uint64_t PublishedRetainedHullStamp(const NODE &root)
{
    uint64_t hash = HashWord(1469598103934665603ULL, reinterpret_cast<uintptr_t>(root.geo));
    hash = HashWord(hash, root.geo->GeometryGeneration());
    hash = HashWord(hash, root.geo->CollisionRevision());
    hash = HashWord(hash, root.geo->HullMaterialRevision());
    for (float v : root.loc_mtx.matrix) hash = HashWord(hash, std::bit_cast<uint32_t>(v));
    return hash | 1;
}

uint64_t SeabedFlagsStamp(uint64_t hash, NODE *node)
{
    if(!node)return hash;
    if(node->geo){GEOS::INFO info{};node->geo->GetInfo(info);for(int n=0;n<info.nobjects;n++){GEOS::OBJECT object{};node->geo->GetObj(n,object);hash=HashWord(hash,unsigned(object.flags&(GEOS::VISIBLE|GEOS::COLLISION_ENABLE)));}}
    for(auto*child:node->next)hash=SeabedFlagsStamp(hash,child);
    return hash;
}
#endif
uint64_t SurfaceStamp(uint64_t hash, NODE *node)
{
    if (!node) return hash;
    hash = HashWord(hash, unsigned(node->flags & (NODE::CLIP_ENABLE | NODE::CLIP_ENABLE_TREE)));
    if (node->geo)
    {
        hash = HashWord(hash, reinterpret_cast<uintptr_t>(node->geo));
        hash = HashWord(hash, node->geo->GeometryGeneration());
        hash = HashWord(hash, node->geo->CollisionRevision());
    }
    for (float v : node->loc_mtx.matrix) hash = HashWord(hash, std::bit_cast<uint32_t>(v));
    for (auto *child : node->next) hash = SurfaceStamp(hash, child);
    return hash;
}
}

const char *SHIP::PreparePhonkJetWorld()
{
    // Fixed installed engine rating at the hull's authored full-load design
    // displacement. Taking cargo aboard changes acceleration, not this force.
    phonkJet.installedThrust = (State.fWeight+std::max(0,SP.iCapacity))*50.f*9.81f*1.6f;
    if (!phonkJet.world) phonkJet.world = std::make_shared<roundhouse::ReactiveWorld>();
    HULL_CONTACT_MATERIAL material;
    bool hasFineMaterial = GetHullContactMaterial(material) && material.prepared;
    if (!hasFineMaterial)
    {
        EnsureHullMaterial();
        hasFineMaterial = GetHullContactMaterial(material) && material.prepared;
    }
    if (hasFineMaterial)
    {
        if (phonkJet.hull.material != material.prepared || phonkJet.hull.revision != material.revision)
        {
            const auto physical = HullParts(material);
            const auto collision = SplitOuterHull(physical);
            if ((collision.empty() || !phonkJet.world->SetHull(physical, collision)) &&
                !phonkJet.world->SetHull(physical, CollisionParts(GetModel(), uint64_t(blots_id), material)))
                return "retained hull collider rejected";
            phonkJet.hull = {material.prepared, material.revision};
            phonkJet.nativeHullStamp = 0;
            phonkJet.hullBottom = 0.f;
            for (const auto &piece : storm::ship::contact::materialRoot(*material.prepared).pieces)
                phonkJet.hullBottom = std::min(phonkJet.hullBottom, float(piece.lowerY));
        }
    }
    else
    {
#ifdef STORM_METAL_SHIP_HULL_DAMAGE
        auto *model = bMounted ? GetModel() : nullptr;
        auto *root = model ? model->GetNode(0) : nullptr;
        if (!root || !root->geo) return "retained hull root missing";
        if (root->geo->HasPendingHullRebuild())
            return "retained hull restore pending";
        // Only require fine HullMaterialReady when section release is enabled;
        // planar-cleave mode publishes its live collision directly on root->geo.
        if (storm_hull_damage::EnableHullSectionRelease && !root->geo->HullMaterialReady())
            return "retained hull restore did not publish";
        const auto nativeStamp = PublishedRetainedHullStamp(*root);
        if (phonkJet.nativeHullStamp != nativeStamp)
        {
            const auto native = PublishedRetainedHull(*root);
            if (native.empty() || !phonkJet.world->SetHull(native))
                return "published retained hull has no valid rigid collider";
            phonkJet.hull = {};
            phonkJet.nativeHullStamp = nativeStamp;
            phonkJet.hullBottom = 0.f;
            for (const auto &part : native) for (const auto &vertex : part)
                phonkJet.hullBottom = std::min(phonkJet.hullBottom, float(vertex.y));
        }
#else
        return "retained hull material unavailable in build";
#endif
    }
    if (State.fWeight <= 0.f && SP.iCapacity <= 0) return "ship has no positive displacement";
    // Draft can change after cargo/flood reconciliation without a material
    // revision. In air, buoyancy is 1.0f so flight never fails preparation.
    const float displaced = phonkJet.world->SubmergedFraction(State.fShipImmersion + SP.fWaterLine);
    phonkJet.buoyancy = (displaced > .0001f) ? (1.f / displaced) : 1.0f;
    const auto surfaces = pIsland ? pIsland->GetWorldSurfaces() : std::vector<ISLAND_BASE::WorldSurface>{};
#ifdef STORM_METAL_SHIP_HULL_DAMAGE
    const auto seabeds = pIsland ? pIsland->GetSeabedModels() : std::vector<entid_t>{};
#endif
    uint64_t stamp = 1469598103934665603ULL;
    for (const auto &surface : surfaces)
    {
        auto *model = dynamic_cast<MODEL *>(core.GetEntityPointer(surface.model));
        stamp = HashWord(stamp, uint64_t(surface.model));
#ifdef STORM_METAL_SHIP_HULL_DAMAGE
        const bool isBed=std::find(seabeds.begin(),seabeds.end(),surface.model)!=seabeds.end();
        const auto &physicalMatrix=(isBed&&model)?model->mtx:surface.authored;
#else
        const auto &physicalMatrix=surface.authored;
#endif
        for (float v : physicalMatrix.matrix) stamp = HashWord(stamp, std::bit_cast<uint32_t>(v));
        stamp = SurfaceStamp(stamp, model ? model->GetNode(0) : nullptr);
#ifdef STORM_METAL_SHIP_HULL_DAMAGE
        if(isBed&&model)stamp=SeabedFlagsStamp(stamp,model->GetNode(0));
#endif
    }
    const auto position = GetPos();
    const float bodyRadius = .5f * std::sqrt(~State.vBoxSize);
    const float margin = bodyRadius + std::sqrt(~WorldSpeed(State)) * .25f + 32.f;
    const uint64_t terrainVersionStamp = HashWord(stamp, storm_metal::oceanCoastState().version);
    if (terrainVersionStamp != phonkJet.terrainStamp ||
        std::sqrt(~(position - phonkJet.terrainCenter)) + margin > phonkJet.terrainRadius)
    {
        const float radius = std::max(600.f, margin * 2.f);
        std::vector<CVECTOR> triangles;
        storm::physics::TriangleSink sink(triangles);
        for (const auto &surface : surfaces)
        {
            auto *model = dynamic_cast<MODEL *>(core.GetEntityPointer(surface.model));
            if (!model) continue;
            struct Restore { MODEL &model; CMatrix matrix; ~Restore() { model.mtx = matrix; model.Update(); } } restore{*model, model->mtx};
#ifdef STORM_METAL_SHIP_HULL_DAMAGE
            const bool isBed=std::find(seabeds.begin(),seabeds.end(),surface.model)!=seabeds.end();
            if(!isBed) model->mtx = surface.authored;
            model->Update();
            if(!isBed||!seabed_collision::clip(surface.model,position,radius,storm::physics::TriangleSink::Add))
                model->Clip(nullptr, 0, position, radius, storm::physics::TriangleSink::Add);
#else
            model->mtx = surface.authored;
            model->Update();
            model->Clip(nullptr, 0, position, radius, storm::physics::TriangleSink::Add);
#endif
        }
        storm_metal::appendOceanFloorTriangles(triangles, position.x, position.z, radius, 24.f);
        if (!phonkJet.world->SetStaticTriangles(triangles)) return "terrain collider rejected";
        phonkJet.terrainStamp = terrainVersionStamp;
        phonkJet.terrainCenter = position;
        phonkJet.terrainRadius = radius;
    }
    return nullptr;
}

bool SHIP::PhonkSubmarineActive()
{
    if (!pSea || !pSea->AttributesPointer || isDead()) return false;
    auto *character = GetACharacter();
    if (!character || character->GetAttributeAsDword("MainCharacter", 0) == 0) return false;
    auto *phonk = pSea->AttributesPointer->FindAClass(pSea->AttributesPointer, "Phonk");
    if (!phonk || phonk->GetAttributeAsDword("Active", 0) == 0) return false;
    return phonk->GetAttributeAsDword("Submarine", 0) != 0;
}

void SHIP::SetPhonkSubmarine(bool active)
{
    phonkJet.submarine = active;
    if (pSea && pSea->AttributesPointer)
    {
        if (auto *phonk = pSea->AttributesPointer->VerifyAttributeClass("Phonk"))
            phonk->SetAttributeUseDword("Submarine", active ? 1u : 0u);
    }
    if (auto *character = GetACharacter())
    {
        if (auto *sp = character->FindAClass(character, "SeaPhonk"))
            sp->SetAttributeUseDword("Submarine", active ? 1u : 0u);
    }
}

bool SHIP::AdvancePhonkJet(uint32_t milliseconds, bool prediction)
{
    // An already active contact prediction projects current motion regardless
    // of thrust. Do not walk controls, masts or character state to answer it.
    const bool sampleKeys = !prediction || !phonkJet.active;
    const bool allowMotion = sampleKeys && PhonkMotionAllowed();
    const bool held = sampleKeys && (allowMotion || phonkJet.active || phonkJet.landing.waitForRelease) &&
        Held("Phonk_Jet");
    const bool subKeyHeld = sampleKeys && allowMotion && Held("Phonk_Submarine");
    bool submarineActive = PhonkSubmarineActive();
    if (!prediction)
    {
        phonkJet.landing.observeKey(held);
        const bool subEdge = subKeyHeld && !phonkJet.submarineLatch;
        phonkJet.submarineLatch = subKeyHeld;
        if (subEdge && allowMotion && pSea)
        {
            submarineActive = !submarineActive;
            phonkJet.landing.forceRelease();
            SetPhonkSubmarine(submarineActive);
            if (auto *logEntity = pSea->AttributesPointer)
                core.Event("SeaPhonk_LogSubmarine", "l", submarineActive ? 1 : 0);
        }
        else if (!PhonkActive() && submarineActive)
        {
            submarineActive = false;
            SetPhonkSubmarine(false);
        }
    }
    const bool thrust = allowMotion && phonkJet.landing.powered(held);
    if (!prediction && thrust)
    {
        phonkJet.landing.forceRelease();
        if (submarineActive)
        {
            // Shift launches directly into rocket flight out of submarine mode.
            submarineActive = false;
            SetPhonkSubmarine(false);
        }
    }
    phonkJet.submarine = submarineActive;
    if (!phonkJet.active && !thrust && !submarineActive)
    {
        if (!prediction) phonkJet.preparationReported = false;
        return false;
    }
    if (prediction && !phonkJet.active && phonkJet.preparationReported)
        return false; // the last takeoff attempt stayed with native sailing
    CVECTOR initialAngles = State.vAng, releaseRates(0.f);
    if (!phonkJet.active && !bGroundSupported && !bLandContact)
    {
        // Fold the published wave tilt into the new owner exactly once.
        // Flood and wind still apply after Move, so do not copy those twice.
        initialAngles.x += tsunamiMotion.pitch;
        initialAngles.z += tsunamiMotion.roll;
        releaseRates.x = sailingWaveRate.x + tsunamiMotion.pitchSpeed;
        releaseRates.z = sailingWaveRate.z + tsunamiMotion.rollSpeed;
    }
    if (prediction)
    {
        // Lightweight kinematic prediction: prevents recursive Jolt CCD execution in TouchIsland (0 FPS lag fix)
        const float dt = DELTA_TIME(milliseconds);
        auto velocity = WorldSpeed(State);
        if (!phonkJet.active && phonkDrift.initialized)
        {
            velocity.x = KNOTS2METERS(phonkDrift.worldX);
            velocity.z = KNOTS2METERS(phonkDrift.worldZ);
        }
        State.vPos += velocity * dt;
        State.vAng = initialAngles + (State.vRotate + releaseRates) * dt;
        return true;
    }
    if (!pSea || bSetFixed || !milliseconds) return phonkJet.active;
    const auto adoptNativeWreckPose = [&] {
        // Retain the last published pose, including intentional capsize heel.
        vOldPos = State.vPos;
        vCurDeadDir = CVECTOR(0.f, 0.f, waveCapsizeWreck ? State.vAng.z : 0.f);
        State.vAng.z -= vCurDeadDir.z;
        vOldAng = State.vAng;
        waveCapsizeWreck = false;
    };
    const auto releaseRigidFlight = [&] {
        State.vRotate.x = State.vRotate.z = 0.f;
        phonkYawLanding = .5f;
        phonkJet.active = phonkJet.wet = phonkJet.preparationReported = false;
        if (phonkJet.submarine) SetPhonkSubmarine(false);
        phonkJet.landing.complete(held);
        phonkJet.forces.clear();
        phonkJet.neighbors.clear();
        if (phonkJet.world) phonkJet.world->ClearNeighbors();
    };
    const auto holdFlight = [&](const char *reason, uint32_t bits = 0) {
        if (!phonkJet.preparationReported)
        {
            try
            {
                const auto log = storm::logging::getOrCreateLogger("phonk-flight");
                log->warn("ship={} phase={} reason={} solver_bits={}", uint64_t(GetId()),
                    phonkJet.active ? "flight" : "takeoff", reason, bits);
                log->flush();
            }
            catch (...) {} // Diagnostic availability cannot decide motion.
        }
        if (phonkJet.active && isDead())
        {
            // A dead hull will never resume powered flight. If the rigid
            // owner cannot step it, do not leave the native sink gated off.
            adoptNativeWreckPose();
            releaseRigidFlight();
            return false;
        }
        phonkJet.preparationReported = true;
        phonkJet.forces.clear();
        if (phonkJet.active)
        {
            // No solver result: do not age a water-contact timer based on
            // the stale pose. Keep the in-flight collision owner and retry.
            waveSupport = WaveSupport::None;
            phonkJet.landing.interrupt();
        }
        return phonkJet.active;
    };
    if (const char *reason = PreparePhonkJetWorld())
    {
        // No rigid step, no takeoff: keep sailing rather than pinning the
        // ship at its current pose while a save's geometry is prepared.
        return holdFlight(reason);
    }
    const float seconds = DELTA_TIME(milliseconds);
    const float draft = State.fShipImmersion + SP.fWaterLine;
    roundhouse::ReactiveBody body;
    body.pose = CMatrix(initialAngles, State.vPos + CVECTOR(fXOffset, -draft, fZOffset));
    body.velocity = WorldSpeed(State);
    body.angularVelocity = State.vRotate;
    body.mass = float(GetHullContactMass() * 50.);
    if (!phonkJet.active)
    {
        // CMatrix rotates rz * rx * ry. Pitch is about the yawed right
        // axis; roll is about the pitched keel. The rigid body expects world rates.
        const CVECTOR pitchAxis(std::cos(initialAngles.y), 0.f, -std::sin(initialAngles.y));
        body.angularVelocity += pitchAxis * releaseRates.x + body.pose.Vz() * releaseRates.z;
        if (phonkDrift.initialized)
        {
            body.velocity.x = KNOTS2METERS(phonkDrift.worldX);
            body.velocity.z = KNOTS2METERS(phonkDrift.worldZ);
        }
        body.velocity.y += phonkFlight.velocity;
    }
    auto impulseState = State;
    float angularImpulse = 0.f, linearImpulse = 0.f;
    GatherStrengthImpulses(impulseState.vSpeed, impulseState.vRotate, angularImpulse, linearImpulse, false);
    body.velocity += WorldSpeed(impulseState)-WorldSpeed(State);
    body.angularVelocity += impulseState.vRotate-State.vRotate;
    // Native queued impulses are sampled transactionally before the physical
    // world advances the flight body.
    const float cInput = std::cos(State.vAng.y), sInput = std::sin(State.vAng.y);
    const CVECTOR sailingSpeed(METERS2KNOTS(body.velocity.x*cInput-body.velocity.z*sInput), body.velocity.y,
                               METERS2KNOTS(body.velocity.x*sInput+body.velocity.z*cInput));
    roundhouse::ReactiveFluid fluid;
    CVECTOR surfaceAngle;
    const auto savedPoints = ShipPoints;
    // Reuse the ordinary sea owner's 36-point hull footprint. A zero-time
    // query cannot move the body; prediction also restores its derived cache.
    ShipRocking(0.f, &fluid.height, &surfaceAngle);
    if (prediction) ShipPoints = savedPoints;
    fluid.normal = CMatrix(surfaceAngle, CVECTOR(0.f)).Vy();
    fluid.buoyancy = phonkJet.buoyancy;
    const auto tide = pSea->GetTsunamiSample(body.pose.Pos().x, body.pose.Pos().z);
    // The front travels opposite its stored direction (launchDistance - speed*age).
    // body.velocity dot normal already removes motion across the slope.
    const float surfaceRise = (tide.slopeX * tide.directionX + tide.slopeZ * tide.directionZ) * tide.speed;
    roundhouse::ReactiveDrive drive;
    drive.nativeHorizontal = !submarineActive;
    drive.referenceSubmerged = 1.f / fluid.buoyancy;
    drive.recoverWaterAttitude = !thrust && !submarineActive && !isDead();
    drive.submarine = submarineActive && !thrust;
    CVECTOR targetSpeed(0.f), targetRotate(0.f), driveSpeed(0.f), response = sailingSpeed, rotation(0.f);
    CalculateNewSpeedVector(&targetSpeed, &targetRotate, false);
    SailingInertia(1.f, targetSpeed, targetRotate, driveSpeed, rotation);
    rotation = CVECTOR(0.f);
    SailingInertia(1.f, targetSpeed, targetRotate, response, rotation);
    const auto toWorld = [&](const CVECTOR &local) {
        const float c = std::cos(State.vAng.y), s = std::sin(State.vAng.y);
        return CVECTOR(KNOTS2METERS(local.x*c+local.z*s), 0.f,
                       KNOTS2METERS(local.z*c-local.x*s));
    };
    drive.airForce = body.mass * toWorld(driveSpeed);
    drive.waterForce = body.mass * toWorld(response-sailingSpeed-driveSpeed);
    const bool playerInput = allowMotion;
    const bool gas = playerInput && (Held("Ship_SailUp") || Held("Ship_SailUp1"));
    const bool brake = playerInput && (Held("Ship_SailDown") || Held("Ship_SailDown1"));
    const bool airBoost = false; // Shift now triggers Phonk_Jet flight rather than air super-boost
    if (playerInput && submarineActive && !thrust)
    {
        const bool inWater = phonkJet.wet || State.vPos.y < fluid.height + 0.8f;
        const bool climbKey = Held("Phonk_BankRight");
        const bool diveKey = Held("Phonk_BankLeft");
        const bool turnLeft = Held("Ship_TurnLeft");
        const bool turnRight = Held("Ship_TurnRight");
        CVECTOR camDir = body.pose.Vz();
        if (pRS)
        {
            CMatrix viewMtx;
            pRS->GetTransform(storm_render::TransformView, viewMtx);
            viewMtx.Transposition();
            if ((~viewMtx.Vz()) > 1.e-4f) camDir = !viewMtx.Vz();
        }
        const float input = float(gas) - float(brake);
        const float vTrim = float(climbKey) - float(diveKey);
        if (inWater)
        {
            const bool atSurface = State.vPos.y >= fluid.height - .4f;
            const float depthMargin = fluid.height - 0.5f - State.vPos.y;
            const float climbTaper = std::clamp(depthMargin / 3.0f, 0.f, 1.f);
            CVECTOR forward = body.pose.Vz();
            if ((atSurface || climbTaper < .2f) && forward.y > 0.f)
            {
                forward.y *= climbTaper;
                const float hLen = std::sqrt(forward.x * forward.x + forward.y * forward.y + forward.z * forward.z);
                if (hLen > 1.e-4f) { forward.x /= hLen; forward.y /= hLen; forward.z /= hLen; }
            }
            const float fwdSpeed = body.velocity | forward;
            const float targetFwd = input > 0.f ? 46.f : (input < 0.f ? -18.f : 0.f);
            const float fwdAccel = input != 0.f ? std::clamp((targetFwd - fwdSpeed) * 3.4f, -34.f, 52.f) : -fwdSpeed * 1.4f;
            CVECTOR subForce = forward * (body.mass * fwdAccel);
            const float autoDiveDepth = fluid.height - std::clamp(draft * 2.6f, 12.f, 16.f);
            if (climbKey || diveKey)
            {
                float targetVy = vTrim > 0.f ? vTrim * 18.f * climbTaper : vTrim * 18.f;
                if (atSurface && targetVy >= 0.f)
                    targetVy = std::min(0.f, (fluid.height - 0.5f - State.vPos.y) * 2.5f);
                subForce.y += body.mass * std::clamp((targetVy - body.velocity.y) * 4.0f, -24.f, 24.f);
            }
            else if (!(gas && camDir.y > .15f) && State.vPos.y > autoDiveDepth)
            {
                // Critically-damped descent to cruise depth right beneath the surface.
                const float targetVy = std::clamp((autoDiveDepth - State.vPos.y) * 1.4f, -7.5f, 0.f);
                subForce.y += body.mass * std::clamp((targetVy - body.velocity.y) * 4.5f, -14.f, 14.f);
            }
            else if (!gas)
            {
                // Hover hold at current submerged depth when controls are neutral.
                subForce.y -= body.mass * std::clamp(body.velocity.y * 5.0f, -20.f, 20.f);
            }
            // Strict water-surface ceiling in submarine mode (Shift takes off into flight).
            if (State.vPos.y > fluid.height - .5f)
            {
                const float excessY = State.vPos.y - (fluid.height - .5f);
                subForce.y -= body.mass * std::clamp(excessY * 12.f + std::max(0.f, body.velocity.y) * 4.f, 0.f, 32.f);
            }
            // Seabed shelf cushion so submarine glides over ridges without catching Jolt terrain triangles.
            const float seabedY = storm_metal::oceanFloorHeight(State.vPos.x, State.vPos.z) + std::clamp(draft * 0.85f, 3.0f, 6.5f);
            const float floorDepth = std::max(seabedY, fluid.height - 160.f);
            if (State.vPos.y < floorDepth)
            {
                const float depthBelow = floorDepth - State.vPos.y;
                subForce.y += body.mass * std::clamp(depthBelow * 12.f - std::min(0.f, body.velocity.y) * 5.f, 0.f, 48.f);
            }
            drive.airForce = subForce;
            drive.waterForce = CVECTOR(0.f);

            float yawTarget = 0.f;
            if (turnLeft || turnRight)
                yawTarget = (turnRight ? 1.55f : 0.f) - (turnLeft ? 1.55f : 0.f);
            else if (gas)
            {
                const float camYaw = std::atan2(camDir.x, camDir.z);
                const float yawErr = std::remainder(camYaw - State.vAng.y, 6.28318530718f);
                yawTarget = std::clamp(yawErr * 2.4f, -1.35f, 1.35f);
            }
            float desiredPitch = 0.f;
            if (gas || climbKey || diveKey)
            {
                float camPitch = -std::asin(std::clamp(camDir.y, -.78f, .78f));
                if (camPitch < 0.f) camPitch *= climbTaper;
                const float manualPitch = (float(diveKey) - float(climbKey) * climbTaper) * .55f;
                desiredPitch = gas ? std::clamp(camPitch + manualPitch * .5f, -.82f, .82f) :
                                     std::clamp(manualPitch, -.75f, .75f);
                if (atSurface) desiredPitch = std::max(desiredPitch, 0.f);
            }
            const float desiredRoll = -std::clamp(yawTarget, -1.5f, 1.5f) * .22f;
            const float pitchErr = std::remainder(desiredPitch - State.vAng.x, 6.28318530718f);
            const float rollErr = std::remainder(desiredRoll - State.vAng.z, 6.28318530718f);
            const float pitchTarget = std::clamp(pitchErr * 3.2f, -1.4f, 1.4f);
            const float rollTarget = std::clamp(rollErr * 3.4f, -1.8f, 1.8f);
            const auto dot = [](const CVECTOR &a, const CVECTOR &b) { return a.x*b.x+a.y*b.y+a.z*b.z; };
            const CVECTOR omega(dot(body.angularVelocity, body.pose.Vx()),
                                dot(body.angularVelocity, body.pose.Vy()),
                                dot(body.angularVelocity, body.pose.Vz()));
            const float blend = 1.f - std::exp(-5.5f * seconds);
            body.angularVelocity += body.pose.Vx() * ((pitchTarget - omega.x) * blend)
                                 + body.pose.Vy() * ((yawTarget - omega.y) * (1.f - std::exp(-4.0f * seconds)))
                                 + body.pose.Vz() * ((rollTarget - omega.z) * blend);
        }
        else
        {
            // Airborne crest hop while submarine mode is engaged: stay steerable and pull smoothly back underwater.
            const float turnLeft = Held("Ship_TurnLeft");
            const float turnRight = Held("Ship_TurnRight");
            float yawTarget = (turnRight ? 1.45f : 0.f) - (turnLeft ? 1.45f : 0.f);
            const auto dot = [](const CVECTOR &a, const CVECTOR &b) { return a.x*b.x+a.y*b.y+a.z*b.z; };
            const CVECTOR omega(dot(body.angularVelocity, body.pose.Vx()),
                                dot(body.angularVelocity, body.pose.Vy()),
                                dot(body.angularVelocity, body.pose.Vz()));
            const float blend = 1.f - std::exp(-4.5f * seconds);
            body.angularVelocity += body.pose.Vx() * ((0.f - omega.x) * blend)
                                 + body.pose.Vy() * ((yawTarget - omega.y) * blend)
                                 + body.pose.Vz() * ((0.f - omega.z) * blend);
            drive.airForce = CVECTOR(0.f, -body.mass * 9.81f, 0.f);
            drive.waterForce = CVECTOR(0.f);
        }
    }
    else if (playerInput)
    {
        // The water motor remains separate from the airborne controller.
        // Both feed the solver rather than advancing the pose themselves.
        if (thrust || !phonkJet.wet)
        {
            const float sY = std::sin(State.vAng.y), cY = std::cos(State.vAng.y);
            const float input = float(gas || airBoost) - float(brake);
            const float forward = body.velocity.x * sY + body.velocity.z * cY;
            const float requested = (KNOTS2METERS(airBoost ? 320.f : 85.f) * input - forward) * 1.5f;
            const float acceleration = input > 0.f ? std::clamp(requested, 0.f, airBoost ? 20.f : 8.f) :
                input < 0.f ? std::clamp(requested, -8.f, 0.f) : 0.f;
            drive.airForce = body.mass * acceleration * CVECTOR(sY, 0.f, cY);
            drive.waterForce = CVECTOR(0.f);
            if (thrust)
            {
                const float yawTarget = (Held("Ship_TurnRight") ? 1.6f : 0.f) -
                                        (Held("Ship_TurnLeft") ? 1.6f : 0.f);
                // Turn about the rotated hull's up axis, not the horizon.
                // With thrust released, free fall retains its angular rates.
                const auto axis = body.pose.Vy();
                const float yawRate = body.angularVelocity | axis;
                body.angularVelocity += axis * ((yawTarget - yawRate) * (1.f - std::exp(-2.5f * seconds)));
            }
        }
        else
        {
            storm::ship::phonk::Drift motor;
            motor.advance(storm::ship::phonk::motorAcceleration, Strength[STRENGTH_MAIN].vRotate.y,
                State.vAng.y, seconds, sailingSpeed.x, sailingSpeed.z, gas, brake, false, false);
            const CVECTOR acceleration((KNOTS2METERS(motor.worldX)-body.velocity.x)/seconds, 0.f,
                                       (KNOTS2METERS(motor.worldZ)-body.velocity.z)/seconds);
            drive.waterForce = body.mass*acceleration-drive.airForce;
        }
    }
    phonkJet.forces.clear();
    if (thrust)
    {
        // Powered pitch and bank request body rates, not an absolute world
        // attitude. A/D remain independent yaw controls in both power modes.
        const float pitch = (float(gas) - float(brake)) * .65f;
        const float roll = (Held("Phonk_BankLeft") ? .65f : 0.f) - (Held("Phonk_BankRight") ? .65f : 0.f);
        // The existing exhaust renderer reads the actual nozzle force, so
        // the longer plume is tied to applied boost, not a key alone.
        const float force = phonkJet.installedThrust * (airBoost ? 1.6f : 1.f);
        const auto center = phonkJet.world->CenterOfMass();
        const auto dot = [](const CVECTOR &a, const CVECTOR &b) { return a.x*b.x+a.y*b.y+a.z*b.z; };
        const CVECTOR omega(dot(body.angularVelocity, body.pose.Vx()),
                            dot(body.angularVelocity, body.pose.Vy()), dot(body.angularVelocity, body.pose.Vz()));
        // Differential fixed nozzles arrest rotation at the current attitude.
        // Neither the controller nor neutral keys request a level/hover pose.
        const auto torque = phonkJet.world->AngularTorque(
            CVECTOR(4.f*(pitch-omega.x), 0.f, 4.f*(roll-omega.z)), body.mass);
        const float armX = std::max(.01f, State.vBoxSize.x*.3f);
        const float armZ = std::max(.01f, State.vBoxSize.z*.3f);
        const float quarter = force * .25f;
        const float offsetX = (force*center.x+torque.z)/(4.f*armX);
        const float offsetZ = (force*center.z-torque.x)/(4.f*armZ);
        const float span = std::abs(offsetX) + std::abs(offsetZ);
        // Opposite nozzles share a collective budget. Scale the requested
        // differential as a pair instead of clipping the four independently.
        const float scale = span > quarter ? quarter / span : 1.f;
        for (unsigned i = 0; i < 4; ++i)
        {
            const float x = i & 1 ? 1.f : -1.f, z = i & 2 ? 1.f : -1.f;
            const float nozzle = quarter + scale*(x*offsetX + z*offsetZ);
            phonkJet.forces.push_back({CVECTOR(x*armX, phonkJet.hullBottom-.1f, z*armZ),
                CVECTOR(0.f, std::clamp(nozzle, 0.f, 2.f*quarter), 0.f)});
        }
    }
    std::vector<roundhouse::ReactiveNeighbor> neighbors;
    std::vector<SHIP *> ships;
    std::vector<CVECTOR> beforeVelocity, beforeAngular;
    for (auto id : core.GetEntityIds("ship"))
    {
        auto *ship = dynamic_cast<SHIP *>(core.GetEntityPointer(id));
        if (!ship || ship == this || !ship->bMounted || ship->HasRigidFlight()) continue;
        const float range = .5f*(std::sqrt(~State.vBoxSize)+std::sqrt(~ship->State.vBoxSize)) +
            std::sqrt(~body.velocity)*seconds + 8.f;
        if (~(ship->GetPos()-GetPos()) > range*range) continue;
        HULL_CONTACT_MATERIAL material;
        auto &cached = phonkJet.neighbors[id];
        bool admitted = false;
        if (ship->GetHullContactMaterial(material) && material.prepared)
        {
            admitted = cached.material == material.prepared && cached.revision == material.revision;
            if (!admitted && phonkJet.world->SetNeighborHull(uint64_t(id), HullParts(material),
                    CollisionParts(ship->GetModel(), uint64_t(ship->blots_id), material)))
            {
                cached = {material.prepared, material.revision};
                admitted = true;
            }
        }
#ifdef STORM_METAL_SHIP_HULL_DAMAGE
        // Optional fine material is not a prerequisite for ordinary rigid
        // contact. Use the same published retained surface as own-hull restore,
        // never pristine bounds or a collider from a stale revision.
        if (!admitted)
        {
            auto *model = ship->GetModel();
            auto *root = model ? model->GetNode(0) : nullptr;
            if (root && root->geo && !root->geo->HasPendingHullRebuild() &&
                (!storm_hull_damage::EnableHullSectionRelease || root->geo->HullMaterialReady()))
            {
                const auto stamp = PublishedRetainedHullStamp(*root);
                admitted = cached.nativeStamp == stamp;
                if (!admitted)
                {
                    const auto native = PublishedRetainedHull(*root);
                    if (!native.empty() && phonkJet.world->SetNeighborHull(uint64_t(id), native))
                    {
                        cached = {{}, 0, stamp};
                        admitted = true;
                    }
                }
            }
        }
        if (!admitted) continue;
#else
        if (!admitted) continue;
#endif
        roundhouse::ReactiveBody other;
        other.pose = CMatrix(ship->GetAng(), ship->GetPos() - CVECTOR(0.f, ship->State.fShipImmersion+ship->SP.fWaterLine, 0.f));
        other.velocity = WorldSpeed(ship->State);
        other.angularVelocity = CVECTOR(0.f, ship->State.vRotate.y, 0.f);
        other.mass = float(ship->GetHullContactMass()*50.);
        if (!(other.mass > 0.f)) continue;
        neighbors.push_back({uint64_t(id), other});
        ships.push_back(ship); beforeVelocity.push_back(other.velocity); beforeAngular.push_back(other.angularVelocity);
    }
    const bool wasDry = phonkJet.active && !phonkJet.wet;
    const float incomingNormalSpeed = (body.velocity | fluid.normal) - fluid.normal.y * surfaceRise;
    if (!phonkJet.world->Step(body, phonkJet.forces, fluid, seconds, &neighbors, drive))
        return holdFlight("rigid step rejected", phonkJet.world->UpdateError());
    // Only a successful authoritative handoff consumes the outgoing overlay.
    // A speculative or failed rigid step must leave the water pose available.
    if (!phonkJet.active) tsunamiMotion.Reset();
    phonkJet.preparationReported = false;
    phonkJet.active = true;
    const float support = phonkJet.world->WaterSupport();
    phonkJet.wet = support > 0.f;
    sailingWaveRate = CVECTOR(0.f);
    waveSupport = phonkJet.wet ? WaveSupport::Water : WaveSupport::Air;
    waveSurfaceHeight = fluid.height;
    waveEntryRecovery = 0.f;
    State.vAng = Angles(body.pose);
    State.vPos = body.pose.Pos() - CVECTOR(fXOffset, -draft, fZOffset);
    const float c = std::cos(State.vAng.y), s = std::sin(State.vAng.y);
    State.vSpeed = CVECTOR(METERS2KNOTS(body.velocity.x*c-body.velocity.z*s), body.velocity.y,
                           METERS2KNOTS(body.velocity.x*s+body.velocity.z*c));
    State.vRotate = body.angularVelocity;
    if (!prediction)
    {
        // The rigid owner bypasses the old crest-flight splash signal.
        // Publish only a resolved, descending dry-to-wet transition.
        if (wasDry && phonkJet.world->Wet() && incomingNormalSpeed < -1.5f)
            if (const auto foam = core.GetEntityId("seafoam"))
                core.Send_Message(foam, "lfff", MSG_SEAFOAM_HULL_CONTACT_RIPPLE,
                                  body.pose.Pos().x, body.pose.Pos().z, State.vBoxSize.x);
        CVECTOR consumedSpeed(0.f), consumedRotation(0.f);
        angularImpulse = linearImpulse = 0.f;
        GatherStrengthImpulses(consumedSpeed, consumedRotation, angularImpulse, linearImpulse, true);
        const float normalSpeed = (body.velocity | fluid.normal) - fluid.normal.y * surfaceRise;
        const auto tiltSpin = body.angularVelocity - fluid.normal * (body.angularVelocity | fluid.normal);
        const bool settled = !submarineActive && !isDead() && State.vPos.y >= fluid.height - 2.8f &&
            phonkJet.landing.advance(support, incomingNormalSpeed, normalSpeed,
            body.pose.Vy() | fluid.normal, ~tiltSpin, seconds, thrust, held);
        if (thrust && !phonkJet.landing.captured) {
            phonkDrift.worldX = std::sin(State.vAng.y) * State.vSpeed.z;
            phonkDrift.worldZ = std::cos(State.vAng.y) * State.vSpeed.z;
            phonkDrift.lastForward = State.vSpeed.z;
            phonkDrift.initialized = true;
        } else {
            phonkDrift.reset();
        }
        phonkFlight.reset();
        bGroundSupported = bGroundFalling = bLandContact = bShip2Strand = false;
        groundWaterVelocityY = 0.f;
        for (std::size_t i = 0; i < neighbors.size(); ++i)
            ships[i]->ApplyHullContactMotion(neighbors[i].body.velocity-beforeVelocity[i],
                neighbors[i].body.angularVelocity.y-beforeAngular[i].y, ships[i]->GetPos(), ships[i]->GetAng().y, 0);
        if (thrust && !phonkJet.landing.captured) ApplyPhonkJetExhaust(seconds);
        else phonkJet.forces.clear();
        // Let contact on one end/side compress and rotate the rigid hull
        // before handing it back to sailing. First wet contact isn't settled.
        const bool lands = settled || (!thrust && isDead() &&
            (State.vPos.y <= fluid.height + .6f || (phonkJet.wet && body.velocity.y <= 0.f)));
        if (lands)
        {
            if (isDead())
            {
                // Switch the angle's owner, not the rendered pose. Once the
                // wreck contacts the sea, ordinary bobbing must not erase its
                // existing capsize roll.
                adoptNativeWreckPose();
            }
            else
            {
                // Transfer rates back to the native Euler axes. The settled
                // pose is far from their near-vertical singularity.
                const float pitch = State.vAng.x;
                sailingWaveRate.x = (body.angularVelocity | CVECTOR(c, 0.f, -s));
                sailingWaveRate.z = (body.angularVelocity | CVECTOR(s, 0.f, c)) / std::max(.55f, std::cos(pitch));
                State.vRotate.y += std::sin(pitch) * sailingWaveRate.z;
                waveEntryRecovery = storm::ship::physics::waveEntryRecovery;
            }
            releaseRigidFlight();
        }
    }
    return true;
}

void SHIP::ApplyPhonkJetExhaust(float seconds)
{
    const float draft = State.fShipImmersion + SP.fWaterLine;
    CMatrix frame(State.vAng, State.vPos+CVECTOR(fXOffset,-draft,fZOffset));
    const CVECTOR direction = -frame.Vy();
    const auto owner = GetACharacter() ? int32_t(GetACharacter()->GetAttributeAsDword("index", uint32_t(-1))) : -1;
    for (const auto &jet : phonkJet.forces)
    {
        if (!(jet.force.y > 0.f)) continue;
        const CVECTOR from = frame*jet.point, to = from+direction*35.f;
        entid_t receiver = 0;
        float nearest = pIsland ? pIsland->TraceWorldWeapon(from,to,receiver) : 2.f;
        SHIP *hit = nullptr;
        for (auto id : core.GetEntityIds("ship"))
        {
            auto *ship = dynamic_cast<SHIP *>(core.GetEntityPointer(id));
            if (!ship || ship==this || !ship->bMounted || !ship->GetModel()) continue;
            const float t = ship->GetModel()->TraceLaserMaterial(from,to);
            if (t <= 1.f && t < nearest) { nearest=t; hit=ship; }
        }
        if (!hit) continue;
        const auto impulse = direction*(jet.force.y*seconds);
        const float mass = float(hit->GetHullContactMass()*50.);
        if (!(mass>0.f)) continue;
        const auto point = from+(to-from)*nearest;
        HULL_CONTACT_MATERIAL material;
        if (!hit->GetHullContactMaterial(material) || !material.prepared) continue;
        auto &cached = phonkJet.neighbors[hit->GetId()];
        if (cached.material!=material.prepared || cached.revision!=material.revision)
        {
            if (!phonkJet.world->SetNeighborHull(uint64_t(hit->GetId()),HullParts(material),
                CollisionParts(hit->GetModel(), uint64_t(hit->blots_id), material))) continue;
            cached={material.prepared,material.revision};
        }
        roundhouse::ReactiveBody other;
        other.pose=CMatrix(hit->GetAng(),hit->GetPos()-CVECTOR(0.f,hit->State.fShipImmersion+hit->SP.fWaterLine,0.f));
        other.velocity=WorldSpeed(hit->State);other.angularVelocity=CVECTOR(0.f,hit->State.vRotate.y,0.f);other.mass=mass;
        const auto before=other;
        if (phonkJet.world->ImpulseNeighbor(uint64_t(hit->GetId()),other,impulse,point))
            hit->ApplyHullContactMotion(other.velocity-before.velocity,other.angularVelocity.y-before.angularVelocity.y,
                                       hit->GetPos(),hit->GetAng().y,0);
#ifdef STORM_METAL_SHIP_FIRE
        // Exhaust energy: dm = F dt / v, E = 1/2 dm v^2. Fire owns heat
        // transfer, material response and damage; no separate HP script.
        hit->IgniteShipFire(point, .5f*jet.force.y*650.f*seconds, owner, false);
#endif
    }
}
