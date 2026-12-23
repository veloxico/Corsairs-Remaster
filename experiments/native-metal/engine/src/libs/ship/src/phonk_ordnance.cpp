#include "ship.h"
#include "ocean_floor.hpp"
#include "phonk_ordnance.hpp"
#include "ship_hull_cleave_policy.hpp"
#include "missile_trail_timing.hpp"
#include "flyby_audio_geometry.hpp"
#include "shared/sea_observer_listener.hpp"
#include "phonk_air_defense.hpp"
#include "phonk_air_intercept_batch.hpp"
#include "phonk_targeting.hpp"
#include "phonk_harpoon_contact.hpp"
#include "ship_debris_bridge.hpp"
#include "ship_hull_hit_admission.hpp"
#include "cannon_trace.h"
#include "shared/sea_ai/manual_aim_geometry.hpp"
#include "shared/sea_ai/script_defines.h"
#include "shared/sea_ai/phonk_warhead.hpp"
#include "shared/sea_ai/focused_contact_art.hpp"
#include "shared/messages.h"
#include "shared/sound.h"
#include <array>
#include <limits>
#include <unordered_set>
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
#include "patriot_interceptor_visual.hpp"
#endif

namespace
{
using namespace storm::ship::phonk;
static_assert(PHONK_WARHEAD_THERMOBARIC == thermobaricWarhead);
static_assert(PHONK_WARHEAD_TANDEM == tandemWarhead);
static_assert(PHONK_WARHEAD_KINETIC == 8);
constexpr size_t maxMissiles = 256;
// Shared input/release policy, independent of payload scatter/impact behavior.
bool isPayloadCarrier(const NuclearMissile &m)
{ return m.split && m.cluster; }

// Arcade payload presentation: heavy ballistic submunitions fall fast onto the target
// instead of floating like feathers; close-range or low-speed shots stay intact HE.
constexpr float clusterFollowSeconds = 2.5f;
constexpr float clusterPayloadMaxLife = 18.0f;

void updatePhonkCameraTrack(OrdnanceState &state, float remainder, float advanceSeconds,
                            bool allowClose, bool &flightOut, bool &clusterOut, float &flightAgeOut)
{
    flightOut = false;
    clusterOut = false;
    flightAgeOut = 0.f;
    if (!state.cameraShot || state.cameraFlightClosed) {
        if (allowClose && advanceSeconds > 0.f)
            state.cameraAfterImpact = std::max(0.f, state.cameraAfterImpact - advanceSeconds);
        return;
    }
    CVECTOR carrierPos(0.f), carrierDir(0.f), groupPosSum(0.f), groupVelSum(0.f);
    CVECTOR fragPosSum(0.f), fragVelSum(0.f);
    float carrierGLoad = 1.f;
    uint32_t carrierType = 0;
    bool carrierManual = false;
    bool hasCarrier = false;
    unsigned groupCount = 0;
    unsigned fragCount = 0;
    for (const auto &missile : state.missiles) {
        if (!missile.active || missile.shotId != state.cameraShot ||
            (isClusterSubmunition(missile) && (missile.waterPlunging || missile.age >= clusterFollowSeconds)))
            continue;
        if (missile.interceptionFragment) {
            if (!missile.boosterStage) {
                const float renderAge = missileRenderAge(missile, remainder);
                fragPosSum += nuclearPosition(missile, renderAge);
                fragVelSum += nuclearVelocity(missile, renderAge);
                ++fragCount;
            }
            continue;
        }
        flightOut = true;
        const float renderAge = missileRenderAge(missile, remainder);
        const CVECTOR pos = nuclearPosition(missile, renderAge);
        const CVECTOR vel = nuclearVelocity(missile, renderAge);
        if (isClusterSubmunition(missile) || (missile.tandemChild && missile.manualCluster)) {
            clusterOut = true;
            groupPosSum += pos;
            groupVelSum += vel;
            carrierType = static_cast<uint32_t>(missile.type);
            ++groupCount;
        } else {
            hasCarrier = true;
            flightAgeOut = missile.age;
            carrierPos = pos;
            carrierGLoad = missile.currentGLoad;
            carrierType = static_cast<uint32_t>(missile.type);
            carrierManual = missile.playerManualFlight;
            if ((~vel) > .001f) {
                carrierDir = vel;
                // Oreshnik Stage 2 geometry spans z = +4.2..+15.0 (centroid ~+9.6) after Stage 1 detaches;
                // keep camera centered on Stage 2 through powered flight, burnout coast, and water ricochet.
                if (missile.type == missile::Type::Oreshnik && missile.stageSeparated &&
                    !missile.boosterStage && !isClusterSubmunition(missile) && !missile.tandemChild)
                    carrierPos += (!vel) * 9.0f;
            }
        }
    }
    if (!hasCarrier && !groupCount && fragCount > 0) {
        flightOut = true;
        clusterOut = true;
        groupPosSum = fragPosSum;
        groupVelSum = fragVelSum;
        groupCount = fragCount;
    }
    if (hasCarrier && !groupCount) {
        state.cameraPosition = carrierPos;
        if ((~carrierDir) > .001f) state.cameraTarget = carrierPos + (!carrierDir) * 25.f;
        state.cameraVelocity = carrierDir;
        state.cameraSpeed = std::sqrt(std::max(0.f, ~carrierDir));
        state.cameraGLoad = carrierGLoad;
        state.cameraMissileType = carrierType;
        state.cameraManual = carrierManual;
        const CVECTOR flatDir(carrierDir.x, 0.f, carrierDir.z);
        if ((~flatDir) > .25f) {
            state.cameraHeading = std::atan2(flatDir.x, flatDir.z);
        } else {
            const CVECTOR toAim(state.cameraTarget.x - carrierPos.x, 0.f, state.cameraTarget.z - carrierPos.z);
            if ((~toAim) > 1.e-3f) state.cameraHeading = std::atan2(toAim.x, toAim.z);
        }
    } else if (groupCount > 0) {
        const CVECTOR center = groupPosSum * (1.f / float(groupCount));
        const CVECTOR avgVel = groupVelSum * (1.f / float(groupCount));
        const float rate = advanceSeconds > 0.f ? std::clamp(advanceSeconds * 12.f, .08f, 1.f) : .25f;
        state.cameraPosition += (center - state.cameraPosition) * rate;
        state.cameraTarget = center + ((~avgVel) > 1.f ? avgVel * .08f : CVECTOR(0.f));
        state.cameraVelocity = avgVel;
        state.cameraSpeed = std::sqrt(std::max(0.f, ~avgVel));
        state.cameraGLoad = 1.f;
        state.cameraMissileType = carrierType;
        state.cameraManual = false;
        if (avgVel.x * avgVel.x + avgVel.z * avgVel.z > .25f)
            state.cameraHeading = std::atan2(avgVel.x, avgVel.z);
    }
    if (flightOut) {
        state.cameraAfterImpact = 1.5f;
    } else if (allowClose) {
        // Once flight ends for a shot (split timed out or all submunitions plunged/detonated),
        // never let a late water plunge re-arm flight camera and yank view back from ship.
        state.cameraFlightClosed = true;
        if (advanceSeconds > 0.f)
            state.cameraAfterImpact = std::max(0.f, state.cameraAfterImpact - advanceSeconds);
    }
}

void writePhonkCameraViewAttributes(ATTRIBUTES *view, const OrdnanceState &state, bool flight, bool cluster, float flightAge)
{
    if (!view) return;
    view->SetAttributeUseDword("sequence", state.cameraShot);
    view->SetAttributeUseDword("active", state.cameraShot && (flight || state.cameraAfterImpact > 0.f));
    view->SetAttributeUseDword("flight", flight);
    view->SetAttributeUseDword("cluster", cluster);
    view->SetAttributeUseFloat("flightAge", flightAge);
    view->SetAttributeUseFloat("impactRadius", state.cameraImpactRadius);
    const auto setExactFloat = [&](const char *name, float value) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.9g", value);
        view->SetAttribute(name, buf);
    };
    setExactFloat("x", state.cameraPosition.x);
    setExactFloat("y", state.cameraPosition.y);
    setExactFloat("z", state.cameraPosition.z);
    setExactFloat("targetX", state.cameraTarget.x);
    setExactFloat("targetY", state.cameraTarget.y);
    setExactFloat("targetZ", state.cameraTarget.z);
    setExactFloat("dx", state.cameraVelocity.x);
    setExactFloat("dy", state.cameraVelocity.y);
    setExactFloat("dz", state.cameraVelocity.z);
    setExactFloat("ay", state.cameraHeading);
    setExactFloat("speed", state.cameraSpeed);
    setExactFloat("gLoad", state.cameraGLoad);
    view->SetAttributeUseDword("missileType", state.cameraMissileType);
    view->SetAttributeUseDword("manual", state.cameraManual ? 1u : 0u);
}

CVECTOR fortAaShellPosition(const FortAaShell &shell, float age)
{
    return shell.launch + shell.velocity * age + CVECTOR(0.f, -4.905f * age * age, 0.f);
}

constexpr float defenseTimerEpsilon = 1.e-6f;
CVECTOR missileVisualAxis(const NuclearMissile &shot, float age, CVECTOR velocity)
{
    auto axis = velocity;
    if (shot.type == missile::Type::Kalibr && !shot.continueVelocity &&
        !shot.intercepted && !shot.interceptionFragment && !shot.manualFlight &&
        age < missile::kalibrLaunchDuration(shot.flightVariation) + .75f) {
        const auto direction = missile::kalibrLaunchAxis(
            {shot.launch.x, shot.launch.y, shot.launch.z},
            {shot.target.x, shot.target.y, shot.target.z}, age, shot.flightVariation);
        axis = CVECTOR(direction.x, direction.y, direction.z);
        const float u = std::clamp((age - missile::kalibrLaunchDuration(shot.flightVariation)) / .75f, 0.f, 1.f);
        if (u > 0.f && (~velocity) > .001f) {
            const float blend = u*u*(3.f-2.f*u);
            axis = axis * (1.f - blend) + !velocity * blend;
        }
    }
    if ((~axis) < .001f) axis = shot.target - shot.launch;
    if ((~axis) < .001f) return CVECTOR(0.f);
    axis = !axis;
    // Subtle aerodynamic angle-of-attack nose lead during inertial manual turns.
    if (shot.playerManualFlight && !shot.interceptionFragment &&
        (std::abs(shot.manualYawVel) + std::abs(shot.manualPitchVel)) > .005f) {
        CVECTOR right = CVECTOR(0.f, 1.f, 0.f) ^ axis;
        if ((~right) > 1.e-4f) {
            right = !right;
            const CVECTOR up = !(axis ^ right);
            const float yawLead = std::clamp(shot.manualYawVel * .11f, -.15f, .15f);
            const float pitchLead = std::clamp(shot.manualPitchVel * .11f, -.13f, .13f);
            axis = !(axis + right * yawLead + up * pitchLead);
        }
    }
    return axis;
}
// Visual response to aerodynamic load, not a physical temperature model.
float advanceReentryHeat(float heat, const CVECTOR &velocity, float altitude, float dt, bool carrier)
{
    if (!std::isfinite(heat)) heat = 0.f;
    heat = std::clamp(heat, 0.f, 1.f);
    if (!std::isfinite(dt) || dt <= 0.f) return heat;
    const float speedSquared = ~velocity;
    float target = 0.f;
    if (std::isfinite(speedSquared) && std::isfinite(altitude)) {
        const float density = std::exp(-std::max(altitude, 0.f) / 8500.f);
        const float speed = std::sqrt(std::max(0.f, speedSquared));
        const float flux = std::sqrt(density) * std::pow(std::min(speed, 8000.f) / 1450.f, 3.f);
        target = flux / (1.f + flux);
        if (carrier) {
            const float onset = std::clamp((speed - 850.f) / 550.f, 0.f, 1.f);
            target *= onset * onset * (3.f - 2.f * onset);
        }
    }
    // Radiative/convective heating (~1.45s) so reentry shows a distinct dark-red -> orange -> white-hot progression,
    // slower cooling (~7.5s) once heat is soaked into the skin.
    const float timeConstant = target > heat ? 1.45f : 7.5f;
    return std::clamp(heat + (target - heat) * -std::expm1(-dt / timeConstant), 0.f, 1.f);
}
float heatTone(float heat)
{
    const float hot = std::clamp((heat - .08f) / .78f, 0.f, 1.f);
    return hot * hot * (3.f - 2.f * hot);
}
float heatStrength(float heat)
{
    const float visible = std::clamp((heat - .08f) / .37f, 0.f, 1.f);
    return visible * visible * (3.f - 2.f * visible) * .9f;
}
uint32_t heatedBodyColor(uint32_t color, float z, float strength, float tone, float start, float span)
{
    const float u = std::clamp((z - start) / span, 0.f, 1.f);
    const float profile = .25f + .75f * u * u * (3.f - 2.f * u);
    const float blend = strength * profile;
    const auto channel = [&](unsigned shift, float hot) {
        const float original = float((color >> shift) & 255u);
        return uint32_t(std::clamp(original + (hot - original) * blend, 0.f, 255.f)) << shift;
    };
    return (color & 0xff000000u) | channel(16, 205.f + 50.f*tone) |
           channel(8, 48.f + 163.f*tone) | channel(0, 24.f + 121.f*tone);
}
struct InterceptorProfile { float planningSpeed, initialSpeed, boostAcceleration, sustainAcceleration, maxSpeed; };
constexpr InterceptorProfile interceptorProfile(bool patriot)
{
    // Planning uses an average speed; Patriot's motor has a separate speed cap.
    return patriot ? InterceptorProfile{1750.f, 95.f, 1050.f, 250.f, 2050.f}
                   : InterceptorProfile{1250.f, 0.f, 0.f, 0.f, 1250.f};
}
bool patriotMotor(float age) { return age < 2.5f || (age >= 4.f && age < 5.f); }
float shotVariation(uint32_t serial, uint32_t owner, uint32_t salt);
CVECTOR patriotLaunchFanDirection(uint32_t serial, uint32_t owner, const CVECTOR &heading)
{
    CVECTOR dir = heading;
    if ((~dir) < .001f) dir = CVECTOR(0.f, 1.f, 0.f);
    dir = !dir;
    CVECTOR side = dir ^ CVECTOR(0.f, 1.f, 0.f);
    if ((~side) < .001f) side = dir ^ CVECTOR(1.f, 0.f, 0.f);
    if ((~side) < .001f) return dir;
    side = !side;
    const CVECTOR up = !(dir ^ side);
    const float fanAng = 6.2831853f * shotVariation(serial, owner, 0x2c49e10bu);
    const float fanSpread = .035f + .060f * shotVariation(serial, owner, 0x9b51f327u);
    const float loftBias = .025f + .065f * shotVariation(serial, owner, 0x61d24c9au);
    return !(dir + side * (fanSpread * std::cos(fanAng)) + up * (fanSpread * std::sin(fanAng) + loftBias));
}

void initializePatriot(OrdnanceState::Interceptor &i, const CVECTOR &observed)
{
    i.patriot = true;
    i.position = i.previousPosition = i.launch;
    i.visualPreviousPosition = i.launch;
    uint32_t bits = i.serial * 0x9e3779b9u ^ uint32_t(i.missileShip);
    bits ^= bits >> 16; bits *= 0x7feb352du; bits ^= bits >> 15;
    bits *= 0x846ca68bu; bits ^= bits >> 16;
    i.duration = 12.f + 6.f * float((bits >> 16) & 65535u) / 65535.f;
    i.missSelfDestructDelay = .50f + 2.00f * shotVariation(i.serial, uint32_t(i.missileShip) ^ uint32_t(i.missileShot), 0x51a7c239u);
    uint32_t latencyBits = bits ^ 0xa3429bd1u;
    latencyBits ^= latencyBits >> 16; latencyBits *= 0x7feb352du; latencyBits ^= latencyBits >> 15;
    i.seekerInterval = .05f + .2f * float(latencyBits & 65535u) / 65535.f;
    i.seekerTimer = i.seekerElapsed = 0.f;
    i.seekerHasObservation = false;
    i.speedScale = .90f + .20f * float(bits & 65535u) / 65535.f;
    i.accelerationScale = .88f + .24f * float(bits >> 16) / 65535.f;
    // Each launch fans out on its own displaced/lofted heading before guidance
    // steers it along its individual approach lane.
    const auto launchDirection = patriotLaunchFanDirection(i.serial, uint32_t(i.missileShip) ^ uint32_t(i.missileShot), observed - i.launch);
    i.velocity = i.launchVelocity + launchDirection * (interceptorProfile(true).initialSpeed * i.speedScale);
}

CVECTOR patriotApproachOffset(uint32_t serial, uint32_t owner, const CVECTOR &from, const CVECTOR &aim, float seaFloorY)
{
    const CVECTOR toAim = aim - from;
    const float dist = std::sqrt(~toAim);
    if (!std::isfinite(dist) || dist < 140.f) return CVECTOR(0.f);
    const CVECTOR dir = toAim * (1.f / dist);
    CVECTOR side = dir ^ CVECTOR(0.f, 1.f, 0.f);
    if ((~side) < .001f) side = dir ^ CVECTOR(1.f, 0.f, 0.f);
    if ((~side) < .001f) return CVECTOR(0.f);
    side = !side;
    const CVECTOR up = !(dir ^ side);
    const float u = std::clamp((dist - 140.f) / 1060.f, 0.f, 1.f);
    const float env = u * u * (3.f - 2.f * u);
    const float angle = 6.2831853f * shotVariation(serial, owner, 0x91e4a2b7u);
    const float magFrac = .045f + .065f * shotVariation(serial, owner, 0x3c7d8519u);
    const float radius = std::min(190.f, dist * magFrac) * env;
    CVECTOR offset = side * (radius * std::cos(angle)) + up * (radius * std::sin(angle));
    const float minY = seaFloorY + 6.f;
    if (aim.y + offset.y < minY) offset.y = std::max(0.f, minY - aim.y);
    return offset;
}

// Simulated steps never exceed 25 ms; retain any debt beyond the catch-up budget.
// Tracking uses only this interceptor's stable missile identity, never another contact.
void advancePatriot(OrdnanceState::Interceptor &i, const NuclearMissile *shot, float elapsed)
{
    i.previousPosition = i.position;
    i.simulationDebt += std::max(0.f, elapsed);
    for (unsigned n = 0; n < 16 && i.simulationDebt > .000001f && i.age < i.duration; ++n) {
        const float step = std::min(.025f, i.simulationDebt);
        const float remaining = std::max(0.f, i.simulationDebt - step);
        CVECTOR observed = i.target, targetVelocity(0.f);
        if (shot) {
            const float currentAge = std::max(0.f, shot->age - remaining);
            i.seekerTimer -= step;
            if (!i.seekerHasObservation || i.seekerTimer <= 0.f) {
                // A small angular measurement error grows with range and
                // smoothly disappears as the interceptor closes in.
                const auto measurement = [&](float age) {
                    const auto position = nuclearPosition(*shot, age);
                    const auto sight = position - i.position;
                    const float distance = std::sqrt(~sight);
                    if (distance < .001f || !std::isfinite(distance)) return position;
                    const auto direction = sight * (1.f / distance);
                    auto lateral = direction ^ CVECTOR(0.f, 1.f, 0.f);
                    if ((~lateral) < .001f) lateral = direction ^ CVECTOR(1.f, 0.f, 0.f);
                    lateral = !lateral;
                    const auto up = !(direction ^ lateral);
                    uint32_t bits = i.serial * 0x9e3779b9u ^ uint32_t(i.missileShip);
                    bits ^= bits >> 16; bits *= 0x7feb352du; bits ^= bits >> 15;
                    const float phase = 6.2831853f * float(bits & 65535u) / 65535.f;
                    const float extraSeconds = std::max(0.f, distance / interceptorProfile(true).planningSpeed - 1.f);
                    const float targetSpeed = std::sqrt(~nuclearVelocity(*shot, age));
                    const float vNorm = targetSpeed * .001f;
                    const float speedBlur = 3.5f + targetSpeed * .0025f + 2.2f * vNorm * vNorm;
                    const float radius = .003f * distance * (1.f + .2f * extraSeconds) + speedBlur;
                    return position + lateral * (radius * std::sin(age * .7f + phase)) +
                           up * (radius * .6f * std::sin(age * .47f - phase));
                };
                const bool hadPrevious = i.seekerHasObservation;
                const auto priorVelocity = i.seekerVelocity;
                const float previousInterval = i.seekerElapsed + step;
                i.seekerPosition = measurement(currentAge);
                const float earlier = std::max(0.f, currentAge - .12f);
                const float sample = currentAge - earlier;
                i.seekerVelocity = sample > .001f && !shot->manualFlight ?
                    (i.seekerPosition - measurement(earlier)) * (1.f / sample) :
                    nuclearVelocity(*shot, currentAge);
                if (hadPrevious && previousInterval > .001f) {
                    auto acceleration = (i.seekerVelocity - priorVelocity) * (1.f / previousInterval);
                    const float magnitudeSquared = ~acceleration;
                    constexpr float maxObservedAcceleration = 250.f;
                    if (magnitudeSquared > maxObservedAcceleration * maxObservedAcceleration)
                        acceleration = acceleration * (maxObservedAcceleration / std::sqrt(magnitudeSquared));
                    i.seekerAcceleration = acceleration;
                } else i.seekerAcceleration = CVECTOR(0.f);
                i.seekerTimer = i.seekerInterval;
                i.seekerElapsed = 0.f;
                i.seekerHasObservation = true;
            } else i.seekerElapsed += step;
            targetVelocity = i.seekerVelocity;
            observed = i.seekerPosition + targetVelocity * i.seekerElapsed;
        }
        const float speed = std::sqrt(~i.velocity);
        const auto relativePosition = observed - i.position;
        const float distance = std::sqrt(~relativePosition);
        const float closing = distance > .001f ? -(targetVelocity | relativePosition) / distance : 0.f;
        float lead = std::clamp(.95f * distance / std::max(400.f, speed + closing), 0.f, 2.f);
        auto aim = shot ? observed + targetVelocity * lead : i.target;
        if (shot && i.seekerHasObservation) {
            // A rapidly moving target travels farther between measurements,
            // making acceleration extrapolation less trustworthy.
            constexpr float observationScale = 100.f;
            const float displacement = std::sqrt(~targetVelocity) * i.seekerInterval / observationScale;
            const float confidence = 1.f / (1.f + displacement * displacement);
            const float horizon = std::min(.6f, lead + i.seekerElapsed);
            aim += i.seekerAcceleration * (confidence * .5f * horizon * horizon);
        }
        if (shot) {
            aim += patriotApproachOffset(i.serial, uint32_t(i.missileShip) ^ uint32_t(i.missileShot),
                                         i.position, aim, 0.f);
            aim.y = std::max(2.0f, aim.y);
        }
        const auto oldVelocity = i.velocity;
        if (shot || !i.missileShip)
            // Limit lateral acceleration as speed changes, while retaining the
            // existing low-speed turn-rate limit.
            i.velocity = turnMissileToward(i.velocity, aim - i.position,
                std::min(3.f, 130.f * 9.81f / std::max(speed, .001f)) * step);
        const auto correction = i.velocity - oldVelocity;
        const float visibleCorrection = std::max(8.f, speed * .02f);
        i.diverting = (~correction) > visibleCorrection * visibleCorrection;
        if (i.diverting) i.divertExhaust = correction * -1.f;
        constexpr auto profile = interceptorProfile(true);
        if (!patriotMotor(i.age) && i.age >= 5.f) {
            // Sustain motor burned out: bleed airspeed to drag and fall under gravity.
            const float decay = std::exp(-.14f * step);
            i.velocity = i.velocity * decay + CVECTOR(0.f, -9.81f * step, 0.f);
            const float postSpeedSq = ~i.velocity;
            constexpr float minCoastSpeed = 120.f;
            if (postSpeedSq > .001f && postSpeedSq < minCoastSpeed * minCoastSpeed)
                i.velocity = !i.velocity * minCoastSpeed;
        } else {
            const float acceleration = (i.age < 2.5f ? profile.boostAcceleration : (i.age >= 4.f && i.age < 5.f ? profile.sustainAcceleration : 0.f)) * i.accelerationScale;
            const float maxSpeed = profile.maxSpeed * i.speedScale;
            const float nextSpeed = speed > maxSpeed
                ? std::max(maxSpeed, speed - 350.f * step)
                : std::min(maxSpeed, speed + acceleration * step);
            if ((~i.velocity) > .001f) i.velocity = !i.velocity * nextSpeed;
        }
        const float currentSpeed = std::sqrt(~i.velocity);
        if (!std::isfinite(i.sensorEnableAge) && currentSpeed >= 350.f) {
            const float fraction = speed >= 350.f ? 0.f :
                std::clamp((350.f - speed) / std::max(.000001f, currentSpeed - speed), 0.f, 1.f);
            i.sensorEnableAge = i.age + fraction * step;
        }
        const auto from = i.position;
        i.visualPreviousPosition = i.position;
        i.position += i.velocity * step;
        // The projectile bridge exposes no trajectory or identity. Preserve the
        // existing fixed predicted-point trigger for those contacts; actual
        // projectile damage is still checked by the bridge at detonation.
        if (!i.missileShip && i.fuseAtAge < 0.f && currentSpeed >= 350.f) {
            const auto relative = from-i.target;
            const auto movement = i.position-from;
            const float length = ~movement;
            const float first = std::clamp((i.sensorEnableAge-i.age)/step, 0.f, 1.f);
            const float along = length > .001f ? std::clamp(-(relative | movement)/length, first, 1.f) : first;
            if ((~(relative+movement*along)) <= i.blastRadius*i.blastRadius)
                i.fuseAtAge = i.age + along*step + i.fuseDelay;
        }
        i.age = std::min(i.duration, i.age + step);
        i.simulationDebt = remaining;
        if (shot) {
            const float currentAge = std::max(0.f, shot->age - remaining);
            const auto actualPos = nuclearPosition(*shot, currentAge);
            const auto actualVel = nuclearVelocity(*shot, currentAge);
            const auto relTrue = actualPos - i.position;
            const float trueDist = std::sqrt(~relTrue);
            if (std::isfinite(trueDist)) {
                i.minTargetRange = std::min(i.minTargetRange, trueDist);
                const float rangeRateDot = (actualVel - i.velocity) | relTrue;
                const bool passedCpa = i.age >= .45f && i.minTargetRange < 260.f &&
                                       trueDist > i.minTargetRange + 35.f && rangeRateDot > 0.f;
                const bool passedBehind = i.age >= 1.25f && rangeRateDot > 0.f && (relTrue | i.velocity) < 0.f;
                if (passedCpa || passedBehind) {
                    // Release the overshot threat so defense slots reopen immediately and
                    // this interceptor can scan for another threat in its forward cone
                    // before entering staggered (0.5-2.5s) self-destruct coast.
                    i.missedShip = i.missileShip;
                    i.missedShot = i.missileShot;
                    i.missedVariant = i.missileVariant;
                    i.missedFort = i.missileFort;
                    i.seekerHasObservation = false;
                    i.nextTargetSearch = 0.f;
                    i.lostTargetTime = std::max(i.lostTargetTime, .001f);
                    i.missCoastTime = std::max(i.missCoastTime, step);
                    shot = nullptr;
                } else {
                    i.missCoastTime = 0.f;
                }
            }
        }
    }
    if (i.age >= i.duration) i.target = i.position;
}
inline bool interceptorStillChasing(const OrdnanceState::Interceptor &launched)
{
    if (launched.finished) return false;
    if (launched.patriot) return launched.missCoastTime <= 0.f && launched.lostTargetTime <= 0.f && launched.missedShot == 0;
    return launched.age < arcInterceptorArrivalAge(launched);
}
size_t activeMissileGroups(const std::vector<NuclearMissile> &missiles)
{
    // Saturated storage defers launches; fragments do not count as shot groups.
    if (missiles.size() > 2048) return maxMissiles;
    std::unordered_set<uint32_t> groups;
    for (const auto &shot : missiles) if (shot.active && !shot.interceptionFragment) groups.insert(shot.shotId);
    return groups.size();
}
unsigned interceptorVariant(const NuclearMissile &missile)
{
    return missile.continueVelocity && !missile.coasting ? unsigned(missile.submunitionVariant) + 1u : 0u;
}
bool airDefenseTarget(const NuclearMissile &missile)
{
    return missile.active && !missile.intercepted && !missile.interceptionFragment &&
        (!missile.continueVelocity || missile.coasting);
}
// In this game the carrier can rise almost vertically before turning toward
// its aim point. Radial motion alone is not a useful eligibility test then.
// Keep the local coverage, hostile-owner, and reachable-solution checks.
bool risingCarrierThreat(const NuclearMissile &shot, const CVECTOR &defender,
                         const CVECTOR &observedVelocity, float coverage)
{
    if (shot.type != missile::Type::Oreshnik || shot.manualFlight || shot.coasting ||
        shot.continueVelocity || !std::isfinite(shot.duration) ||
        !(shot.age > 0.f && shot.age < shot.duration * .55f) ||
        !manual_aim::finite(observedVelocity) || !(observedVelocity.y > 0.f)) return false;
    const float x = shot.target.x - defender.x, z = shot.target.z - defender.z;
    return x*x + z*z <= coverage*coverage;
}
NuclearMissile *trackedMissile(std::vector<NuclearMissile> &shots, OrdnanceState::Interceptor &interceptor)
{
    if (shots.empty()) return nullptr;
    const size_t start = interceptor.missileHint % shots.size();
    const size_t limit = std::min<size_t>(128, shots.size());
    for (size_t n = 0; n < limit; ++n) {
        const size_t index = (start + n) % shots.size();
        auto &shot = shots[index];
        if (airDefenseTarget(shot) && shot.shotId == interceptor.missileShot &&
            interceptorVariant(shot) == interceptor.missileVariant) {
            interceptor.missileHint = index;
            return &shot;
        }
    }
    interceptor.missileHint = (start + limit) % shots.size();
    return nullptr;
}
struct MissileIntercepts { unsigned count = 0; CVECTOR position = CVECTOR(0.f), direction = CVECTOR(0.f, 1.f, 0.f); };
float shotVariation(uint32_t serial, uint32_t owner, uint32_t salt)
{
    uint32_t bits = serial * 0x9e3779b9u ^ owner ^ salt;
    bits ^= bits >> 16; bits *= 0x7feb352du; bits ^= bits >> 15;
    return float(bits & 65535u) / 65535.f;
}
bool defensePatriot(uint32_t mode, uint32_t serial, uint32_t owner)
{
    return mode == 1u || (mode >= 2u &&
        shotVariation(serial, owner, 0x729b483du) < (mode == 3u ? .1f : .5f));
}
missile::Type randomMissileType(float choice)
{
    return choice < .05f ? missile::Type::Kinzhal :
           choice < .10f ? missile::Type::Oreshnik :
           choice < .22f ? missile::Type::Zircon :
           choice < .60f ? missile::Type::Kalibr : missile::Type::Shtorm;
}
float interceptorFuseDelay(uint32_t serial, uint32_t owner)
{
    return .002f + .005f * shotVariation(serial, owner, 0xa498731du);
}
float interceptorBlastRadius(bool patriot, uint32_t serial, uint32_t owner)
{
    const float variation = shotVariation(serial, owner, 0x6c3874a5u);
    return patriot ? 9.5f + 9.5f * variation : 14.f + 10.f * variation;
}
// Pantsir proximity fuse only (no mid-flight target correction: trajectory stays fixed at launch).
void updatePantsirCommandGuidance(OrdnanceState::Interceptor &i, const NuclearMissile *tracked, float seconds)
{
    if (i.patriot || i.finished || !tracked || i.age >= i.duration || seconds <= 0.f) return;
    const auto pos = interceptorPosition(i, i.age / std::max(.001f, i.duration));
    const auto tPos = nuclearPosition(*tracked, tracked->age);
    const float prox = i.blastRadius * 1.15f;
    if (i.age > .15f && ~(tPos - pos) <= prox * prox) {
        i.target = pos;
        i.duration = std::max(.001f, i.age);
        i.age = i.duration;
    }
}
void advanceDefenseReaction(std::array<OrdnanceState::DefenseReaction, 64> &reactions, float seconds)
{
    for (auto &reaction : reactions) {
        if (!reaction.active) continue;
        reaction.remaining = std::max(0.f, reaction.remaining-seconds);
        reaction.lifetime -= seconds;
        if (reaction.lifetime <= 0.f) reaction.active = false;
    }
}
bool defenseReactionReady(std::array<OrdnanceState::DefenseReaction, 64> &reactions, entid_t ship,
                          uint32_t shot, uint32_t variant, uint32_t serial, uint32_t owner)
{
    for (auto &reaction : reactions) {
        if (!reaction.active || reaction.missileShip != ship || reaction.shot != shot || reaction.variant != variant) continue;
        if (reaction.remaining > 0.f) return false;
        reaction.active = false;
        return true;
    }
    auto *slot = &reactions.front();
    for (auto &reaction : reactions) {
        if (!reaction.active) { slot = &reaction; break; }
        if (reaction.lifetime < slot->lifetime) slot = &reaction;
    }
    // Gameplay reaction time, not a real-world system specification.
    *slot = {ship, shot, variant, .12f + .16f*shotVariation(serial ^ shot, owner ^ uint32_t(ship), 0x1b684a27u), 1.5f, true};
    return false;
}
bool kalibrDivertPulse(float elapsed, uint32_t shot, uint32_t owner, bool launchTurn)
{
    const unsigned count = (launchTurn ? 1u : 2u) + std::min(2u, uint32_t(shotVariation(shot, owner, 0x63a941ddu) * 3.f));
    for (unsigned n = 0; n < count; ++n) {
        const float start = .025f + float(n) * .12f + .03f * shotVariation(shot, owner, 0x941dc233u + n);
        if (elapsed >= start && elapsed < start + .065f) return true;
    }
    return false;
}
float missilePayloadScale(missile::Type type)
{
    switch (type)
    {
    case missile::Type::Oreshnik: return 8.0f;
    case missile::Type::Shtorm: return 1.8f;
    case missile::Type::Zircon: return 1.3f;
    case missile::Type::Kinzhal: return 1.4f;
    case missile::Type::Kalibr:
    default: return 1.0f;
    }
}
using MissileMassSpec = missile::MassSpec;
inline MissileMassSpec missileMassSpec(missile::Type type)
{
    return missile::massSpec(type);
}
inline float missileWarheadMassScale(unsigned warhead, float balance)
{
    return warheadMassScale(warhead, balance);
}
float missileMassAccelScale(missile::Type type, unsigned warhead, float balance)
{
    const auto spec = missileMassSpec(type);
    // For 2-stage rockets (Oreshnik), Stage 2's lighter dry shell amplifies warhead mass sensitivity.
    const float dryShell = spec.stage1ShellKg > 0.f ? (spec.shellKg - spec.stage1ShellKg) : spec.shellKg;
    const float upperFuel = spec.stage1FuelKg > 0.f ? (spec.fuelKg - spec.stage1FuelKg) : spec.fuelKg;
    const float nomMid = dryShell + spec.warheadKg + .5f * upperFuel;
    const float actMid = dryShell + spec.warheadKg * missileWarheadMassScale(warhead, balance) + .5f * upperFuel;
    const float maxBoost = type == missile::Type::Zircon ? 1.06f : type == missile::Type::Oreshnik ? 1.18f : 1.12f;
    return std::clamp(nomMid / std::max(1.f, actMid), .80f, maxBoost);
}
float conventionalWarheadScale(unsigned warhead, missile::Type type)
{
    if (warhead == PHONK_WARHEAD_KINETIC) return 1.f;
    if (warhead == PHONK_WARHEAD_TANDEM) {
        return .85f + .15f * std::cbrtf(missilePayloadScale(type));
    }
    return warhead == 4 ? .55f : warhead == PHONK_WARHEAD_THERMOBARIC ? 1.2f : 1.f;
}
// Note: kinetic energy uses sub-linear sqrt(payload) instead of raw 0.5*m*v^2 MJ:
// raw MJ at 3800 m/s would push Oreshnik to ~620 bombs (~12k+ HP) and one-shot a Manowar
// with a conventional warhead. Unburned propellant during boost (age < rampTime) adds up to +45%
// impact mass before burning off at terminal range.
float conventionalMissileMultiplier(const NuclearMissile &missile)
{
    if (missile::isAirDefense(missile.type)) return 24.f * missile.damageScale;
    const float payload = missilePayloadScale(missile.type);
    const auto spec = missileMassSpec(missile.type);
    const float whMassScale = missileWarheadMassScale(missile.warhead, missile.warheadBalance);
    const CVECTOR vel = missile.manualFlight ? missile.manualVelocity : nuclearVelocity(missile, missile.age);
    const float speed = std::sqrt(std::max(0.f, ~vel));
    const float speedNorm = std::clamp(speed / 1300.f, .2f, 4.f);
    const float burnSeconds = missile.type == missile::Type::Kalibr
        ? std::min(std::max(1.f, missile.duration), 15.f)
        : std::max(.1f, missile::rampTime(missile.type));
    const float burnFrac = std::clamp(missile.age / burnSeconds, 0.f, 1.f);
    const float activeShellKg = missile.boosterStage
        ? std::max(100.f, spec.stage1ShellKg)
        : (missile.stageSeparated && spec.stage1ShellKg > 0.f ? (spec.shellKg - spec.stage1ShellKg) : spec.shellKg);
    const float activeWhKg = missile.boosterStage ? 0.f : (spec.warheadKg * whMassScale);
    const float activeFuelKg = missile.boosterStage
        ? 0.f
        : (missile.stageSeparated && spec.stage1FuelKg > 0.f
            ? (spec.fuelKg - spec.stage1FuelKg) * (1.f - burnFrac)
            : spec.fuelKg * (1.f - burnFrac));
    const float activeMassKg = activeShellKg + activeWhKg + activeFuelKg;
    const float nomMassKg = (missile.stageSeparated && spec.stage1ShellKg > 0.f
        ? (spec.shellKg - spec.stage1ShellKg) : spec.shellKg) + spec.warheadKg;
    const float fuelMassFactor = std::clamp(activeMassKg / std::max(1.f, nomMassKg), .45f, 2.5f);
    const bool sub = isBallisticSubmunition(missile);
    const bool kineticOnly = missile.warhead == PHONK_WARHEAD_KINETIC || missile.interceptionFragment;
    float expBalance = 1.f, kinBalance = 1.f;
    if (!kineticOnly && missile.warheadBalance >= 0.f) {
        const float b = std::clamp(missile.warheadBalance, 0.f, 1.f);
        expBalance = .35f + 1.10f * b;  // 0.35x .. 1.45x explosive share
        kinBalance = 1.65f - 1.10f * b;  // 1.65x .. 0.55x kinetic casing share
    }
    const float carrierExplosive = kineticOnly ? 0.f : 48.f * std::pow(payload, .72f) * expBalance;
    const float explosiveBombs = sub ? std::min(16.f, carrierExplosive * .16f) : carrierExplosive;
    const bool directKineticRod = missile.warhead == PHONK_WARHEAD_KINETIC && !sub && !missile.interceptionFragment;
    const float kinSpeed = directKineticRod ? std::clamp(speed / 1300.f, .92f, 2.2f) : speedNorm;
    const float kinPower = kinSpeed < 1.3f ? kinSpeed * kinSpeed : (1.69f + (kinSpeed - 1.3f) * 1.45f);
    const float rodBoost = directKineticRod ? 6.2f : 1.f;
    const float carrierKinetic = 4.2f * (directKineticRod ? std::pow(payload, .62f) : std::sqrt(payload)) *
        fuelMassFactor * kinPower * kinBalance * rodBoost * missile.fragmentMassScale;
    const float kineticBombs = sub ? carrierKinetic * .20f : carrierKinetic;
    return (explosiveBombs + kineticBombs) * conventionalWarheadScale(missile.warhead, missile.type) * missile.damageScale;
}
uint32_t clusterWarheadCount(missile::Type type, uint32_t baseCount, uint32_t shotSeed = 0u)
{
    // Scale submunition count directly from payload mass (default baseCount=24 -> Kalibr 8, Shtorm ~11, Oreshnik ~28)
    // with +/-30% per-missile variation when shotSeed is provided.
    const float base = std::max(4.f, float(baseCount) / 3.f);
    const float jitter = shotSeed ? (.70f + .60f * shotVariation(shotSeed, uint32_t(type), 0x6b2f19d3u)) : 1.f;
    const float scaled = base * std::pow(missilePayloadScale(type), .60f) * jitter;
    return std::clamp(static_cast<uint32_t>(std::lround(scaled)), 4u, 48u);
}
float seaSkimPenalty(float heightAboveWater, float maxExtra)
{
    if (!std::isfinite(heightAboveWater) || heightAboveWater >= 85.f) return 1.f;
    const float s = std::clamp((85.f - std::max(0.f, heightAboveWater)) / 85.f, 0.f, 1.f);
    return 1.f + maxExtra * s * s;
}
float interceptorAimSpread(float detectionRange, float flight, float planningSpeed, float targetSpeed = 0.f, float heightAboveWater = 100.f)
{
    const float vNorm = targetSpeed * .001f;
    const float speedPenalty = 1.f + .22f * vNorm + .26f * vNorm * vNorm;
    const float base = 11.f + std::min(16.f, std::max(0.f, detectionRange) * .0014f + std::max(0.f, flight) * .12f);
    const float extraSeconds = std::max(0.f, detectionRange / std::max(1.f, planningSpeed) - 1.f);
    return base * (1.f + .12f * extraSeconds) * speedPenalty * seaSkimPenalty(heightAboveWater, .85f);
}
CVECTOR interceptorAimError(const CVECTOR &start, const CVECTOR &target, float detectionRange, float flight,
                            uint32_t serial, uint32_t owner, float planningSpeed, float targetSpeed = 0.f, float heightAboveWater = 100.f)
{
    auto forward = target - start;
    if ((~forward) < .001f) return CVECTOR(0.f);
    forward = !forward;
    auto side = forward ^ CVECTOR(0.f, 1.f, 0.f);
    if ((~side) < .001f) side = forward ^ CVECTOR(1.f, 0.f, 0.f);
    side = !side;
    const auto up = !(forward ^ side);
    const float angle = shotVariation(serial, owner, 0x3573a23bu) * 6.2831853f;
    // A longer observation distance and flight time widen the predicted corridor.
    const float spread = interceptorAimSpread(detectionRange, flight, planningSpeed, targetSpeed, heightAboveWater);
    const float radius = spread * std::sqrt(shotVariation(serial, owner, 0xb12a77e1u));
    return side * (std::cos(angle) * radius) + up * (std::sin(angle) * radius);
}
float interceptorTimingUncertainty(float flight, float heightAboveWater = 100.f)
{
    return (.020f + std::min(.020f, std::max(0.f, flight) * .0006f)) * seaSkimPenalty(heightAboveWater, .65f);
}
// Extrapolate only measured acceleration. Stop accelerating when either the
// observation becomes stale or the known speed envelope would be exceeded.
CVECTOR interceptorForecast(const CVECTOR &position, const CVECTOR &velocity, const CVECTOR &acceleration,
                            float t, float horizon, float maximumSpeed)
{
    float curve = std::min(std::max(0.f, t), std::max(0.f, horizon));
    const float aa = ~acceleration;
    const float vv = ~velocity;
    if (aa > .0001f && std::isfinite(maximumSpeed)) {
        const float cap = std::max(maximumSpeed, std::sqrt(std::max(0.f, vv)));
        const float va = velocity | acceleration;
        const float disc = va * va + aa * std::max(0.f, cap * cap - vv);
        const float untilCap = std::max(0.f, (-va + std::sqrt(std::max(0.f, disc))) / aa);
        curve = std::min(curve, untilCap);
    }
    return position + velocity * t + acceleration * (curve * (t - .5f * curve));
}
float interceptorTargetSpeedLimit(const NuclearMissile &shot, const CVECTOR &velocity)
{
    const float configured = missile::settingScale(shot.flightVariation.configuredSpeed);
    const float nominal = missile::trajectorySpeedLimit(shot.type);
    // Variation and launch-platform motion are not known to the tracker;
    // retain a modest envelope and never invalidate an observed speed.
    return std::max(nominal * configured * 1.08f, std::sqrt(std::max(0.f, ~velocity)));
}
CVECTOR interceptorTrackingError(const NuclearMissile &shot, float flight, uint32_t serial, uint32_t owner)
{
    // Timing uncertainty models a finite-quality speed and meeting estimate.
    // The proximity fuse still decides hits geometrically.
    const float uncertainty = interceptorTimingUncertainty(flight);
    const float timeError = (2.f * shotVariation(serial, owner, 0x33f9a8d1u) - 1.f) * uncertainty;
    // The speed estimate is 120 ms old; acceleration or turning during that
    // interval produces a forecast error rather than perfect future knowledge.
    const float observedAt = std::max(0.f, shot.age - .12f);
    const float sampleTime = shot.age - observedAt;
    const CVECTOR staleSpeed = shot.type == missile::Type::Shtorm ?
        (sampleTime > 0.f ? (nuclearPosition(shot, shot.age) - nuclearPosition(shot, observedAt)) * (1.f / sampleTime) : CVECTOR(0.f)) :
        nuclearVelocity(shot, observedAt);
    return staleSpeed * timeError;
}
bool interceptorEstimate(const CVECTOR &start, const CVECTOR &position, const CVECTOR &velocity,
                         float speed, float limit, float &flight, CVECTOR &target)
{
    const auto rel = position - start;
    const float a = (velocity | velocity) - speed * speed;
    const float b = 2.f * (rel | velocity);
    const float c = (rel | rel);
    if (!std::isfinite(a) || !std::isfinite(b) || !std::isfinite(c) || speed <= 0.f || limit <= 0.f) return false;
    float t = std::numeric_limits<float>::infinity();
    if (std::abs(a) < .001f) {
        if (b < 0.f) t = -c / b;
    } else {
        const float discriminant = b*b - 4.f*a*c;
        if (discriminant >= 0.f && std::isfinite(discriminant)) {
            const float root = std::sqrt(discriminant);
            const float t1 = (-b-root) / (2.f*a), t2 = (-b+root) / (2.f*a);
            if (t1 > 0.f) t = t1;
            if (t2 > 0.f) t = std::min(t, t2);
        }
    }
    if (!std::isfinite(t) || t > limit) return false;
    flight = std::max(.05f, t);
    target = position + velocity * flight;
    return std::isfinite(~target);
}
bool interceptorEstimateAccelerating(const CVECTOR &start, const CVECTOR &position, const CVECTOR &velocity,
                                     const CVECTOR &acceleration, float speed, float limit,
                                     float &flight, CVECTOR &target, float maximumSpeed = std::numeric_limits<float>::infinity())
{
    if (!(speed > 0.f) || !(limit > 0.f) || !std::isfinite(~acceleration)) return false;
    const auto forecast = [&](float t) { return interceptorForecast(position, velocity, acceleration, t, 3.f, maximumSpeed); };
    float searchLimit = limit;
    float linearFlight = 0.f;
    CVECTOR linearTarget;
    if (((position-start) | acceleration) < 0.f &&
        interceptorEstimate(start, position, velocity, speed, limit, linearFlight, linearTarget))
        searchLimit = std::min(limit, linearFlight);
    float previous = 0.f;
    for (unsigned n = 1; n <= 32; ++n) {
        float next = searchLimit * float(n) / 32.f;
        if ((~(forecast(next) - start)) <= speed*speed*next*next) {
            for (unsigned k = 0; k < 12; ++k) {
                const float mid = (previous + next) * .5f;
                if ((~(forecast(mid) - start)) <= speed*speed*mid*mid) next = mid; else previous = mid;
            }
            flight = std::max(.05f, next);
            target = forecast(flight);
            return std::isfinite(~target);
        }
        previous = next;
    }
    return false;
}
bool interceptorEstimateShtorm(const CVECTOR &start, const CVECTOR &position, const CVECTOR &velocity,
                               const CVECTOR &acceleration, float speed, float limit,
                               float &flight, CVECTOR &target, float horizon = 3.f,
                               float maximumSpeed = std::numeric_limits<float>::infinity())
{
    if (!(speed > 0.f) || !(limit > 0.f) || !std::isfinite(speed) || !std::isfinite(limit) ||
        !std::isfinite(~position) || !std::isfinite(~velocity) || !std::isfinite(~acceleration)) return false;
    const auto forecast = [&](float t) {
        return interceptorForecast(position, velocity, acceleration, t, horizon, maximumSpeed);
    };
    const auto reachable = [&](float t) {
        const auto offset = forecast(t) - start;
        return std::isfinite(~offset) && (~offset) <= speed * speed * t * t;
    };
    // The selected endpoint remains fixed after the interceptor is launched.
    float previous = 0.f;
    // A short interception window can disappear between coarse samples over a
    // long forecast; resolve the first three seconds before the distant leg.
    const float nearLimit = std::min(limit, 3.f);
    for (unsigned n = 1; n <= 64; ++n) {
        float next = n <= 32 ? nearLimit * float(n) / 32.f :
            nearLimit + (limit - nearLimit) * float(n - 32) / 32.f;
        if (reachable(next)) {
            for (unsigned k = 0; k < 12; ++k) {
                const float mid = (previous + next) * .5f;
                if (reachable(mid)) next = mid; else previous = mid;
            }
            flight = std::max(.05f, next);
            target = forecast(flight);
            return std::isfinite(~target);
        }
        previous = next;
    }
    return false;
}
void observeShtorm(const NuclearMissile &shot, const CVECTOR &position, CVECTOR &velocity, CVECTOR &acceleration,
                   float *horizon = nullptr)
{
    constexpr float interval = .12f;
    if (horizon) *horizon = .35f;
    // Manual steering rebases age each frame; finite differences against its
    // rebased path would otherwise report a stationary target.
    if (shot.manualFlight || shot.coasting) {
        velocity = nuclearVelocity(shot, shot.age);
        acceleration = shot.coasting ? CVECTOR(0.f, -9.81f, 0.f) : CVECTOR(0.f);
        return;
    }
    const float elapsed = std::min(std::max(0.f, shot.age), interval);
    velocity = elapsed > 0.f ? (position - nuclearPosition(shot, shot.age - elapsed)) * (1.f / elapsed) : CVECTOR(0.f);
    acceleration = CVECTOR(0.f);
    if (shot.age < 2.f * interval) return;
    const auto previous = nuclearPosition(shot, shot.age - interval);
    const auto earlier = nuclearPosition(shot, shot.age - 2.f * interval);
    velocity = (position - previous) * (1.f / interval);
    acceleration = (position - previous * 2.f + earlier) * (1.f / (interval * interval));
    const float magnitudeSquared = ~acceleration;
    if (!std::isfinite(magnitudeSquared)) { acceleration = CVECTOR(0.f); return; }
    const auto rawAcceleration = acceleration;
    const float maxAcceleration = shot.type == missile::Type::Oreshnik ? 900.f : shot.type == missile::Type::Kinzhal ? 1500.f : 250.f;
    if (magnitudeSquared > maxAcceleration * maxAcceleration)
        acceleration = acceleration * (maxAcceleration / std::sqrt(magnitudeSquared));
    if (horizon && shot.age >= 3.f * interval) {
        const auto oldest = nuclearPosition(shot, shot.age - 3.f * interval);
        const auto prior = (previous - earlier * 2.f + oldest) * (1.f / (interval * interval));
        const float change = std::sqrt(~(rawAcceleration - prior)) / interval;
        if (std::isfinite(change))
            *horizon = std::clamp(.25f + std::sqrt(magnitudeSquared) / std::max(1.f, change), .35f, 3.f);
    }
    if (shot.type == missile::Type::Kinzhal || shot.type == missile::Type::Shtorm)
        velocity += acceleration * (.5f * interval);
}
bool observeBallistic(missile::Type type) { return type == missile::Type::Shtorm || type == missile::Type::Oreshnik || type == missile::Type::Kinzhal; }
bool pantsirBoostingTarget(const NuclearMissile &shot, const CVECTOR &velocity)
{
    if (shot.coasting || shot.continueVelocity) return false;
    if (shot.type == missile::Type::Kalibr)
        return shot.age < missile::kalibrLaunchDuration(shot.flightVariation);
    if (shot.type == missile::Type::Oreshnik || shot.type == missile::Type::Shtorm || shot.type == missile::Type::Kinzhal) return velocity.y > 0.f;
    return false;
}
float patriotLostTimeout(const OrdnanceState::Interceptor &i)
{
    if (i.missSelfDestructDelay >= .50f) return i.missSelfDestructDelay;
    return .50f + 2.00f * shotVariation(i.serial, uint32_t(i.missileShip) ^ uint32_t(i.missileShot), 0xb62d7431u);
}
CVECTOR observedMissileAcceleration(const NuclearMissile &shot, const CVECTOR &staleVelocity)
{
    if (shot.type != missile::Type::Kalibr || shot.age < .12f) return CVECTOR(0.f);
    const auto current = nuclearVelocity(shot, shot.age);
    const float speed = std::sqrt(~current);
    if (!std::isfinite(speed) || speed < 1.f) return CVECTOR(0.f);
    const auto direction = current * (1.f / speed);
    const float along = std::clamp(((current-staleVelocity) | direction) / .12f, 0.f, 90.f);
    return direction * along;
}
bool interceptorEstimateCruise(const NuclearMissile &shot, const CVECTOR &start, const CVECTOR &position,
                               const CVECTOR &staleVelocity, float speed, float limit,
                               float &flight, CVECTOR &target)
{
    const auto acceleration = observedMissileAcceleration(shot, staleVelocity);
    const auto velocity = staleVelocity + acceleration * std::min(.12f, std::max(0.f, shot.age));
    return interceptorEstimateAccelerating(start, position, velocity, acceleration, speed, limit, flight, target,
                                           interceptorTargetSpeedLimit(shot, velocity));
}
// Intercept a measured trajectory with the same motor distance used for flight.
bool estimatePantsir(const CVECTOR &start, const CVECTOR &position, const CVECTOR &velocity,
                     const CVECTOR &acceleration, float limit, uint32_t serial,
                     float &flight, CVECTOR &target, bool boundedCurve = false, float horizon = 3.f,
                     float maximumSpeed = std::numeric_limits<float>::infinity())
{
    if (!(limit > 0.f) || !std::isfinite(limit) || !std::isfinite(~position) ||
        !std::isfinite(~velocity) || !std::isfinite(~acceleration)) return false;
    limit = std::min(limit, 1.5f);
    const auto forecast = [&](float t) {
        return interceptorForecast(position, velocity, acceleration, t, boundedCurve ? std::min(horizon, 2.5f) : t, maximumSpeed);
    };
    const auto reachable = [&](float t) {
        const auto delta = forecast(t)-start;
        const float travel = pantsirDistance(t, serial);
        return std::isfinite(~delta) && (~delta) <= travel*travel;
    };
    float previous = 0.f;
    const float nearLimit = std::min(limit, 3.f);
    for (unsigned n = 1; n <= 64; ++n) {
        float next = n <= 32 ? nearLimit*float(n)/32.f : nearLimit+(limit-nearLimit)*float(n-32)/32.f;
        if (reachable(next)) {
            for (unsigned k = 0; k < 16; ++k) {
                const float mid = (previous+next)*.5f;
                if (reachable(mid)) next = mid; else previous = mid;
            }
            flight = std::max(.05f, next);
            target = forecast(flight);
            return std::isfinite(~target);
        }
        previous = next;
    }
    return false;
}
bool interceptorForwardSector(const CVECTOR &forward, const CVECTOR &origin, const CVECTOR &target)
{
    const float x = target.x - origin.x, z = target.z - origin.z;
    const float forwardSquared = forward.x * forward.x + forward.z * forward.z;
    const float distanceSquared = x * x + z * z;
    if (!std::isfinite(forwardSquared) || !std::isfinite(distanceSquared) || forwardSquared < .001f) return false;
    if (distanceSquared < .001f) return true;
    // Allow a modest sector behind the beam, but not an almost-aft launch.
    return forward.x * x + forward.z * z >= -.70710678f * std::sqrt(forwardSquared * distanceSquared);
}
inline CVECTOR ShipWorldVelocity(const SHIP_STATE &state)
{
    const float c = std::cos(state.vAng.y), s = std::sin(state.vAng.y);
    return CVECTOR(KNOTS2METERS(state.vSpeed.x * c + state.vSpeed.z * s), state.vSpeed.y,
                   KNOTS2METERS(state.vSpeed.z * c - state.vSpeed.x * s));
}
inline CVECTOR ShipTurnLead(const SHIP_STATE &state, float seconds)
{
    const auto v = ShipWorldVelocity(state);
    const float yaw = std::clamp(state.vRotate.y, -.2f, .2f);
    if (!std::isfinite(yaw) || std::abs(yaw) < .001f) return v * seconds;
    const float a = yaw * seconds;
    return CVECTOR((v.x * std::sin(a) + v.z * (1.f - std::cos(a))) / yaw,
                   v.y * seconds,
                   (v.z * std::sin(a) - v.x * (1.f - std::cos(a))) / yaw);
}
CVECTOR kalibrHullAim(SHIP *ship, const CVECTOR &from, const CVECTOR &desired, const CVECTOR &lead,
                     SEA_BASE *sea, bool avoidWater)
{
    auto *model = ship ? ship->GetModel() : nullptr;
    auto *root = model ? model->GetNode(0) : nullptr;
    if (!root || !root->geo) return desired;
    GEOS::INFO info{}; root->geo->GetInfo(info);
    CVECTOR localFrom;
    root->glob_mtx.MulToInv(from - lead, localFrom);
    CVECTOR localDesired;
    root->glob_mtx.MulToInv(desired - lead, localDesired);
    const CVECTOR center(info.boxcenter.x, info.boxcenter.y, info.boxcenter.z);
    const float minProbeY = center.y - .15f * info.boxsize.y;
    const float maxProbeY = center.y + .20f * info.boxsize.y;
    const CVECTOR points[] = {localDesired, center,
        center + CVECTOR(0.f, .2f * info.boxsize.y, 0.f),
        center + CVECTOR(0.f, -.15f * info.boxsize.y, .15f * info.boxsize.z),
        center + CVECTOR(0.f, -.15f * info.boxsize.y, -.15f * info.boxsize.z)};
    for (size_t i = 0; i < std::size(points); ++i) {
        if (!avoidWater && i == 2) continue;
        const auto &point = points[i];
        CVECTOR probeFrom = localFrom;
        const float horiz = std::hypot(point.x - localFrom.x, point.z - localFrom.z);
        if (probeFrom.y > maxProbeY) {
            const bool insideFootprint = std::abs(localFrom.x - center.x) <= .55f * info.boxsize.x &&
                                         std::abs(localFrom.z - center.z) <= .55f * info.boxsize.z;
            if (horiz > 1.f && !insideFootprint) {
                probeFrom.y = std::clamp(point.y + .2f * horiz, minProbeY, maxProbeY);
            } else {
                probeFrom = point + CVECTOR(std::max(10.f, info.boxsize.x), 0.f, 0.f);
                probeFrom.y = std::clamp(probeFrom.y, minProbeY, maxProbeY);
            }
        }
        auto direction = point - probeFrom;
        if ((~direction) < .001f) continue;
        direction = !direction;
        auto end = point + direction * std::max(10.f, std::sqrt(info.boxsize.x * info.boxsize.x +
            info.boxsize.y * info.boxsize.y + info.boxsize.z * info.boxsize.z));
        auto start = probeFrom;
        const float hit = root->geo->Trace(reinterpret_cast<GEOS::VERTEX &>(start), reinterpret_cast<GEOS::VERTEX &>(end));
        if (std::isfinite(hit) && hit >= 0.f && hit <= 1.f) {
            const auto aim = root->glob_mtx * (start + (end - start) * hit + direction * 2.f) + lead;
            if (avoidWater && sea && aim.y < sea->WaveXZ(aim.x, aim.z) + 2.f) continue;
            return aim;
        }
    }
    auto fallback = desired;
    if (avoidWater && sea) fallback.y = std::max(fallback.y, sea->WaveXZ(fallback.x, fallback.z) + 2.f);
    return fallback;
}
CVECTOR variedShipHullPoint(SHIP *ship, const CVECTOR &from, SEA_BASE *sea, uint32_t shot, uint32_t owner)
{
    if (!ship) return CVECTOR(0.f);
    const CVECTOR base = ship->GetPos();
    const auto &box = ship->State.vRealBoxSize;
    const float uAlong = shotVariation(shot, owner, 0x4b12f911u) - .5f;
    const float uAcross = shotVariation(shot, owner, 0x91e7a233u) - .5f;
    const float uHeight = shotVariation(shot, owner, 0x33c8d455u);
    const auto *model = ship->GetModel();
    const CVECTOR right = model ? !model->mtx.Vx() : CVECTOR(1.f, 0.f, 0.f);
    const CVECTOR fwd = model ? !model->mtx.Vz() : CVECTOR(0.f, 0.f, 1.f);
    const float minY = sea ? sea->WaveXZ(base.x, base.z) + 1.5f : base.y + 1.f;
    const float topY = std::max(minY + 1.f, base.y + std::max(2.f, box.y * .55f));
    CVECTOR desired = base + fwd * (uAlong * box.z * .78f) + right * (uAcross * box.x * .62f);
    desired.y = minY + (topY - minY) * uHeight;
    return kalibrHullAim(ship, from, desired, CVECTOR(0.f), sea, true);
}
CVECTOR variedFortPoint(const CVECTOR &center, SEA_BASE *sea, uint32_t shot, uint32_t owner)
{
    if (AIFort::pAIFort) {
        AIFort::AI_FORT *nearest = nullptr;
        float bestDistSq = 180.f * 180.f;
        for (unsigned fn = 0; fn < AIFort::pAIFort->GetNumForts(); ++fn) {
            auto *f = AIFort::pAIFort->GetFort(fn);
            if (!f) continue;
            const float d2 = ~(f->GetPos() - center);
            if (d2 < bestDistSq) { bestDistSq = d2; nearest = f; }
        }
        if (nearest && nearest->GetAllCannonsNum() > 0) {
            const uint32_t idx = uint32_t(shotVariation(shot, owner, 0x71ab33u) * float(nearest->GetAllCannonsNum())) %
                                 nearest->GetAllCannonsNum();
            if (auto *gun = nearest->GetCannon(idx)) return gun->GetPos();
        }
    }
    const float ang = shotVariation(shot, owner, 0x5281c7u) * 6.2831853f;
    const float rad = 22.f * std::sqrt(shotVariation(shot, owner, 0x9144a1u));
    const float minY = sea ? sea->WaveXZ(center.x, center.z) + 2.5f : center.y + 2.f;
    CVECTOR pt = center + CVECTOR(std::cos(ang) * rad, 0.f, std::sin(ang) * rad);
    pt.y = std::max(minY, center.y + 8.f * shotVariation(shot, owner, 0x18e42bu));
    return pt;
}
CVECTOR clusterImpactAim(const NuclearMissile &missile, const CVECTOR &position,
                         const CVECTOR &velocity, SEA_BASE *sea)
{
    if (!missile.seeker || !missile.guidedShip || missile.manualCluster || missile.manualFlight || missile.coasting)
        return missile.target;
    auto *ship = static_cast<SHIP *>(core.GetEntityPointer(missile.guidedShip));
    if (!ship || !ship->GetModel() || !ATTRIBUTES::IsLive(ship->GetACharacter()))
        return missile.target;
    const float height = std::max(0.f, position.y - (sea ? sea->WaveXZ(position.x, position.z) : 0.f));
    const float time = clusterFallSeconds(height, velocity.y);
    return ship->GetPos() + missile.guidedOffset + ShipTurnLead(ship->State, time);
}
ClusterSurfaceProjection probeClusterSurface(
    ISLAND_BASE *island, const NuclearMissile &missile, float sampleAge,
    const CVECTOR &pos, const CVECTOR &vel)
{
    ClusterSurfaceProjection proj{};
    if (!island || !manual_aim::finite(pos) || !manual_aim::finite(vel)) return proj;
    const float speedSq = ~vel;
    if (!std::isfinite(speedSq) || speedSq < clusterMinOpenSpeed * clusterMinOpenSpeed) return proj;
    constexpr unsigned segs = 3;
    CVECTOR prev = pos;
    for (unsigned s = 1; s <= segs; ++s) {
        const float t0 = clusterMaxOpenFallSeconds * float(s - 1) / float(segs);
        const float t1 = clusterMaxOpenFallSeconds * float(s) / float(segs);
        const float tr = dragTravelTime(clusterAirDrag, t1);
        const CVECTOR next = pos + vel * tr + CVECTOR(0.f, -9.81f * (t1 - tr) / clusterAirDrag, 0.f);
        entid_t rec = 0;
        const float hit = island->TraceWorldWeapon(prev, next, rec);
        if (hit >= 0.f && hit <= 1.f) {
            const CVECTOR hitPt = prev + (next - prev) * hit;
            if (manual_aim::finite(hitPt)) {
                proj.hasHit = true;
                proj.isLand = true;
                proj.hitSeconds = t0 + (t1 - t0) * hit;
                proj.hitX = hitPt.x;
                proj.hitY = hitPt.y;
                proj.hitZ = hitPt.z;
                if (!missile.manualFlight && !missile.coasting && !missile.continueVelocity && missile.duration > 0.f) {
                    const float checkEnd = std::min(missile.duration, sampleAge + .24f);
                    if (checkEnd > sampleAge + 1e-4f) {
                        const CVECTOR midPos = nuclearPosition(missile, (sampleAge + checkEnd) * .5f);
                        const CVECTOR endPos = nuclearPosition(missile, checkEnd);
                        const float h0 = island->TraceWorldWeapon(pos, midPos, rec);
                        const float h1 = (h0 >= 0.f && h0 <= 1.f) ? -1.f : island->TraceWorldWeapon(midPos, endPos, rec);
                        proj.carrierImminent = (h0 >= 0.f && h0 <= 1.f) || (h1 >= 0.f && h1 <= 1.f);
                    }
                } else {
                    proj.carrierImminent = proj.hitSeconds <= .24f;
                }
            }
            break;
        }
        prev = next;
    }
    return proj;
}
inline CVECTOR ShipLocalToWorld(const SHIP &ship, const CVECTOR &local)
{
    const float c = std::cos(ship.State.vAng.y), s = std::sin(ship.State.vAng.y);
    return ship.GetPos() + CVECTOR(local.x * c + local.z * s, local.y, local.z * c - local.x * s);
}
inline CVECTOR ShipWorldToLocal(const SHIP &ship, const CVECTOR &world)
{
    const CVECTOR rel = world - ship.GetPos();
    const float c = std::cos(-ship.State.vAng.y), s = std::sin(-ship.State.vAng.y);
    return CVECTOR(rel.x * c + rel.z * s, rel.y, rel.z * c - rel.x * s);
}
bool held(const char *control)
{
    CONTROL_STATE state{};
    core.Controls->GetControlState(control, state);
    return state.state == CST_ACTIVE || state.state == CST_ACTIVATED;
}
bool activated(const char *control)
{
    CONTROL_STATE state{};
    core.Controls->GetControlState(control, state);
    return state.state == CST_ACTIVATED;
}
void missileSound(const char *name, const CVECTOR &position, float volumeScale = 1.f)
{
    const auto sound = core.GetEntityId("sound");
    if (!sound) return;
    const auto id = core.Send_Message(sound, "lsllllllfff", MSG_SOUND_PLAY, name, SOUND_WAV_3D,
        VOLUME_FX, false, false, false, 0, position.x, position.y, position.z);
    if (id > 0 && volumeScale < 0.999f)
        core.Send_Message(sound, "llf", MSG_SOUND_SET_VOLUME, static_cast<int32_t>(id), std::clamp(volumeScale, 0.f, 1.f));
}
void stopMotorAudio(uint32_t &token, int32_t fadeMs = 35)
{
    if (!token) return;
    if (const auto service = core.GetEntityId("sound"))
        core.Send_Message(service, "lll", MSG_SOUND_STOP, static_cast<int32_t>(token), fadeMs);
    token = 0;
}
void updateMotorAudio(uint32_t &token, const char *alias, const CVECTOR &position, const CVECTOR &listener, float observe)
{
    const float distanceSquared = ~(position-listener);
    if (!std::isfinite(distanceSquared) || distanceSquared >= observe*observe) {
        stopMotorAudio(token, 40);
        return;
    }
    const auto service = core.GetEntityId("sound");
    if (!service) return;
    if (token && core.Send_Message(service, "lllfff", MSG_SOUND_SET_3D_PARAM,
            static_cast<int32_t>(token), SOUND_PARAM_TRACK_MOTOR, position.x, position.y, position.z)) return;
    token = static_cast<uint32_t>(core.Send_Message(service, "lsllllllfff", MSG_SOUND_PLAY, alias, SOUND_WAV_3D,
        VOLUME_FX, false, true, false, 80, position.x, position.y, position.z));
}
void updateMissileMotor(NuclearMissile &missile, const CVECTOR &listener, bool ownShip = false)
{
    const bool cruise = missile.type == missile::Type::Kalibr;
    if (!missile.active || missile.intercepted || missile.coasting || missile.interceptionFragment ||
        isBallisticSubmunition(missile) || (cruise && !missile.ignitionPlayed)) {
        stopMotorAudio(missile.audioMotorToken, 35);
        return;
    }
    const auto head = nuclearPosition(missile, missile.age);
    const auto velocity = nuclearVelocity(missile, missile.age);
    const auto axis = missileVisualAxis(missile, missile.age, velocity);
    const auto tail = head - axis*(cruise ? 4.f : 5.f);
    const bool heavy = missile.type == missile::Type::Oreshnik || missile.type == missile::Type::Shtorm;
    const char *alias = cruise
        ? (ownShip ? "player_phonk_motor_kalibr" : "phonk_motor_kalibr")
        : heavy
        ? (ownShip ? "player_phonk_motor_heavy" : "phonk_motor_heavy")
        : (ownShip ? "player_phonk_motor_light" : "phonk_motor_light");
    updateMotorAudio(missile.audioMotorToken, alias, tail, listener, cruise ? 1180.f : heavy ? 1050.f : 720.f);
}
bool movingFlybySound(const CVECTOR &point, const CVECTOR &direction)
{
    const auto sound = core.GetEntityId("sound");
    if (!sound) return false;
    const auto id = core.Send_Message(sound, "lsllllllfff", MSG_SOUND_PLAY, "phonk_missile_flyby",
        SOUND_WAV_3D, VOLUME_FX, false, false, false, 35, point.x, point.y, point.z);
    if (!id) return false;
    core.Send_Message(sound, "lllfff", MSG_SOUND_SET_3D_PARAM, static_cast<int32_t>(id),
        SOUND_PARAM_FLYBY_DIRECTION, direction.x, direction.y, direction.z);
    return true;
}
bool sonicBoom(bool &played, float &cooldown, const CVECTOR &before, const CVECTOR &after,
               float seconds, const CVECTOR &listener,
               missile::Type type = missile::Type::Kalibr)
{
    if (played || cooldown > 0.f || seconds <= .00001f) return false;
    const auto velocity = (after - before) * (1.f / seconds);
    const float speedSq = ~velocity;
    const float maxRange = type == missile::Type::Oreshnik ? 4200.f :
        (type == missile::Type::Kinzhal || type == missile::Type::Zircon) ? 3200.f : 2600.f;
    if (speedSq <= 340.f * 340.f || (~(after - listener)) > maxRange * maxRange) return false;
    played = true;
    cooldown = .30f;
    missileSound("phonk_missile_sonic", after, type == missile::Type::Oreshnik ? 1.f : .92f);
    if (type == missile::Type::Oreshnik && speedSq > 950.f * 950.f)
        missileSound("phonk_missile_launch_oreshnik", after, .58f);
    return true;
}
inline bool rayIntersectsLocalBox(const CVECTOR &from, const CVECTOR &to, const GEOS::INFO &info, float pad = 0.05f)
{
    const float minX = info.boxcenter.x - info.boxsize.x * .5f - pad;
    const float maxX = info.boxcenter.x + info.boxsize.x * .5f + pad;
    const float minY = info.boxcenter.y - info.boxsize.y * .5f - pad;
    const float maxY = info.boxcenter.y + info.boxsize.y * .5f + pad;
    const float minZ = info.boxcenter.z - info.boxsize.z * .5f - pad;
    const float maxZ = info.boxcenter.z + info.boxsize.z * .5f + pad;
    float tMin = 0.f, tMax = 1.f;
    auto slab = [&](float f, float d, float lo, float hi) {
        if (std::abs(d) < 1.e-8f) return f >= lo && f <= hi;
        const float inv = 1.f / d;
        float t0 = (lo - f) * inv, t1 = (hi - f) * inv;
        if (t0 > t1) std::swap(t0, t1);
        tMin = std::max(tMin, t0);
        tMax = std::min(tMax, t1);
        return tMin <= tMax;
    };
    return slab(from.x, to.x - from.x, minX, maxX) &&
           slab(from.y, to.y - from.y, minY, maxY) &&
           slab(from.z, to.z - from.z, minZ, maxZ);
}
enum class ImpactSurface { Other = 0, Land = 1, Water = 2, Ship = 3, Air = 4 };
float firstSurface(SEA_BASE *sea, ISLAND_BASE *island, const std::vector<entid_t> &ships,
                   const CVECTOR &from, const CVECTOR &to, entid_t ignore = 0,
                   ImpactSurface *surface = nullptr, bool hullOnly = false, entid_t *hitShip = nullptr,
                   bool ignoreWater = false, CVECTOR *hitNormal = nullptr)
{
    float contact = 2.f;
    if (surface) *surface = ImpactSurface::Other;
    if (hitShip) *hitShip = 0;
    if (hitNormal) *hitNormal = CVECTOR(0.f, 1.f, 0.f);
    if (const auto debris = storm::ship::debris::Trace(from, to)) contact = debris.fraction;
    if (island)
    {
        entid_t receiver = 0;
        const float hit = island->TraceWorldWeapon(from, to, receiver);
        if (hit >= 0.f && hit <= 1.f && hit < contact) {
            contact = hit;
            if (surface) *surface = ImpactSurface::Land;
            if (hitNormal && receiver) {
                if (auto *model = static_cast<MODEL *>(core.GetEntityPointer(receiver))) {
                    TRIANGLE tri{};
                    if (model->GetCollideTriangle(tri)) {
                        CVECTOR n = (tri.vrt[1] - tri.vrt[0]) ^ (tri.vrt[2] - tri.vrt[0]);
                        if ((~n) > 1e-8f) {
                            n = !n;
                            if ((n | (to - from)) > 0.f) n = -n;
                            *hitNormal = n;
                        }
                    }
                }
            }
        }
    }
    for (const auto id : ships)
    {
        if (id == ignore) continue;
        auto *ship = static_cast<SHIP *>(core.GetEntityPointer(id));
        auto *model = ship ? ship->GetModel() : nullptr;
        if (!model) continue;
        if (!ignoreWater && sea && static_cast<SHIP_BASE *>(ship)->isDead() &&
            ship->GetPos().y + std::max(3.5f, ship->State.vBoxSize.y * .45f) <
                sea->WaveXZ(ship->GetPos().x, ship->GetPos().z) - .5f)
            continue;
        float hit = 2.f;
        if (hullOnly) {
            auto *root = model->GetNode(0);
            if (!root || !root->geo) continue;
            GEOS::INFO info{}; root->geo->GetInfo(info);
            CVECTOR localFrom, localTo;
            root->glob_mtx.MulToInv(from, localFrom);
            root->glob_mtx.MulToInv(to, localTo);
            if (!rayIntersectsLocalBox(localFrom, localTo, info)) continue;
            hit = root->geo->Trace(reinterpret_cast<GEOS::VERTEX&>(localFrom), reinterpret_cast<GEOS::VERTEX&>(localTo));
        } else hit = model->Trace(from, to);
        if (hit >= 0.f && hit <= 1.f && hit < contact) {
            contact = hit;
            if (surface) *surface = ImpactSurface::Ship;
            if (hitShip) *hitShip = id;
        }
    }
    if (sea && !ignoreWater) {
        const auto hit = manual_aim::waterContact(from, to,
            [&](float x, float z) { return sea->WaveXZ(x, z); });
        if (hit < contact) { contact = hit; if (surface) *surface = ImpactSurface::Water; if (hitShip) *hitShip = 0; }
    }
    return contact;
}
CVECTOR sampleVirtualSkyTarget(const CVECTOR &camPos, const CVECTOR &camDir, float firingRange,
                              uint32_t serial, uint32_t owner, SEA_BASE *sea)
{
    const float burnScale = .70f + .60f * shotVariation(serial, owner, 0x3b81f24au);
    const float skyDist = std::clamp(firingRange * burnScale, std::min(300.f, firingRange), maximumMissileRange * 1.3f);
    CVECTOR right = camDir ^ CVECTOR(0.f, 1.f, 0.f);
    if ((~right) < .001f) right = camDir ^ CVECTOR(1.f, 0.f, 0.f);
    right = !right;
    const CVECTOR up = !(camDir ^ right);
    const float coneAngle = shotVariation(serial, owner, 0x8f24d10bu) * 6.2831853f;
    const float coneRad = .012f * std::sqrt(shotVariation(serial, owner, 0x47c910a3u));
    const CVECTOR skyDir = !(camDir + right * (coneRad * std::cos(coneAngle)) + up * (coneRad * std::sin(coneAngle)));
    CVECTOR skyTarget = camPos + skyDir * skyDist;
    const float estSeconds = skyDist / 1350.f;
    const float gravitySag = std::min(skyDist * .10f, .5f * 4.2f * estSeconds * estSeconds);
    skyTarget.y -= gravitySag;
    if (sea) {
        const float waveFloor = sea->WaveXZ(skyTarget.x, skyTarget.z) + (camDir.y > .18f ? 5.f : .5f);
        skyTarget.y = std::max(skyTarget.y, waveFloor);
    }
    return skyTarget;
}

bool pickTarget(SEA_BASE *sea, ISLAND_BASE *island, const std::vector<entid_t> &ships, const CVECTOR &origin,
                const CVECTOR &camera, CVECTOR direction, CVECTOR &target, bool hullOnly = false, float range = nuclearRange,
                ImpactSurface *selectedSurface = nullptr, bool allowSkyTarget = false)
{
    if (!sea || !manual_aim::finite(origin) || !manual_aim::finite(camera) ||
        !manual_aim::finite(direction) || (~direction) < .5f) return false;
    direction = !direction;
    const CVECTOR offset(camera.x - origin.x, 0.f, camera.z - origin.z);
    const CVECTOR flat(direction.x, 0.f, direction.z);
    const float a = ~flat, b = offset | flat;
    const float c = (~offset) - range * range;
    if (c > 0.f) return false;
    const float discriminant = b * b - a * c;
    float reach = range;
    if (a > 1.e-8f) reach = std::min(range * 4.f, (-b + std::sqrt(std::max(0.f, discriminant))) / a);
    const auto end = camera + direction * reach;
    ImpactSurface surface = ImpactSurface::Other;
    const bool lookingOutOfWater = camera.y < sea->WaveXZ(camera.x, camera.z) && direction.y > -0.25f;
    const float hit = firstSurface(sea, island, ships, camera, end, 0, &surface, hullOnly, nullptr, lookingOutOfWater);
    if (hit <= 1.f) target = camera + (end - camera) * hit;
    else if (allowSkyTarget && direction.y > .10f)
    {
        // Deliberate sky shot above the horizon keeps a virtual point along the camera
        // aim ray matched to firingRange instead of dropping onto the sea floor.
        target = camera + direction * std::min(reach, range);
        surface = ImpactSurface::Other;
    }
    else
    {
        // An empty near-horizon camera ray still chooses a real surface.
        target = end;
        target.y = sea->WaveXZ(target.x, target.z);
        surface = ImpactSurface::Water;
        const CVECTOR top(target.x, std::max(10000.f, camera.y + 1000.f), target.z);
        const float land = firstSurface(sea, island, ships, top, target, 0, &surface, hullOnly);
        if (land >= 0.f && land <= 1.f) target = top + (target - top) * land;
        else surface = ImpactSurface::Water;
    }
    if (selectedSurface) *selectedSurface = surface;
    const CVECTOR distance(target.x - origin.x, 0.f, target.z - origin.z);
    return manual_aim::finite(target) && (~distance) <= range * range + 16.f;
}
// Reuse the cannon's angular range aperture for manual missile targeting.
// The reticle can cover masts/sails or pass just beside the hull; only the
// selected ship's hull becomes the aim point, and foreground terrain still wins.
bool pickManualMissileShip(VDX9RENDER *renderer, SEA_BASE *sea, ISLAND_BASE *island,
                           const std::vector<entid_t> &ships, SHIP &owner, const CMatrix &view,
                           CVECTOR &target, entid_t &targetShip, float range)
{
    CMatrix projection;
    renderer->GetTransform(storm_render::TransformProjection, projection);
    const auto camera = view.Pos(), forward = !view.Vz(), right = !view.Vx(), up = !view.Vy();
    const float zoom = renderer->GetCameraMagnification();
    const float tx = manual_aim::rangeApertureSlope(60.f/2048.f, projection.m[0][0], zoom);
    const float ty = manual_aim::rangeApertureSlope(34.f/1285.f, projection.m[1][1], zoom);
    SHIP *best = nullptr;
    float bestScore = std::numeric_limits<float>::infinity();
    auto *sail = dynamic_cast<CANNON_TRACE_BASE *>(core.GetEntityPointer(core.GetEntityId("sail")));
    // Require a real hull, rigging or sail hit within the reticle aperture.
    // The center ray wins; surrounding samples provide the small aim assist.
    constexpr std::array<std::array<int, 2>, 9> samples{{{{0,0}},{{-1,0}},{{1,0}},{{0,-1}},{{0,1}},{{-1,-1}},{{1,-1}},{{-1,1}},{{1,1}}}};
    for (const auto &sample : samples) {
        const auto ray = !(forward + right * (float(sample[0])*tx*.7f) + up * (float(sample[1])*ty*.7f));
        const auto end = camera + ray * range;
        entid_t hitShip = 0;
        float hit = firstSurface(sea, island, ships, camera, end, owner.GetId(), nullptr, false, &hitShip);
        if (sail) {
            entid_t sailShip = 0;
            const float sailHit = sail->Pick(camera, end, owner.GetId(), sailShip);
            if (sailShip && std::isfinite(sailHit) && sailHit >= 0.f && sailHit <= 1.f && sailHit < hit) {
                hit = sailHit; hitShip = sailShip;
            }
        }
        auto *ship = hitShip ? dynamic_cast<SHIP *>(core.GetEntityPointer(hitShip)) : nullptr;
        if (!ship || ship == &owner || static_cast<SHIP_BASE *>(ship)->isDead()) continue;
        const auto relative = ship->GetPos() - owner.GetPos();
        if (relative.x*relative.x + relative.z*relative.z > range*range) continue;
        const float score = float(sample[0]*sample[0]+sample[1]*sample[1]) + hit*.001f;
        if (score < bestScore) { best = ship; bestScore = score; }
        // The center sample has score <= .001; all other samples score >= 1.
        // Its selected ship is therefore identical to the full nine-ray scan.
        if (sample[0] == 0 && sample[1] == 0) break;
    }
    if (!best) return false;
    auto *model = best->GetModel();
    auto *root = model ? model->GetNode(0) : nullptr;
    if (!root || !root->geo) return false;
    GEOS::INFO info{}; root->geo->GetInfo(info);
    auto bestHull = root->glob_mtx * CVECTOR(info.boxcenter.x, info.boxcenter.y, info.boxcenter.z);
    if (!manual_aim::finite(bestHull)) return false;
    if (sea) bestHull.y = std::max(bestHull.y, sea->WaveXZ(bestHull.x, bestHull.z) + 2.f);
    const auto direction = bestHull-camera;
    if ((~direction) < .001f) return false;
    const auto end = bestHull + !direction * std::max(10.f, best->State.vRealBoxSize.z);
    entid_t hitShip = 0;
    const float hit = firstSurface(sea, island, ships, camera, end, owner.GetId(), nullptr, true, &hitShip);
    if (hit <= 1.f && hitShip != best->GetId()) return false;
    target = kalibrHullAim(best, camera, bestHull, CVECTOR(0.f), sea, true);
    const auto offset = target - owner.GetPos();
    if (offset.x * offset.x + offset.z * offset.z > range * range) return false;
    targetShip = best->GetId();
    return manual_aim::finite(target);
}
NuclearMissile missileTo(const CVECTOR &launch, const CVECTOR &target, int32_t owner, missile::Type type)
{
    const float distance = std::sqrt(~(target - launch));
    NuclearMissile result{launch, target, 0.f, missile::duration(type,
        {launch.x, launch.y, launch.z}, {target.x, target.y, target.z}),
        std::clamp(distance * .16f, 65.f, 650.f), owner, true};
    result.type = type;
    return result;
}
void varyMissile(NuclearMissile &shot, uint32_t owner, float configuredSpeed = 1.f, float configuredAcceleration = 1.f)
{
    shot.damageScale = .9f + .2f * shotVariation(shot.shotId, owner, 0x4cf5ad43u);
    shot.blastScale = std::cbrtf(shot.damageScale);
    const uint32_t seed = std::max(1u, uint32_t((shot.shotId * 0x9e3779b9u) ^ (owner * 0x85ebca6bu) ^ 0x517cc1b7u));
    const unsigned mode = (seed >> 28) & 3u;
    float arcScale = .3f + 1.35f * shotVariation(shot.shotId, owner, 0xc14d9b73u);
    if (shot.type == missile::Type::Kinzhal) {
        if (mode == 0) arcScale = 1.10f + .55f * shotVariation(shot.shotId, owner, 0x6c8e9123u);
        else if (mode == 3) arcScale = .38f + .45f * shotVariation(shot.shotId, owner, 0x6c8e9123u);
    } else if (shot.type == missile::Type::Shtorm) {
        if (mode == 2) arcScale = .35f + .35f * shotVariation(shot.shotId, owner, 0x6c8e9123u);
        else if (mode == 3) arcScale = 1.15f + .50f * shotVariation(shot.shotId, owner, 0x6c8e9123u);
    }
    shot.flightVariation = {
        .97f + .06f * shotVariation(shot.shotId, owner, 0x178be123u),
        .98f + .04f * shotVariation(shot.shotId, owner, 0x57d312a5u),
        .96f + .08f * shotVariation(shot.shotId, owner, 0xac882f41u), configuredSpeed, configuredAcceleration,
        arcScale, std::min(2u, uint32_t(shotVariation(shot.shotId, owner, 0x3f10cd25u) * 3.f)), seed};
    shot.duration = missile::duration(shot.type,
        {shot.launch.x, shot.launch.y, shot.launch.z},
        {shot.target.x, shot.target.y, shot.target.z}, shot.flightVariation);
    shot.nominalMeanSpeed = std::sqrt(~(shot.target - shot.launch)) / std::max(.001f, shot.duration);
    if (shot.type == missile::Type::Oreshnik)
        shot.durability = 2u + uint32_t(shotVariation(shot.shotId, owner, 0x8a1b2c3du) < .5f ? 0u : 1u);
}
// Keep the existing curve and impact point, but spend more time in tight turns.
// Reserve part of the 80g budget for target correction and evasive movement.
void initializeKinzhalTiming(NuclearMissile &shot)
{
    if (shot.type != missile::Type::Kinzhal || shot.kinzhalTiming) return;
    // Curvature uses second differences. Sample in launch-local horizontal
    // coordinates so world-space float cancellation cannot invent tight turns.
    // Keep height absolute and do not change the live missile or its aim point.
    auto sample = shot;
    sample.target.x -= sample.launch.x;
    sample.target.z -= sample.launch.z;
    sample.launch.x = sample.launch.z = 0.f;
    constexpr int count = KinzhalTiming::samples;
    auto timing = std::make_shared<KinzhalTiming>();
    timing->referenceDuration = shot.duration;
    std::array<CVECTOR, count + 1> position;
    std::array<float, count + 1> speed{}, cap{}, distance{};
    const float dt = shot.duration / float(count);
    const float cruiseCap = missile::variedCruise(shot.type, shot.flightVariation);
    for (int i = 0; i <= count; ++i) {
        const float time = dt * i;
        position[i] = nuclearPosition(sample, time);
        const auto velocity = nuclearVelocity(sample, time);
        const float speed2 = ~velocity;
        speed[i] = std::sqrt(speed2);
        cap[i] = std::min(speed[i], cruiseCap);
        if (i > 0) {
            cap[i] = std::max(cap[i], cap[i - 1]);
            distance[i] = std::sqrt(~(position[i] - position[i - 1]));
        }
    }
    const float tangentialAcceleration = 1000.f *
        missile::settingScale(shot.flightVariation.configuredSpeed) *
        missile::settingScale(shot.flightVariation.configuredAcceleration);
    for (int i = count-1; i >= 0; --i)
        cap[i] = std::min(cap[i], std::sqrt(cap[i+1]*cap[i+1] + 2.f*tangentialAcceleration*distance[i+1]));
    for (int i = 1; i <= count; ++i)
        cap[i] = std::min(cap[i], std::sqrt(cap[i-1]*cap[i-1] + 2.f*tangentialAcceleration*distance[i]));
    for (int i = 1; i <= count; ++i)
        timing->time[i] = timing->time[i-1] + 2.f*distance[i]/std::max(.01f, cap[i]+cap[i-1]);
    for (int i = 0; i <= count; ++i)
        timing->rate[i] = speed[i] > .01f ? cap[i]/speed[i] : 1.f;
    if (!std::isfinite(timing->time[count]) || timing->time[count] <= 0.f) return;
    shot.duration = timing->time[count];
    shot.nominalMeanSpeed = std::sqrt(~(shot.target - shot.launch)) / shot.duration;
    shot.kinzhalTiming = std::move(timing);
}
void advanceEvasion(NuclearMissile &shot, float dt)
{
    if (shot.evasionStart < 0.f || !(dt > 0.f) ||
        (shot.type != missile::Type::Kinzhal && shot.type != missile::Type::Kalibr)) return;
    const float originalAge = shot.age;
    float left = std::min(dt, std::max(0.f, shot.duration - shot.age));
    if (shot.kinzhalReplanned) {
        const float terminalSpeed = std::max(1.f, std::sqrt(~shot.kinzhalTerminalVelocity));
        const float rampDuration = std::max(.1f, missile::variedRamp(shot.type, shot.flightVariation));
        const float initialCruise = missile::variedCruise(shot.type, shot.flightVariation) *
            missile::variedInitial(shot.type, shot.flightVariation);
        const float speedSetting = missile::settingScale(shot.flightVariation.configuredSpeed);
        const float accelSetting = missile::settingScale(shot.flightVariation.configuredAcceleration);
        const float steerLimit = 900.f * 9.81f * std::max(1.f, speedSetting * speedSetting);
        const float maxParallelAccel = std::max(1000.f, 1000.f * speedSetting * accelSetting);
        if (missileFlightProgress(shot, shot.age) >= .5f || shot.duration - shot.age <= .25f) left = dt;
        while (left > .000001f) {
            const float step = std::min(.010f, left);
            const auto position = shot.evasionPosition;
            const auto velocity = shot.evasionVelocity;
            const float speed2 = ~velocity;
            const float speed = std::sqrt(speed2);
            const auto axis = speed > 1.f ? velocity * (1.f / speed) : CVECTOR(0.f, 0.f, 1.f);
            const auto toTarget = shot.target - position;
            const float distance = std::sqrt(~toTarget);
            const auto los = distance > .001f ? toTarget * (1.f / distance) : axis;
            const float forwardDot = los | axis;
            if (speed > 1.f && distance <= speed * step) {
                const float arrival = distance / speed;
                shot.evasionPosition = shot.target;
                shot.evasionVelocity = velocity;
                shot.duration = shot.age + arrival;
                shot.evasionStateAge = shot.duration;
                shot.age = shot.duration;
                left = 0.f;
            } else {
                const bool terminal = missileFlightProgress(shot, shot.age) >= .5f || shot.duration - shot.age <= .25f;
                if (terminal && speed > 1.f && forwardDot > 0.f)
                    shot.duration = std::max(shot.duration, shot.age + step + distance / speed);
                const float timeToGo = std::max(.05f, distance / std::max(1.f, speed));
                auto lateralTarget = los - axis * forwardDot;
                if (forwardDot < 0.f && (~lateralTarget) < .01f) {
                    lateralTarget = axis ^ CVECTOR(0.f, 1.f, 0.f);
                    if ((~lateralTarget) < .001f) lateralTarget = axis ^ CVECTOR(1.f, 0.f, 0.f);
                    lateralTarget = !lateralTarget;
                }
                const float sinTheta = std::sqrt(~lateralTarget);
                auto steer = lateralTarget * (4.f * speed / timeToGo);
                const float steerMag = std::sqrt(~steer);
                if (steerMag > steerLimit) steer *= steerLimit / steerMag;

                auto lateral = steer;
                const float vNorm2 = speed2 / (1800.f * 1800.f);
                const float arcHeadroomLimit = std::max(1.f, 95.f * 9.81f * vNorm2);
                const float evadeAccel = 105.f * 9.81f * std::min(1.f, vNorm2);
                const float requiredArcAccel = distance > 1.f ? 2.f * speed2 * sinTheta / distance : steerLimit;
                const float headroom = std::clamp(1.f - requiredArcAccel / arcHeadroomLimit, 0.f, 1.f);
                const float timeGate = std::clamp((timeToGo - .35f) / .25f, 0.f, 1.f);
                const float evadeScale = headroom * timeGate;
                if (evadeScale > 0.f && shot.age - shot.evasionStart < shot.evasionDuration) {
                    auto evade = shot.evasionOffset - axis * (shot.evasionOffset | axis);
                    if ((~evade) > .0001f) lateral += !evade * (evadeAccel * evadeScale);
                }
                const float lateralMag = std::sqrt(~lateral);
                if (lateralMag > steerLimit) lateral *= steerLimit / lateralMag;

                const float u = std::clamp(shot.age / rampDuration, 0.f, 1.f);
                const float rampSmooth = u * u * (3.f - 2.f * u);
                const float desiredSpeed = std::max(speed, initialCruise + (terminalSpeed - initialCruise) * rampSmooth);
                const float parallel = std::clamp((desiredSpeed - speed) / .15f, 0.f, maxParallelAccel);

                if (speed > 1.f) {
                    const float nextSpeed = speed + parallel * step;
                    auto nextVelocity = velocity + (lateral + axis * parallel) * step;
                    const float nextMagnitude = std::sqrt(~nextVelocity);
                    nextVelocity = nextMagnitude > .001f ? nextVelocity * (nextSpeed / nextMagnitude) : axis * nextSpeed;
                    shot.evasionPosition += (velocity + nextVelocity) * (.5f * step);
                    shot.evasionVelocity = nextVelocity;
                } else {
                    const auto acceleration = lateral + axis * parallel;
                    shot.evasionPosition += velocity * step + acceleration * (.5f * step * step);
                    shot.evasionVelocity += acceleration * step;
                }
                shot.evasionStateAge = std::min(shot.duration, shot.age + step);
                shot.age = std::min(shot.duration, shot.age + step);
                left -= step;
                if (shot.age >= shot.duration) left = 0.f;
            }
            const auto &last = shot.evasionHistory[(shot.evasionHistoryNext + shot.evasionHistory.size() - 1u) % shot.evasionHistory.size()];
            if (shot.evasionStateAge - last.age >= .010f) {
                shot.evasionHistory[shot.evasionHistoryNext] = {shot.evasionStateAge, shot.evasionPosition, shot.evasionVelocity};
                shot.evasionHistoryNext = (shot.evasionHistoryNext + 1u) % shot.evasionHistory.size();
                shot.evasionHistoryCount = std::min(unsigned(shot.evasionHistory.size()), shot.evasionHistoryCount + 1u);
            }
        }
        shot.age = originalAge;
        return;
    }
    while (left > .000001f) {
    dt = std::min(.010f, left);
    NuclearMissile base = shot;
    base.evasionStart = -1.f;
    const float sample = std::min({.025f, shot.age, shot.duration - shot.age});
    const float before = shot.age - sample, after = shot.age + sample;
    CVECTOR baseline(0.f);
    if (shot.age - before > .001f && after - shot.age > .001f)
        baseline = (nuclearPosition(base, after) + nuclearPosition(base, before) -
                    nuclearPosition(base, shot.age) * 2.f) * (1.f / (sample * sample));
    const auto velocity = nuclearVelocity(shot, shot.age);
    const float speed2 = ~velocity;
    if (speed2 > 1.f) baseline -= velocity * ((baseline | velocity) / speed2);
    // Reserve headroom for moving-target guidance and discrete integration.
    const float limit = (shot.type == missile::Type::Kinzhal ? 65.f : 30.f) * 9.81f;
    // Leave enough time to brake the accumulated side velocity and return to
    // the aim point. Once recovery begins, do not switch back mid-manoeuvre.
    {
        const float capacity = std::max(10.f, .5f * (shot.type == missile::Type::Kinzhal ?
            limit - std::sqrt(~baseline) : limit));
        const float returnTime = std::sqrt(~shot.evasionVelocity) / capacity +
            2.f * std::sqrt(std::sqrt(~shot.evasionPosition) / capacity);
        if (shot.duration - shot.age <= returnTime + .05f) shot.evasionReturning = true;
    }
    const bool escaping = shot.age - shot.evasionStart < shot.evasionDuration && !shot.evasionReturning;
    CVECTOR desired = escaping ? shot.evasionOffset * limit :
        shot.evasionPosition * (-2.f / (.5f * .5f)) + shot.evasionVelocity * (-2.f / .5f);
    if (speed2 > 1.f && escaping)
        desired -= velocity * ((desired | velocity) / speed2);
    const float desired2 = ~desired;
    if (desired2 > limit * limit) desired *= limit / std::sqrt(desired2);
    if (shot.type == missile::Type::Kinzhal) {
        const float aa = ~desired, bb = 2.f * (baseline | desired), cc = (~baseline) - limit * limit;
        if (aa > .0001f) {
            const float disc = bb * bb - 4.f * aa * cc;
            const float maximum = disc >= 0.f ? (-bb + std::sqrt(disc)) / (2.f * aa) : 0.f;
            desired *= std::clamp(maximum, 0.f, 1.f);
        }
    }
    shot.evasionPosition += shot.evasionVelocity * dt + desired * (.5f * dt * dt);
    shot.evasionVelocity += desired * dt;
    shot.evasionStateAge = shot.age + dt;
    const auto &last = shot.evasionHistory[(shot.evasionHistoryNext + shot.evasionHistory.size() - 1u) % shot.evasionHistory.size()];
    if (shot.evasionStateAge - last.age >= .010f) {
        shot.evasionHistory[shot.evasionHistoryNext] = {shot.evasionStateAge, shot.evasionPosition, shot.evasionVelocity};
        shot.evasionHistoryNext = (shot.evasionHistoryNext + 1u) % shot.evasionHistory.size();
        shot.evasionHistoryCount = std::min(unsigned(shot.evasionHistory.size()), shot.evasionHistoryCount + 1u);
    }
    shot.age += dt;
    left -= dt;
    }
    shot.age = originalAge;
}
void evadeInterceptor(NuclearMissile &shot, const CVECTOR &defender, SEA_BASE *sea, const CVECTOR *threat = nullptr)
{
    if ((shot.type != missile::Type::Kinzhal && shot.type != missile::Type::Kalibr) || shot.continueVelocity) return;
    (void)defender;
    const unsigned attempt = shot.evasionAttempts++;
    if (shot.evasionStart >= 0.f && shot.age - shot.evasionStart <
        (shot.type == missile::Type::Kalibr ? kalibrEvasionDuration : shot.evasionDuration)) return;
    const bool firstEvasion = shot.evasionStart < 0.f;
    const bool startReplan = firstEvasion && shot.type == missile::Type::Kinzhal;
    const auto position = startReplan ? nuclearPosition(shot, shot.age) : CVECTOR(0.f);
    const auto velocityAtStart = startReplan ? nuclearVelocity(shot, shot.age) : CVECTOR(0.f);
    CVECTOR terminalVelocity(0.f);
    if (startReplan) {
        auto nominal = shot;
        nominal.hasGuidanceClock = false;
        nominal.guidanceVelocity = CVECTOR(0.f);
        nominal.duration = shot.hasGuidanceClock ? shot.guidanceCurveDuration : shot.duration;
        terminalVelocity = nuclearVelocity(nominal, nominal.duration);
    }
    shot.evasionStart = shot.age;
    shot.evasionReturning = false;
    if (firstEvasion) {
        shot.kinzhalReplanned = startReplan;
        if (startReplan) shot.hasGuidanceClock = false;
        shot.kinzhalReplanAge = shot.age;
        shot.kinzhalTerminalVelocity = terminalVelocity;
        shot.evasionPosition = startReplan ? position : CVECTOR(0.f);
        shot.evasionVelocity = startReplan ? velocityAtStart : CVECTOR(0.f);
        shot.evasionStateAge = shot.age;
        shot.evasionHistory[0] = {shot.age, shot.evasionPosition, shot.evasionVelocity};
        shot.evasionHistoryNext = shot.evasionHistoryCount = 1;
    }
    shot.evasionOffset = CVECTOR(0.f);
    const auto velocity = nuclearVelocity(shot, shot.age);
    CVECTOR sideways(-velocity.z, 0.f, velocity.x);
    CVECTOR up(0.f, 1.f, 0.f);
    const float speed = std::sqrt(~velocity);
    if (speed > 1.f) {
        const auto forward = velocity * (1.f / speed);
        sideways = forward ^ CVECTOR(0.f, 1.f, 0.f);
        if ((~sideways) < .001f) sideways = forward ^ CVECTOR(1.f, 0.f, 0.f);
        sideways = !sideways;
        // sideways = forward x worldUp, so sideways x forward is up.
        // Reversing this cross product inverted vertical evasion and made
        // the downward-clearance guard protect the wrong manoeuvre.
        up = !(sideways ^ forward);
    }
    if ((~sideways) < .001f) return;
    float sign = shotVariation(shot.shotId, uint32_t(shot.owner), 0x1cd773b5u ^ (attempt * 0x85ebca6bu)) < .5f ? -1.f : 1.f;
    if (threat) {
        const float side = ((*threat - nuclearPosition(shot, shot.age)) | (!sideways));
        if (std::abs(side) > .1f) sign = side > 0.f ? -1.f : 1.f;
    }
    const float variation = shotVariation(shot.shotId, uint32_t(shot.owner), 0x38f5a7c3u ^ attempt);
    float vertical = 0.f;
    if (shot.type == missile::Type::Kalibr) {
        vertical = 2.f + 4.f * variation;
    } else {
        const float vSign = threat ? (((*threat).y > nuclearPosition(shot, shot.age).y) ? -1.f : 1.f) : ((attempt & 1u) ? -1.f : 1.f);
        vertical = vSign * (30.f + 45.f * variation);
    }
    if (sea && vertical < 0.f) {
        float clearance = std::numeric_limits<float>::infinity();
        for (const float elapsed : {.25f, .75f, 1.25f, 1.75f}) {
            const auto point = nuclearPosition(shot, std::min(shot.duration, shot.age + elapsed));
            clearance = std::min(clearance, point.y - sea->WaveXZ(point.x, point.z));
        }
        if (std::isfinite(clearance)) vertical = std::max(vertical, -std::max(0.f, clearance - 8.f));
    }
    if (shot.type == missile::Type::Kinzhal) {
        shot.evasionOffset = sideways * (sign * 75.f * (.75f + .5f * variation)) + up * vertical;
    } else {
        shot.evasionOffset = !sideways * (sign * kalibrEvasionOffsetLimit * (.65f + .7f * variation));
        shot.evasionOffset.y = vertical;
    }
    const float strength = shotVariation(shot.shotId, uint32_t(shot.owner), 0x45ab12u ^ attempt);
    const float scale = .22f + .78f * strength * strength;
    if ((~shot.evasionOffset) > .0001f) shot.evasionOffset = (!shot.evasionOffset) * scale;
}
void considerInterceptorEvasion(NuclearMissile &shot, OrdnanceState::Interceptor &interceptor,
                                float previousAge, const CVECTOR &defender, SEA_BASE *sea)
{
    if (shot.type == missile::Type::Kalibr && shot.age < missile::kalibrLaunchDuration(shot.flightVariation)) return;
    if (shot.type == missile::Type::Kinzhal &&
        (shot.duration - shot.age <= .25f || (!shot.kinzhalReplanned && missileFlightProgress(shot, shot.age) >= .92f)))
        return;
    if (interceptor.evasionTriggered) {
        if ((shot.type != missile::Type::Kinzhal && shot.type != missile::Type::Kalibr) || shot.evasionStart < 0.f ||
            shot.age - shot.evasionStart < (shot.type == missile::Type::Kalibr ? kalibrEvasionDuration : shot.evasionDuration)) return;
        // The previous manoeuvre is over: this interceptor can be observed
        // again if it is still approaching, without a fixed manoeuvre count.
        interceptor.evasionTriggered = false;
        interceptor.evasionDetectionAge = -1.f;
    }
    const auto position = interceptorPosition(interceptor, interceptor.age / interceptor.duration);
    const auto relative = nuclearPosition(shot, shot.age) - position;
    const float distance = std::sqrt(~relative);
    if ((shot.type != missile::Type::Kinzhal && shot.type != missile::Type::Kalibr) ||
        (shot.type == missile::Type::Kinzhal && !shot.kinzhalTiming)) {
        if (distance <= 300.f) {
            interceptor.evasionTriggered = true;
            evadeInterceptor(shot, defender, sea, &position);
        }
        return;
    }
    const float dt = interceptor.age - previousAge;
    const auto previous = interceptorPosition(interceptor, previousAge / interceptor.duration);
    const auto interceptorVelocity = dt > 0.f ? (position - previous) * (1.f / dt) : CVECTOR(0.f);
    const float closing = distance > .01f ?
        std::max(0.f, -(relative | (nuclearVelocity(shot, shot.age) - interceptorVelocity)) / distance) : 0.f;
    if (interceptor.evasionDetectionAge < 0.f) {
        if (closing <= .01f) return;
        const float reaction = .08f + .17f * shotVariation(shot.shotId, uint32_t(shot.owner),
                                                          interceptor.serial ^ 0x9d52b7e3u);
        // Allow a brief manoeuvre margin beyond two reaction times.
        // The fuse radius is where proximity first becomes relevant.
        const float warningTime = shot.type == missile::Type::Kalibr ? reaction + 2.f : 2.f * reaction + .15f;
        if (distance > interceptor.blastRadius + closing * warningTime) return;
        interceptor.evasionDetectionAge = interceptor.age;
        interceptor.evasionReactionDelay = reaction;
    }
    if (interceptor.age - interceptor.evasionDetectionAge < interceptor.evasionReactionDelay || closing <= .01f) return;
    if (shot.type == missile::Type::Kalibr) {
        if (shot.evasionStart >= 0.f && shot.age - shot.evasionStart < kalibrEvasionDuration) return;
        interceptor.evasionTriggered = true;
        shot.evasionDuration = .4f;
        evadeInterceptor(shot, defender, sea, &position);
        return;
    }
    const float remaining = shot.duration - shot.age;
    const float required = std::clamp(1.2f * distance / std::max(100.f, closing), .12f, .55f);
    if (remaining <= .025f ||
        (shot.evasionStart >= 0.f && shot.age - shot.evasionStart < shot.evasionDuration)) return;
    interceptor.evasionTriggered = true;
    shot.evasionDuration = std::min(required, remaining);
    evadeInterceptor(shot, defender, sea, &position);
}
constexpr float clusterSubmunitionNose = 1.7f;
constexpr float clusterSubmunitionTail = -2.f;
constexpr float clusterSubmunitionRadius = .68f;
constexpr float clusterSubmunitionOuterRadius = .95f;
template<class Emit> void clusterSubmunitionGeometry(unsigned variant, Emit emit)
{
    using V = storm::ship::phonk::missile::Vertex;
    constexpr unsigned sides=8;
    constexpr float tau=6.283185307f;
    const float z[]={clusterSubmunitionTail,-1.5f,.85f,clusterSubmunitionNose};
    const float radius[]={.35f,clusterSubmunitionRadius,.60f,0.f};
    const uint32_t colors[]={0xff594c3a,0xff7e7357,0xff9d9273,0xffb4a989};
    const auto point=[&](unsigned ring,unsigned side){
        const float a=tau*float(side%sides)/float(sides);
        return storm::ship::phonk::missile::Vec3{radius[ring]*std::cos(a),radius[ring]*std::sin(a),z[ring]};
    };
    for(unsigned ring=0;ring<3;++ring) for(unsigned side=0;side<sides;++side) {
        const auto color=colors[(ring+side+variant)%4];
        V a{point(ring,side),color},b{point(ring,side+1),color};
        V c{point(ring+1,side+1),color},d{point(ring+1,side),color};
        emit(a,b,c);emit(a,c,d);
    }
    for(unsigned fin=0;fin<4;++fin) {
        const float a=tau*float(fin)/4.f, x=std::cos(a),y=std::sin(a);
        V p{{x*.36f,y*.36f,-1.1f},0xff655b48},q{{x*.36f,y*.36f,-2.f},0xff655b48};
        V r{{x*clusterSubmunitionOuterRadius,y*clusterSubmunitionOuterRadius,-2.f},0xff91846b};emit(p,q,r);emit(r,q,p);
    }
}
template<class Emit> void interceptionDebrisGeometry(unsigned variant, Emit emit)
{
    using V = storm::ship::phonk::missile::Vertex;
    // A torn, slightly curved piece of casing with a glowing broken edge.
    const float tilt = .12f + .05f * float(variant % 4u);
    const float length = 1.3f + .2f * float(variant % 3u);
    const V a{{-.48f,-.10f,-length},0xff282725};
    const V b{{ .46f, .08f,-length*.8f},0xff4a4039};
    const V c{{ .35f, tilt, length*.7f},0xff342e2b};
    const V d{{-.36f, .04f, length},0xff534039};
    const V e{{-.10f, tilt+.04f, length*.5f},0xffbc5421};
    emit(a,b,c); emit(a,c,d); emit(c,e,d);
    emit(c,b,a); emit(d,c,a); emit(d,e,c);
}
float clusterAimRadius(missile::Type type, float blastScale)
{
    const float base = type == missile::Type::Oreshnik ? 150.f :
                       type == missile::Type::Shtorm ? 90.f :
                       type == missile::Type::Kinzhal ? 75.f :
                       type == missile::Type::Zircon ? 46.f : 62.f;
    return base * blastScale;
}
void clusterPatternRadii(missile::Type type, float blastScale, float &along, float &side)
{
    if (type == missile::Type::Oreshnik) {
        along = side = 210.f * blastScale;
        return;
    }
    const float aim = clusterAimRadius(type, blastScale);
    along = aim * 1.15f;
    side = aim * .85f;
}
float warheadBaseTntKg(unsigned warhead, bool cluster)
{
    if (warhead == PHONK_WARHEAD_KINETIC) return 0.f;
    if (cluster) return 18.f;
    if (warhead == PHONK_WARHEAD_TANDEM) return 160.f;
    if (warhead == PHONK_WARHEAD_THERMOBARIC) return 750.f;
    if (warhead == 4u) return 280.f; // Incendiary
    return 450.f; // HE
}
float conventionalMissileRadius(missile::Type type, bool cluster, unsigned warhead)
{
    if (type == missile::Type::Patriot) return 16.f;
    if (type == missile::Type::Pantsir) return 20.f;
    if (warhead == PHONK_WARHEAD_KINETIC) return type == missile::Type::Oreshnik ? 12.f : 9.f;
    const float tntKg = missilePayloadScale(type) * warheadBaseTntKg(warhead, cluster);
    const float cubeScale = std::cbrtf(std::max(1.f, tntKg) / 450.f);
    if (cluster)
    {
        // Oreshnik MIRV buses keep a wide 26 m visual/blast footprint while per-warhead multiplier stays bounded.
        const float subBase = type == missile::Type::Oreshnik ? 26.f : 15.0f;
        return subBase * (warhead == PHONK_WARHEAD_THERMOBARIC ? 1.35f : 1.f);
    }
    if (warhead == PHONK_WARHEAD_TANDEM)
    {
        return 14.f * std::cbrtf(missilePayloadScale(type));
    }
    // Single-warhead blast radius scaled by cube-root TNT equivalent (Kalibr HE = 18 m -> Oreshnik HE = ~36 m direct,
    // extended by thermobaric overpressure factor so blast sphere and damage falloff match).
    const float base = 18.f * cubeScale * (warhead == PHONK_WARHEAD_THERMOBARIC ? 1.28f : 1.f);
    return type == missile::Type::Oreshnik ? base * 2.2f : type == missile::Type::Zircon ? base * .65f : base;
}
float missileSpreadScale(missile::Type type, unsigned warhead)
{
    if (missile::isAirDefense(type)) return 0.f;
    if (warhead == 2) return .35f;
    if (type == missile::Type::Kalibr || type == missile::Type::Zircon)
        return warhead == 0 ? .65f : (warhead == PHONK_WARHEAD_TANDEM || warhead == PHONK_WARHEAD_KINETIC) ? .26f : .48f;
    if (type == missile::Type::Kinzhal)
        return warhead == 0 ? .70f : (warhead == PHONK_WARHEAD_TANDEM || warhead == PHONK_WARHEAD_KINETIC) ? .28f : .52f;
    return warhead == 0 ? .80f : (warhead == PHONK_WARHEAD_TANDEM || warhead == PHONK_WARHEAD_KINETIC) ? .30f : .55f;
}
float airDefenseMaxRange(missile::Type, float firingRange)
{
    return missileRange(firingRange);
}
bool airDefenseTargetEligible(const NuclearMissile &tm, int32_t shooterOwner,
                              const NuclearMissile *self = nullptr, bool allowSubmunition = false,
                              bool allowOwnStrike = true)
{
    if (&tm == self || !tm.active || tm.intercepted || tm.interceptionFragment) return false;
    if (!allowSubmunition && isBallisticSubmunition(tm)) return false;
    if (tm.owner == shooterOwner) {
        // Own AA rockets must NEVER trigger on each other or on themselves.
        if (missile::isAirDefense(tm.type)) return false;
        if (!allowOwnStrike) return false;
        if (tm.age < .6f) return false;
    }
    return true;
}
struct AirInterceptSolution
{
    CVECTOR targetPos{};
    CVECTOR leadPos{};
    float dist = 0.f;
    float leadDist = 0.f;
    float leadTime = 0.f;
    float maxRange = 0.f;
    bool reachable = false;
};
AirInterceptSolution solveAirIntercept(missile::Type ourType, const CVECTOR &ourPos, float ourSpeed,
                                       bool piloted, float firingRange, SEA_BASE *sea,
                                       const NuclearMissile &tm, float targetAge,
                                       const missile::FlightVariation &ourVar = {})
{
    AirInterceptSolution out{};
    out.maxRange = airDefenseMaxRange(ourType, firingRange);
    out.targetPos = nuclearPosition(tm, targetAge);
    out.leadPos = out.targetPos;
    const CVECTOR rel = out.targetPos - ourPos;
    out.dist = std::sqrt(~rel);
    if (!std::isfinite(out.dist) || out.dist < (piloted ? 15.f : 65.f)) return out;
    const CVECTOR tVel = nuclearVelocity(tm, targetAge);
    // Patriot uses full trajectory prediction; Pantsir fires into a kinematic linear-lead zone
    // with no mid-flight guidance, so fast curving/evading missiles naturally defeat it more often.
    const bool scriptedPath = ourType == missile::Type::Patriot && !tm.manualFlight && !tm.continueVelocity && tm.duration > 0.f;
    const float targetRem = scriptedPath
        ? std::max(0.f, tm.duration - targetAge)
        : std::clamp(tm.duration - targetAge, 0.f, 12.f);
    const float nominalSpeed = std::max(400.f, missile::profile(ourType).speed * .8f);
    const float maxFlight = std::max(ourType == missile::Type::Patriot ? 7.5f : 4.5f,
                                     out.maxRange / nominalSpeed + 2.5f);
    const auto predictAt = [&](float dt) {
        const float clamped = std::max(0.f, dt);
        return scriptedPath
            ? nuclearPosition(tm, std::min(tm.duration, targetAge + clamped))
            : (out.targetPos + tVel * clamped);
    };
    const auto timeToPoint = [&](const CVECTOR &pt) {
        const float dPt = std::sqrt(~(pt - ourPos));
        return piloted
            ? std::clamp(dPt / std::max(250.f, ourSpeed), .02f, maxFlight + 2.f)
            : missile::duration(ourType, {ourPos.x, ourPos.y, ourPos.z},
                                {pt.x, pt.y, pt.z}, ourVar);
    };
    const float searchMax = std::min(targetRem, maxFlight);
    float flightTime = searchMax;
    bool foundRoot = false;
    if (searchMax > 1e-4f) {
        // Bracketed scan + bisection on g(t) = timeToPoint(predictAt(t)) - t.
        // Unlike un-damped fixed-point iteration, this converges reliably even when
        // target speed exceeds interceptor speed (Kalibr/Kinzhal/Zircon/Oreshnik).
        constexpr int samples = 32;
        float prevT = 0.f;
        float prevG = timeToPoint(predictAt(0.f));
        if (std::isfinite(prevG) && prevG <= 0.f) {
            flightTime = .02f;
            foundRoot = true;
        } else {
            for (int i = 1; i <= samples; ++i) {
                const float curT = searchMax * (float(i) / float(samples));
                const float reqT = timeToPoint(predictAt(curT));
                const float curG = reqT - curT;
                if (std::isfinite(curG) && curG <= 0.f) {
                    float lo = prevT, hi = curT;
                    for (int b = 0; b < 18; ++b) {
                        const float mid = .5f * (lo + hi);
                        const float gMid = timeToPoint(predictAt(mid)) - mid;
                        if (std::isfinite(gMid) && gMid <= 0.f) hi = mid; else lo = mid;
                    }
                    flightTime = .5f * (lo + hi);
                    foundRoot = true;
                    break;
                }
                prevT = curT;
                prevG = curG;
            }
        }
    }
    if (!foundRoot) {
        const float closing = -(tVel | rel) / out.dist;
        const float approxSpd = piloted ? std::max(250.f, ourSpeed) : std::max(300.f, missile::profile(ourType).speed * .8f);
        flightTime = std::clamp(out.dist / std::max(250.f, approxSpd + std::max(0.f, closing)), .02f, std::max(.02f, searchMax));
    }
    const float clampedLeadT = std::min(flightTime, std::max(0.f, searchMax));
    out.leadPos = predictAt(clampedLeadT);
    out.leadDist = std::sqrt(~(out.leadPos - ourPos));
    out.leadTime = flightTime;
    const float requiredTime = timeToPoint(out.leadPos);
    const CVECTOR verifyPos = predictAt(std::min(requiredTime, targetRem));
    const float interceptErr = std::sqrt(~(verifyPos - out.leadPos));
    const float waterFloor = sea ? sea->WaveXZ(out.leadPos.x, out.leadPos.z) + .5f : .5f;
    out.reachable = foundRoot &&
                    std::isfinite(requiredTime) &&
                    requiredTime <= maxFlight &&
                    requiredTime <= targetRem + .08f &&
                    out.leadDist <= out.maxRange &&
                    out.dist <= out.maxRange * 1.15f &&
                    interceptErr <= 55.f &&
                    out.leadPos.y >= waterFloor;
    return out;
}
float missileCoverageRadius(missile::Type type, unsigned warhead, float blastScale, float nuclearRadius)
{
    if (warhead == 0) return nuclearRadius * blastScale;
    if (warhead == 2) return clusterAimRadius(type, blastScale);
    return conventionalMissileRadius(type, false, warhead) * blastScale;
}
float missileSafetyCoverage(missile::Type type, unsigned warhead, float blastScale, float nuclearRadius)
{
    if (warhead != 2) return missileCoverageRadius(type, warhead, blastScale, nuclearRadius) * 1.04f;
    float along = 0.f, side = 0.f;
    clusterPatternRadii(type, blastScale, along, side);
    return (std::max(along, side) + conventionalMissileRadius(type, true, warhead) * blastScale) * 1.04f +
           clusterAimRadius(type, blastScale);
}
unsigned missileVfxType(missile::Type type)
{
    if (type == missile::Type::Patriot) return 7u;
    if (type == missile::Type::Pantsir) return 2u;
    return type == missile::Type::Oreshnik ? 5u : type == missile::Type::Kalibr ? 1u : type == missile::Type::Shtorm ? 3u : 0u;
}
const char *missileLaunchSound(missile::Type type)
{
    return type == missile::Type::Oreshnik ? "phonk_missile_launch_oreshnik" : type == missile::Type::Kalibr ? "phonk_missile_launch_kalibr" :
        type == missile::Type::Shtorm ? "phonk_missile_launch_shtorm" : "phonk_missile_launch_kinzhal";
}
const char *missileImpactSound(missile::Type type)
{
    switch (type) {
    case missile::Type::Oreshnik: return "phonk_missile_impact_oreshnik";
    case missile::Type::Shtorm: return "phonk_missile_impact_shtorm";
    case missile::Type::Kalibr: return "phonk_missile_impact_kalibr";
    default: return "phonk_missile_impact_kinzhal";
    }
}
bool blastClearOfOwner(SHIP &owner, AIShip *ai, const CVECTOR &point, float seconds, float blastRadius)
{
    auto *model = owner.GetModel();
    auto *root = model ? model->GetNode(0) : nullptr;
    if (!root || !root->geo || !manual_aim::finite(point)) return false;
    GEOS::INFO info{}; root->geo->GetInfo(info);
    auto center = root->glob_mtx * CVECTOR(info.boxcenter.x, info.boxcenter.y, info.boxcenter.z);
    if (ai)
    {
        CVECTOR predicted;
        ai->GetPrediction(seconds, &predicted, nullptr);
        center += predicted - ai->GetPos();
    }
    // Conservative hull sphere encloses the root box used by nuclear damage.
    // Include the player's motion during flight instead of checking only now.
    float radiusSquared = 0.f;
    for (unsigned corner = 0; corner < 8; ++corner)
    {
        const auto offset = root->glob_mtx.Vx() * (info.boxsize.x * (corner & 1 ? .5f : -.5f)) +
            root->glob_mtx.Vy() * (info.boxsize.y * (corner & 2 ? .5f : -.5f)) +
            root->glob_mtx.Vz() * (info.boxsize.z * (corner & 4 ? .5f : -.5f));
        radiusSquared = std::max(radiusSquared, ~offset);
    }
    const float clearance = blastRadius + std::sqrt(radiusSquared);
    return manual_aim::finite(center) && (~(point - center)) > clearance * clearance;
}
bool clearTrajectory(SEA_BASE *sea, ISLAND_BASE *island, const std::vector<entid_t> &ships,
                     SHIP &owner, AIShip *ai, const NuclearMissile &missile, float blastRadius, entid_t movingTarget = 0,
                     ImpactSurface *obstruction = nullptr, unsigned steps = 48, CVECTOR *obstructionImpact = nullptr)
{
    if (obstruction) *obstruction = ImpactSurface::Other;
    if (obstructionImpact) *obstructionImpact = missile.target;
    if (!blastClearOfOwner(owner, ai, missile.target, missile.duration, blastRadius)) return false;
    // Sample the same bounded arc as live flight. The selected moving ship is
    // tested live during flight; its old pose cannot obstruct its led endpoint.
    CVECTOR before = missile.launch;
    for (unsigned n = 1; n <= steps; ++n)
    {
        const float age = missile.duration * float(n) / float(steps);
        const auto after = nuclearPosition(missile, age);
        ImpactSurface surface = ImpactSurface::Other;
        const bool emergingWater = sea && age <= std::min(2.5f, missile.duration * 0.55f) &&
            (before.y < sea->WaveXZ(before.x, before.z) + 0.35f ||
             missile.launch.y < sea->WaveXZ(missile.launch.x, missile.launch.z) + 0.35f);
        const float hit = firstSurface(sea, island, ships, before, after, movingTarget, &surface, true, nullptr, emergingWater);
        if (hit >= 0.f && hit <= 1.f)
        {
            const auto impact = before + (after - before) * hit;
            if (obstruction) *obstruction = surface;
            if (obstructionImpact) *obstructionImpact = impact;
            return (~(impact - missile.target)) <= 4.f && blastClearOfOwner(owner, ai, impact, age, blastRadius);
        }
        before = after;
    }
    return true;
}
bool planTerrainRoute(SEA_BASE *sea, ISLAND_BASE *island, const std::vector<entid_t> &ships,
                      SHIP &owner, AIShip *ai, NuclearMissile &missile, float radius, entid_t target,
                      unsigned steps = 48, bool targetLand = false)
{
    ImpactSurface obstruction;
    CVECTOR impact{};
    if (clearTrajectory(sea, island, ships, owner, ai, missile, radius, target, &obstruction, steps, &impact)) return true;
    const auto safeIslandApproach = [&](const CVECTOR &hitPt) {
        const float fullDist = std::hypot(missile.target.x - missile.launch.x, missile.target.z - missile.launch.z);
        const float hitDist = std::hypot(hitPt.x - missile.launch.x, hitPt.z - missile.launch.z);
        const float remToAim = std::sqrt(~(hitPt - missile.target));
        // Allow natural terrain/hillside impact when deliberately targeting land, as long as
        // it is safely outside own ship blast radius and not an immediate cliff right off the deck.
        return blastClearOfOwner(owner, ai, hitPt, missile.duration * .35f, radius) &&
               (remToAim <= 220.f || hitDist >= std::min(220.f, fullDist * .45f));
    };
    if (missile.type == missile::Type::Kalibr && obstruction == ImpactSurface::Land) {
        if (targetLand) {
            for (const float lift : {45.f, 110.f, 200.f}) {
                missile.terrainLift = lift;
                if (clearTrajectory(sea, island, ships, owner, ai, missile, radius, target, &obstruction, steps, &impact)) return true;
                if (obstruction != ImpactSurface::Land) break;
            }
            missile.terrainLift = 0.f;
            return obstruction == ImpactSurface::Land && safeIslandApproach(impact);
        }
        for (const float lift : {60.f, 140.f, 280.f, 520.f, 900.f}) {
            missile.terrainLift = lift;
            if (clearTrajectory(sea, island, ships, owner, ai, missile, radius, target, &obstruction, steps, &impact)) return true;
            if (obstruction != ImpactSurface::Land) break;
        }
        missile.terrainLift = 0.f;
        return false;
    }
    if (targetLand && obstruction == ImpactSurface::Land) {
        missile.terrainLift = 0.f;
        return safeIslandApproach(impact);
    }
    if (missile.type == missile::Type::Zircon && obstruction == ImpactSurface::Water) {
        for (const float lift : {8.f, 16.f, 26.f, 40.f}) {
            missile.terrainLift = lift;
            if (clearTrajectory(sea, island, ships, owner, ai, missile, radius, target, &obstruction, steps, &impact)) return true;
            if (obstruction != ImpactSurface::Water) break;
        }
        missile.terrainLift = 0.f;
        return false;
    }
    return false;
}
bool islandBlocksIntercept(ISLAND_BASE *island, const NuclearMissile &shot, float flight, const CVECTOR &aim)
{
    if (!island || flight <= 0.f || !manual_aim::finite(aim)) return false;
    const auto from = nuclearPosition(shot, shot.age);
    const auto midpoint = from + (aim - from) * .5f;
    entid_t receiver = 0;
    const float first = island->TraceWorldWeapon(from, midpoint, receiver);
    if (first >= 0.f && first <= 1.f) return true;
    const float second = island->TraceWorldWeapon(midpoint, aim, receiver);
    return second >= 0.f && second <= 1.f;
}
bool interceptBelowWater(SEA_BASE *sea, const CVECTOR &predicted)
{
    return sea && manual_aim::finite(predicted) && predicted.y < sea->WaveXZ(predicted.x, predicted.z) + 1.5f;
}
bool finalizeInterceptAim(SEA_BASE *sea, const CVECTOR &launch, CVECTOR &target, const CVECTOR &error)
{
    if (!manual_aim::finite(target) || interceptBelowWater(sea, target)) return false;
    CVECTOR noisy = target + error;
    if (!manual_aim::finite(noisy)) return false;
    if (sea) {
        const float floorY = sea->WaveXZ(noisy.x, noisy.z) + 2.0f;
        if (noisy.y < floorY) noisy.y = std::max(floorY, std::min(target.y, floorY + 2.f));
        const CVECTOR mid = (launch + noisy) * .5f;
        if (mid.y < sea->WaveXZ(mid.x, mid.z) + .5f) return false;
    }
    target = noisy;
    return true;
}
CVECTOR fortLaunchOrigin(AIFort::AI_FORT &fort, ISLAND_BASE *island, const CVECTOR &aim,
                         uint32_t serial, uint32_t owner, float lift = 18.f)
{
    const CVECTOR center = fort.GetPos();
    CVECTOR toAim = aim - center;
    toAim.y = 0.f;
    const bool hasDir = (~toAim) > 1.f;
    if (hasDir) toAim = !toAim;
    else toAim = CVECTOR(1.f, 0.f, 0.f);

    struct Candidate { CVECTOR pos, outward; float facing; };
    std::vector<Candidate> facingPool, allPool;
    const unsigned total = fort.GetAllCannonsNum();
    allPool.reserve(total);
    facingPool.reserve(total);
    for (unsigned g = 0; g < total; ++g) {
        auto *gun = fort.GetCannon(g);
        if (!gun || gun->isDamaged()) continue;
        const CVECTOR gp = gun->GetPos();
        CVECTOR out(gp.x - center.x, 0.f, gp.z - center.z);
        const float rLen = std::sqrt(~out);
        const CVECTOR outDir = rLen > .5f ? out * (1.f / rLen) : toAim;
        const float dot = outDir.x * toAim.x + outDir.z * toAim.z;
        allPool.push_back({gp, outDir, dot});
        if (!hasDir || dot >= 0.f) facingPool.push_back({gp, outDir, dot});
    }
    auto &pool = !facingPool.empty() ? facingPool : allPool;
    if (pool.empty()) return center + toAim * 6.f + CVECTOR(0.f, lift + 6.f, 0.f);

    const uint32_t start = (serial ^ (owner * 0x9e3779b9u)) % uint32_t(pool.size());
    const unsigned tries = std::min<unsigned>(unsigned(pool.size()), 4u);
    CVECTOR fallback = pool[start].pos + pool[start].outward * 6.f + CVECTOR(0.f, lift, 0.f);
    for (unsigned k = 0; k < tries; ++k) {
        const auto &cand = pool[(start + k) % pool.size()];
        const CVECTOR origin = cand.pos + cand.outward * 6.f + CVECTOR(0.f, lift, 0.f);
        if (!island) return origin;
        CVECTOR climb = aim - origin;
        climb.y = std::max(climb.y, 28.f);
        const float climbLen = std::sqrt(~climb);
        const CVECTOR end = origin + (climbLen > .1f ? climb * (70.f / climbLen) : CVECTOR(0.f, 70.f, 0.f));
        entid_t rx = 0;
        const float trace = island->TraceWorldWeapon(origin, end, rx);
        if (trace < 0.f || trace > 1.f) return origin;
        if (k == 0) fallback = origin + cand.outward * 4.f + CVECTOR(0.f, 10.f, 0.f);
    }
    return fallback;
}
bool islandRouteClear(ISLAND_BASE *island, const NuclearMissile &missile, unsigned steps = 48)
{
    if (!island) return true;
    CVECTOR prev = missile.launch;
    for (unsigned n = 1; n <= steps; ++n) {
        const float age = missile.duration * float(n) / float(steps);
        const auto next = nuclearPosition(missile, age);
        entid_t rx = 0;
        const float hit = island->TraceWorldWeapon(prev, next, rx);
        if (hit >= 0.f && hit <= 1.f) {
            const auto impact = prev + (next - prev) * hit;
            if ((~(impact - missile.target)) > 16.f * 16.f) return false;
        }
        prev = next;
    }
    return true;
}
bool automaticTarget(SEA_BASE *sea, ISLAND_BASE *island, const std::vector<entid_t> &ships,
                     SHIP &owner, AIShip *ai, const CVECTOR &launch, CVECTOR &target,
                     missile::Type type, float blastRadius, entid_t &targetShip, CVECTOR &targetOffset,
                     uint32_t shot, uint32_t ownerSeed, float range, bool cluster, bool launching)
{
    auto candidates = hostileTargets(owner.GetACharacter(), owner.GetPos(), range);
    // Weighted random order: nearer targets are more likely, but a distant
    // eligible target still has a chance. Keep the order stable until firing.
    struct RankedTarget { size_t index; float priority; };
    std::vector<RankedTarget> ranked;
    ranked.reserve(candidates.size());
    for (size_t i = 0; i < candidates.size(); ++i) {
        const float u = std::max(0.000001f, shotVariation(shot, ownerSeed, uint32_t(i) ^ 0x8dc51e39u));
        ranked.push_back({i, -std::log(u) * (std::sqrt(candidates[i].distanceSquared) + 1000.f)});
    }
    std::sort(ranked.begin(), ranked.end(), [](const auto &a, const auto &b) { return a.priority < b.priority; });
    for (const auto &entry : ranked)
    {
        auto candidate = candidates[entry.index];
        if (candidate.ship) {
            auto *ship = static_cast<SHIP *>(core.GetEntityPointer(candidate.receiver));
            if (!ship) continue;
            candidate.point = variedShipHullPoint(ship, launch, sea, shot, ownerSeed);
        } else {
            candidate.point = variedFortPoint(candidate.point, sea, shot, ownerSeed);
        }
        auto missile = missileTo(launch, candidate.point, -1, type);
        // Existing AI prediction owns ship speed/heading. Iterate because the
        // led endpoint also changes missile flight time.
        for (unsigned n = 0; n < 4 && candidate.ship; ++n)
            missile = missileTo(launch, predictedTarget(candidate, missile.duration), -1, type);
        missile.cluster = missile.split = cluster;
        missile.flightVariation.cluster = cluster;
        const CVECTOR distance(missile.target.x - owner.GetPos().x, 0.f, missile.target.z - owner.GetPos().z);
        if (!manual_aim::finite(missile.target) || (~distance) > range * range) continue;
        const auto receiver = candidate.ship ? candidate.receiver : 0;
        if (!(launching ? planTerrainRoute(sea, island, ships, owner, ai, missile, blastRadius, receiver) :
              clearTrajectory(sea, island, ships, owner, ai, missile, blastRadius, receiver))) continue;
        target = missile.target;
        targetShip = candidate.ship ? candidate.receiver : 0;
        targetOffset = candidate.ship ? candidate.point - candidate.ship->GetPos() : CVECTOR(0.f);
        return true;
    }
    return false;
}
}

namespace storm::ship::phonk
{
void StopPhonkOrdnanceAudio(OrdnanceState &state)
{
    for (auto &missile : state.missiles)
        stopMotorAudio(missile.audioMotorToken, 35);
    for (auto &interceptor : state.interceptors)
        stopMotorAudio(interceptor.audioMotorToken, 35);
    for (auto &interceptor : state.testInterceptors)
        stopMotorAudio(interceptor.audioMotorToken, 35);
}
}

bool SHIP::PreparePhonkAirFrame(const std::vector<entid_t> &ships)
{
    using namespace storm::ship::phonk;
    bool active = false;
    for (const auto id : ships) {
        auto *ship = static_cast<SHIP *>(core.GetEntityPointer(id));
        if (!ship || !ship->bMounted) continue;
        auto &state = ship->phonkOrdnance;
        state.missileFramePlans.clear();
        state.missileFramePlanByIndex.clear();
        for (auto &i : state.interceptors) i.frameConfirmedHits = 0;
        for (auto &i : state.testInterceptors) i.frameConfirmedHits = 0;
        const auto eligible = [](const auto &i) {
            return !i.finished && i.frameSeconds > 0.f && i.duration > 0.f;
        };
        active |= std::any_of(state.interceptors.begin(), state.interceptors.end(), eligible) ||
                  (!state.retireTestInterceptors && std::any_of(state.testInterceptors.begin(), state.testInterceptors.end(), eligible));
    }
    if (AIFort::pAIFort)
        for (unsigned n = 0; n < AIFort::pAIFort->GetNumForts(); ++n) {
            auto *fort = AIFort::pAIFort->GetFort(n);
            auto *state = fort ? fort->GetPhonkOrdnance() : nullptr;
            if (!state) continue;
            state->missileFramePlans.clear();
            state->missileFramePlanByIndex.clear();
            for (auto &i : state->interceptors) {
                i.frameConfirmedHits = 0;
                active |= !i.finished && i.frameSeconds > 0.f && i.duration > 0.f;
            }
        }
    if (active) {
        struct EvasionOwner {
            entid_t id;
            uint64_t generation;
            bool fort;
            OrdnanceState *state;
            ATTRIBUTES *character;
        };
        std::vector<EvasionOwner> owners;
        for (const auto id : ships) {
            auto *ship = static_cast<SHIP *>(core.GetEntityPointer(id));
            if (ship && ship->bMounted && ATTRIBUTES::IsLive(ship->GetACharacter()))
                owners.push_back({id, ship->phonkOrdnanceGeneration, false, &ship->phonkOrdnance, ship->GetACharacter()});
        }
        if (AIFort::pAIFort)
            for (unsigned n = 0; n < AIFort::pAIFort->GetNumForts(); ++n) {
                auto *fort = AIFort::pAIFort->GetFort(n);
                if (fort && fort->GetModel() && fort->GetPhonkOrdnance() && ATTRIBUTES::IsLive(fort->GetACharacter()))
                    owners.push_back({fort->GetModelEID(), fort->GetPhonkOrdnanceGeneration(), true,
                                      fort->GetPhonkOrdnance(), fort->GetACharacter()});
            }
        const auto point = [](const CVECTOR &v) { return evasion::Vec3{v.x, v.y, v.z}; };
        for (const auto &target : owners) {
            std::vector<evasion::Threat> threats;
            for (const auto &source : owners) {
                if (source.state == target.state || !Helper.isEnemy(source.character, target.character)) continue;
                const auto collect = [&](const auto &interceptors, bool test) {
                    for (const auto &i : interceptors) {
                        if (i.finished || i.frameContact || i.frameSeconds <= 0.f || i.duration <= 0.f) continue;
                        const auto start = i.patriot ? i.previousPosition : interceptorPosition(i, i.frameStartAge / i.duration);
                        const auto end = i.patriot ? i.position : interceptorPosition(i, i.age / i.duration);
                        const auto velocity = (end - start) * (1.f / i.frameSeconds);
                        if (pSea && start.y <= pSea->WaveXZ(start.x, start.z)) continue;
                        threats.push_back({{uint64_t(source.id), source.generation, i.serial, source.fort, test},
                                           point(start), point(velocity), i.blastRadius});
                    }
                };
                collect(source.state->interceptors, false);
                if (!source.state->retireTestInterceptors) collect(source.state->testInterceptors, true);
            }
            for (auto &shot : target.state->missiles) {
                const float remaining = shot.duration - shot.age;
                if (shot.type != missile::Type::Kinzhal || !airDefenseTarget(shot) || shot.continueVelocity || shot.manualFlight ||
                    remaining <= .25f || (!shot.kinzhalReplanned && missileFlightProgress(shot, shot.age) >= .92f)) {
                    shot.evasionThreats.reset();
                    continue;
                }
                if (threats.empty() && !shot.evasionThreats) continue;
                if (!shot.evasionThreats) shot.evasionThreats = std::make_shared<evasion::State>();
                const auto position = nuclearPosition(shot, shot.age);
                const auto velocity = nuclearVelocity(shot, shot.age);
                const float water = pSea ? pSea->WaveXZ(position.x, position.z) : -100000.f;
                const evasion::Input input{shot.age, point(position), point(velocity), 65.f * 9.81f,
                                           position.y - water, 3.f,
                                           (uint64_t(uint32_t(shot.owner)) << 32) | shot.shotId};
                const auto selected = evasion::select(*shot.evasionThreats, input, threats);
                if (!selected.ready || !(selected.direction.x * selected.direction.x + selected.direction.y * selected.direction.y +
                                          selected.direction.z * selected.direction.z > .5f)) continue;
                if (shot.evasionStart < 0.f) {
                    shot.evasionDuration = .35f;
                    evadeInterceptor(shot, position, pSea, nullptr);
                }
                shot.evasionStart = shot.age;
                shot.evasionDuration = .35f;
                shot.evasionOffset = CVECTOR(selected.direction.x, selected.direction.y, selected.direction.z);
            }
        }
    }
    return active;
}

void SHIP::ResolvePhonkAirFrame(const std::vector<entid_t> &ships, uint32_t deltaTime)
{
    namespace air = storm::air_intercept;
    using namespace storm::ship::phonk;
    if (!deltaTime) return;
    struct OwnerRef { entid_t id; uint64_t generation; bool fort; };
    struct MissileRef { OwnerRef owner; std::size_t plan; };
    struct DefenseRef { OwnerRef owner; std::size_t index; uint32_t serial; bool test; };
    std::vector<OwnerRef> owners;
    for (const auto id : ships) {
        auto *ship = static_cast<SHIP *>(core.GetEntityPointer(id));
        if (ship && ship->bMounted && ATTRIBUTES::IsLive(ship->GetACharacter()))
            owners.push_back({id, ship->phonkOrdnanceGeneration, false});
    }
    if (AIFort::pAIFort)
        for (unsigned n = 0; n < AIFort::pAIFort->GetNumForts(); ++n) {
            auto *fort = AIFort::pAIFort->GetFort(n);
            if (fort && fort->GetPhonkOrdnance() && ATTRIBUTES::IsLive(fort->GetACharacter()) && fort->GetModel())
                owners.push_back({fort->GetModelEID(), fort->GetPhonkOrdnanceGeneration(), true});
        }
    const auto stateOf = [&](const OwnerRef &ref) -> OrdnanceState * {
        if (ref.fort) {
            const auto owner = fortOrdnanceOwner(ref.id, ref.generation);
            return owner.fort ? owner.fort->GetPhonkOrdnance() : nullptr;
        }
        auto *ship = static_cast<SHIP *>(core.GetEntityPointer(ref.id));
        return ship && ship->bMounted && ship->phonkOrdnanceGeneration == ref.generation &&
            ATTRIBUTES::IsLive(ship->GetACharacter()) ? &ship->phonkOrdnance : nullptr;
    };
    const auto characterOf = [&](const OwnerRef &ref) -> ATTRIBUTES * {
        if (ref.fort) {
            const auto owner = fortOrdnanceOwner(ref.id, ref.generation);
            return owner.fort ? owner.fort->GetACharacter() : nullptr;
        }
        auto *ship = static_cast<SHIP *>(core.GetEntityPointer(ref.id));
        return ship && ship->bMounted && ship->phonkOrdnanceGeneration == ref.generation ? ship->GetACharacter() : nullptr;
    };
    std::vector<MissileRef> missileRefs;
    std::vector<DefenseRef> defenseRefs;
    std::vector<air::Body> missiles;
    std::vector<air::Interceptor> defenses;
    const auto point = [](const CVECTOR &p) { return air::Vec3{p.x, p.y, p.z}; };
    const double frame = double(deltaTime * .001f);
    for (std::size_t owner = 0; owner < owners.size(); ++owner) {
        const auto ref = owners[owner];
        auto *statePointer = stateOf(ref);
        if (!statePointer) continue;
        const auto generation = ref.generation;
        auto &state = *statePointer;
        for (std::size_t index = 0; index < state.missileFramePlans.size(); ++index) {
            const auto &plan = state.missileFramePlans[index];
            if (plan.generation != generation || plan.index >= state.missiles.size() || plan.segments.empty()) continue;
            const auto &shot = state.missiles[plan.index];
            if (!airDefenseTarget(shot) ||
                shot.shotId != plan.shotId || shot.submunitionVariant != plan.variant || shot.owner != plan.missileOwner) continue;
            air::Body body{uint64_t(missileRefs.size()+1), int64_t(owner), uint64_t(missileRefs.size()), 0., plan.expires, {}};
            body.physicalRadius = missile::outerRadius(shot.type);
            for (const auto &s : plan.segments)
                if (s.end > s.start) body.segments.push_back({s.start, s.end, point(s.before), point(s.after)});
            if (body.segments.empty()) continue;
            missileRefs.push_back({ref, index});
            missiles.push_back(std::move(body));
        }
        const auto append = [&](auto &interceptors, bool test) {
            for (std::size_t index = 0; index < interceptors.size(); ++index) {
                auto &i = interceptors[index];
                i.frameWaterTime = -1.f;
                i.frameWaterChecked = true;
                if (i.finished || i.frameContact || i.duration <= 0.f || i.frameSeconds <= 0.f) continue;
                const double remaining = double(std::max(0.f, i.duration-i.frameStartAge));
                const double available = std::min({frame, double(i.frameSeconds), remaining,
                    i.patriot ? double(std::max(0.f,i.age-i.frameStartAge)) : frame});
                if (!(available > 0.) || !std::isfinite(i.blastRadius) || i.blastRadius < 0.f) continue;
                const double expires = remaining <= frame && remaining <= double(i.frameSeconds) ? remaining : std::numeric_limits<double>::infinity();
                air::Body body{uint64_t(defenseRefs.size()+1), int64_t(owner), uint64_t(defenseRefs.size()), double(i.blastRadius), expires, {}};
                const unsigned steps = std::clamp(unsigned(std::ceil(frame/.05)), 1u, 32u);
                for (unsigned n = 0; n < steps; ++n) {
                    const double start = frame * n / steps, end = std::min(available, frame * (n+1) / steps);
                    if (!(end > start)) break;
                    const auto position = [&](double time) {
                        if (i.patriot) return i.previousPosition+(i.position-i.previousPosition)*float(time/available);
                        return interceptorPosition(i, float((i.frameStartAge+time)/i.duration));
                    };
                    const auto from = position(start), to = position(end);
                    const float water = pSea ? manual_aim::waterContact(from, to,
                        [&](float x, float z) { return pSea->WaveXZ(x, z); }) : 2.f;
                    if (water <= 1.f) {
                        const double hitTime = start + (end-start)*water;
                        i.frameWaterTime = float(hitTime);
                        i.frameWaterPosition = from + (to-from)*water;
                        body.expires = std::min(body.expires, hitTime);
                        if (hitTime > start) body.segments.push_back({start, hitTime, point(from), point(i.frameWaterPosition)});
                        break;
                    }
                    body.segments.push_back({start, end, point(from), point(to)});
                }
                if (body.segments.empty()) continue;
                defenseRefs.push_back({ref, index, i.serial, test});
                defenses.push_back({std::move(body), double(i.blastRadius), true, double(i.fuseDelay),
                    i.fuseAtAge >= 0.f ? double(std::max(0.f,i.fuseAtAge-i.frameStartAge)) : std::numeric_limits<double>::infinity(),
                    i.patriot ? double(std::max(0.f,i.sensorEnableAge-i.frameStartAge)) : 0.});
                defenses.back().physicalRadius = i.patriot ? .81 : .50;
            }
        };
        append(state.interceptors, false);
        if (!state.retireTestInterceptors) append(state.testInterceptors, true);
    }
    std::vector<int8_t> hostility(owners.size() * owners.size(), -1);
    const auto hostile = [&](int64_t a, int64_t b) {
        if (a < 0 || b < 0 || std::size_t(a) >= owners.size() || std::size_t(b) >= owners.size() || a == b) return false;
        auto &cached = hostility[std::size_t(a) * owners.size() + std::size_t(b)];
        if (cached >= 0) return cached != 0;
        auto *dc = characterOf(owners[std::size_t(a)]);
        auto *mc = characterOf(owners[std::size_t(b)]);
        cached = ATTRIBUTES::IsLive(dc) && ATTRIBUTES::IsLive(mc) && Helper.isEnemy(dc, mc) ? 1 : 0;
        return cached != 0;
    };
    const auto events = air::resolve(defenses, missiles, hostile);
    for (const auto &event : events) {
        const auto &contact = event.contact;
        const auto &ref = defenseRefs[contact.interceptor-1];
        auto *defenseState = stateOf(ref.owner);
        float blastRadius = 0.f;
        bool live = defenseState && (!ref.test || !defenseState->retireTestInterceptors);
        if (live) {
            auto &list = ref.test ? defenseState->testInterceptors : defenseState->interceptors;
            live = ref.index < list.size() && list[ref.index].serial == ref.serial && !list[ref.index].finished;
            if (live) {
                auto &i = list[ref.index];
                if (event.armed) {
                    i.fuseAtAge = i.frameStartAge + float(contact.time) + i.fuseDelay;
                    continue;
                }
                blastRadius = i.blastRadius;
                i.age = i.frameStartAge + float(contact.time);
                i.frameContactPosition = CVECTOR(float(contact.position.x), float(contact.position.y), float(contact.position.z));
                i.frameContact = true; i.finished = true;
            }
        }
        if (live) for (const auto id : event.splash) {
            const auto &target = missileRefs[id-1];
            auto *targetState = stateOf(target.owner);
            if (!targetState || target.plan >= targetState->missileFramePlans.size()) continue;
            auto &plan = targetState->missileFramePlans[target.plan];
            if (plan.index >= targetState->missiles.size()) continue;
            const auto &shot = targetState->missiles[plan.index];
            if (!shot.active || shot.intercepted || shot.shotId != plan.shotId || shot.submunitionVariant != plan.variant || shot.owner != plan.missileOwner || plan.scheduledTime >= 0.) continue;
            plan.scheduledTime = contact.time; plan.interceptorOwner = ref.owner.id;
            plan.interceptorGeneration = ref.owner.generation; plan.interceptorSerial = ref.serial; plan.testInterceptor = ref.test;
            plan.interceptorFort = ref.owner.fort;
            plan.interceptionPoint = CVECTOR(float(contact.position.x), float(contact.position.y), float(contact.position.z));
            plan.interceptionRadius = blastRadius;
        }
    }
}

void SHIP::ExecutePhonkAirFrame(const std::vector<entid_t> &ships, uint32_t deltaTime)
{
    const float audioSeconds = deltaTime * .001f;
    using namespace storm::ship::phonk;
    struct Task {
        double time;
        entid_t ship;
        uint64_t generation;
        std::size_t index;
        uint32_t shotId;
        int32_t owner;
        uint8_t variant;
        bool fort;
    };
    std::vector<Task> tasks;
    const double end = double(deltaTime) * .001;
    const auto addTasks = [&](OrdnanceState &state, entid_t id, uint64_t generation, bool fort) {
        std::vector<double> times(state.missiles.size(), end);
        for (const auto &p : state.missileFramePlans) {
            if (p.generation != generation || p.index >= state.missiles.size()) continue;
            const auto &shot = state.missiles[p.index];
            if (shot.shotId != p.shotId || shot.owner != p.missileOwner || shot.submunitionVariant != p.variant) continue;
            if (std::isfinite(p.expires)) times[p.index] = std::min(times[p.index], double(p.expires));
            if (p.scheduledTime >= 0.) times[p.index] = std::min(times[p.index], p.scheduledTime);
        }
        for (std::size_t i = 0; i < state.missiles.size(); ++i) {
            const auto &shot = state.missiles[i];
            if (!shot.active) continue;
            tasks.push_back({shot.intercepted ? 0. : times[i], id, generation,
                             i, shot.shotId, shot.owner, shot.submunitionVariant, fort});
        }
    };
    for (const auto id : ships) {
        auto *ship = static_cast<SHIP *>(core.GetEntityPointer(id));
        if (ship && ship->bMounted) addTasks(ship->phonkOrdnance, id, ship->phonkOrdnanceGeneration, false);
    }
    if (AIFort::pAIFort)
        for (unsigned n = 0; n < AIFort::pAIFort->GetNumForts(); ++n) {
            auto *fort = AIFort::pAIFort->GetFort(n);
            if (fort && fort->GetPhonkOrdnance()) {
                // Shared owner logic consumes the ignition/sonic audio gates.
                // A fort does not run SHIP::ExecutePhonkOrdnance.
                auto &fortAudio = *fort->GetPhonkOrdnance();
                fortAudio.ignitionSoundCooldown = std::max(0.f, fortAudio.ignitionSoundCooldown - audioSeconds);
                fortAudio.sonicSoundCooldown = std::max(0.f, fortAudio.sonicSoundCooldown - audioSeconds);
                addTasks(fortAudio, fort->GetModelEID(), fort->GetPhonkOrdnanceGeneration(), true);
            }
        }
    const auto ownerState = [&](entid_t id, uint64_t generation, bool isFort, ATTRIBUTES **character) -> OrdnanceState * {
        if (isFort) {
            auto ref = fortOrdnanceOwner(id, generation);
            if (!ref.fort) return nullptr;
            *character = ref.fort->GetACharacter();
            return ref.fort->GetPhonkOrdnance();
        }
        auto *ship = static_cast<SHIP *>(core.GetEntityPointer(id));
        if (!ship || !ship->bMounted || ship->phonkOrdnanceGeneration != generation) return nullptr;
        *character = ship->GetACharacter();
        return &ship->phonkOrdnance;
    };
    std::sort(tasks.begin(), tasks.end(), [](const Task &a, const Task &b) {
        return std::tie(a.time, a.ship, a.index) < std::tie(b.time, b.ship, b.index);
    });
    for (std::size_t first = 0; first < tasks.size();) {
        std::size_t last = first + 1;
        while (last < tasks.size() && tasks[last].time == tasks[first].time) ++last;
        // All targets in one blast are admitted together before any of their
        // effects can destroy a ship or change its hostility.
        for (std::size_t n = first; n < last; ++n) {
            const auto &task = tasks[n];
            ATTRIBUTES *mc = nullptr;
            auto *statePointer = ownerState(task.ship, task.generation, task.fort, &mc);
            if (!statePointer) continue;
            auto &state = *statePointer;
            if (task.index >= state.missileFramePlanByIndex.size()) continue;
            const auto planIndex = state.missileFramePlanByIndex[task.index];
            if (planIndex >= state.missileFramePlans.size()) continue;
            auto &plan = state.missileFramePlans[planIndex];
            if (plan.scheduledTime < 0. || plan.scheduledTime != task.time) continue;
            ATTRIBUTES *dc = nullptr;
            auto *defenseState = ownerState(plan.interceptorOwner, plan.interceptorGeneration, plan.interceptorFort, &dc);
            if (!defenseState ||
                !ATTRIBUTES::IsLive(dc) || !ATTRIBUTES::IsLive(mc) || !Helper.isEnemy(dc, mc) ||
                (plan.testInterceptor && defenseState->retireTestInterceptors)) continue;
            const auto &list = plan.testInterceptor ? defenseState->testInterceptors : defenseState->interceptors;
            plan.prevalidated = std::any_of(list.begin(), list.end(), [&](const auto &i) {
                return i.serial == plan.interceptorSerial && i.frameContact && i.finished;
            });
        }
        for (std::size_t n = first; n < last; ++n) {
            const auto &task = tasks[n];
            ATTRIBUTES *character = nullptr;
            auto *state = ownerState(task.ship, task.generation, task.fort, &character);
            if (!state || task.index >= state->missiles.size()) continue;
            const auto &shot = state->missiles[task.index];
            if (!shot.active || shot.shotId != task.shotId || shot.owner != task.owner || shot.submunitionVariant != task.variant) continue;
            auto *ship = task.fort ? nullptr : static_cast<SHIP *>(core.GetEntityPointer(task.ship));
            ExecutePhonkMissilesForOwner(ship, task.fort ? task.ship : 0, task.generation, deltaTime, false, task.index, &ships);
        }
        first = last;
    }
    for (const auto id : ships)
        if (auto *ship = static_cast<SHIP *>(core.GetEntityPointer(id)); ship && ship->bMounted)
            ship->FinishPhonkMissilesLate();
    if (AIFort::pAIFort)
        for (unsigned n = 0; n < AIFort::pAIFort->GetNumForts(); ++n) {
            auto *fort = AIFort::pAIFort->GetFort(n);
            if (auto *state = fort ? fort->GetPhonkOrdnance() : nullptr)
                std::erase_if(state->missiles, [](const auto &missile) { return !missile.active; });
        }
}

bool SHIP::ApplyPhonkBlastSplash(const storm::ship::phonk::BlastSplashParams &params,
                                 SHIP *sourceShip, entid_t sourceId, ISLAND_BASE *pIsland,
                                 const std::vector<entid_t> &receivers,
                                 const std::function<bool()> &sourceLive)
{
    using namespace storm::ship::phonk;
    if (!(params.radius > 0.f) || !(params.bombMultiplier > 0.f)) return true;
    unsigned ignited = 0;
    const size_t totalReceivers = receivers.size() + size_t(params.allowOwner && sourceShip);
    for (size_t receiverIndex = 0; receiverIndex < totalReceivers; ++receiverIndex)
    {
        const auto id = receiverIndex < receivers.size() ? receivers[receiverIndex] : sourceId;
        auto *ship = static_cast<SHIP *>(core.GetEntityPointer(id));
        auto *character = ship ? ship->GetACharacter() : nullptr;
        auto *model = ship ? ship->GetModel() : nullptr;
        auto *root = model ? model->GetNode(0) : nullptr;
        if (!ship || !ship->bMounted || !ATTRIBUTES::IsLive(character) || !root || !root->geo) continue;
        if (ship->isDead() && pSea &&
            ship->GetPos().y + std::max(3.5f, ship->State.vBoxSize.y * .45f) <
                pSea->WaveXZ(ship->GetPos().x, ship->GetPos().z) - .5f)
            continue;
        const auto characterIndex = character->GetAttributeAsDword("index", uint32_t(-1));
        auto *admitted = core.Event(params.interceptedEvent ? "SeaPhonk_InterceptNuclearWave" : "SeaPhonk_NuclearWave",
                                    "alf", character, params.owner, 0.f);
        if (!sourceLive()) return false;
        if (!admitted || admitted->GetInt() == 0) continue;
        ship = static_cast<SHIP *>(core.GetEntityPointer(id));
        character = ship ? ship->GetACharacter() : nullptr;
        model = ship ? ship->GetModel() : nullptr;
        root = model ? model->GetNode(0) : nullptr;
        CVECTOR boxCenter(0.f), boxSize(0.f);
        if (!ship || !ship->bMounted || !ATTRIBUTES::IsLive(character) ||
            character->GetAttributeAsDword("index", uint32_t(-1)) != characterIndex ||
            !root || !root->geo || !ship->RetainedHullRootBox(boxCenter, boxSize)) continue;
        const bool isDirectHit = (id == params.directHitShip);
        CVECTOR local;
        root->glob_mtx.MulToInv(params.impact, local);
        CVECTOR hitPoint = params.impact;
        CVECTOR direction(0.f);
        float distance = 0.f;
        if (!isDirectHit) {
            const CVECTOR closest(
                std::clamp(local.x, boxCenter.x - boxSize.x * .5f, boxCenter.x + boxSize.x * .5f),
                std::clamp(local.y, boxCenter.y - boxSize.y * .5f, boxCenter.y + boxSize.y * .5f),
                std::clamp(local.z, boxCenter.z - boxSize.z * .5f, boxCenter.z + boxSize.z * .5f));
            hitPoint = root->glob_mtx * closest;
            direction = hitPoint - params.impact;
            distance = std::sqrt(~direction);
            if (distance < .001f) {
                float nearest = 2.f;
                CVECTOR nearestPoint;
                for (const auto &axis : {CVECTOR(1.f, 0.f, 0.f), CVECTOR(-1.f, 0.f, 0.f),
                                         CVECTOR(0.f, 1.f, 0.f), CVECTOR(0.f, -1.f, 0.f),
                                         CVECTOR(0.f, 0.f, 1.f), CVECTOR(0.f, 0.f, -1.f)}) {
                    auto from = local, to = local + axis * params.radius;
                    const float fraction = root->geo->Trace(reinterpret_cast<GEOS::VERTEX &>(from), reinterpret_cast<GEOS::VERTEX &>(to));
                    if (fraction >= 0.f && fraction <= 1.f && fraction < nearest) {
                        nearest = fraction;
                        nearestPoint = local + axis * (params.radius * fraction);
                    }
                }
                if (nearest <= 1.f) {
                    hitPoint = root->glob_mtx * nearestPoint;
                    direction = hitPoint - params.impact;
                    distance = std::sqrt(~direction);
                } else {
                    hitPoint = params.impact;
                    distance = 0.f;
                }
            }
        }
        float jetFocus = 1.f;
        if (params.cumulative && distance > 6.f && (~params.incomingStepAxis) > .001f) {
            const float coneAlignment = direction | (!params.incomingStepAxis);
            if (coneAlignment < .72f) {
                if (distance > 8.f) continue;
                jetFocus = .12f * storm::ship::phonk::missile::blastPower(distance, 8.f);
            }
        }
        float power = isDirectHit ? 1.f : storm::ship::phonk::missile::blastPower(distance, params.radius) * jetFocus;
        if (!(power > 0.f)) continue;
        if (distance > .001f) {
            direction = !direction;
            // Only terrain/islands block blast pressure; adjacent ship hulls
            // (especially the directly struck hull) must not swallow splash to nearby ships.
            if (pIsland && firstSurface(nullptr, pIsland, {}, params.impact + direction * .05f, hitPoint, id, nullptr, true) < .99f) continue;
        } else if ((~params.incomingStepAxis) > .001f) {
            direction = !params.incomingStepAxis;
        } else {
            const CVECTOR fromCenter = hitPoint - ship->GetPos();
            direction = (~fromCenter) > .001f ? -(!fromCenter) : CVECTOR(0.f, -1.f, 0.f);
        }
        const bool wasDead = ship->isDead();
        auto *before = character->GetAttributeClass("Ship");
        const bool hadHP = before && before->GetAttribute("HP");
        const float hp = hadHP ? before->GetAttributeAsFloat("HP") : 0.f;
        auto *crewBeforeAttr = before ? before->GetAttributeClass("Crew") : nullptr;
        const float crewBefore = crewBeforeAttr ? crewBeforeAttr->GetAttributeAsFloat("Quantity") : 0.f;
        const float shipMaxHP = ship->GetAShip() ? ship->GetAShip()->GetAttributeAsFloat("HP") : hp;
        float damage = 0.f;
        float crewLossFraction = 0.f;
        if (!wasDead) {
            core.Event(params.interceptedEvent ? "SeaPhonk_InterceptConventionalDamage" : "SeaPhonk_ConventionalDamage",
                       "alffll", character, params.owner, power, params.bombMultiplier, int32_t(params.damageWarhead), params.surrenderEpoch);
            if (!sourceLive()) return false;
            ship = static_cast<SHIP *>(core.GetEntityPointer(id));
            if (!ship || ship->GetACharacter() != character || !ATTRIBUTES::IsLive(character)) continue;
            auto *after = character->GetAttributeClass("Ship");
            const bool hasHP = after && after->GetAttribute("HP");
            damage = storm_hull_damage::admittedDamage(hadHP, hp, hasHP,
                hasHP ? after->GetAttributeAsFloat("HP") : 0.f);
            auto *crewAfterAttr = after ? after->GetAttributeClass("Crew") : nullptr;
            const float crewAfter = crewAfterAttr ? crewAfterAttr->GetAttributeAsFloat("Quantity") : crewBefore;
            if (crewBefore > 0.f) crewLossFraction = std::clamp((crewBefore - crewAfter) / crewBefore, 0.f, 1.f);
        } else {
            crewLossFraction = std::clamp(power * .45f, .1f, .85f);
        }
        const float blastWork = params.bombMultiplier * power * 19.5f *
            (params.cumulative ? 1.30f : params.thermobaric ? 1.05f : params.damageWarhead == 4u ? .85f : 1.f);
        if (damage > 0.f || (wasDead && blastWork > 0.f)) {
            if (auto sailors = core.GetEntityId("sailors")) {
                const float crewRadius = std::clamp(params.radius * .65f, 6.f, 26.f);
                const float crewLethal = std::clamp(crewRadius * .42f, 2.5f, 12.f);
                const float crewImpulse = std::clamp(14.f + power * 24.f, 14.f, 40.f);
                core.Send_Message(sailors, "lafffffff", MSG_PEOPLES_ON_SHIP_HULLHIT, character,
                    hitPoint.x, hitPoint.y, hitPoint.z, crewRadius, crewLethal, crewImpulse,
                    std::max(crewLossFraction, .15f * power));
            }
            const bool throughPunch = params.kinetic || (params.cumulative && jetFocus > .5f);
            const CVECTOR boreDir = (params.kinetic || params.cumulative) && (~params.incomingStepAxis) > .001f ? !params.incomingStepAxis : direction;
            const CVECTOR outwardNormal = isDirectHit ? -boreDir : -direction;
            const float craterEnergy = damage > 0.f ? 0.f : blastWork * 1.6e4f;
            ship->ApplyHullProjectileImpact(hitPoint, outwardNormal, boreDir, damage,
                params.owner, throughPunch ? HullProjectileProfile::CumulativeJet : HullProjectileProfile::Bomb,
                craterEnergy);
            ship->ApplyBlastMastDamage(params.impact, params.radius, power * std::clamp(params.bombMultiplier / 36.f, .35f, 1.8f));
            auto *attackerAttr = sourceShip && ATTRIBUTES::IsLive(sourceShip->GetACharacter())
                ? sourceShip->GetACharacter() : nullptr;
            bool cleaved = false;
            const float effectiveDamage = wasDead ? blastWork : damage;
            if (!params.cumulative && shipMaxHP > 0.f) {
                const float shipCurHP = wasDead ? 0.f : (hadHP ? std::max(0.f, hp) : 0.f);
                const auto decision = storm::ship::evaluateHullCleavage(effectiveDamage, shipMaxHP, shipCurHP, wasDead);
                if (decision.shouldCleave) {
                    CVECTOR horizDir(direction.x, 0.f, direction.z);
                    if (~horizDir > 1.e-4f) horizDir = !horizDir;
                    else horizDir = CVECTOR(1.f, 0.f, 0.f);
                    const CVECTOR cleavePush = horizDir * std::clamp(1.5f + decision.strength * 3.8f, 1.5f, 5.5f) +
                                               CVECTOR(0.f, .25f + decision.strength * .75f, 0.f);
                    cleaved = ship->ApplyBlastHullCleavage(params.impact, decision.strength, params.owner, attackerAttr,
                                                           &cleavePush, decision.multiSplit);
                }
            }
            if (!cleaved) {
                const float blastRatio = shipMaxHP > 0.f ? (effectiveDamage / std::max(400.f, shipMaxHP)) : .25f;
                ship->AccumulateHullZoneStress(hitPoint, effectiveDamage, wasDead ? craterEnergy : 0.f,
                                               params.owner, attackerAttr, true,
                                               std::clamp(blastRatio * .55f, .05f, .45f));
            }
            if (params.thermobaric) {
                const float shove = std::clamp(power * (params.oreshnikShove ? 16.f : 9.f), 2.f, 20.f);
                CVECTOR pushDir = ship->GetPos() - params.impact;
                pushDir.y = 0.f;
                if ((~pushDir) > .01f) pushDir = !pushDir;
                else pushDir = direction;
                ship->ApplyHullContactMotion(CVECTOR(KNOTS2METERS(pushDir.x * shove), 0.f, KNOTS2METERS(pushDir.z * shove)),
                                             0.f, ship->GetPos(), 0.f, 0);
            }
        }
        if (!sourceLive()) return false;
        ship = static_cast<SHIP *>(core.GetEntityPointer(id));
        const bool deckAwash = wasDead && ship && pSea &&
            ship->GetPos().y + std::max(3.5f, ship->State.vBoxSize.y * .45f) <
                pSea->WaveXZ(ship->GetPos().x, ship->GetPos().z) + .5f;
        if (params.allowIgnite && !deckAwash && (damage > 0.f || (wasDead && blastWork > 0.f)) && ship && ship->bMounted &&
            ship->GetACharacter() == character && ATTRIBUTES::IsLive(character) &&
            ignited < (params.damageWarhead == 4u ? 3u : 2u)) {
            const float fireStrength = (params.damageWarhead == 4u ? std::min(1.6f, 1.45f * power) :
                                        (params.isCluster && !params.unsplitClusterHE ? .65f : .9f) * power);
            ship->IgnitePhonkNuclearFire(params.impact, fireStrength, params.owner, receivers);
            ++ignited;
        }
    }
    return true;
}

void SHIP::ExecutePhonkMissilesLate(uint32_t deltaTime, bool planning, std::size_t only)
{
    ExecutePhonkMissilesForOwner(this, 0, phonkOrdnanceGeneration, deltaTime, planning, only);
}

void SHIP::ExecutePhonkMissilesForOwner(SHIP *sourceShip, entid_t fortModel, uint64_t generation,
                                        uint32_t deltaTime, bool planning, std::size_t only,
                                        const std::vector<entid_t> *cachedShips)
{
    using namespace storm::ship::phonk;
    auto fortOwner = sourceShip ? FortOrdnanceOwner{} : fortOrdnanceOwner(fortModel, generation);
    auto *fort = fortOwner.fort;
    auto *statePointer = sourceShip ? &sourceShip->phonkOrdnance : fort ? fort->GetPhonkOrdnance() : nullptr;
    auto *sourceCharacter = sourceShip ? sourceShip->GetACharacter() : fort ? fort->GetACharacter() : nullptr;
    if (!statePointer || !ATTRIBUTES::IsLive(sourceCharacter) || !pSea || !pRS ||
        (sourceShip && (!sourceShip->bMounted || sourceShip->phonkOrdnanceGeneration != generation))) return;
    auto &state = *statePointer;
    if (planning) state.missileFramePlans.clear();
    if (!deltaTime) return;
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
    if (!planning && sourceShip && sourceCharacter->GetAttributeAsDword("MainCharacter", 0) &&
        pSea->AttributesPointer) {
        if (auto *phonkAttr = pSea->AttributesPointer->GetAttributeClass("Phonk")) {
            float stressRem = phonkAttr->GetAttributeAsFloat("PerfStress", 0.f);
            if (stressRem > 0.f) {
                const float dt = deltaTime * .001f;
                stressRem = std::max(0.f, stressRem - dt);
                phonkAttr->SetAttributeUseFloat("PerfStress", stressRem);
                static float stressPulse = 0.f;
                static uint32_t stressStep = 0;
                stressPulse -= dt;
                if (stressPulse <= 0.f) {
                    stressPulse = .30f;
                    ++stressStep;
                    const CVECTOR origin = sourceShip->GetPos();
                    const float yaw = sourceShip->GetAng().y;
                    for (int k = 0; k < 4; ++k) {
                        const float ang = yaw + (float(k) - 1.5f) * .28f + float(stressStep % 5u) * .09f;
                        const float dist = 160.f + 55.f * float((stressStep + k) % 4u);
                        const bool air = (k == 1);
                        const CVECTOR pt(origin.x + std::sin(ang) * dist,
                                         air ? 38.f + float(k) * 12.f : pSea->WaveXZ(origin.x + std::sin(ang) * dist, origin.z + std::cos(ang) * dist),
                                         origin.z + std::cos(ang) * dist);
                        const CVECTOR dir(0.f, air ? -0.4f : -1.f, 0.f);
                        const unsigned warhead = (k == 0) ? 6u : (k == 2) ? 2u : (k == 3) ? 4u : 1u;
                        StormMetalClusterImpact(pRS->GetNativeDevice(), &pt.x, &dir.x, air ? 4u : 2u, air ? 16.f : 26.f, warhead);
                        const CVECTOR tail = pt - dir * 18.f;
                        StormMetalMissileVfxSegment(pRS->GetNativeDevice(), &tail.x, &pt.x, .03f, (k & 1) ? 7 : 6);
                    }
                    if ((stressStep % 3u) == 1u) {
                        const float ang = yaw + ((stressStep & 1u) ? .25f : -.25f);
                        const float dist = 260.f + float((stressStep % 3u) * 60.f);
                        const float nx = origin.x + std::sin(ang) * dist;
                        const float nz = origin.z + std::cos(ang) * dist;
                        const float ny = pSea->WaveXZ(nx, nz);
                        state.blasts.emplace_back();
                        auto &b = state.blasts.back();
                        b.center = CVECTOR(nx, ny, nz);
                        b.active = true;
                        b.seed = float(++state.blastSerial % 4096u);
                        b.smokeSurface = BlastSmokeSurface::Water;
                        b.stemFloor = 0.f;
                        b.yield = nuclearYieldForTier(1);
                        pSea->StartNuclearWave(nx, nz, 0, true, 1.f);
                    }
                }
            }
        }
    }
#endif
    if (state.missiles.empty()) return;
    const auto sourceId = sourceShip ? sourceShip->GetId() : fortModel;
    const auto simulationSeaId = core.GetEntityId("sea");
    auto *const simulationSea = pSea;
    const auto seaLive = [&] {
        return pSea == simulationSea && core.GetEntityPointer(simulationSeaId) == simulationSea &&
               core.GetEntityId("sea") == simulationSeaId;
    };
    const auto sourceLive = [&] {
        if (!seaLive()) return false;
        if (sourceShip) return core.GetEntityPointer(sourceId) == sourceShip &&
            sourceShip->bMounted && sourceShip->phonkOrdnanceGeneration == generation &&
            sourceShip->GetACharacter() == sourceCharacter && ATTRIBUTES::IsLive(sourceCharacter);
        const auto current = fortOrdnanceOwner(fortModel, generation);
        return current.fort == fort && current.fort->GetPhonkOrdnance() == statePointer &&
            current.fort->GetACharacter() == sourceCharacter;
    };
    const float seconds = deltaTime * .001f;
    std::vector<entid_t> scannedShips;
    if (!cachedShips) scannedShips = core.GetEntityIds("ship");
    const auto &shipPool = cachedShips ? *cachedShips : scannedShips;
    std::vector<entid_t> receivers;
    receivers.reserve(shipPool.size());
    for (const auto id : shipPool) {
        auto *ship = static_cast<SHIP *>(core.GetEntityPointer(id));
        if (ship && ship != sourceShip && ship->bMounted && ship->GetModel())
            receivers.push_back(id);
    }
    // Physical hull collision includes the launching ship itself (gated by selfIgnore during the first 0.35s).
    std::vector<entid_t> collisionShips = receivers;
    if (sourceShip) collisionShips.push_back(sourceId);
    std::vector<NuclearMissile> separated;
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
    std::unordered_set<uint32_t> payloadExpiryCues;
#endif
    CVECTOR listener, listenerAngles; float listenerPerspective = 0.f;
    if (!state.missiles.empty() && !storm::sea_observer_listener::read(listener, listenerAngles, core.GetScenePauseRevision()))
        pRS->GetCamera(listener, listenerAngles, listenerPerspective);
    auto *cameraPhonk = sourceShip && sourceShip->PhonkActive() ? simulationSea->AttributesPointer->GetAttributeClass("Phonk") : nullptr;
    auto *steeringView = cameraPhonk ? cameraPhonk->GetAttributeClass("MissileView") : nullptr;
    auto *cameraControl = steeringView ? steeringView->GetAttributeClass("Control") : nullptr;
    const float playerFiringRange = cameraPhonk ? missileRange(cameraPhonk->GetAttributeAsFloat("MissileRange", nuclearRange)) : nuclearRange;
    const uint32_t playerPerTargetLimit = cameraPhonk ? std::clamp(cameraPhonk->GetAttributeAsDword("AirDefensePerTarget", 3), 1u, 8u) : 3u;
    auto plannedMissiles = planning ? state.missiles : std::vector<NuclearMissile>{};
    auto &missiles = planning ? plannedMissiles : state.missiles;
    const auto &planByMissile = state.missileFramePlanByIndex;
    const bool single = !planning && only != static_cast<std::size_t>(-1);
    const std::size_t first = single ? std::min(only, missiles.size()) : 0;
    const std::size_t last = single ? std::min(first + 1, missiles.size()) : missiles.size();
    for (std::size_t missileIndex = first; missileIndex < last; ++missileIndex)
    {
        auto &missile = missiles[missileIndex];
        if (!missile.active) continue;
        OrdnanceState::MissileFramePlan scheduled;
        if (!planning && missileIndex < planByMissile.size() && planByMissile[missileIndex] < state.missileFramePlans.size()) {
            const auto &p = state.missileFramePlans[planByMissile[missileIndex]];
            scheduled.index = p.index; scheduled.generation = p.generation; scheduled.shotId = p.shotId;
            scheduled.expires = p.expires; scheduled.scheduledTime = p.scheduledTime;
            scheduled.interceptorOwner = p.interceptorOwner; scheduled.interceptorGeneration = p.interceptorGeneration;
            scheduled.interceptorSerial = p.interceptorSerial; scheduled.testInterceptor = p.testInterceptor;
            scheduled.interceptorFort = p.interceptorFort;
            scheduled.prevalidated = p.prevalidated; scheduled.interceptionPoint = p.interceptionPoint;
            scheduled.interceptionRadius = p.interceptionRadius;
            scheduled.variant = p.variant; scheduled.missileOwner = p.missileOwner;
        }
        if (planning && missile.intercepted) continue;
        OrdnanceState::MissileFramePlan *framePlan = nullptr;
        if (planning) {
            state.missileFramePlans.push_back({missileIndex, generation, missile.shotId, std::numeric_limits<float>::infinity(), {}});
            framePlan = &state.missileFramePlans.back();
            framePlan->variant = missile.submunitionVariant;
            framePlan->missileOwner = missile.owner;
        }
    intercepted_missile:
        if (missile.intercepted && !missile.interceptionFragment && !isClusterSubmunition(missile)) {
            const auto velocity = missile.interceptedVelocity;
            const float speed = std::sqrt(~velocity);
            if (std::isfinite(speed) && speed > 5.f) {
                const auto forward = velocity * (1.f / speed);
                auto side = forward ^ CVECTOR(0.f, 1.f, 0.f);
                if ((~side) < .001f) side = forward ^ CVECTOR(1.f, 0.f, 0.f);
                side = !side;
                const auto up = !(forward ^ side);
                const uint32_t owner = uint32_t(missile.owner);
                const auto spec = missileMassSpec(missile.type);
                const float rodBaseMass = missile.warhead == PHONK_WARHEAD_KINETIC
                    ? (spec.shellKg * .35f + spec.warheadKg * missileWarheadMassScale(missile.warhead, missile.warheadBalance))
                    : (spec.shellKg * .65f);
                const float massNorm = std::clamp(rodBaseMass / 500.f, .35f, 8.f);
                const float deflectStrength = std::clamp(.18f / std::sqrt(massNorm), .04f, .38f);
                const float speedRetention = std::clamp(.86f - .10f / std::sqrt(massNorm), .68f, .92f);
                // Oreshnik's heavy warhead usually shatters into 2-3 larger chunks; smaller missiles leave 1-2 smaller chunks.
                const bool isOreshnik = missile.type == missile::Type::Oreshnik;
                const float rSplit = shotVariation(missile.shotId, owner, 0x7249e15bu);
                const float rCount = shotVariation(missile.shotId, owner, 0x51a3c91du);
                const unsigned count = speed < 260.f ? 1u : (isOreshnik
                    ? (rSplit < .20f ? 1u : (rCount < .55f ? 2u : 3u))
                    : (rSplit < .62f ? 1u : (rCount < .82f ? 2u : 3u)));
                const bool splitChunks = count > 1u;
                const float baseMassShare = missile.warhead == PHONK_WARHEAD_KINETIC ? .85f : .42f;
                const float perChunkMass = baseMassShare / float(count);
                for (unsigned index = 0; index < count; ++index) {
                    const uint32_t fragmentSeed = owner ^ ((index + 1u) * 0x9e3779b9u);
                    const float angle = 6.2831853f * shotVariation(missile.shotId, fragmentSeed, 0xb822a7d3u);
                    const float chunkSpread = splitChunks ? (.08f + .10f * shotVariation(missile.shotId, fragmentSeed, 0x7d94cf21u)) : 0.f;
                    const float lateral = deflectStrength * (.75f + .50f * shotVariation(missile.shotId, fragmentSeed, 0xa2310e19u)) + chunkSpread;
                    auto child = missileTo(missile.target, missile.target + forward * speed, missile.owner, missile.type);
                    child.submunitionVariant = uint8_t(index);
                    child.initialVelocity = (forward * speedRetention +
                        (side * std::cos(angle) + up * std::sin(angle)) * lateral) * speed;
                    child.duration = 24.f;
                    child.coasting = true;
                    child.continueVelocity = true;
                    child.stageSeparated = true;
                    child.stage2Ignited = true;
                    child.interceptionFragment = true;
                    // Tumbling unguided rod/casing experiences ~2.4x higher air drag.
                    child.customAirDrag = interceptionFragmentAirDrag * (splitChunks ? 2.8f : 2.2f);
                    child.cluster = false;
                    child.split = false;
                    child.shotId = missile.shotId;
                    child.surrenderEpoch = missile.surrenderEpoch;
                    child.warhead = PHONK_WARHEAD_KINETIC;
                    child.warheadBalance = missile.warheadBalance;
                    child.fragmentMassScale = perChunkMass;
                    child.damageScale = missile.damageScale;
                    child.blastScale = .25f;
                    child.flightVariation = missile.flightVariation;
                    child.flightElapsed = std::max(.35f, missile.flightElapsed);
                    child.submunitionVariant = uint8_t(index);
                    separated.push_back(child);
                }
            }
            if (missile.warhead == PHONK_WARHEAD_KINETIC) {
                missile.active = false;
                continue;
            }
        }
        const unsigned steps = std::clamp(unsigned(std::ceil(seconds / .05f)), 1u, 32u);
        for (unsigned n = 0; n < steps && missile.active; ++n)
        {
            const auto before = missile.intercepted ? missile.target : nuclearPosition(missile, missile.age);
            const auto velBeforeSubstep = missile.intercepted ? missile.interceptedVelocity : nuclearVelocity(missile, missile.age);
            const float hydroScale = (!planning && missile.launchedUnderwater && !missile.underwaterBreached &&
                !missile.waterPlunging && pSea && before.y < pSea->WaveXZ(before.x, before.z)) ? .55f : 1.f;
            const float substepDt = (seconds / float(steps)) * hydroScale;
            const bool steer = !missile.interceptionFragment && (!missile.continueVelocity || missile.coasting) && !missile.intercepted && missile.shotId == state.cameraShot &&
                ATTRIBUTES::IsLive(cameraControl) && cameraControl->GetAttributeAsDword("active", 0) && cameraControl->GetAttributeAsDword("manual", 0) &&
                cameraControl->GetAttributeAsDword("sequence", 0) == missile.shotId;
            const bool aimHeld = steer && cameraControl->GetAttributeAsDword("aimHeld", 0) != 0;
            if (steer && isPayloadCarrier(missile)) missile.manualCluster = true;
            const CVECTOR aim = aimHeld ? CVECTOR(cameraControl->GetAttributeAsFloat("aimX", 0.f), cameraControl->GetAttributeAsFloat("aimY", 0.f),
                cameraControl->GetAttributeAsFloat("aimZ", 0.f)) : CVECTOR(0.f);
            if (missile.coasting && (steer || missile.playerManualFlight)) {
                const float remaining = std::max(.001f, missile.duration - missile.age);
                const float steerDt = std::min(substepDt, remaining);
                const auto initialVelocity = nuclearVelocity(missile, missile.age);
                const float speed = std::sqrt(~initialVelocity);
                if (std::isfinite(speed) && speed > .001f) {
                    const float yawInput = steer ? cameraControl->GetAttributeAsFloat("yaw", 0.f) : 0.f;
                    const float pitchInput = steer ? cameraControl->GetAttributeAsFloat("pitch", 0.f) : 0.f;
                    // Unpowered fins keep gentle trim authority and smooth angular momentum decay on release.
                    const uint8_t totalDamage = std::min<uint8_t>(3u, missile.damageHits + missile.waterDentHits);
                    const float damagePenalty = totalDamage > 0 ? 1.f / (1.f + .26f * float(totalDamage)) : 1.f;
                    const float finAuthority = std::clamp(speed / 450.f, .18f, .42f) * damagePenalty;
                    const float damageYawNoise = totalDamage > 0
                        ? .045f * float(totalDamage) * std::sin(missile.flightElapsed * 5.7f + float(missile.shotId % 19u))
                        : 0.f;
                    CVECTOR steered = steerManualMissileInertial(
                        missile.type, initialVelocity, speed, aimHeld, aim, yawInput + damageYawNoise, pitchInput,
                        missile.manualYawVel, missile.manualPitchVel, steerDt, finAuthority);
                    if (steered.y > initialVelocity.y)
                        steered.y = initialVelocity.y + (steered.y - initialVelocity.y) * .52f;
                    const float turnFrac = std::sqrt(std::max(0.f, ~(steered - initialVelocity))) / std::max(1.f, speed);
                    const float speedLoss = std::clamp(1.f - turnFrac * .35f - float(totalDamage) * .02f * steerDt, .90f, 1.f);
                    missile.initialVelocity = steered * speedLoss;
                    missile.playerManualFlight = true;
                    missile.launch = before;
                    missile.duration = remaining;
                    missile.age = 0.f;
                    missile.target = before + missile.initialVelocity * remaining +
                        CVECTOR(0.f, -0.5f * coastGravity(missile) * remaining * remaining, 0.f);
                }
            }
            if (!missile.coasting && !missile.intercepted && (steer || missile.playerManualFlight)) {
                const float remaining = std::max(.001f, missile.duration - missile.age);
                const float steerDt = std::min(substepDt, remaining);
                const auto initialVelocity = nuclearVelocity(missile, missile.age);
                float speed = std::sqrt(~initialVelocity);
                if (std::isfinite(speed) && speed > .001f) {
                    const float yawInput = steer ? cameraControl->GetAttributeAsFloat("yaw", 0.f) : 0.f;
                    const float pitchInput = steer ? cameraControl->GetAttributeAsFloat("pitch", 0.f) : 0.f;
                    if (!missile.manualFlight && missile.type == missile::Type::Kalibr) {
                        // Manual steering rebases missile.age every step; keep
                        // the launch clock and automatic profile scale separately.
                        missile.kalibrManualAge = missile.age;
                        missile.kalibrManualAccelerationScale = 1.f;
                    }
                    if (missile.manualFlight) {
                        if (missile.type == missile::Type::Kalibr) {
                            const float launchEnd = missile::kalibrLaunchDuration(missile.flightVariation);
                            const float flightAge = std::max(0.f, missile.kalibrManualAge);
                            const float acceleration = flightAge < launchEnd ?
                                missile::kalibrStarterAcceleration * missile::kalibrStarterThrottle(flightAge, missile.flightVariation) :
                                missile::kalibrPoweredAcceleration(flightAge - launchEnd, missile.flightVariation) * missile.kalibrManualAccelerationScale;
                            const float cap = missile::variedCruise(missile.type, missile.flightVariation);
                            // Do not abruptly slow a missile already above the cap.
                            speed += std::min(std::max(0.f, cap - speed), acceleration * steerDt);
                        } else {
                            const float cruise = missile::variedCruise(missile.type, missile.flightVariation);
                            const float elapsed = std::max(0.f, missile.flightElapsed);
                            const float vNow = missile::manualProfileSpeed(missile.type, elapsed, missile.flightVariation);
                            const float vNext = missile::manualProfileSpeed(missile.type, elapsed + steerDt, missile.flightVariation);
                            const float dSpeed = std::max(0.f, vNext - vNow);
                            const float cap = std::max(cruise, vNext);
                            if (missile.type == missile::Type::Oreshnik && missile.stageSeparated && missile.stageSeparatedAt >= 0.f) {
                                const float sinceSep = std::max(0.f, elapsed - missile.stageSeparatedAt);
                                const float throttle = missile::oreshnikStage2Throttle(sinceSep);
                                if (throttle <= 0.f) {
                                    // Cold-staging interstage coast: brief aerodynamic micro-dip before Stage 2 lights.
                                    speed *= std::exp(-.18f * steerDt);
                                } else {
                                    const float stage2Gain = std::max(dSpeed,
                                        cruise * (1.f - missile::variedInitial(missile.type, missile.flightVariation)) /
                                        missile::variedRamp(missile.type, missile.flightVariation) * steerDt);
                                    speed += std::min(std::max(0.f, cap - speed), stage2Gain * throttle);
                                }
                            } else {
                                speed += std::min(std::max(0.f, cap - speed), dSpeed);
                            }
                        }
                    }
                    missile.manualVelocity = steerManualMissileInertial(
                        missile.type, initialVelocity, speed, aimHeld, aim, yawInput, pitchInput,
                        missile.manualYawVel, missile.manualPitchVel, steerDt);
                    missile.manualFlight = true;
                    missile.playerManualFlight = true;
                    missile.hasGuidanceClock = false;
                    missile.seeker = false;
                    missile.guidedShip = 0;
                    missile.guidedAirShotId = 0;
                    missile.guidanceVelocity = CVECTOR(0.f);
                    missile.evasionStart = -1.f;
                    missile.launch = before;
                    missile.age = 0.f;
                    missile.duration = remaining;
                    missile.target = before + missile.manualVelocity * remaining +
                        CVECTOR(0.f, -0.5f * manualGravityDroop(missile.type) * remaining * remaining, 0.f);
                }
            }
            const CVECTOR prevTarget = missile.target;
            if (missile.type == missile::Type::Patriot && !steer &&
                !missile.continueVelocity && !missile.intercepted) {
                const float stepDt = seconds / float(steps);
                const NuclearMissile *lockedAir = nullptr;
                const auto findLocked = [&](const std::vector<NuclearMissile> &list) {
                    for (const auto &tm : list) {
                        if (&tm == &missile || !tm.active || tm.intercepted || tm.interceptionFragment || isBallisticSubmunition(tm)) continue;
                        if (tm.shotId == missile.guidedAirShotId && tm.owner == missile.guidedAirOwner) {
                            lockedAir = &tm;
                            return;
                        }
                    }
                };
                const bool hadGuidedAir = missile.guidedAirShotId != 0;
                if (hadGuidedAir) {
                    for (const auto sid : core.GetEntityIds("ship")) {
                        auto *ship = static_cast<SHIP *>(core.GetEntityPointer(sid));
                        if (ship && ship->bMounted) { findLocked(ship->phonkOrdnance.missiles); if (lockedAir) break; }
                    }
                    if (!lockedAir && AIFort::pAIFort) {
                        for (unsigned fn = 0; fn < AIFort::pAIFort->GetNumForts(); ++fn) {
                            auto *fort = AIFort::pAIFort->GetFort(fn);
                            if (auto *fstate = fort ? fort->GetPhonkOrdnance() : nullptr) { findLocked(fstate->missiles); if (lockedAir) break; }
                        }
                    }
                    if (!lockedAir) {
                        missile.guidedAirShotId = 0;
                        missile.guidedAirOwner = -1;
                        missile.hasSeekerLead = false;
                        missile.airMissCoastTimer = std::max(0.f, missile.airMissCoastTimer);
                    }
                }
                const CVECTOR baseAim = missile.target - before;
                CVECTOR vel = (~missile.manualVelocity) > 1.f
                    ? missile.manualVelocity
                    : (missile.age < .04f && (~baseAim) > 1.f
                        ? (!baseAim) * (missile::variedCruise(missile.type, missile.flightVariation) * missile::variedInitial(missile.type, missile.flightVariation))
                        : nuclearVelocity(missile, missile.age));
                if (lockedAir) {
                    const CVECTOR tPos = nuclearPosition(*lockedAir, lockedAir->age);
                    const CVECTOR tVel = nuclearVelocity(*lockedAir, lockedAir->age);
                    const CVECTOR relTrue = tPos - before;
                    const float trueDist = std::sqrt(~relTrue);
                    if (std::isfinite(trueDist)) {
                        missile.airMinRange = std::min(missile.airMinRange, trueDist);
                        const float rangeRateDot = (tVel - vel) | relTrue;
                        const bool passedCpa = missile.guidanceCurveAge >= .45f && missile.airMinRange < 260.f &&
                                               trueDist > missile.airMinRange + 35.f && rangeRateDot > 0.f;
                        const bool passedBehind = missile.guidanceCurveAge >= 1.25f && rangeRateDot > 0.f && (relTrue | vel) < 0.f;
                        if (passedCpa || passedBehind) {
                            missile.missedAirShotId = lockedAir->shotId;
                            missile.missedAirOwner = lockedAir->owner;
                            missile.guidedAirShotId = 0;
                            missile.guidedAirOwner = -1;
                            missile.hasSeekerLead = false;
                            missile.airMissCoastTimer = 0.f;
                            lockedAir = nullptr;
                        }
                    }
                }
                if (!lockedAir && (~vel) > 1.f) {
                    const CVECTOR fwd = !vel;
                    const bool retargeting = missile.airMissCoastTimer >= 0.f || missile.missedAirShotId != 0 || hadGuidedAir;
                    const float maxPatriotLife = missile.airFuelDuration > 0.f ? missile.airFuelDuration : 9.0f;
                    const float fuelRemaining = std::max(0.f, maxPatriotLife - missile.guidanceCurveAge);
                    const float cruise = missile::variedCruise(missile.type, missile.flightVariation) *
                        (.90f + .20f * shotVariation(missile.shotId, uint32_t(missile.owner), 0x4b12d93au));
                    const float maxSearchDist = retargeting
                        ? std::min({playerFiringRange, 4200.f, std::max(500.f, fuelRemaining * cruise * .90f)})
                        : std::min(playerFiringRange, 3500.f);
                    const float minCos = retargeting ? .45f : .92f;
                    float bestScore = std::numeric_limits<float>::infinity();
                    const auto countAssigned = [&](uint32_t targetShotId, int32_t targetOwner) {
                        uint32_t n = 0;
                        for (const auto &other : missiles) {
                            if (&other != &missile && other.active && !other.intercepted && !other.coasting &&
                                other.type == missile::Type::Patriot && other.airMissCoastTimer < 0.f &&
                                other.guidedAirShotId == targetShotId && other.guidedAirOwner == targetOwner)
                                ++n;
                        }
                        return n;
                    };
                    const auto acquireAir = [&](const std::vector<NuclearMissile> &list) {
                        for (const auto &tm : list) {
                            // Passive forward seeker only auto-acquires enemy targets; own strike
                            // missiles are engaged only when explicitly locked by the player at launch.
                            if (!airDefenseTargetEligible(tm, missile.owner, &missile, false, false)) continue;
                            if (tm.shotId == missile.missedAirShotId && tm.owner == missile.missedAirOwner) continue;
                            const CVECTOR tPos = nuclearPosition(tm, tm.age);
                            const CVECTOR rel = tPos - before;
                            const float dist = std::sqrt(~rel);
                            if (!std::isfinite(dist) || dist < 15.f || dist > maxSearchDist) continue;
                            const float cosA = (rel | fwd) / dist;
                            if (cosA < minCos) continue;
                            if (countAssigned(tm.shotId, tm.owner) >= playerPerTargetLimit) continue;
                            if (retargeting) {
                                const auto tVel = nuclearVelocity(tm, tm.age);
                                const float closingRate = cruise - ((tVel | rel) / dist);
                                if (closingRate <= 80.f || (dist / closingRate) > fuelRemaining * .95f) continue;
                            }
                            const float score = dist * (1.25f - .25f * cosA);
                            if (score < bestScore) {
                                bestScore = score;
                                lockedAir = &tm;
                            }
                        }
                    };
                    if (!retargeting || fuelRemaining > .45f) {
                        for (const auto sid : core.GetEntityIds("ship")) {
                            auto *ship = static_cast<SHIP *>(core.GetEntityPointer(sid));
                            if (ship && ship->bMounted) acquireAir(ship->phonkOrdnance.missiles);
                        }
                        if (AIFort::pAIFort) {
                            for (unsigned fn = 0; fn < AIFort::pAIFort->GetNumForts(); ++fn) {
                                auto *fort = AIFort::pAIFort->GetFort(fn);
                                if (auto *fstate = fort ? fort->GetPhonkOrdnance() : nullptr) acquireAir(fstate->missiles);
                            }
                        }
                    }
                    if (lockedAir) {
                        missile.guidedAirShotId = lockedAir->shotId;
                        missile.guidedAirOwner = lockedAir->owner;
                        missile.airMinRange = std::numeric_limits<float>::infinity();
                        missile.airMissCoastTimer = -1.f;
                        missile.hasSeekerLead = false;
                        missile.virtualSkyTarget = false;
                        missile.airInterceptLock = true;
                    }
                }
                // Only switch into proportional air-intercept flight when a target is actually locked
                // (or already in guided air flight); unguided sky shots stay on their exact launch->target line.
                if (lockedAir || missile.manualFlight) {
                    const float maxPatriotLife = missile.airFuelDuration > 0.f ? missile.airFuelDuration : 9.0f;
                    const float speedVar = .90f + .20f * shotVariation(missile.shotId, uint32_t(missile.owner), 0x4b12d93au);
                    const float accelVar = .88f + .24f * shotVariation(missile.shotId, uint32_t(missile.owner), 0x82e6a1c5u);
                    const float turnMaxG = 72.f + 34.f * shotVariation(missile.shotId, uint32_t(missile.owner), 0x19f3c7d1u);
                    const float warmup = .06f + .20f * shotVariation(missile.shotId, uint32_t(missile.owner), 0x5c38b2e9u);
                    const float seekerCadence = .04f + .15f * shotVariation(missile.shotId, uint32_t(missile.owner), 0x62a9d4f3u);
                    float spd = std::sqrt(~vel);
                    const float cruise = missile::variedCruise(missile.type, missile.flightVariation) * speedVar;
                    const float accel = missile::variedCruise(missile.type, missile.flightVariation) * accelVar *
                        (1.f - missile::variedInitial(missile.type, missile.flightVariation)) /
                        missile::variedRamp(missile.type, missile.flightVariation);
                    spd = std::min(cruise, spd + std::max(0.f, accel) * stepDt);
                    if (lockedAir && missile.guidanceCurveAge >= warmup) {
                        missile.seekerTimer -= stepDt;
                        const float closeDistSq = ~(nuclearPosition(*lockedAir, lockedAir->age) - before);
                        if (!missile.hasSeekerLead || missile.seekerTimer <= 0.f || closeDistSq < 480.f * 480.f) {
                            const float leadSpeed = std::max(spd, cruise * .75f);
                            const auto sol = solveAirIntercept(missile.type, before, leadSpeed,
                                true, playerFiringRange, pSea, *lockedAir, lockedAir->age, missile.flightVariation);
                            const float waveFloor = pSea ? pSea->WaveXZ(sol.leadPos.x, sol.leadPos.z) : 0.f;
                            missile.seekerLeadPos = sol.leadPos +
                                patriotApproachOffset(missile.shotId, uint32_t(missile.owner), before, sol.leadPos, waveFloor);
                            missile.hasSeekerLead = true;
                            missile.seekerTimer = seekerCadence;
                        }
                        const CVECTOR aimVec = missile.seekerLeadPos - before;
                        if ((~aimVec) > 1.f && spd > 1.f) {
                            vel = turnMissileToward(vel, aimVec, std::min(3.f, turnMaxG * 9.81f / spd) * stepDt);
                        }
                    } else if (!lockedAir && missile.airMissCoastTimer >= 0.f) {
                        missile.airMissCoastTimer += stepDt;
                        const float missLimit = .50f + 2.00f * shotVariation(missile.shotId, uint32_t(missile.owner), 0x71e39a4du);
                        if (missile.airMissCoastTimer >= missLimit) {
                            if ((~vel) > .001f) vel = !vel * spd;
                            missile.interceptedVelocity = vel;
                            missile.target = before;
                            missile.intercepted = true;
                            missile.guidedShip = 0;
                            missile.guidanceVelocity = CVECTOR(0.f);
                            missile.split = false;
                            missile.duration = std::max(.001f, missile.age);
                            stopMotorAudio(missile.audioMotorToken, 35);
                            continue;
                        }
                    }
                    if ((~vel) > .001f) vel = !vel * spd;
                    missile.manualVelocity = vel;
                    missile.launch = before;
                    missile.age = 0.f;
                    missile.guidanceCurveAge += stepDt;
                    const float remLife = std::max(0.f, maxPatriotLife - missile.guidanceCurveAge);
                    missile.duration = std::max(stepDt * .5f, remLife);
                    missile.target = before + vel * missile.duration;
                    missile.manualFlight = true;
                    missile.hasGuidanceClock = false;
                }
            }
            if (missile.seeker && !missile.continueVelocity)
            {
                const bool ballistic = missile.type == missile::Type::Shtorm || missile.type == missile::Type::Oreshnik;
                auto *targetShip = static_cast<SHIP *>(core.GetEntityPointer(missile.guidedShip));
                auto *targetCaptain = targetShip ? targetShip->GetACharacter() : nullptr;
                const bool hiddenTarget = ATTRIBUTES::IsLive(targetCaptain) && targetCaptain != sourceCharacter &&
                                          targetCaptain->GetAttributeAsDword("DebugInvisibleAI", 0) != 0;
                if (targetShip && targetShip->bMounted && !targetShip->isDead() && !hiddenTarget) {
                    missile.lastGuidedPosition = targetShip->GetPos();
                    missile.hasLastGuidedPosition = true;
                }
                if (!targetShip || !targetShip->bMounted || targetShip->isDead() || hiddenTarget) {
                    if (missile.guidedShip) {
                        missile.reacquireLostTarget = true;
                        missile.nextSeekerScan = 0.f;
                    }
                    missile.guidedShip = 0;
                    missile.guidanceVelocity = CVECTOR(0.f);
                    targetShip = nullptr;
                }
                // A free-aim launch must not immediately lock a nearby ship
                // outside the reticle; later fly-by retargeting remains enabled.
                if (missile.age >= missile.nextSeekerScan &&
                    (ballistic ? missile.reacquireLostTarget :
                     (missile.guidedShip || missile.reacquireLostTarget || (~(before-missile.launch)) >= 350.f*350.f))) {
                    missile.nextSeekerScan = missile.age + .5f;
                    SHIP *nearest = nullptr;
                    const CVECTOR searchCenter = missile.reacquireLostTarget ?
                        (missile.hasLastGuidedPosition ? missile.lastGuidedPosition : missile.target) : before;
                    const float searchRadius = missile.reacquireLostTarget ? .5f * std::sqrt(~(searchCenter - before)) : 350.f;
                    float closest = searchRadius * searchRadius;
                    unsigned eligible = 0;
                    for (const auto id : receivers) {
                        if (id == missile.guidedShip || (!missile.reacquireLostTarget && std::find(missile.consideredTargets.begin(), missile.consideredTargets.end(), id) != missile.consideredTargets.end())) continue;
                        auto *candidate = static_cast<SHIP *>(core.GetEntityPointer(id));
                        auto *captain = candidate ? candidate->GetACharacter() : nullptr;
                        if (!candidate || !candidate->bMounted || candidate->isDead() || !ATTRIBUTES::IsLive(captain) ||
                            captain->GetAttributeAsDword("DebugInvisibleAI", 0) || !Helper.isEnemy(sourceCharacter, captain)) continue;
                        const float distance = ~(candidate->GetPos() - searchCenter);
                        if (distance < closest) {
                            if (missile.reacquireLostTarget) {
                                ++eligible;
                                const auto key = uint32_t(id) ^ uint32_t(uint64_t(id) >> 32) ^ 0x0c39c911u;
                                if (eligible == 1 || shotVariation(missile.shotId, uint32_t(missile.owner), key) < 1.f / float(eligible)) nearest = candidate;
                            } else { closest = distance; nearest = candidate; }
                        }
                    }
                    if (nearest) {
                        const auto id = nearest->GetId();
                        if (missile.reacquireLostTarget) {
                            missile.guidedShip = id;
                            missile.guidedOffset = missile.aimError;
                            missile.lastGuidedPosition = nearest->GetPos();
                            missile.hasLastGuidedPosition = true;
                            missile.reacquireLostTarget = false;
                            missile.guidanceUpdates = 0;
                            missile.nextApexCheck = -1.f;
                            targetShip = nearest;
                        } else {
                        auto slot = std::find(missile.consideredTargets.begin(), missile.consideredTargets.end(), entid_t(0));
                        if (slot != missile.consideredTargets.end()) {
                            *slot = id;
                            const auto key = uint32_t(id) ^ uint32_t(uint64_t(id) >> 32);
                            if (shotVariation(missile.shotId, uint32_t(missile.owner), key) < .3f) {
                                missile.guidedShip = id;
                                missile.guidedOffset = missile.aimError;
                                targetShip = nearest;
                            }
                        }
                        }
                    }
                }
                if (targetShip && missile.guidedShip && targetShip->bMounted && !targetShip->isDead()) {
                    const float dt = seconds / float(steps);
                    const auto *captain = sourceCharacter;
                    const bool testShot = captain && captain->GetAttribute("PhonkTestOwner");
                    const bool kalibr = missile.type == missile::Type::Kalibr;
                    const bool shtorm = missile.type == missile::Type::Shtorm;
                    const bool oreshnik = missile.type == missile::Type::Oreshnik;
                    const bool kinzhalHull = missile.type == missile::Type::Kinzhal || missile.type == missile::Type::Zircon;
                    const float progress = missileFlightProgress(missile, missile.age);
                    const unsigned maxUpdates = (kalibr || ballistic) ? 1u : 3u;
                    const float correctionPoint = kalibr ? .75f :
                        (missile.guidanceUpdates == 0 ? .30f : missile.guidanceUpdates == 1 ? .60f : .90f);
                    bool correctionDue = !ballistic && progress >= correctionPoint;
                    if (shtorm && missile.guidanceUpdates < maxUpdates && missile.age > .1f && missile.age >= missile.nextApexCheck) {
                        missile.nextApexCheck = missile.age + .15f;
                        correctionDue = nuclearVelocity(missile, missile.age).y <= 0.f;
                    }
                    // Oreshnik stays ballistic on its original target; it only updates once if reacquired after target death.
                    if (oreshnik && missile.guidanceUpdates < maxUpdates && missile.nextApexCheck < 0.f) {
                        missile.nextApexCheck = 0.f;
                        correctionDue = true;
                    }
                    if (missile.guidanceUpdates < maxUpdates && correctionDue) {
                        const float targetSpeed = std::sqrt(~ShipWorldVelocity(targetShip->State));
                        const float maxLeadHorizon = std::min(4.f, 600.f / std::max(20.f, targetSpeed));
                        const float leadQuality = kalibr ? 1.f : shtorm ? .65f : testShot ? .88f + .12f * shotVariation(missile.shotId, uint32_t(missile.owner), 0x33592b61u) : .92f;
                        const float horizon = (kalibr || ballistic) ? std::clamp(missile.duration - missile.age, 0.f, maxLeadHorizon) : std::clamp(missile.duration - missile.age, 0.f, 2.f);
                        const auto lead = ShipTurnLead(targetShip->State, horizon) * leadQuality;
                        auto offset = missile.guidedOffset;
                        missile.guidanceAim = targetShip->GetPos() + offset + lead;
                        const auto anchor = targetShip->GetPos() + offset - missile.aimError + lead;
                        missile.guidanceAim = kalibrHullAim(targetShip, before, anchor, lead, pSea, true) + missile.aimError;
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                        if (kalibr) {
                            auto axis = nuclearVelocity(missile, missile.age);
                            if ((~axis) > .001f) {
                                axis = !axis;
                                const auto correction = missile.guidanceAim - missile.target;
                                const auto lateral = correction - axis * (correction | axis);
                                if ((~lateral) > 1.f) missile.divertStart = missile.age;
                            }
                        }
#endif
                        ++missile.guidanceUpdates;
                    }
                    auto point = storm::ship::phonk::missile::Vec3{missile.target.x,missile.target.y,missile.target.z};
                    auto velocity = storm::ship::phonk::missile::Vec3{missile.guidanceVelocity.x,missile.guidanceVelocity.y,missile.guidanceVelocity.z};
                    const float burnSec = missile.type == missile::Type::Kalibr
                        ? std::min(std::max(1.f, missile.duration), 15.f)
                        : std::max(.1f, missile::rampTime(missile.type));
                    const float aeroAuthority = missile.age > burnSec ? .06f : 1.f;
                    const float remaining = std::max(.05f, missile.duration - missile.age);
                    const float baseSpeed = shtorm ? std::clamp(std::sqrt(~(missile.guidanceAim - missile.target)) / remaining * 1.15f, 35.f, 220.f)
                        : oreshnik ? std::clamp(std::sqrt(~(missile.guidanceAim - missile.target)) / remaining * 1.1f, 30.f, 180.f)
                        : kalibr ? std::clamp(std::sqrt(~(missile.guidanceAim - missile.target)) / remaining * 1.5f, 55.f, 400.f)
                        : kinzhalHull ? std::clamp(std::sqrt(~(missile.guidanceAim - missile.target)) / remaining * 1.5f, 120.f, 800.f) : 120.f;
                    const float speed = baseSpeed * aeroAuthority;
                    const float guidanceAccel = (shtorm ? 75.f : oreshnik ? 45.f : 240.f) * aeroAuthority;
                    const auto &desired = missile.guidanceAim;
                    if (missile.guidanceUpdates)
                        storm::ship::phonk::missile::guide({desired.x,desired.y,desired.z}, dt, speed, point, velocity, guidanceAccel);
                    missile.target = CVECTOR(point.x,point.y,point.z);
                    missile.guidanceVelocity = CVECTOR(velocity.x,velocity.y,velocity.z);
                } else {
                    missile.guidanceVelocity = CVECTOR(0.f);
                }
            }
            const float substepStartAge = missile.age;
            const float dt = substepDt;
            if (!missile.intercepted && !missile.manualFlight && !missile.continueVelocity && !missile.waterPlunging)
                advanceEvasion(missile, dt);
            if (!missile.intercepted && !missile.manualFlight && !missile.continueVelocity &&
                !missile.waterPlunging && !missile.coasting && !missile.kinzhalReplanned &&
                (missile.hasGuidanceClock || (missile.seeker && missile.guidanceUpdates > 0 && missile.guidedShip))) {
                if (!missile.hasGuidanceClock) {
                    missile.hasGuidanceClock = true;
                    missile.guidanceCurveAge = missile.age;
                    missile.guidanceCurveDuration = missile.kinzhalTiming
                        ? missile.kinzhalTiming->time[KinzhalTiming::samples]
                        : missile.duration;
                    missile.guidanceCurveRate = 1.f;
                }
                float rate = 1.f;
                const CVECTOR nextTarget = missile.target;
                if ((~(nextTarget - prevTarget)) > 1.e-10f && dt > 1.e-6f) {
                    auto nominal = missile;
                    nominal.hasGuidanceClock = false;
                    nominal.guidanceVelocity = CVECTOR(0.f);
                    nominal.duration = missile.guidanceCurveDuration;
                    nominal.target = prevTarget;
                    nominal.target.x -= nominal.launch.x;
                    nominal.target.z -= nominal.launch.z;
                    nominal.launch.x = nominal.launch.z = 0.f;
                    const float eps = std::min(.01f, missile.guidanceCurveDuration * .01f);
                    const float tauBefore = std::max(0.f, missile.guidanceCurveAge - eps);
                    const float tauAfter = std::min(missile.guidanceCurveDuration, missile.guidanceCurveAge + eps);
                    if (tauAfter > tauBefore) {
                        const CVECTOR nominalVel = (nuclearPosition(nominal, tauAfter) - nuclearPosition(nominal, tauBefore)) * (1.f / (tauAfter - tauBefore));
                        const float nominalSpeed = std::sqrt(~nominalVel);
                        if (nominalSpeed > 1.f) {
                            const CVECTOR axis = nominalVel * (1.f / nominalSpeed);
                            auto shifted = nominal;
                            shifted.target = nextTarget;
                            shifted.target.x -= missile.launch.x;
                            shifted.target.z -= missile.launch.z;
                            const CVECTOR targetShift = nuclearPosition(shifted, missile.guidanceCurveAge)
                                                      - nuclearPosition(nominal, missile.guidanceCurveAge);
                            const float forwardShift = targetShift | axis;
                            rate = std::clamp(1.f - forwardShift / (nominalSpeed * dt), .35f, 3.5f);
                        }
                    }
                }
                missile.guidanceCurveRate = rate;
                missile.guidanceCurveAge = std::min(missile.guidanceCurveDuration, missile.guidanceCurveAge + rate * dt);
                const float nextAge = std::min(missile.duration, missile.age + dt);
                missile.age = nextAge;
                missile.duration = nextAge + (missile.guidanceCurveDuration - missile.guidanceCurveAge) / rate;
            } else {
                missile.age = missile.intercepted ? missile.duration : std::min(missile.duration, missile.age + dt);
            }
            if (missile.manualFlight && missile.type == missile::Type::Kalibr && missile.kalibrManualAge >= 0.f)
                missile.kalibrManualAge += dt;
            missile.flightElapsed += dt;
            if (missile.flameSputterRemaining > 0.f)
                missile.flameSputterRemaining = std::max(0.f, missile.flameSputterRemaining - dt);
            if (missile.penetrationIgnoreTimer > 0.f)
                missile.penetrationIgnoreTimer = std::max(0.f, missile.penetrationIgnoreTimer - dt);
            auto after = missile.intercepted ? missile.target : nuclearPosition(missile, missile.age);
            if (!planning && !missile.intercepted && dt > 1.e-5f) {
                const CVECTOR velAfterSubstep = nuclearVelocity(missile, missile.age);
                const CVECTOR accelVec = (velAfterSubstep - velBeforeSubstep) * (1.f / dt);
                const CVECTOR properAccel = accelVec - CVECTOR(0.f, -9.81f, 0.f);
                const float rawG = std::clamp(std::sqrt(std::max(0.f, ~properAccel)) / 9.81f, 0.f, 120.f);
                const float gAlpha = 1.f - std::exp(-dt / .10f);
                missile.currentGLoad += (rawG - missile.currentGLoad) * gAlpha;
            }
            // Active radar-altimeter sea-skimming clearance: storm swells move
            // beneath Zircon after launch, so climb smoothly over incoming crests
            // during mid-course cruise only — never trigger a late pop-up hump
            // once the terminal dive (< 550 m from target) has started.
            const bool zirconSkimCruise = !planning && !missile.intercepted && !missile.manualFlight &&
                !missile.coasting && !missile.continueVelocity && missile.type == missile::Type::Zircon &&
                pSea && missile.duration > 0.f && missile.age < missile.duration * .78f &&
                (~(after - missile.target)) > 550.f * 550.f;
            if (zirconSkimCruise) {
                const float lookAge = std::min(missile.duration * .80f, missile.age + .12f);
                const auto ahead = nuclearPosition(missile, lookAge);
                const float waveNow = pSea->WaveXZ(after.x, after.z);
                float deficit = waveNow + 5.5f - after.y;
                if ((~(ahead - missile.target)) > 520.f * 520.f) {
                    const float waveAhead = pSea->WaveXZ(ahead.x, ahead.z);
                    deficit = std::max(deficit, waveAhead + 5.5f - ahead.y);
                }
                if (deficit > 0.f) {
                    const float baseAge = effectiveCurveAge(missile, missile.age);
                    const float baseDur = guidanceClockActive(missile) ? missile.guidanceCurveDuration : missile.duration;
                    const float curveT = std::clamp(baseAge / std::max(.001f, baseDur), 0.f, 1.f);
                    const float prog = missile::trajectoryProgress(missile.type, curveT, baseDur, missile.flightVariation);
                    const float env = 4.f * prog * (1.f - prog);
                    const float env2 = env * env;
                    if (env2 > .35f) {
                        const float desiredBoost = deficit / env2;
                        missile.terrainLift = std::min(28.f, missile.terrainLift + std::min(desiredBoost, 18.f * dt));
                        after = nuclearPosition(missile, missile.age);
                    }
                }
            }
            if (!missile.intercepted && !missile.continueVelocity && !missile.ignitionPlayed && missile.type == storm::ship::phonk::missile::Type::Kalibr &&
                (missile.manualFlight ? missile.kalibrManualAge : missile.age) >= missile::kalibrLaunchDuration(missile.flightVariation))
            {
                missile.ignitionPlayed = true;
                if (!planning && state.ignitionSoundCooldown <= 0.f) {
                    state.ignitionSoundCooldown = .12f;
                    missileSound("phonk_missile_cruise", after);
                    if (!sourceLive()) return;
                }
            }
            if (missile.launchedUnderwater && pSea) {
                const float waveAfter = pSea->WaveXZ(after.x, after.z);
                if (!missile.underwaterBreached && after.y >= waveAfter) {
                    missile.underwaterBreached = true;
                    if (!planning) {
                        const float u = std::clamp((waveAfter - before.y) / std::max(.001f, after.y - before.y), 0.f, 1.f);
                        const CVECTOR breachPos = before + (after - before) * u;
                        if (simulationSea) {
                            simulationSea->StartImpactWave(breachPos.x, breachPos.z,
                                std::clamp(missile::outerRadius(missile.type) * 16.f, 5.f, 13.f));
                        }
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                        const CVECTOR crownUp(0.f, 1.f, 0.f);
                        const float breachScale = std::clamp(missile::outerRadius(missile.type) * 3.4f, 2.2f, 5.2f);
                        StormMetalMissileWaterSplash(pRS->GetNativeDevice(), &breachPos.x, &crownUp.x, breachScale);
                        StormMetalMissileVfxBurst(pRS->GetNativeDevice(), &breachPos.x, missileVfxType(missile.type));
#endif
                        missileSound("phonk_missile_water_splash", breachPos, .92f);
                        if (!sourceLive()) return;
                        missileSound(missileLaunchSound(missile.type), breachPos, .88f);
                        if (!sourceLive()) return;
                        core.Event("SeaPhonk_ClusterFlame", "fffl", breachPos.x, breachPos.y, breachPos.z, 2);
                        if (!sourceLive()) return;
                    }
                }
                if (before.y > waveAfter + 1.f) missile.launchedUnderwater = false;
            }
            const bool climbingUnderwaterExit = missile.launchedUnderwater && after.y >= before.y;
            ImpactSurface surface = ImpactSurface::Other;
            entid_t fragmentHitShip = 0;
            CVECTOR surfaceNormal(0.f, 1.f, 0.f);
            const bool clearOfOwnShip = !sourceShip || (missile.flightElapsed >= 1.15f &&
                (missile.flightElapsed >= 2.2f || (~(after - sourceShip->GetPos())) >= 55.f * 55.f));
            const entid_t selfIgnore = !clearOfOwnShip ? sourceId
                : (missile.penetrationIgnoreTimer > 0.f ? missile.penetrationIgnoreShip : 0);
            float hit = missile.intercepted ? 2.f : firstSurface(pSea, pIsland, collisionShips, before, after, selfIgnore, &surface, true,
                &fragmentHitShip, climbingUnderwaterExit || missile.waterPlunging, &surfaceNormal);
            if (!planning && !missile.intercepted && !climbingUnderwaterExit && !missile.waterPlunging &&
                !missile.launchedUnderwater && hit > 1.f && pSea) {
                const float waveBefore = pSea->WaveXZ(before.x, before.z);
                const float waveAfter = pSea->WaveXZ(after.x, after.z);
                if (before.y <= waveBefore && after.y <= waveAfter) {
                    hit = 0.f;
                    surface = ImpactSurface::Water;
                }
            }
            if (missile.waterPlunging && hit > 1.f) {
                const float floorY = storm_metal::oceanFloorHeight(after.x, after.z);
                if (after.y <= floorY) {
                    const float dy = after.y - before.y;
                    hit = std::clamp(dy < -.001f ? (floorY - before.y) / dy : 1.f, 0.f, 1.f);
                    surface = ImpactSurface::Land;
                }
            }
            if (zirconSkimCruise && hit >= 0.f && hit <= 1.f && surface == ImpactSurface::Water) {
                missile.terrainLift = std::min(48.f, missile.terrainLift + 6.f);
                hit = 2.f;
                surface = ImpactSurface::Other;
            }
            // If an automatic intact carrier reached its selected aim point
            // without touching a hull or the surface, detonate at its actual
            // position only when that position is inside its blast radius.
            // Manual flight, separated blocks and intercepted debris retain
            // their own collision/continuation semantics.
            const bool intactAutoCluster = isPayloadCarrier(missile) && missile.cluster &&
                !missile.manualCluster && !missile.manualFlight && !missile.continueVelocity && !missile.intercepted;
            if (hit > 1.f && !missile.intercepted && !missile.manualFlight && !missile.continueVelocity &&
                !missile.virtualSkyTarget && !missile.airInterceptLock && missile.warhead != PHONK_WARHEAD_KINETIC &&
                (!missile.cluster || intactAutoCluster) && missile.age >= missile.duration) {
                const float radius = missile.conventional ?
                    conventionalMissileRadius(missile.type, false, missile.warhead) * missile.blastScale : missile.yield.radius;
                // Only a close endpoint can count as an impact, never the
                // remote destination of a carrier that missed its run.
                const float tolerance = intactAutoCluster ? std::min(24.f, radius) : radius;
                auto endpoint = missile.target;
                if (intactAutoCluster && missile.guidedShip) {
                    auto *targetShip = static_cast<SHIP *>(core.GetEntityPointer(missile.guidedShip));
                    if (targetShip && targetShip->bMounted && !targetShip->isDead())
                        endpoint = targetShip->GetPos() + missile.guidedOffset - missile.aimError;
                }
                if (tolerance > 0.f && (~(after - endpoint)) <= tolerance * tolerance) hit = 1.f;
            }
            if (hit > 1.f && !missile.intercepted && missile.airInterceptLock && !missile.coasting &&
                missile.age >= missile.duration) {
                // Air-locked Pantsir missed its predicted point: keep it flying unpowered past
                // the aim zone for a staggered self-destruct instead of popping on arrival.
                missile.airInterceptLock = false;
                missile.airMissCoastTimer = std::max(0.f, missile.airMissCoastTimer);
            }
            if (hit > 1.f && missile.coasting && !missile.intercepted && missile.airMissCoastTimer >= 0.f) {
                missile.airMissCoastTimer += dt;
                const float missLimit = .50f + 2.00f * shotVariation(missile.shotId, uint32_t(missile.owner), 0x71e39a4du);
                if (missile.airMissCoastTimer >= missLimit) {
                    hit = 1.f;
                    surface = ImpactSurface::Air;
                    missile.interceptedVelocity = nuclearVelocity(missile, missile.age);
                    missile.target = after;
                    missile.intercepted = true;
                }
            }
            if (!planning && !missile.intercepted && !missile.interceptionFragment &&
                !isBallisticSubmunition(missile) &&
                (missile.manualFlight || missile.age >= (missile::isAirDefense(missile.type) ? .08f : .25f))) {
                const CVECTOR seg = after - before;
                const bool isAa = missile::isAirDefense(missile.type);
                const auto checkOtherList = [&](std::vector<NuclearMissile> &list) {
                    for (auto &other : list) {
                        if (&other == &missile || !other.active || other.intercepted || other.interceptionFragment) continue;
                        if (isBallisticSubmunition(other) && other.shotId == missile.shotId && other.owner == missile.owner) continue;
                        const bool otherIsAa = !isAa && missile::isAirDefense(other.type) &&
                            (other.manualFlight || other.age >= .08f) &&
                            airDefenseTargetEligible(missile, other.owner, &other, true,
                                other.guidedAirShotId == missile.shotId && other.guidedAirOwner == missile.owner);
                        if (isAa) {
                            if (!airDefenseTargetEligible(other, missile.owner, &missile, true)) continue;
                        } else if (!otherIsAa && other.owner == missile.owner) {
                            continue;
                        }
                        const auto otherPos = nuclearPosition(other, other.age);
                        const float maxStepReach = 280.f + (missile.type == missile::Type::Oreshnik || other.type == missile::Type::Oreshnik ? 320.f : 0.f);
                        const float maxReachSq = maxStepReach * maxStepReach;
                        if ((~(otherPos - before)) > maxReachSq && (~(otherPos - after)) > maxReachSq) continue;
                        const auto otherVel = nuclearVelocity(other, other.age);
                        const auto otherStart = otherPos - otherVel * dt;
                        const CVECTOR relSeg = seg - otherVel * dt;
                        const float relSegLenSq = ~relSeg;
                        const float segT = relSegLenSq > 1e-4f
                            ? std::clamp(((otherStart - before) | relSeg) / relSegLenSq, 0.f, 1.f)
                            : 0.f;
                        const CVECTOR closest = before + seg * segT;
                        const CVECTOR otherAtT = otherStart + otherVel * (dt * segT);
                        const float proxRadius = isAa
                            ? (missile.type == missile::Type::Pantsir ? 24.f : 20.f)
                            : otherIsAa
                                ? (other.type == missile::Type::Pantsir ? 24.f : 20.f)
                                : (missile::outerRadius(missile.type) + missile::outerRadius(other.type) + 3.0f);
                        if ((~(otherAtT - closest)) <= proxRadius * proxRadius && segT < hit) {
                            hit = segT;
                            surface = ImpactSurface::Air;
                            missile.interceptedVelocity = nuclearVelocity(missile, substepStartAge + (missile.age - substepStartAge) * segT);
                            missile.intercepted = true;
                            missile.guidedShip = 0;
                            missile.guidanceVelocity = CVECTOR(0.f);
                            if (!missile.cluster) missile.split = false;
                            other.interceptedVelocity = otherVel;
                            other.target = otherAtT;
                            other.intercepted = true;
                            other.guidedShip = 0;
                            other.guidanceVelocity = CVECTOR(0.f);
                            if (!other.cluster) other.split = false;
                            break;
                        }
                    }
                };
                const auto checkInterceptors = [&](std::vector<OrdnanceState::Interceptor> &list, bool ownList) {
                    if (!isAa || ownList) return;
                    const float proxRadius = missile.type == missile::Type::Pantsir ? 22.f : 18.f;
                    for (auto &ic : list) {
                        if (ic.finished || ic.duration <= 0.f) continue;
                        const float tCur = std::clamp(ic.age / ic.duration, 0.f, 1.f);
                        const CVECTOR icPos = ic.patriot ? ic.position : interceptorPosition(ic, tCur);
                        const CVECTOR icPrev = ic.patriot ? ic.previousPosition : interceptorPosition(ic, std::max(0.f, (ic.age - dt) / ic.duration));
                        const CVECTOR icVel = dt > 1e-5f ? (icPos - icPrev) * (1.f / dt) : CVECTOR(0.f);
                        const CVECTOR relSeg = seg - icVel * dt;
                        const float relSegLenSq = ~relSeg;
                        const float segT = relSegLenSq > 1e-4f
                            ? std::clamp(((icPrev - before) | relSeg) / relSegLenSq, 0.f, 1.f)
                            : 0.f;
                        const CVECTOR closest = before + seg * segT;
                        const CVECTOR icAtT = icPrev + icVel * (dt * segT);
                        if ((~(icAtT - closest)) <= proxRadius * proxRadius && segT < hit) {
                            hit = segT;
                            surface = ImpactSurface::Air;
                            missile.interceptedVelocity = nuclearVelocity(missile, substepStartAge + (missile.age - substepStartAge) * segT);
                            missile.intercepted = true;
                            missile.guidedShip = 0;
                            missile.guidanceVelocity = CVECTOR(0.f);
                            missile.split = false;
                            ic.finished = true;
                            stopMotorAudio(ic.audioMotorToken, 35);
                            break;
                        }
                    }
                };
                for (const auto sid : core.GetEntityIds("ship")) {
                    auto *ship = static_cast<SHIP *>(core.GetEntityPointer(sid));
                    if (ship && ship->bMounted) {
                        checkOtherList(ship->phonkOrdnance.missiles);
                        if (!missile.intercepted) checkInterceptors(ship->phonkOrdnance.interceptors, ship == sourceShip);
                        if (!missile.intercepted) checkInterceptors(ship->phonkOrdnance.testInterceptors, ship == sourceShip);
                    }
                    if (missile.intercepted) break;
                }
                if (!missile.intercepted && AIFort::pAIFort) {
                    for (unsigned fn = 0; fn < AIFort::pAIFort->GetNumForts(); ++fn) {
                        auto *fort = AIFort::pAIFort->GetFort(fn);
                        if (auto *fstate = fort ? fort->GetPhonkOrdnance() : nullptr) {
                            checkOtherList(fstate->missiles);
                            if (!missile.intercepted) checkInterceptors(fstate->interceptors, false);
                        }
                        if (missile.intercepted) break;
                    }
                }
            }
            if (!planning && !missile.intercepted && missile.chainDetonationTimer >= 0.f) {
                const float timerDt = std::max(0.f, substepDt);
                const float prevTimer = missile.chainDetonationTimer;
                missile.chainDetonationTimer -= timerDt;
                if (missile.chainDetonationTimer <= 0.f) {
                    const float chainU = timerDt > 1e-6f ? std::clamp(prevTimer / timerDt, 0.f, 1.f) : 0.f;
                    if (chainU < hit) {
                        hit = chainU;
                        surface = ImpactSurface::Air;
                        missile.interceptedVelocity = nuclearVelocity(missile, substepStartAge + (missile.age - substepStartAge) * chainU);
                        missile.target = before + (after - before) * chainU;
                        missile.intercepted = true;
                        missile.guidedShip = 0;
                        missile.guidanceVelocity = CVECTOR(0.f);
                        if (!missile.cluster) missile.split = false;
                    }
                }
            }
            // Open the cluster carrier before it reaches the target. Find the
            // entry into the release radius along this substep, so a fast
            // missile cannot cross both the release point and the surface in
            // one tick and skip separation.
            float release = 2.f;
            ClusterReleaseCheck releaseCheck{};
            if (missile.split && missile.cluster && missile.intercepted) release = 0.f;
            else if (!isPayloadCarrier(missile) && !missile.intercepted && !planning) {
                if (steer && cameraControl->GetAttributeAsDword("release", 0)) {
                    cameraControl->SetAttributeUseDword("release", 0);
                    if (missile.warhead == PHONK_WARHEAD_KINETIC) {
                        // A solid kinetic rod has no warhead to airburst: cut engine/guidance so
                        // it continues inertially on a ballistic path and return camera to the ship.
                        const auto coastVel = missile.manualFlight ? missile.manualVelocity : nuclearVelocity(missile, missile.age);
                        missile.launch = before;
                        missile.initialVelocity = coastVel;
                        missile.manualFlight = false;
                        missile.virtualSkyTarget = false;
                        missile.coasting = true;
                        missile.flameSputterDuration = .55f;
                        missile.flameSputterRemaining = .55f;
                        missile.continueVelocity = true;
                        missile.hasGuidanceClock = false;
                        missile.seeker = false;
                        missile.guidedShip = 0;
                        missile.age = 0.f;
                        missile.duration = 45.f;
                        missile.target = missile.launch + missile.initialVelocity * missile.duration +
                            CVECTOR(0.f, -0.5f * coastGravity(missile) * missile.duration * missile.duration, 0.f);
                        stopMotorAudio(missile.audioMotorToken, 180);
                        state.cameraFlightClosed = true;
                        state.cameraAfterImpact = 0.f;
                    } else if (hit > 1.f) {
                        hit = .5f;
                        surface = ImpactSurface::Air;
                    }
                }
            } else if (isPayloadCarrier(missile) && !missile.intercepted && missile.manualCluster) {
                if (steer && cameraControl->GetAttributeAsDword("release", 0)) {
                    release = 0.f;
                    if (!planning) cameraControl->SetAttributeUseDword("release", 0);
                }
            }
            else if (isPayloadCarrier(missile) && !missile.intercepted &&
                (missile.manualFlight || missile.coasting || missile.type != storm::ship::phonk::missile::Type::Kalibr || missile.ignitionPlayed)) {
                const float flightDistance = std::hypot(missile.target.x - missile.launch.x, missile.target.z - missile.launch.z);
                const bool bypassArm = missile.manualFlight || missile.coasting;
                const bool floorWindowReady = bypassArm || missile.age >= missile.duration * .35f;
                const auto evalAt = [&](float u) {
                    const float sampleAge = substepStartAge + (missile.age - substepStartAge) * u;
                    const CVECTOR p = before + (after - before) * u;
                    const CVECTOR v = nuclearVelocity(missile, sampleAge);
                    const CVECTOR aim = clusterImpactAim(missile, p, v, pSea);
                    const float waveY = pSea ? pSea->WaveXZ(p.x, p.z) : 0.f;
                    const float traveled = std::hypot(p.x - missile.launch.x, p.z - missile.launch.z);
                    const bool checkTerrain = pIsland && (bypassArm || traveled >= clusterMinArmTraveled);
                    const ClusterSurfaceProjection surfProj = checkTerrain
                        ? probeClusterSurface(pIsland, missile, sampleAge, p, v)
                        : ClusterSurfaceProjection{};
                    if (!floorWindowReady && !surfProj.hasHit) return ClusterReleaseCheck{};
                    return evaluateAutoClusterRelease(p.x, p.y, p.z, v.x, v.y, v.z,
                        aim.x, aim.y, aim.z, waveY, flightDistance, traveled, bypassArm, surfProj);
                };
                if (const auto r0 = evalAt(0.f); r0.ready) {
                    release = 0.f;
                    releaseCheck = r0;
                } else if (const auto rm0 = evalAt(.5f); rm0.ready) {
                    float lo = 0.f, hi = .5f;
                    releaseCheck = rm0;
                    for (unsigned iter = 0; iter < 5; ++iter) {
                        const float mid = (lo + hi) * .5f;
                        const auto rm = evalAt(mid);
                        if (rm.ready) { hi = mid; releaseCheck = rm; } else lo = mid;
                    }
                    release = hi;
                } else if (const auto r1 = evalAt(1.f); r1.ready) {
                    float lo = .5f, hi = 1.f;
                    releaseCheck = r1;
                    for (unsigned iter = 0; iter < 5; ++iter) {
                        const float mid = (lo + hi) * .5f;
                        const auto rm = evalAt(mid);
                        if (rm.ready) { hi = mid; releaseCheck = rm; } else lo = mid;
                    }
                    release = hi;
                } else if (intactAutoCluster && hit <= 1.f && floorWindowReady &&
                           flightDistance >= clusterMinArmRange) {
                    // Fail-safe: a steep hypersonic cluster carrier (e.g. Kinzhal) about to slam
                    // intact into a ship/surface opens at substep entry rather than failing to deploy.
                    const CVECTOR v0 = nuclearVelocity(missile, substepStartAge);
                    if (canOpenManualCluster(~v0)) {
                        release = 0.f;
                        releaseCheck.ready = true;
                        releaseCheck.fallSeconds = .06f;
                        releaseCheck.fallTravel = .06f;
                        releaseCheck.impactX = before.x + (after.x - before.x) * hit;
                        releaseCheck.impactY = before.y + (after.y - before.y) * hit;
                        releaseCheck.impactZ = before.z + (after.z - before.z) * hit;
                    }
                }
            }
            if (missile.cluster && !missile.intercepted && missile.manualCluster && release <= 1.f) {
                const auto v = nuclearVelocity(missile, substepStartAge + (missile.age-substepStartAge)*release);
                if (!canOpenManualCluster(~v)) release = 2.f;
            }
            if (planning) {
                const float start = seconds * float(n) / float(steps);
                const float end = seconds * float(n + 1) / float(steps);
                const float life = missile.age >= missile.duration ?
                    std::clamp((missile.duration - substepStartAge) / (end - start), 0.f, 1.f) : 2.f;
                const bool nonClusterSplit = missile.split && !missile.cluster && missile.warhead != PHONK_WARHEAD_TANDEM && hit > 1.f && missile.age >= missile.duration * .7f;
                const float expiryFraction = std::min(std::min(hit, release), std::min(life, nonClusterSplit ? 1.f : 2.f));
                const float movingEnd = start + (end-start) * std::min(1.f, life);
                if (movingEnd > start) framePlan->segments.push_back({start, movingEnd, before, after});
                if (expiryFraction <= 1.f) {
                    const float surfaceOrRelease = std::min(hit, release);
                    const float terminal = std::min(std::min(life, nonClusterSplit ? 1.f : 2.f),
                        surfaceOrRelease * std::min(1.f, life));
                    framePlan->expires = start + (end-start) * std::max(0.f, terminal);
                    break;
                }
                continue;
            }
            float interceptAt = 2.f;
            if (!missile.intercepted && scheduled.scheduledTime >= 0. && scheduled.shotId == missile.shotId &&
                scheduled.variant == missile.submunitionVariant && scheduled.missileOwner == missile.owner &&
                scheduled.generation == generation && scheduled.index == missileIndex) {
                const float startTime = seconds * float(n) / float(steps);
                const float endTime = seconds * float(n + 1) / float(steps);
                const float life = missile.age >= missile.duration ?
                    std::clamp((missile.duration - substepStartAge) / (endTime-startTime), 0.f, 1.f) : 1.f;
                const float movingEnd = startTime + (endTime-startTime)*life;
                if (scheduled.scheduledTime >= startTime && scheduled.scheduledTime <= movingEnd &&
                    scheduled.scheduledTime < scheduled.expires && movingEnd > startTime) {
                    const float at = float((scheduled.scheduledTime-startTime)/(movingEnd-startTime));
                    const auto actualPosition = before + (after-before)*at;
                    const float radius = scheduled.interceptionRadius + .01f;
                    const bool valid = scheduled.prevalidated && at < hit && at < release && radius > 0.f &&
                        (~(actualPosition-scheduled.interceptionPoint)) <= radius*radius;
                    if (valid) {
                        interceptAt = at;
                    }
                }
            }
            const float visualFraction = std::clamp(std::min({1.f, hit, release, interceptAt}), 0.f, 1.f);
            const auto visualEnd = before + (after-before)*visualFraction;
            if (visualFraction > 0.f && !planning && missile.type == missile::Type::Oreshnik &&
                missile.stageSeparated && !missile.stage2Ignited && missile.stageSeparatedAt >= 0.f &&
                missile.flightElapsed - missile.stageSeparatedAt >= missile::oreshnikStage2CoastDuration()) {
                missile.stage2Ignited = true;
                const auto ignVel = missile.manualFlight ? missile.manualVelocity : nuclearVelocity(missile, missile.age);
                const float ignSpd = std::sqrt(std::max(1.f, ~ignVel));
                const CVECTOR ignAxis = ignSpd > 1.f ? ignVel * (1.f / ignSpd) : CVECTOR(0.f, 1.f, 0.f);
                const CVECTOR nozzlePos = visualEnd + ignAxis * missile::oreshnikStage2NozzleZ();
                missileSound("phonk_missile_launch", nozzlePos);
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                StormMetalMissileVfxContactFlash(pRS->GetNativeDevice(), &nozzlePos.x, 5u);
#endif
            }
            if (visualFraction > 0.f && !planning && missile.type == missile::Type::Oreshnik &&
                !missile.stageSeparated && !missile.boosterStage && !missile.interceptionFragment &&
                !missile.continueVelocity && !missile.tandemChild &&
                !isBallisticSubmunition(missile) && !missile.intercepted && !missile.waterPlunging) {
                const float sepAge = missile::oreshnikStageSeparationAge(missile.duration, missile.flightVariation);
                if (missile.flightElapsed >= sepAge) {
                    missile.stageSeparated = true;
                    missile.stageSeparatedAt = missile.flightElapsed;
                    missile.stage2Ignited = false;
                    const auto sepVel = missile.manualFlight ? missile.manualVelocity : nuclearVelocity(missile, missile.age);
                    const float sepSpd = std::sqrt(std::max(1.f, ~sepVel));
                    const CVECTOR sepAxis = sepSpd > 1.f ? sepVel * (1.f / sepSpd) : CVECTOR(0.f, 1.f, 0.f);
                    CVECTOR sepSide = sepAxis ^ CVECTOR(0.f, 1.f, 0.f);
                    if ((~sepSide) < .001f) sepSide = sepAxis ^ CVECTOR(1.f, 0.f, 0.f);
                    sepSide = !sepSide;
                    const CVECTOR sepUp = !(sepAxis ^ sepSide);
                    const CVECTOR interstagePos = visualEnd + sepAxis * 4.8f;
                    missileSound("phonk_missile_separation", interstagePos);
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                    StormMetalMissileVfxBurst(pRS->GetNativeDevice(), &interstagePos.x, 8);
#endif
                    auto booster = missileTo(visualEnd, visualEnd + sepAxis * 120.f, missile.owner, missile::Type::Oreshnik);
                    const float rollA = 6.2831853f * shotVariation(missile.shotId, uint32_t(missile.owner), 0x5a7f31c9u);
                    booster.initialVelocity = sepVel - sepAxis * 32.f + (sepSide * std::cos(rollA) + sepUp * std::sin(rollA)) * 10.f - CVECTOR(0.f, 6.f, 0.f);
                    booster.duration = 75.f;
                    booster.coasting = true;
                    booster.continueVelocity = true;
                    booster.interceptionFragment = true;
                    booster.boosterStage = true;
                    booster.customAirDrag = .24f;
                    booster.cluster = false;
                    booster.split = false;
                    booster.shotId = missile.shotId;
                    booster.surrenderEpoch = missile.surrenderEpoch;
                    booster.warhead = PHONK_WARHEAD_KINETIC;
                    booster.fragmentMassScale = .55f;
                    booster.damageScale = missile.damageScale;
                    booster.blastScale = .25f;
                    booster.flightVariation = missile.flightVariation;
                    booster.flightElapsed = missile.flightElapsed;
                    booster.suppressReentryHeat = true;
                    separated.push_back(booster);
                    if (!sourceLive()) return;
                }
            }
            if (visualFraction > 0.f && !missile.intercepted && !missile.interceptionFragment &&
                !isBallisticSubmunition(missile) && sonicBoom(missile.sonicBoomPlayed, state.sonicSoundCooldown,
                    before, visualEnd, (missile.age - substepStartAge) * visualFraction, listener, missile.type)) {
                if (!sourceLive()) return;
            }
            if (!missile.intercepted && !missile.interceptionFragment && !missile.suppressReentryHeat) {
                const float substepDt = missile.age - substepStartAge;
                const float visualDt = substepDt * visualFraction;
                if (substepDt > 0.f && visualDt > 0.f) {
                    const auto velocity = (after-before) * (1.f / substepDt);
                    const float altitude = before.y + (after.y-before.y) * (.5f * visualFraction);
                    if ((~velocity) > 900.f*900.f || missile.visualHeat > .0001f)
                        missile.visualHeat = advanceReentryHeat(missile.visualHeat, velocity, altitude, visualDt, !isBallisticSubmunition(missile));
                }
            }
            if (visualFraction > 0.f && !missile.intercepted && !missile.interceptionFragment &&
                !isBallisticSubmunition(missile) && !missile.flybyPlayed &&
                substepStartAge + (missile.age-substepStartAge)*visualFraction > 1.f) {
                CVECTOR nearest{}, direction{};
                if (storm::ship::audio::sweptFlyby(before, visualEnd, listener, 150.f, nearest, direction)) {
                    const float elapsed = (missile.age-substepStartAge)*visualFraction;
                    const bool passedObserver = ((visualEnd-listener) | direction) >= 0.f;
                    const bool aheadOfSound = elapsed > .00001f &&
                        (~(visualEnd-before)) > (343.f*elapsed)*(343.f*elapsed);
                    // Admission uses the real sweep. The short stereo glide
                    // is centered on this nearby pass, not the radius boundary.
                    const float lead = std::clamp((listener-nearest) | direction, 0.f, 150.f);
                    if ((!aheadOfSound || passedObserver) && movingFlybySound(nearest + direction*lead, direction)) {
                        missile.flybyPlayed = true;
                        if (!sourceLive()) return;
                    }
                }
            }
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
            const auto trailSpan = storm_metal::observedTrailSpan(seconds, steps, n, visualFraction);
            if (visualFraction > 0.f && missile.interceptionFragment && missile.age < 5.f && (steps-n-1)*seconds/float(steps) <= .20f)
                StormMetalMissileVfxObservedSegment(pRS->GetNativeDevice(), &before.x, &visualEnd.x, trailSpan.duration, trailSpan.endLag, 4);
            // Drop old substeps after a long stall; never replay a smoke backlog.
            const float kalibrFlightAge = (missile.manualFlight && missile.kalibrManualAge >= 0.f)
                ? missile.kalibrManualAge
                : missile.age;
            const bool kalibrEject = missile.type == storm::ship::phonk::missile::Type::Kalibr &&
                !missile.coasting && !missile.continueVelocity && !missile.ignitionPlayed &&
                kalibrFlightAge <= missile::kalibrEjectionDuration(missile.flightVariation);
            const bool kalibrStarter = missile.type == storm::ship::phonk::missile::Type::Kalibr &&
                !missile.coasting && !missile.continueVelocity && !missile.ignitionPlayed &&
                missile::kalibrStarterThrottle(kalibrFlightAge, missile.flightVariation) > 0.f;
            const bool underwaterBubbles = missile.waterPlunging ||
                (missile.launchedUnderwater && !missile.underwaterBreached);
            const bool smokeFromSputterOrDamage = (missile.flameSputterRemaining > 0.f || missile.damageHits > 0 || missile.waterDentHits > 0) &&
                !missile.waterPlunging;
            if (visualFraction > 0.f && !missile.intercepted && !missile.interceptionFragment && !isBallisticSubmunition(missile) &&
                (steps-n-1)*seconds/float(steps) <= .20f &&
                (underwaterBubbles || smokeFromSputterOrDamage || (!missile.coasting &&
                 (missile.type != storm::ship::phonk::missile::Type::Kalibr || missile.continueVelocity || missile.ignitionPlayed || kalibrEject || kalibrStarter)))) {
                const auto velocity = visualEnd-before;
                const float visualAge = substepStartAge + (missile.age-substepStartAge)*visualFraction;
                const auto movementAxis = (~velocity) > .001f ? !velocity : CVECTOR(0.f);
                const bool kalibr = missile.type == missile::Type::Kalibr && !missile.continueVelocity;
                const auto axisBefore = kalibr ? missileVisualAxis(missile, substepStartAge, velocity) : movementAxis;
                const auto axisAfter = kalibr ? missileVisualAxis(missile, visualAge, velocity) : movementAxis;
                const float modelScale = missile.continueVelocity
                    ? (missile.cluster ? .8f : (missile.waterRicochetCount == 0u && !missile.coasting ? .6f : 1.f))
                    : 1.f;
                const float nozzleZ = (missile.type == missile::Type::Oreshnik && missile.stageSeparated &&
                    !missile.boosterStage && !isClusterSubmunition(missile) && !missile.tandemChild)
                    ? missile::oreshnikStage2NozzleZ()
                    : -(missile.continueVelocity && missile.cluster ? 2.f :
                        missile.type == storm::ship::phonk::missile::Type::Kalibr ? 4.f : missile.type == missile::Type::Shtorm ? 6.f : 5.f);
                const auto tailBefore=before+axisBefore*(nozzleZ*modelScale), tailAfter=visualEnd+axisAfter*(nozzleZ*modelScale);
                const unsigned smokeType = (kalibrEject || underwaterBubbles) ? 8u
                    : (missile.coasting && missile.damageHits > 0) ? 4u
                    : (missile.coasting && missile.waterDentHits > 0 && missile.flameSputterRemaining <= 0.f) ? 2u
                    : missileVfxType(missile.type);
                StormMetalMissileVfxObservedSegment(pRS->GetNativeDevice(), &tailBefore.x, &tailAfter.x,
                    trailSpan.duration, trailSpan.endLag, smokeType);
                if (kalibr && !planning && visualFraction > 0.f) {
                    const bool launchTurn = !missile.manualFlight && visualAge >= missile::kalibrPivotStart(missile.flightVariation) &&
                                            visualAge < missile::kalibrLaunchDuration(missile.flightVariation);
                    const float pulseAge = launchTurn ? visualAge - missile::kalibrPivotStart(missile.flightVariation) : visualAge - missile.divertStart;
                    const bool correction = !launchTurn && missile.divertStart >= 0.f && (~missile.guidanceVelocity) > 1.f;
                    const bool launchPulse = launchTurn && missile::kalibrLaunchJetActive(visualAge, missile.flightVariation);
                    if (launchPulse || (correction && kalibrDivertPulse(pulseAge, missile.shotId, uint32_t(missile.owner), false))) {
                        auto desired = launchTurn ? missile.target - visualEnd : missile.guidanceVelocity;
                        auto exhaust = desired - axisAfter * (desired | axisAfter);
                        if ((~exhaust) > .001f && (~axisAfter) > .001f) {
                            exhaust = !exhaust * -1.f;
                            const bool braking = launchTurn && missile::kalibrLaunchJetBraking(visualAge, missile.flightVariation);
                            const auto jet = visualEnd + (!axisAfter) * (braking ? 2.f : -2.f);
                            const auto smoke = jet + exhaust * 2.f;
                            StormMetalMissileVfxSegment(pRS->GetNativeDevice(), &jet.x, &smoke.x, std::max(.01f, trailSpan.duration), 4);
                        }
                    }
                }
            }
#endif
            if (interceptAt <= 1.f) {
                auto *defender = scheduled.interceptorFort ? nullptr : static_cast<SHIP *>(core.GetEntityPointer(scheduled.interceptorOwner));
                auto fortDefender = scheduled.interceptorFort ? fortOrdnanceOwner(scheduled.interceptorOwner, scheduled.interceptorGeneration) : FortOrdnanceOwner{};
                auto *defenseState = fortDefender.fort ? fortDefender.fort->GetPhonkOrdnance() :
                    defender && defender->bMounted && defender->phonkOrdnanceGeneration == scheduled.interceptorGeneration ? &defender->phonkOrdnance : nullptr;
                if (defenseState && (!scheduled.testInterceptor || !defenseState->retireTestInterceptors)) {
                    auto &list = scheduled.testInterceptor ? defenseState->testInterceptors : defenseState->interceptors;
                    const auto confirmed = std::find_if(list.begin(), list.end(), [&](const auto &i) {
                        return i.serial == scheduled.interceptorSerial && i.frameContact && i.finished;
                    });
                    if (confirmed != list.end()) ++confirmed->frameConfirmedHits;
                }
                if (missile.type == missile::Type::Oreshnik && missile.durability > 1) {
                    --missile.durability;
                    ++missile.damageHits;
                    missile.flameSputterDuration = .45f;
                    missile.flameSputterRemaining = .45f;
                    const float remainingDist = std::max(50.f, std::sqrt(~(missile.target - visualEnd)));
                    const float deflectPercent = .03f + .04f * shotVariation(missile.shotId, missile.durability, 0x1f82a937u);
                    const float deflectRadius = remainingDist * deflectPercent;
                    const float deflectAngle = shotVariation(missile.shotId, missile.durability, 0x7c92b451u) * 6.2831853f;
                    missile.smoothDeflect += CVECTOR(std::cos(deflectAngle) * deflectRadius, 0.f, std::sin(deflectAngle) * deflectRadius);
                    if (missile.smoothDeflectStart < 0.f)
                        missile.smoothDeflectStart = substepStartAge + (missile.age - substepStartAge) * interceptAt;
                    missile.guidedShip = 0;
                    missile.guidanceVelocity = CVECTOR(0.f);
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                    StormMetalMissileVfxContactFlash(pRS->GetNativeDevice(), &visualEnd.x, 2);
#endif
                    continue;
                }
                missile.interceptedVelocity = nuclearVelocity(missile, substepStartAge + (missile.age-substepStartAge)*interceptAt);
                missile.target = visualEnd;
                missile.intercepted = true; missile.guidedShip = 0;
                missile.guidanceVelocity = CVECTOR(0.f);
                stopMotorAudio(missile.audioMotorToken, 35);
                if (!missile.cluster) missile.split = false;
                if (missile.conventional && !missile.cluster && missile.warhead != PHONK_WARHEAD_KINETIC) {
                    surface = ImpactSurface::Air;
                    hit = interceptAt;
                }
                goto intercepted_missile;
            }
            const bool clusterRelease = release <= 1.f && (release < hit ||
                (release == 0.f && hit == 0.f && (surface == ImpactSurface::Water || surface == ImpactSurface::Land)));
            if (missile.interceptionFragment && (hit <= 1.f || missile.age >= missile.duration)) {
                const float impactAge = substepStartAge + (missile.age - substepStartAge) * std::clamp(hit, 0.f, 1.f);
                const CVECTOR entryVel = nuclearVelocity(missile, impactAge);
                if (!planning && !missile.boosterStage && hit <= 1.f &&
                    (surface == ImpactSurface::Water || surface == ImpactSurface::Land)) {
                    const bool isLand = surface == ImpactSurface::Land;
                    const auto impact = before + (after - before) * std::clamp(hit, 0.f, 1.f);
                    CVECTOR surfNormal = isLand ? surfaceNormal : CVECTOR(0.f, 1.f, 0.f);
                    if (!isLand && simulationSea) simulationSea->WaveXZ(impact.x, impact.z, &surfNormal);
                    const float dragVar = shotVariation(missile.shotId,
                        uint32_t(missile.submunitionVariant) + missile.waterRicochetCount * 17u, 0x6b2c91a3u);
                    const auto skip = evaluateWaterRicochet(
                        entryVel.x, entryVel.y, entryVel.z,
                        surfNormal.x, surfNormal.y, surfNormal.z,
                        PHONK_WARHEAD_KINETIC, missile.waterRicochetCount, dragVar, isLand);
                    if (skip.ricochet) {
                        ++missile.waterRicochetCount;
                        missile.launch = impact + surfNormal * .65f;
                        missile.initialVelocity = CVECTOR(skip.vx, skip.vy, skip.vz);
                        missile.age = 0.f;
                        missile.duration = 14.f;
                        missile.target = missile.launch + missile.initialVelocity * missile.duration +
                            CVECTOR(0.f, -0.5f * coastGravity(missile) * missile.duration * missile.duration, 0.f);
                        if (!isLand && simulationSea) simulationSea->StartImpactWave(impact.x, impact.z, 4.5f);
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                        if (isLand) {
                            StormMetalMissileVfxContactFlash(pRS->GetNativeDevice(), &impact.x, 3u);
                            const CVECTOR outDir(skip.vx, skip.vy, skip.vz);
                            const float outSpd = std::sqrt(std::max(1.f, ~outDir));
                            const CVECTOR sparkEnd = impact + (outDir * (1.f / outSpd)) * 9.f + surfNormal * 2.f;
                            StormMetalMissileVfxSegment(pRS->GetNativeDevice(), &impact.x, &sparkEnd.x, .20f, 4u);
                        } else {
                            const float spdSq = ~entryVel;
                            const CVECTOR splashDir = spdSq > 1.f ? !entryVel : CVECTOR(0.f, -1.f, 0.f);
                            const float fragSplash = std::clamp(std::sqrt(std::sqrt(std::max(1.f, spdSq)) / 420.f) * 1.45f, .95f, 2.8f);
                            StormMetalMissileWaterSplash(pRS->GetNativeDevice(), &impact.x, &splashDir.x, fragSplash);
                        }
#endif
                        missileSound(isLand ? "ball_land_hit" : "debris_splash", impact, isLand ? .85f : 1.f);
                        if (!sourceLive()) return;
                        continue;
                    }
                }
                missile.active = false;
                stopMotorAudio(missile.audioMotorToken, 35);
                const float impactSpeed = std::sqrt(~entryVel);
                const float damageFactor = std::isfinite(impactSpeed) && impactSpeed > 15.f ?
                    std::clamp((impactSpeed * impactSpeed) / (1300.f * 1300.f), .05f, 1.25f) : 0.f;
                if (hit <= 1.f) {
                    const auto impact = before + (after - before) * std::clamp(hit, 0.f, 1.f);
                    if (surface == ImpactSurface::Water) {
                        const float waveRad = missile.boosterStage ? 14.5f : 3.5f;
                        pSea->StartImpactWave(impact.x, impact.z, waveRad);
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                        const CVECTOR entryVel = nuclearVelocity(missile, impactAge);
                        const float spdSq = ~entryVel;
                        const CVECTOR splashDir = spdSq > 1.f ? !entryVel : CVECTOR(0.f, -1.f, 0.f);
                        const float splashScale = missile.boosterStage
                            ? std::clamp(2.8f + impactSpeed / 180.f, 3.2f, 5.4f)
                            : .75f;
                        StormMetalMissileWaterSplash(pRS->GetNativeDevice(), &impact.x, &splashDir.x, splashScale);
                        if (missile.boosterStage) {
                            const CVECTOR crownUp(0.f, 1.f, 0.f);
                            StormMetalMissileWaterSplash(pRS->GetNativeDevice(), &impact.x, &crownUp.x, splashScale * .85f);
                        }
#endif
                        missileSound(missile.boosterStage ? "phonk_missile_water_splash" : "debris_splash",
                                     impact, missile.boosterStage ? .95f : 1.f);
                    } else if (surface == ImpactSurface::Ship) {
                        missileSound("ball2bort", impact, .55f);
                    } else {
                        missileSound("ball_land_hit", impact, .55f);
                    }
                    if (!sourceLive()) return;
                }
                if (damageFactor > 0.f && fragmentHitShip && surface == ImpactSurface::Ship) {
                    auto *ship = static_cast<SHIP *>(core.GetEntityPointer(fragmentHitShip));
                    auto *target = ship ? ship->GetACharacter() : nullptr;
                    if (ship && ship->bMounted && !ship->isDead() && ATTRIBUTES::IsLive(target)) {
                        const bool hitOwner = sourceShip && fragmentHitShip == sourceId;
                        core.Event(hitOwner ? "SeaPhonk_InterceptConventionalDamage" : "SeaPhonk_ConventionalDamage",
                                   "alffll", target, missile.owner, damageFactor,
                                   conventionalMissileMultiplier(missile), int32_t(PHONK_WARHEAD_KINETIC), missile.surrenderEpoch);
                        if (!sourceLive()) return;
                    }
                }
                break;
            }
            if (missile.split && (clusterRelease || (!missile.cluster && hit > 1.f && missile.age >= missile.duration * .7f)))
            {
                const auto burstPosition = clusterRelease ? before + (after-before)*release : after;
                missileSound("phonk_missile_separation", burstPosition);
                if (!sourceLive()) return;

                if (isPayloadCarrier(missile) && (missile.manualFlight || missile.coasting || missile.intercepted)) {
                    const auto velocity = missile.intercepted ? missile.interceptedVelocity : nuclearVelocity(missile, missile.age);
                    const float height = std::max(0.f, burstPosition.y - pSea->WaveXZ(burstPosition.x, burstPosition.z));
                    const float time = std::clamp((velocity.y + std::sqrt(velocity.y*velocity.y + 19.62f*height)) / 9.81f, .05f, 3.f);
                    missile.target = burstPosition + velocity * time;
                    missile.target.y = pSea->WaveXZ(missile.target.x, missile.target.z);
                }
                if (missile.cluster && missile.shotId == state.cameraShot)
                    state.cameraTarget = burstPosition;
                auto heading = missile.target - missile.launch;
                heading.y = 0.f;
                if ((~heading) > .001f) heading = !heading;
                const CVECTOR side = missile.cluster ? heading : CVECTOR(-heading.z, 0.f, heading.x);
                CVECTOR releaseVelocity(0.f);
                if (isPayloadCarrier(missile) && !missile.intercepted) {
                    releaseVelocity = nuclearVelocity(missile, substepStartAge + (missile.age - substepStartAge) * release);
                    const CVECTOR flightHeading(releaseVelocity.x, 0.f, releaseVelocity.z);
                    if ((~flightHeading) > .001f) heading = !flightHeading;
                    else if ((~heading) <= .001f) heading = CVECTOR(1.f, 0.f, 0.f);
                }
                const bool terrainProjected = isPayloadCarrier(missile) && !missile.intercepted && releaseCheck.surfaceProjected;
                const auto clusterAim = terrainProjected
                    ? CVECTOR(releaseCheck.impactX, releaseCheck.impactY, releaseCheck.impactZ)
                    : (isPayloadCarrier(missile) && !missile.intercepted ?
                        clusterImpactAim(missile, burstPosition, releaseVelocity, pSea) : missile.target);
                float scatterTravel = 1.f;
                if (isPayloadCarrier(missile) && !missile.intercepted) {
                    if (terrainProjected && releaseCheck.fallTravel > .01f) {
                        scatterTravel = std::max(.05f, releaseCheck.fallTravel);
                    } else {
                        const float targetFloor = std::max(pSea->WaveXZ(clusterAim.x, clusterAim.z), clusterAim.y);
                        const float height = std::max(0.f, burstPosition.y - targetFloor);
                        scatterTravel = std::max(.05f, clusterFallTravel(height, releaseVelocity.y));
                    }
                }
                const CVECTOR relFwd = (~releaseVelocity) > 1.f ? !releaseVelocity : heading;
                CVECTOR perpAxis = relFwd ^ CVECTOR(0.f, 1.f, 0.f);
                if ((~perpAxis) < .001f) perpAxis = CVECTOR(-heading.z, 0.f, heading.x);
                else perpAxis = !perpAxis;
                const CVECTOR crossUp = !(perpAxis ^ relFwd);
                const float steepCliffBlend = terrainProjected ? std::clamp(1.f - std::abs(relFwd.y) * 1.8f, 0.f, 1.f) : 0.f;
                CVECTOR spreadAlongAxis = heading * (1.f - steepCliffBlend) + crossUp * steepCliffBlend;
                if ((~spreadAlongAxis) > .001f) spreadAlongAxis = !spreadAlongAxis; else spreadAlongAxis = heading;
                const float projImpactDist = terrainProjected ? std::sqrt(~(clusterAim - burstPosition)) : 0.f;
                const float terrainSpreadScale = (terrainProjected && projImpactDist > 1.f && projImpactDist < 140.f)
                    ? std::clamp(projImpactDist / 140.f, .45f, 1.f)
                    : 1.f;
                const size_t separatedBefore = separated.size();
                unsigned airburstCount = 0;
                for (unsigned index = 0; index < missile.warheadCount; ++index)
                {
                    const bool oreshnik = missile.type == missile::Type::Oreshnik;
                    float spreadAlong = 0.f, spreadSide = 0.f;
                    clusterPatternRadii(missile.type, missile.blastScale, spreadAlong, spreadSide);
                    spreadAlong *= terrainSpreadScale;
                    spreadSide *= terrainSpreadScale;
                    const float offset = missile.warheadCount > 1 ? 2.f * float(index) / float(missile.warheadCount - 1) - 1.f : 0.f;
                    auto target = missile.cluster ? clusterAim : missile.target + side * (180.f * offset);
                    const float baseAngle = 6.2831853f * shotVariation(missile.shotId, uint32_t(missile.owner), 0x3cf51719u);
                    const float vogelAngle = baseAngle + float(index) * 2.39996323f +
                        (shotVariation(missile.shotId, index ^ uint32_t(missile.owner), 0x9183ac15u) * 2.f - 1.f) * .14f;
                    const float vogelNominal = std::pow((float(index) + .35f) / float(std::max(1u, missile.warheadCount)), .60f);
                    const float vogelJitter = .92f + .16f * shotVariation(missile.shotId, index ^ uint32_t(missile.owner), 0x12834bc5u);
                    const float vogelRadius = std::clamp(vogelNominal * vogelJitter, 0.f, 1.f);
                    if (missile.cluster) {
                        // Balanced Vogel spiral centered on clusterAim so >=20% of the
                        // core target zone remains saturated even at rim aim dispersion.
                        target += spreadAlongAxis * (std::cos(vogelAngle) * vogelRadius * spreadAlong) +
                                  perpAxis * (std::sin(vogelAngle) * vogelRadius * spreadSide);
                    }
                    if (offset != 0.f && !missile.cluster) target.y = pSea->WaveXZ(target.x, target.z);
                    const float zStagger = shotVariation(missile.shotId, index ^ uint32_t(missile.owner), 0x41a7e29du) * 2.f - 1.f;
                    const CVECTOR childOrigin = missile.cluster
                        ? burstPosition + (perpAxis * std::cos(vogelAngle) + crossUp * std::sin(vogelAngle)) * (.45f + .65f * vogelRadius) +
                          relFwd * (zStagger * .75f)
                        : burstPosition;
                    auto child = missileTo(childOrigin, target, missile.owner, missile.type);
                    // Payload bodies start cold instead of cloning one bright
                    // streak for every child. Existing heat can build during descent.
                    if (missile.cluster) {
                        child.suppressReentryHeat = missile.intercepted;
                        if (!missile.intercepted) {
                            const float parentSpd = std::sqrt(~nuclearVelocity(missile, missile.age));
                            const float speedHeat = std::clamp((parentSpd - 450.f) / 1400.f, .25f, .95f);
                            child.visualHeat = std::max(missile.visualHeat * .92f, speedHeat);
                        }
                    }
                    child.initialVelocity = nuclearVelocity(missile, missile.age);
                    const float inheritedSpeed = std::sqrt(~child.initialVelocity);
                    const float carrierMeanSpeed = missile.nominalMeanSpeed;
                    if (std::isfinite(inheritedSpeed) && inheritedSpeed > 1.f)
                        child.duration = std::max(.25f, std::sqrt(~(target-burstPosition)) / (inheritedSpeed * (missile.cluster ? 1.05f : 1.f)));
                    if (missile.cluster) {
                        if (missile.intercepted) {
                            const CVECTOR perpendicular(-heading.z, 0.f, heading.x);
                            const float speed = std::sqrt(~missile.interceptedVelocity);
                            const float angle = 6.2831853f * shotVariation(missile.shotId, index ^ 0x9e3779b9u, 0xa3429bd1u);
                            const float radialSpread = .40f + .85f * shotVariation(missile.shotId, index, 0x9e1571adu);
                            const float retention = .30f + .45f * shotVariation(missile.shotId, index, 0x471a8f3bu);
                            const float minimumSpeed = std::isfinite(carrierMeanSpeed) ? std::max(0.f, carrierMeanSpeed) : 0.f;
                            const CVECTOR forward = std::isfinite(speed) && speed > .001f ? missile.interceptedVelocity * (1.f / speed) : heading;
                            const float ejectionSpeed = std::max(minimumSpeed * .65f, std::isfinite(speed) ? speed * retention : 0.f);
                            const auto up = !(forward ^ perpendicular);
                            child.initialVelocity = forward * ejectionSpeed +
                                (perpendicular * std::cos(angle) + up * std::sin(angle)) * (ejectionSpeed * radialSpread) + CVECTOR(0.f, -12.f, 0.f);
                            const float actualSpeed = std::sqrt(~child.initialVelocity);
                            if (actualSpeed > .001f && actualSpeed < minimumSpeed)
                                child.initialVelocity *= minimumSpeed / actualSpeed;
                            const float height = std::max(0.f, burstPosition.y - pSea->WaveXZ(burstPosition.x, burstPosition.z));
                            const float vy = child.initialVelocity.y;
                            const float dragFall = clusterFallSeconds(height, vy);
                            child.duration = std::clamp(dragFall + 2.5f, .5f, clusterPayloadMaxLife);
                            const float dragTravel = dragTravelTime(clusterAirDrag, child.duration);
                            child.target = burstPosition + child.initialVelocity * dragTravel +
                                CVECTOR(0.f, -9.81f * (child.duration - dragTravel) / clusterAirDrag, 0.f);
                        }
                        else if (missile.manualCluster) {
                            // True 3D conical/volumetric dispersion around the carrier velocity vector,
                            // capped in speed and lifetime so manual cluster payloads do not snipe across the map.
                            const float relSpeed = std::sqrt(~releaseVelocity);
                            const CVECTOR forward = relSpeed > 1.f ? releaseVelocity * (1.f / relSpeed) : heading;
                            CVECTOR right = forward ^ CVECTOR(0.f, 1.f, 0.f);
                            if ((~right) < .001f) right = forward ^ CVECTOR(1.f, 0.f, 0.f);
                            right = !right;
                            const CVECTOR upOrtho = !(right ^ forward);
                            const float axialJitter = .92f + .16f * shotVariation(missile.shotId, index ^ uint32_t(missile.owner), 0x734ac185u);
                            const float maxConeLateral = oreshnik ? 140.f : 95.f;
                            const float coneScale = std::clamp(relSpeed * .16f, 24.f, maxConeLateral);
                            const float radialFrac = (.25f + .75f * vogelRadius) * coneScale;
                            const CVECTOR lateral = (right * std::cos(vogelAngle) + upOrtho * std::sin(vogelAngle)) * radialFrac;
                            child.initialVelocity = forward * (relSpeed * axialJitter) + lateral + CVECTOR(0.f, -8.f, 0.f);
                        }
                        else {
                            // Retain carrier momentum for every intact release while
                            // preserving the full Vogel coverage width.
                            CVECTOR impulse = spreadAlongAxis * (std::cos(vogelAngle) * vogelRadius * spreadAlong / scatterTravel) +
                                              perpAxis * (std::sin(vogelAngle) * vogelRadius * spreadSide / scatterTravel);
                            const float baseLimit = 100.f + .45f * std::sqrt(~releaseVelocity);
                            const float maxLimit = 260.f + .80f * std::sqrt(~releaseVelocity);
                            CVECTOR centerCorrection(0.f);
                            if (!missile.manualFlight && !missile.coasting)
                                centerCorrection = CVECTOR((clusterAim.x-burstPosition.x)/scatterTravel-releaseVelocity.x, 0.f,
                                                          (clusterAim.z-burstPosition.z)/scatterTravel-releaseVelocity.z);
                            const float correctionSpeed = std::sqrt(~centerCorrection);
                            if (correctionSpeed > maxLimit) centerCorrection *= maxLimit / correctionSpeed;
                            const float clampedCorrection = std::sqrt(~centerCorrection);
                            const float outerSpeed = std::max(spreadAlong, spreadSide) / scatterTravel;
                            const float patternLimit = std::min(maxLimit, std::max(baseLimit, clampedCorrection + outerSpeed));
                            const float scatterLimit = std::max(outerSpeed * .65f, patternLimit - clampedCorrection);
                            if (outerSpeed > scatterLimit && outerSpeed > .001f) impulse *= scatterLimit / outerSpeed;
                            child.initialVelocity = releaseVelocity + centerCorrection + impulse;
                            const float speedJitter = .97f + .06f * shotVariation(missile.shotId, index ^ uint32_t(missile.owner), 0x51a9d317u);
                            child.initialVelocity.x *= speedJitter;
                            child.initialVelocity.z *= speedJitter;
                            const float relSpeed = std::sqrt(std::max(1.f, ~releaseVelocity));
                            const float fan = shotVariation(missile.shotId, index ^ uint32_t(missile.owner), 0x734ac185u) * 2.f - 1.f;
                            const float orthoCone = std::clamp(relSpeed * .055f, 18.f, 58.f) * (.35f + .65f * vogelRadius);
                            const float axialCone = std::clamp(relSpeed * .035f, 10.f, 42.f);
                            child.initialVelocity += crossUp * (fan * orthoCone) + relFwd * (zStagger * axialCone);
                        }
                    }
                    child.continueVelocity = true;
                    child.stageSeparated = true;
                    child.stage2Ignited = true;
                    if (missile.cluster) {
                        const float dragVar = shotVariation(missile.shotId, index ^ uint32_t(missile.owner), 0x9b4f21c3u);
                        if (missile.manualCluster) {
                            const float childSpeed = std::sqrt(~child.initialVelocity);
                            const float waveDragScale = childSpeed > 343.f ? 1.15f : 1.f;
                            child.customAirDrag = (.18f + .08f * dragVar) * waveDragScale;
                            const float lifeVar = shotVariation(missile.shotId, index ^ uint32_t(missile.owner), 0x4e7a13c9u);
                            child.duration = 6.0f + 4.0f * lifeVar;
                        } else {
                            const float childSpeed = std::sqrt(~child.initialVelocity);
                            const float waveDragScale = childSpeed > 343.f ? 1.05f : 1.f;
                            child.customAirDrag = (clusterAirDrag * (.875f + .25f * dragVar)) * waveDragScale;
                            const float targetFloor = std::max(pSea->WaveXZ(burstPosition.x, burstPosition.z), target.y);
                            const float height = std::max(0.f, burstPosition.y - targetFloor);
                            child.duration = std::clamp(std::max(clusterFallSeconds(height, child.initialVelocity.y) + 3.0f, 4.5f),
                                                        4.5f, clusterPayloadMaxLife);
                        }
                        if (clusterRelease) {
                            const float rem = std::max(0.f, (1.f - release) * (missile.age - substepStartAge));
                            child.age = std::min(rem, child.duration * .25f);
                        }
                    }
                    child.yield = missile.yield;
                    child.conventional = missile.conventional;
                    child.cluster = missile.cluster;
                    child.manualCluster = missile.manualCluster && !missile.intercepted;
                    child.warhead = missile.warhead;
                    child.tandemChild = false;
                    child.split = false;
                    child.warheadCount = 1;
                    child.submunitionVariant = uint8_t(index);
                    child.shotId = missile.shotId;
                    child.damageScale = missile.damageScale;
                    child.blastScale = missile.blastScale;
                    child.flightElapsed = std::max(.35f, missile.flightElapsed);
                    child.surrenderEpoch = missile.surrenderEpoch;
                    // A hit can detonate some submunitions immediately. Keep
                    // the rest ballistic and cap same-frame blast work.
                    if (missile.cluster && missile.intercepted && airburstCount < 5 &&
                        shotVariation(missile.shotId, index ^ uint32_t(missile.owner), 0xe268a5b9u) < .22f) {
                        ++airburstCount;
                        child.intercepted = true;
                        child.interceptedVelocity = child.initialVelocity;
                        const float speed = std::sqrt(~child.initialVelocity);
                        const float distance = 1.f + 7.f * shotVariation(missile.shotId, index, 0x7c159e37u);
                        child.target = burstPosition + (speed > .001f ? child.initialVelocity * (distance / speed) : CVECTOR(0.f));
                    }
                    separated.push_back(child);
                }
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                // One visual-only flash at carrier separation; impact sounds
                // continue to use the existing shared cooldown.
                if (missile.cluster && separated.size() > separatedBefore)
                    StormMetalMissileVfxContactFlash(pRS->GetNativeDevice(), &burstPosition.x, 2);
#else
                (void)separatedBefore;
#endif
                if (!(missile.intercepted && missile.conventional)) {
                    if (missile.shotId == state.cameraShot && !isClusterSubmunition(missile)) {
                        state.cameraPosition = burstPosition;
                        state.cameraTarget = burstPosition;
                    }
                    missile.active = false;
                    stopMotorAudio(missile.audioMotorToken, 35);
                    break;
                }
                // An intercepted cluster carrier can still detonate locally;
                // its surviving submunitions keep their independent motion.
                missile.split = false;
            }
            // Targeted cluster submunitions must descend all the way to sea/land/forts
            // (bounded by child.duration) rather than midair-detonating when drag slows
            // them below 45 m/s. Only manual air-releases retain a low stall cutoff.
            const float stallFloor = 18.f;
            const float stallFrac = .012f;
            const float stallSq = std::max(stallFloor * stallFloor, stallFrac * ~missile.initialVelocity);
            const bool submunitionStalled = isBallisticSubmunition(missile) && missile.manualCluster && !missile.intercepted &&
                hit > 1.f && missile.age >= 2.0f && ~nuclearVelocity(missile, missile.age) < stallSq;
            if (hit > 1.f && missile.age < missile.duration && !submunitionStalled) continue;
            if (hit > 1.f && (isBallisticSubmunition(missile) || missile.waterPlunging) && !missile.intercepted) {
                // Self-detonate when water plunge fuse expires or ballistic submunition times out.
                hit = 1.f;
                surface = missile.waterPlunging ? ImpactSurface::Water : ImpactSurface::Air;
            }
            if (hit > 1.f && !missile.intercepted && !missile.coasting && !missile.waterPlunging) {
                const auto velocity = nuclearVelocity(missile, missile.age);
                missile.launch = after;
                missile.initialVelocity = velocity;
                missile.manualFlight = false;
                missile.virtualSkyTarget = false;
                missile.coasting = true;
                missile.flameSputterDuration = missile.type == missile::Type::Kalibr ? .75f : .85f;
                missile.flameSputterRemaining = missile.flameSputterDuration;
                stopMotorAudio(missile.audioMotorToken, 420);
                missile.continueVelocity = true;
                if (!missile.cluster) missile.split = false;
                missile.age = 0.f;
                missile.duration = 45.f;
                missile.target = missile.launch + missile.initialVelocity * missile.duration +
                    CVECTOR(0.f, -0.5f * coastGravity(missile) * missile.duration * missile.duration, 0.f);
                continue;
            }
            if (hit > 1.f && missile.coasting && !missile.intercepted) {
                // Keep live/manually-tracked unpowered missiles flying until real impact instead of vanishing mid-air.
                const float seaFloorY = pSea ? pSea->WaveXZ(after.x, after.z) : 0.f;
                if (!missile.interceptionFragment && !missile.boosterStage && after.y > seaFloorY - 2.f && missile.flightElapsed < 180.f) {
                    const auto coastVel = nuclearVelocity(missile, missile.age);
                    missile.launch = after;
                    missile.initialVelocity = coastVel;
                    missile.age = 0.f;
                    missile.duration = 45.f;
                    missile.target = missile.launch + missile.initialVelocity * missile.duration +
                        CVECTOR(0.f, -0.5f * coastGravity(missile) * missile.duration * missile.duration, 0.f);
                    continue;
                }
                if (missile.shotId == state.cameraShot && !isClusterSubmunition(missile)) {
                    const CVECTOR endPos = nuclearPosition(missile, missile.age);
                    state.cameraPosition = endPos;
                    state.cameraTarget = endPos;
                }
                missile.active = false;
                stopMotorAudio(missile.audioMotorToken, 35);
                break;
            }
            auto impact = hit <= 1.f ? before + (after - before) * hit : missile.target;
            if (!planning && !missile.intercepted && !missile.interceptionFragment &&
                !missile.waterPlunging && hit <= 1.f && surface == ImpactSurface::Land) {
                const float impAge = substepStartAge + (missile.age - substepStartAge) * std::clamp(hit, 0.f, 1.f);
                const CVECTOR entryVel = missile.manualFlight ? missile.manualVelocity : nuclearVelocity(missile, impAge);
                const float dragVar = shotVariation(missile.shotId,
                    uint32_t(missile.submunitionVariant) + missile.waterRicochetCount * 17u, 0x6b2c91a3u);
                const auto skip = evaluateWaterRicochet(
                    entryVel.x, entryVel.y, entryVel.z,
                    surfaceNormal.x, surfaceNormal.y, surfaceNormal.z,
                    missile.warhead, missile.waterRicochetCount, dragVar, true);
                if (skip.ricochet) {
                    ++missile.waterRicochetCount;
                    missile.waterDentHits = std::min<uint8_t>(3u, missile.waterDentHits + std::max<uint8_t>(1u, skip.damageHits));
                    missile.flameSputterDuration = .85f;
                    missile.flameSputterRemaining = .85f;
                    missile.launch = impact + surfaceNormal * .85f;
                    missile.initialVelocity = CVECTOR(skip.vx, skip.vy, skip.vz);
                    missile.manualFlight = false;
                    missile.virtualSkyTarget = false;
                    missile.coasting = true;
                    missile.continueVelocity = true;
                    missile.hasGuidanceClock = false;
                    missile.seeker = false;
                    missile.guidedShip = 0;
                    missile.split = false;
                    missile.age = 0.f;
                    missile.duration = 18.f;
                    missile.target = missile.launch + missile.initialVelocity * missile.duration +
                        CVECTOR(0.f, -0.5f * coastGravity(missile) * missile.duration * missile.duration, 0.f);
                    stopMotorAudio(missile.audioMotorToken, 420);
                    const CVECTOR outDir(skip.vx, skip.vy, skip.vz);
                    const float outSpeed = std::sqrt(std::max(1.f, ~outDir));
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                    StormMetalMissileVfxContactFlash(pRS->GetNativeDevice(), &impact.x, 3u);
                    const CVECTOR sparkEnd = impact + (outDir * (1.f / outSpeed)) * 14.f + surfaceNormal * 3.f;
                    StormMetalMissileVfxSegment(pRS->GetNativeDevice(), &impact.x, &sparkEnd.x, .26f, 4u);
#endif
                    missileSound("ball_land_hit", impact);
                    if (missile.shotId == state.cameraShot && !isClusterSubmunition(missile)) {
                        state.cameraPosition = missile.launch;
                        state.cameraTarget = missile.launch + (outDir * (1.f / outSpeed)) * 25.f;
                        state.cameraAfterImpact = 1.5f;
                    }
                    if (!sourceLive()) return;
                    continue;
                }
            }
            if (!planning && !missile.intercepted && !missile.interceptionFragment &&
                !missile.waterPlunging && hit <= 1.f && surface == ImpactSurface::Water) {
                const float impAge = substepStartAge + (missile.age - substepStartAge) * std::clamp(hit, 0.f, 1.f);
                const CVECTOR entryVel = missile.manualFlight ? missile.manualVelocity : nuclearVelocity(missile, impAge);
                CVECTOR waveNormal(0.f, 1.f, 0.f);
                if (simulationSea) simulationSea->WaveXZ(impact.x, impact.z, &waveNormal);
                const float dragVar = shotVariation(missile.shotId,
                    uint32_t(missile.submunitionVariant) + missile.waterRicochetCount * 17u, 0x6b2c91a3u);
                const auto skip = evaluateWaterRicochet(
                    entryVel.x, entryVel.y, entryVel.z,
                    waveNormal.x, waveNormal.y, waveNormal.z,
                    missile.warhead, missile.waterRicochetCount, dragVar);
                if (skip.ricochet) {
                    const float radiusHint = missile.conventional ? std::max(16.f, missile.blastScale * 24.f) : std::max(32.f, missile.yield.radius * .25f);
                    ++missile.waterRicochetCount;
                    missile.waterDentHits = std::min<uint8_t>(3u, missile.waterDentHits + std::max<uint8_t>(1u, skip.damageHits));
                    missile.flameSputterDuration = .85f;
                    missile.flameSputterRemaining = .85f;
                    missile.launch = impact + CVECTOR(0.f, .65f, 0.f);
                    missile.initialVelocity = CVECTOR(skip.vx, skip.vy, skip.vz);
                    // Switch cleanly out of straight-line manual mode into curved ballistic
                    // coasting (gravity + air drag), while steer() still allows light fin trim.
                    missile.manualFlight = false;
                    missile.virtualSkyTarget = false;
                    missile.coasting = true;
                    missile.continueVelocity = true;
                    missile.hasGuidanceClock = false;
                    missile.seeker = false;
                    missile.guidedShip = 0;
                    missile.split = false;
                    missile.age = 0.f;
                    missile.duration = 18.f;
                    missile.target = missile.launch + missile.initialVelocity * missile.duration +
                        CVECTOR(0.f, -0.5f * coastGravity(missile) * missile.duration * missile.duration, 0.f);
                    stopMotorAudio(missile.audioMotorToken, 420);
                    if (simulationSea)
                        simulationSea->StartImpactWave(impact.x, impact.z, std::clamp(radiusHint * .48f, 5.f, 16.f));
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                    const float entrySpeed = std::sqrt(std::max(1.f, ~entryVel));
                    const CVECTOR entryDir = entryVel * (1.f / entrySpeed);
                    const float splashScale = std::clamp((radiusHint / 13.f) * std::clamp(std::sqrt(entrySpeed / 520.f), .95f, 2.0f), 2.0f, 4.8f);
                    StormMetalMissileWaterSplash(pRS->GetNativeDevice(), &impact.x, &entryDir.x, splashScale);
                    const CVECTOR crownUp(0.f, 1.f, 0.f);
                    StormMetalMissileWaterSplash(pRS->GetNativeDevice(), &impact.x, &crownUp.x, splashScale * .75f);
                    StormMetalMissileVfxContactFlash(pRS->GetNativeDevice(), &impact.x, 3u);
                    const CVECTOR outDir(skip.vx, skip.vy, skip.vz);
                    const float outSpeed = std::sqrt(std::max(1.f, ~outDir));
                    const CVECTOR sparkEnd = impact + (outDir * (1.f / outSpeed)) * 12.f + CVECTOR(0.f, 3.5f, 0.f);
                    StormMetalMissileVfxSegment(pRS->GetNativeDevice(), &impact.x, &sparkEnd.x, .24f, 4u);
#endif
                    core.Event("SeaPhonk_ClusterFlame", "fffl", impact.x, impact.y, impact.z, 2);
                    missileSound("phonk_missile_water_splash", impact);
                    if (missile.shotId == state.cameraShot && !isClusterSubmunition(missile)) {
                        const CVECTOR camOut(skip.vx, skip.vy, skip.vz);
                        const float camSpd = std::sqrt(std::max(1.f, ~camOut));
                        state.cameraPosition = missile.launch;
                        state.cameraTarget = missile.launch + (camOut * (1.f / camSpd)) * 25.f;
                        state.cameraAfterImpact = std::max(state.cameraAfterImpact, 1.5f);
                    }
                    if (!sourceLive()) return;
                    continue;
                }
                if (skip.shattered) {
                    missile.damageHits = std::min<uint8_t>(3u, missile.damageHits + std::max<uint8_t>(2u, skip.damageHits));
                }
                // Pure kinetic penetrators have no explosive charge: on a non-ricochet water entry,
                // produce a clean hydrodynamic splash + wave and sink without an explosive fireball.
                if (missile.conventional && missile.warhead == PHONK_WARHEAD_KINETIC) {
                    const float entrySpeed = std::sqrt(std::max(1.f, ~entryVel));
                    const CVECTOR entryDir = entryVel * (1.f / entrySpeed);
                    const float sizeMul = std::clamp(missilePayloadScale(missile.type) * .85f, .75f, 2.4f);
                    const float splashScale = std::clamp(std::sqrt(entrySpeed / 420.f) * 2.4f * sizeMul, 1.8f, 8.5f);
                    if (simulationSea)
                        simulationSea->StartImpactWave(impact.x, impact.z, std::clamp(splashScale * 2.6f, 6.f, 20.f));
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                    StormMetalMissileWaterSplash(pRS->GetNativeDevice(), &impact.x, &entryDir.x, splashScale);
                    const CVECTOR crownUp(0.f, 1.f, 0.f);
                    StormMetalMissileWaterSplash(pRS->GetNativeDevice(), &impact.x, &crownUp.x, splashScale * .75f);
#endif
                    missileSound("phonk_missile_water_splash", impact);
                    stopMotorAudio(missile.audioMotorToken, 80);
                    missile.active = false;
                    if (missile.shotId == state.cameraShot) {
                        state.cameraPosition = impact;
                        state.cameraTarget = impact;
                        state.cameraAfterImpact = 1.5f;
                    }
                    if (!sourceLive()) return;
                    continue;
                }
                const bool heavyPenetrator = !missile.conventional ||
                    missile.warhead == PHONK_WARHEAD_TANDEM ||
                    missile.warhead == PHONK_WARHEAD_THERMOBARIC ||
                    missile.type == missile::Type::Kinzhal ||
                    missile.type == missile::Type::Zircon ||
                    missile.type == missile::Type::Oreshnik;
                const float entrySpeedSq = ~entryVel;
                const CVECTOR entryUnit = entrySpeedSq > 1.f ? !entryVel : CVECTOR(0.f, -1.f, 0.f);
                const float cosIncidence = std::clamp(-(entryUnit | waveNormal), 0.f, 1.f);
                // Proximity/contact-fuzed AA rounds and steep high-sensitivity HE impacts detonate
                // immediately on the water surface; oblique entries and delayed-fuze penetrators plunge.
                const bool contactSurfaceBurst = missile::isAirDefense(missile.type) ||
                    (!heavyPenetrator && cosIncidence > .88f && entrySpeedSq > 620.f * 620.f);
                const float plungeRoll = shotVariation(missile.shotId, uint32_t(missile.submunitionVariant) + 1u, 0x3a91c7d5u);
                const float plungeChance = heavyPenetrator
                    ? std::clamp(.82f - .16f * cosIncidence, .62f, .86f)
                    : std::clamp(.68f - .28f * cosIncidence, .35f, .68f);
                const bool shouldPlunge = !skip.shattered && !contactSurfaceBurst && (plungeRoll < plungeChance);
                if (shouldPlunge) {
                    const float radiusHint = missile.conventional
                        ? conventionalMissileRadius(missile.type, isBallisticSubmunition(missile), missile.warhead) * missile.blastScale
                        : missile.yield.radius;
                    const float tntKg = !missile.conventional
                        ? 8000.f * float(std::max(1u, missile.yield.tier))
                        : missile::isAirDefense(missile.type)
                            ? 28.f
                            : (missilePayloadScale(missile.type) * warheadBaseTntKg(missile.warhead, isBallisticSubmunition(missile)) * missile.blastScale);
                    const float chargeNorm = std::clamp(
                        (std::log2(std::max(15.f, tntKg)) - std::log2(18.f)) / (std::log2(8000.f) - std::log2(18.f)),
                        0.f, 1.f);
                    const float depthVar = shotVariation(missile.shotId, uint32_t(missile.submunitionVariant) + 3u, 0x71e49a21u);
                    const float minFuse = .035f + .055f * chargeNorm;
                    const float maxFuse = .095f + .185f * chargeNorm;
                    const float plungeFuse = (minFuse + (maxFuse - minFuse) * depthVar) * (missile.warhead == PHONK_WARHEAD_TANDEM ? .45f : 1.f);
                    const float speedDamp = heavyPenetrator ? .48f : .36f;
                    const CVECTOR plungeVel(entryVel.x * (speedDamp * .72f),
                                            std::clamp(entryVel.y * speedDamp, -85.f, heavyPenetrator ? -18.f : -12.f),
                                            entryVel.z * (speedDamp * .72f));
                    const float entryFloor = storm_metal::oceanFloorHeight(impact.x, impact.z);
                    if (impact.y > entryFloor + 1.5f) {
                        missile.waterPlunging = true;
                        missile.launchedUnderwater = false;
                        missile.waterEntryDepth = impact.y;
                        missile.launch = impact;
                        missile.initialVelocity = plungeVel;
                        missile.manualFlight = false;
                        missile.coasting = false;
                        missile.continueVelocity = false;
                        missile.kinzhalReplanned = false;
                        missile.hasGuidanceClock = false;
                        missile.seeker = false;
                        missile.guidedShip = 0;
                        missile.split = false;
                        missile.age = 0.f;
                        missile.duration = plungeFuse;
                        missile.visualHeat = std::min(missile.visualHeat, .20f);
                        const CVECTOR plungeDir = (~plungeVel) > .01f ? !plungeVel : CVECTOR(0.f, -1.f, 0.f);
                        missile.target = impact + plungeDir * std::max(8.f, std::sqrt(~plungeVel) * plungeFuse);
                        stopMotorAudio(missile.audioMotorToken, 35);
                        if (simulationSea) {
                            simulationSea->StartImpactWave(impact.x, impact.z, std::clamp(radiusHint * .45f, 4.f, 16.f));
                        }
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                        const float entrySpeed = std::sqrt(std::max(0.f, entrySpeedSq));
                        const float sizeMul = std::clamp(missilePayloadScale(missile.type) * .85f, .75f, 2.4f);
                        const float entrySplashScale = std::clamp((radiusHint / 16.f) * std::clamp(std::sqrt(entrySpeed / 500.f), .85f, 2.2f) * sizeMul, 1.2f, 6.5f);
                        StormMetalMissileWaterSplash(pRS->GetNativeDevice(), &impact.x, &entryUnit.x, entrySplashScale);
                        const CVECTOR crownUp(0.f, 1.f, 0.f);
                        StormMetalMissileWaterSplash(pRS->GetNativeDevice(), &impact.x, &crownUp.x, entrySplashScale * .78f);
#endif
                        missileSound("phonk_missile_water_splash", impact);
                        if (missile.shotId == state.cameraShot && !isClusterSubmunition(missile)) {
                            state.cameraPosition = impact;
                            state.cameraTarget = impact + plungeDir * 14.f;
                            state.cameraAfterImpact = std::max(state.cameraAfterImpact, 1.5f);
                        }
                        if (!sourceLive()) return;
                        continue;
                    }
                }
            }
            const bool fromWaterPlunge = missile.waterPlunging;
            const float waveAtImpact = simulationSea ? simulationSea->WaveXZ(impact.x, impact.z) : 0.f;
            const float subDepth = (fromWaterPlunge || surface == ImpactSurface::Water)
                ? std::max(0.f, waveAtImpact - impact.y)
                : 0.f;
            const bool underwaterBlast = fromWaterPlunge && subDepth > .35f;
            missile.active = false;
            stopMotorAudio(missile.audioMotorToken, 35);
            if (missile.shotId == state.cameraShot && !isClusterSubmunition(missile)) {
                state.cameraPosition = impact;
                state.cameraTarget = impact;
            }
            // Register the audible contact at the same point as the visible
            // hit, before synchronous damage/VFX callbacks can retire its owner.
            if (underwaterBlast) {
                missileSound("phonk_water_payload_impact", impact, .95f);
                if (!sourceLive()) return;
                if (!isBallisticSubmunition(missile) && !missile.interceptionFragment) {
                    const auto waterCue = std::string("water_") + missileImpactSound(missile.type);
                    missileSound(waterCue.c_str(), impact, .55f);
                }
            } else if (surface == ImpactSurface::Water) {
                if (isBallisticSubmunition(missile) || missile.interceptionFragment)
                    missileSound("phonk_water_payload_impact", impact);
                else {
                    const auto waterCue = std::string("water_") + missileImpactSound(missile.type);
                    missileSound(waterCue.c_str(), impact);
                    if (!sourceLive()) return;
                    missileSound("phonk_missile_water_splash", impact);
                }
            } else if (missile.conventional && missile.warhead == PHONK_WARHEAD_KINETIC) {
                missileSound("phonk_missile_intercept_hit", impact);
            } else missileSound(missileImpactSound(missile.type), impact);
            if (!sourceLive()) return;
            const auto annihilateMissilesInBlast = [&](const CVECTOR &blastCenter, float killRadius, const NuclearMissile *originMissile) {
                if (planning || !std::isfinite(killRadius) || killRadius <= 0.f) return;
                const float killRadiusSq = killRadius * killRadius;
                const uint32_t originShot = originMissile ? originMissile->shotId : 0u;
                const int32_t originOwner = originMissile ? originMissile->owner : -1;
                const bool originFromCluster = originMissile && (isBallisticSubmunition(*originMissile) || originMissile->tandemChild);
                auto strikeList = [&](std::vector<NuclearMissile> &list) {
                    for (auto &other : list) {
                        if (&other == originMissile || !other.active || other.intercepted || other.interceptionFragment) continue;
                        if (originFromCluster && other.shotId == originShot && other.owner == originOwner &&
                            (isBallisticSubmunition(other) || other.tandemChild))
                            continue;
                        const CVECTOR otherPos = nuclearPosition(other, other.age);
                        const float dx = otherPos.x - blastCenter.x;
                        const float dy = otherPos.y - blastCenter.y;
                        const float dz = otherPos.z - blastCenter.z;
                        const float distSq = dx * dx + dy * dy + dz * dz;
                        if (distSq > killRadiusSq) continue;
                        // Propagate sympathetic detonation with blast-front travel time
                        // plus a minimum fuse stagger so tight missile salvos detonate
                        // as a sequential chain reaction rather than all in one frame.
                        const float dist = std::sqrt(distSq);
                        const bool nuclearOrigin = !originMissile || !originMissile->conventional;
                        const float baseDelay = nuclearOrigin ? .11f : .07f;
                        const float shockSpeed = nuclearOrigin ? 520.f : 420.f;
                        const float maxSpread = nuclearOrigin ? .045f : .025f;
                        const float stagger = maxSpread * shotVariation(other.shotId,
                            uint32_t(other.submunitionVariant) ^ uint32_t(other.owner) ^ originShot, 0x8d4c3e21u);
                        const float delay = baseDelay + dist / shockSpeed + stagger;
                        if (other.chainDetonationTimer < 0.f || delay < other.chainDetonationTimer)
                            other.chainDetonationTimer = delay;
                    }
                };
                for (const auto id : shipPool) {
                    auto *ship = static_cast<SHIP *>(core.GetEntityPointer(id));
                    if (ship && ship->bMounted) strikeList(ship->phonkOrdnance.missiles);
                }
                if (AIFort::pAIFort) {
                    for (unsigned n = 0; n < AIFort::pAIFort->GetNumForts(); ++n) {
                        auto *otherFort = AIFort::pAIFort->GetFort(n);
                        if (auto *otherState = otherFort ? otherFort->GetPhonkOrdnance() : nullptr)
                            strikeList(otherState->missiles);
                    }
                }
            };
            if (missile.conventional)
            {
                const bool submunition = isBallisticSubmunition(missile);
                const bool unsplitClusterHE = missile.cluster && !submunition && !missile.intercepted;
                const float radius = conventionalMissileRadius(missile.type, submunition,
                    unsplitClusterHE ? 1u : missile.warhead) * missile.blastScale;
                if (!missile.intercepted && (surface == ImpactSurface::Water || underwaterBlast)) {
                    const float waveRadius = underwaterBlast
                        ? radius * std::clamp(1.30f + subDepth * .045f, 1.30f, 1.65f)
                        : radius;
                    simulationSea->StartImpactWave(impact.x, impact.z, waveRadius);
                }
                // GOOD_BOMBS is the unscaled ammo value. A close-range 48 lb
                // cannon bomb uses 12 times that value; keep missile hits at
                // roughly 4x/6x that reference, before armour and perks.
                // Player-fired AA missiles share the unified interceptor splash (24.f, >=14m).
                const bool airDefWarhead = missile::isAirDefense(missile.type);
                const float blastRadius = airDefWarhead ? std::max(14.f, radius) : radius;
                annihilateMissilesInBlast(impact, blastRadius * (1.f - 0.70710678f), &missile);
                const float bombMultiplier = airDefWarhead ? 24.f * missile.damageScale : conventionalMissileMultiplier(missile);
                {
                    if (pIsland) pIsland->BlastWorldWeapon(impact, blastRadius, missile.owner);
                    if (!sourceLive()) return;
                    if (AIFort::pAIFort) {
                        auto *fortContext = pSea->AttributesPointer->VerifyAttributeClass("Phonk");
                        const float previousRadius = fortContext->GetAttributeAsFloat("FortMissileRadius", 0.f);
                        const float previousMultiplier = fortContext->GetAttributeAsFloat("FortMissileMultiplier", 0.f);
                        const float fortBlastRadius = (!airDefWarhead && missile.warhead == PHONK_WARHEAD_KINETIC)
                            ? std::max(blastRadius, missile.type == missile::Type::Oreshnik ? 22.f : 14.f)
                            : blastRadius;
                        fortContext->SetAttributeUseFloat("FortMissileRadius", fortBlastRadius);
                        fortContext->SetAttributeUseFloat("FortMissileMultiplier",
                            bombMultiplier * (!airDefWarhead && missile.warhead == PHONK_WARHEAD_TANDEM ? 1.45f : 1.f));
                        auto point = impact;
                        AIFort::pAIFort->AddFortHit(missile.owner, point, fortBlastRadius, nullptr, true, nullptr);
                        if (!seaLive()) return;
                        fortContext = pSea->AttributesPointer->VerifyAttributeClass("Phonk");
                        fortContext->SetAttributeUseFloat("FortMissileRadius", previousRadius);
                        fortContext->SetAttributeUseFloat("FortMissileMultiplier", previousMultiplier);
                    }
                    if (!sourceLive()) return;
                    if (!airDefWarhead) storm::ship::debris::Blast(impact, blastRadius);
                    const CVECTOR incomingStepAxis = missile.intercepted ? missile.interceptedVelocity : (after - before);
                    const auto damageWarhead = (airDefWarhead || missile.warhead == 1 || unsplitClusterHE) ? 3u : missile.warhead;
                    const bool allowOwnerSplash = missile.intercepted || missile.flightElapsed >= .35f;
                    BlastSplashParams splashParams{};
                    splashParams.impact = impact;
                    splashParams.radius = blastRadius;
                    splashParams.bombMultiplier = bombMultiplier;
                    splashParams.damageWarhead = damageWarhead;
                    splashParams.owner = missile.owner;
                    splashParams.surrenderEpoch = missile.surrenderEpoch;
                    splashParams.allowOwner = allowOwnerSplash;
                    splashParams.interceptedEvent = allowOwnerSplash;
                    splashParams.cumulative = !airDefWarhead && missile.warhead == PHONK_WARHEAD_TANDEM && !missile.intercepted;
                    splashParams.kinetic = !airDefWarhead && (missile.warhead == PHONK_WARHEAD_KINETIC || (submunition && missile.type == missile::Type::Oreshnik)) && !missile.intercepted;
                    splashParams.thermobaric = !airDefWarhead && missile.warhead == PHONK_WARHEAD_THERMOBARIC && !missile.intercepted;
                    splashParams.oreshnikShove = missile.type == missile::Type::Oreshnik;
                    splashParams.allowIgnite = !airDefWarhead && (missile.cluster || missile.warhead == 4 ||
                        missile.warhead == PHONK_WARHEAD_THERMOBARIC || (missile.warhead == PHONK_WARHEAD_TANDEM && !missile.intercepted));
                    splashParams.unsplitClusterHE = unsplitClusterHE;
                    splashParams.isCluster = missile.cluster;
                    splashParams.directHitShip = surface == ImpactSurface::Ship ? fragmentHitShip : 0;
                    splashParams.incomingStepAxis = incomingStepAxis;
                    if (!ApplyPhonkBlastSplash(splashParams, sourceShip, sourceId, pIsland, receivers, sourceLive)) return;
                }
                {
                    bool rendered = false;
                    CVECTOR visualImpact = impact;
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                    if (missile.intercepted || hit <= 1.f || surface != ImpactSurface::Other) {
                        const uint32_t fxVariant = uint32_t(missile.submunitionVariant) + 1u;
                        const float sizeVar = (.78f + .44f * shotVariation(missile.shotId, fxVariant, 0x4b1d92f3u)) *
                                              (.90f + .20f * shotVariation(missile.shotId, fxVariant ^ uint32_t(missile.owner), 0x8f2c71a5u));
                        auto direction = missile.intercepted ? missile.interceptedVelocity : after-before;
                        if ((~direction) < .001f) direction = CVECTOR(0.f,-1.f,0.f);
                        else direction = !direction;
                        if (missile.warhead != PHONK_WARHEAD_TANDEM || missile.intercepted) {
                            const float tiltA = (shotVariation(missile.shotId, fxVariant, 0x71e49a21u) * 2.f - 1.f) * .30f;
                            const float tiltB = (shotVariation(missile.shotId, fxVariant, 0x9c3b2017u) * 2.f - 1.f) * .30f;
                            direction = !(direction + CVECTOR(tiltA, 0.f, tiltB));
                        }
                        float visualRadius = submunition
                            ? std::clamp(radius * .58f, 5.5f, 22.f)
                            : surface == ImpactSurface::Air && missile.warhead != PHONK_WARHEAD_TANDEM
                            ? std::clamp(radius * .45f, 9.f, 22.f)
                            : missile.type == missile::Type::Oreshnik
                            ? (missile.warhead == PHONK_WARHEAD_TANDEM ? std::clamp(radius * .85f, 28.f, 44.f) : std::clamp(radius * .32f, 36.f, 60.f))
                            : std::clamp(radius * .58f, 10.f, 32.f);
                        visualRadius *= sizeVar;
                        if (underwaterBlast) {
                            visualRadius *= std::clamp(1.f - subDepth * .10f, .24f, .82f);
                        }
                        if (surface == ImpactSurface::Ship) {
                            if (missile.warhead == PHONK_WARHEAD_TANDEM) {
                                visualImpact -= direction * std::min(1.5f, radius * .08f);
                                if (missile.type != missile::Type::Oreshnik) visualRadius *= .92f;
                            } else if (missile.warhead != PHONK_WARHEAD_THERMOBARIC) {
                                visualImpact -= direction * std::max(2.f, radius * .2f);
                                visualRadius *= .78f;
                            }
                            StormMetalMissileVfxContactFlash(pRS->GetNativeDevice(), &visualImpact.x, 2);
                        }
                        const auto impactVelForFx = missile.intercepted ? missile.interceptedVelocity : nuclearVelocity(missile, missile.age);
                        const float impactSpdForFx = std::sqrt(std::max(0.f, ~impactVelForFx));
                        auto emitHypersonicEjecta = [&](const CVECTOR &origin, const CVECTOR &inDir, float spd, float energyScale, bool isKineticRod) {
                            // Radial hypersonic ejecta plume + flash + bright incandescent sparks/streaks
                            // bouncing off land or tearing out of a ship hull.
                            const float hyper = std::clamp((spd - 900.f) / 1900.f, 0.f, 1.4f);
                            const float intensity = std::clamp((isKineticRod ? .75f : .45f) + hyper * .85f, .4f, 1.8f) * std::clamp(energyScale, .6f, 2.2f);
                            StormMetalMissileVfxContactFlash(pRS->GetNativeDevice(), &origin.x, isKineticRod ? 5u : 3u);
                            StormMetalMissileVfxBurst(pRS->GetNativeDevice(), &origin.x, isKineticRod ? 5u : 4u);
                            // Reflect incoming direction upward off ground/deck so ejecta fans upward in a dramatic cone.
                            CVECTOR baseAxis = surface == ImpactSurface::Land
                                ? !(CVECTOR(-inDir.x * .35f, std::max(.65f, std::fabs(inDir.y) + .45f), -inDir.z * .35f))
                                : !(CVECTOR(inDir.x * .65f, .55f, inDir.z * .65f));
                            CVECTOR sideA = baseAxis ^ CVECTOR(0.f, 1.f, 0.f);
                            if ((~sideA) < 1e-4f) sideA = baseAxis ^ CVECTOR(1.f, 0.f, 0.f);
                            sideA = !sideA;
                            const CVECTOR sideB = !(baseAxis ^ sideA);
                            const unsigned rayCount = std::clamp(unsigned(4.f + 4.f * intensity), 4u, 10u);
                            for (unsigned r = 0; r < rayCount; ++r) {
                                const float u1 = shotVariation(missile.shotId, fxVariant ^ (r * 0x9e3779b9u), 0x41a2c3d5u);
                                const float u2 = shotVariation(missile.shotId, fxVariant ^ (r * 0x85ebca6bu), 0x73b19e27u);
                                const float u3 = shotVariation(missile.shotId, fxVariant ^ (r * 0xc2b2ae35u), 0x19f48c31u);
                                const float az = u1 * 6.2831853f;
                                const float cone = .28f + .62f * u2;
                                const CVECTOR rayDir = !(baseAxis + (sideA * std::cos(az) + sideB * std::sin(az)) * cone);
                                const float rayLen = (9.f + 22.f * u3) * intensity;
                                const CVECTOR rayEnd = origin + rayDir * rayLen;
                                StormMetalMissileVfxSegment(pRS->GetNativeDevice(), &origin.x, &rayEnd.x, .16f + .14f * u3, 4u);
                            }
                        };
                        if (missile.warhead == PHONK_WARHEAD_KINETIC) {
                            // Kinetic rod impact: focused flash + aerodynamic shockwave + kinetic ejecta cone on land/ship + water plume.
                            const float shockRadius = std::clamp(missile::outerRadius(missile.type) * 1.8f, .9f, 3.6f);
                            const float impactSpd = std::max(600.f, impactSpdForFx);
                            StormMetalMissileVfxShock(pRS->GetNativeDevice(), &visualImpact.x, &direction.x, impactSpd, 0.f, shockRadius, std::max(0.f, visualImpact.y));
                            if (surface == ImpactSurface::Land || surface == ImpactSurface::Ship) {
                                const float kinScale = std::clamp(std::cbrtf(missilePayloadScale(missile.type)) * (impactSpd / 1500.f), .75f, 2.2f);
                                // Compact high-energy kinetic crater/dust/plasma blast oriented along impact/upward ejecta.
                                const float kinBlastR = std::clamp((missile.type == missile::Type::Oreshnik ? 18.f : 9.5f) * kinScale, 7.f, 28.f);
                                rendered = StormMetalClusterImpact(pRS->GetNativeDevice(), &visualImpact.x, &direction.x,
                                                                   unsigned(surface), kinBlastR, PHONK_WARHEAD_TANDEM);
                                emitHypersonicEjecta(visualImpact, direction, impactSpd, kinScale, true);
                                core.Event("SeaPhonk_ClusterFlame", "fffl", visualImpact.x, visualImpact.y, visualImpact.z, int32_t(surface));
                            } else {
                                rendered = true;
                            }
                            if (!fromWaterPlunge && !missile.intercepted && surface == ImpactSurface::Water) {
                                if (pSea) {
                                    const float wavePower = std::clamp(missilePayloadScale(missile.type) * 1.4f + 3.5f, 4.5f, 14.f);
                                    pSea->StartImpactWave(visualImpact.x, visualImpact.z, wavePower);
                                }
                                const CVECTOR plumeOrigin(visualImpact.x, waveAtImpact, visualImpact.z);
                                const CVECTOR plumeUp(0.f, 1.f, 0.f);
                                const float splashScale = std::clamp(missilePayloadScale(missile.type) * 1.75f + 1.5f, 1.8f, 8.5f);
                                StormMetalMissileWaterSplash(pRS->GetNativeDevice(), &plumeOrigin.x, &plumeUp.x, splashScale);
                            }
                        } else {
                        const unsigned visualWarhead =
                            (missile.intercepted && missile.warhead != PHONK_WARHEAD_THERMOBARIC) || missile.warhead == 3 || unsplitClusterHE ? 1u : missile.warhead;
                        const unsigned visualSurface = missile.intercepted ? unsigned(ImpactSurface::Air) : unsigned(surface);
                        rendered = StormMetalClusterImpact(pRS->GetNativeDevice(), &visualImpact.x, &direction.x,
                                                           visualSurface, visualRadius, visualWarhead);
                        if (!missile.intercepted && (surface == ImpactSurface::Land || surface == ImpactSurface::Ship) &&
                            impactSpdForFx > 1050.f) {
                            const float hyperScale = std::clamp(std::cbrtf(missilePayloadScale(missile.type)) * (submunition ? .85f : 1.15f), .75f, 2.0f);
                            emitHypersonicEjecta(visualImpact, direction, impactSpdForFx, hyperScale, false);
                        }
                        if (underwaterBlast || (!missile.intercepted && surface == ImpactSurface::Water)) {
                            const CVECTOR plumeOrigin(visualImpact.x, waveAtImpact, visualImpact.z);
                            const CVECTOR plumeUp(0.f, 1.f, 0.f);
                            const float blastTntKg = missilePayloadScale(missile.type) *
                                warheadBaseTntKg(unsplitClusterHE ? 1u : missile.warhead, submunition) * missile.blastScale;
                            const float chargeScale = std::clamp(std::cbrtf(std::max(1.f, blastTntKg) / 450.f), .55f, 3.2f);
                            const float splashScale = std::clamp(std::max(radius / 18.f, chargeScale) *
                                (underwaterBlast ? (1.30f + .16f * std::min(subDepth, 8.f)) : .95f), .65f, 5.5f);
                            StormMetalMissileWaterSplash(pRS->GetNativeDevice(), &plumeOrigin.x, &plumeUp.x, splashScale);
                        }
                        }
                    }
#endif
                    if (!rendered) {
                        const bool surfaceEffect = surface == ImpactSurface::Water || (!missile.intercepted && ((missile.cluster && !unsplitClusterHE) || missile.warhead == 4));
                        core.Event(surfaceEffect ? "SeaPhonk_ClusterFlame" : "Ball_BombExplosion", "fffl",
                                   visualImpact.x, visualImpact.y, visualImpact.z, surfaceEffect ? int32_t(surface) : 0);
                        if (!sourceLive()) return;
                    }
                }
                if (missile.warhead == PHONK_WARHEAD_KINETIC && !missile.intercepted && !missile.interceptionFragment &&
                    surface == ImpactSurface::Ship && missile.overpenetratedCount < 1) {
                    const auto impactVel = nuclearVelocity(missile, missile.age);
                    const float impactSpd = std::sqrt(std::max(0.f, ~impactVel));
                    const float minPenSpd = missile.type == missile::Type::Oreshnik ? 850.f : 1100.f;
                    if (impactSpd > minPenSpd) {
                        const CVECTOR dir = impactVel * (1.f / impactSpd);
                        CVECTOR side = dir ^ CVECTOR(0.f, 1.f, 0.f);
                        if ((~side) < .001f) side = dir ^ CVECTOR(1.f, 0.f, 0.f);
                        side = !side;
                        const CVECTOR up = !(dir ^ side);
                        uint32_t shipClass = 4;
                        if (fragmentHitShip) {
                            if (auto *hitShip = static_cast<SHIP *>(core.GetEntityPointer(fragmentHitShip));
                                hitShip && hitShip->GetAShip()) {
                                shipClass = std::clamp<uint32_t>(hitShip->GetAShip()->GetAttributeAsDword("Class", 4), 1u, 7u);
                            }
                        }
                        const float classRetain = std::clamp(.52f + float(shipClass - 1u) * .05f, .52f, .82f);
                        const uint32_t baseSeed = uint32_t(missile.owner) ^ (state.blastSerial * 0x9e3779b9u);
                        const float rCount = shotVariation(missile.shotId, baseSeed, 0x6f31a9c5u);
                        const bool isOreshnik = missile.type == missile::Type::Oreshnik;
                        const unsigned fragCount = isOreshnik
                            ? (rCount < .18f ? 1u : (rCount < .60f ? 2u : 3u))
                            : ((impactSpd >= 1650.f || shipClass <= 3u)
                                ? (rCount < .45f ? 1u : (rCount < .88f ? 2u : 3u))
                                : (rCount < .68f ? 1u : 2u));
                        const float perFragMass = .72f / float(fragCount);
                        const CVECTOR exitOrigin = impact + dir * 2.5f;
                        for (unsigned fi = 0; fi < fragCount; ++fi) {
                            const uint32_t fSeed = baseSeed ^ ((fi + 1u) * 0x85ebca6bu);
                            const float angle = 6.2831853f * shotVariation(missile.shotId, fSeed, 0x2c1b3c6du);
                            const float spread = fragCount > 1u
                                ? (.045f + .085f * shotVariation(missile.shotId, fSeed, 0x41a7f319u))
                                : (.02f + .03f * shotVariation(missile.shotId, fSeed, 0x41a7f319u));
                            const float retain = classRetain * (.88f + .18f * shotVariation(missile.shotId, fSeed, 0x91e10da5u));
                            auto child = missileTo(exitOrigin, exitOrigin + dir * (impactSpd * retain), missile.owner, missile.type);
                            child.submunitionVariant = uint8_t(fi);
                            child.initialVelocity = (dir * retain + (side * std::cos(angle) + up * std::sin(angle)) * spread) * impactSpd;
                            child.duration = 6.0f;
                            child.coasting = true;
                            child.continueVelocity = true;
                    child.stageSeparated = true;
                    child.stage2Ignited = true;
                            child.interceptionFragment = true;
                            child.customAirDrag = interceptionFragmentAirDrag * (fragCount > 1u ? 2.6f : 2.1f);
                            child.cluster = false;
                            child.split = false;
                            child.shotId = missile.shotId;
                            child.surrenderEpoch = missile.surrenderEpoch;
                            child.warhead = PHONK_WARHEAD_KINETIC;
                            child.warheadBalance = missile.warheadBalance;
                            child.fragmentMassScale = perFragMass;
                            child.damageScale = missile.damageScale;
                            child.blastScale = .25f;
                            child.flightVariation = missile.flightVariation;
                            child.flightElapsed = std::max(.35f, missile.flightElapsed);
                            child.overpenetratedCount = missile.overpenetratedCount + 1u;
                            child.penetrationIgnoreShip = fragmentHitShip;
                            child.penetrationIgnoreTimer = .18f;
                            child.submunitionVariant = uint8_t(fi);
                            separated.push_back(child);
                        }
                        if (!sourceLive()) return;
                        continue;
                    }
                }
                if (!sourceLive()) return;
                continue;
            }
            state.blasts.emplace_back();
            auto *blast = &state.blasts.back();
            blast->center = impact; blast->active = true;
            blast->intercepted = missile.intercepted;
            blast->allowOwner = missile.intercepted || missile.flightElapsed >= .35f;
            blast->seed = float(++state.blastSerial); blast->owner = missile.owner;
            blast->surrenderEpoch = missile.surrenderEpoch;
            blast->yield = missile.yield;
            // +/-10% natural yield scatter per nuclear detonation so simultaneous salvos don't clone identically.
            const float yieldVar = .90f + .20f * shotVariation(missile.shotId, state.blastSerial, 0x5c3d9a1fu);
            blast->yield.radius *= yieldVar;
            blast->yield.visibleRadius *= yieldVar * (underwaterBlast ? std::clamp(1.f - subDepth * .025f, .62f, 1.f) : 1.f);
            float nuclearKillRadius = .50f * blast->yield.radius;
            const float pScale = .12f * float(blast->yield.tier);
            if (pScale >= .50f)
                nuclearKillRadius = std::max(nuclearKillRadius,
                    blast->yield.radius + (blast->yield.effectRadius - blast->yield.radius) * (1.f - .50f / pScale));
            annihilateMissilesInBlast(impact, nuclearKillRadius, &missile);
            const float seaY = simulationSea ? simulationSea->WaveXZ(impact.x, impact.z) : 0.f;
            const float waterClearance = impact.y - seaY;
            float terrainBelowHit = 2.f;
            if (pIsland && surface != ImpactSurface::Water && surface != ImpactSurface::Land) {
                entid_t terrainReceiver = 0;
                const float probeDepth = std::max(12.f, blast->yield.radius * .40f);
                const float downHit = pIsland->TraceWorldWeapon(impact + CVECTOR(0.f, 2.f, 0.f),
                    impact - CVECTOR(0.f, probeDepth, 0.f), terrainReceiver);
                if (std::isfinite(downHit) && downHit >= 0.f && downHit <= 1.f)
                    terrainBelowHit = std::max(0.f, (downHit * (probeDepth + 2.f) - 2.f) / std::max(1.f, blast->yield.radius));
            }
            if (surface == ImpactSurface::Land) {
                blast->smokeSurface = BlastSmokeSurface::Solid;
                blast->stemFloor = 0.f;
            } else if (terrainBelowHit <= .40f) {
                blast->smokeSurface = BlastSmokeSurface::Solid;
                blast->stemFloor = std::clamp(-terrainBelowHit, -.45f, 0.f);
            } else if (surface == ImpactSurface::Water ||
                       (surface == ImpactSurface::Ship && waterClearance <= blast->yield.radius * .75f) ||
                       waterClearance <= blast->yield.radius * .55f) {
                blast->smokeSurface = BlastSmokeSurface::Water;
                blast->stemFloor = std::clamp((seaY - impact.y) / std::max(1.f, blast->yield.radius), -.85f, 0.f);
            } else {
                blast->smokeSurface = BlastSmokeSurface::Unconfirmed;
                blast->stemFloor = 0.f;
            }
            if (underwaterBlast || (!missile.intercepted && (surface == ImpactSurface::Water || waterClearance <= blast->yield.radius * .40f))) {
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                const CVECTOR plumeOrigin(impact.x, seaY, impact.z);
                const CVECTOR plumeUp(0.f, 1.f, 0.f);
                const float plumeScale = std::clamp(blast->yield.radius / 22.f *
                    (underwaterBlast ? (1.25f + .12f * std::min(subDepth, 10.f)) : .95f), 7.5f, 16.0f);
                StormMetalMissileWaterSplash(pRS->GetNativeDevice(), &plumeOrigin.x, &plumeUp.x, plumeScale);
#endif
                if (underwaterBlast) {
                    if (simulationSea)
                        simulationSea->StartImpactWave(impact.x, impact.z, std::clamp(blast->yield.radius * .35f, 14.f, 42.f));
                    core.Event("SeaPhonk_ClusterFlame", "fffl", impact.x, seaY, impact.z, 2);
                    if (!sourceLive()) return;
                }
            }
            if (missile.shotId == state.cameraShot && !isClusterSubmunition(missile)) {
                state.cameraImpactRadius = std::max(state.cameraImpactRadius, blast->yield.visibleRadius * 1.35f);
            }
            const float seed = blast->seed;
            if (!sourceShip) return; // Fort ordnance is conventional.
            sourceShip->ApplyPhonkNuclearImpact(impact, blast->yield.radius, missile.owner, *blast);
            if (!sourceLive()) return;
            if (blast->seed != seed) continue;
            // Water and the visible detonation retire the same bounded slot.
            // The validated pointer belongs to this exact sea entity/frame.
            simulationSea->StartNuclearWave(impact.x, impact.z, unsigned(state.blastSerial % 4),
                std::abs(waterClearance) <= blast->yield.radius,
                std::cbrt(float(std::max(1u, blast->yield.tier))) * yieldVar * (underwaterBlast ? 1.35f : 1.f));
        }
        if (!planning)
            updateMissileMotor(missile, listener,
                sourceShip && sourceCharacter && sourceCharacter->GetAttributeAsDword("MainCharacter", 0) != 0);
    }
    if (planning) {
        state.missileFramePlanByIndex.assign(state.missiles.size(), std::numeric_limits<std::size_t>::max());
        for (std::size_t p = 0; p < state.missileFramePlans.size(); ++p) {
            const auto &plan = state.missileFramePlans[p];
            if (plan.generation == generation && plan.index < state.missileFramePlanByIndex.size())
                state.missileFramePlanByIndex[plan.index] = p;
        }
        return;
    }
    state.missiles.insert(state.missiles.end(), separated.begin(), separated.end());
    if (only != static_cast<std::size_t>(-1)) return;
    if (sourceShip) sourceShip->FinishPhonkMissilesLate();
    else {
        for (auto &missile : state.missiles)
            if (!missile.active) stopMotorAudio(missile.audioMotorToken, 35);
        std::erase_if(state.missiles, [](const auto &missile) { return !missile.active; });
    }
}

void SHIP::FinishPhonkMissilesLate()
{
    if (!bMounted || !pSea || !ATTRIBUTES::IsLive(pSea->AttributesPointer)) return;
    auto &state = phonkOrdnance;
    for (auto &missile : state.missiles)
        if (!missile.active) stopMotorAudio(missile.audioMotorToken, 35);
    state.missiles.erase(std::remove_if(state.missiles.begin(), state.missiles.end(),
        [](const auto &missile) { return !missile.active; }), state.missiles.end());
    if (auto *mode = PhonkActive() ? pSea->AttributesPointer->GetAttributeClass("Phonk") : nullptr) {
        if (auto *view = mode->GetAttributeClass("MissileView")) {
            bool flight = false, cluster = false;
            float flightAge = 0.f;
            updatePhonkCameraTrack(state, core.GetScaledDeltaRemainder(), 0.f, false, flight, cluster, flightAge);
            writePhonkCameraViewAttributes(view, state, flight, cluster, flightAge);
        }
    }
}

bool SHIP::FinishPhonkInterceptorLate(bool test, std::size_t index)
{
    return FinishPhonkInterceptorForOwner(this, 0, phonkOrdnanceGeneration, test, index);
}

bool SHIP::FinishPhonkInterceptorForOwner(SHIP *sourceShip, entid_t fortModel, uint64_t generation,
                                           bool test, std::size_t index)
{
    using namespace storm::ship::phonk;
    auto fortOwner = sourceShip ? FortOrdnanceOwner{} : fortOrdnanceOwner(fortModel, generation);
    auto *fort = fortOwner.fort;
    auto *statePointer = sourceShip ? &sourceShip->phonkOrdnance : fort ? fort->GetPhonkOrdnance() : nullptr;
    auto *sourceCharacter = sourceShip ? sourceShip->GetACharacter() : fort ? fort->GetACharacter() : nullptr;
    if (!statePointer || !pSea || !pRS || !ATTRIBUTES::IsLive(sourceCharacter) ||
        (sourceShip && (!sourceShip->bMounted || sourceShip->phonkOrdnanceGeneration != generation))) return false;
    auto &state = *statePointer;
    const auto sourceId = sourceShip ? sourceShip->GetId() : fortModel;
    const auto seaId = core.GetEntityId("sea");
    const auto *sea = pSea;
    const auto live = [&] {
        if (pSea != sea || core.GetEntityPointer(seaId) != sea || core.GetEntityId("sea") != seaId) return false;
        if (sourceShip) return core.GetEntityPointer(sourceId) == sourceShip &&
            sourceShip->bMounted && sourceShip->phonkOrdnanceGeneration == generation;
        const auto current = fortOrdnanceOwner(fortModel, generation);
        return current.fort == fort && current.fort->GetPhonkOrdnance() == statePointer;
    };
            if (!live()) return false;
            auto &interceptors = test ? state.testInterceptors : state.interceptors;
            if (index >= interceptors.size()) return false;
            auto i = interceptors[index];
            if (test && state.retireTestInterceptors) return true;
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
            if (!i.patriot && i.frameSeconds > 0.f && i.duration > 0.f && i.frameStartAge < arcInterceptorArrivalAge(i)) {
                const auto before = interceptorPosition(i, i.frameStartAge / i.duration);
                const auto after = i.frameContact ? i.frameContactPosition : interceptorPosition(i, i.age / i.duration);
                auto axis = after-before;
                if ((~axis) > .001f) axis = !axis; else axis = CVECTOR(0.f);
                const auto tailBefore = test ? before : before-axis*2.f;
                const auto tailAfter = test ? after : after-axis*2.f;
                const float elapsed = std::max(0.f, i.age-i.frameStartAge);
                if (elapsed > 0.f) StormMetalMissileVfxObservedSegment(pRS->GetNativeDevice(), &tailBefore.x, &tailAfter.x, elapsed, 0.f, 2);
            }
#endif
            std::vector<entid_t> interceptorReceivers;
            if (i.frameSeconds > 0.f && i.duration > 0.f) {
                for (const auto id : core.GetEntityIds("ship")) {
                    if (id == sourceId && i.age < .45f) continue;
                    auto *ship = static_cast<SHIP *>(core.GetEntityPointer(id));
                    if (ship && ship->bMounted && ship->GetModel()) interceptorReceivers.push_back(id);
                }
            }
            if (!i.frameContact && i.frameSeconds > 0.f && i.duration > 0.f && i.age > .20f) {
                const auto from = interceptorPosition(i, i.frameStartAge / i.duration);
                const auto to = interceptorPosition(i, i.age / i.duration);
                ImpactSurface hullSurface = ImpactSurface::Other;
                const float hullFrac = firstSurface(nullptr, pIsland, interceptorReceivers, from, to, 0, &hullSurface, true);
                if (hullFrac <= 1.f) {
                    i.frameContact = true;
                    i.frameContactPosition = from + (to - from) * hullFrac;
                }
            }
            if (!i.frameContact && !i.frameWaterChecked && i.frameSeconds > 0.f && i.duration > 0.f) {
                const auto from = interceptorPosition(i, i.frameStartAge / i.duration);
                const auto to = interceptorPosition(i, i.age / i.duration);
                const float fraction = manual_aim::waterContact(from, to,
                    [&](float x, float z) { return pSea->WaveXZ(x, z); });
                if (fraction <= 1.f) {
                    i.frameWaterTime = fraction * std::max(0.f, i.age-i.frameStartAge);
                    i.frameWaterPosition = from + (to-from)*fraction;
                }
            }
            const bool water = !i.frameContact && i.frameWaterTime >= 0.f;
            if (i.frameSeconds <= 0.f) return true;
            bool bridgedContact = false;
            if (!i.finished && !i.frameContact && !water && !i.patriot && !test && !i.missileShip && airdefense::available()) {
                const float arrival = arcInterceptorArrivalAge(i);
                // Legacy shells have no trajectory in the ordinary contact resolver.
                // Run their existing local check as the model passes that point,
                // not at the distant end of a missed shot's visual tail.
                if (i.frameStartAge < arrival && arrival <= i.age) {
                    const int32_t defender = int32_t(sourceCharacter->GetAttributeAsDword("index", uint32_t(-1)));
                    if (defender >= 0)
                        bridgedContact = airdefense::bridge.intercept(airdefense::bridge.context, defender, i.target,
                            i.blastRadius, 128, &state.airDefenseHitCursor, 4u) != 0;
                    if (!live() || index >= interceptors.size() || interceptors[index].serial != i.serial) return false;
                }
            }
            const bool contact = i.frameContact || bridgedContact;
            if (!contact && !water && (i.finished || i.age < i.duration)) {
                auto &token = interceptors[index].audioMotorToken;
                const bool powered = !i.finished && i.duration > 0.f &&
                    (i.patriot ? patriotMotor(i.age) : i.age < arcInterceptorArrivalAge(i));
                if (powered) {
                    CVECTOR listener, angles; float perspective = 0.f;
                    if (!storm::sea_observer_listener::read(listener, angles, core.GetScenePauseRevision()))
                        pRS->GetCamera(listener, angles, perspective);
                    const auto where = interceptorPosition(i, i.age / i.duration);
                    updateMotorAudio(token, "phonk_motor_interceptor", where, listener, 690.f);
                } else stopMotorAudio(token, 35);
                return true;
            }
            // A natural arc timeout is a self-destruct effect, not an area hit
            // at the new position. Contact and water impacts keep their behavior.
            const bool visualTimeout = interceptorVisualTimeout(i, contact, water);
            interceptors[index].frameContact = false;
            interceptors[index].frameSeconds = 0.f;
            interceptors[index].finished = true;
            stopMotorAudio(interceptors[index].audioMotorToken, 35);
            const auto position = bridgedContact ? i.target : contact ? i.frameContactPosition :
                water ? i.frameWaterPosition : interceptorPosition(i, 1.f);
            if (water) pSea->StartImpactWave(position.x, position.z, 5.f);
            bool hit = bridgedContact || i.frameConfirmedHits != 0;
            if (!visualTimeout && !bridgedContact && !test && airdefense::available()) {
                const int32_t defender = int32_t(sourceCharacter->GetAttributeAsDword("index", uint32_t(-1)));
                if (defender >= 0)
                    hit |= airdefense::bridge.intercept(airdefense::bridge.context, defender, position,
                        i.blastRadius, 128, &state.airDefenseHitCursor, i.patriot ? 1u : 4u) != 0;
                if (!live()) return false;
            }
            if (!visualTimeout && !contact) {
                unsigned count = 0;
                for (const auto id : core.GetEntityIds("ship")) {
                    auto *owner = static_cast<SHIP *>(core.GetEntityPointer(id));
                    auto *captain = owner ? owner->GetACharacter() : nullptr;
                    if (!owner || owner == sourceShip || !ATTRIBUTES::IsLive(captain) || !Helper.isEnemy(sourceCharacter, captain)) continue;
                    for (auto &shot : owner->phonkOrdnance.missiles) {
                        if (!airDefenseTarget(shot)) continue;
                        const auto point = nuclearPosition(shot, shot.age);
                        if ((~(point-position)) > i.blastRadius*i.blastRadius) continue;
                        shot.interceptedVelocity = nuclearVelocity(shot, shot.age);
                        shot.target = point; shot.intercepted = true; shot.guidedShip = 0;
                        stopMotorAudio(shot.audioMotorToken, 35);
                        if (!shot.cluster) shot.split = false;
                        ++count;
                    }
                }
                if (AIFort::pAIFort)
                    for (unsigned n = 0; n < AIFort::pAIFort->GetNumForts(); ++n) {
                        auto *other = AIFort::pAIFort->GetFort(n);
                        auto *otherState = other ? other->GetPhonkOrdnance() : nullptr;
                        auto *captain = other ? other->GetACharacter() : nullptr;
                        if (!otherState || other == fort || !ATTRIBUTES::IsLive(captain) ||
                            !Helper.isEnemy(sourceCharacter, captain)) continue;
                        for (auto &shot : otherState->missiles) {
                            if (!airDefenseTarget(shot)) continue;
                            const auto point = nuclearPosition(shot, shot.age);
                            if ((~(point-position)) > i.blastRadius*i.blastRadius) continue;
                            shot.interceptedVelocity = nuclearVelocity(shot, shot.age);
                            shot.target = point; shot.intercepted = true; shot.guidedShip = 0;
                            stopMotorAudio(shot.audioMotorToken, 35);
                            if (!shot.cluster) shot.split = false;
                            ++count;
                        }
                    }
                hit |= count != 0;
            }
            auto direction = position - i.launch;
            if ((~direction) < .001f) direction = CVECTOR(0.f, 1.f, 0.f);
            bool rendered = false;
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
            StormMetalMissileVfxContactFlash(pRS->GetNativeDevice(), &position.x, i.patriot ? 7 : 2);
            // Intercepted missiles detonate their own airburst; only emit an
            // interceptor cloud on misses, water hits, or legacy shell bridges.
            if (!hit || bridgedContact) {
                const float missRadius = (hit ? 6.5f : 4.5f) + 3.5f * shotVariation(i.serial, uint32_t(i.missileShip), 0x82b1c43du);
                rendered = StormMetalClusterImpact(pRS->GetNativeDevice(), &position.x, &direction.x, water ? 2 : 4, missRadius, 1);
            } else {
                rendered = true;
            }
#endif
            if (!rendered) {
                core.Event("Ball_BombExplosion", "fffl", position.x, position.y, position.z, 0);
                if (!live()) return false;
            }
            // An airborne hit is not a second hull explosion. Let its own
            // short report survive alongside the eventual surface impact.
            missileSound(water ? "phonk_water_payload_impact" :
                         hit ? "phonk_missile_intercept_hit" : "phonk_missile_self_destruct", position);
            if (!live()) return false;
            // Unified splash damage for air-defense warheads (50% of lightest missile = 24.f),
            // covering direct ship hits, water impacts, and proximity airbursts near ships.
            {
                const float aaRadius = std::max(14.f, i.blastRadius);
                const float aaMultiplier = 24.f;
                const int32_t defenderOwner = int32_t(sourceCharacter->GetAttributeAsDword("index", uint32_t(-1)));
                if (pIsland) pIsland->BlastWorldWeapon(position, aaRadius, defenderOwner);
                if (!live()) return false;
                if (AIFort::pAIFort) {
                    auto *fortContext = pSea->AttributesPointer->VerifyAttributeClass("Phonk");
                    const float prevR = fortContext->GetAttributeAsFloat("FortMissileRadius", 0.f);
                    const float prevM = fortContext->GetAttributeAsFloat("FortMissileMultiplier", 0.f);
                    fortContext->SetAttributeUseFloat("FortMissileRadius", aaRadius);
                    fortContext->SetAttributeUseFloat("FortMissileMultiplier", aaMultiplier);
                    auto point = position;
                    AIFort::pAIFort->AddFortHit(defenderOwner, point, aaRadius, nullptr, true, sourceShip ? nullptr : sourceCharacter);
                    if (!live()) return false;
                    fortContext = pSea->AttributesPointer->VerifyAttributeClass("Phonk");
                    fortContext->SetAttributeUseFloat("FortMissileRadius", prevR);
                    fortContext->SetAttributeUseFloat("FortMissileMultiplier", prevM);
                }
                BlastSplashParams aaSplash{};
                aaSplash.impact = position;
                aaSplash.radius = aaRadius;
                aaSplash.bombMultiplier = aaMultiplier;
                aaSplash.damageWarhead = 3u;
                aaSplash.owner = defenderOwner;
                aaSplash.allowOwner = i.age >= .35f;
                aaSplash.interceptedEvent = true;
                std::vector<entid_t> aaReceivers;
                for (const auto id : core.GetEntityIds("ship")) {
                    if (id == sourceId) continue;
                    auto *ship = static_cast<SHIP *>(core.GetEntityPointer(id));
                    if (ship && ship->bMounted && ship->GetModel()) aaReceivers.push_back(id);
                }
                if (!ApplyPhonkBlastSplash(aaSplash, sourceShip, sourceId, pIsland, aaReceivers, live)) return false;
            }
            if (!test) state.airDefenseScanCooldown = 0.f;
    return live();
}

void SHIP::FinishPhonkInterceptorsLate()
{
    if (!bMounted || !pSea || !pRS || !ATTRIBUTES::IsLive(GetACharacter())) return;
    const auto sourceId = GetId();
    const auto generation = phonkOrdnanceGeneration;
    const auto carrierWorldVelocity = [](const SHIP &ship) {
        CVECTOR velocity = ShipWorldVelocity(ship.State);
        if (ship.phonkDrift.initialized) {
            velocity.x = KNOTS2METERS(ship.phonkDrift.worldX);
            velocity.z = KNOTS2METERS(ship.phonkDrift.worldZ);
        }
        velocity.y = 0.f;
        return velocity;
    };
    for (const bool test : {false, true}) {
        for (size_t index = 0;; ++index) {
            if (core.GetEntityPointer(sourceId) != this || phonkOrdnanceGeneration != generation) return;
            const auto &interceptors = test ? phonkOrdnance.testInterceptors : phonkOrdnance.interceptors;
            if (index >= interceptors.size()) break;
            if (!FinishPhonkInterceptorLate(test, index)) return;
        }
    }
    auto &state = phonkOrdnance;
    if (state.retireTestInterceptors) {
        state.testInterceptors.clear();
        state.retireTestInterceptors = false;
    }
}

void SHIP::ExecutePhonkOrdnance(uint32_t deltaTime)
{
    using namespace storm::ship::phonk;
    if (!bMounted || !GetACharacter() || !pSea || !pRS) return;
    auto &state = phonkOrdnance;
    const auto generation = phonkOrdnanceGeneration;
    const auto carrierWorldVelocity = [](const SHIP &ship) {
        CVECTOR velocity = ShipWorldVelocity(ship.State);
        if (ship.phonkDrift.initialized) {
            velocity.x = KNOTS2METERS(ship.phonkDrift.worldX);
            velocity.z = KNOTS2METERS(ship.phonkDrift.worldZ);
        }
        velocity.y = 0.f;
        return velocity;
    };
    const auto sourceId = GetId();
    const auto simulationSeaId = sea_id;
    auto *const simulationSea = pSea;
    const auto seaLive = [&] {
        return pSea == simulationSea && core.GetEntityPointer(simulationSeaId) == simulationSea &&
               core.GetEntityId("sea") == simulationSeaId;
    };
    const bool active = PhonkActive();
    if (active)
    {
        // Script entry also resets this transient attribute. Reading it handles
        // an off/on toggle entirely inside paused menus, with no Execute between.
        const auto *mode = pSea->AttributesPointer->GetAttributeClass("Phonk");
        state.weapon = mode ? mode->GetAttributeAsDword("Weapon", 7) : 7;
        if (state.weapon != 0 && state.weapon != 6 && state.weapon != 7 && state.weapon != 8) state.weapon = 7;
    }
    // No whole simulation millisecond: neither launch nor flight/damage advances.
    if (!deltaTime) {
        // Slow motion also yields zero-ms ticks. Preserve the held trigger and
        // burst debt until the next simulation tick; only a real pause cancels them.
        if (core.GetVisualDeltaTime() > 0.f) return;
        state.charging = false; state.charge = 0.f;
        state.burstArmed = false; state.burstSeconds = state.burstDebt = 0.0;
        state.triggerHeld = true; // A paused release must not become a later shot.
        if (active)
            pSea->AttributesPointer->VerifyAttributeClass("Phonk")->SetAttributeUseDword("NuclearChargeTier", 0);
        return;
    }
    if (active)
    {
        if (activated("Phonk_Laser")) state.weapon = 6;
        if (activated("Phonk_Nuclear")) state.weapon = 7;
        if (activated("Phonk_Harpoon")) state.weapon = 8;
    }
    // Resolve receiver membership once only while targeting or flying. Keep IDs,
    // not model pointers: a preceding impact can remove another ship this frame.
    std::vector<entid_t> receivers;
    const auto *phonkMode = pSea->AttributesPointer->GetAttributeClass("Phonk");
    const bool testEnemiesPresent = active && phonkMode && phonkMode->GetAttributeClass("TestEnemies");
    if (active || testEnemiesPresent || !state.harpoonCables.empty() || !state.harpoonProjectiles.empty() ||
        std::any_of(state.missiles.begin(), state.missiles.end(),
        [](const auto &missile) { return missile.active; }) ||
        std::any_of(state.blasts.begin(), state.blasts.end(),
        [](const auto &blast) { return blast.active && blast.age < nuclearPressureLife; }))
        for (const auto id : core.GetEntityIds("ship"))
        {
            auto *ship = static_cast<SHIP *>(core.GetEntityPointer(id));
            if (ship && ship != this && ship->bMounted && ship->GetModel()) receivers.push_back(id);
        }
    struct HarpoonContact { SHIP *ship = nullptr; float fraction = 2.f; };
    const auto traceHarpoon = [&](const CVECTOR &from, const CVECTOR &to) {
        HarpoonContact best;
        for (const auto id : receivers) {
            auto *receiver = static_cast<SHIP *>(core.GetEntityPointer(id));
            if (!receiver || receiver == this || !receiver->bMounted || receiver->isDead()) continue;
            auto *model = receiver->GetModel();
            if (!model) continue;
            const float trace = model->Trace(from, to);
            if (preferHarpoonTrace(trace, static_cast<uint64_t>(id), best.fraction,
                    best.ship ? static_cast<uint64_t>(best.ship->GetId()) : 0))
                best = {receiver, trace};
        }
        return best;
    };
    const auto interceptNearbyMissiles = [&](SHIP &defender, const CVECTOR &center, NuclearMissile *preferred, float radius, unsigned maximum, bool targetOnly) {
        MissileIntercepts result;
        const auto hit = [&](NuclearMissile &shot) {
            if (result.count >= maximum || !airDefenseTarget(shot)) return;
            const auto position = nuclearPosition(shot, shot.age);
            if ((~(position-center)) > radius*radius) return;
            shot.interceptedVelocity = nuclearVelocity(shot, shot.age);
            shot.target = position; shot.intercepted = true; shot.guidedShip = 0;
            stopMotorAudio(shot.audioMotorToken, 35);
            if (!shot.cluster) shot.split = false;
            if (!result.count) { result.position = position; result.direction = shot.interceptedVelocity; }
            ++result.count;
        };
        if (preferred) hit(*preferred);
        if (targetOnly) {
            if ((~result.direction) < .001f) result.direction = CVECTOR(0.f, 1.f, 0.f);
            return result;
        }
        unsigned scanned = 0;
        for (size_t i = 0; i <= receivers.size() && scanned < 128 && result.count < maximum; ++i) {
            auto *source = i == 0 ? this : static_cast<SHIP *>(core.GetEntityPointer(receivers[i-1]));
            auto *captain = source ? source->GetACharacter() : nullptr;
            if (!source || source == &defender || !ATTRIBUTES::IsLive(captain) ||
                !Helper.isEnemy(defender.GetACharacter(), captain)) continue;
            for (auto &shot : source->phonkOrdnance.missiles) {
                if (++scanned > 128) break;
                hit(shot);
                if (result.count >= maximum) break;
            }
        }
        if ((~result.direction) < .001f) result.direction = CVECTOR(0.f, 1.f, 0.f);
        return result;
    };
    const auto interceptorMiss = [&](const OrdnanceState::Interceptor &interceptor) {
        const auto position = interceptor.target;
        bool rendered = false;
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
        auto direction = position - interceptor.launch;
        if ((~direction) < .001f) direction = CVECTOR(0.f, 1.f, 0.f);
        StormMetalMissileVfxContactFlash(pRS->GetNativeDevice(), &position.x, interceptor.patriot ? 7 : 2);
        rendered = StormMetalClusterImpact(pRS->GetNativeDevice(), &position.x, &direction.x, 4, 5.f, 1);
#endif
        if (!rendered) core.Event("Ball_BombExplosion", "fffl", position.x, position.y, position.z, 0);
        if (core.GetEntityPointer(sourceId) != this || phonkOrdnanceGeneration != generation || !seaLive()) return false;
        missileSound("phonk_missile_self_destruct", position);
        return true;
    };
    const float seconds = deltaTime * .001f;
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
    CVECTOR fallbackPosition; unsigned fallbackSurface = 0, fallbackWarhead = 0;
    while (StormMetalClusterImpactTakeFallback(pRS->GetNativeDevice(), &fallbackPosition.x, &fallbackSurface, &fallbackWarhead)) {
        const bool surfaceEffect = fallbackSurface == unsigned(ImpactSurface::Water) || fallbackWarhead == 2 || fallbackWarhead == 4;
        core.Event(surfaceEffect ? "SeaPhonk_ClusterFlame" : "Ball_BombExplosion", "fffl",
                   fallbackPosition.x, fallbackPosition.y, fallbackPosition.z, surfaceEffect ? int32_t(fallbackSurface) : 0);
        if (core.GetEntityPointer(sourceId) != this || phonkOrdnanceGeneration != generation || !seaLive()) return;
    }
#endif
    state.reload = std::max(0.f, state.reload - seconds);
    state.harpoonReload = std::max(0.f, state.harpoonReload - seconds);
    state.conventionalFxCooldown = std::max(0.f, state.conventionalFxCooldown - seconds);
    state.airDefenseCooldown = std::max(0.f, state.airDefenseCooldown - seconds);
    state.airDefenseScanCooldown = std::max(0.f, state.airDefenseScanCooldown - seconds);
    advanceDefenseReaction(state.airDefenseReaction, seconds);
    state.launchSoundCooldown = std::max(0.f, state.launchSoundCooldown - seconds);
    state.ignitionSoundCooldown = std::max(0.f, state.ignitionSoundCooldown - seconds);
    state.flybySoundCooldown = std::max(0.f, state.flybySoundCooldown - seconds);
    state.sonicSoundCooldown = std::max(0.f, state.sonicSoundCooldown - seconds);
    CVECTOR sonicListener, sonicAngles; float sonicPerspective = 0.f;
    if (active && !storm::sea_observer_listener::read(sonicListener, sonicAngles, core.GetScenePauseRevision()))
        pRS->GetCamera(sonicListener, sonicAngles, sonicPerspective);

    // The projectile owner performs hostility, incoming-motion and scan-budget
    // checks. A missing adapter is a disabled system, never guessed ownership.
    if (active)
    {
        auto *mode = pSea->AttributesPointer->VerifyAttributeClass("Phonk");
        const bool available = airdefense::available();
        mode->SetAttributeUseDword("AirDefenseAvailable", available);
        const bool enabled = mode->GetAttributeAsDword("AirDefenseEnabled", 0) != 0;
        const bool economical = mode->GetAttributeAsDword("AirDefenseEconomy", 1) != 0;
        const float range = float(std::clamp(mode->GetAttributeAsDword("AirDefenseRange", 3000), 400u, 8000u));
        auto *character = GetACharacter();
        const int32_t defender = character ? int32_t(character->GetAttributeAsDword("index", uint32_t(-1))) : -1;
        const auto *testEnemies = mode->GetAttributeClass("TestEnemies");
        const auto *testAllies = mode->GetAttributeClass("TestAllies");
        // The player controller schedules every fort once per frame; each
        // missile remains stored under the fort and carries its character.
        if (AIFort::pAIFort)
            for (unsigned n = 0; n < AIFort::pAIFort->GetNumForts(); ++n) {
                auto *fort = AIFort::pAIFort->GetFort(n);
                if (!fort || !ATTRIBUTES::IsLive(fort->GetACharacter()) || !fort->GetModel() ||
                    fort->isDead() || !fort->isNormalMode()) continue;
                auto &fortState = fort->EnsurePhonkOrdnance();
                fortState.testEnemyCooldown = std::max(0.f, fortState.testEnemyCooldown - seconds);
                if (fortState.testEnemyCooldown > 0.f || activeMissileGroups(fortState.missiles) >= maxMissiles) continue;
                const uint32_t owner = fort->GetACharacter()->GetAttributeAsDword("index", uint32_t(-1));
                if (owner == uint32_t(-1)) continue;
                const auto serial = ++fortState.testEnemySerial;
                // Roughly twice the sustained launch rate of an ordinary
                // randomly configured ship (including its salvo size).
                fortState.testEnemyCooldown = 1.0f + 4.0f * shotVariation(serial, owner, 0xd4a158c9u);
                std::vector<SHIP *> targets;
                for (size_t i = 0; i <= receivers.size(); ++i) {
                    auto *candidate = i == 0 ? this : static_cast<SHIP *>(core.GetEntityPointer(receivers[i-1]));
                    auto *captain = candidate ? candidate->GetACharacter() : nullptr;
                    if (!candidate || !candidate->bMounted || candidate->isDead() || !candidate->GetModel() ||
                        !ATTRIBUTES::IsLive(captain) || !Helper.isEnemy(fort->GetACharacter(), captain)) continue;
                    const auto d = candidate->GetPos() - fort->GetPos();
                    if (d.x*d.x + d.z*d.z <= 5000.f*5000.f) targets.push_back(candidate);
                }
                if (targets.empty()) continue;
                const size_t startTarget = std::min(targets.size() - 1,
                    size_t(shotVariation(serial, owner, 0x6e8df831u) * targets.size()));
                const auto kind = randomMissileType(shotVariation(serial, owner, 0x5e10412du));
                const auto warhead = std::min(4u, unsigned(shotVariation(serial, owner, 0x3bd8e19fu) * 5.f));
                CVECTOR chosenLaunch(0.f);
                NuclearMissile shot{};
                bool fortShotReady = false;
                for (size_t attempt = 0; attempt < std::min<size_t>(targets.size(), 2u) && !fortShotReady; ++attempt) {
                    auto *target = targets[(startTarget + attempt) % targets.size()];
                    for (const float baseLift : {6.f}) {
                        auto launch = fortLaunchOrigin(*fort, pIsland, target->GetPos(),
                                                       serial + unsigned(attempt), owner, baseLift);
                        auto aim = variedShipHullPoint(target, launch, pSea, serial, owner);
                        auto candidate = missileTo(launch, aim, int32_t(owner), kind);
                        candidate.shotId = serial;
                        varyMissile(candidate, owner);
                        const float maxFortLeadHorizon = std::min(4.f, 600.f / std::max(20.f, std::sqrt(~ShipWorldVelocity(target->State))));
                        for (unsigned lead = 0; lead < 4; ++lead) {
                            const float horizon = std::min(candidate.duration, maxFortLeadHorizon);
                            candidate.target = aim + ShipTurnLead(target->State, horizon);
                            candidate.duration = missile::duration(kind, {launch.x, launch.y, launch.z},
                                {candidate.target.x, candidate.target.y, candidate.target.z}, candidate.flightVariation);
                        }
                        candidate.conventional = true;
                        candidate.warhead = warhead == 0 ? 1u : warhead == 1 ? 2u : warhead == 2 ? 4u : warhead == 3 ? PHONK_WARHEAD_THERMOBARIC : warhead == 4 ? PHONK_WARHEAD_TANDEM : PHONK_WARHEAD_KINETIC;
                        candidate.cluster = candidate.warhead == 2;
                        candidate.warheadCount = candidate.cluster ? 24u : 1u;
                        candidate.split = candidate.warheadCount > 1;
                        candidate.seeker = true;
                        candidate.guidedShip = target->GetId();
                        candidate.lastGuidedPosition = target->GetPos();
                        candidate.hasLastGuidedPosition = true;
                        candidate.guidedOffset = aim - target->GetPos();
                        initializeKinzhalTiming(candidate);
                        bool clear = islandRouteClear(pIsland, candidate);
                        if (!clear && kind == missile::Type::Kalibr) {
                            for (const float lift : {250.f, 600.f, 1200.f}) {
                                candidate.terrainLift = lift;
                                if (islandRouteClear(pIsland, candidate)) { clear = true; break; }
                            }
                            if (!clear) candidate.terrainLift = 0.f;
                        }
                        if (clear) {
                            chosenLaunch = launch;
                            shot = std::move(candidate);
                            fortShotReady = true;
                            break;
                        }
                    }
                }
                if (!fortShotReady) continue;
                fortState.missiles.push_back(shot);
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                StormMetalMissileVfxBurst(pRS->GetNativeDevice(), &chosenLaunch.x, missileVfxType(kind));
#endif
                missileSound(missileLaunchSound(kind), chosenLaunch);
                if (core.GetEntityPointer(sourceId) != this || phonkOrdnanceGeneration != generation || !seaLive()) return;
            }
        // A lost Patriot target is searched only while coasting and at a bounded
        // cadence; reacquire any reachable hostile missile within the forward maneuver
        // cone, per-target saturation cap, and remaining motor/energy budget instead of
        // swarming an already-covered threat or looping onto an overshot target.
        const auto reacquirePatriot = [&](OrdnanceState::Interceptor &i, ATTRIBUTES *defenderCharacter,
                                          const std::vector<OrdnanceState::Interceptor> &fellows,
                                          uint32_t perTargetLimit) -> NuclearMissile * {
            if (!ATTRIBUTES::IsLive(defenderCharacter)) return nullptr;
            const float remaining = i.duration - i.age;
            if (remaining < .4f) return nullptr;
            const float speed = std::sqrt(~i.velocity);
            const float maxSpeed = interceptorProfile(true).maxSpeed * i.speedScale;
            const float turnRate = speed > 1.f ? std::min(3.f, 80.f * 9.81f / speed) : 3.f;
            const float motorLeft = (i.age < 2.5f ? (2.5f - i.age) : 0.f) +
                                    (i.age < 5.f ? (5.f - std::max(4.f, i.age)) : 0.f);
            const float reachableSpeed = motorLeft > 0.f
                ? std::max(speed, std::min(maxSpeed, speed + 400.f * std::min(motorLeft, 2.f)))
                : speed * .86f;
            const float maxSeekDist = std::min(3200.f, std::max(500.f, reachableSpeed * std::min(remaining, 2.6f)));
            const float maxSeekDistSq = maxSeekDist * maxSeekDist;
            NuclearMissile *best = nullptr;
            entid_t bestOwnerId = 0;
            uint64_t bestGeneration = 0;
            bool bestIsFort = false;
            size_t bestIndex = 0;
            float bestScore = std::numeric_limits<float>::infinity();
            unsigned scanned = 0;
            const auto considerShots = [&](entid_t ownerId, uint64_t ownerGen, bool ownerFort,
                                           ATTRIBUTES *captain, std::vector<NuclearMissile> &shots) {
                if (!ATTRIBUTES::IsLive(captain) || !Helper.isEnemy(defenderCharacter, captain)) return;
                for (size_t index = 0; index < shots.size() && scanned < 128; ++index, ++scanned) {
                    auto &candidate = shots[index];
                    if (!airDefenseTarget(candidate)) continue;
                    const uint8_t var = uint8_t(interceptorVariant(candidate));
                    if (i.missedShot && i.missedShip == ownerId && i.missedFort == ownerFort &&
                        i.missedShot == candidate.shotId && i.missedVariant == var) continue;
                    const auto targetPos = nuclearPosition(candidate, candidate.age);
                    const auto displacement = targetPos - i.position;
                    const float distanceSq = ~displacement;
                    if (!std::isfinite(distanceSq) || distanceSq > maxSeekDistSq) continue;
                    const float dist = std::sqrt(std::max(.001f, distanceSq));
                    const auto los = displacement * (1.f / dist);
                    float cosAngle = 1.f;
                    if (speed > 1.f) {
                        cosAngle = std::clamp((los | i.velocity) / speed, -1.f, 1.f);
                        if (cosAngle < .42f) continue;
                        const float turnTime = std::acos(cosAngle) / std::max(.25f, turnRate);
                        if (turnTime > remaining * .60f) continue;
                    }
                    const auto targetVel = nuclearVelocity(candidate, candidate.age);
                    const float outboundSpeed = targetVel | los;
                    const float closingRate = reachableSpeed - outboundSpeed;
                    if (closingRate <= 80.f || (dist / closingRate) > remaining * .92f) continue;
                    const auto assigned = std::count_if(fellows.begin(), fellows.end(), [&](const auto &other) {
                        return &other != &i && interceptorStillChasing(other) &&
                            other.missileShip == ownerId && other.missileFort == ownerFort &&
                            other.missileShot == candidate.shotId && other.missileVariant == var;
                    });
                    if (assigned >= perTargetLimit) continue;
                    const float score = dist * (1.25f - .25f * cosAngle);
                    if (score < bestScore) {
                        bestScore = score;
                        best = &candidate; bestOwnerId = ownerId; bestGeneration = ownerGen;
                        bestIsFort = ownerFort; bestIndex = index;
                    }
                }
            };
            considerShots(GetId(), phonkOrdnanceGeneration, false, GetACharacter(), state.missiles);
            for (const auto id : receivers) {
                if (scanned >= 128) break;
                auto *owner = static_cast<SHIP *>(core.GetEntityPointer(id));
                if (owner && owner != this)
                    considerShots(owner->GetId(), owner->phonkOrdnanceGeneration, false, owner->GetACharacter(), owner->phonkOrdnance.missiles);
            }
            if (scanned < 128 && AIFort::pAIFort) {
                for (unsigned fn = 0; fn < AIFort::pAIFort->GetNumForts() && scanned < 128; ++fn) {
                    auto *fort = AIFort::pAIFort->GetFort(fn);
                    if (auto *fstate = fort ? fort->GetPhonkOrdnance() : nullptr)
                        considerShots(fort->GetModelEID(), fort->GetPhonkOrdnanceGeneration(), true, fort->GetACharacter(), fstate->missiles);
                }
            }
            if (best && bestOwnerId) {
                i.missileShip = bestOwnerId; i.missileShot = best->shotId;
                i.missileFort = bestIsFort; i.missileGeneration = bestIsFort ? bestGeneration : 0;
                i.missileVariant = interceptorVariant(*best); i.missileHint = bestIndex;
                i.missedShip = 0; i.missedShot = 0; i.missedVariant = 0; i.missedFort = false;
                i.evasionTriggered = false; i.evasionDetectionAge = -1.f;
                i.lostTargetTime = 0.f; i.missCoastTime = 0.f; i.minTargetRange = 1e9f;
                i.seekerHasObservation = false;
                i.target = nuclearPosition(*best, best->age);
            }
            return best;
        };
        const auto stepPatriotInterceptor = [&](OrdnanceState::Interceptor &i, NuclearMissile *&tracked,
                                                ATTRIBUTES *defenderCharacter,
                                                const std::vector<OrdnanceState::Interceptor> &fellows,
                                                uint32_t perTargetLimit) {
            if (tracked && i.missedShot && i.missileShip == i.missedShip &&
                i.missileShot == i.missedShot && i.missileVariant == i.missedVariant &&
                i.missileFort == i.missedFort)
                tracked = nullptr;
            if (tracked) {
                i.lostTargetTime = 0.f;
            } else if (i.missileShip) {
                i.nextTargetSearch -= seconds;
                if (i.nextTargetSearch <= 0.f) {
                    i.nextTargetSearch = .15f;
                    tracked = reacquirePatriot(i, defenderCharacter, fellows, perTargetLimit);
                }
            }
            if (i.age < i.duration) advancePatriot(i, tracked, seconds);
            const bool trackLost = i.missileShip && (!tracked || (i.missedShot && i.missedShot == i.missileShot &&
                i.missedShip == i.missileShip && i.missedVariant == i.missileVariant && i.missedFort == i.missileFort));
            if (trackLost) {
                i.lostTargetTime += seconds;
                if (i.lostTargetTime >= patriotLostTimeout(i)) {
                    i.target = i.position;
                    i.duration = std::max(i.frameStartAge + .001f, i.age);
                    i.age = i.duration;
                }
            }
        };
        if (AIFort::pAIFort)
            for (unsigned n = 0; n < AIFort::pAIFort->GetNumForts(); ++n) {
                auto *fort = AIFort::pAIFort->GetFort(n);
                auto *fortState = fort ? fort->GetPhonkOrdnance() : nullptr;
                auto *fortCharacter = fort ? fort->GetACharacter() : nullptr;
                if (!fortState || !ATTRIBUTES::IsLive(fortCharacter) || !fort->GetModel()) continue;
                auto &defense = fortState->interceptors;
                std::erase_if(defense, [](const auto &i) { return i.finished; });
                advanceDefenseReaction(fortState->airDefenseReaction, seconds);
                fortState->airDefenseCooldown = std::max(0.f, fortState->airDefenseCooldown - seconds);
                fortState->airDefenseScanCooldown = std::max(0.f, fortState->airDefenseScanCooldown - seconds);
                for (auto &i : defense) {
                    const float before = i.age;
                    i.frameStartAge = before; i.frameSeconds = seconds; i.frameContact = false; i.frameWaterTime = -1.f; i.frameWaterChecked = false;
                    auto *owner = i.missileFort ? nullptr : static_cast<SHIP *>(core.GetEntityPointer(i.missileShip));
                    auto *captain = owner ? owner->GetACharacter() : nullptr;
                    auto *tracked = owner && ATTRIBUTES::IsLive(captain) && Helper.isEnemy(fortCharacter, captain) ?
                        trackedMissile(owner->phonkOrdnance.missiles, i) : nullptr;
                    if (tracked && tracked->intercepted) tracked = nullptr;
                    if (i.patriot) stepPatriotInterceptor(i, tracked, fortCharacter, defense, 3u);
                    else {
                        updatePantsirCommandGuidance(i, tracked, seconds);
                        i.age = interceptorFinishAge(i, seconds);
                    }
                    if (tracked) considerInterceptorEvasion(*tracked, i, before, fort->GetPos(), pSea);
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                    if (i.patriot && patriotMotor(i.age)) {
                        const auto from = interceptorPosition(i, before / i.duration);
                        const auto to = interceptorPosition(i, i.age / i.duration);
                        StormMetalMissileVfxSegment(pRS->GetNativeDevice(), &from.x, &to.x, i.age-before, 7);
                    }
#endif
                }
                const auto ownerIndex = fortCharacter->GetAttributeAsDword("index", uint32_t(-1));
                if (ownerIndex == uint32_t(-1)) continue;
                if (!fort->isDead() && fort->isNormalMode() && fortState->airDefenseCooldown <= defenseTimerEpsilon &&
                    fortState->airDefenseScanCooldown <= defenseTimerEpsilon && defense.size() < 25) {
                fortState->airDefenseScanCooldown = .1f;
                // Account for actual launches, not failed scans: an unreachable
                // preferred interceptor must not block a usable alternative.
                const bool patriotDue = uint64_t(fortState->fortPatriotLaunches) * 10u <=
                                        uint64_t(fortState->airDefenseSerial) * 3u;
                const size_t sources = receivers.size() + 1;
                size_t traversed = 0;
                for (unsigned scanned = 0; scanned < 64 && traversed < sources; ++scanned) {
                    const size_t si = fortState->testSourceCursor % sources;
                    auto *owner = si == 0 ? this : static_cast<SHIP *>(core.GetEntityPointer(receivers[si-1]));
                    auto *captain = owner ? owner->GetACharacter() : nullptr;
                    if (!owner || !ATTRIBUTES::IsLive(captain) || !Helper.isEnemy(fortCharacter, captain) ||
                        fortState->testMissileCursor >= owner->phonkOrdnance.missiles.size()) {
                        fortState->testSourceCursor = (si + 1) % sources;
                        fortState->testMissileCursor = 0; ++traversed; continue;
                    }
                    auto &shot = owner->phonkOrdnance.missiles[fortState->testMissileCursor++];
                    if (!airDefenseTarget(shot)) continue;
                    const auto activeForShot = std::count_if(defense.begin(), defense.end(), [&](const auto &launched) {
                        return interceptorStillChasing(launched) && launched.missileShip == owner->GetId() &&
                               !launched.missileFort && launched.missileShot == shot.shotId &&
                               launched.missileVariant == interceptorVariant(shot);
                    });
                    if (activeForShot >= 3) continue;
                    const auto position = nuclearPosition(shot, shot.age);
                    const auto velocity = nuclearVelocity(shot, shot.age);
                    const float fortAaRange = 3000.f * (.7f + .6f * shotVariation(fortState->airDefenseSerial + 1u, ownerIndex, 0x91e4a2b3u));
                    const CVECTOR launch = fortLaunchOrigin(*fort, pIsland, position, fortState->airDefenseSerial + 1u, ownerIndex, 3.5f);
                    const auto relative = position - launch;
                    if ((~relative) > fortAaRange*fortAaRange ||
                        ((relative | velocity) >= 0.f && !risingCarrierThreat(shot, launch, velocity, fortAaRange))) continue;
                    const float distance = std::sqrt(~relative);
                    if (distance < 65.f) continue;
                    const float closing = distance > .001f ? std::max(1.f, -(relative | velocity) / distance) : 1.f;
                    const float limit = std::clamp(distance / closing, .05f, 60.f);
                    float flight = 0.f; CVECTOR aim;
                    CVECTOR ballisticVelocity, acceleration; float horizon = 3.f;
                    const bool ballistic = observeBallistic(shot.type);
                    if (ballistic) observeShtorm(shot, position, ballisticVelocity, acceleration, &horizon);
                    const auto observed = ballistic ? ballisticVelocity : nuclearVelocity(shot, std::max(0.f, shot.age-.12f));
                    if (!ballistic) acceleration = observedMissileAcceleration(shot, observed);
                    const auto estimate = [&](bool patriot) {
                        if (!patriot && pantsirBoostingTarget(shot, velocity)) return false;
                        if (patriot && shot.type == missile::Type::Oreshnik && velocity.y > 0.f && distance > 1200.f) return false;
                        const float speed = interceptorProfile(patriot).planningSpeed;
                        const bool reachable = patriot ? (ballistic ?
                            interceptorEstimateShtorm(launch, position, observed, acceleration, speed, limit, flight, aim, horizon, interceptorTargetSpeedLimit(shot, observed)) :
                            shot.type == missile::Type::Kalibr ? interceptorEstimateCruise(shot, launch, position, observed, speed, limit, flight, aim) :
                            interceptorEstimate(launch, position, observed, speed, limit, flight, aim)) :
                            estimatePantsir(launch, position, observed, acceleration, limit, fortState->airDefenseSerial+1u,
                                            flight, aim, ballistic, horizon, interceptorTargetSpeedLimit(shot, observed));
                        return reachable && !interceptBelowWater(pSea, aim) && !islandBlocksIntercept(pIsland, shot, flight, aim);
                    };
                    bool patriot = patriotDue;
                    bool reachable = estimate(patriot);
                    if (!reachable && patriot) { patriot = false; reachable = estimate(false); }
                    else if (!reachable) { patriot = true; reachable = estimate(true); }
                    if (!reachable ||
                        !defenseReactionReady(fortState->airDefenseReaction, owner->GetId(), shot.shotId,
                                              interceptorVariant(shot), fortState->airDefenseSerial+1u, ownerIndex)) continue;
                    const float speed = interceptorProfile(patriot).planningSpeed;
                    const float aimAlt = std::max(0.f, aim.y - (pSea ? pSea->WaveXZ(aim.x, aim.z) : 0.f));
                    const CVECTOR err = interceptorAimError(launch, aim, distance, flight, fortState->airDefenseSerial+1u, ownerIndex, speed, std::sqrt(~observed), aimAlt) +
                                        interceptorTrackingError(shot, flight, fortState->airDefenseSerial+1u, ownerIndex);
                    if (!finalizeInterceptAim(pSea, launch, aim, err) || islandBlocksIntercept(pIsland, shot, flight, aim)) continue;
                    const float arc = std::clamp(std::sqrt(~(aim-launch)) * .02f, 3.f, 20.f);
                    defense.push_back({launch, aim, 0.f, std::max(.05f, flight), arc, 0.f, ++fortState->airDefenseSerial,
                                       owner->GetId(), shot.shotId, interceptorVariant(shot)});
                    auto &i = defense.back();
                    if (patriot) ++fortState->fortPatriotLaunches;
                    i.missileHint = fortState->testMissileCursor - 1;
                    i.blastRadius = interceptorBlastRadius(patriot, i.serial, ownerIndex);
                    i.fuseDelay = interceptorFuseDelay(i.serial, ownerIndex);
                    if (patriot) initializePatriot(i, position);
                    else initializeArcInterceptor(i);
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                    StormMetalMissileVfxBurst(pRS->GetNativeDevice(), &launch.x, patriot ? 7 : 2);
#endif
                    fortState->airDefenseCooldown = .10f + .40f * shotVariation(fortState->airDefenseSerial, ownerIndex, 0x71c3e2b1u);
                    missileSound(patriot ? "phonk_missile_interceptor_patriot" : "phonk_missile_interceptor", launch);
                    if (core.GetEntityPointer(sourceId) != this || phonkOrdnanceGeneration != generation || !seaLive()) return;
                    break;
                }
                }
                // Fort AA shells are bounded to 32 slots per fort. They are not
                // interceptors: no missile can see or evade them.
                const auto applyFortAaHit = [&](FortAaShell &shell, const CVECTOR &contact) {
                    if (!shell.expectedHit) return false;
                    auto *targetOwner = static_cast<SHIP *>(core.GetEntityPointer(shell.missileShip));
                    if (!targetOwner || !targetOwner->bMounted) return false;
                    auto &shots = targetOwner->phonkOrdnance.missiles;
                    const auto it = std::find_if(shots.begin(), shots.end(), [&](const NuclearMissile &shot) {
                        return shot.active && !shot.intercepted && shot.shotId == shell.missileShot &&
                            interceptorVariant(shot) == shell.missileVariant;
                    });
                    if (it == shots.end()) return false;
                    const auto targetPos = nuclearPosition(*it, it->age);
                    if ((~(targetPos-contact)) > shell.hitRadius*shell.hitRadius) return false;
                    ++it->aaBulletHits;
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                    StormMetalMissileVfxContactFlash(pRS->GetNativeDevice(), &targetPos.x, 2);
#endif
                    const uint8_t requiredHits = it->type == missile::Type::Oreshnik ? 8 : (it->type == missile::Type::Kinzhal ? 4 : 3);
                    if (it->aaBulletHits < requiredHits) return true;
                    it->active = false;
                    it->intercepted = true;
                    it->target = targetPos;
                    bool aaRendered = false;
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                    const auto targetVelocity = nuclearVelocity(*it, it->age);
                    const float aaRadius = 5.5f + 4.f * shotVariation(it->shotId, uint32_t(shell.missileVariant) + uint32_t(it->aaBulletHits), 0x3a91e417u);
                    aaRendered = StormMetalClusterImpact(pRS->GetNativeDevice(), &targetPos.x, &targetVelocity.x, 4, aaRadius, 1);
#endif
                    missileSound("phonk_missile_intercept_hit", targetPos);
                    if (!aaRendered) core.Event("Ball_BombExplosion", "fffl", targetPos.x, targetPos.y, targetPos.z, 0);
                    return true;
                };
                for (auto &shell : fortState->fortAaShells) {
                    if (!shell.active) continue;
                    const float previousAge = shell.age;
                    shell.age = std::min(5.f, shell.age + seconds);
                    const auto before = fortAaShellPosition(shell, previousAge);
                    const auto after = fortAaShellPosition(shell, shell.age);
                    if (shell.expectedHit && previousAge < shell.contactTime && shell.age >= shell.contactTime &&
                        applyFortAaHit(shell, fortAaShellPosition(shell, shell.contactTime))) {
                        shell.active = false;
                        continue;
                    }
                    const float water = pSea ? manual_aim::waterContact(before, after,
                        [&](float x, float z) { return pSea->WaveXZ(x, z); }) : 2.f;
                    if (water <= 1.f) {
                        const auto impact = before + (after-before)*water;
                        if (pSea) pSea->StartImpactWave(impact.x, impact.z, 1.5f);
                        shell.active = false;
                        continue;
                    }
                    if (shell.age >= 5.f) shell.active = false;
                }
                // Continuous Fort Anti-Air Autocannons (3 independent mounts, 300..430 rpm each, range 2.5km)
                for (auto &cd : fortState->fortAaCooldowns)
                    cd = std::max(0.f, cd - seconds);
                if (!fort->isDead() && fort->isNormalMode()) {
                    std::array<AICannon *, 3> topGuns{nullptr, nullptr, nullptr};
                    std::array<float, 3> topHeights{-10000.f, -10000.f, -10000.f};
                    const uint32_t totalCannons = fort->GetAllCannonsNum();
                    for (uint32_t c = 0; c < totalCannons; ++c) {
                        auto *cannon = fort->GetCannon(c);
                        if (!cannon || cannon->isDamaged()) continue;
                        const float y = cannon->GetPos().y;
                        for (size_t slot = 0; slot < topGuns.size(); ++slot) {
                            if (y > topHeights[slot]) {
                                for (size_t shift = topGuns.size() - 1; shift > slot; --shift) {
                                    topHeights[shift] = topHeights[shift - 1];
                                    topGuns[shift] = topGuns[shift - 1];
                                }
                                topHeights[slot] = y;
                                topGuns[slot] = cannon;
                                break;
                            }
                        }
                    }
                    const size_t mountCount = topGuns[0] ? (topGuns[1] ? (topGuns[2] ? 3u : 2u) : 1u) : 1u;
                    for (size_t mount = 0; mount < mountCount; ++mount) {
                        if (fortState->fortAaCooldowns[mount] > 0.f) continue;
                        const uint32_t serial = ++fortState->fortAaSerial;
                        fortState->fortAaCooldowns[mount] = .14f + .06f * shotVariation(serial, ownerIndex ^ uint32_t(mount * 0x9e3779b9u), 0x4f12ab89u);
                        AICannon *topGun = topGuns[mount];
                        CVECTOR aaOrigin = fort->GetPos() + CVECTOR(0.f, 30.f, 0.f);
                        if (topGun) {
                            aaOrigin = topGun->GetPos();
                            auto muzzleDirection = topGun->GetDir();
                            if ((~muzzleDirection) > .001f) aaOrigin += !muzzleDirection * 2.5f;
                            aaOrigin.y += .7f;
                        }
                        NuclearMissile *bestTarget = nullptr;
                        SHIP *bestOwner = nullptr;
                        float closestDistSq = 2500.f * 2500.f;
                        const auto checkMissiles = [&](SHIP *candidate) {
                            auto *shooter = candidate ? candidate->GetACharacter() : nullptr;
                            if (!shooter || !Helper.isEnemy(fortCharacter, shooter)) return;
                            auto &missileList = candidate->phonkOrdnance.missiles;
                            for (auto &shot : missileList) {
                                if (!shot.active || shot.intercepted) continue;
                                const auto pos = nuclearPosition(shot, shot.age);
                                const auto rel = pos - aaOrigin;
                                const float distSq = ~rel;
                                if (distSq <= closestDistSq) {
                                    const auto vel = nuclearVelocity(shot, shot.age);
                                    if ((rel | vel) < 0.f) {
                                        closestDistSq = distSq;
                                        bestTarget = &shot;
                                        bestOwner = candidate;
                                    }
                                }
                            }
                        };
                        checkMissiles(this);
                        for (const auto shipId : receivers) {
                            auto *otherShip = static_cast<SHIP *>(core.GetEntityPointer(shipId));
                            if (otherShip && otherShip->bMounted && ATTRIBUTES::IsLive(otherShip->GetACharacter()))
                                checkMissiles(otherShip);
                        }
                        if (bestTarget && bestOwner) {
                            const auto targetPos = nuclearPosition(*bestTarget, bestTarget->age);
                            const auto targetVel = nuclearVelocity(*bestTarget, bestTarget->age);
                            const float dist = std::sqrt(closestDistSq);
                            float bulletFlight = std::max(.05f, dist / 900.f);
                            const auto predictedPos = targetPos + targetVel * bulletFlight;
                            const float spreadRadius = 15.f + dist * 0.015f;
                            const float spreadAngle = shotVariation(serial, ownerIndex, 0x82b419c7u) * 6.2831853f;
                            const float spreadR = spreadRadius * std::sqrt(shotVariation(serial, ownerIndex, 0x3d941a5bu));
                            const CVECTOR aimOffset(std::cos(spreadAngle) * spreadR, (shotVariation(serial, ownerIndex, 0x61a5b821u) * 2.f - 1.f) * spreadR * 0.7f, std::sin(spreadAngle) * spreadR);
                            const auto bulletEnd = predictedPos + aimOffset;
                            const float err = std::sqrt(~(bulletEnd - predictedPos));
                            const float hitThreshold = bestTarget->type == missile::Type::Oreshnik ? 16.f : 8.f;
                            const bool bulletHit = err < hitThreshold;
                            bulletFlight = std::max(.05f, std::sqrt(~(bulletEnd-aaOrigin)) / 900.f);
                            const auto bulletVelocity = (bulletEnd-aaOrigin) / bulletFlight + CVECTOR(0.f, 4.905f * bulletFlight, 0.f);
                            const auto sndEntity = core.GetEntityId("sound");
                            if (sndEntity) {
                                const float vol = .60f + .35f * shotVariation(serial, ownerIndex, 0x93b74151u);
                                int sndId = core.Send_Message(sndEntity, "lsllllllfff", MSG_SOUND_PLAY, "fort_aa_autocannon", SOUND_WAV_3D,
                                                              VOLUME_FX, false, false, false, 0, aaOrigin.x, aaOrigin.y, aaOrigin.z);
                                if (sndId > 0) core.Send_Message(sndEntity, "llf", MSG_SOUND_SET_VOLUME, sndId, vol);
                            }
                            auto &shell = fortState->fortAaShells[fortState->fortAaShellCursor++ % fortState->fortAaShells.size()];
                            shell = {};
                            shell.launch = aaOrigin;
                            shell.velocity = bulletVelocity;
                            shell.contactTime = bulletFlight;
                            shell.hitRadius = hitThreshold;
                            shell.missileShip = bestOwner->GetId();
                            shell.missileShot = bestTarget->shotId;
                            shell.missileVariant = interceptorVariant(*bestTarget);
                            shell.active = true;
                            shell.expectedHit = bulletHit;
                        }
                    }
                }
            }
        std::vector<SHIP *> testShips;
        for (const auto id : receivers) {
            auto *candidate = static_cast<SHIP *>(core.GetEntityPointer(id));
            auto *captain = candidate ? candidate->GetACharacter() : nullptr;
            if (!candidate || !candidate->bMounted || !candidate->GetModel() || !ATTRIBUTES::IsLive(captain)) continue;
            if (!captain->GetAttribute("PhonkTestOwner")) continue;
            testShips.push_back(candidate);
        }
        // Flight is advanced every frame; only target search and launch are batched.
        for (auto *testShip : testShips) {
            auto &enemyState = testShip->phonkOrdnance;
            advanceDefenseReaction(enemyState.testDefenseReaction, seconds);
            auto &enemyDefense = enemyState.testInterceptors;
            std::erase_if(enemyDefense, [](const auto &i) { return i.finished; });
            for (auto &interceptor : enemyDefense) {
                const float previousAge = interceptor.age;
                interceptor.frameStartAge = previousAge;
                interceptor.frameSeconds = seconds;
                interceptor.frameContact = false;
                interceptor.frameWaterTime = -1.f;
                interceptor.frameWaterChecked = false;
                auto *missileOwner = interceptor.missileFort ? nullptr : static_cast<SHIP *>(core.GetEntityPointer(interceptor.missileShip));
                auto fortOwner = interceptor.missileFort ? fortOrdnanceOwner(interceptor.missileShip, interceptor.missileGeneration) : FortOrdnanceOwner{};
                auto *ownerCaptain = missileOwner ? missileOwner->GetACharacter() : fortOwner.fort ? fortOwner.fort->GetACharacter() : nullptr;
                auto *missileState = missileOwner ? &missileOwner->phonkOrdnance : fortOwner.fort ? fortOwner.fort->GetPhonkOrdnance() : nullptr;
                const bool hostile = ATTRIBUTES::IsLive(ownerCaptain) && Helper.isEnemy(testShip->GetACharacter(), ownerCaptain);
                auto *tracked = hostile && missileState ? trackedMissile(missileState->missiles, interceptor) : nullptr;
                if (tracked && tracked->intercepted) tracked = nullptr;
                if (interceptor.patriot) {
                    auto *enemyLoadout = testShip->GetACharacter()->GetAttributeClass("PhonkTest");
                    const bool enemyCustomDef = enemyLoadout && (enemyLoadout->GetAttributeAsDword("Custom", 0) != 0 ||
                        enemyLoadout->GetAttributeAsDword("DefenseSettings", 0) != 0);
                    const uint32_t enemyPerTarget = enemyCustomDef
                        ? std::clamp(enemyLoadout->GetAttributeAsDword("DefensePerTarget", 3u), 1u, 8u) : 3u;
                    stepPatriotInterceptor(interceptor, tracked, testShip->GetACharacter(), enemyDefense, enemyPerTarget);
                } else {
                    updatePantsirCommandGuidance(interceptor, tracked, seconds);
                    interceptor.age = interceptorFinishAge(interceptor, seconds);
                }
                if (active && sonicBoom(interceptor.sonicBoomPlayed, state.sonicSoundCooldown,
                        interceptorPosition(interceptor, previousAge / interceptor.duration),
                        interceptorPosition(interceptor, interceptor.age / interceptor.duration),
                        interceptor.age - previousAge, sonicListener)) {
                    if (core.GetEntityPointer(sourceId) != this || phonkOrdnanceGeneration != generation || !seaLive()) return;
                }
            if (tracked) considerInterceptorEvasion(*tracked, interceptor, previousAge, testShip->GetPos(), pSea);
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                const auto before = interceptorPosition(interceptor, previousAge / interceptor.duration);
                const auto after = interceptorPosition(interceptor, interceptor.age / interceptor.duration);
                const float heatDt = interceptor.age - previousAge;
                if (heatDt > .00001f) {
                    const auto velocity = (after-before) * (1.f / heatDt);
                    if ((~velocity) > 900.f*900.f || interceptor.visualHeat > .0001f)
                        interceptor.visualHeat = advanceReentryHeat(interceptor.visualHeat, velocity, (before.y+after.y)*.5f, heatDt, true);
                }
                if (interceptor.patriot && patriotMotor(interceptor.age))
                    StormMetalMissileVfxSegment(pRS->GetNativeDevice(), &before.x, &after.x, interceptor.age-previousAge, 7);
#endif
            }
        }
        // Bound new AI work independently of the number of ships and fragments.
        // Cursors make each bounded scan resume instead of favouring the first ship.
        state.testControllerClock += seconds;
        const size_t shipsThisFrame = std::min<size_t>(8, testShips.size());
        for (size_t processed = 0; processed < shipsThisFrame; ++processed) {
            auto *testShip = testShips[(state.testShipCursor + processed) % testShips.size()];
            auto &enemyState = testShip->phonkOrdnance;
            enemyState.launchSoundCooldown = std::max(0.f, enemyState.launchSoundCooldown - seconds);
            const auto enemyIndex = testShip->GetACharacter()->GetAttributeAsDword("index", uint32_t(-1));
            auto *testLoadout = testShip->GetACharacter()->GetAttributeClass("PhonkTest");
            const bool customLoadout = testLoadout && testLoadout->GetAttributeAsDword("Custom", 0) != 0;
            const bool defenseSettings = testLoadout && (customLoadout || testLoadout->GetAttributeAsDword("DefenseSettings", 0) != 0);
            const bool customDefense = testLoadout && testLoadout->GetAttributeAsDword("DefenseCustom", customLoadout ? 1 : 0) != 0;
            const auto key = std::string("c") + std::to_string(enemyIndex);
            const bool isTestEnemy = testEnemies && testEnemies->GetAttribute(key.c_str());
            const bool registered = isTestEnemy ||
                                    (testAllies && testAllies->GetAttribute(key.c_str()));
            const float elapsed = enemyState.testLastUpdate < 0.0 ? seconds :
                float(std::clamp(state.testControllerClock - enemyState.testLastUpdate, 0.0, 1.0));
            enemyState.testLastUpdate = state.testControllerClock;
            // The UI interval is the pause after the final round, not time
            // consumed while a staggered salvo is still being launched.
            if (!enemyState.testVolleyRemaining)
                enemyState.testEnemyCooldown = std::max(0.f, enemyState.testEnemyCooldown - elapsed);
            enemyState.testVolleyDelay = std::max(0.f, enemyState.testVolleyDelay - elapsed);
            if (!registered || testShip->isDead()) enemyState.testVolleyRemaining = 0;
            if (registered && !testShip->isDead() && !enemyState.testVolleyRemaining && enemyState.testEnemyCooldown <= 0.f && activeMissileGroups(enemyState.missiles) < maxMissiles) {
                uint32_t random = ++enemyState.testEnemySerial * 0x9e3779b9u ^ uint32_t(testShip->GetId());
                random ^= random >> 16; random *= 0x7feb352du; random ^= random >> 15;
                const float requestedMin = testLoadout ? testLoadout->GetAttributeAsFloat("CooldownMin", 3.f) : 3.f;
                const float requestedMax = testLoadout ? testLoadout->GetAttributeAsFloat("CooldownMax", 10.f) : 10.f;
                const float minInterval = std::clamp(std::isfinite(requestedMin) ? requestedMin : 3.f, customLoadout ? 1.f : 3.f, customLoadout ? 20.f : 10.f);
                const float maxInterval = std::clamp(std::isfinite(requestedMax) ? requestedMax : 10.f, minInterval, customLoadout ? 20.f : 10.f);
                enemyState.testEnemyCooldown = minInterval + (maxInterval-minInterval) * float(random & 65535u) / 65535.f;
                const float choice = shotVariation(enemyState.testEnemySerial, enemyIndex, 0x5e10412du);
                auto kind = randomMissileType(choice);
                const auto selectedType = testLoadout ? testLoadout->GetAttributeAsDword("MissileType", 3) : 3u;
                if (customLoadout && (selectedType < 3 || selectedType == 4 || selectedType == 7)) kind = static_cast<missile::Type>(selectedType);
                const float rawMissileRange = (testLoadout && customLoadout) ? testLoadout->GetAttributeAsFloat("MissileRange", 0.f) : 0.f;
                const float missileRange = (std::isfinite(rawMissileRange) && rawMissileRange > 0.f) ? std::clamp(rawMissileRange, 500.f, 25000.f) : 0.f;
                const float missileRangeSq = missileRange * missileRange;
                const auto withinMissileRange = [&](const CVECTOR &pos) {
                    if (missileRange <= 0.f) return true;
                    const CVECTOR delta = pos - testShip->GetPos();
                    return delta.x * delta.x + delta.z * delta.z <= missileRangeSq;
                };
                std::vector<SHIP *> targets;
                std::vector<AIFort::AI_FORT *> fortTargets;
                const size_t candidateCount = receivers.size() + 1;
                if (AIFort::pAIFort) {
                    for (unsigned fn = 0; fn < AIFort::pAIFort->GetNumForts(); ++fn) {
                        auto *fort = AIFort::pAIFort->GetFort(fn);
                        if (fort && !fort->isDead() && fort->isNormalMode() && fort->GetModel() && ATTRIBUTES::IsLive(fort->GetACharacter()) &&
                            Helper.isEnemy(testShip->GetACharacter(), fort->GetACharacter()) &&
                            withinMissileRange(fort->GetPos()))
                            fortTargets.push_back(fort);
                    }
                }
                const size_t targetBudget = std::min<size_t>(32, candidateCount);
                for (size_t n = 0; n < targetBudget; ++n) {
                    const size_t candidateIndex = (enemyState.testTargetCursor + n) % candidateCount;
                    auto *candidate = candidateIndex == 0 ? this : static_cast<SHIP *>(core.GetEntityPointer(receivers[candidateIndex - 1]));
                    auto *captain = candidate ? candidate->GetACharacter() : nullptr;
                    if (!candidate || candidate == testShip || !candidate->bMounted || candidate->isDead() ||
                        !ATTRIBUTES::IsLive(captain) || !candidate->GetModel()) continue;
                    if (Helper.isEnemy(testShip->GetACharacter(), captain) && withinMissileRange(candidate->GetPos()))
                        targets.push_back(candidate);
                }
                enemyState.testTargetCursor = (enemyState.testTargetCursor + targetBudget) % candidateCount;
                if (!targets.empty() || !fortTargets.empty()) {
                unsigned requested = testLoadout ? std::clamp(testLoadout->GetAttributeAsDword("Volley", 1), 1u, customLoadout ? 16u : 5u) : 1u;
                // Keep the requested volley pending when the live-missile cap is reached.
                // Capacity is checked at each launch; it must not silently discard rounds.
                enemyState.testVolleyRemaining = requested;
                enemyState.testVolleyIndex = 0;
                enemyState.testVolleyRareCooldownApplied = false;
                enemyState.testVolleyDelay = 0.f;
                enemyState.testVolleyType = kind;
                const size_t total = targets.size() + fortTargets.size();
                const size_t pick = (random >> 8) % total;
                if (pick < targets.size()) {
                    enemyState.testVolleyTarget = targets[pick]->GetId();
                    enemyState.testVolleyFortGeneration = 0;
                } else {
                    auto *fort = fortTargets[pick - targets.size()];
                    enemyState.testVolleyTarget = fort->GetModelEID();
                    enemyState.testVolleyFortGeneration = fort->GetPhonkOrdnanceGeneration();
                }
                const auto randomWarhead = (random >> 17) % 6u;
                const auto selectedWarhead = testLoadout ? testLoadout->GetAttributeAsDword("Warhead", 5) : 5u;
                enemyState.testVolleyWarhead = (selectedWarhead >= 1 && selectedWarhead <= 4) ||
                    selectedWarhead == PHONK_WARHEAD_THERMOBARIC || selectedWarhead == PHONK_WARHEAD_TANDEM ||
                    selectedWarhead == PHONK_WARHEAD_KINETIC ? selectedWarhead :
                    (randomWarhead == 0 ? 1u : randomWarhead == 1 ? 2u : randomWarhead == 2 ? 4u : randomWarhead == 3 ? PHONK_WARHEAD_THERMOBARIC : randomWarhead == 4 ? PHONK_WARHEAD_TANDEM : PHONK_WARHEAD_KINETIC);
                if (enemyState.testVolleyWarhead == 3) enemyState.testVolleyWarhead = 1;
                }
            }
            // Both custom and random salvos retain staggered launches.
            // At most one route/launch attempt per visited ship per frame.
            if (enemyState.testVolleyRemaining && enemyState.testVolleyDelay <= 0.f && activeMissileGroups(enemyState.missiles) < maxMissiles) {
                // A volley target can be a ship entity or a fort MODEL entity.
                // Reject other entity types before calling any SHIP virtual method.
                auto *target = dynamic_cast<SHIP *>(core.GetEntityPointer(enemyState.testVolleyTarget));
                auto *captain = target ? target->GetACharacter() : nullptr;
                // Loading a save resets fort ordnance and advances its generation.
                // Capture it at selection; never resolve a queued salvo against a reset fort.
                auto fortTarget = fortOrdnanceOwner(enemyState.testVolleyTarget, enemyState.testVolleyFortGeneration);
                auto *fortCharacter = fortTarget.fort ? fortTarget.fort->GetACharacter() : nullptr;
                const bool validShipTarget = target && target->bMounted && !target->isDead() && ATTRIBUTES::IsLive(captain) &&
                    Helper.isEnemy(testShip->GetACharacter(), captain);
                const bool validFortTarget = fortTarget.fort && !fortTarget.fort->isDead() && fortTarget.fort->isNormalMode() &&
                    fortTarget.fort->GetModel() && ATTRIBUTES::IsLive(fortCharacter) && Helper.isEnemy(testShip->GetACharacter(), fortCharacter);
                if (!validShipTarget && !validFortTarget) {
                    --enemyState.testVolleyRemaining;
                } else {
                const unsigned n = enemyState.testVolleyIndex++;
                if (n) ++enemyState.testEnemySerial;
                const auto selectedType = testLoadout ? testLoadout->GetAttributeAsDword("MissileType", 3) : 3u;
                const bool randomType = !customLoadout || selectedType == 3u;
                const auto kind = randomType ? randomMissileType(shotVariation(enemyState.testEnemySerial, enemyIndex, 0x5e10412du)) :
                                               enemyState.testVolleyType;
                const auto launch = testShip->GetModel()->mtx * CVECTOR(0.f, std::max(4.f, testShip->State.vBoxSize.y * .35f) + 1.5f, 0.f);
                const float across = (float(n % 2u)-.5f) * std::min(8.f, testShip->State.vBoxSize.x*.35f);
                const float along = (float(n / 2u)-1.f) * std::min(10.f, testShip->State.vBoxSize.z*.18f);
                const CVECTOR shotLaunch = launch + testShip->GetModel()->mtx.Vx()*across + testShip->GetModel()->mtx.Vz()*along;
                const float angle = shotVariation(enemyState.testEnemySerial, enemyIndex, 0x591e8c45u) * 6.2831853f;
                const unsigned warhead = enemyState.testVolleyWarhead;
                const float blastScale = .96f + .08f * shotVariation(enemyState.testEnemySerial, enemyIndex, 0xd7125ab3u);
                const float aimScale = kind == missile::Type::Kalibr
                    ? (warhead == 2 ? 1.f : warhead == PHONK_WARHEAD_TANDEM ? .08f : warhead == 0 ? .35f : .16f)
                    : kind == missile::Type::Kinzhal
                    ? (warhead == 2 ? 1.f : warhead == PHONK_WARHEAD_TANDEM ? .15f : warhead == 0 ? .50f : .30f)
                    : (warhead == 0 ? .8f : warhead == 2 ? 1.f : warhead == PHONK_WARHEAD_TANDEM ? .30f : .55f);
                const float spreadRadius = aimScale * missileCoverageRadius(kind, warhead, blastScale, nuclearRadius);
                const float spread = spreadRadius * std::sqrt(shotVariation(enemyState.testEnemySerial, enemyIndex, 0x732b11d9u));
                const CVECTOR offset(std::cos(angle)*spread, 0.f, std::sin(angle)*spread);
                CVECTOR targetCenter = validShipTarget ? target->GetPos() : fortTarget.fort->GetPos();
                if (!validShipTarget && fortTarget.fort->GetAllCannonsNum() > 0) {
                    const uint32_t gunIdx = uint32_t(shotVariation(enemyState.testEnemySerial, enemyIndex, 0x71ab33u) *
                                                     float(fortTarget.fort->GetAllCannonsNum())) %
                                            fortTarget.fort->GetAllCannonsNum();
                    auto *gun = fortTarget.fort->GetCannon(gunIdx);
                    if (gun) targetCenter = gun->GetPos();
                }
                const auto hullAim = validShipTarget
                    ? variedShipHullPoint(target, shotLaunch, pSea, enemyState.testEnemySerial, enemyIndex)
                    : targetCenter + CVECTOR(0.f, 2.f + 8.f * shotVariation(enemyState.testEnemySerial, enemyIndex, 0x18e42bu), 0.f);
                auto incoming = missileTo(shotLaunch, hullAim + offset, int32_t(enemyIndex), kind);
                incoming.launchVelocity = carrierWorldVelocity(*testShip);
                incoming.shotId = enemyState.testEnemySerial;
                varyMissile(incoming, enemyIndex);
                // A steady course must be extrapolated over the full flight;
                // limit lead horizon so ultra-fast targets do not push aim point into obstacles/out-of-range.
                const float maxLeadHorizon = validShipTarget ? std::min(4.f, 600.f / std::max(20.f, std::sqrt(~ShipWorldVelocity(target->State)))) : 0.f;
                const float leadQuality = (!validShipTarget) ? 0.f : ((kind == missile::Type::Kinzhal) ?
                    .88f + .12f * shotVariation(incoming.shotId, enemyIndex, 0x33592b61u) : 1.f);
                for (unsigned lead = 0; lead < 4; ++lead) {
                    const float nominalHorizon = kind == missile::Type::Kinzhal ? std::min(incoming.duration, 8.f) : incoming.duration;
                    const float horizon = std::min(nominalHorizon, maxLeadHorizon);
                    const auto leadVector = validShipTarget ? ShipTurnLead(target->State, horizon) * leadQuality : CVECTOR(0.f);
                    incoming.target = hullAim + offset + leadVector;
                    incoming.duration = missile::duration(kind, {shotLaunch.x, shotLaunch.y, shotLaunch.z},
                        {incoming.target.x, incoming.target.y, incoming.target.z}, incoming.flightVariation);
                }
                incoming.conventional = true;
                incoming.warhead = enemyState.testVolleyWarhead;
                incoming.cluster = incoming.warhead == 2;
                incoming.warheadCount = incoming.cluster ? clusterWarheadCount(kind, 24u, incoming.shotId) : 1u;
                incoming.split = incoming.warheadCount > 1;
                const entid_t routeTarget = validShipTarget ? target->GetId() : 0;
                if (pIsland && !planTerrainRoute(pSea, pIsland, receivers, *testShip, nullptr, incoming,
                        conventionalMissileRadius(kind, incoming.cluster, incoming.warhead) * incoming.blastScale,
                        routeTarget, 12)) {
                    --enemyState.testVolleyRemaining;
                    continue;
                }
                incoming.seeker = true;
                incoming.guidedShip = (incoming.seeker && validShipTarget) ? target->GetId() : 0;
                incoming.lastGuidedPosition = targetCenter;
                incoming.hasLastGuidedPosition = validShipTarget;
                incoming.guidedOffset = hullAim - targetCenter + offset;
                incoming.aimError = offset;
                initializeKinzhalTiming(incoming);
                enemyState.missiles.push_back(incoming);
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                StormMetalMissileVfxBurst(pRS->GetNativeDevice(), &shotLaunch.x, missileVfxType(kind));
#endif
                --enemyState.testVolleyRemaining;
                enemyState.testVolleyDelay = .2f + .15f * shotVariation(enemyState.testEnemySerial, enemyIndex, 0xb192a437u);
                if (enemyState.launchSoundCooldown <= 0.f) {
                    enemyState.launchSoundCooldown = .12f;
                    const auto firingShipId = testShip->GetId();
                    missileSound(missileLaunchSound(kind), shotLaunch);
                    if (core.GetEntityPointer(sourceId) != this || phonkOrdnanceGeneration != generation || !seaLive()) return;
                    if (core.GetEntityPointer(firingShipId) != testShip) return;
                }
                }
            }
        // Each registered ship defends against missiles from actual enemies.
        if (!testShip->isDead() && registered && (!defenseSettings || testLoadout->GetAttributeAsDword("DefenseEnabled", 1) != 0)) {
            const auto setting = [&](const char *name, float fallback, float low, float high) {
                const float value = defenseSettings ? testLoadout->GetAttributeAsFloat(name, fallback) : fallback;
                return std::clamp(std::isfinite(value) ? value : fallback, low, high);
            };
            const float baseRange = setting("DefenseRange", 2000.f, 400.f, 8000.f);
            const float testRange = baseRange * (.7f + .6f * shotVariation(enemyState.airDefenseSerial + 1u, uint32_t(enemyIndex), 0x41a8d2c3u));
            const float testInterval = setting("DefenseInterval", .5f, .1f, 5.f);
            const uint32_t defenseChoice = testLoadout ? testLoadout->GetAttributeAsDword("AirDefenseType", 2) : 2u;
            const bool testPatriot = defenseChoice == 2u ? ((uint32_t(testShip->GetId()) * 0x9e3779b9u) >> 31) != 0 :
                defensePatriot(defenseChoice > 2u ? defenseChoice - 1u : defenseChoice,
                               enemyState.airDefenseSerial + 1u, uint32_t(enemyIndex));
            const float testSpeed = interceptorProfile(testPatriot).planningSpeed;
            const unsigned testMax = defenseSettings ? std::clamp(testLoadout->GetAttributeAsDword("DefenseMax", 4), 1u, 32u) : 4u;
            if (enemyState.testDefenseShip != testShip->GetId()) {
                enemyState.testDefenseShip = testShip->GetId();
                enemyState.testDefenseCooldown = 0.f;
                enemyState.testDefenseScanCooldown = 0.f;
                enemyState.testDefenseReaction = {};
            }
            enemyState.testDefenseCooldown = std::max(0.f, enemyState.testDefenseCooldown - elapsed);
            enemyState.testDefenseScanCooldown = std::max(0.f, enemyState.testDefenseScanCooldown - elapsed);
            auto &enemyDefense = enemyState.testInterceptors;
            const size_t fortCount = AIFort::pAIFort ? AIFort::pAIFort->GetNumForts() : 0;
            const size_t sourceCount = testShips.size() + 1 + fortCount;
            const bool scanDefense = enemyState.testDefenseScanCooldown <= defenseTimerEpsilon && enemyState.testDefenseCooldown <= defenseTimerEpsilon &&
                                     enemyDefense.size() < testMax;
            if (scanDefense) enemyState.testDefenseScanCooldown = .1f;
            for (unsigned scanned = 0; scanDefense && scanned < 64; ++scanned) {
                const size_t sourceIndex = enemyState.testSourceCursor % sourceCount;
                const bool sourceFort = sourceIndex > testShips.size();
                auto *missileOwner = sourceFort ? nullptr : sourceIndex == 0 ? this : testShips[sourceIndex - 1];
                auto *fort = sourceFort && AIFort::pAIFort ? AIFort::pAIFort->GetFort(unsigned(sourceIndex - testShips.size() - 1)) : nullptr;
                auto *ownerCaptain = missileOwner ? missileOwner->GetACharacter() : fort ? fort->GetACharacter() : nullptr;
                auto *missileState = missileOwner ? &missileOwner->phonkOrdnance : fort && fort->GetModel() ? fort->GetPhonkOrdnance() : nullptr;
                if (!missileState || missileOwner == testShip || !ATTRIBUTES::IsLive(ownerCaptain) || !Helper.isEnemy(testShip->GetACharacter(), ownerCaptain) || enemyState.testMissileCursor >= missileState->missiles.size()) {
                    enemyState.testSourceCursor = (sourceIndex + 1) % sourceCount;
                    enemyState.testMissileCursor = 0;
                    continue;
                }
                auto &shot = missileState->missiles[enemyState.testMissileCursor++];
                if (!airDefenseTarget(shot)) continue;
                const unsigned testPerTarget = defenseSettings ? std::clamp(testLoadout->GetAttributeAsDword("DefensePerTarget", 3u), 1u, 8u) : 3u;
                const auto assignedToShot = std::count_if(enemyDefense.begin(), enemyDefense.end(), [&](const auto &launched) {
                    return interceptorStillChasing(launched) && launched.missileShot == shot.shotId && launched.missileVariant == interceptorVariant(shot);
                });
                if (assignedToShot >= testPerTarget) continue;
                const auto position = nuclearPosition(shot, shot.age);
                CVECTOR shtormVelocity, shtormAcceleration;
                float forecastHorizon = 3.f;
                if (observeBallistic(shot.type)) observeShtorm(shot, position, shtormVelocity, shtormAcceleration, &forecastHorizon);
                const auto currentVelocity = observeBallistic(shot.type) ? shtormVelocity : nuclearVelocity(shot, shot.age);
                const auto relative = position - testShip->GetPos();
                if ((~relative) > testRange*testRange ||
                    ((relative | currentVelocity) >= 0.f && !risingCarrierThreat(shot, testShip->GetPos(), currentVelocity, testRange)) ||
                    !interceptorForwardSector(testShip->GetModel()->mtx.Vz(), testShip->GetPos(), position)) continue;
                const auto launch = testShip->GetModel()->mtx * CVECTOR(0.f, std::max(4.f, testShip->State.vBoxSize.y * .35f) + 1.5f, 0.f);
                float hi = 0.f;
                CVECTOR target;
                const auto observedVelocity = observeBallistic(shot.type) ? shtormVelocity : nuclearVelocity(shot, std::max(0.f, shot.age - .12f));
                const float distance = std::sqrt(~relative);
                if (distance < 65.f) continue;
                const float closing = distance > .001f ? std::max(1.f, -(relative | currentVelocity) / distance) : 1.f;
                const float approachTime = std::clamp(distance / closing, .05f, 60.f);
                const float limit = std::min(customDefense ? 60.f : 2.f, approachTime);
                bool reachable = testPatriot && !(shot.type == missile::Type::Oreshnik && currentVelocity.y > 0.f && distance > 1200.f) && (observeBallistic(shot.type) ?
                    interceptorEstimateShtorm(launch, position, shtormVelocity, shtormAcceleration, testSpeed, limit, hi, target, forecastHorizon, interceptorTargetSpeedLimit(shot, shtormVelocity)) : shot.type == missile::Type::Kalibr ?
                    interceptorEstimateCruise(shot, launch, position, observedVelocity, testSpeed, limit, hi, target) :
                    interceptorEstimate(launch, position, observedVelocity, testSpeed, limit, hi, target));
                if (!testPatriot && !pantsirBoostingTarget(shot, currentVelocity)) {
                    const auto accel = observeBallistic(shot.type) ? shtormAcceleration : observedMissileAcceleration(shot, observedVelocity);
                    const auto velocity = observedVelocity + (shot.type == missile::Type::Kalibr ? accel*std::min(.12f, std::max(0.f, shot.age)) : CVECTOR(0.f));
                    reachable = estimatePantsir(launch, position, velocity, accel, limit, enemyState.airDefenseSerial+1u, hi, target, observeBallistic(shot.type), forecastHorizon, interceptorTargetSpeedLimit(shot, velocity));
                }
                if (!reachable) continue;
                if (interceptBelowWater(pSea, target)) continue;
                if (islandBlocksIntercept(pIsland, shot, hi, target)) continue;
                if (!interceptorForwardSector(testShip->GetModel()->mtx.Vz(), launch, target)) continue;
                const float aimAlt = std::max(0.f, target.y - (pSea ? pSea->WaveXZ(target.x, target.z) : 0.f));
                const CVECTOR err = interceptorAimError(launch, target, std::sqrt(~relative), hi, enemyState.airDefenseSerial + 1u, uint32_t(enemyIndex), testSpeed, std::sqrt(~observedVelocity), aimAlt) +
                                    interceptorTrackingError(shot, hi, enemyState.airDefenseSerial + 1u, uint32_t(enemyIndex));
                if (!finalizeInterceptAim(pSea, launch, target, err)) continue;
                if (!interceptorForwardSector(testShip->GetModel()->mtx.Vz(), launch, target)) continue;
                const entid_t ownerId = sourceFort ? fort->GetModelEID() : missileOwner->GetId();
                if (!defenseReactionReady(enemyState.testDefenseReaction, ownerId, shot.shotId,
                                          interceptorVariant(shot), enemyState.airDefenseSerial + 1u, uint32_t(enemyIndex))) continue;
                const float arc = std::clamp(std::sqrt(~(target-launch)) * .02f, 3.f, 20.f);
                enemyDefense.push_back({launch, target, 0.f, std::max(.05f, hi), arc, 0.f, ++enemyState.airDefenseSerial, ownerId, shot.shotId, interceptorVariant(shot)});
                enemyDefense.back().blastRadius = interceptorBlastRadius(testPatriot, enemyState.airDefenseSerial, uint32_t(enemyIndex));
                enemyDefense.back().fuseDelay = interceptorFuseDelay(enemyState.airDefenseSerial, uint32_t(enemyIndex));
                enemyDefense.back().missileHint = enemyState.testMissileCursor - 1;
                enemyDefense.back().missileFort = sourceFort;
                enemyDefense.back().missileGeneration = sourceFort ? fort->GetPhonkOrdnanceGeneration() : 0;
                enemyDefense.back().launchVelocity = carrierWorldVelocity(*testShip);
                if (testPatriot) initializePatriot(enemyDefense.back(), position);
                else initializeArcInterceptor(enemyDefense.back());
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                if (testPatriot) StormMetalMissileVfxBurst(pRS->GetNativeDevice(), &launch.x, 7);
#endif
                const float intervalVar = .7f + .6f * shotVariation(enemyState.airDefenseSerial, uint32_t(enemyIndex), 0x82b3f10du);
                enemyState.testDefenseCooldown = testInterval * (testPatriot && !customDefense ? 1.2f : 1.f) * intervalVar;
                missileSound(testPatriot ? "phonk_missile_interceptor_patriot" : "phonk_missile_interceptor", launch);
                break;
            }
        } else enemyState.retireTestInterceptors = true;
        }
        if (!testShips.empty()) state.testShipCursor = (state.testShipCursor + shipsThisFrame) % testShips.size();
        const float defenseInterval = std::clamp(mode->GetAttributeAsFloat("AirDefenseInterval", .15f), .1f, 5.f);
        const auto defenseMax = std::clamp(mode->GetAttributeAsDword("AirDefenseMax", 12), 1u, 32u);
        const auto defensePerTarget = std::clamp(mode->GetAttributeAsDword("AirDefensePerTarget", 3), 1u, 8u);
        const auto playerDefenseType = mode->GetAttributeAsDword("AirDefenseType", 3);
        const bool playerPatriot = defensePatriot(playerDefenseType, state.airDefenseSerial + 1u, uint32_t(defender));
        const float interceptorSpeed = interceptorProfile(playerPatriot).planningSpeed;
        if (enabled && available && defender >= 0 && state.airDefenseCooldown <= defenseTimerEpsilon && state.airDefenseScanCooldown <= defenseTimerEpsilon && state.interceptors.size() < defenseMax)
        {
            airdefense::Contact contact;
            state.airDefenseScanCooldown = std::min(defenseInterval, .1f);
            entid_t missileShip = 0; uint32_t missileShot = 0, missileVariant = 0; size_t missileHint = 0;
            bool missileFort = false; uint64_t missileGeneration = 0;
            float bestThreatTime = std::numeric_limits<float>::infinity();
            const CVECTOR defenseStart = GetModel()->mtx * CVECTOR(0.f, std::max(4.f, State.vBoxSize.y * .35f) + 1.5f, -State.vBoxSize.z * .15f);
            uint32_t defenseVariation = (state.airDefenseSerial + 1u) * 0x9e3779b9u;
            defenseVariation ^= defenseVariation >> 16; defenseVariation *= 0x7feb352du; defenseVariation ^= defenseVariation >> 15;
            const float defenseSpeedScale = .96f + .08f * (float(defenseVariation & 65535u) / 65535.f);
            struct MissileSource { entid_t id; uint64_t generation; bool fort; ATTRIBUTES *captain; OrdnanceState *state; };
            std::vector<MissileSource> missileSources;
            for (auto *ship : testShips)
                missileSources.push_back({ship->GetId(), ship->phonkOrdnanceGeneration, false, ship->GetACharacter(), &ship->phonkOrdnance});
            if (AIFort::pAIFort)
                for (unsigned n = 0; n < AIFort::pAIFort->GetNumForts(); ++n) {
                    auto *fort = AIFort::pAIFort->GetFort(n);
                    if (fort && fort->GetPhonkOrdnance() && fort->GetModel())
                        missileSources.push_back({fort->GetModelEID(), fort->GetPhonkOrdnanceGeneration(), true,
                                                  fort->GetACharacter(), fort->GetPhonkOrdnance()});
                }
            size_t traversedSources = 0;
            for (unsigned scanned = 0; scanned < 128 && !missileSources.empty() && traversedSources < missileSources.size(); ++scanned) {
                const size_t sourceIndex = state.playerSourceCursor % missileSources.size();
                const auto &source = missileSources[sourceIndex];
                auto *captain = source.captain;
                auto &shots = source.state->missiles;
                if (!ATTRIBUTES::IsLive(captain) || !Helper.isEnemy(character, captain) || state.playerMissileCursor >= shots.size()) {
                    state.playerSourceCursor = (sourceIndex + 1) % missileSources.size();
                    state.playerMissileCursor = 0;
                    ++traversedSources;
                    continue;
                }
                const auto &incoming = shots[state.playerMissileCursor++];
                if (!airDefenseTarget(incoming)) continue;
                const auto position = nuclearPosition(incoming, incoming.age);
                CVECTOR shtormVelocity, shtormAcceleration;
                float forecastHorizon = 3.f;
                if (observeBallistic(incoming.type)) observeShtorm(incoming, position, shtormVelocity, shtormAcceleration, &forecastHorizon);
                const auto velocity = observeBallistic(incoming.type) ? shtormVelocity : nuclearVelocity(incoming, incoming.age);
                const auto rel = position - GetPos();
                const float speedSquared = velocity.x*velocity.x + velocity.z*velocity.z;
                if ((~rel) > range*range) continue;
                float threatTime;
                const bool needsRiseEligibility = (rel | velocity) >= 0.f || speedSquared < 1.f;
                if (needsRiseEligibility) {
                    if (!risingCarrierThreat(incoming, GetPos(), velocity, range)) continue;
                    // The ordinary closest-pass value is undefined for a
                    // vertical rise. Keep imminent contacts ahead in the queue.
                    threatTime = incoming.duration - incoming.age;
                } else {
                    const float approach = std::max(0.f, -(rel.x*velocity.x + rel.z*velocity.z) / speedSquared);
                    const float missX = rel.x + velocity.x*approach, missZ = rel.z + velocity.z*approach;
                    threatTime = approach + std::hypot(missX, missZ) / std::max(100.f, std::sqrt(speedSquared));
                }
                if (!std::isfinite(threatTime) || threatTime >= bestThreatTime) continue;
                const auto assigned = std::count_if(state.interceptors.begin(), state.interceptors.end(), [&](const auto &launched) {
                    return interceptorStillChasing(launched) && launched.missileShip == source.id && launched.missileFort == source.fort &&
                        launched.missileShot == incoming.shotId && launched.missileVariant == interceptorVariant(incoming);
                });
                if (assigned >= defensePerTarget || (economical && assigned > 0 && threatTime > 2.f)) continue;
                // Rank only targets that this interceptor can actually reach;
                // an impossible first choice must not mask the next threat.
                const float limit = std::min(60.f, std::max(.05f, threatTime));
                float candidateFlight = 0.f;
                CVECTOR candidateTarget;
                const auto stale = observeBallistic(incoming.type) ? velocity : nuclearVelocity(incoming, std::max(0.f, incoming.age - .12f));
                bool reachable = playerPatriot && !(incoming.type == missile::Type::Oreshnik && velocity.y > 0.f && std::sqrt(~rel) > 1200.f) && (observeBallistic(incoming.type) ?
                    interceptorEstimateShtorm(defenseStart, position, shtormVelocity, shtormAcceleration, interceptorSpeed / defenseSpeedScale, limit, candidateFlight, candidateTarget, forecastHorizon, interceptorTargetSpeedLimit(incoming, shtormVelocity)) :
                    incoming.type == missile::Type::Kalibr ?
                    interceptorEstimateCruise(incoming, defenseStart, position, stale, interceptorSpeed / defenseSpeedScale, limit, candidateFlight, candidateTarget) :
                    interceptorEstimate(defenseStart, position, stale, interceptorSpeed / defenseSpeedScale, limit, candidateFlight, candidateTarget));
                if (!playerPatriot && !pantsirBoostingTarget(incoming, velocity)) {
                    const auto accel = observeBallistic(incoming.type) ? shtormAcceleration : observedMissileAcceleration(incoming, stale);
                    const auto observed = stale + (incoming.type == missile::Type::Kalibr ? accel*std::min(.12f, std::max(0.f, incoming.age)) : CVECTOR(0.f));
                    reachable = estimatePantsir(defenseStart, position, observed, accel, limit, state.airDefenseSerial+1u, candidateFlight, candidateTarget, observeBallistic(incoming.type), forecastHorizon, interceptorTargetSpeedLimit(incoming, observed));
                }
                if (!reachable && (needsRiseEligibility || !(playerPatriot && incoming.type == missile::Type::Oreshnik))) continue;
                if (reachable && interceptBelowWater(pSea, candidateTarget)) continue;
                if (reachable && islandBlocksIntercept(pIsland, incoming, candidateFlight, candidateTarget)) continue;
                if (economical && !playerPatriot && reachable) {
                    // A fixed-aim interceptor should wait for a better track if
                    // the target is not yet urgent and the timing corridor is
                    // much wider than its proximity fuse.
                    const float observedSpeed = std::sqrt(~velocity);
                    const float candAlt = std::max(0.f, candidateTarget.y - (pSea ? pSea->WaveXZ(candidateTarget.x, candidateTarget.z) : 0.f));
                    const float timingError = interceptorTimingUncertainty(candidateFlight, candAlt);
                    const float corridor = interceptorAimSpread(std::sqrt(~rel), candidateFlight, interceptorSpeed, observedSpeed, candAlt) + observedSpeed * timingError;
                    if (std::isfinite(corridor) && corridor > 105.f && threatTime > candidateFlight + 1.5f) continue;
                }
                contact.position = position; contact.velocity = velocity; contact.acceleration = CVECTOR(0.f);
                missileShip = source.id; missileFort = source.fort; missileGeneration = source.generation;
                missileShot = incoming.shotId; missileVariant = interceptorVariant(incoming);
                missileHint = state.playerMissileCursor - 1; bestThreatTime = threatTime;
            }
            airdefense::Contact shell;
            const bool shellFound = airdefense::bridge.acquire(airdefense::bridge.context, defender, GetPos(), range, 128,
                                           &state.airDefenseScanCursor, &shell);
            const bool shellCovered = economical && shellFound && std::any_of(state.interceptors.begin(), state.interceptors.end(), [&](const auto &launched) {
                if (launched.finished) return false;
                const float remaining = launched.patriot ?
                    std::sqrt(~(launched.target - launched.position)) / std::max(400.f, std::sqrt(~launched.velocity)) :
                    std::max(0.f, launched.duration - launched.age);
                const auto predicted = shell.position + shell.velocity * remaining + shell.acceleration * (.5f * remaining * remaining);
                return (~(predicted - launched.target)) <= launched.blastRadius * launched.blastRadius;
            });
            float shellFlight = shellFound ? std::clamp(std::sqrt(~(shell.position-defenseStart)) / interceptorSpeed * defenseSpeedScale, .15f, 60.f) : 0.f;
            if (shellFound) for (unsigned n = 0; n < 3; ++n) {
                const auto predicted = shell.position + shell.velocity*shellFlight + shell.acceleration*(.5f*shellFlight*shellFlight);
                if (!manual_aim::finite(predicted)) break;
                shellFlight = std::clamp(std::sqrt(~(predicted-defenseStart)) / interceptorSpeed * defenseSpeedScale, .15f, 60.f);
            }
            bool shellReachable = shellFound && std::isfinite(shell.timeToApproach) && shell.timeToApproach > 0.f && shellFlight <= shell.timeToApproach;
            if (shellFound && !playerPatriot && std::isfinite(shell.timeToApproach) && shell.timeToApproach > 0.f) {
                CVECTOR shellTarget;
                shellReachable = estimatePantsir(defenseStart, shell.position, shell.velocity, shell.acceleration,
                                                std::min(60.f, shell.timeToApproach), state.airDefenseSerial+1u, shellFlight, shellTarget) &&
                                 !interceptBelowWater(pSea, shellTarget);
            } else if (shellReachable) {
                const CVECTOR shellTarget = shell.position + shell.velocity*shellFlight + shell.acceleration*(.5f*shellFlight*shellFlight);
                if (interceptBelowWater(pSea, shellTarget)) shellReachable = false;
            }
            if (shellReachable && !shellCovered && shell.timeToApproach < bestThreatTime) {
                contact = shell; missileShip = 0; missileShot = 0; missileVariant = 0; missileFort = false; missileGeneration = 0;
            }
            const bool found = missileShip || (shellReachable && !shellCovered && std::isfinite(contact.timeToApproach) && contact.timeToApproach > 0.f);
            if (found && manual_aim::finite(contact.position) &&
                manual_aim::finite(contact.velocity) && manual_aim::finite(contact.acceleration))
            {
                const CVECTOR start = GetModel()->mtx * CVECTOR(0.f, std::max(4.f, State.vBoxSize.y * .35f) + 1.5f, -State.vBoxSize.z * .15f);
                uint32_t variation = ++state.airDefenseSerial * 0x9e3779b9u;
                variation ^= variation >> 16; variation *= 0x7feb352du; variation ^= variation >> 15;
                const float unit = float(variation & 65535u) / 65535.f;
                const float speedScale = .96f + .08f*unit;
                float flight = std::clamp(std::sqrt(~(contact.position-start)) / interceptorSpeed * speedScale, .15f, 60.f);
                CVECTOR target;
                bool reachable = true;
                NuclearMissile *tracked = nullptr;
                auto *trackedShip = missileShip && !missileFort ? static_cast<SHIP *>(core.GetEntityPointer(missileShip)) : nullptr;
                auto trackedFort = missileFort ? fortOrdnanceOwner(missileShip, missileGeneration) : FortOrdnanceOwner{};
                auto *trackedState = trackedShip ? &trackedShip->phonkOrdnance : trackedFort.fort ? trackedFort.fort->GetPhonkOrdnance() : nullptr;
                if (trackedState && missileHint < trackedState->missiles.size())
                    tracked = &trackedState->missiles[missileHint];
                if (tracked) {
                    const auto observedVelocity = observeBallistic(tracked->type) ? contact.velocity : nuclearVelocity(*tracked, std::max(0.f, tracked->age - .12f));
                    const float limit = std::min(60.f, std::max(.05f, bestThreatTime));
                    CVECTOR shtormVelocity, shtormAcceleration;
                    float forecastHorizon = 3.f;
                    if (observeBallistic(tracked->type)) observeShtorm(*tracked, contact.position, shtormVelocity, shtormAcceleration, &forecastHorizon);
                    reachable = observeBallistic(tracked->type) ?
                        interceptorEstimateShtorm(start, contact.position, shtormVelocity, shtormAcceleration, interceptorSpeed / speedScale, limit, flight, target, forecastHorizon, interceptorTargetSpeedLimit(*tracked, shtormVelocity)) : tracked->type == missile::Type::Kalibr ?
                        interceptorEstimateCruise(*tracked, start, contact.position, observedVelocity, interceptorSpeed / speedScale, limit, flight, target) :
                        interceptorEstimate(start, contact.position, observedVelocity, interceptorSpeed / speedScale, limit, flight, target);
                } else {
                for (unsigned n = 0; n < 3; ++n) {
                    const CVECTOR predicted = contact.position + contact.velocity*flight + contact.acceleration*(.5f*flight*flight);
                    if (!manual_aim::finite(predicted)) break;
                    flight = std::clamp(std::sqrt(~(predicted-start)) / interceptorSpeed * speedScale, .15f, 60.f);
                }
                target = contact.position + contact.velocity*flight + contact.acceleration*(.5f*flight*flight);
                reachable = std::isfinite(contact.timeToApproach) && contact.timeToApproach > 0.f && flight <= contact.timeToApproach;
                }
                if (!playerPatriot) {
                    CVECTOR observed = contact.velocity, accel = contact.acceleration;
                    bool ballistic = false;
                    float forecastHorizon = 3.f;
                    if (tracked) {
                        ballistic = observeBallistic(tracked->type);
                        if (ballistic) observeShtorm(*tracked, contact.position, observed, accel, &forecastHorizon);
                        else {
                            observed = nuclearVelocity(*tracked, std::max(0.f, tracked->age-.12f));
                            accel = observedMissileAcceleration(*tracked, observed);
                            if (tracked->type == missile::Type::Kalibr) observed += accel*std::min(.12f, std::max(0.f, tracked->age));
                        }
                    }
                    const float limit = tracked ? std::min(60.f, std::max(.05f, bestThreatTime)) : std::min(60.f, contact.timeToApproach);
                    const float maximumSpeed = tracked ? interceptorTargetSpeedLimit(*tracked, observed) : std::numeric_limits<float>::infinity();
                    reachable = estimatePantsir(start, contact.position, observed, accel, limit, state.airDefenseSerial, flight, target, ballistic, forecastHorizon, maximumSpeed);
                }
                if (reachable && tracked && islandBlocksIntercept(pIsland, *tracked, flight, target)) reachable = false;
                if (reachable && interceptBelowWater(pSea, target)) reachable = false;
                if (reachable && manual_aim::finite(target)) {
                    const float aimAlt = std::max(0.f, target.y - (pSea ? pSea->WaveXZ(target.x, target.z) : 0.f));
                    CVECTOR err = interceptorAimError(start, target, std::sqrt(~(contact.position-start)), flight, state.airDefenseSerial, uint32_t(defender), interceptorSpeed, std::sqrt(~contact.velocity), aimAlt);
                    if (tracked) err += interceptorTrackingError(*tracked, flight, state.airDefenseSerial, uint32_t(defender));
                    if (finalizeInterceptAim(pSea, start, target, err) &&
                        defenseReactionReady(state.airDefenseReaction, missileShip, missileShot, missileVariant,
                                             state.airDefenseSerial, uint32_t(defender))) {
                    const float distance = std::sqrt(~(target-start));
                    const float arc = std::clamp(distance * .02f, 3.f, 20.f);
                    const float lateral = (float(variation >> 16) / 65535.f * 2.f - 1.f) * std::min(12.f, distance*.015f);
                    state.interceptors.push_back({start, target, 0.f, flight, arc, lateral, state.airDefenseSerial, missileShip, missileShot, missileVariant});
                    state.interceptors.back().blastRadius = interceptorBlastRadius(playerPatriot, state.airDefenseSerial, uint32_t(defender));
                    state.interceptors.back().fuseDelay = interceptorFuseDelay(state.airDefenseSerial, uint32_t(defender));
                    state.interceptors.back().missileHint = missileHint;
                    state.interceptors.back().missileFort = missileFort;
                    state.interceptors.back().missileGeneration = missileGeneration;
                    state.interceptors.back().launchVelocity = carrierWorldVelocity(*this);
                    if (playerPatriot) initializePatriot(state.interceptors.back(), contact.position);
                    else initializeArcInterceptor(state.interceptors.back());
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
                    StormMetalMissileVfxBurst(pRS->GetNativeDevice(), &start.x, playerPatriot ? 7 : 2);
#endif
                    state.airDefenseCooldown = defenseInterval;
                    missileSound(playerPatriot ? "phonk_missile_interceptor_patriot" : "phonk_missile_interceptor", start);
                    }
                }
            }
        }
        std::erase_if(state.interceptors, [](const auto &i) { return i.finished; });
        for (auto &interceptor : state.interceptors)
        {
            const float previousAge = interceptor.age;
            interceptor.frameStartAge = previousAge;
            interceptor.frameSeconds = seconds;
            interceptor.frameContact = false;
            interceptor.frameWaterTime = -1.f;
            interceptor.frameWaterChecked = false;
            NuclearMissile *tracked = nullptr;
            if (interceptor.missileShip) {
                auto *owner = interceptor.missileFort ? nullptr : static_cast<SHIP *>(core.GetEntityPointer(interceptor.missileShip));
                auto fort = interceptor.missileFort ? fortOrdnanceOwner(interceptor.missileShip, interceptor.missileGeneration) : FortOrdnanceOwner{};
                auto *ownerCharacter = owner ? owner->GetACharacter() : fort.fort ? fort.fort->GetACharacter() : nullptr;
                auto *ownerState = owner ? &owner->phonkOrdnance : fort.fort ? fort.fort->GetPhonkOrdnance() : nullptr;
                if (ownerState && ATTRIBUTES::IsLive(ownerCharacter) && Helper.isEnemy(character, ownerCharacter)) {
                    tracked = trackedMissile(ownerState->missiles, interceptor);
                    if (tracked && tracked->intercepted) tracked = nullptr;
                }
            }
            if (interceptor.patriot) stepPatriotInterceptor(interceptor, tracked, character, state.interceptors, defensePerTarget);
            else {
                updatePantsirCommandGuidance(interceptor, tracked, seconds);
                interceptor.age = interceptorFinishAge(interceptor, seconds);
            }
            if (sonicBoom(interceptor.sonicBoomPlayed, state.sonicSoundCooldown,
                    interceptorPosition(interceptor, previousAge / interceptor.duration),
                    interceptorPosition(interceptor, interceptor.age / interceptor.duration),
                    interceptor.age - previousAge, sonicListener)) {
                if (core.GetEntityPointer(sourceId) != this || phonkOrdnanceGeneration != generation || !seaLive()) return;
            }
            if (tracked) considerInterceptorEvasion(*tracked, interceptor, previousAge, GetPos(), pSea);
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
            const auto position = [&](float age) { return interceptorPosition(interceptor, age / interceptor.duration); };
            const auto before = position(previousAge), after = position(interceptor.age);
            const float heatDt = interceptor.age - previousAge;
            if (heatDt > .00001f) {
                const auto velocity = (after-before) * (1.f / heatDt);
                if ((~velocity) > 900.f*900.f || interceptor.visualHeat > .0001f)
                    interceptor.visualHeat = advanceReentryHeat(interceptor.visualHeat, velocity, (before.y+after.y)*.5f, heatDt, true);
            }
            auto axis=after-before; if ((~axis)>.001f) axis=!axis; else axis=CVECTOR(0.f);
            const auto tailBefore=before-axis*2.f, tailAfter=after-axis*2.f;
            if (interceptor.patriot && patriotMotor(interceptor.age))
                StormMetalMissileVfxSegment(pRS->GetNativeDevice(), &tailBefore.x, &tailAfter.x, interceptor.age-previousAge, 7);
#endif
        }
    }
    else {
        state.interceptors.clear();
        if (GetACharacter()->GetAttributeAsDword("MainCharacter", 0) && AIFort::pAIFort)
            for (unsigned n = 0; n < AIFort::pAIFort->GetNumForts(); ++n) {
                auto *fort = AIFort::pAIFort->GetFort(n);
                if (auto *fortState = fort ? fort->GetPhonkOrdnance() : nullptr)
                    fortState->interceptors.clear();
            }
    }

    // -------------------------------------------------------------
    // Harpoon Cable Simulation & Physics Towing
    // -------------------------------------------------------------
    if (active)
    {
        if (activated("Phonk_HarpoonRelease"))
        {
            state.harpoonCables.clear();
        }
        const bool winching = held("Phonk_HarpoonWinch");
        auto *myModel = GetModel();
        const auto towVelocity = [](SHIP &ship)
        {
            // Phonk drift stores true world velocity; State reports its unsigned speed.
            if (ship.PhonkMotionAllowed() && ship.phonkDrift.initialized)
                return CVECTOR(KNOTS2METERS(ship.phonkDrift.worldX), 0.f,
                               KNOTS2METERS(ship.phonkDrift.worldZ));
            return ShipWorldVelocity(ship.State);
        };
        const auto towMass = [](const SHIP &ship)
        {
            const float weight = ship.State.fWeight;
            return std::isfinite(weight) ? std::max(1.f, weight) : 1.f;
        };
        CVECTOR towReaction(0.f, 0.f, 0.f);
        for (auto &cable : state.harpoonCables)
        {
            if (!cable.active) continue;
            cable.age += seconds;
            auto *targetShip = static_cast<SHIP *>(core.GetEntityPointer(cable.targetShip));
            if (!targetShip || !targetShip->bMounted || !targetShip->GetModel() || targetShip->isDead())
            {
                cable.active = false;
                continue;
            }
            const auto p1 = ShipLocalToWorld(*this, cable.playerLocalAnchor);
            const auto p2 = ShipLocalToWorld(*targetShip, cable.targetLocalAnchor);
            const CVECTOR delta(p2.x - p1.x, 0.f, p2.z - p1.z);
            const float distance = std::sqrt(~delta);
            if (!std::isfinite(distance) || distance < 0.1f) continue;
            if (winching)
                cable.restingLength = std::max(22.f, cable.restingLength - 36.f * seconds);
            if (distance <= cable.restingLength) continue;

            // A tow opposes horizontal separation with taut inextensible rope tension
            // and off-center anchor yaw alignment while preserving native heave/flotation.
            const CVECTOR dir = delta / distance;
            const float stretch = distance - cable.restingLength;
            const float separatingSpeed = (towVelocity(*targetShip) - towVelocity(*this)) | dir;
            const float tautDamping = separatingSpeed > 0.f ? separatingSpeed * 6.4f : separatingSpeed * 1.4f;
            const float acceleration = std::clamp(stretch * 6.8f + tautDamping, 0.f, 85.f);
            const float massRatio = towMass(*targetShip) / towMass(*this);
            const float targetAccel = acceleration / (1.f + 0.65f * massRatio);
            const CVECTOR targetLever(p2.x - targetShip->State.vPos.x, 0.f, p2.z - targetShip->State.vPos.z);
            const float leverSpan = std::max(6.f, targetShip->State.vBoxSize.z * 0.45f);
            const float torqueCross = targetLever.z * (-dir.x) - targetLever.x * (-dir.z);
            const float yawImpulse = std::clamp((torqueCross / (leverSpan * leverSpan)) * targetAccel * 0.55f, -1.35f, 1.35f) * seconds;
            targetShip->ApplyHullContactMotion(dir * (-targetAccel * seconds), yawImpulse,
                                               targetShip->State.vPos, targetShip->State.vAng.y, 0);
            towReaction += dir * (std::min(targetAccel * massRatio * 0.5f, 3.5f * std::min(1.f, massRatio)) * seconds);

            // Enforce tight physical rope length cap (no rubber-band infinite stretch).
            const float allowedStretch = std::clamp(cable.restingLength * 0.06f, 2.0f, 7.5f);
            const float excess = std::max(0.f, stretch - allowedStretch);
            if (excess > 0.f) {
                const float correction = std::min(excess * (1.f - std::exp(-14.f * seconds)), 140.f * seconds);
                targetShip->State.vPos.x -= dir.x * correction;
                targetShip->State.vPos.z -= dir.z * correction;
            }
        }
        const float reaction = std::sqrt(~towReaction);
        if (std::isfinite(reaction) && reaction > 0.f)
            ApplyHullContactMotion(towReaction * std::min(1.f, 3.5f * seconds / reaction),
                                   0.f, State.vPos, State.vAng.y, 0);
        std::erase_if(state.harpoonCables, [](const auto &c) { return !c.active; });

        // Advance flying harpoon projectiles
        for (auto &proj : state.harpoonProjectiles)
        {
            if (!proj.active) continue;
            proj.age += seconds;
            if (proj.age > 3.5f || !myModel) { proj.active = false; continue; }
            const CVECTOR nextPos = proj.position + proj.velocity * seconds;
            if (const auto impact = traceHarpoon(proj.position, nextPos); impact.ship) {
                auto *receiver = impact.ship;
                const auto hitWorld = proj.position + (nextPos - proj.position) * impact.fraction;
                HarpoonCable cable;
                cable.playerLocalAnchor = proj.playerLocalAnchor;
                cable.targetShip = receiver->GetId();
                cable.targetLocalAnchor = ShipWorldToLocal(*receiver, hitWorld);
                const auto myAnchorWorld = myModel->mtx * cable.playerLocalAnchor;
                cable.restingLength = std::max(25.f, std::sqrt(~(hitWorld - myAnchorWorld)));
                cable.active = true;
                // One cable per target: stacked cables multiplied the tow force
                // and position correction with every 0.25 s click.
                std::erase_if(state.harpoonCables, [&](const auto &c) { return c.targetShip == cable.targetShip; });
                state.harpoonCables.push_back(cable);
                proj.active = false;
                receiver->ApplyHullContactMotion(proj.velocity * .05f, 0.f, receiver->State.vPos, receiver->State.vAng.y, 0);
            }
            proj.position = nextPos;
        }
        std::erase_if(state.harpoonProjectiles, [](const auto &p) { return !p.active; });
    }
    else if (!state.harpoonCables.empty() || !state.harpoonProjectiles.empty())
    {
        // Release is only readable while Phonk is active. Without this, turning
        // the mode off (or dying) froze harpoons in the air and left cables that
        // yanked a far-away target back on re-activation with a stale length.
        state.harpoonCables.clear();
        state.harpoonProjectiles.clear();
    }
    CVECTOR blastListener = GetPos();
    if (pRS) {
        CMatrix listenerView;
        pRS->GetTransform(storm_render::TransformView, listenerView);
        listenerView.Transposition();
        if (manual_aim::finite(listenerView.Pos())) blastListener = listenerView.Pos();
    }
    for (auto &blast : state.blasts)
        if (blast.active) {
            const float prevAge = blast.age;
            const bool pressure = prevAge < nuclearPressureLife;
            const float seed = blast.seed;
            blast.age += seconds;
            if (!blast.listenerWavePlayed && pressure) {
                const float prevFront = nuclearPressureFront(blast.yield, prevAge);
                const float currFront = nuclearPressureFront(blast.yield, blast.age);
                const CVECTOR toBlast = blast.center - blastListener;
                const float listenerDist = std::sqrt(~toBlast);
                const float maxAudibleWave = std::max(450.f, blast.yield.visibleRadius * 3.2f);
                if (listenerDist <= 55.f) {
                    blast.listenerWavePlayed = true;
                } else if (prevFront < listenerDist && currFront >= listenerDist && listenerDist <= maxAudibleWave) {
                    blast.listenerWavePlayed = true;
                    const float atten = std::clamp(1.f - (listenerDist / maxAudibleWave) * .72f, .24f, .92f);
                    const CVECTOR arrivalPos = blastListener + (toBlast * (1.f / listenerDist)) * 22.f;
                    missileSound("phonk_missile_sonic", arrivalPos, atten);
                    if (core.GetEntityPointer(sourceId) != this || phonkOrdnanceGeneration != generation || !seaLive()) return;
                    if (blast.seed != seed) continue;
                }
            }
            if (pressure) {
                if (blast.allowOwner || blast.intercepted) {
                    auto blastReceivers = receivers;
                    blastReceivers.push_back(GetId());
                    AdvancePhonkNuclearPressure(blast, blastReceivers);
                } else AdvancePhonkNuclearPressure(blast, receivers);
            }
            if (core.GetEntityPointer(sourceId) != this) return;
            if (phonkOrdnanceGeneration != generation) return;
            if (pressure && !seaLive()) return;
            if (blast.seed != seed) continue;
            blast.active = blast.age < nuclearBlastLife;
        }
    state.blasts.erase(std::remove_if(state.blasts.begin(), state.blasts.end(),
        [](const auto &blast) { return !blast.active; }), state.blasts.end());
    bool cameraFlight = false, cameraCluster = false;
    float cameraFlightAge = 0.f;
    updatePhonkCameraTrack(state, core.GetScaledDeltaRemainder(), seconds, true, cameraFlight, cameraCluster, cameraFlightAge);
    if (!active)
    {
        state.triggerHeld = false;
        state.charging = false; state.charge = 0.f;
        state.targetValid = false;
        state.targetClock = 0.f;
        state.menuOpen = false;
        state.burstArmed = false; state.burstSeconds = state.burstDebt = 0.0;
        return;
    }
    EnsureCutFragments(); // Shared late scene owner also renders missiles and blasts.
    auto *attributes = pSea->AttributesPointer->VerifyAttributeClass("Phonk");
    const float firingRange = missileRange(attributes->GetAttributeAsFloat("MissileRange", nuclearRange));
    auto *cameraView = attributes->VerifyAttributeClass("MissileView");
    auto *cameraControl = cameraView->GetAttributeClass("Control");
    writePhonkCameraViewAttributes(cameraView, state, cameraFlight, cameraCluster, cameraFlightAge);
    attributes->SetAttributeUseDword("Weapon", state.weapon);
    CMatrix view;
    pRS->GetTransform(storm_render::TransformView, view);
    view.Transposition();
    const bool rawFire = held("Ship_Fire") || (attributes && attributes->GetAttributeAsDword("PerfBenchFire", 0) != 0);
    const bool cameraTracking = ATTRIBUTES::IsLive(cameraControl) && cameraControl->GetAttributeAsDword("active", 0) && cameraControl->GetAttributeAsDword("manual", 0) &&
        cameraControl->GetAttributeAsDword("sequence", 0) == state.cameraShot && state.cameraShot != 0;
    if (cameraTracking) state.fireBlockedUntilRelease = true;
    else if (!rawFire) state.fireBlockedUntilRelease = false;
    const bool fire = rawFire && !state.fireBlockedUntilRelease;
    const bool automatic = outsideCamera();
    state.menuOpen = attributes->GetAttributeAsDword("MissileSettings", 0) != 0;
    const auto missileSelection = std::min(7u, attributes->GetAttributeAsDword("MissileType", 3));
    state.homing = attributes->GetAttributeAsDword("MissileHoming", 1) != 0;
    const auto requestedWarhead = attributes->GetAttributeAsDword("MissileWarhead", 5);
    const auto warheadSelection = requestedWarhead <= PHONK_WARHEAD_KINETIC ? requestedWarhead : 5u;
    const float warheadBalance = attributes->GetAttributeAsFloat("WarheadBalance", -1.f);
    state.clusterCount = std::clamp(attributes->GetAttributeAsDword("ClusterCount", 24), 20u, 30u);
    attributes->SetAttributeUseDword("ClusterCount", state.clusterCount);
    state.warheadCount = std::clamp(attributes->GetAttributeAsDword("NuclearWarheads", state.warheadCount), 1u, 20u);
    state.powerLimit = std::clamp(attributes->GetAttributeAsDword("NuclearPowerLimit", state.powerLimit), 1u, 10u);
    state.intervalTenths = std::clamp(uint32_t(std::max(0.f, attributes->GetAttributeAsFloat("NuclearInterval", float(state.intervalTenths) / 10.f)) * 10.f + .5f), 0u, 100u);
    attributes->SetAttributeUseDword("NuclearMenu", state.menuOpen);
    attributes->SetAttributeUseDword("NuclearWarheads", state.warheadCount);
    attributes->SetAttributeUseFloat("NuclearInterval", float(state.intervalTenths) / 10.f);
    attributes->SetAttributeUseDword("NuclearPowerLimit", state.powerLimit);
    attributes->SetAttributeUseDword("HarpoonCount", state.harpoonCables.size());

    const bool pressed = fire && !state.triggerHeld;
    auto *character = GetACharacter();
    auto *cheats = character ? character->FindAClass(character, "DebugCheats") : nullptr;
    const bool instant = cheats && cheats->GetAttributeAsDword("InstantCannonReload", 0);
    attributes->SetAttributeUseDword("NuclearRapid", instant);
    auto *allowed = instant ? core.Event("Ship_CanRepeatFire") : nullptr;
    const bool canBurst = instant && allowed && allowed->GetInt() && state.weapon == 7 && !state.menuOpen &&
        !character->FindAClass(character, "DebugCheats.Pending");

    // Harpoon shooting (Weapon == 8)
    if (state.weapon == 8 && pressed && state.harpoonReload <= 0.0f && GetModel())
    {
        state.harpoonReload = 0.25f; // Rapid-fire harpoon launching
        CVECTOR playerBowLocal(0.f, std::max(2.f, State.vBoxSize.y * 0.35f), State.vBoxSize.z * 0.45f);
        CVECTOR playerBowWorld = GetModel()->mtx * playerBowLocal;
        CVECTOR camPos = view.Pos();
        CVECTOR camDir = !view.Vz();
        CVECTOR rayEnd = camPos + camDir * 2500.0f;
        if (const auto impact = traceHarpoon(camPos, rayEnd); impact.ship)
        {
            auto *recShip = impact.ship;
            const CVECTOR hitWorldPoint = camPos + (rayEnd - camPos) * impact.fraction;
            HarpoonCable cable;
            cable.playerLocalAnchor = playerBowLocal;
            cable.targetShip = recShip->GetId();
            cable.targetLocalAnchor = ShipWorldToLocal(*recShip, hitWorldPoint);
            cable.restingLength = std::max(20.0f, std::sqrt(~(hitWorldPoint - playerBowWorld)));
            cable.active = true;
            std::erase_if(state.harpoonCables, [&](const auto &c) { return c.targetShip == cable.targetShip; });
            state.harpoonCables.push_back(cable);
            recShip->ApplyHullContactMotion(camDir * 15.0f, 0.0f, recShip->State.vPos, recShip->State.vAng.y, 0);
        }
        else
        {
            CVECTOR targetPoint = camPos + camDir * 1500.0f;
            pickTarget(pSea, pIsland, receivers, GetPos(), camPos, camDir, targetPoint);
            CVECTOR launchDir = targetPoint - playerBowWorld;
            float dist = std::sqrt(~launchDir);
            if (dist > 0.001f) launchDir = launchDir / dist;
            else launchDir = camDir;
            HarpoonProjectile proj;
            proj.position = playerBowWorld;
            proj.velocity = launchDir * 650.0f;
            proj.playerLocalAnchor = playerBowLocal;
            proj.age = 0.f;
            proj.active = true;
            state.harpoonProjectiles.push_back(proj);
        }
    }
    if (!fire || !canBurst) {
        state.burstArmed = false; state.burstSeconds = state.burstDebt = 0.0;
    }
    if (fire && canBurst) {
        if (!state.burstArmed) { state.burstArmed = true; state.burstDebt = 1.0; }
        else {
            // Zero means no reload; 60/s bounds work while remaining independent of frame rate.
            const double interval = state.intervalTenths ? double(state.intervalTenths) / 10.0 : 1.0 / 60.0;
            state.burstDebt = std::min(8.0, state.burstDebt + seconds / interval);
        }
    }
    state.charging = false; state.charge = 0.f;
    const bool launchRequested = !state.menuOpen && (canBurst ? state.burstArmed && state.burstDebt >= 1.0 :
                                           (!instant && (automatic ? pressed : fire)));
    // Random selections are resolved per launch, before targeting and safety checks.
    // A burst must validate each sampled loadout independently.
    const bool randomSelection = missileSelection == 3 || warheadSelection == 5;
    const int attempts = randomSelection && launchRequested && canBurst ? std::min(8, int(state.burstDebt)) : 1;
    for (int attempt = 0; attempt < attempts; ++attempt) {
    if (core.GetEntityPointer(sourceId) != this || phonkOrdnanceGeneration != generation || !seaLive() ||
        !ATTRIBUTES::IsLive(simulationSea->AttributesPointer)) return;
    attributes = simulationSea->AttributesPointer->VerifyAttributeClass("Phonk");
    character = GetACharacter();
    if (character && !ATTRIBUTES::IsLive(character)) return;
    const uint32_t ownerSeed = character ? character->GetAttributeAsDword("index", uint32_t(-1)) : uint32_t(-1);
    const uint32_t nextShot = state.cameraShot + 1u;
    const auto sampledType = missileSelection == 3 ? uint32_t(randomMissileType(shotVariation(nextShot, ownerSeed, 0xa38f721bu))) : missileSelection;
    state.missileType = static_cast<missile::Type>(sampledType);
    const auto randomWarhead = std::min(5u, uint32_t(shotVariation(nextShot, ownerSeed, 0x26e4b915u) * 6.f));
    state.warhead = warheadSelection == 5 ? (randomWarhead == 0 ? 1u : randomWarhead == 1 ? 2u : randomWarhead == 2 ? 4u : randomWarhead == 3 ? PHONK_WARHEAD_THERMOBARIC : randomWarhead == 4 ? PHONK_WARHEAD_TANDEM : PHONK_WARHEAD_KINETIC) : warheadSelection;
    if (state.warhead == 3) state.warhead = 1;
    float configuredPower = 1.f, configuredRadius = 1.f, configuredSpeed = 1.f, configuredAcceleration = 1.f;
    if (character) {
        const auto prefix = std::string("SeaPhonk.Missile") + std::to_string(sampledType);
        if (auto *value = character->FindAClass(character, (prefix + ".Speed").c_str()))
            configuredSpeed = missile::settingScale(value->GetAttributeAsFloat());
        if (auto *value = character->FindAClass(character, (prefix + ".Acceleration").c_str()))
            configuredAcceleration = missile::settingScale(value->GetAttributeAsFloat());
    }
    if (character && state.warhead != 0) {
        const auto prefix = std::string("SeaPhonk.Warhead") + std::to_string(state.warhead);
        if (auto *value = character->FindAClass(character, (prefix + ".Power").c_str())) {
            const float n = value->GetAttributeAsFloat();
            if (std::isfinite(n)) configuredPower = std::clamp(n, .5f, 2.f);
        }
        if (auto *value = character->FindAClass(character, (prefix + ".Radius").c_str())) {
            const float n = value->GetAttributeAsFloat();
            if (std::isfinite(n)) configuredRadius = std::clamp(n, .5f, 2.f);
        }
        configuredAcceleration *= missileMassAccelScale(state.missileType, state.warhead, warheadBalance);
    }
    const float aimScale = state.warhead == 2 ? 1.f : missileSpreadScale(state.missileType, state.warhead);
    float aimSpread = aimScale * missileCoverageRadius(state.missileType,
        state.warhead == PHONK_WARHEAD_KINETIC ? 1u : state.warhead,
        configuredRadius * 1.04f,
        nuclearYieldForTier(state.powerLimit).radius);
    if (state.warhead == 2) {
        float patAlong = 0.f, patSide = 0.f;
        clusterPatternRadii(state.missileType, configuredRadius * 1.04f, patAlong, patSide);
        aimSpread = std::max(patAlong, patSide) + conventionalMissileRadius(state.missileType, true, state.warhead) * configuredRadius * 1.04f;
    }
    auto *ai = dynamic_cast<AIShip *>(AIHelper::FindAIInnerObj(GetACharacter()));
    CVECTOR launch = GetModel()->mtx * CVECTOR(0.f, std::max(4.f, State.vBoxSize.y * .35f), 0.f);
    if (attempt == 0 && attributes->GetAttributeAsDword("Rangefinder", 0) && !state.menuOpen)
    {
        state.rangefinderClock -= seconds;
        if (state.rangefinderClock <= 0.f)
        {
            state.rangefinderClock = .2f;
            const auto camera = view.Pos();
            const auto direction = !view.Vz();
            const auto end = camera + direction * firingRange;
            float fraction = firstSurface(pSea, pIsland, receivers, camera, end, GetId());
            if (auto *sail = dynamic_cast<CANNON_TRACE_BASE *>(core.GetEntityPointer(core.GetEntityId("sail")))) {
                entid_t sailShip = 0;
                const float sailHit = sail->Pick(camera, end, GetId(), sailShip);
                if (sailShip && std::isfinite(sailHit) && sailHit >= 0.f && sailHit <= 1.f && sailHit < fraction)
                    fraction = sailHit;
            }
            const bool hit = std::isfinite(fraction) && fraction >= 0.f && fraction <= 1.f;
            attributes->SetAttributeUseDword("RangefinderHit", hit);
            attributes->SetAttributeUseDword("RangefinderTimeValid", 0);
            if (hit)
            {
                const auto point = camera + (end - camera) * fraction;
                attributes->SetAttributeUseFloat("RangefinderDistance", std::sqrt(~(point - camera)));
                if (state.weapon == 7 && missileSelection != 3)
                {
                    auto estimate = missileTo(launch, point, -1, state.missileType);
                    estimate.flightVariation.configuredSpeed = configuredSpeed;
                    estimate.flightVariation.configuredAcceleration = configuredAcceleration;
                    const float duration = missile::duration(estimate.type, {launch.x, launch.y, launch.z},
                        {point.x, point.y, point.z}, estimate.flightVariation);
                    if (std::isfinite(duration)) {
                        attributes->SetAttributeUseFloat("RangefinderTime", duration);
                        attributes->SetAttributeUseDword("RangefinderTimeValid", 1);
                    }
                }
            }
        }
    }
    else if (attempt == 0) state.rangefinderClock = 0.f;
    if (launchRequested && state.weapon == 7 && state.missileType == missile::Type::Kalibr) {
        auto *root = GetModel()->GetNode(0);
        if (root && root->geo) {
            GEOS::INFO info{}; root->geo->GetInfo(info);
            CVECTOR top(info.boxcenter.x, info.boxcenter.y + info.boxsize.y*.5f + 1.f, info.boxcenter.z);
            CVECTOR bottom(info.boxcenter.x, info.boxcenter.y - info.boxsize.y*.5f - 1.f, info.boxcenter.z);
            const float hit = root->geo->Trace(reinterpret_cast<GEOS::VERTEX&>(top), reinterpret_cast<GEOS::VERTEX&>(bottom));
            if (std::isfinite(hit) && hit >= 0.f && hit <= 1.f) {
                // Start with the body inside the deck so the eject phase is visible.
                launch = root->glob_mtx * (top + (bottom-top)*hit) + CVECTOR(0.f,.2f,0.f);
            }
        }
    }
    if (attempt == 0) state.targetClock += seconds;
    if (state.weapon != 7) { state.targetValid = false; state.targetClock = .1f; state.manualAssistClock = 0.f; state.manualAssistShip = 0; }
    else if (!automatic || launchRequested || state.targetClock >= .1f || automatic != state.targetOutside ||
             (fire && !state.triggerHeld))
    {
        state.targetClock = 0.f;
        state.targetShip = 0;
        ImpactSurface targetSurface = ImpactSurface::Other;
        const bool isAirDef = missile::isAirDefense(state.missileType);
        bool airDefHitSurface = false;
        const float safetyRadius = missileSafetyCoverage(state.missileType, state.warhead, configuredRadius * 1.04f,
            nuclearYieldForTier(state.powerLimit).radius) + aimSpread;
        if (isAirDef) {
            const float aaRange = airDefenseMaxRange(state.missileType, firingRange);
            const CVECTOR camPos = view.Pos();
            const CVECTOR camDir = (~view.Vz()) > 1e-4f ? !view.Vz() : CVECTOR(0.f, 0.f, 1.f);
            if (!automatic) {
                const CVECTOR rayEnd = camPos + camDir * aaRange;
                const float surfHit = firstSurface(pSea, pIsland, receivers, camPos, rayEnd, GetId(), &targetSurface, true);
                if (std::isfinite(surfHit) && surfHit >= 0.f && surfHit <= 1.f) {
                    state.target = camPos + camDir * (aaRange * surfHit);
                    airDefHitSurface = true;
                } else {
                    // Pure sky/horizon shot: keep an exact virtual point along the camera aim ray.
                    state.target = rayEnd;
                    targetSurface = ImpactSurface::Other;
                }
                state.targetValid = true;
            } else {
                // In 3rd-person (automatic) mode, never fire blindly without a reachable enemy air target.
                bool foundAir = false;
                float bestScore = -1.f;
                CVECTOR bestLead{};
                const auto checkAutoAir = [&](const std::vector<NuclearMissile> &list) {
                    for (const auto &tm : list) {
                        if (!airDefenseTargetEligible(tm, int32_t(ownerSeed), nullptr, false, false)) continue;
                        const auto sol = solveAirIntercept(state.missileType, launch, 0.f, false,
                            firingRange, pSea, tm, tm.age);
                        if (!sol.reachable) continue;
                        const CVECTOR rel = sol.targetPos - launch;
                        const float align = sol.dist > 1.f ? ((rel | camDir) / sol.dist) : 1.f;
                        const float score = (1.5f + align) / (1.f + sol.dist * .00025f);
                        if (!foundAir || score > bestScore) {
                            foundAir = true;
                            bestScore = score;
                            bestLead = sol.leadPos;
                        }
                    }
                };
                for (const auto sid : core.GetEntityIds("ship")) {
                    auto *ship = static_cast<SHIP *>(core.GetEntityPointer(sid));
                    if (ship && ship->bMounted) checkAutoAir(ship->phonkOrdnance.missiles);
                }
                if (AIFort::pAIFort) {
                    for (unsigned fn = 0; fn < AIFort::pAIFort->GetNumForts(); ++fn) {
                        auto *fort = AIFort::pAIFort->GetFort(fn);
                        if (auto *fstate = fort ? fort->GetPhonkOrdnance() : nullptr) checkAutoAir(fstate->missiles);
                    }
                }
                state.targetValid = foundAir;
                if (foundAir) state.target = bestLead;
                targetSurface = ImpactSurface::Other;
            }
        } else {
            state.targetValid = automatic ? automaticTarget(pSea, pIsland, receivers, *this, ai, launch, state.target, state.missileType, safetyRadius, state.targetShip, state.targetOffset, nextShot, ownerSeed, firingRange, state.warhead == 2, launchRequested) :
                pickTarget(pSea, pIsland, receivers, GetPos(), view.Pos(), view.Vz(), state.target, true, firingRange, &targetSurface, true);
        }
        state.targetLand = state.targetValid && (automatic ? (!isAirDef && !state.targetShip) : targetSurface == ImpactSurface::Land);
        state.targetSky = state.targetValid && !automatic &&
            ((isAirDef && !airDefHitSurface) || (!isAirDef && targetSurface == ImpactSurface::Other && !state.targetShip));
        if (!automatic && !isAirDef) {
            if (attempt == 0) state.manualAssistClock -= seconds;
            if (launchRequested || state.manualAssistClock <= 0.f) {
                state.manualAssistClock = .1f;
                state.manualAssistShip = 0;
                pickManualMissileShip(pRS, pSea, pIsland, receivers, *this, view,
                    state.manualAssistTarget, state.manualAssistShip, firingRange);
            }
            if (state.manualAssistShip) {
                auto *ship = dynamic_cast<SHIP *>(core.GetEntityPointer(state.manualAssistShip));
                const auto offset = state.manualAssistTarget - GetPos();
                if (ship && ship->bMounted && !ship->isDead() &&
                    offset.x * offset.x + offset.z * offset.z <= firingRange * firingRange) {
                    state.target = state.manualAssistTarget;
                    state.targetShip = state.manualAssistShip;
                    state.targetLand = false;
                    state.targetOffset = state.target - ship->GetPos();
                    state.targetValid = true;
                }
            }
        }
        else { state.manualAssistClock = 0.f; state.manualAssistShip = 0; }
        if (state.targetValid && (!isAirDef || airDefHitSurface))
        {
            auto missile = missileTo(launch, state.target, -1, state.missileType);
            missile.cluster = missile.split = state.warhead == 2;
            missile.flightVariation.cluster = missile.cluster;
            missile.flightVariation.configuredSpeed = configuredSpeed;
            missile.flightVariation.configuredAcceleration = configuredAcceleration;
            missile.duration = missile::duration(missile.type, {launch.x, launch.y, launch.z},
                {state.target.x, state.target.y, state.target.z}, missile.flightVariation);
            if (!automatic) state.targetValid = blastClearOfOwner(*this, ai, state.target, missile.duration, safetyRadius);
            if (state.targetValid && !isAirDef && state.warhead == 0 && state.warheadCount > 1)
            {
                auto heading = state.target - launch;
                heading.y = 0.f;
                if ((~heading) > .001f) heading = !heading;
                const CVECTOR side(-heading.z, 0.f, heading.x);
                for (float offset : {-1.f, 1.f})
                {
                    auto point = state.target + side * (180.f * float(offset));
                    point.y = pSea->WaveXZ(point.x, point.z);
                    if (!blastClearOfOwner(*this, ai, point, missile.duration, safetyRadius)) state.targetValid = false;
                }
            }
            if (!automatic && !isAirDef && state.targetValid && launchRequested && (canBurst || state.reload <= 0.f)) {
                if (!planTerrainRoute(pSea, pIsland, receivers, *this, ai, missile, safetyRadius, state.targetShip, 48, state.targetLand))
                    state.targetValid = false;
            }
        }
    }
    state.targetOutside = automatic;
    attributes->SetAttributeUseDword("NuclearTargetValid", state.targetValid);
    if (state.targetValid)
    {
        attributes->SetAttributeUseFloat("NuclearTargetX", state.target.x);
        attributes->SetAttributeUseFloat("NuclearTargetY", state.target.y);
        attributes->SetAttributeUseFloat("NuclearTargetZ", state.target.z);
        attributes->SetAttributeUseFloat("NuclearRadius", aimSpread);
    }
    if (state.weapon == 7 && launchRequested && (canBurst || state.reload <= 0.f) && state.targetValid)
    {
        const int launches = canBurst && !randomSelection ? std::min(8, int(state.burstDebt)) : 1;
        for (int shot = 0; shot < launches; ++shot)
        {
            auto *launchCharacter = GetACharacter();
            if (!ATTRIBUTES::IsLive(launchCharacter)) return;
            const auto owner = launchCharacter->GetAttributeAsDword("index", uint32_t(-1));
            const auto serial = state.cameraShot + 1u;
            const float angle = shotVariation(serial, owner, 0xd64e41b9u) * 6.2831853f;
            const float blastScale = configuredRadius * (.96f + .08f * shotVariation(serial, owner, 0xd7125ab3u));
            const float shotScale = missileSpreadScale(state.missileType, state.warhead);
            const float shotSpread = shotScale * missileCoverageRadius(state.missileType, state.warhead, blastScale,
                                                                       nuclearYieldForTier(state.powerLimit).radius);
            const float distance = shotSpread * std::sqrt(shotVariation(serial, owner, 0x9d91f331u));
            const CVECTOR aimError = missile::isAirDefense(state.missileType)
                ? CVECTOR(0.f)
                : CVECTOR(std::cos(angle) * distance, 0.f, std::sin(angle) * distance);
            const auto target = state.target + aimError;
            if (core.GetEntityPointer(sourceId) != this || !seaLive()) return;
            if (phonkOrdnanceGeneration != generation) return;
            launchCharacter = GetACharacter();
            if (!ATTRIBUTES::IsLive(launchCharacter) ||
                launchCharacter->GetAttributeAsDword("index", uint32_t(-1)) != owner ||
                !ATTRIBUTES::IsLive(simulationSea->AttributesPointer) || !PhonkActive()) return;
            const auto yield = nuclearYieldForTier(state.powerLimit);
            attributes = simulationSea->AttributesPointer->VerifyAttributeClass("Phonk");
            const bool kalibrLaunch = state.missileType == missile::Type::Kalibr;
            const unsigned launchSlot = state.cameraShot % (kalibrLaunch ? 16u : 6u);
            const float across = kalibrLaunch ? (float(launchSlot % 4u) - 1.5f) * std::max(1.f, std::min(4.f, State.vBoxSize.x * .12f)) :
                (float(launchSlot % 2u) - .5f) * std::min(8.f, State.vBoxSize.x * .35f);
            const float along = kalibrLaunch ? (float(launchSlot / 4u) - 1.5f) * std::max(1.f, std::min(5.f, State.vBoxSize.z * .08f)) :
                (float(launchSlot / 2u) - 1.f) * std::min(10.f, State.vBoxSize.z * .18f);
            const CVECTOR shotLaunch = launch + GetModel()->mtx.Vx() * across + GetModel()->mtx.Vz() * along;
            auto missile = missileTo(shotLaunch, target, int32_t(owner), state.missileType);
            missile.launchVelocity = carrierWorldVelocity(*this);
            if (auto *epoch = core.Event("Ship_SurrenderEpoch", ""))
                missile.surrenderEpoch = static_cast<uint32_t>(epoch->GetInt());
            if (++state.cameraShot == 0) ++state.cameraShot;
            missile.shotId = state.cameraShot;
            varyMissile(missile, owner, configuredSpeed, configuredAcceleration);
            if (missile::isAirDefense(missile.type)) {
                const float aaRange = airDefenseMaxRange(missile.type, firingRange);
                const CVECTOR camPos = view.Pos();
                const CVECTOR camDir = (~view.Vz()) > 1e-4f ? !view.Vz() : CVECTOR(0.f, 0.f, 1.f);
                CMatrix rawView, prjMtx, vpMtx;
                pRS->GetTransform(storm_render::TransformView, rawView);
                pRS->GetTransform(storm_render::TransformProjection, prjMtx);
                vpMtx.EqMultiply(rawView, prjMtx);
                storm_render::Viewport vp{};
                pRS->GetViewport(&vp);
                const float halfW = float(vp.Width) * .5f;
                const float halfH = float(vp.Height) * .5f;
                const float uiScale = std::clamp(float(vp.Height) / 1080.f, .75f, 1.5f);
                const float activeZonePx = 105.f * uiScale;
                const float leadSnapPx = 42.f * uiScale;
                const float camPlaneD = camDir | camPos;
                const auto screenDistFromCenter = [&](const CVECTOR &world) -> float {
                    if ((world | camDir) <= camPlaneD + .5f) return 1e9f;
                    MTX_PRJ_VECTOR prj{};
                    vpMtx.Projection(const_cast<CVECTOR *>(&world), &prj, 1, halfW, halfH, sizeof(CVECTOR), sizeof(MTX_PRJ_VECTOR));
                    if (!std::isfinite(prj.x) || !std::isfinite(prj.y)) return 1e9f;
                    return std::hypot(prj.x - halfW, prj.y - halfH);
                };
                struct AirAimCandidate {
                    CVECTOR aim;
                    float dist;
                    float leadDist;
                    float leadTime;
                    float targetSpeed;
                    float screenDist;
                    float leadScreenDist;
                    float score;
                    uint32_t shotId;
                    int32_t owner;
                    bool own;
                };
                std::vector<AirAimCandidate> airTargets;
                const auto scanAir = [&](const std::vector<NuclearMissile> &list) {
                    for (const auto &tm : list) {
                        // In automatic (3rd-person) mode only auto-pick enemy targets; in manual
                        // 1st-person mode allow deliberately aiming at own strike missiles too.
                        if (!airDefenseTargetEligible(tm, int32_t(owner), nullptr, false, !automatic)) continue;
                        const auto sol = solveAirIntercept(missile.type, shotLaunch, 0.f, false,
                            firingRange, pSea, tm, tm.age, missile.flightVariation);
                        if (!sol.reachable) continue;
                        if (tm.owner == int32_t(owner) && sol.dist < 80.f) continue;
                        const float leadScr = screenDistFromCenter(sol.leadPos);
                        const float posScr = screenDistFromCenter(sol.targetPos);
                        const float bestScr = std::min(leadScr, posScr);
                        const CVECTOR rel = sol.targetPos - shotLaunch;
                        const float align = sol.dist > 1.f ? ((rel | camDir) / sol.dist) : 1.f;
                        const float score = (1.5f + align) / (1.f + sol.dist * .00025f);
                        const float tSpeed = std::sqrt(~nuclearVelocity(tm, tm.age));
                        airTargets.push_back({sol.leadPos, sol.dist, sol.leadDist, sol.leadTime, tSpeed, bestScr, leadScr, score, tm.shotId, tm.owner, tm.owner == int32_t(owner)});
                    }
                };
                for (const auto sid : core.GetEntityIds("ship")) {
                    auto *ship = static_cast<SHIP *>(core.GetEntityPointer(sid));
                    if (ship && ship->bMounted) scanAir(ship->phonkOrdnance.missiles);
                }
                if (AIFort::pAIFort) {
                    for (unsigned fn = 0; fn < AIFort::pAIFort->GetNumForts(); ++fn) {
                        auto *fort = AIFort::pAIFort->GetFort(fn);
                        if (auto *fstate = fort ? fort->GetPhonkOrdnance() : nullptr) scanAir(fstate->missiles);
                    }
                }
                const auto pantsirZoneScatter = [&](const AirAimCandidate &c, float scale) {
                    const float cAlt = std::max(0.f, c.aim.y - (pSea ? pSea->WaveXZ(c.aim.x, c.aim.z) : 0.f));
                    return interceptorAimError(shotLaunch, c.aim, c.dist, c.leadTime,
                        serial, owner, missile::profile(missile::Type::Pantsir).speed, c.targetSpeed, cAlt) * scale;
                };
                const uint32_t perTargetLimit = std::clamp(attributes->GetAttributeAsDword("AirDefensePerTarget", 3), 1u, 8u);
                const auto assignedCount = [&](uint32_t targetShotId, int32_t targetOwner) {
                    uint32_t count = 0;
                    for (const auto &other : state.missiles) {
                        if (other.active && !other.intercepted && !other.coasting &&
                            other.type == missile::Type::Patriot && other.airMissCoastTimer < 0.f &&
                            other.guidedAirShotId == targetShotId && other.guidedAirOwner == targetOwner)
                            ++count;
                    }
                    return count;
                };
                if (!automatic) {
                    // Default manual aim: surface point or virtual sky point along camera ray with +/-30% burn range spread.
                    if (state.targetSky) {
                        missile.target = sampleVirtualSkyTarget(camPos, camDir, firingRange, serial, owner, pSea);
                        missile.virtualSkyTarget = true;
                    } else {
                        missile.target = state.target;
                    }
                    const AirAimCandidate *bestInZone = nullptr;
                    uint32_t bestAssigned = UINT32_MAX;
                    for (const auto &c : airTargets) {
                        if (c.screenDist > activeZonePx) continue;
                        const uint32_t assigned = missile.type == missile::Type::Patriot ? assignedCount(c.shotId, c.owner) : 0u;
                        const bool curSaturated = assigned >= perTargetLimit;
                        const bool bestSaturated = bestAssigned >= perTargetLimit;
                        if (!bestInZone ||
                            (bestSaturated && !curSaturated) ||
                            (bestSaturated == curSaturated && (bestInZone->own && !c.own)) ||
                            (bestSaturated == curSaturated && bestInZone->own == c.own &&
                             (assigned < bestAssigned || (assigned == bestAssigned && c.screenDist < bestInZone->screenDist)))) {
                            bestInZone = &c;
                            bestAssigned = assigned;
                        }
                    }
                    if (bestInZone) {
                        missile.virtualSkyTarget = false;
                        missile.airInterceptLock = true;
                        if (missile.type == missile::Type::Patriot) {
                            missile.target = bestInZone->aim;
                            missile.guidedAirShotId = bestInZone->shotId;
                            missile.guidedAirOwner = bestInZone->owner;
                        } else if (state.homing && bestInZone->leadScreenDist <= leadSnapPx) {
                            // Pantsir fires unguided on a fixed straight trajectory into the predicted zone.
                            missile.target = bestInZone->aim + pantsirZoneScatter(*bestInZone, .75f);
                        } else {
                            // Compensate camera-to-deck parallax at the target's range along the aim ray.
                            const float depth = std::clamp(bestInZone->leadDist, 250.f, aaRange);
                            missile.target = camPos + camDir * depth;
                        }
                    }
                } else {
                    if (airTargets.empty()) continue;
                    std::vector<uint32_t> targetAssigned(airTargets.size(), 0u);
                    std::vector<size_t> order(airTargets.size());
                    for (size_t idx = 0; idx < airTargets.size(); ++idx) {
                        order[idx] = idx;
                        if (missile.type == missile::Type::Patriot)
                            targetAssigned[idx] = assignedCount(airTargets[idx].shotId, airTargets[idx].owner);
                    }
                    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
                        const bool aSat = targetAssigned[a] >= perTargetLimit;
                        const bool bSat = targetAssigned[b] >= perTargetLimit;
                        if (aSat != bSat) return !aSat;
                        if (targetAssigned[a] != targetAssigned[b]) return targetAssigned[a] < targetAssigned[b];
                        return airTargets[a].score > airTargets[b].score;
                    });
                    const auto &pick = airTargets[order[0]];
                    missile.airInterceptLock = true;
                    if (missile.type == missile::Type::Patriot) {
                        missile.target = pick.aim;
                        missile.guidedAirShotId = pick.shotId;
                        missile.guidedAirOwner = pick.owner;
                    } else {
                        missile.target = pick.aim + pantsirZoneScatter(pick, 1.f);
                    }
                }
                missile.duration = missile::duration(missile.type,
                    {shotLaunch.x, shotLaunch.y, shotLaunch.z},
                    {missile.target.x, missile.target.y, missile.target.z},
                    missile.flightVariation);
                if (missile.type == missile::Type::Patriot) {
                    missile.hasGuidanceClock = false;
                    missile.guidanceCurveAge = 0.f;
                    if (missile.virtualSkyTarget) {
                        missile.airFuelDuration = missile.duration;
                    } else if (missile.guidedAirShotId) {
                        const float lockDist = std::sqrt(~(missile.target - shotLaunch));
                        const float fuelDist = std::max(lockDist * 1.15f,
                            firingRange * (1.0f + .30f * shotVariation(serial, owner, 0x3b81f24au)));
                        missile.airFuelDuration = missile::duration(missile.type,
                            {shotLaunch.x, shotLaunch.y, shotLaunch.z},
                            {shotLaunch.x, shotLaunch.y, shotLaunch.z + fuelDist},
                            missile.flightVariation);
                        // Give locked Patriot salvos individual launch fan-out headings + initial loft.
                        CVECTOR heading = missile.target - shotLaunch;
                        if ((~heading) > 1.f) {
                            const CVECTOR kickDir = patriotLaunchFanDirection(serial, owner, heading);
                            const float speedVar = .90f + .20f * shotVariation(serial, owner, 0x4b12d93au);
                            const float initSpd = missile::variedCruise(missile.type, missile.flightVariation) * speedVar *
                                missile::variedInitial(missile.type, missile.flightVariation);
                            missile.manualVelocity = kickDir * initSpd;
                        }
                    }
                }
                missile.nominalMeanSpeed = std::sqrt(~(missile.target - missile.launch)) / std::max(.001f, missile.duration);
            } else if (!automatic && state.targetSky) {
                const CVECTOR camPos = view.Pos();
                const CVECTOR camDir = (~view.Vz()) > 1e-4f ? !view.Vz() : CVECTOR(0.f, 0.f, 1.f);
                missile.target = sampleVirtualSkyTarget(camPos, camDir, firingRange, serial, owner, pSea);
                missile.virtualSkyTarget = true;
                missile.duration = missile::duration(missile.type,
                    {shotLaunch.x, shotLaunch.y, shotLaunch.z},
                    {missile.target.x, missile.target.y, missile.target.z},
                    missile.flightVariation);
                missile.nominalMeanSpeed = std::sqrt(~(missile.target - missile.launch)) / std::max(.001f, missile.duration);
            } else if (!automatic && state.targetShip) {
                if (auto *guided = static_cast<SHIP *>(core.GetEntityPointer(state.targetShip));
                    guided && guided->bMounted && !guided->isDead()) {
                    const CVECTOR hullPt = variedShipHullPoint(guided, shotLaunch, pSea, missile.shotId, owner);
                    missile.target = hullPt + aimError;
                    missile.duration = missile::duration(missile.type,
                        {shotLaunch.x, shotLaunch.y, shotLaunch.z},
                        {missile.target.x, missile.target.y, missile.target.z},
                        missile.flightVariation);
                    const float targetSpeed = std::sqrt(~ShipWorldVelocity(guided->State));
                    const float maxLeadHorizon = std::min(4.f, 600.f / std::max(20.f, targetSpeed));
                    const float leadQuality = (state.homing && missile.type == missile::Type::Kinzhal) ? .85f : 1.f;
                    const auto baseAim = missile.target;
                    for (unsigned lead = 0; lead < 4; ++lead) {
                        const float nominalHorizon = missile.type == missile::Type::Kinzhal
                            ? std::min(missile.duration, 8.f) : missile.duration;
                        const float horizon = std::min(nominalHorizon, maxLeadHorizon);
                        missile.target = baseAim + ShipTurnLead(guided->State, horizon) * leadQuality;
                        missile.duration = missile::duration(missile.type,
                            {shotLaunch.x, shotLaunch.y, shotLaunch.z},
                            {missile.target.x, missile.target.y, missile.target.z},
                            missile.flightVariation);
                    }
                    missile.nominalMeanSpeed = std::sqrt(~(missile.target - missile.launch)) / std::max(.001f, missile.duration);
                }
            }
            missile.damageScale *= configuredPower;
            missile.blastScale *= configuredRadius;
            const CVECTOR launchHeading = missile.target - shotLaunch;
            state.cameraPosition = shotLaunch;
            state.cameraTarget = shotLaunch + ((~launchHeading) > .001f ? (!launchHeading) * 25.f : CVECTOR(0.f, 0.f, 25.f));
            state.cameraFlightClosed = false;
            const float nuclearCamRadius = state.warhead == 0 ? (yield.visibleRadius * missile.blastScale * 1.35f) : 0.f;
            const bool wideOreshnikShot = missile.type == missile::Type::Oreshnik && (state.warhead == 0 || state.warhead == 2);
            state.cameraImpactRadius = wideOreshnikShot ?
                std::max({1000.f, nuclearCamRadius, missileCoverageRadius(missile.type, state.warhead, missile.blastScale,
                                                       nuclearYieldForTier(state.powerLimit).radius)}) : nuclearCamRadius;
            state.cameraAfterImpact = 1.5f;
            missile.yield = yield;
            missile.yield.radius *= missile.blastScale;
            missile.yield.effectRadius *= missile.blastScale;
            missile.yield.fireRadius *= missile.blastScale;
            missile.yield.visibleRadius *= missile.blastScale;
            missile.warhead = missile::isAirDefense(missile.type) ? 1u : state.warhead;
            missile.warheadBalance = missile::isAirDefense(missile.type) ? -1.f : warheadBalance;
            missile.conventional = missile.warhead != 0;
            missile.cluster = missile.warhead == 2;
            missile.flightVariation.cluster = missile.cluster;
            missile.seeker = !missile::isAirDefense(missile.type) && !missile.virtualSkyTarget && state.homing && !state.targetLand &&
                (state.targetShip || (missile.type != missile::Type::Shtorm && missile.type != missile::Type::Oreshnik));
            missile.guidedShip = missile.seeker ? state.targetShip : 0;
            if (missile.guidedShip) {
                if (auto *guided = static_cast<SHIP *>(core.GetEntityPointer(missile.guidedShip))) {
                    missile.lastGuidedPosition = guided->GetPos();
                    missile.hasLastGuidedPosition = true;
                }
            }
            missile.guidedOffset = state.targetOffset + aimError;
            missile.aimError = aimError;
            missile.warheadCount = missile.cluster ? clusterWarheadCount(missile.type, state.clusterCount, missile.shotId) : (missile.conventional ? 1u : state.warheadCount);
            missile.split = missile.warheadCount > 1;
            if (missile.type == missile::Type::Kalibr &&
                !planTerrainRoute(pSea, pIsland, receivers, *this, ai, missile,
                    missileSafetyCoverage(missile.type, missile.warhead, missile.blastScale, missile.yield.radius),
                    state.targetShip, 48, state.targetLand)) continue;
            initializeKinzhalTiming(missile);
            missile.launchedUnderwater = pSea && shotLaunch.y < pSea->WaveXZ(shotLaunch.x, shotLaunch.z);
            state.missiles.push_back(missile);
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
            StormMetalMissileVfxBurst(pRS->GetNativeDevice(), &shotLaunch.x,
                missile.launchedUnderwater ? 8 : missileVfxType(state.missileType));
#endif
            if (state.launchSoundCooldown <= 0.f) {
                state.launchSoundCooldown = .12f;
                if (missile.launchedUnderwater) {
                    missileSound("phonk_missile_water_splash", shotLaunch, .68f);
                    if (core.GetEntityPointer(sourceId) != this || phonkOrdnanceGeneration != generation || !seaLive()) return;
                    const auto ownLaunchCue = std::string("player_") + missileLaunchSound(state.missileType);
                    missileSound(ownLaunchCue.c_str(), shotLaunch, .45f);
                } else if (missile::isAirDefense(state.missileType)) {
                    missileSound(state.missileType == missile::Type::Patriot
                        ? "phonk_missile_interceptor_patriot" : "phonk_missile_interceptor", shotLaunch);
                } else {
                    const auto ownLaunchCue = std::string("player_") + missileLaunchSound(state.missileType);
                    missileSound(ownLaunchCue.c_str(), shotLaunch);
                }
                if (!missile.launchedUnderwater && state.missileType == storm::ship::phonk::missile::Type::Kalibr)
                    core.Event("SeaPhonk_MissilePuff", "fff", shotLaunch.x, shotLaunch.y, shotLaunch.z);
                if (core.GetEntityPointer(sourceId) != this || phonkOrdnanceGeneration != generation || !seaLive()) return;
            }
            if (canBurst) state.burstDebt -= 1.0;
            if (!canBurst) state.reload = nuclearReload;
        }
    }
    else if (canBurst && launchRequested && !state.targetValid) state.burstDebt = 0.0;
    if (randomSelection && !state.targetValid) break;
    }
    if (!fire) { state.charging = false; state.charge = 0.f; }
    state.triggerHeld = fire;
    attributes->SetAttributeUseFloat("NuclearReload", state.reload);
    attributes->SetAttributeUseDword("NuclearChargeTier", 0);
}

void SHIP::DrawPhonkOrdnance()
{
    DrawPhonkOrdnanceForOwner(this, 0, phonkOrdnanceGeneration);
}

void SHIP::DrawPhonkOrdnanceForOwner(SHIP *sourceShip, entid_t fortModel, uint64_t generation)
{
    using namespace storm::ship::phonk;
    const auto owner = sourceShip ? FortOrdnanceOwner{} : fortOrdnanceOwner(fortModel, generation);
    auto *state = sourceShip ? &sourceShip->phonkOrdnance : owner.fort ? owner.fort->GetPhonkOrdnance() : nullptr;
    if (!state || !pRS || (sourceShip && (!sourceShip->bMounted || sourceShip->phonkOrdnanceGeneration != generation))) return;
    auto &phonkOrdnance = *state;
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
    // A slow-motion frame can have zero integer simulation milliseconds.
    // Prepare rendering anyway, without advancing the effect clock on pause.
    StormMetalMissileVfxTick(pRS->GetNativeDevice(), uint64_t(core.GetEntityId("sea")), 0.f);
#endif
    const auto aaShellCount = std::count_if(phonkOrdnance.fortAaShells.begin(), phonkOrdnance.fortAaShells.end(),
        [](const FortAaShell &shell) { return shell.active; });
    if (phonkOrdnance.missiles.empty() && phonkOrdnance.blasts.empty() && phonkOrdnance.interceptors.empty() && phonkOrdnance.testInterceptors.empty() &&
        phonkOrdnance.harpoonCables.empty() && phonkOrdnance.harpoonProjectiles.empty() && aaShellCount == 0) return;
    CVECTOR camera, angles; float perspective;
    pRS->GetCamera(camera, angles, perspective);
    CMatrix previous;
    pRS->GetTransform(storm_render::TransformWorld, previous);
    // Rebase world transform to the camera origin so missile body vertices stay
    // near (0,0,0) in float32 instead of quantizing to 0.5-2mm world grid steps.
    CMatrix relativeWorld;
    relativeWorld.Pos() = camera;
    pRS->SetTransform(storm_render::TransformWorld, relativeWorld);
    struct Vertex { CVECTOR position; uint32_t color; };
    // Missile bodies use up to 128 triangles; exhaust is separately bounded.
    std::vector<Vertex> vertices(phonkOrdnance.missiles.size() * (104 * 3 + 25 * 6) +
                                 (phonkOrdnance.interceptors.size()+phonkOrdnance.testInterceptors.size()) * (104 * 3 + 12) + aaShellCount * 12);
    std::vector<Vertex> bodies;
    bodies.reserve((phonkOrdnance.missiles.size()+phonkOrdnance.interceptors.size())*128*3);
    unsigned at = 0;
    // Cluster meshes are emitted as prelit vertices, so sample the same
    // scene light used by ships instead of treating the gold as emissive.
    storm_render::Light sceneSun{};
    const bool hasSceneSun = pRS->GetLight(0, &sceneSun) &&
        sceneSun.Type == storm_render::LightKind::Directional;
    const CVECTOR sunRay(sceneSun.Direction.x, sceneSun.Direction.y, sceneSun.Direction.z);
    const CVECTOR towardSun = hasSceneSun && (~sunRay) > .001f ? -(!sunRay) : CVECTOR(0.f);
    uint32_t ambientColor = 0xff383838;
    pRS->GetRenderState(storm_render::RenderAmbient, &ambientColor);
    const auto daylightShade = [&](uint32_t color, float amount) {
        const auto lit = [&](unsigned shift, float diffuse) {
            const float ambient = float((ambientColor >> shift) & 255u) / 255.f;
            const float brightness = std::clamp(.24f + ambient * .62f + amount * diffuse * .78f, .24f, 1.08f);
            return uint32_t(std::min(255.f, float((color >> shift) & 255u) * brightness)) << shift;
        };
        return (color & 0xff000000u) | lit(16, sceneSun.Diffuse.r) |
            lit(8, sceneSun.Diffuse.g) | lit(0, sceneSun.Diffuse.b);
    };
    bool missileVfx = false;
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
    missileVfx = StormMetalMissileVfxCapture(pRS->GetNativeDevice());
    bool vfxBootstrapAttempted = false;
    const auto submitShock = [&](const CVECTOR &head, const CVECTOR &direction, float speed, float heat, float shockRadius, float shockAlt) {
        if (missileVfx) {
            StormMetalMissileVfxShock(pRS->GetNativeDevice(), &head.x, &direction.x, speed, heat, shockRadius, shockAlt);
        } else if (!vfxBootstrapAttempted) {
            vfxBootstrapAttempted = true;
            StormMetalMissileVfxShock(pRS->GetNativeDevice(), &head.x, &direction.x, speed, heat, shockRadius, shockAlt);
            missileVfx = StormMetalMissileVfxCapture(pRS->GetNativeDevice());
        }
    };
    const auto submitMotor = [&](const CVECTOR &tail, const CVECTOR &direction, const CVECTOR &bend,
                                 unsigned type, float phase, float speed, float motorAge) {
        if (!missileVfx && vfxBootstrapAttempted) return;
        StormMetalMissileVfxMotorBend(pRS->GetNativeDevice(), &tail.x, &direction.x, &bend.x,
                                     type, phase, speed, motorAge);
        if (!missileVfx) missileVfx = StormMetalMissileVfxCapture(pRS->GetNativeDevice());
        vfxBootstrapAttempted = true;
    };
    StormMetalClusterImpactCapture(pRS->GetNativeDevice());
#endif
    // Autocannon rounds are not missile motors. Draw their current ballistic
    // segment here, once per view, so zero-ms slow-motion frames retain the
    // tracer and fractional frame time advances it without changing collision.
    for (const auto &shell : phonkOrdnance.fortAaShells)
    {
        if (!shell.active) continue;
        const float age = std::clamp(shell.age + core.GetScaledDeltaRemainder() * .001f, 0.f, 5.f);
        const auto head = fortAaShellPosition(shell, age);
        const auto tail = fortAaShellPosition(shell, std::max(0.f, age - .012f));
        const auto axis = head - tail;
        if ((~axis) < .000001f) continue;
        auto side = axis ^ (camera - head);
        if ((~side) < .000001f) side = axis ^ CVECTOR(0.f, 1.f, 0.f);
        if ((~side) < .000001f) side = axis ^ CVECTOR(1.f, 0.f, 0.f);
        side = !side;
        // Soft amber sheath, smaller hot core; both taper and fade at the tail.
        // Two quads per active round, sharing the existing alpha draw below.
        const auto relHead = head - camera;
        const auto relTail = tail - camera;
        for (unsigned layer = 0; layer < 2; ++layer)
        {
            const auto width = side * (layer == 0 ? .28f : .075f);
            const auto tipWidth = width * .08f;
            const uint32_t headColor = layer == 0 ? 0x70FF9C32u : 0xF0FFF0C0u;
            const uint32_t tailColor = layer == 0 ? 0x00FF9C32u : 0x00FFF0C0u;
            for (const Vertex &v : {Vertex{relTail-tipWidth,tailColor}, {relTail+tipWidth,tailColor}, {relHead+width,headColor},
                                   {relTail-tipWidth,tailColor}, {relHead+width,headColor}, {relHead-width,headColor}})
                vertices[at++] = v;
        }
    }
    // Render-only history: emitted gas keeps its earlier direction briefly.
    // Advance with simulation age so pausing or rendering twice cannot add lag.
    const auto exhaustBend = [](CVECTOR axis, float age, CVECTOR &history, float &historyAge) {
        const float dt = age - historyAge;
        if (historyAge < 0.f || !std::isfinite(dt) || dt < 0.f || dt > .5f || (~history) < .001f) {
            history = axis; historyAge = age; return CVECTOR(0.f);
        }
        if (dt > 0.f) {
            const float blend = 1.f - std::exp(-dt / .12f);
            history = history + (axis - history) * blend;
            historyAge = age;
        }
        return axis - history;
    };
    for (auto &missile : phonkOrdnance.missiles)
    {
        if (!missile.active) continue;
        const float renderAge = missileRenderAge(missile, core.GetScaledDeltaRemainder());
        const auto head = nuclearPosition(missile, renderAge);
        const auto relHead = head - camera;
        const auto actualVelocity = nuclearVelocity(missile, renderAge);
        auto axis = missileVisualAxis(missile, renderAge, actualVelocity);
        if ((~axis) < .001f) continue;
        axis = !axis;
        // Anchor roll to the flight plane, so passing close to vertical does
        // not switch the body basis by 90 degrees from one frame to the next.
        const auto heading = missile.target - missile.launch;
        auto side = CVECTOR(-heading.z, 0.f, heading.x);
        if ((~side) > .001f) {
            side = !side;
            side = side - axis * (side | axis);
        }
        if ((~side) < .001f) side = axis ^ CVECTOR(0.f, 1.f, 0.f);
        if ((~side) < .001f) side = axis ^ CVECTOR(1.f, 0.f, 0.f);
        if ((~side) < .001f) continue;
        side = !side;
        auto up = !(axis ^ side);
        const bool clusterBody = isClusterSubmunition(missile);
        const uint32_t rollSeed = missile.shotId ^ ((missile.interceptionFragment || clusterBody) ?
            uint32_t(missile.submunitionVariant + 1u) * 0x9e3779b9u : 0u);
        const float phase = float((rollSeed * 2654435761u) & 65535u) * (6.2831853f / 65536.f);
        const float rollRate = missile.type == storm::ship::phonk::missile::Type::Kalibr ? .12f : .3f;
        const float roll = phase + renderAge * rollRate * (.8f + .4f * float(missile.shotId % 17u) / 16.f);
        const auto rolledSide = side * std::cos(roll) + up * std::sin(roll);
        up = up * std::cos(roll) - side * std::sin(roll);
        side = rolledSide;
        auto trailSide = axis ^ (camera - head);
        if ((~trailSide) > .001f) trailSide = !trailSide;
        else trailSide = side;
        const float fragScale = [&]() -> float {
            if (missile.boosterStage) return 1.f;
            const float massScale = std::cbrt(std::clamp(missile.fragmentMassScale, .15f, 1.f));
            const float sizeVar = .86f + .28f * shotVariation(missile.shotId, uint32_t(missile.submunitionVariant) + 1u, 0x3c91a2e7u);
            const float base = missile.type == missile::Type::Oreshnik ? 1.38f : std::clamp(missile::outerRadius(missile.type) * .80f, .40f, 1.05f);
            return std::clamp(base * massScale * sizeVar, .30f, 1.45f);
        }();
        const float modelScale = missile.interceptionFragment ? fragScale :
            clusterBody ? (missile.type == missile::Type::Oreshnik ? 1.25f : .8f) :
            (missile.continueVelocity && missile.waterRicochetCount == 0u && !missile.coasting) ? .6f : 1.f;
        const bool submunition = isClusterSubmunition(missile) || missile.tandemChild;
        const bool oreshnikUpperStage = !missile.boosterStage && !missile.interceptionFragment && !submunition &&
            missile.type == missile::Type::Oreshnik && missile.stageSeparated;
        const float noseOffset = submunition ? clusterSubmunitionNose : missile::noseTip(missile.type);
        const float tailOffset = submunition ? clusterSubmunitionTail
            : (oreshnikUpperStage ? missile::oreshnikStage2NozzleZ() : missile::tailTip(missile.type));
        const float bodyLength = (noseOffset - tailOffset) * modelScale;
        const float bodyRadius = (submunition ? clusterSubmunitionOuterRadius : missile::outerRadius(missile.type)) * modelScale;
        const auto nose = head + axis * (noseOffset * modelScale);
        float bodyHeat = 0.f, bodyGlow = 0.f;
        if (!missile.suppressReentryHeat && !missile.intercepted && !missile.interceptionFragment &&
            std::isfinite(missile.visualHeat)) {
            const float clusterHeatScale = clusterBody ? (missile.type == missile::Type::Oreshnik ? 1.f : .85f) : 1.f;
            bodyHeat = heatStrength(missile.visualHeat) * clusterHeatScale;
            bodyGlow = heatTone(missile.visualHeat) * clusterHeatScale;
        }
        const auto emit = [&](const storm::ship::phonk::missile::Vertex &a,
                              const storm::ship::phonk::missile::Vertex &b,
                              const storm::ship::phonk::missile::Vertex &c) {
            float sceneLambert = 0.f;
            if (clusterBody && hasSceneSun) {
                const auto worldAxis = [&](const storm::ship::phonk::missile::Vec3 &v) {
                    return side * v.x + up * v.y + axis * v.z;
                };
                const auto wa = worldAxis(a.position), wb = worldAxis(b.position), wc = worldAxis(c.position);
                const auto normal = (wb - wa) ^ (wc - wa);
                if ((~normal) > .0001f) {
                    const auto radial = side * (a.position.x + b.position.x + c.position.x) +
                        up * (a.position.y + b.position.y + c.position.y);
                    const auto unit = !normal;
                    const float sideFacing = unit | radial;
                    const float toward = unit | towardSun;
                    // Thin fins are drawn twice with opposite winding.
                    sceneLambert = std::abs(sideFacing) < .001f ? std::abs(toward) :
                        std::max(0.f, toward * (sideFacing < 0.f ? -1.f : 1.f));
                }
            }
            const auto add = [&](const storm::ship::phonk::missile::Vertex &v) {
                storm::ship::phonk::missile::Vertex worn = v;
                worn.color = clusterBody ? daylightShade(v.color, sceneLambert) : v.color;
                if (missile.waterDentHits > 0 && !clusterBody && !missile.interceptionFragment && !missile.boosterStage) {
                    storm::ship::phonk::missile::applyWaterRicochetWear(
                        worn, missile.type,
                        missile.type == missile::Type::Oreshnik && missile.stageSeparated,
                        missile.waterDentHits, missile.shotId);
                }
                uint32_t color = worn.color;
                auto lp = worn.position;
                if (bodyHeat > 0.f) {
                    color = heatedBodyColor(color, lp.z, bodyHeat, bodyGlow, tailOffset,
                                            std::max(1.f, noseOffset - tailOffset));
                }
                if (missile.damageHits > 0) {
                    uint32_t cr = (color >> 16) & 255u, cg = (color >> 8) & 255u, cb = color & 255u;
                    const float hitSeed = shotVariation(missile.shotId, uint32_t(std::abs(lp.z) * 10.f + 50.f), 0x7c21fa91u);
                    const float scorchLimit = std::min(.26f, 0.14f * float(missile.damageHits));
                    const float emberLimit = std::min(.36f, scorchLimit + 0.08f * float(missile.damageHits));
                    if (hitSeed < scorchLimit) {
                        cr = uint32_t(float(cr) * 0.34f);
                        cg = uint32_t(float(cg) * 0.28f);
                        cb = uint32_t(float(cb) * 0.24f);
                    } else if (hitSeed < emberLimit) {
                        cr = std::min(255u, cr + 160u);
                        cg = uint32_t(float(cg) * 0.45f + 35.f);
                        cb = uint32_t(float(cb) * 0.15f);
                    }
                    color = (color & 0xff000000u) | (cr << 16) | (cg << 8) | cb;
                }
                bodies.push_back({relHead + (side*lp.x + up*lp.y + axis*lp.z)*modelScale,color});
            };
            add(a); add(b); add(c);
        };
        if (missile.boosterStage) {
            const float tumble = missile.age * 1.45f;
            const float ct = std::cos(tumble), st = std::sin(tumble);
            const auto tAxis = axis * ct + up * st;
            const auto tUp = up * ct - axis * st;
            axis = tAxis;
            up = tUp;
            storm::ship::phonk::missile::oreshnikStage1Geometry(emit);
        }
        else if (missile.interceptionFragment) interceptionDebrisGeometry(missile.submunitionVariant,emit);
        else if (isClusterSubmunition(missile) || missile.tandemChild) clusterSubmunitionGeometry(missile.submunitionVariant,emit);
        else if (missile.type == missile::Type::Oreshnik && missile.stageSeparated) storm::ship::phonk::missile::oreshnikStage2Geometry(emit);
        else storm::ship::phonk::missile::geometry(missile.type, emit);
        const bool cruise = missile.type == storm::ship::phonk::missile::Type::Kalibr;
        // Manual steering rebases missile.age to 0 every substep; use monotonic flightElapsed
        // so exhaust turbulence and shader advection never freeze during manual flight.
        const float continuousAge = std::max(0.f, missile.flightElapsed) + core.GetScaledDeltaRemainder() * .001f;
        const float visualAge = cruise && missile.manualFlight && missile.kalibrManualAge >= 0.f
            ? missile.kalibrManualAge + core.GetScaledDeltaRemainder() * .001f
            : (missile.manualFlight ? continuousAge : renderAge);
        const float oreshnikStage2Throttle = (missile.type == missile::Type::Oreshnik && missile.stageSeparated && missile.stageSeparatedAt >= 0.f)
            ? missile::oreshnikStage2Throttle(std::max(0.f, continuousAge - missile.stageSeparatedAt))
            : 1.f;
        const bool burning = !missile.interceptionFragment && !isBallisticSubmunition(missile) && !missile.coasting && !missile.waterPlunging &&
            oreshnikStage2Throttle > 0.f &&
            (!cruise || missile.continueVelocity || missile.ignitionPlayed);
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
        const float speedSquared = ~actualVelocity;
        const bool supersonic = std::isfinite(speedSquared) && speedSquared > 315.f * 315.f;
        const bool heatOreshnik = missile.type == missile::Type::Oreshnik;
        const bool reentry = !missile.interceptionFragment && !missile.intercepted &&
            !missile.suppressReentryHeat && std::isfinite(speedSquared) &&
            std::isfinite(missile.visualHeat) && missile.visualHeat > 0.f;
        const float speed = reentry || supersonic ? std::sqrt(speedSquared) : 0.f;
        const unsigned heatStyle = (heatOreshnik || clusterBody) ? 1u : 0u;
        uint32_t heatSeed = 0;
        if (reentry) {
            const uint32_t variant = isClusterSubmunition(missile) ? uint32_t(missile.submunitionVariant) + 1u : 0u;
            heatSeed = uint32_t(missile.owner) ^ (missile.shotId * 0x9e3779b9u) ^ (variant * 0x85ebca6bu);
            heatSeed ^= heatSeed >> 16; heatSeed *= 0x7feb352du;
            heatSeed ^= heatSeed >> 15; heatSeed *= 0x846ca68bu;
            heatSeed ^= heatSeed >> 16;
        }
        bool reentryEmitted = false;
        const float clusterVfxHeat = clusterBody ? (missile.type == missile::Type::Oreshnik ? 1.f : .85f) : 1.f;
        if (!missileVfx && !vfxBootstrapAttempted && reentry) {
            vfxBootstrapAttempted = true;
            StormMetalMissileVfxReentry(pRS->GetNativeDevice(), &nose.x, &axis.x, speed, missile.visualHeat * clusterVfxHeat, heatStyle, heatSeed, bodyLength, bodyRadius);
            reentryEmitted = true;
            missileVfx = StormMetalMissileVfxCapture(pRS->GetNativeDevice());
        }
        if (!missile.interceptionFragment && !missile.intercepted && !clusterBody && supersonic) {
            const float shockBodyRadius = (submunition ? clusterSubmunitionOuterRadius : missile::bodyRadius(missile.type)) * modelScale;
            submitShock(nose, axis, speed, reentry ? missile.visualHeat : 0.f, shockBodyRadius, nose.y);
        }
        if (missileVfx && reentry && !reentryEmitted)
            StormMetalMissileVfxReentry(pRS->GetNativeDevice(), &nose.x, &axis.x, speed, missile.visualHeat * clusterVfxHeat, heatStyle, heatSeed, bodyLength, bodyRadius);
        if (missileVfx && missile.damageHits > 0 && !missile.intercepted && !missile.waterPlunging && !missile.boosterStage) {
            const float breachZ = tailOffset + (noseOffset - tailOffset) * .38f;
            const auto breach = head + axis * (breachZ * modelScale) + side * (bodyRadius * .75f);
            const float breachPhase = .15f + std::fmod(continuousAge, 1.4f);
            StormMetalMissileVfxMotor(pRS->GetNativeDevice(), &breach.x, &axis.x, 4, breachPhase);
        }
        if (missile.interceptionFragment && (missileVfx || !vfxBootstrapAttempted)) {
            if (!missileVfx) vfxBootstrapAttempted = true;
            StormMetalMissileVfxMotor(pRS->GetNativeDevice(), &head.x, &axis.x, 4, missile.age);
            if (!missileVfx) missileVfx = StormMetalMissileVfxCapture(pRS->GetNativeDevice());
        }
        if (missileVfx && cruise && !burning && !missile.coasting && !missile.continueVelocity && !missile.ignitionPlayed &&
            visualAge < missile::kalibrEjectionDuration(missile.flightVariation) && !missile.interceptionFragment && !isBallisticSubmunition(missile)) {
            const auto tail = head - axis * (4.f * modelScale);
            StormMetalMissileVfxMotor(pRS->GetNativeDevice(), &tail.x, &axis.x, 8, visualAge);
        }
        if (cruise && !burning && !missile.continueVelocity && !missile.intercepted &&
            !missile.interceptionFragment && (missileVfx || !vfxBootstrapAttempted)) {
            const float throttle = missile::kalibrStarterThrottle(visualAge, missile.flightVariation);
            if (throttle > 0.f) {
                const auto tail = head - axis * (4.f * modelScale);
                if (!missileVfx) vfxBootstrapAttempted = true;
                StormMetalMissileVfxMotorThrottle(pRS->GetNativeDevice(), &tail.x, &axis.x, throttle, visualAge);
                if (!missileVfx) missileVfx = StormMetalMissileVfxCapture(pRS->GetNativeDevice());
            }
        }
        if (missileVfx && cruise && !missile.continueVelocity && !missile.intercepted) {
            const bool launchTurn = !missile.manualFlight && missile.age >= missile::kalibrPivotStart(missile.flightVariation) &&
                                    missile.age < missile::kalibrLaunchDuration(missile.flightVariation);
            const float pulseAge = launchTurn ? missile.age - missile::kalibrPivotStart(missile.flightVariation) : missile.age - missile.divertStart;
            const bool correction = !launchTurn && missile.divertStart >= 0.f && (~missile.guidanceVelocity) > 1.f;
            const bool launchPulse = launchTurn && missile::kalibrLaunchJetActive(missile.age, missile.flightVariation);
            if (launchPulse || (correction && kalibrDivertPulse(pulseAge, missile.shotId, uint32_t(missile.owner), false))) {
                auto desired = launchTurn ? missile.target - head : missile.guidanceVelocity;
                auto exhaust = desired - axis * (desired | axis);
                if ((~exhaust) > .001f) {
                    exhaust = !exhaust * -1.f;
                    // Opposing jets start and brake the turn; coast between
                    // them while the body retains angular motion.
                    const bool braking = launchTurn && missile::kalibrLaunchJetBraking(missile.age, missile.flightVariation);
                    const auto jet = head + axis * (braking ? 2.f : -2.f);
                    StormMetalMissileVfxDivert(pRS->GetNativeDevice(), &jet.x, &exhaust.x, .45f, missile.age);
                }
            }
        }
        const bool sputterBurning = !missile.interceptionFragment && !isBallisticSubmunition(missile) &&
            !missile.waterPlunging && !missile.intercepted && !burning && missile.flameSputterRemaining > 0.f;
        float burnThrottle = burning ? oreshnikStage2Throttle : 0.f;
        const uint8_t flameDamage = std::min<uint8_t>(3u, missile.damageHits + missile.waterDentHits);
        if (burning && (flameDamage > 0 || missile.flameSputterRemaining > 0.f)) {
            const float dmgBase = std::max(.62f, 1.f - .10f * float(flameDamage));
            const float hitDip = missile.flameSputterRemaining > 0.f
                ? (.68f + .32f * std::sin(continuousAge * 63.f))
                : 1.f;
            const float flicker = .88f + .12f * std::sin(continuousAge * 47.f + float(missile.shotId % 13u));
            burnThrottle *= dmgBase * flicker * hitDip;
        } else if (sputterBurning) {
            const float u = std::clamp(missile.flameSputterRemaining / std::max(.05f, missile.flameSputterDuration), 0.f, 1.f);
            const float cough = std::clamp(.45f + .65f * std::sin(continuousAge * 58.f + std::sin(continuousAge * 21.f)), .12f, 1.f);
            burnThrottle = u * u * cough;
        }
        if ((burning || sputterBurning) && burnThrottle > .02f && (missileVfx || !vfxBootstrapAttempted)) {
            const float nozzleZ = (missile.type == missile::Type::Oreshnik && missile.stageSeparated)
                ? missile::oreshnikStage2NozzleZ()
                : -(missile.continueVelocity && missile.cluster ? 2.f :
                    cruise ? 4.f : missile.type == missile::Type::Shtorm ? 6.f : 5.f);
            const auto tail = head + axis * (nozzleZ * modelScale);
            // Keep bend and motorAge strictly monotonic across stage burnout / coasting rebases
            // so the exhaust flame never freezes or snaps backward when missile.age resets.
            const auto bend = exhaustBend(axis, continuousAge, missile.visualExhaustAxis, missile.visualExhaustAge);
            const float motorAge = cruise
                ? std::max(.35f, continuousAge - missile::kalibrLaunchDuration(missile.flightVariation))
                : std::max(.35f, continuousAge);
            if (!missileVfx && !vfxBootstrapAttempted) vfxBootstrapAttempted = true;
            StormMetalMissileVfxMotorBend(pRS->GetNativeDevice(), &tail.x, &axis.x, &bend.x,
                                          missileVfxType(missile.type), continuousAge, std::sqrt(speedSquared), motorAge, burnThrottle);
            if (!missileVfx) missileVfx = StormMetalMissileVfxCapture(pRS->GetNativeDevice());
        }
#endif
    }
    const auto drawInterceptors = [&](auto &interceptors) {
    for (auto &interceptor : interceptors)
    {
        if (interceptor.finished || !std::isfinite(interceptor.duration) || interceptor.duration <= 0.f) continue;
        const float fractionalTime = core.GetScaledDeltaRemainder() * .001f;
        const float t = std::clamp((interceptor.age + fractionalTime) / interceptor.duration, 0.f, 1.f);
        const float previousT = std::max(0.f, t - .12f);
        const auto point = [&](float u) { return interceptorPosition(interceptor, u); };
        const auto head = interceptor.patriot ? interceptor.position + interceptor.velocity * fractionalTime : point(t);
        const auto relHead = head - camera;
        auto direction = interceptor.patriot ? interceptor.velocity : head-point(previousT);
        if ((~direction) < .001f) continue;
        direction = !direction;
        const auto tail = interceptor.patriot ? head-direction*5.2f : point(previousT);
        auto side = direction ^ CVECTOR(0.f, 1.f, 0.f);
        if ((~side) < .001f) side = direction ^ CVECTOR(1.f, 0.f, 0.f);
        if ((~side) < .001f) continue;
        side = !side;
        auto up = !(direction ^ side);
        const float roll = (interceptor.age + fractionalTime) * .35f + interceptor.lateral * .03f;
        const auto rolledSide = side * std::cos(roll) + up * std::sin(roll);
        up = up * std::cos(roll) - side * std::sin(roll);
        side = rolledSide;
        auto trailSide = direction ^ (camera - head);
        if ((~trailSide) > .001f) trailSide = !trailSide;
        else trailSide = side;
        const float interceptorGlow = heatStrength(interceptor.visualHeat);
        const float interceptorTone = heatTone(interceptor.visualHeat);
        const auto emitInterceptor = [&](const auto &a, const auto &b, const auto &c) {
                const auto add = [&](const auto &v) {
                    const float scale = interceptor.patriot ? 1.f : .5f;
                    uint32_t color = v.color;
                    if (interceptorGlow > 0.f) {
                        color = heatedBodyColor(color, v.position.z, interceptorGlow, interceptorTone,
                                                interceptor.patriot ? -1.35f : -.4f,
                                                interceptor.patriot ? 1.35f : 5.7f);
                    }
                    bodies.push_back({relHead + (side*v.position.x + up*v.position.y + direction*v.position.z)*scale, color});
                };
                add(a); add(b); add(c);
            };
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
        // Sample the same positions and simulated time used by the flight path.
        // Between Patriot's fixed steps, retain its current simulated velocity.
        const float elapsed = interceptor.age - interceptor.frameStartAge;
        float interceptorVisualSpeed = 0.f;
        if ((missileVfx || !vfxBootstrapAttempted) && std::isfinite(elapsed) && elapsed >= 0.f) {
            auto velocity = CVECTOR(0.f);
            if (interceptor.patriot) velocity = interceptor.velocity;
            else if (elapsed > .00001f) {
                const auto from = interceptorPosition(interceptor, std::clamp(interceptor.frameStartAge / interceptor.duration, 0.f, 1.f));
                velocity = (head - from) * (1.f / elapsed);
            }
            const float speedSquared = ~velocity;
            if (std::isfinite(speedSquared)) interceptorVisualSpeed = std::sqrt(speedSquared);
            if (interceptorVisualSpeed > 343.f) {
                const float speed = std::sqrt(speedSquared);
                const auto flightAxis = velocity * (1.f / speed);
                submitShock(head, flightAxis, speed, interceptor.visualHeat,
                            interceptor.patriot ? storm_metal::patriot_visual::outerRadius : missile::outerRadius(missile::Type::Kalibr)*.5f,
                            head.y);
            }
            if (missileVfx && std::isfinite(speedSquared) && std::isfinite(interceptor.visualHeat) && interceptor.visualHeat > .0001f) {
                const float speed = std::sqrt(speedSquared);
                const auto heatAxis = speed > .001f ? velocity * (1.f / speed) : direction;
                const auto interceptorNose = head + heatAxis * (interceptor.patriot ? 0.f : missile::noseTip(missile::Type::Kalibr)*.5f);
                const float length = interceptor.patriot ? -storm_metal::patriot_visual::tailZ :
                    (missile::noseTip(missile::Type::Kalibr)-missile::tailTip(missile::Type::Kalibr))*.5f;
                const float radius = interceptor.patriot ? storm_metal::patriot_visual::outerRadius : missile::outerRadius(missile::Type::Kalibr)*.5f;
                StormMetalMissileVfxReentry(pRS->GetNativeDevice(), &interceptorNose.x, &heatAxis.x, speed, interceptor.visualHeat, 0u, interceptor.serial, length, radius);
            }
        }
        if (interceptor.patriot) storm_metal::patriot_visual::geometry(emitInterceptor);
        else
#endif
            storm::ship::phonk::missile::geometry(storm::ship::phonk::missile::Type::Kalibr, emitInterceptor);
#ifdef STORM_METAL_SCENE_HUD_BOUNDARY
        if (missileVfx && interceptor.patriot && interceptor.diverting)
            StormMetalMissileVfxDivert(pRS->GetNativeDevice(), &head.x, &interceptor.divertExhaust.x, 1.f, interceptor.age);
        if ((!interceptor.patriot || patriotMotor(interceptor.age)) && (missileVfx || !vfxBootstrapAttempted)) {
            const auto motorTail = head-direction*(interceptor.patriot ? 5.2f : 2.f);
            const auto bend = exhaustBend(direction,interceptor.age,interceptor.visualExhaustAxis,interceptor.visualExhaustAge);
            const float motorAge = interceptor.patriot && interceptor.age >= 4.f ? interceptor.age-4.f : interceptor.age;
            submitMotor(motorTail, direction, bend, interceptor.patriot ? 7 : 2, interceptor.age,
                        interceptorVisualSpeed, motorAge);
        }
#endif
    }
    };
    drawInterceptors(phonkOrdnance.interceptors);
    drawInterceptors(phonkOrdnance.testInterceptors);
    if (!bodies.empty()) {
        struct RenderState { storm_render::RenderStateField field; uint32_t value, previous; };
        RenderState states[] = {
            {storm_render::RenderLighting,0,0}, {storm_render::RenderFog,0,0},
            {storm_render::RenderAlphaTest,0,0}, {storm_render::RenderBlend,0,0},
            {storm_render::RenderCullMode,storm_render::CullNone,0},
            {storm_render::RenderDepthTest,storm_render::DepthEnabled,0},
            {storm_render::RenderDepthCompare,storm_render::CompareLessEqual,0},
            {storm_render::RenderDepthWrite,1,0}
        };
        struct StageState { unsigned stage; storm_render::StageField field; uint32_t value, previous; };
        StageState stages[] = {
            {0,storm_render::StageColorOp,storm_render::TextureOpSelectArg1,0},
            {0,storm_render::StageColorArg1,storm_render::textureArg::diffuse,0},
            {0,storm_render::StageAlphaOp,storm_render::TextureOpSelectArg1,0},
            {0,storm_render::StageAlphaArg1,storm_render::textureArg::diffuse,0},
            {0,storm_render::StageResultArg,storm_render::textureArg::current,0},
            {1,storm_render::StageColorOp,storm_render::TextureOpDisable,0},
            {1,storm_render::StageAlphaOp,storm_render::TextureOpDisable,0}
        };
        for(auto &s:states) { pRS->GetRenderState(s.field,&s.previous);pRS->SetRenderState(s.field,s.value); }
        for(auto &s:stages) { pRS->GetTextureStageState(s.stage,s.field,&s.previous);pRS->SetTextureStageState(s.stage,s.field,s.value); }
        pRS->DrawPrimitiveUP(storm_render::PrimitiveTriangleList,storm_render::vertexFormat::xyz | storm_render::vertexFormat::diffuse,
                             uint32_t(bodies.size()/3),bodies.data(),sizeof(Vertex),nullptr);
        for(const auto &s:stages)pRS->SetTextureStageState(s.stage,s.field,s.previous);
        for(const auto &s:states)pRS->SetRenderState(s.field,s.previous);
    }
    if (at) pRS->DrawPrimitiveUP(storm_render::PrimitiveTriangleList,
        storm_render::vertexFormat::xyz | storm_render::vertexFormat::diffuse,
        at / 3, vertices.data(), sizeof(Vertex), "PhonkLaser");

    // 3D airborne target & lead-zone reticle for player AA (both from deck/ship and while piloting a missile).
    if (sourceShip) {
        auto *srcCh = sourceShip->GetACharacter();
        if (ATTRIBUTES::IsLive(srcCh) && srcCh->GetAttributeAsDword("MainCharacter", 0) != 0) {
            const int32_t ownerIdx = int32_t(srcCh->GetAttributeAsDword("index", uint32_t(-1)));
            const NuclearMissile *piloted = nullptr;
            if (phonkOrdnance.cameraShot) {
                for (const auto &m : phonkOrdnance.missiles) {
                    if (m.active && !m.intercepted && !m.interceptionFragment &&
                        m.shotId == phonkOrdnance.cameraShot && missile::isAirDefense(m.type)) {
                        piloted = &m;
                        break;
                    }
                }
            }
            const bool deckAiming = !piloted && sourceShip->PhonkActive() &&
                phonkOrdnance.weapon == 7 && missile::isAirDefense(phonkOrdnance.missileType);
            if (piloted || deckAiming) {
                auto *phonkAttr = pSea && pSea->AttributesPointer ? pSea->AttributesPointer->GetAttributeClass("Phonk") : nullptr;
                const float firingRange = missileRange(phonkAttr ? phonkAttr->GetAttributeAsFloat("MissileRange", nuclearRange) : nuclearRange);
                const float pAge = piloted ? missileRenderAge(*piloted, core.GetScaledDeltaRemainder()) : 0.f;
                const CVECTOR ourPos = piloted ? nuclearPosition(*piloted, pAge) : (sourceShip->GetPos() + CVECTOR(0.f, 8.f, 0.f));
                const CVECTOR ourVel = piloted ? nuclearVelocity(*piloted, pAge) : CVECTOR(0.f);
                const float ourSpeed = piloted
                    ? std::max(250.f, std::sqrt(~ourVel))
                    : std::max(250.f, missile::profile(phonkOrdnance.missileType).speed);
                const missile::Type ourType = piloted ? piloted->type : phonkOrdnance.missileType;
                missile::FlightVariation hudVar = piloted ? piloted->flightVariation : missile::FlightVariation{};
                if (!piloted) {
                    const auto prefix = std::string("SeaPhonk.Missile") + std::to_string(uint32_t(ourType));
                    if (auto *v = srcCh->FindAClass(srcCh, (prefix + ".Speed").c_str()))
                        hudVar.configuredSpeed = missile::settingScale(v->GetAttributeAsFloat());
                    if (auto *v = srcCh->FindAClass(srcCh, (prefix + ".Acceleration").c_str()))
                        hudVar.configuredAcceleration = missile::settingScale(v->GetAttributeAsFloat());
                }
                CMatrix viewMtx, prjMtx, vpMtx;
                pRS->GetTransform(storm_render::TransformView, viewMtx);
                pRS->GetTransform(storm_render::TransformProjection, prjMtx);
                vpMtx.EqMultiply(viewMtx, prjMtx);
                storm_render::Viewport vp{};
                pRS->GetViewport(&vp);
                const float halfW = float(vp.Width) * .5f;
                const float halfH = float(vp.Height) * .5f;
                const float uiScale = std::clamp(float(vp.Height) / 1080.f, .75f, 1.5f);
                const float activeZonePx = 105.f * uiScale;
                const float leadSnapPx = 42.f * uiScale;
                viewMtx.Transposition();
                const CVECTOR camPos = viewMtx.Pos();
                const CVECTOR camFwd = (~viewMtx.Vz()) > 1e-4f ? !viewMtx.Vz() : CVECTOR(0.f, 0.f, 1.f);
                const float camPlaneD = camFwd | camPos;
                const auto projectToScreen = [&](const CVECTOR &world, float &sx, float &sy) -> bool {
                    if ((world | camFwd) <= camPlaneD + .5f) return false;
                    MTX_PRJ_VECTOR prj{};
                    vpMtx.Projection(const_cast<CVECTOR *>(&world), &prj, 1, halfW, halfH, sizeof(CVECTOR), sizeof(MTX_PRJ_VECTOR));
                    if (!std::isfinite(prj.x) || !std::isfinite(prj.y)) return false;
                    if (prj.x < -200.f || prj.x > float(vp.Width) + 200.f || prj.y < -200.f || prj.y > float(vp.Height) + 200.f)
                        return false;
                    sx = prj.x;
                    sy = prj.y;
                    return true;
                };
                struct AirLeadTarget {
                    CVECTOR pos, lead;
                    float dist, leadTime;
                    float tx, ty, lx, ly;
                    bool hasPos, hasLead;
                    float screenDist, leadScreenDist;
                    bool reachable, inAimZone, own;
                };
                std::vector<AirLeadTarget> leadTargets;
                const auto collectLeads = [&](const std::vector<NuclearMissile> &list) {
                    for (const auto &tm : list) {
                        if (!airDefenseTargetEligible(tm, ownerIdx, piloted, false, true)) continue;
                        const float tAge = missileRenderAge(tm, core.GetScaledDeltaRemainder());
                        const auto sol = solveAirIntercept(ourType, ourPos, ourSpeed, piloted != nullptr,
                            firingRange, pSea, tm, tAge, hudVar);
                        if (sol.dist > std::max(14000.f, firingRange * 1.15f) || sol.dist < (tm.owner == ownerIdx ? 80.f : 1.f)) continue;
                        float tx = 0.f, ty = 0.f, lx = 0.f, ly = 0.f;
                        const bool hasPos = projectToScreen(sol.targetPos, tx, ty);
                        const bool hasLead = projectToScreen(sol.leadPos, lx, ly);
                        if (!hasPos && !hasLead) continue;
                        const float posScr = hasPos ? std::hypot(tx - halfW, ty - halfH) : 1e9f;
                        const float leadScr = hasLead ? std::hypot(lx - halfW, ly - halfH) : 1e9f;
                        const float bestScr = std::min(posScr, leadScr);
                        const bool inZone = bestScr <= activeZonePx;
                        leadTargets.push_back({sol.targetPos, sol.leadPos, sol.dist, sol.leadTime,
                            tx, ty, lx, ly, hasPos, hasLead, bestScr, leadScr,
                            sol.reachable, inZone, tm.owner == ownerIdx});
                    }
                };
                for (const auto sid : core.GetEntityIds("ship")) {
                    auto *ship = static_cast<SHIP *>(core.GetEntityPointer(sid));
                    if (ship && ship->bMounted) collectLeads(ship->phonkOrdnance.missiles);
                }
                if (AIFort::pAIFort) {
                    for (unsigned fn = 0; fn < AIFort::pAIFort->GetNumForts(); ++fn) {
                        auto *fort = AIFort::pAIFort->GetFort(fn);
                        if (auto *fstate = fort ? fort->GetPhonkOrdnance() : nullptr) collectLeads(fstate->missiles);
                    }
                }
                // Rank: active reachable in aim zone first, then other reachable, then disabled.
                const auto tierOf = [](const AirLeadTarget &lt) -> int {
                    if (lt.reachable && lt.inAimZone) return 0;
                    if (lt.reachable) return 1;
                    return 2;
                };
                std::sort(leadTargets.begin(), leadTargets.end(),
                          [&](const AirLeadTarget &a, const AirLeadTarget &b) {
                              const int ta = tierOf(a), tb = tierOf(b);
                              if (ta != tb) return ta < tb;
                              if (a.own != b.own) return !a.own;
                              if (ta == 0) return a.screenDist < b.screenDist;
                              return a.dist < b.dist;
                          });
                if (leadTargets.size() > 24) leadTargets.resize(24);
                const bool hasActiveInZone = !leadTargets.empty() && leadTargets[0].reachable && leadTargets[0].inAimZone;
                struct ScreenHudVertex { CVECTOR pos; float w; uint32_t col; };
                std::vector<ScreenHudVertex> hud2d;
                const auto add2dLine = [&](float x0, float y0, float x1, float y1, float thick, uint32_t col) {
                    const float dx = x1 - x0, dy = y1 - y0;
                    const float len = std::hypot(dx, dy);
                    if (len < .2f) return;
                    const float nx = -dy / len * (thick * .5f);
                    const float ny = dx / len * (thick * .5f);
                    hud2d.push_back({{x0 - nx, y0 - ny, 0.f}, 1.f, col});
                    hud2d.push_back({{x0 + nx, y0 + ny, 0.f}, 1.f, col});
                    hud2d.push_back({{x1 + nx, y1 + ny, 0.f}, 1.f, col});
                    hud2d.push_back({{x0 - nx, y0 - ny, 0.f}, 1.f, col});
                    hud2d.push_back({{x1 + nx, y1 + ny, 0.f}, 1.f, col});
                    hud2d.push_back({{x1 - nx, y1 - ny, 0.f}, 1.f, col});
                };
                const auto add2dArcRing = [&](float cx, float cy, float r, float thick, uint32_t col, bool full = false) {
                    constexpr unsigned segs = 32;
                    for (unsigned s = 0; s < segs; ++s) {
                        if (!full && (s % 8u == 0u)) continue;
                        const float a0 = 6.2831853f * (float(s) + (full ? 0.f : .18f)) / float(segs);
                        const float a1 = 6.2831853f * (float(s) + (full ? 1.f : .82f)) / float(segs);
                        add2dLine(cx + std::cos(a0) * r, cy + std::sin(a0) * r,
                                  cx + std::cos(a1) * r, cy + std::sin(a1) * r, thick, col);
                    }
                };
                const auto add2dBrackets = [&](float cx, float cy, float r, float thick, uint32_t col) {
                    const float leg = r * .48f;
                    for (int sx : {-1, 1}) {
                        for (int sy : {-1, 1}) {
                            const float x = cx + float(sx) * r, y = cy + float(sy) * r;
                            add2dLine(x, y, x - float(sx) * leg, y, thick, col);
                            add2dLine(x, y, x, y - float(sy) * leg, thick, col);
                        }
                    }
                };
                const auto add2dDiamond = [&](float cx, float cy, float r, float thick, uint32_t col) {
                    add2dLine(cx, cy - r, cx + r, cy, thick, col);
                    add2dLine(cx + r, cy, cx, cy + r, thick, col);
                    add2dLine(cx, cy + r, cx - r, cy, thick, col);
                    add2dLine(cx - r, cy, cx, cy - r, thick, col);
                };
                // Subtle AA acquisition aperture arcs around screen center so the active zone is legible.
                if (deckAiming && !outsideCamera()) {
                    const uint32_t zoneCol = hasActiveInZone ? 0x7c6cf5ffu : 0x34a8c8d8u;
                    const float zoneTh = (hasActiveInZone ? 1.15f : .85f) * uiScale;
                    constexpr unsigned segs = 48;
                    for (unsigned q = 0; q < 4; ++q) {
                        const float centerA = .78539816f + float(q) * 1.57079633f;
                        const float halfSpan = .24f;
                        constexpr unsigned sub = 5;
                        for (unsigned k = 0; k < sub; ++k) {
                            const float a0 = centerA - halfSpan + (2.f * halfSpan) * (float(k) / float(sub));
                            const float a1 = centerA - halfSpan + (2.f * halfSpan) * (float(k + 1) / float(sub));
                            add2dLine(halfW + std::cos(a0) * activeZonePx, halfH + std::sin(a0) * activeZonePx,
                                      halfW + std::cos(a1) * activeZonePx, halfH + std::sin(a1) * activeZonePx,
                                      zoneTh, zoneCol);
                        }
                    }
                }
                struct HudLabel { int32_t x, y; uint32_t col; char text[48]; };
                std::vector<HudLabel> labels;
                for (size_t idx = 0; idx < leadTargets.size(); ++idx) {
                    const auto &lt = leadTargets[idx];
                    const bool active = lt.reachable && lt.inAimZone;
                    const bool primary = active && idx == 0;
                    const bool disabled = !lt.reachable;
                    const bool snapped = primary && lt.leadScreenDist <= leadSnapPx;
                    const float rT = (primary ? 10.5f : active ? 8.8f : disabled ? 6.5f : 7.2f) * uiScale;
                    const float rL = (primary ? 13.0f : active ? 10.5f : disabled ? 7.5f : 8.5f) * uiScale;
                    const float th = (primary ? 1.5f : active ? 1.25f : disabled ? .85f : 1.0f) * uiScale;
                    uint32_t lockCol = 0, ringCol = 0, pipCol = 0, dashRgb = 0x7ceffffu;
                    uint32_t dashBaseA = 0x16, dashGainA = 0x24;
                    if (disabled) {
                        lockCol = lt.inAimZone ? 0x609aa6b0u : 0x3888949eu;
                        ringCol = lt.inAimZone ? 0x548c98a2u : 0x307c8892u;
                        pipCol = 0x0u;
                        dashRgb = 0x8a96a0u;
                        dashBaseA = 0x12; dashGainA = 0x18;
                    } else if (primary) {
                        lockCol = lt.own ? 0xec5cf2a8u : 0xf2ff7b3au;
                        ringCol = snapped ? 0xf8b0ffeau : 0xe86cf5ffu;
                        pipCol = 0xfaffffffu;
                        dashRgb = lt.own ? 0x78f5c4u : 0x7ceffffu;
                        dashBaseA = 0x38; dashGainA = 0x74;
                    } else if (active) {
                        lockCol = lt.own ? 0xb85cf2a8u : 0xc0ff9442u;
                        ringCol = 0xb46cf5ffu;
                        pipCol = 0xd8eeffffu;
                        dashRgb = lt.own ? 0x78f5c4u : 0x7ceffffu;
                        dashBaseA = 0x28; dashGainA = 0x50;
                    } else {
                        lockCol = lt.own ? 0x585cf2a8u : 0x5cff9e3du;
                        ringCol = 0x526cf5ffu;
                        pipCol = 0x6ceeffffu;
                        dashBaseA = 0x14; dashGainA = 0x22;
                    }
                    if (lt.hasPos) add2dBrackets(lt.tx, lt.ty, rT, th, lockCol);
                    if (lt.hasLead) {
                        add2dArcRing(lt.lx, lt.ly, rL, th, ringCol, false);
                        if (disabled) {
                            // Clear diagonal slash marks unreachable lead points as disabled.
                            const float s = rL * .62f;
                            add2dLine(lt.lx - s, lt.ly + s, lt.lx + s, lt.ly - s, th * .95f, ringCol);
                        } else {
                            add2dArcRing(lt.lx, lt.ly, (primary ? 2.1f : 1.6f) * uiScale, th * .95f, pipCol, true);
                            if (primary) {
                                const float tickIn = rL * .84f, tickOut = rL * 1.34f;
                                add2dLine(lt.lx + tickIn, lt.ly, lt.lx + tickOut, lt.ly, th * .85f, ringCol);
                                add2dLine(lt.lx - tickIn, lt.ly, lt.lx - tickOut, lt.ly, th * .85f, ringCol);
                                add2dLine(lt.lx, lt.ly + tickIn, lt.lx, lt.ly + tickOut, th * .85f, ringCol);
                                add2dLine(lt.lx, lt.ly - tickIn, lt.lx, lt.ly - tickOut, th * .85f, ringCol);
                                if (snapped) add2dDiamond(lt.lx, lt.ly, rL * .52f, th * .95f, pipCol);
                            }
                        }
                    }
                    if (lt.hasPos && lt.hasLead) {
                        const float dx = lt.lx - lt.tx, dy = lt.ly - lt.ty;
                        const float spanLen = std::hypot(dx, dy);
                        if (spanLen > rT + rL + 6.f * uiScale) {
                            const float ux = dx / spanLen, uy = dy / spanLen;
                            const float startOff = rT * 1.25f;
                            const float usable = (spanLen - rL * 1.15f) - startOff;
                            if (usable > 6.f * uiScale) {
                                const unsigned dashes = std::clamp(unsigned(usable / (10.f * uiScale)), 2u, 10u);
                                for (unsigned d = 0; d < dashes; ++d) {
                                    const float u0 = float(d) / float(dashes);
                                    const float u1 = (float(d) + .40f) / float(dashes);
                                    const uint32_t alpha = uint32_t(dashBaseA + float(dashGainA) * u0);
                                    add2dLine(lt.tx + ux * (startOff + usable * u0), lt.ty + uy * (startOff + usable * u0),
                                              lt.tx + ux * (startOff + usable * u1), lt.ty + uy * (startOff + usable * u1),
                                              th * .65f, (alpha << 24) | dashRgb);
                                }
                            }
                        }
                    }
                    if (lt.hasPos && (active || (disabled && lt.inAimZone) || (!disabled && lt.dist < 4500.f))) {
                        HudLabel lbl{};
                        lbl.x = int32_t(lt.tx + rT + 6.f * uiScale);
                        lbl.y = int32_t(lt.ty - 7.f * uiScale);
                        if (disabled) {
                            lbl.col = 0x709aa6b0u;
                            if (lt.dist >= 1000.f)
                                std::snprintf(lbl.text, sizeof(lbl.text), "OUT %.1fkm", lt.dist * .001f);
                            else
                                std::snprintf(lbl.text, sizeof(lbl.text), "OUT %.0fm", lt.dist);
                        } else {
                            lbl.col = primary ? (lt.own ? 0xe8b8ffdeu : 0xf0dff8ffu)
                                    : active ? 0xc4d4f0f8u : 0x78cfe8f0u;
                            const char *prefix = lt.own ? "OWN " : "";
                            if (lt.dist >= 1000.f)
                                std::snprintf(lbl.text, sizeof(lbl.text), active ? "%s%.1fkm • %.1fs" : "%s%.1fkm", prefix, lt.dist * .001f, lt.leadTime);
                            else
                                std::snprintf(lbl.text, sizeof(lbl.text), active ? "%s%.0fm • %.1fs" : "%s%.0fm", prefix, lt.dist, lt.leadTime);
                        }
                        labels.push_back(lbl);
                    }
                }
                if (!hud2d.empty()) {
                    uint32_t prevDepthTest = 0, prevDepthWrite = 0, prevBlend = 0, prevCull = 0;
                    pRS->GetRenderState(storm_render::RenderDepthTest, &prevDepthTest);
                    pRS->GetRenderState(storm_render::RenderDepthWrite, &prevDepthWrite);
                    pRS->GetRenderState(storm_render::RenderBlend, &prevBlend);
                    pRS->GetRenderState(storm_render::RenderCullMode, &prevCull);
                    pRS->SetRenderState(storm_render::RenderDepthTest, 0);
                    pRS->SetRenderState(storm_render::RenderDepthWrite, 0);
                    pRS->SetRenderState(storm_render::RenderBlend, 1);
                    pRS->SetRenderState(storm_render::RenderCullMode, storm_render::CullNone);
                    pRS->DrawPrimitiveUP(storm_render::PrimitiveTriangleList,
                        storm_render::vertexFormat::xyzwTransformed | storm_render::vertexFormat::diffuse | storm_render::vertexFormat::tex0,
                        uint32_t(hud2d.size() / 3), hud2d.data(), sizeof(ScreenHudVertex), "battle_only_color");
                    pRS->SetRenderState(storm_render::RenderCullMode, prevCull);
                    pRS->SetRenderState(storm_render::RenderBlend, prevBlend);
                    pRS->SetRenderState(storm_render::RenderDepthWrite, prevDepthWrite);
                    pRS->SetRenderState(storm_render::RenderDepthTest, prevDepthTest);
                }
                for (const auto &lbl : labels) {
                    pRS->ExtPrint(FONT_DEFAULT, lbl.col, 0, PR_ALIGN_LEFT, true, .56f * uiScale, 0, 0, lbl.x, lbl.y, "%s", lbl.text);
                }
            }
    }
    }
    pRS->SetTransform(storm_render::TransformWorld, previous);
    for (const auto &blast : phonkOrdnance.blasts)
    {
        if (blast.active)
            StormMetalDrawPhonkNuclearBlast(pRS->GetNativeDevice(), &blast.center.x, blast.yield.radius, blast.age,
                                           blast.seed, nuclearPressureFront(blast.yield, blast.age), nuclearPressureLife,
                                           false, unsigned(blast.smokeSurface), blast.stemFloor);
    }

    // -------------------------------------------------------------
    // Render Harpoon Cables & In-Flight Harpoons
    // -------------------------------------------------------------
    auto *myModel = sourceShip ? sourceShip->GetModel() : nullptr;
    if (myModel && (!phonkOrdnance.harpoonCables.empty() || !phonkOrdnance.harpoonProjectiles.empty()))
    {
        pRS->SetTransform(storm_render::TransformWorld, CMatrix());
        std::vector<Vertex> cableVerts;
        const auto drawThickLine = [&](const CVECTOR &p1, const CVECTOR &p2, float thickness, uint32_t color)
        {
            CVECTOR delta = p2 - p1;
            float len = std::sqrt(~delta);
            if (len < 0.001f) return;
            CVECTOR dir = delta / len;
            CVECTOR side = dir ^ (camera - p1);
            float sideLen = std::sqrt(~side);
            if (sideLen < 0.001f) side = dir ^ CVECTOR(0.f, 1.f, 0.f);
            sideLen = std::sqrt(~side);
            if (sideLen < 0.001f) return;
            side = (side / sideLen) * (thickness * 0.5f);

            cableVerts.push_back({p1 - side, color});
            cableVerts.push_back({p1 + side, color});
            cableVerts.push_back({p2 + side, color});
            cableVerts.push_back({p1 - side, color});
            cableVerts.push_back({p2 + side, color});
            cableVerts.push_back({p2 - side, color});
        };

        for (const auto &cable : phonkOrdnance.harpoonCables)
        {
            if (!cable.active) continue;
            auto *targetShip = static_cast<SHIP *>(core.GetEntityPointer(cable.targetShip));
            if (!targetShip || !targetShip->GetModel() || targetShip->isDead()) continue;
            const CVECTOR p1 = myModel->mtx * cable.playerLocalAnchor;
            const CVECTOR p2 = targetShip->GetModel()->mtx * cable.targetLocalAnchor;
            const float distance = std::sqrt(~(p2 - p1));
            if (!std::isfinite(distance) || distance < 0.1f) continue;
            const float slack = std::max(0.f, cable.restingLength - distance);
            const float sag = std::min({0.3f + slack * 0.20f, distance * 0.06f, 3.5f});
            constexpr int segments = 8;
            CVECTOR last = p1;
            for (int segment = 1; segment <= segments; ++segment)
            {
                const float t = static_cast<float>(segment) / segments;
                CVECTOR next = p1 + (p2 - p1) * t;
                next.y -= 4.f * sag * t * (1.f - t);
                drawThickLine(last, next, 0.16f, 0xff777267u);
                last = next;
            }
        }
        if (!cableVerts.empty())
        {
            pRS->DrawPrimitiveUP(storm_render::PrimitiveTriangleList,
                storm_render::vertexFormat::xyz | storm_render::vertexFormat::diffuse,
                uint32_t(cableVerts.size() / 3), cableVerts.data(), sizeof(Vertex), "PhonkTowCable");
            cableVerts.clear();
        }

        for (const auto &proj : phonkOrdnance.harpoonProjectiles)
        {
            if (!proj.active) continue;
            CVECTOR p1 = myModel->mtx * proj.playerLocalAnchor;
            CVECTOR p2 = proj.position;
            drawThickLine(p1, p2, 0.35f, 0xffb0c4deu);
            // Draw arrowhead
            CVECTOR arrowBack = proj.position - (!proj.velocity) * 4.0f;
            drawThickLine(arrowBack, proj.position, 0.9f, 0xffff4500u);
        }

        if (!cableVerts.empty())
        {
            pRS->DrawPrimitiveUP(storm_render::PrimitiveTriangleList,
                storm_render::vertexFormat::xyz | storm_render::vertexFormat::diffuse,
                uint32_t(cableVerts.size() / 3), cableVerts.data(), sizeof(Vertex), "PhonkLaser");
        }
        pRS->SetTransform(storm_render::TransformWorld, previous);
    }
}
