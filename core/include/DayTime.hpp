#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

// A day lasts 20 minutes. Time 0 is sunrise.
namespace DayTime {
    constexpr uint32_t DAY_LENGTH = 20 * 60 * 60; // ticks

    // 0 to 1: 0 sunrise, 0.25 noon, 0.5 sunset, 0.75 midnight
    inline float partOfDay(double time) { return static_cast<float>(std::fmod(time, DAY_LENGTH) / DAY_LENGTH); }
    // Height of the sun, -1 to 1
    inline float sunHeight(double time) { return std::sin(partOfDay(time) * 6.2831853f); }
    // How bright the sky is, from a dark night (0) to full day (1), with a slow change at dawn and dusk
    inline float daylight(double time) { return std::clamp(sunHeight(time) * 2.5f + 0.5f, 0.0f, 1.0f); }
    inline bool isNight(double time) { return daylight(time) < 0.2f; }
}
