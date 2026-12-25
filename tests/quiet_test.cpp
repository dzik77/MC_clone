// The quiet places: the same seed must always give the same rooms, every free place must be reachable,
// and wherever one arrives, a way out must not be too far away.
#include "check.hpp"
#include <ChunkMath.hpp>
#include <ColumnGenerator.hpp>
#include <Dimension.hpp>
#include <TerrainGenerator.hpp>
#include <atomic>
#include <functional>
#include <iostream>
#include <queue>
#include <thread>
#include <vector>

namespace {

    constexpr int SIZE = WorldConfig::CHUNK_SIZE, FLOOR = Dimension::QUIET_FLOOR;

    void onAllThreads(int count, const std::function<void(int)>& work) {
        std::atomic<int> next = 0;
        std::vector<std::thread> threads;
        for (unsigned int i = 0; i < std::max(1u, std::thread::hardware_concurrency()); i++) {
            threads.emplace_back([&] { for (int j = next++; j < count; j = next++) work(j); });
        }
        for (std::thread& thread : threads) thread.join();
    }

    bool isSame(const ChunkColumn& a, const ChunkColumn& b) {
        for (int i = 0; i < WorldConfig::CHUNK_COLUMN_HEIGHT; i++) {
            Section::Blocks left, right;
            a.blocks.sections[i]->copyTo(left);
            b.blocks.sections[i]->copyTo(right);
            if (left != right) return false;
        }
        return true;
    }

    struct Floor { // what lies at the height of the feet
        int size = 0;
        std::vector<uint8_t> isFree;
        std::vector<Block> feet;
        std::vector<int> steps; // from the start, -1 for never
    };

    Floor readFloor(const ColumnGenerator& generator, glm::ivec2 first, int columns) {
        Floor floor;
        floor.size = columns * SIZE;
        floor.isFree.resize(static_cast<size_t>(floor.size) * floor.size);
        floor.feet.resize(floor.isFree.size());
        for (int i = 0; i < columns * columns; i++) {
            const glm::ivec2 column(i % columns, i / columns);
            const auto result = generator.generate(first + column);
            for (int z = 0; z < SIZE; z++) for (int x = 0; x < SIZE; x++) {
                const size_t place = static_cast<size_t>(column.y * SIZE + z) * floor.size + column.x * SIZE + x;
                const Block feet = result->blocks.get(x, FLOOR + 1, z), head = result->blocks.get(x, FLOOR + 2, z), below = result->blocks.get(x, FLOOR, z);
                floor.isFree[place] = !isSolid(feet) && !isSolid(head) && (isSolid(below) || below == Block::WATER);
                floor.feet[place] = feet;
            }
        }
        return floor;
    }

    void walk(Floor& floor, const std::vector<int>& starts) {
        floor.steps.assign(floor.isFree.size(), -1);
        std::queue<int> open;
        for (int start : starts) { floor.steps[start] = 0; open.push(start); }
        while (!open.empty()) {
            const int place = open.front();
            open.pop();
            const int x = place % floor.size, z = place / floor.size;
            for (const glm::ivec2 side : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)}) {
                const glm::ivec2 next = glm::ivec2(x, z) + side;
                if (next.x < 0 || next.y < 0 || next.x >= floor.size || next.y >= floor.size) continue;
                const int other = next.y * floor.size + next.x;
                if (!floor.isFree[other] || floor.steps[other] >= 0) continue;
                floor.steps[other] = floor.steps[place] + 1;
                open.push(other);
            }
        }
    }

}

// Every free place of an area of whole regions is connected with every other.
void testReachability(DimensionId dimension, int columns, int seeds) {
    std::atomic<int> lost = 0, halls = 0;
    std::atomic<long long> free = 0;
    onAllThreads(seeds, [&](int seed) {
        const auto generator = createQuietPlace(dimension, seed * 7919 - 1000);
        Floor floor = readFloor(*generator, glm::ivec2((seed % 5 - 2) * columns, (seed % 7 - 3) * columns), columns);
        int start = 0, count = 0;
        while (!floor.isFree[start]) start++;
        walk(floor, {start});
        for (size_t i = 0; i < floor.isFree.size(); i++) {
            count += floor.isFree[i];
            if (!floor.isFree[i] || floor.steps[i] >= 0) continue;
            if (lost++ == 0) std::cout << "place " << static_cast<int>(dimension) << " seed " << seed << ": " << i % floor.size << " " << i / floor.size << " cannot be reached\n";
        }
        free += count;
    });
    std::cout << "place " << static_cast<int>(dimension) << ": " << free << " free places, " << lost << " cannot be reached\n";
    CHECK(lost == 0);
    CHECK(free > static_cast<long long>(seeds) * columns * columns * SIZE * SIZE / 5);
}

// The way to the nearest door home, from everywhere in the middle of a large area
void testExits(DimensionId dimension, int columns, int margin, int longest, int seeds) {
    std::atomic<int> furthest = 0, missing = 0, waysOn = 0;
    onAllThreads(seeds, [&](int seed) {
        const auto generator = createQuietPlace(dimension, seed);
        Floor floor = readFloor(*generator, {-columns / 2, -columns / 2}, columns);
        std::vector<int> exits;
        for (size_t i = 0; i < floor.feet.size(); i++) {
            if (floor.feet[i] == Block::DAYLIGHT_DOOR) exits.push_back(static_cast<int>(i));
            if (floor.feet[i] == Block::COLD_DOOR) waysOn++;
        }
        walk(floor, exits);
        for (int z = margin * SIZE; z < floor.size - margin * SIZE; z++) for (int x = margin * SIZE; x < floor.size - margin * SIZE; x++) {
            const int steps = floor.steps[z * floor.size + x];
            if (floor.isFree[z * floor.size + x] && steps < 0) missing++;
            int seen = furthest;
            while (steps > seen && !furthest.compare_exchange_weak(seen, steps)) {}
        }
    });
    std::cout << "place " << static_cast<int>(dimension) << ": at most " << furthest << " steps to the nearest way home\n";
    CHECK(missing == 0 && furthest <= longest && waysOn > 0);
}

void testDeterminism() {
    for (DimensionId dimension = 1; dimension < Dimension::COUNT; dimension++) {
        const auto generator = createQuietPlace(dimension, 67), again = createQuietPlace(dimension, 67), other = createQuietPlace(dimension, 68);
        std::atomic<int> different = 0, changed = 0;
        onAllThreads(200, [&](int i) {
            const glm::ivec2 column(i % 20 - 10, i / 20 - 5);
            const auto one = generator->generate(column);
            if (!isSame(*one, *again->generate(column))) different++;
            if (!isSame(*one, *other->generate(column))) changed++;
        });
        CHECK(different == 0);
        CHECK(changed > 0);
    }
}

// How often the normal world has its strange places. Without any, nobody would ever come here.
void testWaysIn() {
    const TerrainGenerator generator(67);
    constexpr int COLUMNS = 128;
    std::atomic<int> walls = 0, doors = 0, houses = 0, holes = 0;
    std::atomic<glm::ivec2> house, hole; // one of each, to have a look at
    std::vector<glm::ivec3> found(COLUMNS * COLUMNS, glm::ivec3(0, -1, 0));
    onAllThreads(COLUMNS * COLUMNS, [&](int i) {
        const glm::ivec2 position(i % COLUMNS - COLUMNS / 2, i / COLUMNS - COLUMNS / 2);
        const auto column = generator.generate(position);
        bool hasWall = false, hasDoor = false;
        for (int height = 0; height < WorldConfig::CHUNK_COLUMN_HEIGHT; height++) {
            if (column->blocks.sections[height]->isUniform()) continue;
            Section::Blocks blocks;
            column->blocks.sections[height]->copyTo(blocks);
            for (int j = 0; j < Section::VOLUME; j++) {
                if (blocks[j] == Block::COLD_DOOR && !hasDoor) found[i] = {position.x * SIZE + j % SIZE, height * SIZE + j / (SIZE * SIZE), position.y * SIZE + j / SIZE % SIZE};
                hasWall = hasWall || blocks[j] == Block::STRANGE_STONE;
                hasDoor = hasDoor || blocks[j] == Block::COLD_DOOR;
            }
        }
        walls += hasWall;
        // A lamp under a roof and a deep square shaft exist nowhere else.
        int surface = 0;
        for (int y = WorldConfig::MAX_HEIGHT - 1; y > 0 && surface == 0; y--) if (column->blocks.get(4, y, 4) != Block::AIR && isSolid(column->blocks.get(4, y, 4))) surface = y;
        const bool isHole = surface == 39 && column->blocks.get(11, 40, 11) == Block::AIR;
        holes += isHole;
        if (isHole) hole = position * SIZE + 8;
        for (int y = 64; y < WorldConfig::MAX_HEIGHT; y++) {
            if (column->blocks.get(8, y, 8) != Block::LAMP) continue;
            houses++;
            house = position * SIZE + 8;
        }
        doors += hasDoor;
    });
    std::cout << "in " << COLUMNS * COLUMNS << " columns: " << walls << " strange walls, " << doors << " doors in forests, " << houses << " lit houses, " << holes << " square holes\n";
    for (const glm::ivec3& door : found) if (door.y >= 0) std::cout << "  door at " << door.x << " " << door.y << " " << door.z << "\n";
    std::cout << "  a lit house at " << house.load().x << " " << house.load().y << ", a square hole at " << hole.load().x << " " << hole.load().y << "\n";
    CHECK(walls >= COLUMNS * COLUMNS / 1000);
    CHECK(doors >= 1 && doors < walls);
    CHECK(houses >= 1 && holes >= 1);
}

int main() {
    testDeterminism();
    testReachability(Dimension::OFFICES, 20, 200); // 5x5 regions
    testReachability(Dimension::POOLS, 24, 100);   // 3x3 regions
    testReachability(Dimension::STREET, 24, 50);
    testExits(Dimension::OFFICES, 48, 12, 700, 24);
    testExits(Dimension::POOLS, 48, 12, 900, 24);
    testExits(Dimension::STREET, 48, 12, 400, 12);
    testWaysIn();
    return testResult();
}
