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

        SectionMesh mesh() {
            SectionNeighbourhood neighbourhood;
            for (int dy = -1; dy <= 1; dy++) for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
                Section::Blocks section;
                for (int y = 0; y < SIZE; y++) for (int z = 0; z < SIZE; z++) for (int x = 0; x < SIZE; x++) {
                    section[Section::index(x, y, z)] = at(glm::ivec3(dx, dy, dz) * SIZE + glm::ivec3(x, y, z));
                }
                neighbourhood.at(dx, dy, dz) = Section::fromBlocks(section);
            }
            return meshSection(neighbourhood);
        }
    };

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
    return testResult();

}
