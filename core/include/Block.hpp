#pragma once
#include <cstdint>
#include <Direction.hpp>

// Ids below the threshold are solid: they stop players and hide the faces behind them.
// Ids from the threshold on can be seen and walked through, and are drawn in a second pass.
constexpr uint8_t TRANSPARENCY_THRESHOLD = 255;
enum class Block: uint8_t {
    AIR = 0,
    DIRT = 1,
    GRASS = 2,
    STONE = 3,
    LOG = 4,
    LEAVES = 5,
    WATER = 255
};

// False for numbers that are no block, for example in a packet from a broken or dishonest client.
inline bool isKnownBlock(Block block){
    return static_cast<uint8_t>(block) <= static_cast<uint8_t>(Block::LEAVES) || block == Block::WATER;
}
inline bool isSolid(Block block){
    return block != Block::AIR && (uint8_t)block < TRANSPARENCY_THRESHOLD;
}
inline bool isTransparent(Block block){
    return (uint8_t)block >= TRANSPARENCY_THRESHOLD;
}

// Position of the texture in Game::texturePaths, counted from 1. 0 means no texture.
inline int getTextureID(Block block, Direction direction){
    switch (block) {
        case Block::AIR:
            return 0;
        case Block::DIRT:
            return 1;
        case Block::GRASS:
            if (direction == Direction::UP) 
                return 3;
            else if (direction == Direction::DOWN)
                return 1;
            else
                return 2;
        case Block::STONE:
            return 4;
        case Block::WATER:
            return 5;
        case Block::LOG:
            if (direction == Direction::UP || direction == Direction::DOWN)
                return 6;
            else
                return 7;
        case Block::LEAVES:
            return 8;
    }
    return 0;
}