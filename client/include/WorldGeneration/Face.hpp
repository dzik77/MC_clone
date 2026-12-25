#pragma once
#include <Block.hpp>
#include <Direction.hpp>
#include <cstdint>

// One visible side of a block, exactly as the GPU reads it. vertexWorld.glsl unpacks it and builds
// the four corners, so any change here has to be made there too.
struct Face {
    // Bits: x 4, y 4, z 4 (block inside its section), direction 3, one unused, ambient occlusion
    // 4 x 2 (one per corner), texture 8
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

constexpr uint32_t FULL_SKY_LIGHT = 0xF0F0F0F0;
