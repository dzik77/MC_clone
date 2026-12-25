#pragma once
#include <glm/glm.hpp>
#include <Block.hpp>

// What physics and ray casts need to know about a world. The client's and the server's World both
// implement it, so the same physics code runs on both sides. Blocks that are not loaded count as air.
class IWorldAccessor {
    public:
        virtual ~IWorldAccessor() = default;

        virtual Block getBlockAt(const glm::ivec3& position) const = 0;
        virtual void updateBlock(glm::ivec3 position, Block block) = 0;
};