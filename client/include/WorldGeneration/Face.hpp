#pragma once
#include <Block.hpp>
#include <Direction.hpp>
#include <cstdint>

// One visible side of a block, exactly as the GPU reads it. vertexWorld.glsl unpacks it and builds
// the four corners, so any change here has to be made there too.
struct Face {
    // Bits: x 4, y 4, z 4 (block inside its section), direction 3 (6 and 7 are the two diagonals of a
    // plant), seen from behind 1, ambient occlusion 4 x 2 (one per corner), texture 8
    uint32_t shape;
    // One byte per corner: sky light in the upper four bits, light of lamps in the lower four.
    uint32_t light;
};
static_assert(sizeof(Face) == 8);

inline Face packFace(int x, int y, int z, Direction direction, uint32_t ambientOcclusion, uint32_t texture, uint32_t light) {
    return {static_cast<uint32_t>(x) | static_cast<uint32_t>(y) << 4 | static_cast<uint32_t>(z) << 8
                | static_cast<uint32_t>(direction) << 12 | ambientOcclusion << 16 | texture << 24,
            light};
}

constexpr int FIRST_CROSS_DIRECTION = 6;
constexpr uint32_t FACE_FROM_BEHIND = 1u << 15; // the corners go round the other way
// Water throws no shadow and is never seen from behind, so it uses these bits for its shape: how many quarters of a
// block its surface lies lower at each corner, and whether it reaches the top because there is more water above.
constexpr uint32_t FULL_WATER = 1u << 15;
// Plants throw no shadow either. If these bits are not zero, the picture is not diagonal but lies flat at the side with this
// number minus one, for doors.
constexpr uint32_t panelAt(Direction side) { return static_cast<uint32_t>(side) + 1; }
constexpr int FACE_DIRECTIONS = 8;

constexpr uint32_t FULL_SKY_LIGHT = 0xF0F0F0F0;
