#include <Water.hpp>
#include <cmath>

bool isInLiquid(const IWorldAccessor& world, glm::vec3 point) {
    const glm::ivec3 place = glm::floor(point);
    const Block block = world.getBlockAt(place);
    if (!isLiquid(block)) return false;
    if (block == Block::LAVA || block == Block::WATER || isWater(world.getBlockAt(place + glm::ivec3(0, 1, 0)))) return true;
    return point.y - std::floor(point.y) < static_cast<float>(waterLevel(block)) / STILL_WATER;
}

glm::vec2 flowDirection(const IWorldAccessor& world, glm::ivec3 position) {
    const Block block = world.getBlockAt(position);
    if (!isWater(block) || block == Block::WATER) return glm::vec2(0.0f);
    glm::vec2 direction(0.0f);
    for (const glm::ivec2 side : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)}) {
        const glm::ivec3 next = position + glm::ivec3(side.x, 0, side.y);
        const Block other = world.getBlockAt(next);
        if (isWater(other)) direction += glm::vec2(side) * static_cast<float>(waterLevel(block) - waterLevel(other));
        else if (!isSolid(other) && isWater(world.getBlockAt(next - glm::ivec3(0, 1, 0)))) direction += glm::vec2(side) * 2.0f; // over an edge
    }
    const float length = glm::length(direction);
    return length > 0.0f ? direction / length : direction;
}
