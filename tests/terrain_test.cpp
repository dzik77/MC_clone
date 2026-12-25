// Terrain must depend only on the seed and the position. Then the same column can be generated
// on any thread, at any time, and still fit its neighbours.
#include "check.hpp"
#include <TerrainGenerator.hpp>
#include <cstdlib>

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

    // Top block of the bare ground, without trees and water.
    int groundHeight(const ChunkColumn& column, int x, int z) {
        for (int y = WorldConfig::MAX_HEIGHT - 1; y > 0; y--) {
            const Block block = column.blocks.get(x, y, z);
            if (isSolid(block) && block != Block::OAK_LOG && block != Block::OAK_LEAVES) return y;
        }
        return 0;
    }
}

int main() {
    constexpr int LAST = WorldConfig::CHUNK_SIZE - 1;
    const TerrainGenerator first(67), second(67), other(68);
    int differentFromOtherSeed = 0, treeBlocks = 0;

    for (int cx = -12; cx < 12; cx++) {
        for (int cz = -12; cz < 12; cz++) {
            const auto a = first.generate({cx, cz});
            const auto b = second.generate({cx, cz});
            const auto c = other.generate({cx, cz});
            CHECK(isSame(*a, *b));
            differentFromOtherSeed += !isSame(*a, *c);

            // Across the border the ground must continue as smoothly as inside a column.
            const auto right = first.generate({cx + 1, cz});
            for (int z = 0; z < WorldConfig::CHUNK_SIZE; z++) {
                const int inside = std::abs(groundHeight(*a, LAST - 1, z) - groundHeight(*a, LAST, z));
                const int across = std::abs(groundHeight(*a, LAST, z) - groundHeight(*right, 0, z));
                CHECK(across <= inside + 4);
                // Leaves are placed two blocks around a trunk, so a tree next to the border must
                // leave a matching half on the other side. A log at the edge proves it.
                for (int y = 1; y < WorldConfig::MAX_HEIGHT - 3; y++) {
                    if (a->blocks.get(LAST, y, z) != Block::OAK_LOG || a->blocks.get(LAST, y - 1, z) != Block::OAK_LOG) continue;
                    treeBlocks++;
                }
                for (int y = 4; y < WorldConfig::MAX_HEIGHT; y++) {
                    const bool isFourthLog = a->blocks.get(LAST, y, z) == Block::OAK_LOG && a->blocks.get(LAST, y - 3, z) == Block::OAK_LOG
                                          && a->blocks.get(LAST, y - 4, z) != Block::OAK_LOG;
                    if (isFourthLog) CHECK(right->blocks.get(0, y, z) != Block::AIR);
                }
            }
        }
    }
    CHECK(differentFromOtherSeed > 500);
    std::cout << "tree trunks touching a border: " << treeBlocks << " blocks" << std::endl;
    return testResult();
}
