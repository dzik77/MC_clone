// Compares the mesher with the rules written down in the simplest possible way.
#include "check.hpp"
#include <ColumnBlocks.hpp>
#include <WorldGeneration/ChunkMesher.hpp>
#include <glm/glm.hpp>
#include <algorithm>
#include <random>

namespace {

    constexpr int SIZE = Section::SIZE;
    constexpr glm::ivec3 NORMALS[6] = {{0, 0, 1}, {0, 0, -1}, {-1, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, -1, 0}};

    // 48 blocks in every direction, the section in the middle starts at (16, 16, 16).
    struct TestBlocks {
        std::vector<Block> blocks = std::vector<Block>(48 * 48 * 48, Block::AIR);
        Block& at(glm::ivec3 position) { return blocks[((position.y + 16) * 48 + position.z + 16) * 48 + position.x + 16]; }

        // The blocks count as the lowest 48 of the world, with open sky above.
        SectionNeighbourhood neighbourhood() {
            SectionNeighbourhood neighbourhood;
            neighbourhood.height = 1;
            for (int dy = -1; dy <= 1; dy++) for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
                Section::Blocks section;
                for (int y = 0; y < SIZE; y++) for (int z = 0; z < SIZE; z++) for (int x = 0; x < SIZE; x++) {
                    section[Section::index(x, y, z)] = at(glm::ivec3(dx, dy, dz) * SIZE + glm::ivec3(x, y, z));
                }
                neighbourhood.at(dx, dy, dz) = Section::fromBlocks(section);
            }
            for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
                auto heights = std::make_shared<SkyHeights>();
                for (int z = 0; z < SIZE; z++) for (int x = 0; x < SIZE; x++) {
                    int y = 31;
                    while (y >= -16 && !SkyHeights::stopsSky(at({dx * SIZE + x, y, dz * SIZE + z}))) y--;
                    heights->lowest[z * SIZE + x] = static_cast<uint16_t>(y + 17);
                }
                neighbourhood.skyHeights[(dz + 1) * 3 + dx + 1] = heights;
            }
            return neighbourhood;
        }
        SectionMesh mesh() { return meshSection(neighbourhood()); }
    };

    // Light the slow way: every place asks its neighbours again and again until nothing changes.
    void compareLight(TestBlocks& blocks) {
        const SectionNeighbourhood neighbourhood = blocks.neighbourhood();
        const SectionLight light(neighbourhood);
        std::vector<int> sky(48 * 48 * 48), lamps(48 * 48 * 48);
        const auto index = [](int x, int y, int z) { return (y * 48 + z) * 48 + x; };
        for (int x = 0; x < 48; x++) for (int z = 0; z < 48; z++) {
            bool isOpen = true;
            for (int y = 47; y >= 0; y--) {
                const Block block = blocks.at({x - 16, y - 16, z - 16});
                isOpen = isOpen && !SkyHeights::stopsSky(block);
                sky[index(x, y, z)] = isOpen ? 15 : 0;
                lamps[index(x, y, z)] = infoOf(block).light;
            }
        }
        for (bool hasChanged = true; hasChanged;) {
            hasChanged = false;
            for (int x = 0; x < 48; x++) for (int y = 0; y < 48; y++) for (int z = 0; z < 48; z++) {
                if (isOpaque(blocks.at({x - 16, y - 16, z - 16}))) continue;
                for (const glm::ivec3& normal : NORMALS) {
                    const glm::ivec3 next = glm::ivec3(x, y, z) + normal;
                    if (glm::any(glm::lessThan(next, glm::ivec3(0))) || glm::any(glm::greaterThan(next, glm::ivec3(47)))) continue;
                    for (std::vector<int>* kind : {&sky, &lamps}) {
                        const int level = (*kind)[index(next.x, next.y, next.z)] - 1;
                        if (level <= (*kind)[index(x, y, z)]) continue;
                        (*kind)[index(x, y, z)] = level;
                        hasChanged = true;
                    }
                }
            }
        }
        int mistakes = 0;
        for (int x = -1; x <= 16; x++) for (int y = -1; y <= 16; y++) for (int z = -1; z <= 16; z++) {
            const uint8_t found = light[SectionLight::index(x, y, z)];
            mistakes += (found >> 4) != sky[index(x + 16, y + 16, z + 16)] || (found & 15) != lamps[index(x + 16, y + 16, z + 16)];
        }
        CHECK(mistakes == 0);
    }


    uint32_t occlusionOf(const Face& face, int corner) { return (face.shape >> (16 + corner * 2)) & 3; }

    void compareWithRules(TestBlocks& blocks) {
        const SectionMesh mesh = blocks.mesh();
        // Every face the rules ask for, as position + direction. Sorted, so that the order does not matter.
        std::vector<uint32_t> expected[2], actual[2];
        for (int y = 0; y < SIZE; y++) for (int z = 0; z < SIZE; z++) for (int x = 0; x < SIZE; x++) {
            const Block block = blocks.at({x, y, z});
            if (block == Block::AIR) continue;
            if (infoOf(block).shape == BlockShape::CROSS) {
                for (int direction : {6, 6, 7, 7}) expected[0].push_back(x | y << 4 | z << 8 | direction << 12);
                continue;
            }
            for (int direction = 0; direction < 6; direction++) {
                const Block inFront = blocks.at(glm::ivec3(x, y, z) + NORMALS[direction]);
                if (isOpaque(inFront) || (inFront == block && !isOpaque(block))) continue;
                expected[block == Block::WATER ? 1 : 0].push_back(x | y << 4 | z << 8 | direction << 12);
                // The surface of water from below
                if (block == Block::WATER && direction == 4 && y < 15) expected[1].push_back(x | (y + 1) << 4 | z << 8 | 5 << 12);
            }
        }
        for (const Face& face : mesh.opaque) actual[0].push_back(face.shape & 0x7FFF);
        for (const Face& face : mesh.transparent) actual[1].push_back(face.shape & 0x7FFF);
        for (int pass = 0; pass < 2; pass++) {
            std::sort(expected[pass].begin(), expected[pass].end());
            std::sort(actual[pass].begin(), actual[pass].end());
            CHECK(expected[pass] == actual[pass]);
        }
    }

}

int main() {

    {
        TestBlocks blocks;
        CHECK(blocks.mesh().opaque.empty());
        blocks.at({5, 6, 7}) = Block::GRASS;
        const SectionMesh mesh = blocks.mesh();
        CHECK(mesh.opaque.size() == 6 && mesh.transparent.empty());
        for (const Face& face : mesh.opaque) {
            const Direction direction = static_cast<Direction>((face.shape >> 12) & 7);
            CHECK((face.shape & 0xFFF) == (5 | 6 << 4 | 7 << 8));
            CHECK((face.shape >> 24) == static_cast<uint32_t>(textureOf(Block::GRASS, direction)));
            CHECK(((face.shape >> 16) & 0xFF) == 0);
        }
    }

    // Shadows on the top face at the corner of the section, where the shading blocks lie in three
    // different neighbouring sections. Corners: 0 (x-, z-), 1 (x+, z-), 2 (x+, z+), 3 (x-, z+).
    {
        auto topFace = [](std::initializer_list<glm::ivec3> shading) {
            TestBlocks blocks;
            blocks.at({0, 15, 0}) = Block::STONE;
            for (const glm::ivec3& position : shading) blocks.at(position) = Block::STONE;
            for (const Face& face : blocks.mesh().opaque) {
                if (static_cast<Direction>((face.shape >> 12) & 7) == Direction::UP) return face;
            }
            CHECK(false);
            return Face{};
        };
        const Face diagonal = topFace({{-1, 16, -1}});
        CHECK(occlusionOf(diagonal, 0) == 1 && occlusionOf(diagonal, 1) == 0 && occlusionOf(diagonal, 2) == 0 && occlusionOf(diagonal, 3) == 0);
        const Face side = topFace({{-1, 16, 0}});
        CHECK(occlusionOf(side, 0) == 1 && occlusionOf(side, 1) == 0 && occlusionOf(side, 2) == 0 && occlusionOf(side, 3) == 1);
        const Face bothSides = topFace({{-1, 16, 0}, {0, 16, -1}});
        CHECK(occlusionOf(bothSides, 0) == 3 && occlusionOf(bothSides, 1) == 1 && occlusionOf(bothSides, 2) == 0 && occlusionOf(bothSides, 3) == 1);
    }

    // The most faces a section can have must fit the index buffer of the renderer (16384).
    {
        TestBlocks blocks;
        for (int y = 0; y < SIZE; y++) for (int z = 0; z < SIZE; z++) for (int x = 0; x < SIZE; x++) {
            if ((x + y + z) % 2) blocks.at({x, y, z}) = Block::STONE;
        }
        CHECK(blocks.mesh().opaque.size() == 12288);
        std::fill(blocks.blocks.begin(), blocks.blocks.end(), Block::POPPY);
        CHECK(blocks.mesh().opaque.size() == 16384);
    }

    std::mt19937 random(3);
    for (int round = 0; round < 40; round++) {
        TestBlocks blocks;
        constexpr Block KINDS[] = {Block::AIR, Block::STONE, Block::WATER, Block::GRASS, Block::GLASS, Block::TORCH, Block::LAVA};
        for (Block& block : blocks.blocks) block = KINDS[random() % (round % 7 + 1)];
        compareWithRules(blocks);
    }
    // Caves with a few torches and lamps, and a surface with holes and water
    constexpr Block KINDS[] = {Block::STONE, Block::STONE, Block::STONE, Block::AIR, Block::AIR, Block::GLASS, Block::WATER, Block::DIRT};
    for (int round = 0; round < 12; round++) {
        TestBlocks blocks;
        for (int x = -16; x < 32; x++) for (int y = -16; y < 32; y++) for (int z = -16; z < 32; z++) {
            if (y < 10 + round) blocks.at({x, y, z}) = random() % 300 == 0 ? (random() % 2 ? Block::TORCH : Block::LAMP) : KINDS[random() % 8];
        }
        compareLight(blocks);
    }

    // Exits: a wall in the middle closes the way from left to right but not from front to back.
    {
        TestBlocks blocks;
        for (int y = 0; y < SIZE; y++) for (int z = 0; z < SIZE; z++) blocks.at({8, y, z}) = Block::STONE;
        const auto canPass = [](const SectionExits& exits, Direction in, Direction out) { return (exits[static_cast<int>(in)] >> static_cast<int>(out) & 1) != 0; };
        SectionExits exits = blocks.mesh().exits;
        CHECK(!canPass(exits, Direction::LEFT, Direction::RIGHT) && !canPass(exits, Direction::RIGHT, Direction::LEFT));
        CHECK(canPass(exits, Direction::FORWARD, Direction::BACKWARD) && canPass(exits, Direction::LEFT, Direction::UP) && canPass(exits, Direction::RIGHT, Direction::DOWN));
        blocks.at({8, 3, 3}) = Block::GLASS;
        exits = blocks.mesh().exits;
        CHECK(canPass(exits, Direction::LEFT, Direction::RIGHT));
    }
    return testResult();

}
