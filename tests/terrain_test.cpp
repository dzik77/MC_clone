// Terrain must depend only on the seed and the position. Then the same column can be generated
// on any thread, at any time, and still fit its neighbours.
#include "check.hpp"
#include <TerrainGenerator.hpp>
#include <cstdlib>
#include <map>
#include <thread>

namespace {
    bool isSame(const ChunkColumn& a, const ChunkColumn& b) {
        for (int i = 0; i < WorldConfig::CHUNK_COLUMN_HEIGHT; i++) {
            Section::Blocks left, right;
            a.blocks.sections[i]->copyTo(left);
            b.blocks.sections[i]->copyTo(right);
            if (left != right) return false;
        }
        return true;
    }
    const ColumnBlocks* find(const std::map<std::pair<int, int>, std::shared_ptr<ChunkColumn>>& columns, int x, int z) {
        auto it = columns.find({x >> 4, z >> 4});
        return it == columns.end() ? nullptr : &it->second->blocks;
    }
}

int main() {
    const TerrainGenerator first(67), second(67), other(68);

    // An area large enough for several biomes, made on all threads at once like in the game
    constexpr int COLUMNS = 40, LAST = COLUMNS * 16 - 1;
    std::map<std::pair<int, int>, std::shared_ptr<ChunkColumn>> columns;
    for (int cx = 0; cx < COLUMNS; cx++) for (int cz = 0; cz < COLUMNS; cz++) columns[{cx, cz}] = nullptr;
    {
        std::vector<std::jthread> threads;
        for (int i = 0; i < 8; i++) threads.emplace_back([&, i] {
            for (auto& [position, column] : columns) if (position.first % 8 == i) column = first.generate({position.first, position.second});
        });
    }

    int differentFromOtherSeed = 0;
    for (int i = 0; i < COLUMNS; i++) {
        const auto& column = *columns[{i, i}];
        CHECK(isSame(column, *second.generate({i, i})));
        differentFromOtherSeed += !isSame(column, *other.generate({i, i}));
    }
    CHECK(differentFromOtherSeed == COLUMNS);

    // Whole trees across borders, water that stays where it is, and ores at the right depth
    std::map<Block, std::array<int, WorldConfig::MAX_HEIGHT / 32>> ores;
    std::array<int, WorldConfig::MAX_HEIGHT / 32> rock{};
    int trunksAtBorders = 0, wetEdges = 0, emeraldsOutsideMountains = 0;
    constexpr glm::ivec2 SIDES[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int x = 1; x < LAST; x++) for (int z = 1; z < LAST; z++) {
        const ColumnBlocks& blocks = *find(columns, x, z);
        for (int y = 1; y < WorldConfig::MAX_HEIGHT - 1; y++) {
            const SectionPtr& section = blocks.sections[y / 16];
            if (section->isUniform() && section->get(0, 0, 0) == Block::AIR) { y |= 15; continue; }
            const Block block = blocks.get(x & 15, y, z & 15);
            if (block == Block::STONE || block == Block::SLATE) rock[y / 32]++;
            if (block >= Block::COAL_ORE && block <= Block::EMERALD_ORE) ores[block][y / 32]++;
            if (block == Block::EMERALD_ORE) emeraldsOutsideMountains += columns[{x >> 4, z >> 4}]->climate.biome[3] != Biome::MOUNTAINS;
            if (isLiquid(block)) {
                CHECK(blocks.get(x & 15, y - 1, z & 15) != Block::AIR);
                for (const glm::ivec2& side : SIDES) wetEdges += find(columns, x + side.x, z + side.y)->get((x + side.x) & 15, y, (z + side.y) & 15) == Block::AIR;
            }
            // The second log from the top of an oak or birch always has leaves on all four sides.
            const bool isBorder = (x & 15) == 0 || (x & 15) == 15 || (z & 15) == 0 || (z & 15) == 15;
            if (isBorder && block == Block::BIRCH_LOG && blocks.get(x & 15, y - 1, z & 15) == block && blocks.get(x & 15, y + 1, z & 15) == block
                && blocks.get(x & 15, y + 2, z & 15) != block) {
                trunksAtBorders++;
                for (const glm::ivec2& side : SIDES) CHECK(find(columns, x + side.x, z + side.y)->get((x + side.x) & 15, y, (z + side.y) & 15) != Block::AIR);
            }
        }
    }
    CHECK(wetEdges == 0);
    CHECK(trunksAtBorders > 10);
    CHECK(emeraldsOutsideMountains < 20); // one biome per column decides, the border may cross it

    std::cout << "trunks at borders " << trunksAtBorders << "\nores per 100000 blocks of rock, every 32 blocks from the bottom:" << std::endl;
    for (const auto& [block, counts] : ores) {
        std::cout << "  " << infoOf(block).name << ":";
        for (size_t i = 0; i < counts.size(); i++) std::cout << " " << (rock[i] > 1000 ? counts[i] * 100000ll / rock[i] : 0);
        std::cout << std::endl;
    }
    const auto share = [&](Block ore, int layer) { return static_cast<double>(ores[ore][layer]) / rock[layer]; };
    CHECK(share(Block::DIAMOND_ORE, 0) > 0.0005 && ores[Block::DIAMOND_ORE][2] == 0);
    CHECK(share(Block::GOLD_ORE, 0) > share(Block::GOLD_ORE, 2));
    CHECK(share(Block::COAL_ORE, 3) > share(Block::COAL_ORE, 1) && ores[Block::COAL_ORE][0] == 0);
    CHECK(share(Block::IRON_ORE, 2) > 0.001 && ores[Block::REDSTONE_ORE][3] == 0);
    CHECK(share(Block::IRON_ORE, 2) > share(Block::DIAMOND_ORE, 0));
    return testResult();
}
