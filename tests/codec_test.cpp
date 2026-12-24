// The chunk codec must return exactly the blocks that went in, and must survive broken input.
#include "check.hpp"
#include <ChunkCompression.hpp>
#include <memory>
#include <random>
#include <vector>

namespace {
    using namespace WorldConfig;
    struct Column { Block blocks[CHUNK_SIZE][MAX_HEIGHT][CHUNK_SIZE]; };

    void checkRoundTrip(const Column& column) {
        std::vector<uint8_t> encoded(ChunkCompression::MAX_BODY_SIZE);
        std::vector<Block> decoded(CHUNK_SIZE * CHUNK_SIZE * CHUNK_SIZE);
        for (int section = 0; section < CHUNK_COLUMN_HEIGHT; section++) {
            const size_t length = ChunkCompression::encodeChunk(column.blocks, section, encoded.data());
            CHECK(length <= ChunkCompression::MAX_BODY_SIZE);
            ChunkCompression::decodeChunk(encoded.data(), length, decoded.data());
            bool isSame = true;
            for (int x = 0; x < CHUNK_SIZE; x++)
                for (int y = 0; y < CHUNK_SIZE; y++)
                    for (int z = 0; z < CHUNK_SIZE; z++)
                        isSame &= decoded[x * CHUNK_SIZE * CHUNK_SIZE + y * CHUNK_SIZE + z] == column.blocks[x][section * CHUNK_SIZE + y][z];
            CHECK(isSame);
        }
    }
}

int main() {
    std::mt19937 random(1);
    const Block palette[] = {Block::AIR, Block::DIRT, Block::GRASS, Block::STONE, Block::LOG, Block::LEAVES, Block::WATER};
    auto column = std::make_unique<Column>();

    for (int variant = 0; variant < 4; variant++) {
        for (int x = 0; x < CHUNK_SIZE; x++)
            for (int y = 0; y < MAX_HEIGHT; y++)
                for (int z = 0; z < CHUNK_SIZE; z++) {
                    Block block = Block::STONE;                                        // 0: one block type
                    if (variant == 1) block = palette[y % 7];                          // 1: flat layers
                    if (variant == 2) block = palette[random() % 7];                   // 2: noise, the worst case
                    if (variant == 3) block = random() % 500 ? Block::AIR : Block::LOG; // 3: almost empty
                    column->blocks[x][y][z] = block;
                }
        checkRoundTrip(*column);
    }

    // Truncated and random data must not read or write out of bounds (the sanitizer build checks that).
    std::vector<Block> decoded(CHUNK_SIZE * CHUNK_SIZE * CHUNK_SIZE);
    for (int i = 0; i < 2000; i++) {
        std::vector<uint8_t> garbage(random() % 600);
        for (auto& byte : garbage) byte = static_cast<uint8_t>(random() % 3 ? random() : 0);
        ChunkCompression::decodeChunk(garbage.data(), garbage.size(), decoded.data());
    }
    return testResult();
}
