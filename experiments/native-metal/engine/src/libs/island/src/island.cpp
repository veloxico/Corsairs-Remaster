#include "island.h"
#ifdef STORM_METAL_ISLAND_GEOMETRY_BRIDGE
#include "weather_terrain.hpp"
#endif
#ifdef STORM_METAL_SHIP_HULL_DAMAGE
#include "seabed_collision.hpp"
#endif
#include "ocean_floor.hpp"

#include "core.h"
#include "foam.h"
#include "weather_base.h"
#include "math_inlines.h"
#include "model_distance_blend.h"
#include "shared/messages.h"
#include "shared/sea_camera_medium.hpp"
#include "shared/sea_ai/script_defines.h"
#include "tga.h"
#include <cstdio>
#include <cmath>
#include <cctype>
#include <stdexcept>
#include <algorithm>
#include <typeinfo>
#include <cstdlib>
#include <sys/stat.h>

CREATE_CLASS(ISLAND)
class IslandRegion final : public ISLAND {};
CREATE_CLASS(IslandRegion)

CREATE_CLASS(CoastFoam)

#define TGA_DATA_CHUNK 0xC001F00D

#define HMAP_EMPTY 0
#define HMAP_START 2.0f
#define HMAP_NUMBERS (255.0f - HMAP_START)
#define HMAP_MAXHEIGHT -20.0f

#define SEA_BED_NODE_NAME "seabed"

#define DMAP_SIZE 2048

#ifdef STORM_METAL_RENDERER_CONSUMERS
extern "C" float StormMetalSetIslandHorizon(void *device, float range);
// Opt-in, bounded traversal diagnostics. A traversal is not necessarily a
// presented frame: reflection passes can invoke the island separately.
namespace {
struct IslandTrace {
    const char *trigger = [] { const char *v = std::getenv("STORM_ISLAND_TRACE"); return v && v[0] == '/' ? v : nullptr; }();
    bool triggerPresent = false;
    unsigned depth = 0, remaining = 0, traversal = 0, records = 0;
    bool active = false;
    void begin() {
        if (!trigger) return;
        if (depth++ != 0) return;
        struct stat info{};
        const bool present = stat(trigger, &info) == 0;
        if (present && !triggerPresent && !remaining) { remaining = 2; traversal = 0; }
        triggerPresent = present;
        active = remaining != 0;
        records = 0;
        if (active) core.Trace("IslandTrace traversal=%u begin", ++traversal);
    }
    void end() {
        if (!trigger || --depth != 0) return;
        if (active) {
            core.Trace("IslandTrace traversal=%u end records=%u", traversal, records);
            --remaining;
        }
        active = false;
    }
    bool record() { return active && records++ < 32; }
} islandTrace;
struct IslandTraceScope { IslandTraceScope() { islandTrace.begin(); } ~IslandTraceScope() { islandTrace.end(); } };
void traceMatrix(const char *name, const float *m) {
    core.Trace("IslandTrace %s %.9g %.9g %.9g %.9g / %.9g %.9g %.9g %.9g / %.9g %.9g %.9g %.9g / %.9g %.9g %.9g %.9g",
               name, m[0],m[1],m[2],m[3],m[4],m[5],m[6],m[7],m[8],m[9],m[10],m[11],m[12],m[13],m[14],m[15]);
}
}
#endif

ISLAND::ISLAND()
{
    dynamicLightsOn = false; //dynamic lighting
    bForeignModels = false;
    pRS = nullptr;
    pGS = nullptr;
    pDepthMap = nullptr;
    pShadowMap = nullptr;
    bDrawReflections = false;

    fCurrentImmersion = 0.0f;
    vBoxCenter = vBoxSize = vRealBoxSize = CVECTOR(0.f);
    fImmersionDistance = 3000.f;
    fImmersionDepth = 25.f;
}

ISLAND::~ISLAND()
{
    storm_metal::clearOceanCoastIfTag(uint64_t(GetId()));
    Uninit();
}

void ISLAND::Uninit()
{
    for (const auto id : residentRegions) core.EraseEntity(id);
    residentRegions.clear();
    legacyExposureSources.clear();
    logicalRegionID.clear();
    legacyExposureRoot = 0;
    legacyExposureFallback = false;
    selectedRegion = 0;
    regionReflectionModel = 0;
    for (auto &id : sharedBodyActive) id = 0;
    sharedBodyRendered = false;
    siblingSuppressed = false;
#ifdef STORM_METAL_SHIP_HULL_DAMAGE
    CancelWorldCutWork();
    worldCutState = nullptr;
    worldReflection = 0;
    worldCuts.clear();
    worldBindings.clear();
    worldCutsReady = false;
#endif
    for (uint32_t i = 0; i < aSpheres.size(); i++)
        core.EraseEntity(aSpheres[i]);
    aSpheres.clear();
    STORM_DELETE(pDepthMap);
    STORM_DELETE(pShadowMap);

#ifdef STORM_METAL_SHIP_HULL_DAMAGE
    seabed_collision::release(seabed_id);
#endif
    if (!bForeignModels)
    {
        core.EraseEntity(model_id);
        core.EraseEntity(seabed_id);
    }
    model_id = seabed_id = 0;
    traceModels.clear();
    aggregateTraceModels.clear();
    aForts.clear();
    haveFortTraceBounds = false;
    regionOffset = CVECTOR(0.f);
    regionPose = {};
    regionInverse = {};
    regionRotated = false;
}

ISLAND *ISLAND::Region(entid_t id) const
{
    return id ? dynamic_cast<ISLAND *>(core.GetEntityPointer(id)) : nullptr;
}

bool ISLAND::OwnsModel(entid_t id) const
{
    return id && (id == model_id || id == seabed_id ||
        std::find(traceModels.begin(), traceModels.end(), id) != traceModels.end() ||
        std::find(aForts.begin(), aForts.end(), id) != aForts.end());
}

int ISLAND::SharedContinentGroup(std::string_view regionId)
{
    if (regionId.empty()) return 0;
    std::string lower;
    lower.reserve(regionId.size());
    for (unsigned char c : regionId) lower.push_back(static_cast<char>(std::tolower(c)));
    if (lower == "beliz" || lower == "santacatalina" || lower == "portobello" ||
        lower == "cartahena" || lower == "maracaibo" || lower == "caracas" || lower == "cumana")
        return 1;
    if (lower == "cuba1" || lower == "cuba2")
        return 2;
    if (lower == "hispaniola1" || lower == "hispaniola2")
        return 3;
    return 0;
}

void ISLAND::SetSiblingSuppressed(bool suppressed)
{
    const bool changed = siblingSuppressed != suppressed;
    siblingSuppressed = suppressed;
    if (suppressed)
    {
        if (model_id)
        {
            core.RemoveFromLayer(ISLAND_TRACE, model_id);
            core.RemoveFromLayer(RAIN_DROPS, model_id);
        }
        if (seabed_id) core.RemoveFromLayer(ISLAND_TRACE, seabed_id);
        if (regionReflectionModel) core.RemoveFromLayer(SEA_REFLECTION2, regionReflectionModel);
    }
    else if (changed)
    {
        if (model_id)
        {
            core.AddToLayer(ISLAND_TRACE, model_id, 10);
            core.AddToLayer(RAIN_DROPS, model_id, 100);
        }
        if (seabed_id) core.AddToLayer(ISLAND_TRACE, seabed_id, 10);
        if (regionReflectionModel) core.AddToLayer(SEA_REFLECTION2, regionReflectionModel, -1);
    }
}

void ISLAND::UpdateSharedBodyVisibility()
{
    if (dynamic_cast<const IslandRegion *>(this) != nullptr) return;
    if (AttributesPointer && AttributesPointer->GetAttributeClass("SeaAtlas")) return;
    if (residentRegions.empty()) return;

    std::vector<ISLAND *> all;
    all.reserve(1 + residentRegions.size());
    all.push_back(this);
    for (const auto id : residentRegions)
        if (auto *region = Region(id)) all.push_back(region);

    const entid_t activeSelectedId = selectedRegion ? selectedRegion : GetId();
    CVECTOR refPos = regionOffset;
    if (sharedBodyRendered && pRS)
    {
        CVECTOR camAng;
        float persp = 0.f;
        pRS->GetCamera(refPos, camAng, persp);
    }
    else if (auto *selected = Region(selectedRegion))
    {
        refPos = selected->regionOffset;
    }
    bool anyChanged = false;
    constexpr float visibleLimitSq = 12000.f * 12000.f;

    for (int group = 1; group <= 3; ++group)
    {
        std::vector<ISLAND *> members;
        for (auto *region : all)
            if (SharedContinentGroup(region->RegionKey()) == group)
                members.push_back(region);
        if (members.empty()) continue;

        ISLAND *currentActive = nullptr;
        if (sharedBodyActive[group])
        {
            for (auto *region : members)
            {
                if (region->GetId() == sharedBodyActive[group])
                {
                    currentActive = region;
                    break;
                }
            }
        }

        ISLAND *winner = nullptr;
        // Once the sea scene has rendered, never swap an active Mainland, Cuba,
        // or Hispaniola copy while it is within visual horizon (~12 km), even
        // when direct-sailing SeaTraffic_PublishRegion sends MSG_ISLAND_SELECT_REGION
        // for a neighboring shifted sibling — otherwise the whole coastline visibly
        // teleports during fast sailing.
        if (sharedBodyRendered && currentActive &&
            currentActive->DistanceToRegionSquared(refPos) < visibleLimitSq)
        {
            winner = currentActive;
        }
        if (!winner)
        {
            for (auto *region : members)
            {
                if (region->GetId() == activeSelectedId)
                {
                    winner = region;
                    break;
                }
            }
        }
        if (!winner)
        {
            float bestScore = 1e30f;
            for (auto *region : members)
            {
                const float dx = refPos.x - region->regionOffset.x;
                const float dz = refPos.z - region->regionOffset.z;
                float dist = std::sqrt(dx * dx + dz * dz);
                if (region == currentActive) dist -= 1200.f;
                if (dist < bestScore)
                {
                    bestScore = dist;
                    winner = region;
                }
            }
            if (sharedBodyRendered && currentActive && winner && winner != currentActive &&
                winner->DistanceToRegionSquared(refPos) < visibleLimitSq)
            {
                winner = currentActive;
            }
        }
        sharedBodyActive[group] = winner ? winner->GetId() : 0;
        for (auto *region : members)
        {
            const bool suppress = (region != winner);
            if (region->siblingSuppressed != suppress) anyChanged = true;
            region->SetSiblingSuppressed(suppress);
        }
    }
    if (anyChanged)
        storm_metal::clearOceanCoastIfTag(uint64_t(GetId()));
}

std::vector<entid_t> ISLAND::GetIslandModels()
{
    std::vector<entid_t> result;
    if (!siblingSuppressed && model_id) result.push_back(model_id);
    for (const auto id : residentRegions) if (auto *region = Region(id))
        if (!region->siblingSuppressed && region->model_id) result.push_back(region->model_id);
    return result;
}

std::vector<entid_t> ISLAND::GetCameraObstacles(const CVECTOR &from, const CVECTOR &to, float radius)
{
    std::vector<entid_t> models;
    const auto append = [&](const ISLAND &region) {
        if (region.siblingSuppressed) return;
        // Standalone location shells have collision models but no terrain
        // box. Their own model hierarchy applies the next broad-phase.
        if (region.bForeignModels || region.RegionIntersects(from, to, radius))
            models.insert(models.end(), region.traceModels.begin(), region.traceModels.end());
    };
    append(*this);
    for (const auto id : residentRegions)
        if (const auto *region = Region(id)) append(*region);
    return models;
}

std::vector<entid_t> ISLAND::GetSeabedModels()
{
    std::vector<entid_t> result;
    if (!siblingSuppressed && seabed_id) result.push_back(seabed_id);
    for (const auto id : residentRegions) if (auto *region = Region(id))
        if (!region->siblingSuppressed && region->seabed_id) result.push_back(region->seabed_id);
    return result;
}

#ifdef STORM_METAL_ISLAND_GEOMETRY_BRIDGE
// The terrain atlas is captured in GM coordinates during load, before the
// region is adopted into the shared sea chart. Publish that same ownership's
// inverse pose; physical geometry and coast observers do not change.
static void PlaceWeatherTerrain(entid_t id, const storm_sea_atlas::Frame &inverse)
{
    if (auto *model = dynamic_cast<MODEL *>(core.GetEntityPointer(id)))
        if (const auto *node = model->GetNode(0))
            storm_metal::weatherTerrain.place(node->geo, inverse.values);
}
#endif

void ISLAND::TranslateRegion(float x, float z)
{
    if (regionRotated)
    {
        auto pose = regionPose;
        pose.values[4] = x; pose.values[5] = z;
        PoseRegion(pose);
        return;
    }
    const CVECTOR offset(x, 0.f, z), delta = offset - regionOffset;
    if (~delta == 0.f) return;
    // Called once, after original depth/path loading and before damage restore.
    for (const auto id : traceModels) if (auto *model = dynamic_cast<MODEL *>(core.GetEntityPointer(id)))
    { model->mtx.Pos() += delta; model->Update(); }
    for (const auto id : aForts)
        if (std::find(traceModels.begin(), traceModels.end(), id) == traceModels.end())
            if (auto *model = dynamic_cast<MODEL *>(core.GetEntityPointer(id)))
            { model->mtx.Pos() += delta; model->Update(); }
    if (std::find(traceModels.begin(), traceModels.end(), seabed_id) == traceModels.end() &&
        std::find(aForts.begin(), aForts.end(), seabed_id) == aForts.end())
        if (auto *model = dynamic_cast<MODEL *>(core.GetEntityPointer(seabed_id)))
        { model->mtx.Pos() += delta; model->Update(); }
    mIslandOld.Pos() += delta;
    mSeaBedOld.Pos() += delta;
    vBoxCenter += delta;
    rIsland.x1 += delta.x; rIsland.x2 += delta.x;
    rIsland.y1 += delta.z; rIsland.y2 += delta.z;
    for (size_t i = 0; i < AIPath.GetNumPoints(); ++i) AIPath.GetPoint(i)->vPos += delta;
    regionOffset = offset;
    regionPose.values[4] = x; regionPose.values[5] = z;
    regionInverse.values[4] = -x; regionInverse.values[5] = -z;
}

bool ISLAND::PoseRegion(const storm_sea_atlas::Frame &pose)
{
    const auto &m = pose.values;
    // Only metre-preserving rotations are valid: depth cells and path lengths
    // stay authored, and model triangles/BSP are never rewritten.
    if (!pose.Rigid()) return false;
    if (m == regionPose.values) return true;
#ifdef STORM_METAL_SHIP_HULL_DAMAGE
    // Frame adoption precedes persistent cuts and their asynchronous bindings.
    if (worldCutState || worldCutFuture.valid()) return false;
#endif
    const bool rotated = m[0] != 1. || m[1] != 0. || m[2] != 0. || m[3] != 1.;
    if (!rotated && !regionRotated)
    {
        TranslateRegion(static_cast<float>(m[4]), static_cast<float>(m[5]));
        return true;
    }
    const auto localCenter = regionRotated ? regionLocalCenter : regionInverse.Point(vBoxCenter);
    const auto localExtent = regionRotated ? regionLocalExtent : vRealBoxSize;
    CMatrix delta;
    delta.EqMultiply(regionInverse.Matrix(), pose.Matrix());
    const auto moveModel = [&](entid_t id) {
        if (auto *model = dynamic_cast<MODEL *>(core.GetEntityPointer(id)))
        {
            CMatrix transformed;
            transformed.EqMultiply(model->mtx, delta);
            model->mtx = transformed;
            model->Update();
        }
    };
    for (const auto id : traceModels) moveModel(id);
    for (const auto id : aForts)
        if (std::find(traceModels.begin(), traceModels.end(), id) == traceModels.end()) moveModel(id);
    if (std::find(traceModels.begin(), traceModels.end(), seabed_id) == traceModels.end() &&
        std::find(aForts.begin(), aForts.end(), seabed_id) == aForts.end()) moveModel(seabed_id);
    CMatrix island, seabed;
    island.EqMultiply(mIslandOld, delta); seabed.EqMultiply(mSeaBedOld, delta);
    mIslandOld = island; mSeaBedOld = seabed;
    for (size_t i = 0; i < AIPath.GetNumPoints(); ++i)
        AIPath.GetPoint(i)->vPos = delta * AIPath.GetPoint(i)->vPos;
    regionLocalCenter = localCenter; regionLocalExtent = localExtent;
    regionPose = pose;
    regionInverse = pose.Inverse();
#ifdef STORM_METAL_ISLAND_GEOMETRY_BRIDGE
    PlaceWeatherTerrain(model_id, regionInverse);
#endif
    regionOffset = CVECTOR(static_cast<float>(m[4]), 0.f, static_cast<float>(m[5]));
    regionRotated = rotated;
    vBoxCenter = pose.Point(localCenter);
    vRealBoxSize = CVECTOR(static_cast<float>(std::abs(m[0])*localExtent.x+std::abs(m[1])*localExtent.z),
        localExtent.y, static_cast<float>(std::abs(m[2])*localExtent.x+std::abs(m[3])*localExtent.z));
    const float rx = static_cast<float>(std::abs(m[0])*vBoxSize.x+std::abs(m[1])*vBoxSize.z);
    const float rz = static_cast<float>(std::abs(m[2])*vBoxSize.x+std::abs(m[3])*vBoxSize.z);
    rIsland.x1 = vBoxCenter.x-rx; rIsland.x2 = vBoxCenter.x+rx;
    rIsland.y1 = vBoxCenter.z-rz; rIsland.y2 = vBoxCenter.z+rz;
    return true;
}

bool ISLAND::RegionVisible() const
{
    if (!model_id) return false;
    CVECTOR camera, angles; float perspective;
    pRS->GetCamera(camera, angles, perspective);
    return IsWithinRange(camera, maxViewDistance * 1.3f);
}

bool ISLAND::IsWithinRange(const CVECTOR &point, float range) const
{
    return DistanceToRegionSquared(point) <= range * range;
}

float ISLAND::DistanceToRegionSquared(const CVECTOR &point) const
{
    const float x = std::max(0.f, std::abs(point.x - vBoxCenter.x) - vRealBoxSize.x);
    const float z = std::max(0.f, std::abs(point.z - vBoxCenter.z) - vRealBoxSize.z);
    return x * x + z * z;
}

bool ISLAND::BindLegacySeaExposure()
{
    std::vector<ISLAND*> regions{this};
    for (const auto id : residentRegions) if (auto *region = Region(id)) regions.push_back(region);
    std::vector<std::vector<entid_t>> bindings(regions.size());
    for (const auto &[provider, consumer] : pGS->LegacySeaExposures())
    {
        size_t target = regions.size(), source = regions.size();
        for (size_t i = 0; i < regions.size(); ++i)
        {
            if (regions[i]->logicalRegionID == provider) target = i;
            if (regions[i]->logicalRegionID == consumer) source = i;
        }
        if (target == regions.size() || source == regions.size())
        {
            for (auto *region : regions)
            {
                region->legacyExposureRoot = GetId();
                region->legacyExposureFallback = true;
            }
            core.Trace("LEGACY_SEA_GEOMETRY: exposure pending provider=%s consumer=%s residents=%zu; previous bindings retained, distance fade paused until region state arrives", provider.c_str(), consumer.c_str(), regions.size());
            return false;
        }
        bindings[target].push_back(regions[source]->GetId());
    }
    for (size_t i = 0; i < regions.size(); ++i)
    {
        regions[i]->legacyExposureSources.swap(bindings[i]);
        regions[i]->legacyExposureRoot = GetId();
        regions[i]->legacyExposureFallback = false;
    }
    return true;
}

bool ISLAND::RegionIntersects(const CVECTOR &from, const CVECTOR &to, float margin) const
{
    const bool terrain = std::max(from.x, to.x) >= vBoxCenter.x - vRealBoxSize.x - margin &&
        std::min(from.x, to.x) <= vBoxCenter.x + vRealBoxSize.x + margin &&
        std::max(from.z, to.z) >= vBoxCenter.z - vRealBoxSize.z - margin &&
        std::min(from.z, to.z) <= vBoxCenter.z + vRealBoxSize.z + margin;
    return terrain || (haveFortTraceBounds &&
        std::max(from.x, to.x) >= fortTraceBounds.x1-margin && std::min(from.x, to.x) <= fortTraceBounds.x2+margin &&
        std::max(from.z, to.z) >= fortTraceBounds.y1-margin && std::min(from.z, to.z) <= fortTraceBounds.y2+margin);
}

void ISLAND::IncludeFortTraceBounds(entid_t fort)
{
    auto *model = dynamic_cast<MODEL *>(core.GetEntityPointer(fort));
    if (!model) return;
    model->Update();
    for (int i = 0; const auto *node = model->GetNode(i); ++i)
    {
        if (!node->geo) continue;
        GEOS::INFO info{}; node->geo->GetInfo(info);
        auto transform = node->glob_mtx;
        for (int corner = 0; corner < 8; ++corner)
        {
            const auto p = transform * (CVECTOR(info.boxcenter.x, info.boxcenter.y, info.boxcenter.z)+CVECTOR(
                (corner&1 ? .5f : -.5f)*info.boxsize.x, (corner&2 ? .5f : -.5f)*info.boxsize.y,
                (corner&4 ? .5f : -.5f)*info.boxsize.z));
            if (!haveFortTraceBounds) { fortTraceBounds = {p.x, p.z, p.x, p.z}; haveFortTraceBounds = true; }
            fortTraceBounds.x1 = std::min(fortTraceBounds.x1, p.x); fortTraceBounds.x2 = std::max(fortTraceBounds.x2, p.x);
            fortTraceBounds.y1 = std::min(fortTraceBounds.y1, p.z); fortTraceBounds.y2 = std::max(fortTraceBounds.y2, p.z);
            rIsland.x1 = std::min(rIsland.x1, p.x); rIsland.x2 = std::max(rIsland.x2, p.x);
            rIsland.y1 = std::min(rIsland.y1, p.z); rIsland.y2 = std::max(rIsland.y2, p.z);
        }
    }
}

bool ISLAND::Init()
{
    // core.AddToLayer("system_messages", GetId(), 1);
    SetDevice();

    // calc optimization
    for (uint32_t i = 0; i < 256; i++)
    {
        fDepthHeight[i] = static_cast<float>(HMAP_MAXHEIGHT / HMAP_NUMBERS * (static_cast<float>(i) - HMAP_START));
        if (i == HMAP_EMPTY)
            fDepthHeight[i] = HMAP_MAXHEIGHT;
    }

    return true;
}

bool ISLAND::PrepareEnvironmentLighting(const std::string&path,bool isDay)
{
    FinishEnvironmentLighting(false);
    pendingLightingPath=path;pendingLightingDay=isDay;
    bool ready=true;
    for(const auto model:{model_id,seabed_id})if(core.GetEntityPointer(model))
        ready=(core.Send_Message(model,"lsl",MSG_MODEL_PREPARE_ENVIRONMENT_LIGHTING,path.c_str(),int32_t(isDay))!=0)&&ready;
    for(const auto id:residentRegions)if(auto*region=Region(id))
        ready=region->PrepareEnvironmentLighting(path,isDay)&&ready;
    pendingLightingReady=ready;
    if(!ready)FinishEnvironmentLighting(false);
    return ready;
}

void ISLAND::FinishEnvironmentLighting(bool commit)
{
    for(const auto id:residentRegions)if(auto*region=Region(id))region->FinishEnvironmentLighting(commit);
    const auto code=commit?MSG_MODEL_COMMIT_ENVIRONMENT_LIGHTING:MSG_MODEL_CANCEL_ENVIRONMENT_LIGHTING;
    for(const auto model:{model_id,seabed_id})if(core.GetEntityPointer(model))core.Send_Message(model,"l",code);
    if(commit&&pendingLightingReady&&AttributesPointer){
        AttributesPointer->SetAttribute("LightingPath",pendingLightingPath.c_str());
        AttributesPointer->SetAttributeUseDword("LightingDay",pendingLightingDay?1:0);
    }
    pendingLightingReady=false;pendingLightingPath.clear();
}

uint32_t ISLAND::AttributeChanged(ATTRIBUTES *attribute)
{
    if (attribute && (*attribute == "FogDensity" || *attribute == "LightingPath"))
        for (const auto id : residentRegions) if (auto *region = Region(id))
            if (region->AttributesPointer)
            {
                const auto *name = attribute->GetThisName();
                region->AttributesPointer->SetAttribute(name, attribute->GetThisAttr());
                region->AttributeChanged(region->AttributesPointer->GetAttributeClass(name));
            }
    if (!attribute || *attribute != "LightingPath")
        return 0;

    const std::string lightPath = to_string(attribute->GetThisAttr());
    if (lightPath.empty())
        return 0;
    if (core.GetEntityPointer(model_id))
        core.Send_Message(model_id, "ls", MSG_MODEL_SET_LIGHT_PATH, lightPath.c_str());
    if (core.GetEntityPointer(seabed_id))
        core.Send_Message(seabed_id, "ls", MSG_MODEL_SET_LIGHT_PATH, lightPath.c_str());
    return 0;
}

void ISLAND::SetDevice()
{
    // core.LayerCreate("island_trace", true, false);

    pCollide = static_cast<COLLIDE *>(core.GetService("COLL"));
    Assert(pCollide);
    pRS = static_cast<VDX9RENDER *>(core.GetService("dx9render"));
    Assert(pRS);
    pGS = static_cast<VGEOMETRY *>(core.GetService("geometry"));
    Assert(pGS);
}

bool bView = false;

void ISLAND::Realize(uint32_t Delta_Time)
{
#ifdef STORM_METAL_RENDERER_CONSUMERS
    IslandTraceScope traceScope;
#endif
    if (!bDrawReflections && dynamic_cast<const IslandRegion *>(this) == nullptr)
    {
        UpdateSharedBodyVisibility();
        sharedBodyRendered = true;
    }
    for (const auto id : residentRegions) if (auto *region = Region(id))
    {
        if (region->siblingSuppressed) continue;
        region->bDrawReflections = bDrawReflections;
        region->Realize(Delta_Time);
        region->bDrawReflections = false;
    }
#ifdef STORM_METAL_SHIP_HULL_DAMAGE
    PollWorldCutWork(Delta_Time);
    if (!worldCuts.empty()) worldCutsReady = BindWorldCuts(worldCuts, false);
#endif
    if (!bDrawReflections && dynamic_cast<const IslandRegion *>(this) == nullptr)
    {
        CVECTOR camPos, camAng;
        float persp;
        pRS->GetCamera(camPos, camAng, persp);
        storm_metal::updateOceanCoast(this, camPos.x, camPos.z, uint64_t(GetId()));
    }
    uint32_t dwAmbient, dwAmbientOld;

    if (siblingSuppressed || bForeignModels || !model_id)
    {
#ifdef STORM_METAL_RENDERER_CONSUMERS
        if (islandTrace.record()) core.Trace("IslandTrace region=%s skipped=foreign_or_missing reflection=%d residents=%zu", logicalRegionID.c_str(), int(bDrawReflections), residentRegions.size());
#endif
        return;
    }
#ifdef STORM_METAL_RENDERER_CONSUMERS
    // Never fade or hide a whole regional GM. Geometry can straddle a long
    // coastline; ease out distant fragments in both the sailing view and its reflection.
    const float distanceBlend = 0.f;
#else
    if (!RegionVisible()) return;
#endif

    auto *pModel = static_cast<MODEL *>(core.GetEntityPointer(model_id));
    Assert(pModel);

    uint32_t bFogEnable;
    uint32_t bLighting;
    pRS->GetRenderState(storm_render::RenderFog, &bFogEnable);
    pRS->GetRenderState(storm_render::RenderAmbient, &dwAmbientOld);
    pRS->GetRenderState(storm_render::RenderLighting, &bLighting);

#ifdef STORM_METAL_RENDERER_CONSUMERS
    pRS->SetRenderState(storm_render::RenderLighting, true);
#else
    pRS->SetRenderState(storm_render::RenderLighting, dynamicLightsOn);
#endif
    dwAmbient = dwAmbientOld & 0xFF;

    CVECTOR vCamPos, vCamAng;
    float fPerspective;
    pRS->GetCamera(vCamPos, vCamAng, fPerspective);
#ifndef STORM_METAL_RENDERER_CONSUMERS
    float fOldNear, fOldFar;
    pRS->GetNearFarPlane(fOldNear, fOldFar);

    auto fRadius = sqrtf(Sqr(vBoxSize.x / 2.0f) + Sqr(vBoxSize.z / 2.0f));
    const auto fMaxDistance = sqrtf(~(vCamPos - vBoxCenter)) + fRadius;
#endif
    const bool seaAtlas = AttributesPointer && AttributesPointer->GetAttributeClass("SeaAtlas") != nullptr;
    const auto fCamDistance = std::sqrt(DistanceToRegionSquared(vCamPos));

    fCurrentImmersion = 0.0f;
    if (!seaAtlas && fCamDistance > fImmersionDistance)
        fCurrentImmersion = (fCamDistance / fImmersionDistance - 1.0f) * fImmersionDepth;

    CMatrix mTemp;
    mTemp.BuildPosition(0.0f, -fCurrentImmersion, 0.0f);
    pModel->mtx = mIslandOld * mTemp;
    if (regionReflectionModel)
        if (auto *pRefl = dynamic_cast<MODEL *>(core.GetEntityPointer(regionReflectionModel)))
            pRefl->mtx.Pos().y = mIslandOld.Pos().y - fCurrentImmersion;

#ifdef STORM_METAL_RENDERER_CONSUMERS
    if (islandTrace.record()) {
        float nearPlane, farPlane;
        uint32_t depthTest = 0, depthWrite = 0, depthCompare = 0, depthBias = 0;
        storm_render::Matrix view{}, projection{};
        pRS->GetNearFarPlane(nearPlane, farPlane);
        pRS->GetTransform(storm_render::TransformView, &view);
        pRS->GetTransform(storm_render::TransformProjection, &projection);
        pRS->GetRenderState(storm_render::RenderDepthTest, &depthTest);
        pRS->GetRenderState(storm_render::RenderDepthWrite, &depthWrite);
        pRS->GetRenderState(storm_render::RenderDepthCompare, &depthCompare);
        pRS->GetRenderState(storm_render::RenderDepthBias, &depthBias);
        core.Trace("IslandTrace region=%s reflection=%d residents=%zu seabed=%d forts=%zu camera=%.9g,%.9g,%.9g angles=%.9g,%.9g,%.9g perspective=%.9g near=%.9g far=%.9g blend=%.9g immersion=%.9g lights=%d fog=%u ambient=%u depth=%u,%u,%u,%u",
                   logicalRegionID.c_str(), int(bDrawReflections), residentRegions.size(), int(seabed_id != 0), aForts.size(),
                   vCamPos.x,vCamPos.y,vCamPos.z,vCamAng.x,vCamAng.y,vCamAng.z,fPerspective,nearPlane,farPlane,distanceBlend,fCurrentImmersion,
                   int(dynamicLightsOn),bFogEnable,dwAmbientOld,depthTest,depthWrite,depthCompare,depthBias);
        core.Trace("IslandTrace bounds center=%.9g,%.9g,%.9g extent=%.9g,%.9g maxDistance=%.9g immersionDistance=%.9g immersionDepth=%.9g",
                   vBoxCenter.x,vBoxCenter.y,vBoxCenter.z,vRealBoxSize.x,vRealBoxSize.z,maxViewDistance,fImmersionDistance,fImmersionDepth);
        traceMatrix("view", &view.m[0][0]);
        traceMatrix("projection", &projection.m[0][0]);
        traceMatrix("island", pModel->mtx.matrix);
        if (const auto *seabed = static_cast<MODEL *>(core.GetEntityPointer(seabed_id)))
            traceMatrix("seabed", seabed->mtx.matrix);
    }
#endif

    if (aForts.size() && !AIFortEID) //~!@
    {
        AIFortEID = core.GetEntityId("AIFort");
    }

    uint32_t oldFogDensity;
    pRS->GetRenderState(storm_render::RenderFogDensity, &oldFogDensity);
#ifdef STORM_METAL_RENDERER_CONSUMERS
    {
        // WEATHER already publishes the current smoothed density every frame.
        // The region attribute is a scene-entry snapshot, not a later storm.
        const bool sailing = core.GetEntityId("SEA_CAMERAS") != 0;
        const bool liveHaze = sailing && core.GetEntityId("Weather") != 0;
        float nearClip, farClip;
        pRS->GetNearFarPlane(nearClip, farClip);
        struct HorizonScope {
            void *device; float previous;
            ~HorizonScope(){ StormMetalSetIslandHorizon(device, previous); }
        } horizon{pRS->GetNativeDevice(), StormMetalSetIslandHorizon(pRS->GetNativeDevice(),
                    sailing ? farClip : 0.f)};
        if (!liveHaze)
#endif
            pRS->SetRenderState(storm_render::RenderFogDensity,
                                F2DW(AttributesPointer->GetAttributeAsFloat("FogDensity", 0.0f)));
#ifndef STORM_METAL_RENDERER_CONSUMERS
    int32_t j;
    for (j = static_cast<int32_t>(fMaxDistance / fOldFar); j >= 0; j--)
    {
        if (j != 0)
            pRS->SetRenderState(storm_render::RenderDepthWrite, false);
        pRS->SetNearFarPlane((j == 0) ? fOldNear : fOldFar * static_cast<float>(j),
                             fOldFar * static_cast<float>(j + 1));
        pModel->ProcessStage(Stage::realize, Delta_Time);
#else
    {
        // All resident bodies use the same depth space. Per-island far slices
        // let a distant body pass the nearer body's unrelated depth values.
        storm_model::RealizeWithDistanceBlend(*pModel, Delta_Time, distanceBlend);
#endif
        pRS->SetRenderState(storm_render::RenderLighting, true);
        storm_render::Light lt, ltold;
        pRS->GetLight(0, &ltold);
#ifndef STORM_METAL_RENDERER_CONSUMERS
        if (!dynamicLightsOn)
        {
            lt = {};
            lt.Type = storm_render::LightKind::Point;
            lt.Diffuse.a = 0.0f;
            lt.Diffuse.r = 1.0f;
            lt.Diffuse.g = 1.0f;
            lt.Diffuse.b = 1.0;
            lt.Ambient.r = 1.0f;
            lt.Ambient.g = 1.0f;
            lt.Ambient.b = 1.0f;
            lt.Specular.r = 1.0f;
            lt.Specular.g = 1.0f;
            lt.Specular.b = 1.0f;
            lt.Position.x = 0.0f;
            lt.Position.y = 0.0f;
            lt.Position.z = 0.0f;
            lt.Attenuation0 = 1.0f;
            lt.Range = 1e9f;
            pRS->SetLight(0, &lt);
        }
#endif
        for (uint32_t k = 0; k < aForts.size(); k++)
        {
            auto *const ent = core.GetEntityPointer(aForts[k]);
            if (!ent) continue;
            auto mOld = static_cast<MODEL *>(ent)->mtx;
            static_cast<MODEL *>(ent)->mtx = mOld * mTemp;

            core.Send_Message(AIFortEID, "li", AI_MESSAGE_FORT_SET_LIGHTS, aForts[k]);
#ifdef STORM_METAL_RENDERER_CONSUMERS
            storm_model::RealizeWithDistanceBlend(*static_cast<MODEL *>(ent), Delta_Time, distanceBlend);
#else
            static_cast<Entity *>(ent)->ProcessStage(Stage::realize, Delta_Time);
#endif
            core.Send_Message(AIFortEID, "li", AI_MESSAGE_FORT_UNSET_LIGHTS, aForts[k]);

            static_cast<MODEL *>(ent)->mtx = mOld;
        }
        pRS->SetLight(0, &ltold);
#ifdef STORM_METAL_RENDERER_CONSUMERS
        // The upper part of the detached seabed is still visible coast.
        // It must not revert to unlit daytime colours below the rock mesh.
        pRS->SetRenderState(storm_render::RenderLighting, true);
#else
        pRS->SetRenderState(storm_render::RenderLighting, dynamicLightsOn);
#endif
        pRS->SetRenderState(storm_render::RenderDepthWrite, true);
    }
    pRS->SetRenderState(storm_render::RenderFogDensity, oldFogDensity);

#ifndef STORM_METAL_RENDERER_CONSUMERS
    pRS->SetNearFarPlane(fOldNear, fOldFar / 2.0f);
#endif
    if (!bDrawReflections)
    {
#ifdef STORM_METAL_DYNAMIC_SKY_BRIDGE
        // Authored seabed includes above-water shore skirts. Use the scene fog.
        pRS->SetRenderState(storm_render::RenderFog, bFogEnable);
#else
        pRS->SetRenderState(storm_render::RenderFog, false);
#endif
        // pRS->SetRenderState(D3DRS_AMBIENT, RGB(dwAmbient/4,dwAmbient/4,dwAmbient/4));

        auto *pSeaBed = static_cast<MODEL *>(core.GetEntityPointer(seabed_id));
        if (pSeaBed)
        {
#ifdef STORM_METAL_RENDERER_CONSUMERS
            // Above water the overlapping shoreline skirt is colour-only.
            // Below it the authored shelf must occlude the later ocean floor
            // and contribute the actual distance to the underwater medium.
            const bool submerged = storm::sea_camera_medium::depth() > 0.f;
            pRS->SetRenderState(storm_render::RenderDepthWrite, submerged);
            auto bedPose = pSeaBed->mtx;
            pSeaBed->mtx = bedPose * mTemp;
            storm_model::RealizeWithDistanceBlend(*pSeaBed, Delta_Time, distanceBlend);
            pSeaBed->mtx = bedPose;
#else
            pRS->SetRenderState(storm_render::RenderDepthWrite, FALSE);
            pSeaBed->ProcessStage(Stage::realize, Delta_Time);
#endif
            pRS->SetRenderState(storm_render::RenderDepthWrite, TRUE);
        }
    }

#ifndef STORM_METAL_RENDERER_CONSUMERS
    pRS->SetNearFarPlane(fOldNear, fOldFar);
#else
    } // restore horizon scope before non-terrain debug drawing
#endif

    pRS->SetRenderState(storm_render::RenderLighting, false);
    pRS->SetRenderState(storm_render::RenderFog, bFogEnable);
    pRS->SetRenderState(storm_render::RenderAmbient, dwAmbientOld);
    pRS->SetRenderState(storm_render::RenderLighting, bLighting);

    uint32_t i;
    for (i = 0; i < aSpheres.size(); i++)
    {
        auto *pModel = static_cast<MODEL *>(core.GetEntityPointer(aSpheres[i]));
        auto vPos = AIPath.GetPointPos(i);
        if (pModel)
            pModel->mtx.BuildPosition(vPos.x, 5.0f, vPos.z);
    }

    if (core.Controls->GetDebugAsyncKeyState('O') < 0)
        bView ^= 1;
    if (bView)
    {
        std::vector<RS_LINE> aLines;
        for (i = 0; i < AIPath.GetNumEdges(); i++)
        {
            AIFlowGraph::edge_t *pE = AIPath.GetEdge(i);
            aLines.push_back(RS_LINE{AIPath.GetPointPos(pE->dw1), 0xFFFFFF});
            aLines.push_back(RS_LINE{AIPath.GetPointPos(pE->dw2), 0xFFFFFF});
        }
        CMatrix m;
        pRS->SetTransform(storm_render::TransformWorld, m);
        pRS->DrawLines(&aLines[0], aLines.size() / 2, "Line");
    }
}

bool ISLAND::GetDepth(FRECT *pRect, float *fMinH, float *fMaxH)
{
    return false;
}

uint64_t ISLAND::ProcessMessage(MESSAGE &message)
{
    entid_t eID;
    switch (message.Long())
    {
    case MSG_ISLAND_BIND_LEGACY_EXPOSURE: return BindLegacySeaExposure() ? 1 : 0;
    case MSG_MODEL_PREPARE_ENVIRONMENT_LIGHTING: {
        const auto path=message.String();const bool day=message.Long()!=0;
        return PrepareEnvironmentLighting(path,day)?1:0;
    }
    case MSG_MODEL_COMMIT_ENVIRONMENT_LIGHTING: FinishEnvironmentLighting(true);return 1;
    case MSG_MODEL_CANCEL_ENVIRONMENT_LIGHTING: FinishEnvironmentLighting(false);return 1;
    case MSG_ISLAND_ATTACH_REGION: {
        const auto id = message.EntityID();
        if (id != GetId() && Region(id) && std::find(residentRegions.begin(), residentRegions.end(), id) == residentRegions.end())
        {
            if (aggregateTraceModels.empty()) aggregateTraceModels = traceModels;
            residentRegions.push_back(id);
            const auto &models = Region(id)->traceModels;
            aggregateTraceModels.insert(aggregateTraceModels.end(), models.begin(), models.end());
            UpdateSharedBodyVisibility();
        }
        break;
    }
    case MSG_ISLAND_TRANSLATE_REGION: {
        const float x = message.Float(), z = message.Float();
        TranslateRegion(x, z);
        break;
    }
    case MSG_ISLAND_POSE_REGION: {
        storm_sea_atlas::Frame pose;
        for (auto &value : pose.values) value = message.Float();
        const bool applied = PoseRegion(pose);
        if (!applied && AttributesPointer && AttributesPointer->GetAttributeClass("SeaAtlas"))
            throw std::runtime_error("SEA_ATLAS_LAYOUT: physical pose rejected; reinstall matching sea assets");
        return applied ? 1 : 0;
    }
    case MSG_ISLAND_SELECT_REGION: {
        const auto id = message.EntityID();
        if (id == GetId()) selectedRegion = 0;
        else if (std::find(residentRegions.begin(), residentRegions.end(), id) != residentRegions.end()) selectedRegion = id;
        UpdateSharedBodyVisibility();
        break;
    }
    case MSG_ISLAND_WORLD_STATE: {
        auto *state = message.AttributePointer();
        const auto reflection = message.EntityID();
        regionReflectionModel = reflection;
        if (siblingSuppressed && regionReflectionModel)
            core.RemoveFromLayer(SEA_REFLECTION2, regionReflectionModel);
        const auto *regionID = state ? static_cast<const char *>(state->GetAttribute("id")) : nullptr;
        logicalRegionID = regionID ? regionID : "";
        if (AttributesPointer && AttributesPointer->GetAttributeClass("SeaAtlas"))
        {
            auto *model = dynamic_cast<MODEL *>(core.GetEntityPointer(reflection));
            if (!model || !model->GetNode(0))
                throw std::runtime_error("SEA_ATLAS_MODEL: physical reflection missing; reinstall matching sea assets");
        }
#ifdef STORM_METAL_SHIP_HULL_DAMAGE
        RestoreWorldCuts(state, reflection);
#endif
        if (auto *root = Region(legacyExposureRoot); root && root->legacyExposureFallback)
            root->BindLegacySeaExposure();
        break;
    }
    case MSG_ISLAND_ADD_FORT: {
        const auto fort = message.EntityID();
        aForts.push_back(fort);
        // The live fort owns its collision in both legacy and atlas scenes.
        if (std::find(traceModels.begin(), traceModels.end(), fort) == traceModels.end())
        {
            traceModels.push_back(fort);
            IncludeFortTraceBounds(fort);
        }
        break;
    }
    case MSG_LOCATION_ADD_MODEL: {
        eID = message.EntityID();
        const std::string &idstr = message.String();
        const std::string &str = message.String();
        AddLocationModel(eID, idstr, str);
        break;
    }
    case MSG_ISLAND_LOAD_GEO: {
        // from sea
        cFoamDir = message.String();
        cModelsDir = message.String();
        cModelsID = message.String();
        auto *atlas = AttributesPointer ? AttributesPointer->GetAttributeClass("SeaAtlas") : nullptr;
        if (atlas)
        {
            const auto *directory = static_cast<const char *>(atlas->GetAttribute("depth_directory"));
            const auto *name = static_cast<const char *>(atlas->GetAttribute("depth_name"));
            if (!directory || !*directory || !name || !*name)
                throw std::runtime_error("SEA_ATLAS_DEPTH: missing prepared depth identity; reinstall matching sea assets");
            if (!Mount(cModelsID, cModelsDir, nullptr))
                throw std::runtime_error("SEA_ATLAS_MODEL: missing physical body; reinstall matching sea assets");
            CreateHeightMap(directory, name, true);
        }
        else
        {
            Mount(cModelsID, cModelsDir, nullptr);
            CreateHeightMap(cFoamDir, cModelsID);
        }
        // CreateShadowMap(cModelsDir, cModelsID);
    }
    break;
    case MSG_ISLAND_START: // from location
        CreateHeightMap(cModelsDir, cModelsID);
        // CreateShadowMap(cModelsDir, cModelsID);
        break;
    case MSG_SEA_REFLECTION_DRAW:
        bDrawReflections = true;
        Realize(0);
        bDrawReflections = false;
        break;
    case MSG_MODEL_SET_MAX_VIEW_DIST:
        maxViewDistance = message.Float();
#ifdef STORM_METAL_RENDERER_CONSUMERS
        core.Send_Message(model_id, "lf", MSG_MODEL_SET_MAX_VIEW_DIST, 0.f);
#else
        core.Send_Message(model_id, "lf", MSG_MODEL_SET_MAX_VIEW_DIST, maxViewDistance);
#endif
        break;
    }
    return 1;
}

inline float ISLAND::GetShadowTemp(int32_t iX, int32_t iZ)
{
    if (iX >= 0 && iX < DMAP_SIZE && iZ >= 0 && iZ < DMAP_SIZE)
        return static_cast<float>(mzShadow.Get(iX, iZ)) / 255.0f;
    return 1.0f;
}

bool ISLAND::GetShadow(float x, float z, float *fRes)
{
    float fX, fZ;
    if (regionRotated)
    {
        const auto local = regionInverse.Point(CVECTOR(x, 0.f, z)) - regionLocalCenter;
        fX = local.x / fShadowMapStep;
        fZ = local.z / fShadowMapStep;
    }
    else
    {
        fX = (x - vBoxCenter.x) / fShadowMapStep;
        fZ = (z - vBoxCenter.z) / fShadowMapStep;
    }

    *fRes = GetShadowTemp(ftoi(fX) + mzShadow.GetSizeX() / 2, ftoi(fZ) + mzShadow.GetSizeX() / 2);

    return true;
}

void ISLAND::AddLocationModel(entid_t eid, const std::string_view &pIDStr, const std::string_view &pDir)
{
    Assert(!pDir.empty() && !pIDStr.empty());
    bForeignModels = true;
    if (auto *model = core.GetEntityPointer(eid); model && model->AttributesPointer)
        model->AttributesPointer->SetAttribute("PhonkWorldKey", pIDStr);
    cModelsDir = pDir;
    cModelsID = pIDStr;
    core.AddToLayer(ISLAND_TRACE, eid, 10);
    traceModels.push_back(eid);
}

inline float ISLAND::GetDepthNoCheck(uint32_t iX, uint32_t iZ)
{
    // if (!mzDepth.isLoaded()) return HMAP_MAXHEIGHT;

    /*BYTE byHeight = mzDepth.Get(iX,iZ);
    if (byHeight == HMAP_EMPTY) return HMAP_MAXHEIGHT;
    float fHeight = float(HMAP_MAXHEIGHT / HMAP_NUMBERS * (float(byHeight) - HMAP_START) );
    return fHeight;*/

    return fDepthHeight[mzDepth.Get(iX, iZ)];
}

inline float ISLAND::GetDepthCheck(uint32_t iX, uint32_t iZ)
{
    // if (iX>=iDMapSize) iX = iDMapSize - 1;
    // if (iZ>=iDMapSize) iZ = iDMapSize - 1;
    return GetDepthNoCheck(iX, iZ);
}

bool ISLAND::Check2DBoxDepth(CVECTOR vPos, CVECTOR vSize, float fAngY, float fMinDepth)
{
    for (const auto id : residentRegions) if (auto *region = Region(id))
        if (!region->siblingSuppressed &&
            region->IsWithinRange(vPos, std::sqrt(vSize.x * vSize.x + vSize.z * vSize.z)) &&
            region->Check2DBoxDepth(vPos, vSize, fAngY, fMinDepth)) return true;
    if (siblingSuppressed || (!model_id && !bForeignModels)) return false;
    if (!residentRegions.empty() && !IsWithinRange(vPos, std::sqrt(vSize.x * vSize.x + vSize.z * vSize.z))) return false;
    // if (!mzDepth.isLoaded()) return false;

    const float fCos = cosf(fAngY), fSin = sinf(fAngY);
    for (float z = -vSize.z / 2.0f; z < vSize.z / 2.0f; z += fStepDZ)
        for (float x = -vSize.x / 2.0f; x < vSize.x / 2.0f; x += fStepDX)
        {
            float fDepth, xx = x, zz = z;
            RotateAroundY(xx, zz, fCos, fSin);
            LocalDepth(vPos.x + xx, vPos.z + zz, &fDepth);
            if (fDepth > fMinDepth)
                return true;
        }
    return false;
}

bool ISLAND::GetDepthFast(float x, float z, float *fRes)
{
    float depth = -50.f;
    bool found = LocalDepth(x, z, &depth);
    for (const auto id : residentRegions) if (auto *region = Region(id))
    {
        float other = -50.f;
        if (region->LocalDepth(x, z, &other)) { depth = found ? std::max(depth, other) : other; found = true; }
    }
    if (fRes) *fRes = depth;
    return found;
}

bool ISLAND::LocalDepth(float x, float z, float *fRes)
{
    if (siblingSuppressed || (!model_id && !bForeignModels)) { if (fRes) *fRes = -50.f; return false; }
    // if (!mzDepth.isLoaded()) { if (fRes) *fRes = -50.0f; return false; }
    CVECTOR extent = vRealBoxSize;
    if (regionRotated)
    {
        const auto local = regionInverse.Point(CVECTOR(x, 0.f, z)) - regionLocalCenter;
        x = local.x; z = local.z;
        extent = regionLocalExtent;
    }
    else
    {
        x -= vBoxCenter.x;
        z -= vBoxCenter.z;
    }
    if (fabsf(x) >= extent.x || fabsf(z) >= extent.z)
    // if (x < -vRealBoxSize.x || z < -vRealBoxSize.z || x > vRealBoxSize.x || z > vRealBoxSize.z)
    {
        *fRes = -50.0f;
        return false;
    }

    const float fX = (x * fStep1divDX) + static_cast<float>(iDMapSize >> 1);
    const float fZ = (z * fStep1divDZ) + static_cast<float>(iDMapSize >> 1);
    const int32_t maxIdx = static_cast<int32_t>(iDMapSize) - 1;

    *fRes = GetDepthNoCheck(static_cast<uint32_t>(std::clamp(ftoi(fX), 0, maxIdx)),
                            static_cast<uint32_t>(std::clamp(ftoi(fZ), 0, maxIdx)));
    return true;
}

bool ISLAND::CheckDepthCollision(const CVECTOR &previous, const CVECTOR &next, float broadDepth, float minDepth)
{
    for (const auto id : residentRegions) if (auto *region = Region(id))
        if (region->LocalDepthCollision(previous, next, broadDepth, minDepth)) return true;
    return LocalDepthCollision(previous, next, broadDepth, minDepth);
}

bool ISLAND::LocalDepthCollision(const CVECTOR &previous, const CVECTOR &next, float broadDepth, float minDepth)
{
    float coarseDepth;
    if (!LocalDepth(next.x, next.z, &coarseDepth) || coarseDepth < broadDepth)
        return false;

    // Distant islands are lowered for rendering. Their current geometry is not
    // authoritative for physics until that decorative displacement is gone.
    if (fCurrentImmersion != 0.0f)
        return true;

    // The raster is only a broad phase: it can still contain coastlines that
    // were removed from this model. Contact needs an actual mesh witness.
    CVECTOR surface(next.x, 0.0f, next.z);
    const CVECTOR bottom(next.x, -500.0f, next.z + 0.001f);
    const float hit = LocalTrace(surface, bottom);
    const bool exact = std::isfinite(hit) && hit >= 0.0f && hit <= 1.0f;
    if (!exact)
    {
        // A removed or absent surface cannot turn a stale raster cell into a
        // wall. Still catch a real surface crossed during this movement.
        const float dx = next.x - previous.x, dz = next.z - previous.z;
        if (dx * dx + dz * dz <= 0.000001f) return ActivateCamomileTrace(surface);
        const int levels = minDepth == 0.0f ? 1 : 2;
        for (int level = 0; level < levels; ++level)
        {
            const float y = level == 0 ? 0.0f : minDepth;
            const float crossing = LocalTrace(CVECTOR(previous.x, y, previous.z),
                                              CVECTOR(next.x, y, next.z));
            if (std::isfinite(crossing) && crossing >= 0.0f && crossing <= 1.0f) return true;
        }
        return false;
    }
    if (exact && (!std::isfinite(minDepth) || -500.0f * hit >= minDepth))
        return true;

    // A deep endpoint must not erase a crossing of a thin wall during this step.
    const float dx = next.x - previous.x, dz = next.z - previous.z;
    if (dx * dx + dz * dz > 0.000001f)
    {
        const int levels = minDepth == 0.0f ? 1 : 2;
        for (int level = 0; level < levels; ++level)
        {
            const float y = level == 0 ? 0.0f : minDepth;
            const float crossing = LocalTrace(CVECTOR(previous.x, y, previous.z), CVECTOR(next.x, y, next.z));
            if (!std::isfinite(crossing) || crossing <= 1.0f)
                return true;
        }
    }

    // Reuse the height-map generator's inside-solid classification.
    return ActivateCamomileTrace(surface);
}

bool ISLAND::GetGroundDepth(float x, float z, float keelY, float &depth)
{
    bool found = LocalGroundDepth(x, z, keelY, depth);
    for (const auto id : residentRegions) if (auto *region = Region(id))
    {
        float other;
        if (region->LocalGroundDepth(x, z, keelY, other)) { depth = found ? std::max(depth, other) : other; found = true; }
    }
    return found;
}

bool ISLAND::LocalGroundDepth(float x, float z, float keelY, float &depth)
{
    if (!LocalDepth(x, z, &depth))
        return false;
    // The bounded ray cannot prove clearance at or below its endpoint.
    if (!std::isfinite(keelY) || keelY <= -500.f || !std::isfinite(depth) ||
        depth < keelY || fCurrentImmersion != 0.0f)
        return true;
    CVECTOR surface(x, 0.0f, z);
    const CVECTOR bottom(x, -500.0f, z + 0.001f);
    const float hit = LocalTrace(surface, bottom);
    const bool shoreHit = std::isfinite(hit) && hit >= 0.0f && hit <= 1.0f;
    float prior = depth;
    if (shoreHit)
    {
        const float exactDepth = -500.0f * hit;
        if (exactDepth >= keelY || !ActivateCamomileTrace(surface))
            prior = exactDepth;
    }
#ifdef STORM_METAL_SHIP_HULL_DAMAGE
    TRIANGLE triangle;
    const auto bed = seabed_collision::traceModel(seabed_id, surface, bottom, triangle);
    if (bed.state == seabed_collision::GroundRayState::unavailable)
    {
        // Do not accept a partial hit as nearest when another node is unavailable.
        seabed_collision::reportGroundUnavailable(seabed_id);
        depth = prior;
        return true;
    }
    const float shore = shoreHit ? prior : -500.f;
    depth = bed.state == seabed_collision::GroundRayState::hit ?
        std::max(shore, -500.f * bed.fraction) : shore;
#else
    // Without the indexed seabed owner, retain the existing result.
    depth = prior;
#endif
    return true;
}

bool ISLAND::GetDepth(float x, float z, float *fRes)
{
    return GetDepthFast(x, z, fRes);
}

bool ISLAND::ActivateCamomileTrace(CVECTOR &vSrc)
{
    const float fRadius = 100.0f;
    const int32_t iNumPetal = 8;
    int32_t iNumInner = 0;

    for (int32_t i = 0; i < iNumPetal; i++)
    {
        TRIANGLE trg;
        CVECTOR vDst, vCross;
        float fAng, fCos, fSin, fRes;

        fAng = static_cast<float>(i) / static_cast<float>(iNumPetal) * PIm2;
        fCos = cosf(fAng);
        fSin = sinf(fAng);

        vDst = vSrc + CVECTOR(fCos * fRadius, 0.0f, fSin * fRadius);
        fRes = LocalTrace(vSrc, vDst);
        if (fRes > 1.0f)
            continue;
        auto *pEnt = static_cast<MODEL *>(core.GetEntityPointer(pCollide->GetObjectID()));
        Assert(pEnt);
        pEnt->GetCollideTriangle(trg);
        vCross = !((trg.vrt[1] - trg.vrt[0]) ^ (trg.vrt[2] - trg.vrt[0]));
        fRes = vCross | (!(vDst - vSrc));
        if (fRes > 0.0f)
            iNumInner++;
        if (iNumInner > 1)
            return true;
    }

    return false;
}

void ISLAND::CalcBoxParameters(CVECTOR &_vBoxCenter, CVECTOR &_vBoxSize)
{
    GEOS::INFO ginfo;
    float x1 = 1e+8f, x2 = -1e+8f, z1 = 1e+8f, z2 = -1e+8f;

    std::vector<entid_t> domainModels;
    if (!bForeignModels && model_id)
    {
        domainModels.push_back(model_id);
        if (seabed_id)
            domainModels.push_back(seabed_id);
    }
    else
    {
        domainModels = traceModels;
        if (seabed_id && std::find(domainModels.begin(), domainModels.end(), seabed_id) == domainModels.end())
            domainModels.push_back(seabed_id);
    }

    for (auto ent_id : domainModels)
    {
        MODEL *pM = static_cast<MODEL *>(core.GetEntityPointer(ent_id));
        if (pM == nullptr)
            continue;

        uint32_t i = 0;
        while (true)
        {
            NODE *pN = pM->GetNode(i);
            i++;
            if (!pN)
                break;
            pN->geo->GetInfo(ginfo);
            CVECTOR vGlobPos = pN->glob_mtx.Pos();
            const CVECTOR vBC = vGlobPos + CVECTOR(ginfo.boxcenter.x, 0.0f, ginfo.boxcenter.z);
            const CVECTOR vBS = CVECTOR(ginfo.boxsize.x, 0.0f, ginfo.boxsize.z) / 2.0f;
            if (vBC.x - vBS.x < x1)
                x1 = vBC.x - vBS.x;
            if (vBC.x + vBS.x > x2)
                x2 = vBC.x + vBS.x;
            if (vBC.z - vBS.z < z1)
                z1 = vBC.z - vBS.z;
            if (vBC.z + vBS.z > z2)
                z2 = vBC.z + vBS.z;
        }
    }
    if (x1 > x2 || z1 > z2)
    {
        _vBoxCenter = CVECTOR(0.0f, 0.0f, 0.0f);
        _vBoxSize = CVECTOR(0.0f, 0.0f, 0.0f);
        return;
    }
    _vBoxCenter = CVECTOR((x1 + x2) / 2.0f, 0.0f, (z1 + z2) / 2.0f);
    _vBoxSize = CVECTOR(x2 - x1, 0.0f, z2 - z1);
}

bool ISLAND::CreateShadowMap(char *pDir, char *pName)
{
    auto *const pWeather =
        static_cast<WEATHER_BASE *>(core.GetEntityPointer(core.GetEntityId("Weather")));
    if (pWeather == nullptr)
    {
        throw std::runtime_error("No found WEATHER entity!");
    }

    const std::filesystem::path path =
        std::filesystem::path() / "resource" / "foam" / pDir / to_string(AttributesPointer->GetAttribute("LightingPath"));
    const std::string fileName = path.string() + pName + ".tga";

    fShadowMapSize = 2.0f * Max(vRealBoxSize.x, vRealBoxSize.z) + 1024.0f;
    fShadowMapStep = fShadowMapSize / DMAP_SIZE;

    if (mzShadow.Load(fileName + ".zap"))
    {
        return true;
    }

    // try to load tga file
    auto fileS = fio->_CreateFile(fileName.c_str(), std::ios::binary | std::ios::in);
    if (fileS.is_open())
    {
        TGA_H tga_head;

        fio->_ReadFile(fileS, &tga_head, sizeof(tga_head));
        const uint32_t dwSize = tga_head.width;
        pShadowMap = new uint8_t[dwSize * dwSize];
        fio->_ReadFile(fileS, pShadowMap, dwSize * dwSize);
        fio->_CloseFile(fileS);

        mzShadow.DoZip(pShadowMap, dwSize);
        mzShadow.Save(fileName + ".zap");
        STORM_DELETE(pShadowMap);
        return true;
    }

    pShadowMap = new uint8_t[DMAP_SIZE * DMAP_SIZE];

    float fX, fZ;
    uint32_t x, z;
    CVECTOR vSun;
    pWeather->GetVector(whv_sun_pos, &vSun); // CVECTOR(15000.0f, 2000.0f, 15000.0f);
    vSun = 100000.0f * !vSun;

    for (fZ = -fShadowMapSize / 2.0f, z = 0; fZ < fShadowMapSize / 2.0f; fZ += fShadowMapStep, z++)
        for (fX = -fShadowMapSize / 2.0f, x = 0; fX < fShadowMapSize / 2.0f; fX += fShadowMapStep, x++)
        {
            // uint32_t x = uint32_t((fX + fShadowMapSize / 2.0f) / fShadowMapStep);
            // uint32_t z = uint32_t((fZ + fShadowMapSize / 2.0f) / fShadowMapStep);
            // if (x == 774) _asm int 3
            CVECTOR vSrc = CVECTOR(fX, 2.0f, fZ) + vBoxCenter;
            CVECTOR vDst = vSrc + vSun;
            float fRes = Trace(vSrc, vDst);
            pShadowMap[x + z * DMAP_SIZE] = 255;
            if (fRes <= 1.0f)
            {
                const float fLen = sqrtf(~(vSun - vSrc)) * fRes;
                const float fValue = Bring2Range(50.0f, 254.0f, 0.0f, 500.0f, fLen);
                pShadowMap[x + z * DMAP_SIZE] = static_cast<uint8_t>(fValue);
            }
            if (GetDepthFast(vSrc.x, vSrc.z, &fRes))
            {
                if (fRes >= -0.001f)
                {
                    pShadowMap[x + z * DMAP_SIZE] = 0;
                }
            }
        }

    SaveTga8((char *)fileName.c_str(), pShadowMap, DMAP_SIZE, DMAP_SIZE);

    Blur8(&pShadowMap, DMAP_SIZE);
    Blur8(&pShadowMap, DMAP_SIZE);
    Blur8(&pShadowMap, DMAP_SIZE);
    Blur8(&pShadowMap, DMAP_SIZE);

    mzShadow.DoZip(pShadowMap, DMAP_SIZE);
    mzShadow.Save(fileName + ".zap");

    STORM_DELETE(pShadowMap);

    return true;
}

void ISLAND::Blur8(uint8_t **pBuffer, uint32_t dwSize)
{
    uint32_t x, z;
    uint8_t *pNewBuffer = new uint8_t[dwSize * dwSize];
    const uint32_t dwMask = dwSize - 1;
    // do blur for shadow map
    for (z = 0; z < dwSize; z++)
        for (x = 0; x < dwSize; x++)
        {
            uint32_t dwRes = (*pBuffer)[z * dwSize + x];
            dwRes += (*pBuffer)[((z + 0) & dwMask) * dwSize + ((x + 1) & dwMask)];
            dwRes += (*pBuffer)[((z + 1) & dwMask) * dwSize + ((x + 1) & dwMask)];
            dwRes += (*pBuffer)[((z + 1) & dwMask) * dwSize + ((x + 0) & dwMask)];
            dwRes += (*pBuffer)[((z + 1) & dwMask) * dwSize + ((x - 1) & dwMask)];
            dwRes += (*pBuffer)[((z + 0) & dwMask) * dwSize + ((x - 1) & dwMask)];
            dwRes += (*pBuffer)[((z - 1) & dwMask) * dwSize + ((x - 1) & dwMask)];
            dwRes += (*pBuffer)[((z - 1) & dwMask) * dwSize + ((x + 0) & dwMask)];
            dwRes += (*pBuffer)[((z - 1) & dwMask) * dwSize + ((x + 1) & dwMask)];
            dwRes /= 9;

            pNewBuffer[z * dwSize + x] = static_cast<uint8_t>(dwRes);
        }

    STORM_DELETE(*pBuffer);
    *pBuffer = pNewBuffer;
}

bool ISLAND::CreateHeightMap(const std::string_view &pDir, const std::string_view &pName, bool preparedAtlas)
{
    TGA_H tga_head;
    char str_tmp[256];

    std::filesystem::path path = std::filesystem::path() / "resource" / "foam" / pDir / pName;
    std::string fileName = path.string() + ".tga";
    std::string iniName = path.string() + ".ini";

    // calc center and size
    CalcBoxParameters(vBoxCenter, vRealBoxSize);
    const float padX = std::max(50.0f, std::ceil(vRealBoxSize.x / 1024.0f));
    const float padZ = std::max(50.0f, std::ceil(vRealBoxSize.z / 1024.0f));
    vBoxSize = vRealBoxSize + CVECTOR(padX, 0.0f, padZ);

    rIsland.x1 = vBoxCenter.x - vBoxSize.x / 2.0f;
    rIsland.y1 = vBoxCenter.z - vBoxSize.z / 2.0f;
    rIsland.x2 = vBoxCenter.x + vBoxSize.x / 2.0f;
    rIsland.y2 = vBoxCenter.z + vBoxSize.z / 2.0f;

    bool bLoad = mzDepth.Load(fileName + ".zap");

    if (!bLoad)
    {
        auto fileS = fio->_CreateFile(fileName.c_str(), std::ios::binary | std::ios::in);
        if (fileS.is_open())
        {
            fio->_ReadFile(fileS, &tga_head, sizeof(tga_head));
            iDMapSize = tga_head.width;
            pDepthMap = new uint8_t[iDMapSize * iDMapSize];
            fio->_ReadFile(fileS, pDepthMap, iDMapSize * iDMapSize);
            fio->_CloseFile(fileS);

            mzDepth.DoZip(pDepthMap, iDMapSize);
            mzDepth.Save(fileName + ".zap");
            STORM_DELETE(pDepthMap);
            bLoad = true;
        }
    }

    if (bLoad)
    {
        iDMapSize = mzDepth.GetSizeX();
        if (preparedAtlas && iDMapSize != DMAP_SIZE)
            throw std::runtime_error("SEA_ATLAS_DEPTH: invalid prepared grid size: " + fileName);
        for (iDMapSizeShift = 0; iDMapSizeShift < 30; iDMapSizeShift++)
            if (static_cast<uint32_t>(1 << iDMapSizeShift) == iDMapSize)
                break;
        fStepDX = vBoxSize.x / static_cast<float>(iDMapSize);
        fStepDZ = vBoxSize.z / static_cast<float>(iDMapSize);

        fStep1divDX = 1.0f / fStepDX;
        fStep1divDZ = 1.0f / fStepDZ;

        vBoxSize /= 2.0f;
        vRealBoxSize /= 2.0f;

        auto pI = fio->OpenIniFile(iniName.c_str());
        if (preparedAtlas && !pI)
            throw std::runtime_error("SEA_ATLAS_DEPTH: missing prepared navigation metadata: " + iniName);
        if (!pI)
        {
            // Legacy cache without metadata: keep the loaded depth, skip the check.
            core.Trace("Island: missing depth metadata %s", iniName.c_str());
            return true;
        }

        CVECTOR vTmpBoxCenter, vTmpBoxSize;
        pI->ReadString("Main", "vBoxCenter", str_tmp, sizeof(str_tmp) - 1, "1.0,1.0,1.0");
        sscanf(str_tmp, "%f,%f,%f", &vTmpBoxCenter.x, &vTmpBoxCenter.y, &vTmpBoxCenter.z);
        pI->ReadString("Main", "vBoxSize", str_tmp, sizeof(str_tmp) - 1, "1.0,1.0,1.0");
        sscanf(str_tmp, "%f,%f,%f", &vTmpBoxSize.x, &vTmpBoxSize.y, &vTmpBoxSize.z);
        if (~(vTmpBoxCenter - vBoxCenter) > 0.1f)
        {
            if (preparedAtlas)
                throw std::runtime_error("SEA_ATLAS_DEPTH: body/grid centre differs: " + iniName);
            core.Trace("Island: vBoxCenter not equal, foam error: %s, distance = %.3f", iniName.c_str(),
                       sqrtf(~(vTmpBoxCenter - vBoxCenter)));
            core.Trace("vBoxCenter = %f,%f,%f", vBoxCenter.x, vBoxCenter.y, vBoxCenter.z);
        }
        if (~(vTmpBoxSize - vBoxSize) > 0.1f)
        {
            if (preparedAtlas)
                throw std::runtime_error("SEA_ATLAS_DEPTH: body/grid extent differs: " + iniName);
            core.Trace("Island: vBoxSize not equal, foam error: %s", iniName.c_str());
            core.Trace("vBoxSize = %f,%f,%f", vBoxSize.x, vBoxSize.y, vBoxSize.z);
        }

        if (preparedAtlas)
        {
            if (!AIPath.LoadPrepared((path.string() + ".aifg").c_str()))
                throw std::runtime_error("SEA_ATLAS_DEPTH: prepared route table missing or invalid; reinstall matching sea assets: " + path.string());
        }
        else
        {
            AIPath.Load(*pI);
            AIPath.BuildTable();
        }

        return true;
    }

    if (preparedAtlas)
        throw std::runtime_error("SEA_ATLAS_DEPTH: prepared grid missing; reinstall matching sea assets: " + fileName);
    core.Trace("WARN: FOAM: Can't find foam: %s", fileName.c_str());

    int32_t iTestSize = static_cast<int32_t>(vBoxSize.x / 1.5f);
    // fixed maximum depth map to 1024 size!!!!!!!
    iDMapSizeShift = 11;
    // for (iDMapSizeShift=0;iDMapSizeShift<10;iDMapSizeShift++) if ((1<<iDMapSizeShift) >= iTestSize) break;
    iDMapSize = (1 << iDMapSizeShift);

    fStepDX = vBoxSize.x / static_cast<float>(iDMapSize);
    fStepDZ = vBoxSize.z / static_cast<float>(iDMapSize);

    fStep1divDX = 1.0f / fStepDX;
    fStep1divDZ = 1.0f / fStepDZ;

    pDepthMap = new uint8_t[iDMapSize * iDMapSize];

    float fEarthPercent = 0.0f;
    float fX, fZ;

    for (fZ = 0; fZ < static_cast<float>(iDMapSize); fZ += 1.0f)
    {
        if ((static_cast<int32_t>(fZ) & 127) == 127)
            core.Trace("Z = %.0f", fZ);
        for (fX = 0; fX < static_cast<float>(iDMapSize); fX += 1.0f)
        {
            int32_t iIdx = static_cast<int32_t>(fX) + static_cast<int32_t>(fZ) * iDMapSize;
            pDepthMap[iIdx] = 255;
            float fXX = (fX - static_cast<float>(iDMapSize) / 2.0f) * fStepDX;
            float fZZ = (fZ - static_cast<float>(iDMapSize) / 2.0f) * fStepDZ;
            CVECTOR vSrc(fXX, 0.0f, fZZ), vDst(fXX, -500.0f, fZZ + 0.001f);
            vSrc += vBoxCenter;
            vDst += vBoxCenter;
            float fRes = Trace(vSrc, vDst);
            Assert(isnan(fRes) == false);
            if (fRes <= 1.0f) // island ocean floor exist
            {
                float fHeight = sqrtf(~(fRes * (vDst - vSrc)));
                if (fHeight > -HMAP_MAXHEIGHT)
                {
                    fHeight = -HMAP_MAXHEIGHT;
                }
                // Activate camomile trace!
                if (ActivateCamomileTrace(vSrc))
                    pDepthMap[iIdx] = static_cast<uint8_t>(HMAP_START);
                else
                    pDepthMap[iIdx] = static_cast<unsigned char>(
                        (HMAP_START + static_cast<float>(HMAP_NUMBERS) * fHeight / -HMAP_MAXHEIGHT));
            }
            else // check for up direction
            {
                vSrc = CVECTOR(fXX, 0.0f, fZZ);
                vDst = CVECTOR(fXX, 1500.0f, fZZ + 0.001f);
                vSrc += vBoxCenter;
                vDst += vBoxCenter;
                float fRes = Trace(vSrc, vDst);
                if (fRes <= 1.0f || ActivateCamomileTrace(vSrc))
                {
                    pDepthMap[iIdx] = static_cast<uint8_t>(HMAP_START);
                }
            }
            if (pDepthMap[iIdx] == static_cast<uint8_t>(HMAP_START))
                fEarthPercent += 1.0f;
        }
    }

    vBoxSize /= 2.0f;
    vRealBoxSize /= 2.0f;

    SaveTga8((char *)fileName.c_str(), pDepthMap, iDMapSize, iDMapSize);

    mzDepth.DoZip(pDepthMap, iDMapSize);
    mzDepth.Save(fileName + ".zap");
    STORM_DELETE(pDepthMap);

    auto pI = fio->OpenIniFile(iniName.c_str());
    if (!pI)
    {
        pI = fio->CreateIniFile(iniName.c_str(), false);
        // A read-only or missing foam folder only loses the cache metadata;
        // the depth map is already built in memory, so never dereference null.
        if (!pI)
        {
            core.Trace("Island: can't create depth metadata %s", iniName.c_str());
            return true;
        }
    }
    char str[512];
    pI->WriteString("Main", "DepthFile", (char *)fileName.c_str());
    sprintf_s(str, "%f,%f,%f", vBoxCenter.x, vBoxCenter.y, vBoxCenter.z);
    pI->WriteString("Main", "vBoxCenter", str);
    sprintf_s(str, "%f,%f,%f", vBoxSize.x, vBoxSize.y, vBoxSize.z);
    pI->WriteString("Main", "vBoxSize", str);

    return true;
}

bool ISLAND::SaveTga8(char *fname, uint8_t *pBuffer, uint32_t dwSizeX, uint32_t dwSizeY)
{
    TGA_H tga_head{};

    tga_head.type = 3;
    tga_head.width = static_cast<uint16_t>(dwSizeX);
    tga_head.height = static_cast<uint16_t>(dwSizeY);
    tga_head.bpp = 8;
    tga_head.attr8 = 8;

    auto fileS = fio->_CreateFile(fname, std::ios::binary | std::ios::out);
    if (!fileS.is_open())
    {
        core.Trace("Island: Can't create island file! %s", fname);
        return false;
    }
    fio->_WriteFile(fileS, &tga_head, sizeof(tga_head));
    fio->_WriteFile(fileS, pBuffer, dwSizeX * dwSizeY);
    fio->_CloseFile(fileS);

    return true;
}

bool ISLAND::Mount(const std::string_view &fname, const std::string_view &fdir, entid_t *eID)
{
    // std::string        sRealFileName;
    // std::string sModelPath, sLightPath;

    Uninit();

    SetName(fname);

    const std::filesystem::path path = std::filesystem::path() / fdir / fname;
    const std::string pathStr = path.string();
    // MessageBoxA(NULL, (LPCSTR)path.c_str(), "", MB_OK); //~!~
    // sRealFileName.Format("%s\\%s", fdir, fname); sRealFileName.CheckPath();

    //switch dynamic light on/off + diag message if you need  --->
    dynamicLightsOn = AttributesPointer->GetAttributeAsDword("dynamicLightsOn", 0);
    //core.Trace("ISLAND: island %s, dynamicLightsOn = %d", std::string(fname).c_str(), dynamicLightsOn);
    // <---

    model_id = core.CreateEntity("MODELR");
    core.Send_Message(model_id,"lsl",MSG_MODEL_PREPARE_ENVIRONMENT_LIGHTING,
        static_cast<const char*>(AttributesPointer->GetAttribute("LightingPath")),
        int32_t(AttributesPointer->GetAttributeAsDword("LightingDay",1)!=0));
    core.Send_Message(model_id,"l",MSG_MODEL_COMMIT_ENVIRONMENT_LIGHTING);
    const auto loaded = core.Send_Message(model_id, "ls", MSG_MODEL_LOAD_GEO, pathStr.c_str());
    if (!loaded && AttributesPointer && AttributesPointer->GetAttributeClass("SeaAtlas"))
        throw std::runtime_error("SEA_ATLAS_MODEL: physical body missing; reinstall matching sea assets: " + pathStr);

    // extract subobject(sea_bed) to another model
    auto *pModel = static_cast<MODEL *>(core.GetEntityPointer(model_id));
    NODE *pNode = pModel->FindNode(SEA_BED_NODE_NAME);
    if (pNode)
        seabed_id = pNode->Unlink2Model();
    else if (AttributesPointer && AttributesPointer->GetAttributeClass("SeaAtlas"))
        throw std::runtime_error("SEA_ATLAS_MODEL: prepared body has no seabed; reinstall matching sea assets: " + pathStr);
    else
        core.Trace("Island: island %s has no sea bed, check me!", std::string(fname).c_str());

    core.AddToLayer(ISLAND_TRACE, model_id, 10);
    core.AddToLayer(ISLAND_TRACE, seabed_id, 10);
    // Exclude underwater seabed from collision trace models so cannonballs and ships never hit underwater sea floor
    traceModels = {model_id};
    core.AddToLayer(RAIN_DROPS, model_id, 100);

    auto *pSeaBedModel = static_cast<MODEL *>(core.GetEntityPointer(seabed_id));

    mIslandOld = pModel->mtx;
    if (pSeaBedModel)
        mSeaBedOld = pSeaBedModel->mtx;

    /*sModelPath.Format("islands\\%s\\", fname); sModelPath.CheckPath();
    core.Send_Message(lighter_id, "ss", "ModelsPath", (char*)sModelPath);
    sLightPath.Format("%s", AttributesPointer->GetAttribute("LightingPath")); sLightPath.CheckPath();
    core.Send_Message(lighter_id, "ss", "LightPath", (char*)sLightPath);*/

    const auto lighter_id = core.GetEntityId("lighter");
    core.Send_Message(lighter_id, "ssi", "AddModel", std::string(fname).c_str(), model_id);
    const std::string sSeaBedName = std::string(fname) + "_seabed";
    core.Send_Message(lighter_id, "ssi", "AddModel", (char *)sSeaBedName.c_str(), seabed_id);

    fImmersionDistance = AttributesPointer->GetAttributeAsFloat("ImmersionDistance", 3000.0f);
    fImmersionDepth = AttributesPointer->GetAttributeAsFloat("ImmersionDepth", 25.0f);

    // CreateHeightMap(fname);

    // load geometry for reflection and add it to reflection layer

    /*for (uint32_t i=0;i<AIPath.GetNumPoints();i++)
    {
      entid_t eid;
      core.CreateEntity(&eid,"MODELR");
      core.Send_Message(eid,"ls",MSG_MODEL_LOAD_GEO,"mirror");
      core.AddToLayer("sea_realize",eid,10000);
      aSpheres.Add(eid);
    }*/

    // AIFlowGraph::Path * pPath = FindPath(CVECTOR(-10000.0f,0.0f,-10000.0f),CVECTOR(10000.0f,0.0f,10000.0f));
    // STORM_DELETE(pPath);

    return true;
}

float ISLAND::Cannon_Trace(int32_t iBallOwner, const CVECTOR &vSrc, const CVECTOR &vDst)
{
    const float fRes = Trace(vSrc, vDst);
    if (fRes >= 0.0f && fRes <= 1.0f)
    {
        const CVECTOR vTemp = vSrc + fRes * (vDst - vSrc);
        if (vTemp.y >= -1.0f)
            core.Event(BALL_ISLAND_HIT, "lfff", iBallOwner, vTemp.x, vTemp.y, vTemp.z);
    }
    return fRes;
}

float ISLAND::Trace(const CVECTOR &vSrc, const CVECTOR &vDst)
{
    if (residentRegions.empty()) return LocalTrace(vSrc, vDst);
    aggregateTraceModels.clear();
    // 500m margin ensures incoming cannonballs and distant trajectories are never pruned
    if (!siblingSuppressed && RegionIntersects(vSrc, vDst, 500.f))
        aggregateTraceModels.insert(aggregateTraceModels.end(), traceModels.begin(), traceModels.end());
    for (const auto id : residentRegions)
    {
        auto *entity = core.GetEntityPointer(id);
        auto *region = entity && typeid(*entity) == typeid(IslandRegion)
            ? static_cast<ISLAND *>(entity) : dynamic_cast<ISLAND *>(entity);
        if (region && !region->siblingSuppressed && region->RegionIntersects(vSrc, vDst, 500.f))
            aggregateTraceModels.insert(aggregateTraceModels.end(), region->traceModels.begin(), region->traceModels.end());
    }
    if (aggregateTraceModels.empty())
    {
        // Safe fallback: test all available active collision meshes so projectiles never clip into terrain
        if (!siblingSuppressed)
            aggregateTraceModels.insert(aggregateTraceModels.end(), traceModels.begin(), traceModels.end());
        for (const auto id : residentRegions)
            if (auto *r = Region(id); r && !r->siblingSuppressed)
                aggregateTraceModels.insert(aggregateTraceModels.end(), r->traceModels.begin(), r->traceModels.end());
    }
    if (aggregateTraceModels.empty()) return 2.f;
    return pCollide->Trace(aggregateTraceModels, vSrc, vDst, nullptr, 0);
}

float ISLAND::LocalTrace(const CVECTOR &src, const CVECTOR &dst)
{
    return (siblingSuppressed || traceModels.empty()) ? 2.f : pCollide->Trace(traceModels, src, dst, nullptr, 0);
}

// Path section
bool ISLAND::GetMovePoint(CVECTOR &vSrc, CVECTOR &vDst, CVECTOR &vRes)
{
    ISLAND *obstacle = siblingSuppressed ? nullptr : this;
    float nearest = siblingSuppressed ? 2.f : LocalTrace(vSrc, vDst);
    for (const auto id : residentRegions) if (auto *region = Region(id))
    {
        if (region->siblingSuppressed || !region->RegionIntersects(vSrc, vDst)) continue;
        const float hit = region->LocalTrace(vSrc, vDst);
        if (hit < nearest) { nearest = hit; obstacle = region; }
    }
    if (!obstacle) { vRes = vDst; return false; }
    const bool blocked = obstacle->LocalMovePoint(vSrc, vDst, vRes);
    if (blocked && ~(vRes-vDst) == 0.f && AttributesPointer && AttributesPointer->GetAttributeClass("SeaAtlas"))
    {
        // Some authored bodies have no graph, or disconnected native graph
        // components. Reuse the already loaded ocean PTC for that missing
        // detour; never create another graph during sailing.
        const auto resources = core.GetEntityId("WdmStaticResources");
        ATTRIBUTES route(AttributesPointer->GetStringCodec());
        if (resources && core.Send_Message(resources, "saffff", "SeaRoute", &route, vSrc.x, vSrc.z, vDst.x, vDst.z))
        {
            const CVECTOR point(route.GetAttributeAsFloat("x"), .1f, route.GetAttributeAsFloat("z"));
            // Back-search may start outside the conservative far patch. The
            // actual aggregate island trace still admits this physical leg.
            if (~(point-vSrc) > .0001f && Trace(vSrc, point) > 1.f) vRes = point;
        }
    }
    return blocked;
}

bool ISLAND::LocalMovePoint(CVECTOR &vSrc, CVECTOR &vDst, CVECTOR &vRes)
{
    // check for one side
    uint32_t i, j;
    vSrc.y = vDst.y = 0.1f;
    vRes = vDst;

    if ((vSrc.x <= rIsland.x1 && vDst.x <= rIsland.x1) || (vSrc.x >= rIsland.x2 && vDst.x >= rIsland.x2) ||
        (vSrc.z <= rIsland.y1 && vDst.z <= rIsland.y1) || (vSrc.z >= rIsland.y2 && vDst.z >= rIsland.y2))
        return false;

    // one simple trace vSrc - vDst
    if (LocalTrace(vSrc, vDst) >= 1.0f)
        return false;

    CVECTOR vDir = !(vDst - vSrc);

    std::vector<AIFlowGraph::npoint_t> *PointsSrc, *PointsDst;

    PointsSrc = AIPath.GetNearestPoints(vSrc);
    PointsDst = AIPath.GetNearestPoints(vDst);

    const uint32_t dwSizeSrc = ((*PointsSrc).size() > 8) ? 8 : (*PointsSrc).size();
    const uint32_t dwSizeDst = ((*PointsDst).size() > 8) ? 8 : (*PointsDst).size();

    for (i = 0; i < dwSizeDst; i++)
        (*PointsDst)[i].fTemp = LocalTrace(vDst, AIPath.GetPointPos((*PointsDst)[i].dwPnt));

    float fMaxDistance = 1e9f;
    uint32_t dwI = INVALID_ARRAY_INDEX, dwJ;
    for (i = 0; i < dwSizeSrc; i++)
    {
        if (LocalTrace(vSrc, AIPath.GetPointPos((*PointsSrc)[i].dwPnt)) < 1.0f)
            continue;
        const float fDist1 = sqrtf(~(vSrc - AIPath.GetPointPos((*PointsSrc)[i].dwPnt)));
        if (fDist1 < 80.0f)
            continue;
        for (j = 0; j < dwSizeDst; j++)
            if ((*PointsDst)[j].fTemp > 1.0f)
            {
                if (!AIPath.HasPath((*PointsSrc)[i].dwPnt, (*PointsDst)[j].dwPnt)) continue;
                // if (Trace(vDst,AIPath.GetPointPos((*PointsDst)[j].dwPnt)) < 1.0f) continue;
                const float fDist2 = sqrtf(~(vDst - AIPath.GetPointPos((*PointsDst)[j].dwPnt)));
                const float fDistance = AIPath.GetPathDistance((*PointsSrc)[i].dwPnt, (*PointsDst)[j].dwPnt);
                const float fTotalDist = fDistance + fDist1 + fDist2;
                if (fTotalDist < fMaxDistance && fTotalDist > 0.0f)
                {
                    fMaxDistance = fTotalDist;
                    dwI = i;
                    dwJ = j;
                }
            }
    }

    if (INVALID_ARRAY_INDEX != dwI)
        vRes = AIPath.GetPointPos((*PointsSrc)[dwI].dwPnt);

    STORM_DELETE(PointsSrc);
    STORM_DELETE(PointsDst);

    return true;
}

/*AIFlowGraph::VectorPath    * ISLAND::FindPath(CVECTOR & vSrc, CVECTOR & vDst)
{
    AIFlowGraph::VectorPath        * pVPath;

    // check for free path

    // check for one side
    if ((vSrc.x <= rIsland.x1 && vDst.x <= rIsland.x1) || (vSrc.x >= rIsland.x2 && vDst.x >= rIsland.x2) ||
        (vSrc.z <= rIsland.y1 && vDst.z <= rIsland.y1) || (vSrc.z >= rIsland.y2 && vDst.z >= rIsland.y2))
    {
        return null;
    }
    // search to near points
    std::vector<AIFlowGraph::npoint_t> & Points = AIPath.GetNearestPoints(vSrc);
    uint32_t dwPnt1 = Points[0].dwPnt;
    Points = AIPath.GetNearestPoints(vDst);
    uint32_t dwPnt2 = Points[0].dwPnt;

    pVPath = AIPath.GetVectorPath(dwPnt1,dwPnt2);
    if (!pVPath) return null;

    return pVPath;
}
*/
