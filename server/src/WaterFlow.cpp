#include <WaterFlow.hpp>
#include <ChunkMath.hpp>
#include <algorithm>

namespace {
    constexpr glm::ivec3 UP(0, 1, 0);
    constexpr glm::ivec3 SIDES[4] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};

    // Where water can go. It takes flowers and torches with it, but reeds like to stand in it.
    bool letsWaterIn(Block block) { return isWater(block) || (infoOf(block).shape == BlockShape::CROSS && block != Block::REEDS) || block == Block::AIR; }
}

void WaterFlow::touch(glm::ivec3 position) {
    waiting.insert(position);
    waiting.insert(position + UP);
    waiting.insert(position - UP);
    for (const glm::ivec3& side : SIDES) waiting.insert(position + side);
}

// Land that is not there yet is a wall.
Block WaterFlow::blockAt(const World& world, glm::ivec3 position) {
    if (!ChunkMath::isInsideHeight(position.y) || !world.isGenerated(ChunkMath::columnOf(position))) return Block::BEDROCK;
    return world.getBlockAt(position);
}

Block WaterFlow::decide(const World& world, glm::ivec3 position, Block now) {

    const Block above = blockAt(world, position + UP), below = blockAt(world, position - UP);
    if (now == Block::LAVA) {
        // Hardens where water touches it
        bool isTouched = isWater(above);
        for (const glm::ivec3& side : SIDES) isTouched = isTouched || isWater(blockAt(world, position + side));
        return isTouched ? Block::SLATE : now;
    }
    if (now == Block::WATER || !letsWaterIn(now)) return now;

    int level = isWater(above) ? STILL_WATER - 1 : 0, sources = 0;
    for (const glm::ivec3& side : SIDES) {
        const Block next = blockAt(world, position + side);
        if (!isWater(next)) continue;
        sources += next == Block::WATER;
        // Water falls first. It only spreads where it has a floor. Water that flows over still water joins it.
        const Block floor = blockAt(world, position + side - UP);
        if (letsWaterIn(floor) && !(next == Block::WATER && floor == Block::WATER)) continue;
        level = std::max(level, waterLevel(next) - 1);
    }
    // A gap between two still places becomes still as well. So a hole in the sea fills up, and a well never runs dry.
    if (sources >= 2 && (!letsWaterIn(below) || below == Block::WATER)) return Block::WATER;
    if (level > 0) return flowingWater(level);
    return isWater(now) ? Block::AIR : now;

}

std::vector<WaterFlow::Change> WaterFlow::step(const World& world) {
    std::vector<Change> changes;
    if (waiting.empty()) return changes;
    std::vector<glm::ivec3> places(waiting.begin(), waiting.begin() + static_cast<std::ptrdiff_t>(std::min(waiting.size(), MOST_PER_STEP)));
    if (places.size() == waiting.size()) waiting.clear();
    else for (const glm::ivec3& place : places) waiting.erase(place);
    for (const glm::ivec3& place : places) {
        if (!ChunkMath::isInsideHeight(place.y) || !world.isGenerated(ChunkMath::columnOf(place))) continue;
        const Block now = world.getBlockAt(place), next = decide(world, place, now);
        if (next != now) changes.push_back({place, next});
    }
    return changes;
}
