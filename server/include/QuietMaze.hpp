#pragma once
#include <ChunkMath.hpp>
#include <algorithm>
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <numeric>

// Which rooms of an endless building are connected.
//
// The rooms lie on a grid. 8x8 of them form a region. Inside a region, passages are opened in a random
// order until every room can be reached (Kruskal's algorithm for a spanning tree); each region has at
// least one passage to each of its four neighbours. So everything is connected, and the way never leads far
// around. More passages are opened at random, because a perfect maze feels like a puzzle, not like a
// building.
//
// A region is worked out from the seed and its position alone, like everything else in the world.
class QuietMaze {
    public:

        static constexpr int REGION = 8; // rooms along each side
        enum class Passage : uint8_t { CLOSED, DOOR, OPEN };

        // How many of the needless walls are opened, and how many passages have no wall at all, 0 to 1
        QuietMaze(uint32_t seed, float extra, float open) : seed(seed), extra(extra), open(open) {}

        // Passages to the room before this one along x (west) and along z (north)
        struct Region { std::array<Passage, REGION * REGION> west, north; };

        Region plan(glm::ivec2 region) const {
            Region result;
            struct Wall { uint32_t order; int room, other; bool isWest; };
            std::array<Wall, 2 * REGION * (REGION - 1)> walls;
            size_t count = 0;
            const glm::ivec2 corner = region * REGION;
            for (int z = 0; z < REGION; z++) for (int x = 0; x < REGION; x++) {
                const int room = z * REGION + x;
                if (x > 0) walls[count++] = {hash(corner + glm::ivec2(x, z), 1), room, room - 1, true};
                if (z > 0) walls[count++] = {hash(corner + glm::ivec2(x, z), 2), room, room - REGION, false};
            }
            std::sort(walls.begin(), walls.end(), [](const Wall& a, const Wall& b) { return a.order != b.order ? a.order < b.order : a.room < b.room; });

            std::array<int, REGION * REGION> group;
            std::iota(group.begin(), group.end(), 0);
            const auto find = [&](int room) { while (group[room] != room) room = group[room] = group[group[room]]; return room; };
            for (const Wall& wall : walls) {
                const int a = find(wall.room), b = find(wall.other);
                const glm::ivec2 place = corner + glm::ivec2(wall.room % REGION, wall.room / REGION);
                const bool isNeeded = a != b;
                group[a] = b;
                (wall.isWest ? result.west : result.north)[wall.room] = isNeeded || fraction(place, wall.isWest ? 3 : 4) < extra ? kindOf(place, wall.isWest) : Passage::CLOSED;
            }
            // To the regions in the west and in the north. Those in the east and south do the same towards us.
            const int westGap = static_cast<int>(hash(region, 5) % REGION), northGap = static_cast<int>(hash(region, 6) % REGION);
            for (int i = 0; i < REGION; i++) {
                const glm::ivec2 west = corner + glm::ivec2(0, i), north = corner + glm::ivec2(i, 0);
                result.west[i * REGION] = i == westGap || fraction(west, 3) < extra * 0.5f ? kindOf(west, true) : Passage::CLOSED;
                result.north[i] = i == northGap || fraction(north, 4) < extra * 0.5f ? kindOf(north, false) : Passage::CLOSED;
            }
            return result;
        }

        static glm::ivec2 regionOf(glm::ivec2 room) { return {ChunkMath::floorDiv(room.x, REGION), ChunkMath::floorDiv(room.y, REGION)}; }
        static int indexOf(glm::ivec2 room) { return (room.y & (REGION - 1)) * REGION + (room.x & (REGION - 1)); }

        // Random numbers that belong to a place. Each kind is independent of the others.
        uint32_t hash(glm::ivec2 place, uint32_t kind) const {
            uint32_t h = seed + kind * 0x9E3779B9u;
            for (uint32_t value : {static_cast<uint32_t>(place.x), static_cast<uint32_t>(place.y)}) {
                h ^= value * 0x85EBCA6Bu;
                h = (h << 13 | h >> 19) * 0xC2B2AE35u + 0x27D4EB2Fu;
            }
            h ^= h >> 16; h *= 0x7FEB352Du;
            h ^= h >> 15; h *= 0x846CA68Bu;
            return h ^ h >> 16;
        }
        float fraction(glm::ivec2 place, uint32_t kind) const { return static_cast<float>(hash(place, kind) >> 8) / 16777216.0f; }

    private:

        Passage kindOf(glm::ivec2 place, bool isWest) const { return fraction(place, isWest ? 7 : 8) < open ? Passage::OPEN : Passage::DOOR; }

        uint32_t seed;
        float extra, open;
};
