#pragma once
#include <cstdint>

// The keys held during one frame, one bit each. Moves are stored and replayed in this form when the
// server corrects the client, and test scripts use it to press keys.
namespace PlayerInput {
    constexpr uint8_t FORWARD = 1 << 0;
    constexpr uint8_t BACK    = 1 << 1;
    constexpr uint8_t LEFT    = 1 << 2;
    constexpr uint8_t RIGHT   = 1 << 3;
    constexpr uint8_t JUMP    = 1 << 4; // the free camera goes up
    constexpr uint8_t DOWN    = 1 << 5; // free camera only
    constexpr uint8_t PLACE   = 1 << 6;
    constexpr uint8_t BREAK   = 1 << 7;
}
