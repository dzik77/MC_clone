#pragma once
#include <algorithm>

// Turns frames of any length into ticks of a fixed length, so that the game behaves the same at 30
// and at 300 frames per second.
class FixedTimestep {
    public:

        static constexpr float TICK_SECONDS = 1.0f / 60.0f;

        // Returns how many ticks are due after a frame that took this long.
        int advance(double frameSeconds) {
            // After a long pause the game carries on from where it was instead of catching up.
            accumulated += std::min(frameSeconds, MAX_TICKS_PER_FRAME * static_cast<double>(TICK_SECONDS));
            const int ticks = static_cast<int>(accumulated / TICK_SECONDS);
            accumulated -= ticks * static_cast<double>(TICK_SECONDS);
            return ticks;
        }

        // How far the time is between the last tick (0) and the next one (1).
        float getProgress() const { return static_cast<float>(accumulated / TICK_SECONDS); }

    private:

        static constexpr int MAX_TICKS_PER_FRAME = 6;
        double accumulated = 0.0;
};
