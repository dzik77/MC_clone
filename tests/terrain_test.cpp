// Terrain must depend only on the seed and the position. Then the same column can be generated
// on any thread, at any time, and still fit its neighbours.
#include "check.hpp"
#include <World.hpp>
#include <cstdlib>
#include <cstring>

namespace {
    // Top block of the bare ground, without trees and water.
    int groundHeight(const ChunkColumn& column, int x, int z) {
        for (int y = WorldConfig::MAX_HEIGHT - 1; y > 0; y--) {
            const Block block = column.blocks[x][y][z];
            if (isSolid(block) && block != Block::LOG && block != Block::LEAVES) return y;
        }
        return 0;
    }

    std::shared_ptr<ChunkColumn> generate(World& world, glm::ivec2 position) {
        world.generateTerrain(position, nullptr);
        auto column = world.chunksToSend.back().chunkPacket;
        world.chunksToSend.pop();
        return column;
    }
}

int main() {
    constexpr int LAST = WorldConfig::CHUNK_SIZE - 1;
    World first(67), second(67), other(68);
    int differentFromOtherSeed = 0, treeBlocks = 0;

    for (int cx = -12; cx < 12; cx++) {
        for (int cz = -12; cz < 12; cz++) {
            const auto a = generate(first, {cx, cz});
            const auto b = generate(second, {cx, cz});
            const auto c = generate(other, {cx, cz});
            CHECK(std::memcmp(a->blocks, b->blocks, sizeof(a->blocks)) == 0);
            differentFromOtherSeed += std::memcmp(a->blocks, c->blocks, sizeof(a->blocks)) != 0;

            // Across the border the ground must continue as smoothly as inside a column.
            const auto right = generate(first, {cx + 1, cz});
            for (int z = 0; z < WorldConfig::CHUNK_SIZE; z++) {
                const int inside = std::abs(groundHeight(*a, LAST - 1, z) - groundHeight(*a, LAST, z));
                const int across = std::abs(groundHeight(*a, LAST, z) - groundHeight(*right, 0, z));
                CHECK(across <= inside + 4);
                // Leaves are placed two blocks around a trunk, so a tree next to the border must
                // leave a matching half on the other side. A log at the edge proves it.
                for (int y = 1; y < WorldConfig::MAX_HEIGHT - 3; y++) {
                    if (a->blocks[LAST][y][z] != Block::LOG || a->blocks[LAST][y - 1][z] != Block::LOG) continue;
                    treeBlocks++;
                }
                for (int y = 4; y < WorldConfig::MAX_HEIGHT; y++) {
                    const bool isFourthLog = a->blocks[LAST][y][z] == Block::LOG && a->blocks[LAST][y - 3][z] == Block::LOG
                                          && a->blocks[LAST][y - 4][z] != Block::LOG;
                    if (isFourthLog) CHECK(right->blocks[0][y][z] != Block::AIR);
                }
            }
        }
    }
    CHECK(differentFromOtherSeed > 500);
    std::cout << "tree trunks touching a border: " << treeBlocks << " blocks" << std::endl;
    return testResult();
}
