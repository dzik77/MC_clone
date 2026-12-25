#include <WaterFlow.hpp>
#include <ChunkMath.hpp>
#include <algorithm>

namespace {
    constexpr int WAY_DOWN = 4; // how far water notices that it could fall
    constexpr glm::ivec3 UP(0, 1, 0);
    constexpr glm::ivec3 SIDES[4] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};

    // Where water can go. It takes flowers and torches with it, but reeds like to stand in it.
    bool letsWaterIn(Block block) { return isWater(block) || (infoOf(block).shape == BlockShape::CROSS && block != Block::REEDS) || block == Block::AIR; }
}

void WaterFlow::touch(glm::ivec3 position, Block before, Block after) {
    if (letsWaterIn(before) != letsWaterIn(after) || before == Block::WATER || after == Block::WATER) {
        // A new hole or wall. Water a few blocks away may now want to go somewhere else.
        constexpr int REACH = WAY_DOWN + 1;
        for (int x = -REACH; x <= REACH; x++) for (int z = std::abs(x) - REACH; z <= REACH - std::abs(x); z++) for (int y = 0; y <= 1; y++) waiting.insert(position + glm::ivec3(x, y, z));
    }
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

uint8_t WaterFlow::waysOf(const World& world, glm::ivec3 position) {
    if (const auto known = ways.find(position); known != ways.end()) return known->second;
    // Still water is full, nothing flows into it. So the answer only changes with walls and still water, not with
    // the flow itself, and the flow always comes to rest.
    const auto isFree = [&](glm::ivec3 place) { const Block block = blockAt(world, place); return letsWaterIn(block) && block != Block::WATER; };
    uint8_t open = 0, nearest = 0;
    int shortest = WAY_DOWN + 1;
    for (int side = 0; side < 4; side++) {
        if (!isFree(position + SIDES[side])) continue;
        open |= static_cast<uint8_t>(1 << side);
        // Step by step outwards from this side
        std::vector<glm::ivec3> places{position + SIDES[side]};
        size_t next = 0;
        for (int distance = 1; distance <= shortest && distance <= WAY_DOWN; distance++) {
            const size_t end = places.size();
            bool isDown = false;
            for (; next < end && !isDown; next++) {
                const glm::ivec3 place = places[next];
                isDown = letsWaterIn(blockAt(world, place - UP));
                for (const glm::ivec3& step : SIDES) {
                    const glm::ivec3 further = place + step;
                    if (further != position && std::find(places.begin(), places.end(), further) == places.end() && isFree(further)) places.push_back(further);
                }
            }
            if (!isDown) continue;
            if (distance < shortest) nearest = 0;
            shortest = distance;
            nearest |= static_cast<uint8_t>(1 << side);
            break;
        }
    }
    return ways[position] = nearest != 0 ? nearest : open;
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
    for (int i = 0; i < 4; i++) {
        const glm::ivec3 side = SIDES[i];
        const Block next = blockAt(world, position + side);
        if (!isWater(next)) continue;
        sources += next == Block::WATER;
        // Water falls first. It only spreads where it has a floor. Water that flows over still water joins it.
        const Block floor = blockAt(world, position + side - UP);
        if (letsWaterIn(floor) && !(next == Block::WATER && floor == Block::WATER)) continue;
        if (!(waysOf(world, position + side) >> (i ^ 1) & 1)) continue; // it goes another way. i ^ 1 is the opposite side.
        level = std::max(level, waterLevel(next) - 1);
    }
    // A gap between two still places becomes still as well. So a hole in the sea fills up, and a well never runs dry.
    if (sources >= 2 && (!letsWaterIn(below) || below == Block::WATER)) return Block::WATER;
    if (level > 0) return flowingWater(level);
    return isWater(now) ? Block::AIR : now;

}

std::vector<WaterFlow::Change> WaterFlow::step(const World& world) {
    std::vector<Change> changes;
    ways.clear();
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
