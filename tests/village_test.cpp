// Every column draws its own part of a village, so all of them must have the same plan in mind. And one
// has to be able to walk through every door.
#include "check.hpp"
#include <ChunkMath.hpp>
#include <TerrainGenerator.hpp>
#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <tuple>

namespace {
    struct Land {
        const TerrainGenerator& generator;
        std::map<std::pair<int, int>, std::shared_ptr<ChunkColumn>> columns;
        Block get(int x, int y, int z) {
            const glm::ivec2 column = ChunkMath::columnOf(glm::vec3(x, 0, z));
            auto& entry = columns[{column.x, column.y}];
            if (!entry) entry = generator.generate(column);
            return entry->blocks.get(x - column.x * 16, y, z - column.y * 16);
        }
        bool isFree(glm::ivec2 place, int y) { return !isSolid(get(place.x, y, place.y)) && !isSolid(get(place.x, y + 1, place.y)); }
    };
}

// From the grass outside down the steps to the treasure in the wall. Every ruin lies in one column.
void testRuins() {
    const TerrainGenerator generator(67);
    std::vector<glm::ivec2> places;
    for (int x = -40; x < 60; x++) for (int z = -40; z < 40; z++) places.push_back({x, z});
    std::atomic<size_t> next = 0;
    std::mutex mutex;
    int ruins = 0, closed = 0;
    std::map<Block, int> treasures;
    std::vector<std::jthread> threads;
    for (int i = 0; i < 12; i++) threads.emplace_back([&] {
        for (size_t number; (number = next++) < places.size();) {
            const auto column = generator.generate(places[number]);
            const auto get = [&](glm::ivec3 place) { return column->blocks.get(place.x, place.y, place.z); };
            // The bookshelf in the corner of the cellar shows where it is.
            int cellar = 0;
            for (int y = 100; y < 300; y++) if (get({11, y, 11}) == Block::BOOKSHELF && get({3, y, 3}) != Block::AIR && get({12, y, 12}) != Block::AIR) cellar = y;
            if (cellar == 0) continue;
            // Walks and jumps through free places, from the floor above
            std::set<std::tuple<int, int, int>> seen;
            std::vector<glm::ivec3> open;
            const auto visit = [&](glm::ivec3 place) {
                if (place.x < 0 || place.x > 15 || place.z < 0 || place.z > 15 || place.y < cellar || place.y > cellar + 12) return;
                if (isSolid(get(place)) || isSolid(get(place + glm::ivec3(0, 1, 0))) || !isSolid(get(place - glm::ivec3(0, 1, 0)))) return;
                if (seen.insert({place.x, place.y, place.z}).second) open.push_back(place);
            };
            for (int y = cellar + 5; y <= cellar + 12; y++) for (int z = 0; z < 16; z++) visit({0, y, z});
            while (!open.empty()) {
                const glm::ivec3 place = open.back();
                open.pop_back();
                for (const glm::ivec2 side : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)}) for (int dy = -3; dy <= 1; dy++) visit(place + glm::ivec3(side.x, dy, side.y));
            }
            std::lock_guard<std::mutex> lock(mutex);
            ruins++;
            const bool isOpen = seen.contains({9, cellar, 9});
            closed += !isOpen;
            std::cout << "  ruin at " << places[number].x * 16 + 8 << " " << cellar + 6 << " " << places[number].y * 16 + 8 << " " << BIOME_NAMES[static_cast<int>(column->climate.biome[0])] << (isOpen ? "" : ", no way in") << std::endl;
            for (int x = 4; x < 12; x++) for (int y = 0; y < 2; y++) treasures[get({x, cellar + y, 12})]++;
        }
    });
    threads.clear();
    std::cout << ruins << " ruins in " << places.size() << " columns, in their walls:";
    for (const auto& [block, count] : treasures) std::cout << "  " << count << " " << infoOf(block).name;
    std::cout << std::endl;
    CHECK(ruins > 8 && closed == 0);
}

int main() {

    testRuins();
    std::map<int, int> houses;
    int villages = 0, doors = 0, blocked = 0, logsInHouses = 0, dryWells = 0;
    std::string places;
    for (int seed : {67, 1, 2024}) {
        const TerrainGenerator generator(seed);
        std::set<std::pair<int, int>> seen;
        for (int x = -140; x < 140; x += 2) for (int z = -140; z < 140; z += 2) {
            const auto village = generator.findVillage({x, z});
            if (!village || !seen.insert({village->middle.x, village->middle.y}).second) continue;
            villages++;
            const int count = static_cast<int>(std::count_if(village->buildings.begin(), village->buildings.end(), [](const auto& building) { return building.kind == Village::Kind::HOUSE; }));
            houses[count]++;
            if (seed == 67) places += "  " + std::to_string(village->middle.x) + " " + std::to_string(village->middle.y) + " " + BIOME_NAMES[static_cast<int>(village->biome)] + ", " + std::to_string(count) + " houses\n";
            if (seen.size() > 12) continue;

            // The same plan from everywhere, and nothing outside of the area where it is looked for
            const glm::ivec2 middle = ChunkMath::columnOf(glm::vec3(village->middle.x, 0, village->middle.y));
            for (int dx = -2; dx <= 2; dx++) for (int dz = -2; dz <= 2; dz++) {
                const auto same = generator.findVillage(middle + glm::ivec2(dx, dz));
                CHECK(same && same->middle == village->middle && same->buildings.size() == village->buildings.size() && same->buildings.back().low == village->buildings.back().low);
            }
            Land land{generator, {}};
            for (const Village::Building& building : village->buildings) {
                CHECK(glm::all(glm::lessThanEqual(glm::abs(building.low - village->middle), glm::ivec2(Village::RADIUS + 12))));
                for (const glm::ivec2& corner : {building.low - 2, building.high + 2}) {
                    const auto same = generator.findVillage(ChunkMath::columnOf(glm::vec3(corner.x, 0, corner.y)));
                    CHECK(same && same->middle == village->middle);
                }
                if (building.kind == Village::Kind::WELL) dryWells += land.get(village->middle.x, building.floor, village->middle.y) != Block::WATER;
                if (building.kind != Village::Kind::HOUSE && building.kind != Village::Kind::TOWER) continue;
                // From two steps outside to one step inside, on solid ground
                doors++;
                for (int step = -1; step <= 2; step++) {
                    const glm::ivec2 place = building.door + building.way * step;
                    const bool isStep = building.kind == Village::Kind::TOWER && step == -1; // the stairs may begin here
                    if (isStep) continue;
                    if (!land.isFree(place, building.floor + 1) || !isSolid(land.get(place.x, building.floor, place.y))) {
                        blocked++;
                        std::cout << "seed " << seed << ": blocked door at " << building.door.x << " " << building.floor << " " << building.door.y << ", step " << step << std::endl;
                    }
                }
                if (building.kind != Village::Kind::HOUSE) continue;
                for (int px = building.low.x + 1; px < building.high.x; px++) for (int pz = building.low.y + 1; pz < building.high.y; pz++) {
                    for (int y = building.floor + 3; y <= building.floor + 4; y++) logsInHouses += land.get(px, y, pz) != Block::AIR;
                }
            }
        }
    }
    std::cout << villages << " villages in 3 x 20 square kilometres, " << doors << " doors tried. Of seed 67:\n" << places << "houses in a village:";
    for (const auto& [count, times] : houses) std::cout << "  " << count << ": " << times;
    std::cout << std::endl;
    CHECK(villages > 15);
    CHECK(doors > 50 && blocked == 0);
    CHECK(logsInHouses == 0);
    CHECK(dryWells == 0);
    return testResult();

}
