#pragma once
#include <chrono>

// Seconds since the program started, never running backwards. One clock for everything that is animated.
inline double secondsSinceStart() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}
