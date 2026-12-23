#pragma once
#include <algorithm>
#include <cmath>

namespace storm_weather::authored {
struct Phase {
    int current = 3, next = 3;
    float blend = 0.f;
};

inline float smooth(float value) {
    value = std::clamp(value, 0.f, 1.f);
    return value * value * (3.f - 2.f * value);
}

inline Phase phase(float hour) {
    Phase result;
    if (!std::isfinite(hour)) return result;
    hour = std::fmod(hour, 24.f);
    if (hour < 0.f) hour += 24.f;
    // Original DayStorm boundaries; one-hour fades preserve their dayparts.
    const float boundaries[] = {6.f, 10.f, 18.f, 22.f};
    for (int index = 0; index < 4; ++index) {
        if (hour < boundaries[index] - .5f) break;
        if (hour <= boundaries[index] + .5f)
            return {(index + 3) % 4, index, smooth(hour - boundaries[index] + .5f)};
        result.current = result.next = index;
    }
    return result;
}

inline float amount(float coverage, float density) {
    if (!std::isfinite(coverage) || !std::isfinite(density)) return 0.f;
    return smooth((coverage - .55f) / .40f) * smooth((density - .45f) / .40f);
}

inline float density(float coverage) { return .35f + coverage * .55f; }

// DayStorm ambient belongs to thunder, not to every closed cloud deck. Sky, fog
// and sun keep following coverage through amount().
inline float ambientStorm(float amount, float storm) {
    return std::isfinite(storm) ? amount * smooth(storm / .60f) : 0.f;
}

// Share of the hour's ambient left under a cloud deck that is not a storm.
inline float overcastAmbient(float amount, float storm, float rain) {
    if (!std::isfinite(rain)) rain = 0.f;
    return 1.f - (amount - ambientStorm(amount, storm)) * (.10f + .12f * std::clamp(rain, 0.f, 1.f));
}

// The storm photographs remove the direct sun. A non-storm deck scatters part of
// it back as diffuse light while the sun is up; a storm or a night gets none.
inline float overcastFill(float amount, float storm, float rain, float sunHeight) {
    if (!std::isfinite(rain)) rain = 0.f;
    if (!std::isfinite(sunHeight)) return 0.f;
    return (amount - ambientStorm(amount, storm)) * (.30f - .10f * std::clamp(rain, 0.f, 1.f)) *
           smooth(sunHeight / .35f);
}

// The photographed source is often the brightest cloud, down to 8 degrees at
// noon. On land that leaves whole towns in shade, so keep its bearing but never
// light from below the clock's own sun. An absent source stays absent.
inline void raiseLandSun(float &x, float &y, float &z, float clockHeight) {
    const float flat = std::sqrt(x * x + z * z), length = std::sqrt(flat * flat + y * y);
    if (!(y > 0.f) || !(flat > 1.e-4f) || !std::isfinite(clockHeight)) return;
    const float height = std::min(clockHeight, 1.3f);
    if (height <= std::atan2(y, flat)) return;
    const float scale = length * std::cos(height) / flat;
    x *= scale; z *= scale; y = length * std::sin(height);
}
}
