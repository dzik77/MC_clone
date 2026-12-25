// Section storage and the network codec must return exactly the blocks that went in, and the codec
// must survive broken input.
#include "check.hpp"
#include <ChunkCompression.hpp>
#include <ColumnBlocks.hpp>
#include <random>

int main() {
    std::mt19937 random(1);
    uint8_t encoded[ChunkCompression::MAX_BODY_SIZE];

    for (int variant = 0; variant < 6; variant++) {
        for (int round = 0; round < 20; round++) {
            Section::Blocks blocks;
            for (int i = 0; i < Section::VOLUME; i++) {
                switch (variant) {
                    case 0: blocks[i] = Block::STONE; break;                                   // one block type
                    case 1: blocks[i] = static_cast<Block>(i / 256); break;                    // flat layers, 16 types
                    case 2: blocks[i] = static_cast<Block>(random() % 7); break;               // noise, 4 bits
                    case 3: blocks[i] = static_cast<Block>(random() % 256); break;             // noise, 8 bits
                    case 4: blocks[i] = random() % 500 ? Block::AIR : Block::OAK_LOG; break;       // almost empty
                    case 5: blocks[i] = static_cast<Block>(random() % 17); break;              // one more than 4 bits can hold
                }
            }
            const SectionPtr section = Section::fromBlocks(blocks);
            Section::Blocks copy;
            section->copyTo(copy);
            CHECK(copy == blocks);
            CHECK(section->isUniform() == (variant == 0));
            CHECK(variant != 2 || section->getMemoryBytes() < 2200);

            const size_t length = ChunkCompression::encodeSection(*section, encoded);
            CHECK(length <= ChunkCompression::MAX_BODY_SIZE);
            const SectionPtr decoded = ChunkCompression::decodeSection(encoded, length);
            CHECK(decoded != nullptr);
            if (decoded) {
                decoded->copyTo(copy);
                CHECK(copy == blocks);
            }
            CHECK(ChunkCompression::decodeSection(encoded, length - 1) == nullptr);
        }
    }

    // An edit gives a new section and leaves the old one alone, because other threads may read it.
    ColumnBlocks column;
    const SectionPtr before = column.sections[4];
    column.set(3, 70, 5, Block::STONE);
    CHECK(column.get(3, 70, 5) == Block::STONE);
    CHECK(column.get(3, 71, 5) == Block::AIR && column.get(5, 70, 3) == Block::AIR);
    CHECK(before->isUniform() && before->get(3, 6, 5) == Block::AIR);
    column.set(3, 70, 5, Block::AIR);
    CHECK(column.sections[4] == before); // back to the shared section of air

    column.set(3, 70, 5, Block::OAK_LOG);
    std::vector<uint8_t> packet;
    ChunkCompression::encodeColumn(column, packet);
    ColumnBlocks received;
    CHECK(ChunkCompression::decodeColumn(packet.data(), packet.size(), received));
    CHECK(received.get(3, 70, 5) == Block::OAK_LOG && received.get(0, 0, 0) == Block::AIR);
    for (size_t cut = 0; cut < packet.size(); cut++) CHECK(!ChunkCompression::decodeColumn(packet.data(), cut, received));

    // Random bytes must not crash the decoder (the sanitizer build checks the memory accesses).
    for (int i = 0; i < 20000; i++) {
        uint8_t garbage[600];
        const size_t length = random() % sizeof(garbage);
        for (size_t j = 0; j < length; j++) garbage[j] = static_cast<uint8_t>(random() % 3 ? random() : 0);
        ChunkCompression::decodeSection(garbage, length);
        ChunkCompression::decodeColumn(garbage, length, received);
    }
    return testResult();
}
