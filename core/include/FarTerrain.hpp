#pragma once
#include <Biome.hpp>
#include <Block.hpp>
#include <ChunkMath.hpp>
#include <array>
#include <cstring>
#include <memory>
#include <vector>

// The land beyond the loaded columns, seen from far away. It is made of tiles of 32x32 cells. A cell is
// a pillar with a height and a block on top, 2, 4 or 8 blocks wide depending on the level.
// Blocks that players changed do not show here, only the land as it was generated.
namespace FarTerrain {

    constexpr int LEVELS = 3;
    constexpr int CELLS = 32;
    constexpr int PADDED = CELLS + 2; // a tile also knows the cells around it, for the walls at its edge
    constexpr int stepOf(int level) { return 2 << level; }               // blocks along a cell
    constexpr int sizeOf(int level) { return CELLS * stepOf(level); }    // blocks along a tile: 64, 128, 256
    constexpr int CLIMATE_LEVEL = LEVELS - 1; // these tiles cover everything, so they carry the climate

    constexpr float RADIUS = 96.0f * WorldConfig::CHUNK_SIZE; // how far one can see, in blocks
    // A tile nearer than this is replaced by four finer ones.
    constexpr float SPLIT_DISTANCE[LEVELS] = {0.0f, 46.0f * WorldConfig::CHUNK_SIZE, 70.0f * WorldConfig::CHUNK_SIZE};
    // The server answers a little further out, because it knows the player's place later.
    constexpr float REQUEST_RADIUS = RADIUS + 512.0f;

    struct Id {
        int level = 0;
        glm::ivec2 position{0}; // counted in tiles of this level
        bool operator==(const Id&) const = default;
        glm::ivec2 origin() const { return position * sizeOf(level); }
        // From the nearest point of the tile
        float distanceTo(glm::vec2 place) const {
            const glm::vec2 low(origin()), high = low + static_cast<float>(sizeOf(level));
            return glm::length(glm::max(glm::max(low - place, place - high), glm::vec2(0.0f)));
        }
    };
    struct IdHash {
        size_t operator()(const Id& id) const {
            return static_cast<size_t>(id.level) + static_cast<size_t>(static_cast<uint32_t>(id.position.x)) * 0x9E3779B1u + (static_cast<size_t>(static_cast<uint32_t>(id.position.y)) * 0x85EBCA77u << 7);
        }
    };

    struct Cell {
        uint16_t height = 0; // of the topmost block
        Block block = Block::AIR;
    };
    struct Tile {
        Id id;
        std::array<Cell, PADDED * PADDED> cells; // row by row along x, beginning one cell outside
        const Cell& at(int x, int z) const { return cells[(z + 1) * PADDED + x + 1]; }
        // One for each cell, only in tiles of the climate level
        struct Climate { uint8_t temperature, humidity; Biome biome; };
        std::vector<Climate> climate;
    };

    // The message: header, heights, blocks, climate
    std::vector<uint8_t> encode(const Tile& tile);
    std::shared_ptr<Tile> decode(const uint8_t* data, size_t length); // null when damaged

}
