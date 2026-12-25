#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

// How hard it rains, 0 to 1. Depends only on the seed and the time, so nothing has to be saved: a world
// that is loaded again goes on with the weather it had. The server decides, the clients are told.
namespace Weather {

    constexpr double CHANGE_TICKS = 4.0 * 60 * 60; // the weather can change every four minutes

    inline float randomAt(int seed, int64_t step) {
        uint64_t value = static_cast<uint64_t>(step) * 0x9E3779B97F4A7C15ull ^ static_cast<uint64_t>(static_cast<uint32_t>(seed)) * 0xD6E8FEB86659FD93ull;
        value = (value ^ value >> 32) * 0xD6E8FEB86659FD93ull;
        value = (value ^ value >> 32) * 0xD6E8FEB86659FD93ull;
        return static_cast<float>(value >> 40) / static_cast<float>(1 << 24);
    }

    inline float rain(int seed, double time) {
        const double steps = time / CHANGE_TICKS;
        const auto step = static_cast<int64_t>(std::floor(steps));
        float between = static_cast<float>(steps - std::floor(steps));
        between = between * between * (3.0f - 2.0f * between);
        const float value = randomAt(seed, step) * (1.0f - between) + randomAt(seed, step + 1) * between;
        return std::clamp((value - 0.62f) * 6.0f, 0.0f, 1.0f); // dry for most of the time
    }

}
