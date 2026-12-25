// Terrain must depend only on the seed and the position. Then the same column can be generated
// on any thread, at any time, and still fit its neighbours.
#include "check.hpp"
#include <FarTerrain.hpp>
#include <ChunkMath.hpp>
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

// The coarse land far away has to look like the real one, or it would jump when one becomes the other.
void testFarTerrain() {
    const TerrainGenerator generator(67);
    double difference = 0.0;
    int cells = 0, large = 0;
    for (const glm::ivec2 position : {glm::ivec2(0, 0), glm::ivec2(-7, 3), glm::ivec2(5, 2), glm::ivec2(20, -5)}) {
        for (int level = 0; level < FarTerrain::LEVELS; level++) {
            const FarTerrain::Id id{level, glm::ivec2(ChunkMath::floorDiv(position.x, 1 << level), ChunkMath::floorDiv(position.y, 1 << level))};
            const auto tile = generator.generateFar(id);
            // There and back again over the network
            const std::vector<uint8_t> bytes = FarTerrain::encode(*tile);
            const auto copy = FarTerrain::decode(bytes.data(), bytes.size());
            CHECK(copy && copy->id == id && copy->climate.size() == (level == FarTerrain::CLIMATE_LEVEL ? 1024u : 0u));
            for (size_t i = 0; copy && i < tile->cells.size(); i++) CHECK(copy->cells[i].height == tile->cells[i].height && copy->cells[i].block == tile->cells[i].block);
            for (size_t length : {size_t(0), size_t(5), size_t(12), bytes.size() - 1}) CHECK(!FarTerrain::decode(bytes.data(), length));
            std::vector<uint8_t> damaged = bytes;
            damaged[13] = 0xFF; // much too high
            CHECK(!FarTerrain::decode(damaged.data(), damaged.size()));
            damaged = bytes;
            damaged[14] = 0xFF; // no such block
            CHECK(!FarTerrain::decode(damaged.data(), damaged.size()));
            // Neighbours agree about the cells they both know
            const auto next = generator.generateFar({level, id.position + glm::ivec2(1, 0)});
            for (int z = 0; z < FarTerrain::CELLS; z++) CHECK(next->at(-1, z).height == tile->at(FarTerrain::CELLS - 1, z).height || isLeaves(next->at(-1, z).block) || isLeaves(tile->at(FarTerrain::CELLS - 1, z).block));
            if (level > 0) continue;
            for (int cz = 0; cz < 4; cz++) for (int cx = 0; cx < 4; cx++) {
                const auto column = generator.generate(id.position * 4 + glm::ivec2(cx, cz));
                for (int z = 0; z < 8; z++) for (int x = 0; x < 8; x++) {
                    const FarTerrain::Cell& cell = tile->at(cx * 8 + x, cz * 8 + z);
                    if (isLeaves(cell.block)) continue;
                    int y = WorldConfig::MAX_HEIGHT - 1;
                    const auto isGround = [&](Block block) { return (isSolid(block) || isLiquid(block)) && !isLeaves(block) && !(block >= Block::OAK_LOG && block <= Block::ACACIA_LOG) && block != Block::CACTUS; };
                    while (y > 0 && !isGround(column->blocks.get(x * 2 + 1, y, z * 2 + 1))) y--;
                    difference += std::abs(y - cell.height);
                    large += std::abs(y - cell.height) > 8;
                    cells++;
                }
            }
        }
    }
    std::cout << "land far away: off by " << difference / cells << " blocks on average, by more than 8 in " << 100.0 * large / cells << "% of the places" << std::endl;
    CHECK(difference / cells < 1.5);
    CHECK(large < cells / 20);
}

// Saplings: a whole tree of the right wood, nothing that was built is replaced, and no tree without room
void testGrowingTrees() {
    struct Meadow : IWorldAccessor {
        std::map<std::tuple<int, int, int>, Block> built;
        Block getBlockAt(const glm::ivec3& p) const override {
            const auto it = built.find({p.x, p.y, p.z});
            return it != built.end() ? it->second : p.y < 100 ? Block::DIRT : Block::AIR;
        }
        void updateBlock(glm::ivec3 p, Block block) override { built[{p.x, p.y, p.z}] = block; }
    };
    for (Block sapling : {Block::OAK_SAPLING, Block::BIRCH_SAPLING, Block::SPRUCE_SAPLING, Block::DARK_OAK_SAPLING, Block::ACACIA_SAPLING}) {
        const Block log = logOf(sapling);
        const glm::ivec3 place(3, 100, -5), wall = place + glm::ivec3(1, 3, 1);
        for (uint32_t seed = 1; seed <= 200; seed++) {
            Meadow meadow;
            meadow.updateBlock(place, sapling);
            meadow.updateBlock(wall, Block::GLASS);
            int logs = 0, leaves = 0;
            bool hasTrunk = false;
            for (const auto& [position, block] : TerrainGenerator::growTree(sapling, place, seed, meadow)) {
                const glm::ivec3 way = glm::abs(position - place);
                CHECK(std::max(way.x, way.z) <= 8 && position != wall && position.y >= 100);
                CHECK(block == log || (isLeaves(block) && logOf(saplingOf(block)) == log));
                logs += block == log;
                leaves += isLeaves(block);
                hasTrunk = hasTrunk || (position == place && block == log);
            }
            CHECK(hasTrunk && logs >= 4 && leaves >= 15);
        }
        Meadow cellar;
        cellar.updateBlock(place + glm::ivec3(0, 4, 0), Block::STONE);
        CHECK(TerrainGenerator::growTree(sapling, place, 1, cellar).empty());
        CHECK(TerrainGenerator::growTree(sapling, {3, WorldConfig::MAX_HEIGHT - 3, -5}, 1, Meadow()).empty()); // no room below the sky
        CHECK(carries(Block::GRASS, sapling) && carries(Block::SNOWY_GRASS, sapling) && !carries(Block::STONE, sapling));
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
    testGrowingTrees();
    testFarTerrain();
    return testResult();
}
