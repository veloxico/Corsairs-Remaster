// Guard: DayStorm darkness belongs to thunder. Closed cloud or rain without a
// storm must keep a readable daytime ambient.
// Run: c++ -std=c++20 -O2 -Iexperiments/native-metal \
//        experiments/native-metal/weather_overcast_light_probe.cpp -o /tmp/weather_overcast_probe && /tmp/weather_overcast_probe
#include "authored_weather.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>

int main()
{
    using namespace storm_weather::authored;
    // Shipped 11:00 ambient/sun are 95/221, the matching DayStorm ambient is 25.
    const auto ambient = [](float coverage, float storm, float rain, float height = .7f) {
        const float a = amount(coverage, density(coverage)), s = ambientStorm(a, storm);
        const float clear = 95.f * overcastAmbient(a, storm, rain);
        return clear + (25.f - clear) * s + 221.f * overcastFill(a, storm, rain, height);
    };
    // Clear sky is untouched; the reported Porto Bello rain (.926/.629/0) stays day.
    assert(ambient(.30f, 0.f, 0.f) == 95.f);
    assert(ambient(.926f, 0.f, .629f) > 120.f && ambient(.926f, 0.f, .629f) < 145.f);
    assert(ambient(1.f, 0.f, 1.f) > 110.f);
    // Overcast never outshines the same hour in direct sun, nor brightens a night.
    assert(ambient(1.f, 0.f, 0.f) < 95.f + .5f * 221.f);
    assert(ambient(1.f, 0.f, 0.f, -.1f) < 95.f && ambient(1.f, 0.f, 0.f, 0.f) < 95.f);
    // A full storm keeps the authored darkness, with or without rain.
    assert(std::abs(ambient(1.f, 1.f, 1.f) - 25.f) < .01f);
    assert(std::abs(ambient(1.f, .60f, 0.f) - 25.f) < .01f);
    // Building up to it is monotonic and has no visible step.
    for (float rain : {0.f, .5f, 1.f}) {
        float last = ambient(.95f, 0.f, rain);
        for (int i = 1; i <= 200; ++i) {
            const float now = ambient(.95f, i / 200.f, rain);
            assert(now <= last + .001f && last - now < 2.f);
            last = now;
        }
    }
    // Noon photograph at 8 degrees: the land light rises to the clock's sun and
    // keeps its bearing and length; a higher photograph or no source is untouched.
    float x = 3.f, y = 5.f * std::tan(8.f / 57.29578f), z = 4.f;
    const float length = std::sqrt(x * x + y * y + z * z);
    raiseLandSun(x, y, z, .7f);
    assert(std::abs(std::asin(y / length) - .7f) < .001f && std::abs(x / z - .75f) < .001f);
    assert(std::abs(std::sqrt(x * x + y * y + z * z) - length) < .001f);
    const float ry = y; raiseLandSun(x, y, z, .2f); assert(y == ry);
    x = z = 0.f; y = -5000.f; raiseLandSun(x, y, z, .7f); assert(x == 0.f && y == -5000.f && z == 0.f);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    assert(std::isfinite(ambient(.9f, nan, nan)) && std::isfinite(ambient(nan, 1.f, 1.f)) &&
           std::isfinite(ambient(.9f, 0.f, 0.f, nan)));
    std::puts("PASS overcast keeps daylight, storms keep the authored darkness");
}
