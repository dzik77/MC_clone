#pragma once
#include <Biome.hpp>
#include <Block.hpp>
#include <glm/glm.hpp>
#include <vector>

// Where the houses, fields and paths of one village are. This is only the plan: TerrainGenerator::findVillage
// makes it from the seed, and every column that is touched makes the same one and draws its own part.
struct Village {

    enum class Kind : uint8_t { WELL, HOUSE, FIELD, TOWER };
    struct Building {
        Kind kind;
        glm::ivec2 low, high;   // x and z of the corners, both inside
        int floor;              // height of the floor, level with the ground in front of the door
        glm::ivec2 way;         // from the door to the outside
        glm::ivec2 door;
        uint32_t random;
        bool contains(int x, int z, int margin = 0) const { return x >= low.x - margin && x <= high.x + margin && z >= low.y - margin && z <= high.y + margin; }
    };
    struct Path { glm::ivec2 low, high; };

    // The first is always the well in the middle.
    static constexpr int RADIUS = 46;
    glm::ivec2 middle{0};
    Biome biome = Biome::PLAINS;
    std::vector<Building> buildings;
    std::vector<Path> paths;

    // No tree may grow here.
    bool isUsed(int x, int z, int margin) const {
        for (const Building& building : buildings) if (building.contains(x, z, margin)) return true;
        for (const Path& path : paths) if (x >= path.low.x - 1 && x <= path.high.x + 1 && z >= path.low.y - 1 && z <= path.high.y + 1) return true;
        return false;
    }
};
