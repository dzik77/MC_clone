#pragma once
#include <World.hpp>
#include <ankerl/unordered_dense.h>
#include <vector>

// Lets water flow in one dimension. The seas and rivers of a new world stand still and cost nothing. Only when a
// block changes, the places around it are looked at in the next step. If the water there changes, its own
// neighbours follow one step later, and so on until everything has come to rest.
class WaterFlow {
    public:

        struct Change { glm::ivec3 position; Block block; };

        // A block has changed. Every change that step returns has to come back here too.
        void touch(glm::ivec3 position, Block before, Block after);
        // What has to change now. All places are judged by the same state of the world, so the order does not matter.
        std::vector<Change> step(const World& world);
        bool isResting() const { return waiting.empty(); }

    private:

        static constexpr size_t MOST_PER_STEP = 3000; // the others have to wait
        static Block blockAt(const World& world, glm::ivec3 position);
        // Which of its four sides the water at this place flows to, one bit each: to the nearest way down, or to all
        // sides on level ground. Without this a single bucket would flood a whole mountainside, wider with every step.
        uint8_t waysOf(const World& world, glm::ivec3 position);
        Block decide(const World& world, glm::ivec3 position, Block now);

        struct Hash {
            size_t operator()(const glm::ivec3& place) const {
                return static_cast<size_t>(static_cast<uint32_t>(place.x)) * 73856093u ^ static_cast<size_t>(static_cast<uint32_t>(place.y)) * 19349663u ^ static_cast<size_t>(static_cast<uint32_t>(place.z)) * 83492791u;
            }
        };
        ankerl::unordered_dense::set<glm::ivec3, Hash> waiting;
        ankerl::unordered_dense::map<glm::ivec3, uint8_t, Hash> ways; // worked out in this step
};
