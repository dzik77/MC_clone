#pragma once
#include <WorldConfig.hpp>
#include <glm/glm.hpp>
#include <algorithm>
#include <vector>

// Conversions between block positions and column positions, shared by client and server.
// Column positions are written as ivec2(x, z).
namespace ChunkMath {

    // Rounds towards minus infinity, so block -1 belongs to column -1 and not to column 0.
    inline int floorDiv(int value, int divisor) {
        return value >= 0 ? value / divisor : -((-value + divisor - 1) / divisor);
    }

    inline glm::ivec2 columnOf(const glm::ivec3& block) {
        return {floorDiv(block.x, WorldConfig::CHUNK_SIZE), floorDiv(block.z, WorldConfig::CHUNK_SIZE)};
    }
    inline glm::ivec2 columnOf(const glm::vec3& position) {
        return columnOf(glm::ivec3(glm::floor(position)));
    }

    // Position inside its column: x and z in 0..15, y unchanged.
    inline glm::ivec3 localPosition(const glm::ivec3& block) {
        const glm::ivec2 column = columnOf(block);
        return {block.x - column.x * WorldConfig::CHUNK_SIZE, block.y, block.z - column.y * WorldConfig::CHUNK_SIZE};
    }

    inline bool isInsideHeight(int y) { return y >= 0 && y < WorldConfig::MAX_HEIGHT; }

    // Offsets of all columns within the radius, nearest first. Client and server must agree on this
    // set: the server decides from it what to send, the client what to expect.
    inline std::vector<glm::ivec2> columnsInRadius(int radius) {
        std::vector<glm::ivec2> offsets;
        for (int x = -radius; x <= radius; x++) {
            for (int z = -radius; z <= radius; z++) {
                if (x * x + z * z <= radius * radius) offsets.push_back({x, z});
            }
        }
        std::stable_sort(offsets.begin(), offsets.end(), [](const glm::ivec2& a, const glm::ivec2& b) {
            return a.x * a.x + a.y * a.y < b.x * b.x + b.y * b.y;
        });
        return offsets;
    }

}
