#include <cstdlib>
#include <cstdio>
#include "shared/sea_observer_listener.hpp"
#include "ai_balls.h"
#include "ocean_floor.hpp"
#include "sea_atlas.hpp"
#include "ai_fort.h"
#include "math_inlines.h"
#include "shared/messages.h"
#include "ship_base.h"
#include "ship_airburst_hull_distance.hpp"
#include "ship_debris_bridge.hpp"
#include "ship_hull_hit_admission.hpp"
#include "../../ship/src/phonk_air_defense.hpp"
#include "ai_ship.h"
#include "sea_base.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <limits>
#include <optional>

namespace
{
// Codes belong to the current script codec, so cache them only for this Execute.
// Keep the same formatting and every write: callbacks can mutate these values.
struct BallAttributeCodes
{
    enum Field { Type, AirburstDistance, BombDistance, HullValid, HullDistance, HullX, HullY, HullZ,
                 Detonated, Fragment, Heated, Energy, SpeedRatio, Penetration, CannonType, Distance, MaxDistance, SurrenderEpoch, Count };
    std::array<uint32_t, Count> codes;

    explicit BallAttributeCodes(ATTRIBUTES &attributes)
    {
        const char *names[] = {"CurrentBallType", "CurrentAirburstDistance", "CurrentBombBlastDistance",
            "CurrentAirburstHullValid", "CurrentAirburstHullDistance", "CurrentAirburstHullX",
            "CurrentAirburstHullY", "CurrentAirburstHullZ", "CurrentAirburstDetonated",
            "CurrentAirburstFragment", "CurrentBallHeated", "CurrentBallMaterialEnergy",
            "CurrentBallSpeedRatio", "CurrentBallPenetration",
            "CurrentBallCannonType", "CurrentBallDistance", "CurrentMaxBallDistance", "CurrentSurrenderEpoch"};
        for (size_t i = 0; i < codes.size(); ++i) codes[i] = attributes.GetStringCodec().Convert(names[i]);
    }

    void Set(ATTRIBUTES &attributes, Field field, uint32_t value) const
    {
        const auto text = std::to_string(value);
        attributes.SetAttribute(codes[field], std::string_view(text));
    }

    void Set(ATTRIBUTES &attributes, Field field, float value) const
    {
        char text[128];
        sprintf_s(text, "%g", value);
        attributes.SetAttribute(codes[field], std::string_view(text));
    }
};

bool BombContactDetonates(bool liveShip)
{
    return liveShip || (std::rand() & 1) == 0;
}

// SEA's five-sample broadphase returns a submerged sample. Refine its first
// bracket so small blasts originate at the wave, not below the visible splash.
float BombWaterTrace(CANNON_TRACE_BASE *sea, const CVECTOR &src, const CVECTOR &dst)
{
    if (!sea) return 2.0f;
    float hi = sea->Trace(src, dst);
    if (hi > 1.0f || hi <= 0.0f) return hi;
    float lo = std::max(0.0f, hi-0.25f);
    auto *waves = static_cast<SEA_BASE *>(sea);
    for (int step = 0; step < 12; ++step)
    {
        const float middle = (lo+hi)*0.5f;
        const CVECTOR point = src+(dst-src)*middle;
        if (waves->WaveXZ(point.x, point.z) > point.y) hi = middle;
        else lo = middle;
    }
    return hi;
}

float CannonShotMass(uint32_t cannonType)
{
    // The script event returns this same Cannon[type] object. Its caliber is
    // shot pounds; Cannon.Weight is gun weight and BALL_TYPE.Weight is unset.
    auto *cannons = static_cast<VDATA *>(core.GetScriptVariable("Cannon"));
    if (!cannons || !cannons->IsArray() || cannonType >= cannons->GetElementsNum()) return 0.0f;
    auto *cannon = cannons->GetAClass(cannonType);
    const float pounds = cannon ? cannon->GetAttributeAsFloat("caliber") : 0.0f;
    return std::isfinite(pounds) && pounds > 0.0f ? pounds * 0.45359237f : 0.0f;
}

CVECTOR BallWorldVelocity(const BALL_PARAMS &ball, float time, float timeRate)
{
    // Derivative of Execute's trajectory, in game seconds. Do not divide the
    // swept chord by wall time: pause/time compression must not change energy.
    const float x = ball.fSpeedV0 * ball.fCosAngle;
    const float y = ball.fSpeedV0 * ball.fSinAngle - AIHelper::fGravity * time;
    const float c = cosf(ball.fRawAng), s = sinf(ball.fRawAng);
    const float projectedX = x * c + y * s;
    const float projectedY = (-x * s + y * c) * ball.fHeightMultiply;
    CVECTOR velocity(0.0f, projectedX * s + projectedY * c, projectedX * c - projectedY * s);
    RotateAroundY(velocity.x, velocity.z, ball.fDirX, ball.fDirZ);
    return velocity * timeRate;
}

CVECTOR BallCurrentVelocity(const BALL_PARAMS &ball, float timeRate)
{
    if (ball.waterEntered || ball.launchedUnderwater) return ball.waterVel * timeRate;
    if (ball.airVelReady) return ball.airVel * timeRate;
    return BallWorldVelocity(ball, ball.fTime, timeRate);
}

uint32_t HashBallEntry(const BALL_PARAMS &ball)
{
    uint32_t h = 2166136261u;
    const auto mix = [&](uint32_t v) {
        h ^= v;
        h *= 16777619u;
    };
    const auto bits = [](float f) {
        uint32_t u = 0;
        std::memcpy(&u, &f, sizeof(u));
        return u;
    };
    mix(bits(ball.vFirstPos.x));
    mix(bits(ball.vFirstPos.z));
    mix(bits(ball.fSpeedV0));
    mix(bits(ball.fDirX));
    mix(ball.dwCannonType);
    return h ^ (h >> 16);
}

CVECTOR BallWorldAcceleration(const BALL_PARAMS &ball, float timeRate)
{
    const float s = sinf(ball.fRawAng), c = cosf(ball.fRawAng);
    const float gravity = -AIHelper::fGravity * timeRate * timeRate;
    CVECTOR acceleration(0.0f, gravity * (s*s + c*c*ball.fHeightMultiply),
                         gravity * s*c*(1.0f-ball.fHeightMultiply));
    RotateAroundY(acceleration.x, acceleration.z, ball.fDirX, ball.fDirZ);
    return acceleration;
}

// The cursor indexes the current flattened lanes. A swap-removed entry is
// examined next; no references or indices escape to the missile owner.
template<class Visit>
void ScanAirDefenseBalls(std::vector<BALL_TYPE> &types, uint32_t budget, uint32_t &cursor, Visit visit)
{
    size_t total = 0;
    for (const auto &type : types) total += type.Balls.size();
    if (!total || types.empty()) { cursor = 0; return; }
    if (!budget) return;
    size_t offset = size_t(cursor) % total, lane = 0;
    while (lane < types.size() && offset >= types[lane].Balls.size()) {
        offset -= types[lane].Balls.size(); ++lane;
    }
    const size_t limit = std::min<size_t>(std::min<uint32_t>(budget, 128), total);
    for (size_t checked = 0; checked < limit && total; ++checked)
    {
        while (offset >= types[lane].Balls.size()) { lane = (lane + 1) % types.size(); offset = 0; }
        auto &balls = types[lane].Balls;
        if (visit(balls[offset], types[lane].dwGoodIndex)) {
            if (offset + 1 != balls.size()) balls[offset] = std::move(balls.back());
            balls.pop_back(); --total;
        } else ++offset;
    }
    if (!total) { cursor = 0; return; }
    while (offset >= types[lane].Balls.size()) { lane = (lane + 1) % types.size(); offset = 0; }
    size_t next = offset;
    for (size_t n = 0; n < lane; ++n) next += types[n].Balls.size();
    cursor = uint32_t(next % total);
}

ATTRIBUTES *AirDefenseCharacter(VDATA *characters, int32_t index)
{
    if (!characters || !characters->IsArray() || index < 0 || uint32_t(index) >= characters->GetElementsNum()) return nullptr;
    auto *character = characters->GetAClass(index);
    return ATTRIBUTES::IsLive(character) ? character : nullptr;
}

struct AirDefenseRelations
{
    VDATA *characters;
    ATTRIBUTES *defender;
    std::array<int32_t, 128> owners{};
    std::array<bool, 128> enemies{};
    size_t count = 0;
    bool hostile(int32_t owner)
    {
        for (size_t n = 0; n < count; ++n) if (owners[n] == owner) return enemies[n];
        auto *attacker = AirDefenseCharacter(characters, owner);
        const bool result = attacker && Helper.isEnemy(defender, attacker);
        if (count < owners.size()) { owners[count] = owner; enemies[count++] = result; }
        return result;
    }
};

bool AirDefenseIncoming(const BALL_PARAMS &ball, const CVECTOR &origin, float range, float timeRate,
                        CVECTOR &velocity, CVECTOR &acceleration, float &timeToApproach)
{
    const CVECTOR relative = ball.vPos-origin;
    if (!std::isfinite(~relative) || !std::isfinite(range) || range <= 0.f || (~relative) > range*range) return false;
    const float rate = timeRate * ball.fTimeSpeedMultiply;
    velocity = BallWorldVelocity(ball, ball.fTime, rate);
    acceleration = BallWorldAcceleration(ball, rate);
    if (!std::isfinite(~velocity) || !std::isfinite(~acceleration)) return false;
    const float horizontalSpeed = velocity.x*velocity.x + velocity.z*velocity.z;
    if (horizontalSpeed < 1.f) return false;
    timeToApproach = -(relative.x*velocity.x + relative.z*velocity.z) / horizontalSpeed;
    if (!(timeToApproach > 0.f && timeToApproach <= 60.f)) return false;
    // Refine horizontal closest approach for the same curved trajectory Execute
    // uses. A fixed iteration limit keeps work per scanned projectile bounded.
    for (int i = 0; i < 4; ++i) {
        const float t = timeToApproach;
        const float x = relative.x + velocity.x*t + .5f*acceleration.x*t*t;
        const float z = relative.z + velocity.z*t + .5f*acceleration.z*t*t;
        const float vx = velocity.x + acceleration.x*t, vz = velocity.z + acceleration.z*t;
        const float derivative = vx*vx + vz*vz + x*acceleration.x + z*acceleration.z;
        if (!std::isfinite(derivative) || derivative <= 1.f) return false;
        timeToApproach = std::clamp(t - (x*vx + z*vz)/derivative, 0.f, 60.f);
    }
    if (!(timeToApproach > 0.f && timeToApproach < 60.f)) return false;
    const float t = timeToApproach;
    const float x = relative.x + velocity.x*t + .5f*acceleration.x*t*t;
    const float z = relative.z + velocity.z*t + .5f*acceleration.z*t*t;
    const float y = relative.y + velocity.y*t + .5f*acceleration.y*t*t;
    return std::isfinite(y) && x*x + z*z <= 150.f*150.f && std::abs(y) <= 150.f;
}

// Identity rides the existing saved event string: the four native ball lanes and
// BALL_PARAMS codec remain byte-for-byte compatible with previous sea saves.
int TaggedGood(const BALL_PARAMS &ball, const char *prefix)
{
    const size_t length = std::strlen(prefix);
    if (ball.sBallEvent.compare(0, length, prefix) != 0)
        return -1;
    const auto number = ball.sBallEvent.substr(length);
    if (number.empty() || number.size() > 3)
        return -1;
    int good = 0;
    for (const char digit : number)
    {
        if (digit < '0' || digit > '9') return -1;
        good = good * 10 + digit - '0';
    }
    return good;
}

int AirburstGood(const BALL_PARAMS &ball)
{
    return TaggedGood(ball, "@airburst:");
}

bool AirburstFragment(const BALL_PARAMS &ball);

void InitBallAerodynamics(BALL_PARAMS &ball, uint32_t laneGood, float timeRate)
{
    float massMul = 1.0f;
    float dragCd = 0.50f;
    float sectionScale = 1.0f;
    if (AirburstFragment(ball))
    {
        massMul = 0.04f;
        dragCd = 1.15f;
        sectionScale = 0.15f;
    }
    else
    {
        const int goodIdx = ball.dartGood >= 0 ? ball.dartGood
                            : (AirburstGood(ball) >= 0 ? AirburstGood(ball) : static_cast<int>(laneGood));
        auto *goods = static_cast<VDATA *>(core.GetScriptVariable("Goods"));
        auto *good = goods && goods->IsArray() && goodIdx >= 0 && unsigned(goodIdx) < goods->GetElementsNum()
            ? goods->GetAClass(goodIdx) : nullptr;
        if (good)
        {
            massMul = std::max(0.01f, good->GetAttributeAsFloat("MassMultiply", 1.0f));
            dragCd = std::max(0.05f, good->GetAttributeAsFloat("DragCd", 0.50f));
            sectionScale = std::max(0.02f, good->GetAttributeAsFloat("SectionScale", 1.0f));
        }
    }
    const float baseMass = std::max(0.5f, CannonShotMass(ball.dwCannonType));
    const float rBall = std::cbrt((3.0f * baseMass) / (4.0f * 3.14159265f * 7200.0f));
    const float baseAreaCm2 = 3.14159265f * (rBall * 100.0f) * (rBall * 100.0f);
    ball.airMassKg = std::max(0.05f, baseMass * massMul);
    ball.sectionAreaCm2 = std::max(1.0f, baseAreaCm2 * sectionScale);
    ball.airDragK = 0.5f * 1.225f * dragCd * (ball.sectionAreaCm2 * 1.0e-4f) / ball.airMassKg;
    // Energy is referenced to the muzzle, but the drag state starts from the
    // ball's current point of flight. airVel is not part of the save stream, so a
    // ball restored mid-flight (fTime > 0) used to restart with its launch
    // velocity and shoot upward again from mid-air.
    const CVECTOR launchVel = BallWorldVelocity(ball, 0.0f, 1.0f);
    ball.airVel = ball.fTime > 0.0f ? BallWorldVelocity(ball, ball.fTime, 1.0f) : launchVel;
    ball.initialSpeedWorld = std::sqrt(std::max(1.0f, ~(launchVel * std::max(0.1f, timeRate))));
    ball.airVelReady = true;
}

float BallShotMass(const BALL_PARAMS &ball)
{
    if (ball.airVelReady && ball.airMassKg > 0.0f) return ball.airMassKg;
    float mass = CannonShotMass(ball.dwCannonType);
    if (ball.dartGood < 0) return mass;
    auto *goods = static_cast<VDATA *>(core.GetScriptVariable("Goods"));
    auto *good = goods && goods->IsArray() && unsigned(ball.dartGood) < goods->GetElementsNum()
        ? goods->GetAClass(ball.dartGood) : nullptr;
    return mass * (good ? good->GetAttributeAsFloat("MassMultiply", 1.f) : 1.f);
}

bool AirburstFragment(const BALL_PARAMS &ball)
{
    return ball.sBallEvent == "@airburst-fragment";
}

// Derive a stable per-shell fuze from immutable, already serialized launch data.
// No global RNG state or projectile save-layout change is needed.
float AirburstRadius(const BALL_PARAMS &ball)
{
    uint32_t hash = 2166136261u;
    const auto mix = [&hash](uint32_t word)
    {
        for (int byte = 0; byte < 4; ++byte) { hash ^= (word >> (byte*8)) & 255u; hash *= 16777619u; }
    };
    mix(static_cast<uint32_t>(ball.iBallOwner));
    mix(ball.dwCannonType);
    for (const float value : {ball.vFirstPos.x, ball.vFirstPos.y, ball.vFirstPos.z, ball.fSpeedV0,
                              ball.fDirX, ball.fDirZ, ball.fSinAngle, ball.fCosAngle, ball.fRawAng})
    {
        uint32_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        mix(bits);
    }
    return 1.0f + 6.0f * static_cast<float>(hash >> 8) / 16777215.0f;
}

// Sweep the shell's sphere against a node's actual centered box, not a raised slab.
// Squared distance to the box is quadratic between the six face crossings.
// This keeps rounded corners spherical and catches long frame steps.
bool AirburstEntry(const CVECTOR &src, const CVECTOR &dst, const CVECTOR &center,
                   const CVECTOR &box, float radius, float &entry)
{
    if (~(dst-src) < 1e-8f) return false;
    const double lo[] = {center.x-box.x*.5, center.y-box.y*.5, center.z-box.z*.5};
    const double hi[] = {center.x+box.x*.5, center.y+box.y*.5, center.z+box.z*.5};
    const double origin[] = {src.x, src.y, src.z};
    const double delta[] = {dst.x-src.x, dst.y-src.y, dst.z-src.z};
    double cuts[8] = {0.0, 1.0};
    int count = 2;
    for (int axis = 0; axis < 3; ++axis)
    {
        if (delta[axis] == 0.0) continue;
        for (const double face : {lo[axis], hi[axis]})
        {
            const double t = (face-origin[axis])/delta[axis];
            if (t > 0.0 && t < 1.0) cuts[count++] = t;
        }
    }
    std::sort(cuts, cuts+count);
    for (int interval = 1; interval < count; ++interval)
    {
        const double begin = cuts[interval-1], end = cuts[interval];
        const double middle = (begin+end)*.5;
        double a = 0.0, b = 0.0, c = -static_cast<double>(radius)*radius;
        for (int axis = 0; axis < 3; ++axis)
        {
            const double position = origin[axis]+delta[axis]*middle;
            if (position >= lo[axis] && position <= hi[axis]) continue;
            const double offset = origin[axis]-(position < lo[axis] ? lo[axis] : hi[axis]);
            a += delta[axis]*delta[axis];
            b += 2.0*offset*delta[axis];
            c += offset*offset;
        }
        if ((a*begin+b)*begin+c <= 0.0) { entry = static_cast<float>(begin); return true; }
        const double discriminant = b*b-4.0*a*c;
        if (a == 0.0 || discriminant < 0.0) continue;
        const double t = (-b-sqrt(discriminant))/(2.0*a);
        if (t >= begin && t <= end) { entry = static_cast<float>(t); return true; }
    }
    return false;
}

bool AirburstNodeBox(NODE *node, CVECTOR &center, CVECTOR &box)
{
    if (!node->geo || !(node->flags & NODE::TRACE_ENABLE)) return false;
    for (auto *parent = node->parent; parent; parent = parent->parent)
        if (!(parent->flags & NODE::TRACE_ENABLE_TREE)) return false;
    GEOS::INFO info;
    node->geo->GetInfo(info);
    center = CVECTOR(info.boxcenter.x, info.boxcenter.y, info.boxcenter.z);
    box = CVECTOR(info.boxsize.x, info.boxsize.y, info.boxsize.z);
    return box.x > 0.0f && box.y > 0.0f && box.z > 0.0f;
}

bool AirburstModelEntry(MODEL *model, const CVECTOR &src, const CVECTOR &dst, float radius, float &entry)
{
    float nearest = 2.0f;
    auto *body = model->GetNode(0);
    for (int index = 0; auto *node = model->GetNode(index); ++index)
    {
        // Fuze follows the hull, not the high mast/yard boxes. Fragments still
        // damage rigging throughout the existing eight-metre blast sphere.
        if (node != body && !storm::iEquals(node->GetName(), "shatter", 7)) continue;
        CVECTOR center, box;
        if (!AirburstNodeBox(node, center, box)) continue;
        CVECTOR localSrc, localDst;
        node->glob_mtx.MulToInv(src, localSrc);
        node->glob_mtx.MulToInv(dst, localDst);
        float hit = 0.0f;
        if (AirburstEntry(localSrc, localDst, center, box, radius, hit)) nearest = std::min(nearest, hit);
    }
    entry = nearest;
    return nearest <= 1.0f;
}

float AirburstModelDistance(MODEL *model, const CVECTOR &burst, CVECTOR &hit)
{
    float nearest2 = 8.0f*8.0f;
    for (int index = 0; auto *node = model->GetNode(index); ++index)
    {
        CVECTOR center, box, local;
        if (!AirburstNodeBox(node, center, box)) continue;
        node->glob_mtx.MulToInv(burst, local);
        const CVECTOR point(std::clamp(local.x, center.x-box.x*.5f, center.x+box.x*.5f),
                            std::clamp(local.y, center.y-box.y*.5f, center.y+box.y*.5f),
                            std::clamp(local.z, center.z-box.z*.5f, center.z+box.z*.5f));
        const CVECTOR worldPoint = node->glob_mtx * point;
        const float distance2 = ~(burst-worldPoint);
        if (distance2 < nearest2) { nearest2 = distance2; hit = worldPoint; }
    }
    return sqrtf(nearest2);
}

void ResetAirburstHull(ATTRIBUTES *attributes, const BallAttributeCodes *codes = nullptr)
{
    if (!attributes) return; // Core/its intrinsic also support attribute-less creation.
    if (codes)
    {
        codes->Set(*attributes, BallAttributeCodes::HullValid, uint32_t{0});
        codes->Set(*attributes, BallAttributeCodes::HullDistance, -1.0f);
        codes->Set(*attributes, BallAttributeCodes::HullX, 0.0f);
        codes->Set(*attributes, BallAttributeCodes::HullY, 0.0f);
        codes->Set(*attributes, BallAttributeCodes::HullZ, 0.0f);
        return;
    }
    attributes->SetAttributeUseDword("CurrentAirburstHullValid", 0);
    attributes->SetAttributeUseFloat("CurrentAirburstHullDistance", -1.0f);
    attributes->SetAttributeUseFloat("CurrentAirburstHullX", 0.0f);
    attributes->SetAttributeUseFloat("CurrentAirburstHullY", 0.0f);
    attributes->SetAttributeUseFloat("CurrentAirburstHullZ", 0.0f);
}

bool AirburstHullPolygon(const GEOS::VERTEX *vertices, int32_t count)
{
    auto *query=storm_airburst_hull::activeQuery;
    if (!query || count<3) return true;
    const auto point=[](const GEOS::VERTEX &v) { return storm_airburst_hull::Point{v.x,v.y,v.z}; };
    for (int32_t i=1; i+1<count; ++i)
        query->triangle(point(vertices[0]),point(vertices[i]),point(vertices[i+1]));
    return true;
}

float AirburstHullDistance(MODEL *model, const CVECTOR &burst, CVECTOR &hit, float radius = 2.0f)
{
    auto *body=model->GetNode(0);
    float nearest=-1.0f;
    for (int index=0; auto *node=model->GetNode(index); ++index)
    {
        // SHIP::BuildHulls owns the detachable-body prefix. Other geometry
        // children (masts, yards, boat, lanterns, ropes) cannot ignite the hull.
        if (node!=body && !storm::iEquals(node->GetName(),"shatter",7)) continue;
        CVECTOR center,box,local;
        if (!AirburstNodeBox(node,center,box)) continue;
        storm_airburst_hull::Query query;
        query.distance2 = static_cast<double>(radius)*radius;
        query.center={burst.x,burst.y,burst.z};
        const auto &matrix=node->glob_mtx.matrix;
        query.origin={matrix[12],matrix[13],matrix[14]};
        for (int axis=0;axis<3;++axis)
            query.axes[axis]={matrix[axis*4],matrix[axis*4+1],matrix[axis*4+2]};
        const auto relative=query.center-query.origin;
        local=CVECTOR(static_cast<float>(storm_airburst_hull::dot(relative,query.axes[0])),
            static_cast<float>(storm_airburst_hull::dot(relative,query.axes[1])),
            static_cast<float>(storm_airburst_hull::dot(relative,query.axes[2])));
        {
            storm_airburst_hull::QueryScope scope(query);
            // No planes: retain original triangles and avoid Clip's plane-vector
            // allocations. BSP sphere traversal is only broadphase; the callback
            // computes exact WORLD distance. Ship poses and authored shatter
            // transforms are rigid; traversal-only padding covers float matrix
            // composition/local-center roundoff and Clip's strict plane boundary.
            node->geo->Clip(nullptr,0,{local.x,local.y,local.z},
                radius+0.001f,AirburstHullPolygon);
        }
        if (!query.valid) continue;
        const CVECTOR point=CVECTOR(static_cast<float>(query.closest.x),
            static_cast<float>(query.closest.y),static_cast<float>(query.closest.z));
        const float distance=static_cast<float>(std::sqrt(query.distance2));
        if (distance<=radius && (nearest<0.0f || distance<nearest))
        { nearest=distance; hit=point; }
    }
    return nearest;
}

// Adapt the engine Sphere::Intersection projection to a bounded CVECTOR sweep.
bool AirburstArmedStart(const CVECTOR &src, const CVECTOR &dst, const CVECTOR &first, float &start)
{
    constexpr float distance2 = 35.0f*35.0f;
    const auto offset = src-first;
    if (~offset >= distance2) { start = 0.0f; return true; }
    if (~(dst-first) < distance2) return false;
    const auto delta = dst-src;
    const float length2 = ~delta;
    if (length2 < 1e-8f) return false;
    const float projection = offset | delta;
    start = (-projection + sqrtf(projection*projection + length2*(distance2 - ~offset))) / length2;
    return start >= 0.0f && start <= 1.0f;
}

}

bool AIBalls::TryAirburst(BALL_PARAMS &ball, const CVECTOR &src, const CVECTOR &dst, std::vector<BALL_PARAMS> &fragments,
                          std::vector<CVECTOR> &visualBursts)
{
    if (AirburstGood(ball) < 0 || ~(dst-src) < 1e-8f)
        return false;
    float armedStart = 0.0f;
    const bool armed = AirburstArmedStart(src, dst, ball.vFirstPos, armedStart);
    const CVECTOR armedSrc = src + (dst-src)*armedStart;
    const float radius = AirburstRadius(ball);
    float nearest = 2.0f;
    const auto ships = core.GetEntityIds(SHIP_CANNON_TRACE);
    for (const auto id : ships)
    {
        auto *ship = static_cast<SHIP_BASE *>(core.GetEntityPointer(id));
        if (!ship || ship->isDead() || !ship->GetACharacter() || !ship->GetModel() ||
            static_cast<int32_t>(ship->GetACharacter()->GetAttributeAsDword("index")) == ball.iBallOwner)
            continue;
        float entry = 0.0f;
        if (armed && AirburstModelEntry(ship->GetModel(), armedSrc, dst, radius, entry))
            nearest = std::min(nearest, armedStart + (1.0f-armedStart)*entry);
    }
    // Contact fuze works from launch; only the proximity fuze needs arming.
    // Dead ships and detached wreckage deliberately do not trigger shrapnel.
    float contact = 2.0f;
    if (pIsland) contact = std::min(contact, pIsland->Trace(src, dst));
    const float waterContact = BombWaterTrace(pSea, src, dst);
    contact = std::min(contact, waterContact);
    float shipContact = 2.0f;
    for (const auto id : ships)
    {
        auto *ship = static_cast<SHIP_BASE *>(core.GetEntityPointer(id));
        if (ship && !ship->isDead() && ship->GetACharacter() && ship->GetModel() &&
            static_cast<int32_t>(ship->GetACharacter()->GetAttributeAsDword("index")) != ball.iBallOwner)
            shipContact = std::min(shipContact, ship->Trace(src, dst));
    }
    contact = std::min(contact, shipContact);
    auto *forts = AIFort::pAIFort;
    if (forts)
    {
        contact = std::min(contact, forts->Trace(src, dst));
        for (uint32_t f = 0; armed && f < forts->GetNumForts(); ++f)
        {
            auto *fort = forts->GetFort(f);
            if (!fort->GetModel() || !fort->GetACharacter() || !fort->isNormalMode() ||
                static_cast<int32_t>(fort->GetACharacter()->GetAttributeAsDword("index")) == ball.iBallOwner)
                continue;
            // Armed shrapnel also detonates on real masonry contact. A miss of
            // every small gun sphere must not fall into the random stock hit FX.
            // Fort nodes can bound hundreds of metres of empty battery frontage.
            // Match the fuze to the live guns that receive the bounded blast.
            const double minX = std::min(armedSrc.x, dst.x) - double(radius);
            const double maxX = std::max(armedSrc.x, dst.x) + double(radius);
            const double minY = std::min(armedSrc.y, dst.y) - double(radius);
            const double maxY = std::max(armedSrc.y, dst.y) + double(radius);
            const double minZ = std::min(armedSrc.z, dst.z) - double(radius);
            const double maxZ = std::max(armedSrc.z, dst.z) + double(radius);
            for (uint32_t gunIndex = 0; gunIndex < fort->GetAllCannonsNum(); ++gunIndex)
            {
                auto *gun = fort->GetCannon(gunIndex);
                const auto position = gun->GetPos();
                // A swept sphere cannot reach a point outside this conservative
                // box. Avoid the expensive damage/geometry query for misses.
                if (position.x < minX || position.x > maxX || position.y < minY ||
                    position.y > maxY || position.z < minZ || position.z > maxZ) continue;
                float entry = 0.0f;
                if (AirburstEntry(armedSrc, dst, position, CVECTOR(0.0f), radius, entry) && !gun->isDamaged())
                    nearest = std::min(nearest, armedStart + (1.0f-armedStart)*entry);
            }
        }
    }
    const bool contactBurst = contact <= nearest && contact <= 1.0f;
    if (contactBurst) nearest = contact;
    if (nearest > 1.0f) return false;
    CVECTOR burst = src + (dst-src) * nearest;
    const bool hitWater = contactBurst && waterContact == nearest;
    // Surface misses have a 50% contact-fuze chance. A dud is consumed at
    // contact too; it cannot continue into a ship behind the surface.
    const bool detonated = !contactBurst || BombContactDetonates(shipContact == nearest);
    if (hitWater)
        core.Event("Ball_BombWaterContact", "lfffl", ball.iBallOwner, burst.x, burst.y, burst.z, int32_t(detonated));
    if (!detonated)
    {
        ball.vPos = burst;
        return true;
    }
    // Keep the radial origin just outside the wall so exposed guns are visible.
    if (contactBurst) burst -= !(dst-src) * 0.01f;
    AddBlastWave(burst, true);
    ball.vPos = burst;
    if (ball.pParticle) ball.pParticle->SetEmitter(burst, !(src-dst));
    AttributesPointer->SetAttributeUseDword("CurrentBallType", static_cast<uint32_t>(AirburstGood(ball)));
    AttributesPointer->SetAttributeUseDword("CurrentAirburstDetonated", 1);
    // Eight bounded directions reach cloth throughout the 8m blast sphere.
    // Hull/crew blast remains one radial hit per ship, not one hit per fragment.
    if (pSail)
    {
        for (int fragment = 0; fragment < 8; ++fragment)
        {
            const float angle = fragment * 2.399963f;
            const float vertical = 1.0f - 2.0f * (fragment + 0.5f) / 8.0f;
            const float horizontal = sqrtf(1.0f-vertical*vertical);
            const CVECTOR end = burst + CVECTOR(cosf(angle)*horizontal, vertical, sinf(angle)*horizontal)*8.0f;
            if ((pIsland && pIsland->Trace(burst, end) < 1.0f) ||
                (AIFort::pAIFort && AIFort::pAIFort->Trace(burst, end) < 1.0f)) continue;
            pSail->SetCannonTraceRadius(0.35f);
            pSail->Cannon_Trace(ball.iBallOwner, burst, end);
            pSail->SetCannonTraceRadius(0.0f);
        }
    }
    // These fragments are cosmetic: the blast damage and sail traces above are
    // applied for every shell. Avoid duplicating the same visual burst in a
    // crowded volley; the admission list lasts only for this Execute frame.
    unsigned nearbyVisualBursts = 0;
    for (const auto &other : visualBursts)
        if (~(other - burst) <= 25.0f && ++nearbyVisualBursts == 3) break;
    if (nearbyVisualBursts < 3) visualBursts.push_back(burst);
    for (int fragment = 0; nearbyVisualBursts < 3 && fragment < 16; ++fragment)
    {
        BALL_PARAMS shot{};
        const int pair = fragment / 2;
        const float angle = pair * 2.399963f;
        const float vertical = (pair + 0.5f) / 8.0f;
        const float sign = fragment % 2 ? -1.0f : 1.0f;
        shot.vFirstPos = shot.vPos = burst;
        shot.iBallOwner = ball.iBallOwner;
        shot.surrenderEpoch = ball.surrenderEpoch;
        shot.sBallEvent = "@airburst-fragment";
        shot.fSpeedV0 = 24.0f;
        shot.fDirX = sign*cosf(angle);
        shot.fDirZ = sign*sinf(angle);
        shot.fSinAngle = sign*vertical;
        shot.fCosAngle = sqrtf(1.0f-vertical*vertical);
        shot.fHeightMultiply = shot.fSizeMultiply = shot.fTimeSpeedMultiply = 1.0f;
        shot.dwCannonType = ball.dwCannonType;
        fragments.push_back(shot);
    }
    AttributesPointer->SetAttributeUseDword("AirburstVisualLimited", nearbyVisualBursts >= 3);
    core.Event("Ball_AirburstExplosion", "lfffl", ball.iBallOwner, burst.x, burst.y, burst.z, int32_t(hitWater));
    for (const auto id : ships)
    {
        // A preceding lethal hit may delete a ship: resolve every id again.
        auto *ship = static_cast<SHIP_BASE *>(core.GetEntityPointer(id));
        if (!ship || !ship->GetACharacter() || !ship->GetModel()) continue;
        const bool isWreck = ship->isDead();
        const int32_t target = ship->GetACharacter()->GetAttributeAsDword("index");
        if (target == ball.iBallOwner) continue;
        CVECTOR hit;
        const float distance = AirburstModelDistance(ship->GetModel(), burst, hit);
        if (distance >= 8.0f) continue;
        if ((pIsland && pIsland->Trace(burst, hit) < 1.0f) ||
            (AIFort::pAIFort && AIFort::pAIFort->Trace(burst, hit) < 1.0f)) continue;
        CVECTOR hullHit;
        // Existing all-node distance is a lower bound with authored-box slack:
        // live hull BSP vertices extend at most 0.127017m outside their GM box.
        // 14cm padding covers that slack and float pose/box arithmetic only;
        // the exact world-space query still admits no point beyond two metres.
        const float proximityLimit=2.14f+8.0f*std::numeric_limits<float>::epsilon()*
            std::max({1.0f,std::abs(burst.x),std::abs(burst.y),std::abs(burst.z),
                std::abs(hit.x),std::abs(hit.y),std::abs(hit.z)});
        const float hullDistance=distance<=proximityLimit ?
            AirburstHullDistance(ship->GetModel(),burst,hullHit) : -1.0f;
        const bool hullContact=hullDistance>=0.0f &&
            (!pIsland || pIsland->Trace(burst,hullHit)>=1.0f) &&
            (!AIFort::pAIFort || AIFort::pAIFort->Trace(burst,hullHit)>=1.0f);
        if (hullContact)
        {
            // Preserve the existing damage distance and event signature. Fire
            // policy consumes this separate real-hull witness synchronously.
            AttributesPointer->SetAttributeUseFloat("CurrentAirburstHullDistance",hullDistance);
            AttributesPointer->SetAttributeUseFloat("CurrentAirburstHullX",hullHit.x);
            AttributesPointer->SetAttributeUseFloat("CurrentAirburstHullY",hullHit.y);
            AttributesPointer->SetAttributeUseFloat("CurrentAirburstHullZ",hullHit.z);
            AttributesPointer->SetAttributeUseDword("CurrentAirburstHullValid",1);
        }
        AttributesPointer->SetAttributeUseFloat("CurrentAirburstDistance", distance);
        AttributesPointer->SetAttributeUseDword("CurrentAirburstDetonated", 1);
        auto *character=ship->GetACharacter();
        auto *before=character->GetAttributeClass("Ship");
        const bool beforePresent=before&&before->GetAttribute("HP");
        const float beforeHP=beforePresent?before->GetAttributeAsFloat("HP"):0.f;
        if (!isWreck)
            core.Event(SHIP_HULL_HIT, "illffflf", id, ball.iBallOwner, target,
                       hit.x, hit.y, hit.z, -1, 1e8f);
        ship=static_cast<SHIP_BASE *>(core.GetEntityPointer(id));
        if(hullContact&&ship&&ship->GetACharacter()==character) {
            auto *after=character->GetAttributeClass("Ship");
            const bool afterPresent=after&&after->GetAttribute("HP");
            const float admitted=isWreck?0.f:storm_hull_damage::admittedDamage(beforePresent,beforeHP,afterPresent,
                afterPresent?after->GetAttributeAsFloat("HP"):0.f);
            auto direction=hullHit-burst;
            if((~direction)<1.e-8f) direction=dst-src;
            const float wreckEnergy=isWreck?std::max(0.f,(1.f-distance/8.f)*1.8e4f):0.f;
            if((admitted>0.f||wreckEnergy>0.f)&&(~direction)>1.e-8f) {
                direction=!direction;
                ship->ApplyHullProjectileImpact(hullHit,-direction,direction,admitted,ball.iBallOwner,
                                               HullProjectileProfile::Airburst,wreckEnergy);
            }
        }
        ResetAirburstHull(AttributesPointer);
    }
    if (AIFort::pAIFort)
    {
        AttributesPointer->SetAttributeUseDword("CurrentBallType", static_cast<uint32_t>(AirburstGood(ball)));
        AttributesPointer->SetAttributeUseDword("CurrentAirburstDetonated", 1);
        AIFort::pAIFort->AddFortHit(ball.iBallOwner, burst, 8.0f, pIsland);
    }
    return true;
}

void AIBalls::BombBlast(BALL_PARAMS &ball, const CVECTOR &burst, entid_t directShip)
{
    const float radius = AttributesPointer->GetAttributeAsFloat("BombBlastRadius");
    if (!std::isfinite(radius) || radius <= 0.0f) return;
    const auto ships = core.GetEntityIds(SHIP_CANNON_TRACE);
    for (const auto id : ships)
    {
        // The ordinary trace already charged the directly hit hull once.
        if (id == directShip) continue;
        auto *ship = static_cast<SHIP_BASE *>(core.GetEntityPointer(id));
        if (!ship || !ship->GetACharacter() || !ship->GetModel()) continue;
        const bool isWreck = ship->isDead();
        const int32_t target = ship->GetACharacter()->GetAttributeAsDword("index");
        if (target == ball.iBallOwner) continue;
        CVECTOR hit;
        if (AirburstModelDistance(ship->GetModel(), burst, hit) > radius+0.14f) continue;
        const float distance = AirburstHullDistance(ship->GetModel(), burst, hit, radius);
        if (distance < 0.0f || distance >= radius ||
            (pIsland && pIsland->Trace(burst, hit) < 1.0f) ||
            (AIFort::pAIFort && AIFort::pAIFort->Trace(burst, hit) < 1.0f)) continue;
        AttributesPointer->SetAttributeUseFloat("CurrentBombBlastDistance", distance);
        auto *character = ship->GetACharacter();
        auto *before = character->GetAttributeClass("Ship");
        const bool beforePresent = before && before->GetAttribute("HP");
        const float beforeHP = beforePresent ? before->GetAttributeAsFloat("HP") : 0.0f;
        if (!isWreck)
            core.Event(SHIP_HULL_HIT, "illffflf", id, ball.iBallOwner, target,
                       hit.x, hit.y, hit.z, -1, 1e8f);
        AttributesPointer->SetAttributeUseFloat("CurrentBombBlastDistance", -1.0f);
        ship = static_cast<SHIP_BASE *>(core.GetEntityPointer(id));
        if (!ship || ship->GetACharacter() != character) continue;
        auto *after = character->GetAttributeClass("Ship");
        const bool afterPresent = after && after->GetAttribute("HP");
        const float damage = isWreck ? 0.0f : storm_hull_damage::admittedDamage(beforePresent, beforeHP, afterPresent,
            afterPresent ? after->GetAttributeAsFloat("HP") : 0.0f);
        const auto direction = hit-burst;
        const float wreckEnergy = isWreck ? std::max(0.0f, (1.0f - distance / radius) * 2.5e4f) : 0.0f;
        if ((damage > 0.0f || wreckEnergy > 0.0f) && (~direction) > 1e-8f)
            ship->ApplyHullProjectileImpact(hit, -!direction, !direction, damage, ball.iBallOwner,
                                           HullProjectileProfile::Bomb, wreckEnergy);
    }
}

AIBalls *AIBalls::pAIBalls = nullptr;

AIBalls::AIBalls()
    : pSail(nullptr), pSea(nullptr), pFort(nullptr), pIsland(nullptr), fDeltaTimeMultiplier(1.0f),
      fBallFlySoundDistance(1.0f), dwFireBallFromCameraTime(0)
{
    pAIBalls = this;
}

AIBalls::~AIBalls()
{
    uint32_t i, j;

    auto &bridge = storm::ship::phonk::airdefense::bridge;
    if (bridge.context == this) bridge = {};
    pAIBalls = nullptr;

    AIHelper::pRS->TextureRelease(dwTextureIndex);
    if (dartTexture >= 0) AIHelper::pRS->TextureRelease(dartTexture);

    for (i = 0; i < aBallTypes.size(); i++)
    {
        auto *pBallsType = &aBallTypes[i];
        for (j = 0; j < pBallsType->Balls.size(); j++)
        {
            auto *pBall = &pBallsType->Balls[j];

            if (pBall->pParticle)
            {
                STORM_DELETE(pBall->pParticle);
            }
            pBall->sBallEvent.clear();
        }
        aBallTypes[i].Balls.clear();
    }
    aBallTypes.clear();
}

bool AIBalls::Init()
{
    ResetAirburstHull(AttributesPointer);
    rs = static_cast<VDX9RENDER *>(core.GetService("dx9render"));
    SetDevice();
    storm::ship::phonk::airdefense::bridge = {this, &AIBalls::AirDefenseAcquire, &AIBalls::AirDefenseIntercept};
    return true;
}

bool AIBalls::AirDefenseAcquire(void *context, int32_t defender, CVECTOR origin, float range,
                                uint32_t budget, uint32_t *cursor, storm::ship::phonk::airdefense::Contact *out)
{
    auto *self = static_cast<AIBalls *>(context);
    if (!self || self != pAIBalls || !cursor || !out || !std::isfinite(~origin) ||
        !std::isfinite(range) || range <= 0.f || range > 8000.f) return false;
    auto *characters = static_cast<VDATA *>(core.GetScriptVariable("Characters"));
    auto *protectedCharacter = AirDefenseCharacter(characters, defender);
    if (!protectedCharacter) return false;
    AirDefenseRelations relations{characters, protectedCharacter};
    bool found = false;
    float bestTime = std::numeric_limits<float>::max();
    ScanAirDefenseBalls(self->aBallTypes, budget, *cursor, [&](BALL_PARAMS &ball, uint32_t) {
        if (ball.iBallOwner == defender) return false;
        if (!relations.hostile(ball.iBallOwner)) return false;
        CVECTOR velocity, acceleration; float time = 0.f;
        if (AirDefenseIncoming(ball, origin, range, self->fDeltaTimeMultiplier, velocity, acceleration, time) && time < bestTime) {
            bestTime = time; out->position = ball.vPos; out->velocity = velocity;
            out->acceleration = acceleration; out->timeToApproach = time; found = true;
        }
        return false;
    });
    return found;
}

uint32_t AIBalls::AirDefenseIntercept(void *context, int32_t defender, CVECTOR center, float radius,
                                      uint32_t budget, uint32_t *cursor, uint32_t maximum)
{
    auto *self = static_cast<AIBalls *>(context);
    if (!self || self != pAIBalls || !cursor || !std::isfinite(~center) || !std::isfinite(radius) ||
        radius <= 0.f || radius > 100.f || !maximum) return 0;
    auto *characters = static_cast<VDATA *>(core.GetScriptVariable("Characters"));
    auto *protectedCharacter = AirDefenseCharacter(characters, defender);
    auto *ship = protectedCharacter ? AIShip::FindShip(protectedCharacter) : nullptr;
    if (!ship || ship->isDead()) return 0;
    AirDefenseRelations relations{characters, protectedCharacter};
    const CVECTOR origin = ship->GetPos();
    struct Event { std::string name; int32_t owner; uint32_t good; CVECTOR point; };
    std::array<Event, 4> events;
    size_t eventCount = 0;
    uint32_t removed = 0;
    const uint32_t cap = std::min(maximum, 4u);
    ScanAirDefenseBalls(self->aBallTypes, budget, *cursor, [&](BALL_PARAMS &ball, uint32_t good) {
        if (removed >= cap || ball.iBallOwner == defender || (~(ball.vPos-center)) > radius*radius) return false;
        if (!relations.hostile(ball.iBallOwner)) return false;
        CVECTOR velocity, acceleration; float time = 0.f;
        if (!AirDefenseIncoming(ball, origin, 8000.f, self->fDeltaTimeMultiplier, velocity, acceleration, time)) return false;
        // Alternating eligible rounds bounds effectiveness, even for dense salvos.
        if ((self->airDefenseSelection++ & 1u) != 0) return false;
        if (!ball.sBallEvent.empty() && AirburstGood(ball) < 0 && !AirburstFragment(ball) &&
            ball.sBallEvent != "@heated-shot" && ball.dartGood < 0)
            events[eventCount++] = {ball.sBallEvent, ball.iBallOwner, good, ball.vPos};
        if (ball.pParticle) { ball.pParticle->StopEmitter(); ball.pParticle = nullptr; }
        ball.sBallEvent.clear();
        ++removed;
        return true;
    });
    // Event handlers can change or destroy the sea; no vector reference lives
    // across them, and no member of a destroyed AIBalls is accessed afterwards.
    for (size_t i = 0; i < eventCount; ++i) {
        const auto &event = events[i];
        core.Event(event.name.c_str(), "lllffffff", event.owner, uint32_t(0), event.good,
                   event.point.x, event.point.y, event.point.z, event.point.x, event.point.y, event.point.z);
        if (pAIBalls != self) break;
    }
    return removed;
}

void AIBalls::SetDevice()
{
}

void AIBalls::FireBallFromCamera()
{
    auto *pMainCharIndex = static_cast<VDATA *>(core.GetScriptVariable("nMainCharacterIndex"));
    if (!pMainCharIndex)
        return;
    auto iMainCharIndex = pMainCharIndex->GetInt();
    if (iMainCharIndex < 0)
        return;
    auto *pMainCharacter = static_cast<VDATA *>(core.GetScriptVariable("Characters"));
    if (!pMainCharacter)
        return;
    auto *pAMainCharacter = pMainCharacter->GetAClass(iMainCharIndex);
    if (!pAMainCharacter)
        return;
    auto *pACannonType = pAMainCharacter->FindAClass(pAMainCharacter, "Ship.Cannons.Type");
    if (!pACannonType)
        return;
    auto dwCannonType = pACannonType->GetAttributeAsDword();

    auto *pABall = pAMainCharacter->CreateAttribute("_err324__", "");
    if (!pABall)
        return;

    /*AIHelper::pRS->GetTransform(D3DTS_VIEW, mView);
    CMatrix mIView = mView;
    mIView.Transposition3X3();
    float fY = atan2f(mIView.Vz().x, mIView.Vz().z);
    float fX = SIGN(mIView.Vz().y) * acosf(mIView.Vz() | CVECTOR(mIView.Vz().x, 0.0f, mIView.Vz().z));*/

    CVECTOR vCamPos, vCamAng;
    float fFov;
    AIHelper::pRS->GetCamera(vCamPos, vCamAng, fFov);

    CMatrix mView(vCamAng, vCamPos);
    auto mIView = mView;
    // mIView.Transposition3X3();
    auto fY = atan2f(mIView.Vz().x, mIView.Vz().z);
    auto fX = SIGN(mIView.Vz().y) * acosf(mIView.Vz() | CVECTOR(mIView.Vz().x, 0.0f, mIView.Vz().z));

    pABall->SetAttribute("Type", "Balls");
    pABall->SetAttributeUseDword("CharacterIndex", static_cast<uint32_t>(iMainCharIndex));
    pABall->SetAttributeUseFloat("x", mIView.Pos().x);
    pABall->SetAttributeUseFloat("y", mIView.Pos().y);
    pABall->SetAttributeUseFloat("z", mIView.Pos().z);
    pABall->SetAttributeUseFloat("SpdV0", 100.0f);
    pABall->SetAttributeUseFloat("HeightMultiply", 1.0f);
    pABall->SetAttributeUseFloat("SizeMultiply", 1.0f);
    pABall->SetAttributeUseFloat("TimeSpeedMultiply", 1.0f);
    pABall->SetAttributeUseDword("CannonType", dwCannonType);
    pABall->SetAttributeUseFloat("MaxFireDistance", 15000.0f);

    pABall->SetAttributeUseFloat("Ang", fX);
    pABall->SetAttributeUseFloat("Dir", fY);

    AddBall(pABall);

    pAMainCharacter->DeleteAttributeClassX(pABall);
}

void AIBalls::AddBall(ATTRIBUTES *pABall)
{
    const char *pBallName = pABall->GetAttribute("Type");
    Assert(pBallName);

    uint32_t i;
    for (i = 0; i < aBallTypes.size(); i++)
        if (storm::iEquals(aBallTypes[i].sName, pBallName))
            break;
    if (i == aBallTypes.size())
        return;

    const bool isGrapesLane = storm::iEquals(aBallTypes[i].sName, "Grapes");
    const uint32_t spawnCount = isGrapesLane
        ? std::clamp(pABall->GetAttributeAsDword("GrapesCount", 6u), 1u, 12u)
        : 1u;
    const float baseAngle = pABall->GetAttributeAsFloat("Ang");
    const float baseDir = pABall->GetAttributeAsFloat("Dir");
    const float baseSpeedV0 = pABall->GetAttributeAsFloat("SpdV0");
    if (!pSea)
    {
        if (const auto seaId = core.GetEntityId("sea"))
            pSea = static_cast<CANNON_TRACE_BASE *>(core.GetEntityPointer(seaId));
    }
    const auto randUnit = []() -> float {
        return static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX);
    };

    for (uint32_t pellet = 0; pellet < spawnCount; ++pellet)
    {
    aBallTypes[i].Balls.push_back(BALL_PARAMS{});
    auto *pBall = &aBallTypes[i].Balls.back();

    pBall->iBallOwner = pABall->GetAttributeAsDword("CharacterIndex");
    if (auto *epoch = core.Event("Ship_SurrenderEpoch", ""))
        pBall->surrenderEpoch = static_cast<uint32_t>(epoch->GetInt());

    pBall->fTime = 0.0f;
    pBall->vPos = pBall->vFirstPos =
        CVECTOR(pABall->GetAttributeAsFloat("x"), pABall->GetAttributeAsFloat("y"), pABall->GetAttributeAsFloat("z"));
    float fSpeedV0 = baseSpeedV0;
    float fAngle = baseAngle;
    float fDir = baseDir;
    if (spawnCount > 1u)
    {
        const float slot = static_cast<float>(pellet % 6u) - 2.5f;
        fDir = baseDir + slot * 0.042f + (randUnit() - 0.5f) * 0.025f;
        fAngle = baseAngle + (randUnit() - 0.5f) * 0.11f;
        fSpeedV0 = baseSpeedV0 * (0.90f + randUnit() * 0.20f);
    }
    pBall->fSpeedV0 = fSpeedV0;
    pBall->fHeightMultiply = pABall->GetAttributeAsFloat("HeightMultiply");
    pBall->fSizeMultiply = pABall->GetAttributeAsFloat("SizeMultiply");
    pBall->fTimeSpeedMultiply = pABall->GetAttributeAsFloat("TimeSpeedMultiply");
    pBall->dwCannonType = pABall->GetAttributeAsDword("CannonType");
    pBall->fMaxFireDistance = pABall->GetAttributeAsFloat("MaxFireDistance");
    pBall->fCosAngle = cosf(fAngle);
    pBall->fSinAngle = sinf(fAngle);
    pBall->fDirX = cosf(fDir);
    pBall->fDirZ = sinf(fDir);
    pBall->fRawAng = pABall->GetAttributeAsFloat("RawAng");
    if (isGrapesLane && std::getenv("STORM_DEBUG_GRAPES"))
        std::fprintf(stderr, "[GrapesAdd] pellet=%u/%u total=%zu dir=%.4f ang=%.4f spd=%.2f\n",
                     pellet + 1u, spawnCount, aBallTypes[i].Balls.size(), fDir, fAngle, pBall->fSpeedV0);
    pBall->pParticle = nullptr;
    pBall->launchedUnderwater = pSea &&
        pBall->vFirstPos.y < static_cast<SEA_BASE *>(pSea)->WaveXZ(pBall->vFirstPos.x, pBall->vFirstPos.z);
    pBall->waterEntered = false;
    pBall->waterPlungeRemaining = 0.0f;
    pBall->waterVel = BallWorldVelocity(*pBall, 0.0f, 1.0f);

    pBall->sBallEvent = to_string(pABall->GetAttribute("Event"));
    pBall->dartGood = TaggedGood(*pBall, "@dart:");
    {
        pBall->dartTarget = CVECTOR(pABall->GetAttributeAsFloat("TargetX"),
            pABall->GetAttributeAsFloat("TargetY"), pABall->GetAttributeAsFloat("TargetZ"));
        pBall->dartTargetIndex = pABall->GetAttributeAsDword("TargetIndex", uint32_t(-1));
        pBall->dartViewLaunch = pABall->GetAttributeAsDword("TargetValid") != 0;
    }

    if (aBallTypes[i].sParticleName.size())
    {
        static uint32_t s_grapeCounter = 0;
        const bool isGrapes = storm::iEquals(aBallTypes[i].sName, "Grapes");
        const bool allowParticle = !isGrapes || aBallTypes[i].Balls.size() <= 180 || ((++s_grapeCounter & 1u) == 0u);
        if (allowParticle)
        {
            entid_t eidParticle;
            if (eidParticle = core.GetEntityId("particles"))
            {
                if (AirburstGood(*pBall) >= 0)
                    pBall->pParticle = (VPARTICLE_SYSTEM *)core.Send_Message(
                        eidParticle, "lsffffffll", PS_CREATE_NAVAL_EFFECT, aBallTypes[i].sParticleName.c_str(),
                        pBall->vPos.x, pBall->vPos.y, pBall->vPos.z, 0.0f, 1.0f, 0.0f, 100000, 8);
                else
                    pBall->pParticle = (VPARTICLE_SYSTEM *)core.Send_Message(
                        eidParticle, "lsffffffl", PS_CREATE_RIC, aBallTypes[i].sParticleName.c_str(), pBall->vPos.x,
                        pBall->vPos.y, pBall->vPos.z, 0.0f, 1.0f, 0.0f, 100000);
            }
        }
    }
    }
}

void AIBalls::Execute(uint32_t Delta_Time)
{
    uint32_t i, j;
    CVECTOR vSrc, vDst;
    entid_t EID;

    std::vector<BALL_PARAMS> fragments;
    std::vector<CVECTOR> visualBursts;
    std::optional<BallAttributeCodes> ballAttributeCodes;
    const auto grapes = std::find_if(aBallTypes.begin(), aBallTypes.end(),
        [](const BALL_TYPE &type) { return storm::iEquals(type.sName, "Grapes"); });
    if (!pIsland && (EID = core.GetEntityId("island")))
        pIsland = static_cast<CANNON_TRACE_BASE *>(core.GetEntityPointer(EID));
    if (!pSail && (EID = core.GetEntityId("sail")))
        pSail = static_cast<CANNON_TRACE_BASE *>(core.GetEntityPointer(EID));
    if (!pSea && (EID = core.GetEntityId("sea")))
        pSea = static_cast<CANNON_TRACE_BASE *>(core.GetEntityPointer(EID));

    aBallRects.clear();
    dartRects.clear();
    dartDirections.clear();
    tracerRibbons.clear();
    uint32_t playerDarts = 0;
    BALL_PARAMS *viewBall = nullptr;
    auto *mainCharacter = static_cast<VDATA *>(core.GetScriptVariable("nMainCharacterIndex"));
    const int playerIndex = mainCharacter ? mainCharacter->GetInt() : -1;
    auto *dartView = AttributesPointer->CreateSubAClass(AttributesPointer, "DartView");

    // if (!pVWForts) pVWForts = (VIDWALKER*)core.LayerGetWalker("fort_cannon_trace");

    CVECTOR listener{}, listenerAngles{};
    float listenerFov{};
    if (!storm::sea_observer_listener::read(listener, listenerAngles, core.GetScenePauseRevision()))
        rs->GetCamera(listener, listenerAngles, listenerFov);

    auto fDeltaTime = 0.001f * static_cast<float>(Delta_Time);
    AdvanceBlastWaves(fDeltaTime);

    bool anyBalls = false;
    for (const auto &type : aBallTypes)
    {
        if (!type.Balls.empty())
        {
            anyBalls = true;
            break;
        }
    }

    struct ShipTraceCache
    {
        entid_t id{};
        CANNON_TRACE_BASE *trace{};
        SHIP_BASE *ship{};
        int32_t ownerIndex = -1;
        bool dead = false;
        bool hasModel = false;
        CVECTOR center{};
        float radius = 0.0f;
    };
    static thread_local std::vector<ShipTraceCache> shipCache;
    shipCache.clear();
    if (anyBalls)
    {
        const auto &entities = core.GetEntityIds(SHIP_CANNON_TRACE);
        shipCache.reserve(entities.size());
        for (const auto id : entities)
        {
            auto *trace = static_cast<CANNON_TRACE_BASE *>(core.GetEntityPointer(id));
            if (!trace) continue;
            auto *ship = static_cast<SHIP_BASE *>(trace);
            ShipTraceCache entry;
            entry.id = id;
            entry.trace = trace;
            entry.ship = ship;
            entry.dead = ship->isDead();
            entry.hasModel = ship->GetModel() != nullptr;
            if (auto *aChar = ship->GetACharacter())
                entry.ownerIndex = static_cast<int32_t>(aChar->GetAttributeAsDword("index"));
            entry.center = ship->GetPos();
            const CVECTOR box = ship->GetBoxsize();
            entry.radius = sqrtf(box.x * box.x + box.y * box.y + box.z * box.z) + 18.0f;
            shipCache.push_back(entry);
        }
    }

    auto segmentHitsSphere = [](const CVECTOR &a, const CVECTOR &b, const CVECTOR &c, float r) -> bool {
        const CVECTOR ab = b - a;
        const CVECTOR ac = c - a;
        const float abLenSq = ~ab;
        float t = 0.0f;
        if (abLenSq > 1e-8f)
        {
            t = (ac | ab) / abLenSq;
            if (t < 0.0f) t = 0.0f;
            else if (t > 1.0f) t = 1.0f;
        }
        const CVECTOR closest = a + ab * t;
        return ~(closest - c) <= r * r;
    };

    for (i = 0; i < aBallTypes.size(); i++)
    {
        auto *pBallsType = &aBallTypes[i];
        if (pBallsType->Balls.empty()) continue;

        const bool isBombsType = storm::iEquals(pBallsType->sName, "Bombs");
        const bool isKnippelsType = storm::iEquals(pBallsType->sName, "Knippels");
        const bool isGrapesType = storm::iEquals(pBallsType->sName, "Grapes");

        AttributesPointer->SetAttributeUseDword("CurrentBallType", pBallsType->dwGoodIndex);

        for (j = 0; j < pBallsType->Balls.size(); j++)
        {
            auto *pBall = &pBallsType->Balls[j];

            vSrc = pBall->vPos;

            const int airburstGood = AirburstGood(*pBall);
            const bool fragment = AirburstFragment(*pBall);
            // The saved event string carries shot identity without changing the binary codec.
            const bool heated = pBall->sBallEvent == "@heated-shot";
            const bool dart = pBall->dartGood >= 0;
            bool ballAttrsReady = false;
            auto ensureBallAttrs = [&](bool includeEnergy) {
                if (fragment) return;
                if (!ballAttrsReady)
                {
                    if (!ballAttributeCodes) ballAttributeCodes.emplace(*AttributesPointer);
                    const auto &codes = *ballAttributeCodes;
                    auto &attributes = *AttributesPointer;
                    codes.Set(attributes, BallAttributeCodes::Type,
                              static_cast<uint32_t>(dart ? pBall->dartGood : pBallsType->dwGoodIndex));
                    codes.Set(attributes, BallAttributeCodes::AirburstDistance, 0.0f);
                    codes.Set(attributes, BallAttributeCodes::BombDistance, -1.0f);
                    ResetAirburstHull(AttributesPointer, &codes);
                    codes.Set(attributes, BallAttributeCodes::Detonated, uint32_t{0});
                    codes.Set(attributes, BallAttributeCodes::Fragment, uint32_t{0});
                    codes.Set(attributes, BallAttributeCodes::Heated, uint32_t(heated ? 1 : 0));
                    codes.Set(attributes, BallAttributeCodes::Energy, 0.f);
                    codes.Set(attributes, BallAttributeCodes::CannonType, pBall->dwCannonType);
                    codes.Set(attributes, BallAttributeCodes::Distance, sqrtf(~(vSrc - pBall->vFirstPos)));
                    codes.Set(attributes, BallAttributeCodes::MaxDistance, pBall->fMaxFireDistance);
                    codes.Set(attributes, BallAttributeCodes::SurrenderEpoch, pBall->surrenderEpoch);
                    ballAttrsReady = true;
                }
                if (includeEnergy)
                {
                    const auto velocity =
                        BallCurrentVelocity(*pBall, fDeltaTimeMultiplier * pBall->fTimeSpeedMultiply);
                    const float speedSq = std::max(0.0f, ~velocity);
                    const float energy = .5f * BallShotMass(*pBall) * speedSq;
                    const float safeEnergy = std::isfinite(energy) && energy > 0.f ? energy : 0.f;
                    const float speedRatio = pBall->initialSpeedWorld > 1.0f
                        ? std::clamp(std::sqrt(speedSq) / pBall->initialSpeedWorld, 0.05f, 1.5f)
                        : 1.0f;
                    const float penetration = pBall->sectionAreaCm2 > 0.1f ? safeEnergy / pBall->sectionAreaCm2 : 0.0f;
                    ballAttributeCodes->Set(*AttributesPointer, BallAttributeCodes::Energy, safeEnergy);
                    ballAttributeCodes->Set(*AttributesPointer, BallAttributeCodes::SpeedRatio, speedRatio);
                    ballAttributeCodes->Set(*AttributesPointer, BallAttributeCodes::Penetration,
                                            std::isfinite(penetration) && penetration > 0.f ? penetration : 0.f);
                }
            };

            const float timeRate = fDeltaTimeMultiplier * pBall->fTimeSpeedMultiply;
            if (!pBall->airVelReady)
                InitBallAerodynamics(*pBall, pBallsType->dwGoodIndex, timeRate);
            const float stepDt = fDeltaTime * timeRate;
            // update ball time
            pBall->fTime += stepDt;
            bool underwaterFloorHit = false;
            if (pBall->launchedUnderwater || pBall->waterEntered)
            {
                const float dragRate = pBall->waterEntered ? 5.8f : 1.15f;
                const float gravScale = pBall->waterEntered ? 0.50f : 0.22f;
                const CVECTOR prevVel = pBall->waterVel;
                const float damp = stepDt > 0.f ? std::exp(-dragRate * stepDt) : 1.f;
                pBall->waterVel *= damp;
                pBall->waterVel.y -= AIHelper::fGravity * gravScale * stepDt;
                pBall->vPos = vSrc + (prevVel + pBall->waterVel) * (0.5f * stepDt);
                if (pBall->waterEntered && isBombsType)
                    pBall->waterPlungeRemaining -= stepDt;
                const float floorY = storm_metal::oceanFloorHeight(pBall->vPos.x, pBall->vPos.z) + 0.12f;
                if (pBall->vPos.y <= floorY)
                {
                    pBall->vPos.y = floorY;
                    underwaterFloorHit = true;
                }
                if (pSea && !pBall->waterEntered &&
                    pBall->vPos.y >= static_cast<SEA_BASE *>(pSea)->WaveXZ(pBall->vPos.x, pBall->vPos.z) &&
                    pBall->waterVel.y > 0.5f)
                {
                    const float spd = std::sqrt(~pBall->waterVel);
                    const float horiz = std::hypot(pBall->waterVel.x, pBall->waterVel.z);
                    pBall->launchedUnderwater = false;
                    pBall->vFirstPos = pBall->vPos;
                    pBall->fTime = 0.0f;
                    pBall->fRawAng = 0.0f;
                    pBall->fHeightMultiply = 1.0f;
                    pBall->fSpeedV0 = spd;
                    if (spd > 1e-4f)
                    {
                        pBall->fSinAngle = pBall->waterVel.y / spd;
                        pBall->fCosAngle = horiz / spd;
                    }
                    if (horiz > 1e-4f)
                    {
                        pBall->fDirX = pBall->waterVel.z / horiz;
                        pBall->fDirZ = pBall->waterVel.x / horiz;
                    }
                    // The air integrator steps airVel, set once at launch. Resume it
                    // from the damped underwater velocity, or the ball left the water
                    // at full muzzle speed and all underwater drag was undone.
                    pBall->airVel = pBall->waterVel;
                    const float waveY = static_cast<SEA_BASE *>(pSea)->WaveXZ(pBall->vPos.x, pBall->vPos.z);
                    core.Event(BALL_WATER_HIT, "lfff", pBall->iBallOwner, pBall->vPos.x, waveY, pBall->vPos.z);
                    static_cast<SEA_BASE *>(pSea)->StartImpactWave(pBall->vPos.x, pBall->vPos.z, 3.2f);
                }
                if (!fragment && !isGrapesType)
                {
                    const CVECTOR bubbleStep = pBall->vPos - vSrc;
                    const float bubbleSq = ~bubbleStep;
                    if (bubbleSq > 1e-6f)
                    {
                        const float bubbleLen = std::sqrt(bubbleSq);
                        const CVECTOR dir = bubbleStep * (1.f / bubbleLen);
                        tracerRibbons.push_back(
                            {pBall->vPos, pBall->vPos - dir * std::min(4.8f, bubbleLen * 1.6f + 0.55f),
                             isBombsType ? 0.14f : 0.085f, 0.9f, 0x55a8e4ffu, 0xc8ffffffu});
                    }
                }
            }
            else
            {
                const CVECTOR prevAirVel = pBall->airVel;
                const float airSpd = std::sqrt(std::max(0.0f, ~prevAirVel));
                const CVECTOR dragAccel = prevAirVel * (-pBall->airDragK * airSpd);
                const CVECTOR gravAccel = BallWorldAcceleration(*pBall, 1.0f);
                pBall->airVel += (dragAccel + gravAccel) * stepDt;
                pBall->vPos += (prevAirVel + pBall->airVel) * (0.5f * stepDt);
            }

            vDst = pBall->vPos;

            if (!pBall->sBallEvent.empty() && airburstGood < 0 && !fragment && !heated && !dart)
            {
                ensureBallAttrs(false);
                core.Event(pBall->sBallEvent.c_str(), "lllffffffs", pBall->iBallOwner, static_cast<uint32_t>(1),
                           pBallsType->dwGoodIndex, pBall->vPos.x, pBall->vPos.y, pBall->vPos.z, vSrc.x, vSrc.y,
                           vSrc.z);
            }

            if (pBall->pParticle)
            {
                CVECTOR vDir = !(vSrc - vDst);
                pBall->pParticle->SetEmitter(pBall->vPos, vDir);
            }

            float fRes = 2.0f;

            if (airburstGood >= 0) ensureBallAttrs(false);
            const bool burst = airburstGood >= 0 && TryAirburst(*pBall, vSrc, vDst, fragments, visualBursts);
            if (burst) fRes = 0.0f;
            // Bound every damage-producing ordinary trace before a detached
            // piece. A hit on distant material must never reach its old hull.
            const auto debrisHit = !burst && !fragment && airburstGood < 0 ? storm::ship::debris::Trace(vSrc, vDst)
                                                       : storm::ship::debris::Hit{};
            const CVECTOR traceDst = debrisHit ? vSrc + (vDst - vSrc) * debrisHit.fraction : vDst;
            const bool ordinaryBomb = !fragment && !heated && !dart && airburstGood < 0 && isBombsType;
            // Resolve the nearest solid before any damage-producing trace.
            // Other ammo keeps its existing admission and trace behavior.
            AIFort::CannonContact fortContact;
            float bombContact = 2.0f;
            bool bombLiveHit = false;
            enum { NoSurface, FortSurface, IslandSurface, WaterSurface } bombSurface = NoSurface;
            if (ordinaryBomb)
            {
                for (const auto &entry : shipCache)
                {
                    if (!entry.hasModel || entry.ownerIndex < 0 || entry.ownerIndex == pBall->iBallOwner)
                        continue;
                    if (!segmentHitsSphere(vSrc, traceDst, entry.center, entry.radius))
                        continue;
                    const float hit = entry.ship->Trace(vSrc, traceDst);
                    if (hit < bombContact)
                    {
                        bombContact = hit;
                        bombLiveHit = !entry.dead;
                    }
                }
                const auto surface = [&](float hit, decltype(bombSurface) kind)
                {
                    if (hit < bombContact)
                    {
                        bombContact = hit;
                        bombLiveHit = false;
                        bombSurface = kind;
                    }
                };
                if (AIFort::pAIFort)
                {
                    fortContact = AIFort::pAIFort->QueryCannonContact(vSrc, traceDst);
                    surface(fortContact.fraction, FortSurface);
                }
                if (pIsland) surface(pIsland->Trace(vSrc, traceDst), IslandSurface);
                if (!pBall->launchedUnderwater && !pBall->waterEntered)
                    surface(BombWaterTrace(pSea, vSrc, traceDst), WaterSurface);
            }
            // Keep the existing ship/rigging pass, but never let it reach
            // beyond the nearest environmental receiver.
            float environmentContact = 2.0f;
            enum { NoEnvironment, FortEnvironment, IslandEnvironment, WaterEnvironment } environment = NoEnvironment;
            if (!ordinaryBomb && !fragment && !burst)
            {
                if (AIFort::pAIFort)
                {
                    fortContact = AIFort::pAIFort->QueryCannonContact(vSrc, traceDst);
                    if (fortContact.fraction < environmentContact)
                        environmentContact = fortContact.fraction, environment = FortEnvironment;
                }
                const float land = pIsland ? pIsland->Trace(vSrc, traceDst) : 2.0f;
                if (land >= 0.0f && land < environmentContact)
                    environmentContact = land, environment = IslandEnvironment;
                const float water = (!pBall->launchedUnderwater && !pBall->waterEntered && pSea)
                                        ? static_cast<SEA_BASE *>(pSea)->QueryCannonContact(vSrc, traceDst)
                                        : 2.0f;
                if (water >= 0.0f && water < environmentContact)
                    environmentContact = water, environment = WaterEnvironment;
            }
            const float bombTraceFraction = ordinaryBomb ?
                                            std::min(1.0f, bombContact + (bombSurface == NoSurface ? 0.00001f : 0.0f)) :
                                            std::min(1.0f, environmentContact);
            const CVECTOR damageDst = vSrc+(traceDst-vSrc)*bombTraceFraction;
            if (fragment)
            {
                // Trace-only solid contacts cannot duplicate hull/crew/fort damage.
                if (pIsland) fRes = std::min(fRes, pIsland->Trace(vSrc, vDst));
                if (AIFort::pAIFort) fRes = std::min(fRes, AIFort::pAIFort->Trace(vSrc, vDst));
                for (const auto &entry : shipCache)
                {
                    if (!entry.dead && entry.hasModel && segmentHitsSphere(vSrc, vDst, entry.center, entry.radius))
                        fRes = std::min(fRes, entry.ship->Trace(vSrc, vDst));
                }
                // Water owns the collision position, wave height and splash event.
                if (pSea)
                {
                    const float water = pSea->Trace(vSrc, vDst);
                    if (water <= 1.0f && water < fRes)
                    {
                        AttributesPointer->SetAttributeUseDword("CurrentAirburstFragment", 1);
                        fRes = pSea->Cannon_Trace(pBall->iBallOwner, vSrc, vDst);
                    }
                }
                if (pBall->fTime > 3.0f) fRes = 0.0f;
            }

            // sail trace
            // Volumetric rigging hits: the traces below are zero-radius rays, so
            // thin mast poles and cloth gaps let balls through untouched. Knippels
            // are a spinning chained pair (~2 m span), grapes spread; round shot
            // and bombs keep their visual size. Hull, fort, island and sea traces
            // stay exact rays on purpose: only rigging grows.
            float fRigRadius = pBallsType->fSize * 0.5f * pBall->fSizeMultiply;
            if (isKnippelsType)
                fRigRadius = 1.0f * pBall->fSizeMultiply;
            else if (isGrapesType)
                fRigRadius = 0.35f * pBall->fSizeMultiply;

            const bool canCheckShips = !burst && !fragment &&
                (bombTraceFraction > 0.0f || (ordinaryBomb && bombSurface == NoSurface));
            bool nearAnyShip = false;
            if (canCheckShips)
            {
                for (const auto &entry : shipCache)
                {
                    if (segmentHitsSphere(vSrc, damageDst, entry.center, entry.radius + fRigRadius))
                    {
                        nearAnyShip = true;
                        break;
                    }
                }
            }

            if (nearAnyShip && pSail)
            {
                ensureBallAttrs(true);
                pSail->SetCannonTraceRadius(fRigRadius);
                pSail->Cannon_Trace(pBall->iBallOwner, vSrc, damageDst);
                pSail->SetCannonTraceRadius(0.0f);
            }

            entid_t directShip{};
            if (nearAnyShip)
            {
                ensureBallAttrs(true);
                for (const auto &entry : shipCache)
                {
                    if (airburstGood >= 0 && entry.dead) continue;
                    if (!segmentHitsSphere(vSrc, damageDst, entry.center, entry.radius + fRigRadius))
                        continue;
                    entry.trace->SetCannonTraceRadius(fRigRadius);
                    fRes = entry.trace->Cannon_Trace(pBall->iBallOwner, vSrc, damageDst);
                    entry.trace->SetCannonTraceRadius(0.0f);
                    if (fRes <= 1.0f)
                    {
                        fRes *= bombTraceFraction;
                        directShip = entry.id;
                        break;
                    }
                }
            }

            if (!ordinaryBomb && !fragment && fRes > 1.0f && environmentContact <= 1.0f)
            {
                ensureBallAttrs(true);
                if (environment == FortEnvironment)
                {
                    AIFort::pAIFort->DispatchCannonContact(pBall->iBallOwner, vSrc, traceDst, fortContact);
                    fRes = environmentContact;
                }
                else if (environment == IslandEnvironment)
                    fRes = pIsland->Cannon_Trace(pBall->iBallOwner, vSrc, traceDst);
                else if (environment == WaterEnvironment)
                {
                    fRes = pSea->Cannon_Trace(pBall->iBallOwner, vSrc, traceDst);
                    if (fRes <= 1.0f && !isGrapesType && !pBall->waterEntered && !pBall->launchedUnderwater && !debrisHit &&
                        (HashBallEntry(*pBall) % 10u) < 8u)
                    {
                        pBall->waterEntered = true;
                        pBall->vPos = vSrc + (traceDst - vSrc) * fRes;
                        pBall->waterVel = BallWorldVelocity(*pBall, pBall->fTime, 1.0f) * 0.52f;
                        fRes = 2.0f;
                    }
                }
            }

            bool bombTouchedWater = false;
            bool underwaterDelayedBlast = false;
            // Resolve the water cue only once the fuze decision is known.
            if (ordinaryBomb && !fragment && fRes > 1.0f && pSea &&
                bombSurface == WaterSurface && bombContact <= 1.0f)
            {
                const uint32_t entryHash = HashBallEntry(*pBall);
                if (!pBall->waterEntered && !pBall->launchedUnderwater && !debrisHit && (entryHash % 100u) >= 35u)
                {
                    const CVECTOR entryPt = vSrc + (traceDst - vSrc) * bombContact;
                    core.Event("Ball_BombWaterContact", "lfffl", pBall->iBallOwner,
                               entryPt.x, entryPt.y, entryPt.z, int32_t(0));
                    static_cast<SEA_BASE *>(pSea)->StartImpactWave(entryPt.x, entryPt.z, 3.8f);
                    pBall->waterEntered = true;
                    pBall->waterPlungeRemaining = 0.08f + 0.22f * float(entryHash % 101u) * 0.01f;
                    pBall->vPos = entryPt;
                    pBall->waterVel = BallWorldVelocity(*pBall, pBall->fTime, 1.0f) * 0.44f;
                }
                else
                {
                    ensureBallAttrs(true);
                    fRes = bombContact;
                    bombTouchedWater = true;
                }
            }

            // fort trace
            if (ordinaryBomb && !fragment && fRes > 1.0f && AIFort::pAIFort &&
                bombSurface == FortSurface)
            {
                ensureBallAttrs(true);
                AIFort::pAIFort->DispatchCannonContact(pBall->iBallOwner, vSrc, traceDst, fortContact);
                fRes = fortContact.fraction;
            }

            // island trace
            if (ordinaryBomb && !fragment && fRes > 1.0f && pIsland && bombSurface == IslandSurface)
            {
                ensureBallAttrs(true);
                fRes = pIsland->Cannon_Trace(pBall->iBallOwner, vSrc, traceDst);
            }

            if (debrisHit)
            {
                if (fRes <= 1.0f)
                    fRes *= debrisHit.fraction; // back to the original segment's parameter
                else
                {
                    const float hitTimeRate = fDeltaTimeMultiplier * pBall->fTimeSpeedMultiply;
                    const float hitTime = pBall->fTime - fDeltaTime * hitTimeRate * (1.0f - debrisHit.fraction);
                    const CVECTOR hitVel = (pBall->waterEntered || pBall->launchedUnderwater)
                                               ? pBall->waterVel * hitTimeRate
                                               : BallWorldVelocity(*pBall, hitTime, hitTimeRate);
                    storm::ship::debris::Impact(debrisHit, hitVel, BallShotMass(*pBall), pBall->iBallOwner);
                    fRes = debrisHit.fraction;
                }
            }

            const bool plungeBombStop =
                ordinaryBomb && !fragment && fRes > 1.0f &&
                ((pBall->waterEntered && pBall->waterPlungeRemaining <= 0.0f) ||
                 ((pBall->waterEntered || pBall->launchedUnderwater) &&
                  (underwaterFloorHit || (~pBall->waterVel < 36.0f))));
            const bool underwaterDissipate =
                !ordinaryBomb && !fragment && fRes > 1.0f &&
                (pBall->waterEntered || pBall->launchedUnderwater) &&
                (underwaterFloorHit || (~pBall->waterVel < 49.0f));
            if (plungeBombStop)
            {
                ensureBallAttrs(true);
                fRes = 1.0f;
                underwaterDelayedBlast = true;
            }
            else if (underwaterDissipate)
            {
                ensureBallAttrs(true);
                fRes = 1.0f;
            }

            if (!fragment && !burst && !pBall->closestPassReported)
            {
                // Closest audible point on the real, contact-truncated world
                // segment. Camera rotation must not manufacture more passes.
                const CVECTOR segment = (vDst-vSrc)*std::min(fRes, 1.f);
                const float lengthSquared = ~segment;
                if (lengthSquared > 1.e-6f) {
                    const float along = ((listener-vSrc) | segment) / lengthSquared;
                    if (along > 0.f && along <= 1.f) {
                        const CVECTOR closest = vSrc + segment*along;
                        if ((~(closest-listener)) <= fBallFlySoundDistance*fBallFlySoundDistance) {
                            pBall->closestPassReported = true;
                            core.Event(BALL_FLY_NEAR_CAMERA, "fff", closest.x, closest.y, closest.z);
                        }
                    }
                }
            }

            // delete ball
            if (fRes <= 1.0f)
            {
                if (!fragment) ensureBallAttrs(true);
                if (!fragment && !underwaterDissipate && pBall->iBallOwner == playerIndex && pBall->dartViewLaunch) ++dartHits;
                const bool bombDetonated = ordinaryBomb && BombContactDetonates(bombLiveHit || underwaterDelayedBlast);
                const CVECTOR contactPoint = vSrc + (vDst-vSrc)*fRes;
                if (bombTouchedWater)
                    core.Event("Ball_BombWaterContact", "lfffl", pBall->iBallOwner,
                               contactPoint.x, contactPoint.y, contactPoint.z, int32_t(bombDetonated));
                if (bombDetonated)
                {
                    CVECTOR impact = contactPoint;
                    if (~(vDst-vSrc) > 1e-8f) impact -= !(vDst-vSrc)*0.01f;
                    // Ship contact and water already own their audio.
                    const int effectSurface = bombLiveHit || bombTouchedWater || underwaterDelayedBlast ? 0 : 1;
                    AddBlastWave(impact, false);
                    core.Event("Ball_BombExplosion", "fffl", impact.x, impact.y, impact.z, effectSurface);
                    if (underwaterDelayedBlast && pSea)
                    {
                        auto *seaBase = static_cast<SEA_BASE *>(pSea);
                        seaBase->StartImpactWave(impact.x, impact.z, 9.5f);
                    }
                    BombBlast(*pBall, impact, directShip);
                }
                if (!pBall->sBallEvent.empty() && airburstGood < 0 && !fragment && !heated && !dart)
                {
                    core.Event(pBall->sBallEvent.c_str(), "lllffffff", pBall->iBallOwner, static_cast<uint32_t>(0),
                               pBallsType->dwGoodIndex, pBall->vPos.x, pBall->vPos.y, pBall->vPos.z, vSrc.x, vSrc.y,
                               vSrc.z);
                    pBall->sBallEvent.clear();
                }

                if (pBall->pParticle)
                {
                    pBall->pParticle->StopEmitter();
                    pBall->pParticle = nullptr;
                }
                // pBallsType->Balls.ExtractNoShift(j);
                pBallsType->Balls[j] = pBallsType->Balls.back();
                pBallsType->Balls.pop_back();
                j--;

                continue;
            }

            if (!fragment && pBall->iBallOwner == playerIndex && pBall->dartViewLaunch)
            {
                ++playerDarts;
                if (!viewBall || pBall->fTime > viewBall->fTime) viewBall = pBall;
            }
            if (dart)
            {
                if (dartTexture >= 0)
                {
                    RS_RECT sprite{};
                    sprite.vPos = pBall->vPos;
                    sprite.dwColor = 0xFFFFFF;
                    sprite.fSize = dartSize * pBall->fSizeMultiply;
                    dartRects.push_back(sprite);
                    dartDirections.push_back(vDst-vSrc);
                }
                const CVECTOR step = vDst - vSrc;
                const float traveled = (pBall->vPos - pBall->vFirstPos).GetLength();
                const float length = std::min(7.5f, traveled);
                if ((~step) > 1.e-6f && length > 0.15f)
                {
                    const CVECTOR direction = !step;
                    tracerRibbons.push_back({vDst, vDst - direction * length, 0.045f, 1.15f, 0x8824201Cu, 0xDCFFF0C8u});
                }
            }
            else if (pBall->sBallEvent.empty() || airburstGood >= 0 || fragment || heated)
            {
                if (!fragment && !pBall->waterEntered && !pBall->launchedUnderwater)
                {
                    const CVECTOR velDir = pBall->airVelReady ? pBall->airVel : (vDst - vSrc);
                    const float traveled = (pBall->vPos - pBall->vFirstPos).GetLength();
                    if ((~velDir) > 1.e-4f && traveled > 0.25f)
                    {
                        const CVECTOR direction = !velDir;
                        if (isGrapesType)
                        {
                            const float length = std::min(1.6f, traveled);
                            tracerRibbons.push_back({vDst, vDst - direction * length, 0.028f, 1.15f, 0x7024201Cu, 0xD8FFF0B8u});
                        }
                        else if (airburstGood >= 0 || storm::iEquals(pBallsType->sName, "Bombs") || heated)
                        {
                            const float length = std::min(3.6f, traveled);
                            tracerRibbons.push_back({vDst, vDst - direction * length, 0.048f, 1.15f, 0x80281C14u, 0xE8FFB060u});
                        }
                        else
                        {
                            const float length = std::min(3.2f, traveled);
                            tracerRibbons.push_back({vDst, vDst - direction * length, 0.040f, 1.15f, 0x68242426u, 0xC8DCE4ECu});
                        }
                    }
                }
                aBallRects.push_back(RS_RECT{});
                // RS_RECT * pRSR = &aBallRects[aBallRects.Add()];
                RS_RECT *pRSR = &aBallRects.back();
                pRSR->vPos = pBall->vPos;
                pRSR->dwColor = heated ? 0x00FF6040 : (fragment ? 0x00FFAA40 : 0xFFFFFF);
                pRSR->dwSubTexture = fragment ? 2 : pBallsType->dwSubTexIndex;
                pRSR->fAngle = pBall->fTime * 3.0f;
                pRSR->fSize = fragment ? 0.09f : pBallsType->fSize * pBall->fSizeMultiply;
            }
        }
    }
    if (playerDarts && !hadPlayerDarts)
    {
        ++dartSequence;
        dartHits = 0;
    }
    hadPlayerDarts = playerDarts != 0;
    dartView->SetAttributeUseDword("sequence", dartSequence);
    dartView->SetAttributeUseDword("inFlight", playerDarts);
    dartView->SetAttributeUseDword("hits", dartHits);
    if (viewBall)
    {
        const auto velocity = BallCurrentVelocity(*viewBall, fDeltaTimeMultiplier*viewBall->fTimeSpeedMultiply);
        dartView->SetAttributeUseDword("target", viewBall->dartTargetIndex);
        dartView->SetAttributeUseFloat("targetX", viewBall->dartTarget.x);
        dartView->SetAttributeUseFloat("targetY", viewBall->dartTarget.y);
        dartView->SetAttributeUseFloat("targetZ", viewBall->dartTarget.z);
        dartView->SetAttributeUseFloat("x", viewBall->vPos.x);
        dartView->SetAttributeUseFloat("y", viewBall->vPos.y);
        dartView->SetAttributeUseFloat("z", viewBall->vPos.z);
        dartView->SetAttributeUseFloat("dx", velocity.x);
        dartView->SetAttributeUseFloat("dy", velocity.y);
        dartView->SetAttributeUseFloat("dz", velocity.z);
    }
    if (!fragments.empty())
    {
        // Every reference into Balls is now out of use; insertion is safe.
        for (auto &type : aBallTypes)
        {
            if (!storm::iEquals(type.sName, "Bombs")) continue;
            for (auto &shot : fragments)
            {
                if (auto particle = core.GetEntityId("particles"))
                    shot.pParticle = (VPARTICLE_SYSTEM *)core.Send_Message(
                        particle, "lsffffffll", PS_CREATE_NAVAL_EFFECT, "grapes_tracer", shot.vPos.x,
                        shot.vPos.y, shot.vPos.z, 0.0f, 1.0f, 0.0f, 100000, 7);
                type.Balls.push_back(shot);
            }
            break;
        }
    }
}

// Short-lived scene-local billboards. No entity, texture, save field or
// full-screen pass is created; saturation drops new waves, not old ones.
void AIBalls::AddBlastWave(const CVECTOR &center, bool shrapnel)
{
    if (!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z)) return;
    for (auto &wave : blastWaves)
        if (wave.age < 0.0f) { wave = {center, 0.0f, shrapnel}; return; }
}

void AIBalls::AdvanceBlastWaves(float seconds)
{
    if (!std::isfinite(seconds) || seconds <= 0.0f) return;
    for (auto &wave : blastWaves)
        if (wave.age >= 0.0f) {
            wave.age += seconds;
            if (wave.age >= (wave.shrapnel ? 0.60f : 0.42f)) wave.age = -1.0f;
        }
}

void AIBalls::DrawBlastWaves()
{
    constexpr size_t segments = 24;
    struct CirclePoint { float x, y; };
    static const auto circle = [] {
        std::array<CirclePoint, segments> points{};
        for (size_t i = 0; i < segments; ++i) {
            const float angle = 6.28318530718f * float(i) / float(segments);
            points[i] = {std::cos(angle), std::sin(angle)};
        }
        return points;
    }();
    blastWaveVertices.clear();
    blastWaveVertices.reserve(MaxBlastWaves * segments * 12);
    CVECTOR camera, angles; float fov = 0.0f;
    rs->GetCamera(camera, angles, fov);
    for (const auto &wave : blastWaves)
    {
        if (wave.age < 0.0f) continue;
        const float duration = wave.shrapnel ? 0.60f : 0.42f;
        const float t = std::clamp(wave.age / duration, 0.0f, 1.0f);
        const float radius = (wave.shrapnel ? 5.0f : 2.8f) * (0.06f + 0.94f * (1.0f - (1.0f-t)*(1.0f-t)));
        const float intensity = std::min(1.0f, t * 10.0f) * (1.0f-t) * (1.0f-t);
        const uint32_t alpha = static_cast<uint32_t>((wave.shrapnel ? 145.0f : 180.0f) * intensity);
        if (alpha == 0) continue;
        const uint32_t rgb = wave.shrapnel ? 0x00BFDFFFu : 0x00FFD5A0u;
        const uint32_t edge = rgb, middle = rgb | (alpha << 24);
        auto normal = camera-wave.center;
        if ((~normal) < 1.e-8f) normal = CVECTOR(0.f,0.f,1.f);
        else normal = !normal;
        const CVECTOR reference = std::abs(normal.y) > .95f ? CVECTOR(1.f,0.f,0.f) : CVECTOR(0.f,1.f,0.f);
        const CVECTOR right = !(reference ^ normal);
        const CVECTOR up = !(normal ^ right);
        const auto point = [&](size_t i, float r) {
            return wave.center + (right * circle[i].x + up * circle[i].y) * r;
        };
        const auto vertex = [&](const CVECTOR &p, uint32_t color) { blastWaveVertices.push_back({p,color}); };
        for (size_t i = 0; i < segments; ++i) {
            const size_t j = (i+1) % segments;
            const auto a=point(i,radius*.88f), b=point(j,radius*.88f);
            const auto c=point(i,radius), d=point(j,radius);
            const auto e=point(i,radius*1.12f), f=point(j,radius*1.12f);
            vertex(a,edge); vertex(b,edge); vertex(c,middle);
            vertex(b,edge); vertex(d,middle); vertex(c,middle);
            vertex(c,middle); vertex(d,middle); vertex(e,edge);
            vertex(d,middle); vertex(f,edge); vertex(e,edge);
        }
    }
    if (blastWaveVertices.empty()) return;
    CMatrix world;
    rs->GetTransform(storm_render::TransformWorld, world);
    rs->SetTransform(storm_render::TransformWorld, CMatrix());
    rs->DrawPrimitiveUP(storm_render::PrimitiveTriangleList,
        storm_render::vertexFormat::xyz | storm_render::vertexFormat::diffuse,
        blastWaveVertices.size()/3, blastWaveVertices.data(), sizeof(RS_LINE), "DartTracer");
    rs->SetTransform(storm_render::TransformWorld, world);
}

void AIBalls::DrawTracerRibbons()
{
    if (tracerRibbons.empty()) return;
    tracerVertices.clear();
    tracerVertices.reserve(tracerRibbons.size() * 12);
    CVECTOR camera, angles;
    float fov = 0.0f;
    AIHelper::pRS->GetCamera(camera, angles, fov);
    storm_render::Viewport viewport{};
    AIHelper::pRS->GetViewport(&viewport);
    const float pixelsPerUnit = 0.5f * static_cast<float>(viewport.Height) *
                                std::abs(AIHelper::pRS->GetProjection().m[1][1]);
    const auto emitQuad = [&](const CVECTOR &head, const CVECTOR &tail, const CVECTOR &side,
                              float headHalf, float tailHalf, uint32_t headColor) {
        const uint32_t tailColor = headColor & 0x00FFFFFFu;
        const CVECTOR h0 = head - side * headHalf;
        const CVECTOR h1 = head + side * headHalf;
        const CVECTOR t0 = tail - side * tailHalf;
        const CVECTOR t1 = tail + side * tailHalf;
        tracerVertices.push_back({h0, headColor});
        tracerVertices.push_back({h1, headColor});
        tracerVertices.push_back({t1, tailColor});
        tracerVertices.push_back({h0, headColor});
        tracerVertices.push_back({t1, tailColor});
        tracerVertices.push_back({t0, tailColor});
    };
    for (const auto &ribbon : tracerRibbons)
    {
        const CVECTOR axis = ribbon.head - ribbon.tail;
        const float axisLenSq = ~axis;
        if (!(axisLenSq > 1.e-6f)) continue;
        const CVECTOR dir = axis * (1.0f / std::sqrt(axisLenSq));
        const CVECTOR mid = (ribbon.head + ribbon.tail) * 0.5f;
        const CVECTOR toCam = camera - mid;
        const float dist = std::sqrt(~toCam);
        CVECTOR side = toCam ^ dir;
        const float sideLenSq = ~side;
        if (!(sideLenSq > 1.e-8f)) continue;
        side *= 1.0f / std::sqrt(sideLenSq);
        float coreHalf = ribbon.halfWidth;
        if (pixelsPerUnit > 1.0f && std::isfinite(dist) && dist > 1.0f)
            coreHalf = std::max(coreHalf, (ribbon.minPixels * dist) / (2.0f * pixelsPerUnit));
        const float outerHalf = coreHalf * 1.95f;
        // Dark smoke backing first so tracers stay crisp against bright sky/clouds,
        // then bright warm core for contrast against dark sea and ship hulls.
        emitQuad(ribbon.head, ribbon.tail, side, outerHalf, outerHalf * 0.35f, ribbon.outerColor);
        emitQuad(ribbon.head, ribbon.tail, side, coreHalf, coreHalf * 0.15f, ribbon.coreColor);
    }
    if (tracerVertices.empty()) return;
    CMatrix world;
    AIHelper::pRS->GetTransform(storm_render::TransformWorld, world);
    AIHelper::pRS->SetTransform(storm_render::TransformWorld, CMatrix());
    AIHelper::pRS->DrawPrimitiveUP(storm_render::PrimitiveTriangleList,
        storm_render::vertexFormat::xyz | storm_render::vertexFormat::diffuse,
        tracerVertices.size() / 3, tracerVertices.data(), sizeof(RS_LINE), "DartTracer");
    AIHelper::pRS->SetTransform(storm_render::TransformWorld, world);
}

void AIBalls::Realize(uint32_t Delta_Time)
{
    DrawBlastWaves();
    DrawTracerRibbons();
    if (!dartRects.empty() && dartTexture >= 0)
    {
        // The optional impact view is applied after Execute. Align the sprite
        // in the camera that actually draws it, including perspective motion.
        auto view = AIHelper::pRS->GetView();
        storm_render::Viewport viewport{};
        AIHelper::pRS->GetViewport(&viewport);
        const float pixelsPerUnit = .5f * viewport.Height * std::abs(AIHelper::pRS->GetProjection().m[1][1]);
        CMatrix rotation;
        view.Get3X3(rotation);
        for (size_t i=0; i<dartRects.size(); ++i)
        {
            const CVECTOR position = view * dartRects[i].vPos;
            // The thin authored dart disappears below one pixel in the normal
            // stern camera. Keep its outer sprite at eight pixels; the world
            // projectile, swept collision and existing tracer stay unchanged.
            if (pixelsPerUnit > 0.f && position.z > 0.f)
                dartRects[i].fSize = std::max(dartRects[i].fSize, 4.f * position.z / pixelsPerUnit);
            const CVECTOR direction = rotation * dartDirections[i];
            const float x = position.z*direction.x-position.x*direction.z;
            const float y = position.z*direction.y-position.y*direction.z;
            dartRects[i].fAngle = x*x+y*y > .000001f ?
                std::atan2(-y,x)-std::atan2(-.64f,.77f) : 0.f;
        }
        AIHelper::pRS->TextureSet(0, dartTexture);
        AIHelper::pRS->DrawRects(dartRects.data(), dartRects.size(), "Cannonballs", 1, 1);
        dartRects.clear();
    }
    if (aBallRects.size())
    {
        AIHelper::pRS->TextureSet(0, dwTextureIndex);
        AIHelper::pRS->DrawRects(&aBallRects[0], aBallRects.size(), "Cannonballs", dwSubTexX, dwSubTexY);
        static const bool tour = std::getenv("STORM_METAL_CAPTURE_FRAMES") != nullptr;
        static bool reported = false;
        if (tour && !reported) {
            std::fprintf(stderr, "[TourSalvo] sprites=%zu\n", aBallRects.size());
            reported = true;
        }
        aBallRects.clear();
    }

    dwFireBallFromCameraTime += Delta_Time;
    /*
  #ifndef _XBOX
    if (core.Controls->GetDebugAsyncKeyState('C') < 0 && dwFireBallFromCameraTime > 30 &&
  AttributesPointer->GetAttributeAsDword("FireBallFromCamera", 0) != 0)
    {
      dwFireBallFromCameraTime = 0;
      FireBallFromCamera();
    }
  #endif
  */
}

uint32_t AIBalls::AttributeChanged(ATTRIBUTES *pAttributeChanged)
{
    // Synchronous sea-contact safety query; the live native records own truth.
    if (*pAttributeChanged == "queryActiveCount")
    {
        uint32_t count = 0;
        for (const auto &type : aBallTypes)
            count += static_cast<uint32_t>(type.Balls.size());
        AttributesPointer->SetAttributeUseDword("activeCount", count);
        return 0;
    }

    if (*pAttributeChanged == "clear")
    {
        for (auto &wave : blastWaves) wave.age = -1.0f;
        for (auto &aBallType : aBallTypes)
        {
            BALL_TYPE *pBallsType = &aBallType;

            for (auto &Ball : pBallsType->Balls)
            {
                BALL_PARAMS *pBall = &Ball;

                pBall->sBallEvent.clear();

                if (pBall->pParticle)
                {
                    pBall->pParticle->Stop();
                    STORM_DELETE(pBall->pParticle);
                }
            }

            pBallsType->Balls.clear();
        }

        return 0;
    }

    if (*pAttributeChanged == "add")
    {
        AddBall(AttributesPointer);
        return 0;
    }

    if (*pAttributeChanged == "isDone")
    {
        // load common parameters
        fBallFlySoundDistance = AttributesPointer->GetAttributeAsFloat("BallFlySoundDistance");
        fDeltaTimeMultiplier = AttributesPointer->GetAttributeAsFloat("SpeedMultiply");
        sTextureName = to_string(AttributesPointer->GetAttribute("Texture"));
        dwSubTexX = AttributesPointer->GetAttributeAsDword("SubTexX");
        dwSubTexY = AttributesPointer->GetAttributeAsDword("SubTexY");

        dwTextureIndex = AIHelper::pRS->TextureCreate(sTextureName.c_str());
        if (dartTexture >= 0) AIHelper::pRS->TextureRelease(dartTexture);
        dartTexture = -1;
        if (const char *name = AttributesPointer->GetAttribute("DartTexture"))
            dartTexture = AIHelper::pRS->TextureCreate(name);
        dartSize = AttributesPointer->GetAttributeAsFloat("DartSize", DefaultDartSize);

        // install balls
        ATTRIBUTES *pAPBalls = AttributesPointer->GetAttributeClass("Balls");
        uint32_t dwIdx = 0;
        while (pAPBalls && true)
        {
            const char *pName = pAPBalls->GetAttributeName(dwIdx);
            if (!pName)
                break;
            ATTRIBUTES *pAP = pAPBalls->GetAttributeClass(pName);
            if (!pAP)
                break;

            BALL_TYPE ballType;
            ballType.sName = pName;
            ballType.dwSubTexIndex = pAP->GetAttributeAsDword("SubTexIndex");
            ballType.dwGoodIndex = pAP->GetAttributeAsDword("GoodIndex");
            ballType.fSize = pAP->GetAttributeAsFloat("Size");
            ballType.fWeight = pAP->GetAttributeAsFloat("Weight");

            if (pAP->GetAttribute("Particle"))
                ballType.sParticleName = to_string(pAP->GetAttribute("Particle"));

            aBallTypes.push_back(ballType);

            dwIdx++;
        }
        return 0;
    }
    return 0;
}

uint64_t AIBalls::ProcessMessage(MESSAGE &message)
{
    if (message.Long() == MSG_MODEL_RELEASE)
    {
        for (auto &aBallType : aBallTypes)
            for (uint32_t j = 0; j < aBallType.Balls.size(); j++)
            {
                BALL_PARAMS *pBall = &aBallType.Balls[j];

                if (pBall->pParticle)
                {
                    pBall->pParticle->Stop();
                    STORM_DELETE(pBall->pParticle);
                }
            }
    }
    return 0;
}

void BALL_PARAMS::Save(CSaveLoad *pSL)
{
    pSL->SaveVector(vFirstPos);
    pSL->SaveVector(vPos);
    // pSL->SaveDword(reinterpret_cast<uint32_t>(pParticle));
    pSL->SaveQword(reinterpret_cast<uint64_t>(pParticle));
    pSL->SaveString(sBallEvent + "|@surrender-epoch:" + std::to_string(surrenderEpoch));
    pSL->SaveLong(iBallOwner);
    pSL->SaveFloat(fTime);
    pSL->SaveFloat(fSpeedV0);
    pSL->SaveFloat(fDirX);
    pSL->SaveFloat(fDirZ);
    pSL->SaveFloat(fSinAngle);
    pSL->SaveFloat(fCosAngle);
    pSL->SaveFloat(fHeightMultiply);
    pSL->SaveFloat(fSizeMultiply);
    pSL->SaveFloat(fTimeSpeedMultiply);
    pSL->SaveFloat(fMaxFireDistance);
    pSL->SaveFloat(fRawAng);
    pSL->SaveDword(dwCannonType);
}

void AIBalls::Save(CSaveLoad *pSL)
{
    for (auto &aBallType : aBallTypes)
    {
        pSL->SaveDword(aBallType.Balls.size());

        for (uint32_t j = 0; j < aBallType.Balls.size(); j++)
        {
            aBallType.Balls[j].Save(pSL);
        }
    }
}

void BALL_PARAMS::Load(CSaveLoad *pSL)
{
    vFirstPos = pSL->LoadVector();
    vPos = pSL->LoadVector();
    // pParticle = reinterpret_cast<VPARTICLE_SYSTEM *>(pSL->LoadDword());
    pParticle = reinterpret_cast<VPARTICLE_SYSTEM *>(pSL->LoadQword());
    sBallEvent = pSL->LoadString();
    const auto marker = sBallEvent.rfind("|@surrender-epoch:");
    if (marker != std::string::npos) {
        const auto number = sBallEvent.c_str() + marker + sizeof("|@surrender-epoch:") - 1;
        char *end = nullptr;
        const auto value = std::strtoul(number, &end, 10);
        if (end != number && *end == '\0' && value <= UINT32_MAX) {
            surrenderEpoch = static_cast<uint32_t>(value);
            sBallEvent.resize(marker);
        }
    }
    dartGood = TaggedGood(*this, "@dart:");
    dartViewLaunch = false;
    iBallOwner = pSL->LoadLong();
    fTime = pSL->LoadFloat();
    fSpeedV0 = pSL->LoadFloat();
    fDirX = pSL->LoadFloat();
    fDirZ = pSL->LoadFloat();
    fSinAngle = pSL->LoadFloat();
    fCosAngle = pSL->LoadFloat();
    fHeightMultiply = pSL->LoadFloat();
    fSizeMultiply = pSL->LoadFloat();
    fTimeSpeedMultiply = pSL->LoadFloat();
    fMaxFireDistance = pSL->LoadFloat();
    fRawAng = pSL->LoadFloat();
    dwCannonType = pSL->LoadDword();
    auto *characters = static_cast<VDATA *>(core.GetScriptVariable("Characters"));
    auto *owner = characters && characters->IsArray() && iBallOwner >= 0 &&
        static_cast<uint32_t>(iBallOwner) < characters->GetElementsNum() ? characters->GetAClass(iBallOwner) : nullptr;
    if (const auto pose = storm_sea_atlas::Frame::LegacyPose(owner))
    {
        vFirstPos = pose->Point(vFirstPos);
        vPos = pose->Point(vPos);
        const auto direction = pose->Vector(CVECTOR(fDirX, 0.f, fDirZ));
        fDirX = direction.x; fDirZ = direction.z;
    }
}

void AIBalls::Load(CSaveLoad *pSL)
{
    for (auto &wave : blastWaves) wave.age = -1.0f;
    for (auto &aBallType : aBallTypes)
    {
        const uint32_t dwNum = pSL->LoadDword();

        auto balls_size = std::size(aBallType.Balls);
        aBallType.Balls.resize(balls_size + dwNum);
        for (uint32_t j = 0; j < dwNum; j++)
        {
            // BALL_PARAMS * pB = &aBallTypes[i].Balls[aBallTypes[i].Balls.Add()];
            BALL_PARAMS &pB = aBallType.Balls[balls_size + j];
            pB.Load(pSL);
            if (pB.pParticle && pB.dartGood < 0)
            {
                pB.pParticle = nullptr;
                if (!AirburstFragment(pB) && aBallType.sParticleName.empty())
                    continue;
                if (auto eidParticle = core.GetEntityId("particles"))
                {
                    if (AirburstFragment(pB) || AirburstGood(pB) >= 0)
                    {
                        const bool fragment = AirburstFragment(pB);
                        pB.pParticle = (VPARTICLE_SYSTEM *)core.Send_Message(
                            eidParticle, "lsffffffll", PS_CREATE_NAVAL_EFFECT,
                            fragment ? "grapes_tracer" : aBallType.sParticleName.c_str(),
                            pB.vFirstPos.x, pB.vFirstPos.y, pB.vFirstPos.z, 0.0f, 1.0f, 0.0f, 100000, fragment ? 7 : 8);
                        if (pB.pParticle) pB.pParticle->SetEmitter(pB.vPos, CVECTOR(0.0f, 1.0f, 0.0f));
                    }
                    else
                        pB.pParticle = (VPARTICLE_SYSTEM *)core.Send_Message(
                            eidParticle, "lsffffffl", PS_CREATE_RIC, aBallType.sParticleName.c_str(),
                            pB.vPos.x, pB.vPos.y, pB.vPos.z, 0.0f, 1.0f, 0.0f, 100000);
                }
            }
            else if (pB.dartGood >= 0) pB.pParticle = nullptr;
        }
    }
}
