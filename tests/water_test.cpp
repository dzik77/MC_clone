// Where water flows, on a stone stage high above the land.
#include "check.hpp"
#include <ChunkMath.hpp>
#include <Water.hpp>
#include <WaterFlow.hpp>
#include <WorldSave.hpp>
#include <chrono>
#include <cstdlib>
#include <thread>

namespace {

    constexpr int FLOOR = 400;

    struct Stage {
        WorldSave save{"", 67};
        World world{save, Dimension::NORMAL};
        WaterFlow flow;

        Stage() {
            for (int x = -2; x <= 1; x++) for (int z = -2; z <= 1; z++) world.subscribe({x, z}, 1);
            const auto isReady = [&] {
                for (int x = -2; x <= 1; x++) for (int z = -2; z <= 1; z++) if (!world.isGenerated({x, z})) return false;
                return true;
            };
            while (!isReady()) {
                world.deliverFinished([](PlayerId, ENetPacket*) {});
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            fill({-20, FLOOR - 1, -20}, {20, FLOOR - 1, 20}, Block::STONE);
        }
        void fill(glm::ivec3 low, glm::ivec3 high, Block block) {
            for (int x = low.x; x <= high.x; x++) for (int y = low.y; y <= high.y; y++) for (int z = low.z; z <= high.z; z++) world.updateBlock({x, y, z}, block);
        }
        void set(glm::ivec3 position, Block block) {
            const Block before = world.getBlockAt(position);
            world.updateBlock(position, block);
            flow.touch(position, before, block);
        }
        // Until nothing moves any more. Returns the number of steps.
        int settle() {
            int steps = 0;
            while (!flow.isResting() && steps < 500) {
                for (const auto& [position, block] : flow.step(world)) set(position, block);
                steps++;
            }
            CHECK(flow.isResting());
            return steps;
        }
        int count(int y) const {
            int wet = 0;
            for (int x = -31; x <= 31; x++) for (int z = -31; z <= 31; z++) wet += isWater(world.getBlockAt({x, y, z}));
            return wet;
        }
    };

}

int main() {

    Stage stage;
    const auto at = [&](int x, int y, int z) { return stage.world.getBlockAt({x, FLOOR + y, z}); };

    // On a flat floor: one level less with every step, a diamond of 7 blocks in each direction
    stage.set({0, FLOOR, 0}, Block::WATER);
    int steps = stage.settle();
    CHECK(steps >= 7 && steps < 12);
    for (int x = -9; x <= 9; x++) for (int z = -9; z <= 9; z++) CHECK(waterLevel(at(x, 0, z)) == std::max(0, 8 - std::abs(x) - std::abs(z)));
    CHECK(flowDirection(stage.world, {3, FLOOR, 0}) == glm::vec2(1.0f, 0.0f) && flowDirection(stage.world, {0, FLOOR, 0}) == glm::vec2(0.0f));
    CHECK(isInLiquid(stage.world, {0.5f, FLOOR + 0.9f, 0.5f}) && !isInLiquid(stage.world, {6.5f, FLOOR + 0.4f, 0.5f}) && isInLiquid(stage.world, {6.5f, FLOOR + 0.1f, 0.5f}));

    // Without its source all of it runs dry.
    stage.set({0, FLOOR, 0}, Block::AIR);
    steps = stage.settle();
    CHECK(steps < 30 && stage.count(FLOOR) == 0);

    // From a tower: a column of falling water that spreads only at the bottom
    stage.fill({5, FLOOR, 5}, {5, FLOOR + 7, 5}, Block::STONE);
    stage.set({5, FLOOR + 8, 5}, Block::WATER);
    stage.settle();
    CHECK(stage.count(FLOOR + 8) == 5);
    for (int y = 1; y <= 7; y++) CHECK(stage.count(FLOOR + y) == 4 && at(6, y, 5) == Block::FLOWING_7);
    CHECK(stage.count(FLOOR) > 100);
    stage.set({5, FLOOR + 8, 5}, Block::AIR);
    stage.settle();
    CHECK(stage.count(FLOOR + 5) == 0 && stage.count(FLOOR) == 0);
    stage.fill({5, FLOOR, 5}, {5, FLOOR + 7, 5}, Block::AIR);

    // Over the edge of the stage and past the land that is not there
    stage.set({20, FLOOR, 0}, Block::WATER);
    stage.settle();
    CHECK(at(21, 0, 0) == Block::FLOWING_7 && at(21, -30, 0) == Block::FLOWING_7 && at(22, 0, 0) == Block::AIR);
    stage.set({20, FLOOR, 0}, Block::AIR);
    stage.settle();
    CHECK(stage.count(FLOOR - 30) == 0);

    // A pond: a hole in it fills up again, and water poured on top of it does not lie on it like a sheet.
    stage.fill({-12, FLOOR, -12}, {-4, FLOOR + 2, -4}, Block::STONE);
    stage.fill({-11, FLOOR, -11}, {-5, FLOOR + 1, -5}, Block::WATER);
    stage.fill({-11, FLOOR + 2, -11}, {-5, FLOOR + 2, -5}, Block::AIR);
    stage.set({-8, FLOOR + 1, -8}, Block::AIR);
    stage.settle();
    CHECK(at(-8, 1, -8) == Block::WATER);
    stage.set({-8, FLOOR + 4, -8}, Block::WATER);
    stage.settle();
    CHECK(stage.count(FLOOR + 3) == 1 && stage.count(FLOOR + 2) == 1);
    stage.set({-8, FLOOR + 4, -8}, Block::AIR);
    stage.settle();
    CHECK(stage.count(FLOOR + 2) == 0 && stage.count(FLOOR + 1) == 49);
    // Somebody opens the wall.
    stage.set({-4, FLOOR, -8}, Block::AIR);
    stage.settle();
    CHECK(at(-4, 0, -8) == Block::FLOWING_7 && at(-3, 0, -8) == Block::FLOWING_6 && stage.count(FLOOR + 1) == 49);
    stage.set({-4, FLOOR, -8}, Block::STONE);
    stage.settle();
    CHECK(stage.count(FLOOR) == 49);

    // It takes torches along, goes round walls, leaves reeds alone, and lava hardens.
    stage.set({10, FLOOR, -10}, Block::TORCH);
    stage.set({10, FLOOR, -9}, Block::REEDS);
    stage.set({11, FLOOR, -11}, Block::STONE);
    stage.set({8, FLOOR, -11}, Block::LAVA);
    stage.set({10, FLOOR, -11}, Block::WATER);
    stage.settle();
    CHECK(at(10, 0, -10) == Block::FLOWING_7 && at(10, 0, -9) == Block::REEDS && at(11, 0, -11) == Block::STONE && at(8, 0, -11) == Block::SLATE);
    CHECK(at(12, 0, -11) == Block::FLOWING_4);

    // A staircase as wide as the stage: a stream of a few blocks finds its way down, and does not get wider and wider.
    Stage hill;
    for (int x = -20; x <= 20; x++) hill.fill({x, FLOOR, -20}, {x, FLOOR + 20 - (x + 20) / 2, 20}, Block::STONE);
    hill.set({-17, FLOOR + 20, 0}, Block::WATER);
    hill.settle();
    int widest = 0;
    for (int x = -16; x <= 19; x++) {
        int wet = 0;
        for (int z = -20; z <= 20; z++) for (int y = 0; y <= 22; y++) wet += isWater(hill.world.getBlockAt({x, FLOOR + y, z}));
        widest = std::max(widest, wet);
        CHECK(wet > 0);
    }
    std::cout << "widest place of the stream: " << widest << std::endl;
    CHECK(widest <= 4);
    // A hole dug three blocks beside water on level ground: it goes there, and only there.
    Stage flat;
    flat.set({0, FLOOR, 0}, Block::WATER);
    flat.settle();
    CHECK(flat.count(FLOOR) > 100);
    flat.set({0, FLOOR - 1, 3}, Block::AIR);
    flat.settle();
    CHECK(flat.count(FLOOR) == 4 && isWater(flat.world.getBlockAt({0, FLOOR - 9, 3})));
    flat.set({0, FLOOR - 1, 3}, Block::STONE);
    flat.settle();
    CHECK(flat.count(FLOOR) > 100);

    return testResult();

}
