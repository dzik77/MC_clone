#include <ChunkCompression.hpp>
#include <algorithm>
#include <cstring>

namespace {
    constexpr size_t MAX_RUNS = ChunkCompression::BLOCKS_PER_LAYER / 2 - 1;
}

size_t ChunkCompression::encodeSection(const Section& section, uint8_t* out) {

    if (section.isUniform()) {
        out[0] = 1;
        out[1] = static_cast<uint8_t>(section.get(0, 0, 0));
        return 2;
    }

    Section::Blocks blocks;
    section.copyTo(blocks);
    size_t offset = 0;
    out[offset++] = 0;
    for (int y = 0; y < Section::SIZE; y++) {
        const Block* layer = &blocks[Section::index(0, y, 0)];
        // Written as runs until they would need more space than the blocks themselves
        const size_t start = offset++;
        size_t runs = 0;
        int i = 0;
        while (i < BLOCKS_PER_LAYER && runs < MAX_RUNS) {
            const int first = i;
            while (i < BLOCKS_PER_LAYER && layer[i] == layer[first]) i++;
            out[offset++] = static_cast<uint8_t>(layer[first]);
            out[offset++] = static_cast<uint8_t>(i - first - 1);
            runs++;
        }
        if (i < BLOCKS_PER_LAYER) {
            runs = 0;
            offset = start + 1;
            std::memcpy(out + offset, layer, BLOCKS_PER_LAYER);
            offset += BLOCKS_PER_LAYER;
        }
        out[start] = static_cast<uint8_t>(runs);
    }
    return offset;

}

SectionPtr ChunkCompression::decodeSection(const uint8_t* in, size_t length) {

    if (length < 2) return nullptr;
    if (in[0]) return length == 2 ? Section::uniform(static_cast<Block>(in[1])) : nullptr;

    Section::Blocks blocks;
    size_t offset = 1;
    for (int y = 0; y < Section::SIZE; y++) {
        if (offset >= length) return nullptr;
        const size_t runs = in[offset++];
        Block* layer = &blocks[Section::index(0, y, 0)];
        const size_t size = runs == 0 ? BLOCKS_PER_LAYER : runs * 2;
        if (length - offset < size) return nullptr;
        if (runs == 0) std::memcpy(layer, in + offset, size);
        size_t filled = 0;
        for (size_t run = 0; run < runs; run++) {
            const size_t count = in[offset + run * 2 + 1] + 1u;
            if (filled + count > BLOCKS_PER_LAYER) return nullptr;
            std::fill_n(layer + filled, count, static_cast<Block>(in[offset + run * 2]));
            filled += count;
        }
        if (runs != 0 && filled != BLOCKS_PER_LAYER) return nullptr;
        offset += size;
    }
    return offset == length ? Section::fromBlocks(blocks) : nullptr;

}

void ChunkCompression::encodeColumn(const ColumnBlocks& column, std::vector<uint8_t>& out) {
    uint8_t body[MAX_BODY_SIZE];
    for (const SectionPtr& section : column.sections) {
        const uint16_t length = static_cast<uint16_t>(encodeSection(*section, body));
        out.push_back(static_cast<uint8_t>(length & 0xFF));
        out.push_back(static_cast<uint8_t>(length >> 8));
        out.insert(out.end(), body, body + length);
    }
}

bool ChunkCompression::decodeColumn(const uint8_t* in, size_t length, ColumnBlocks& column) {
    size_t offset = 0;
    for (SectionPtr& section : column.sections) {
        if (length - offset < 2) return false;
        const size_t sectionLength = in[offset] | in[offset + 1] << 8;
        offset += 2;
        if (length - offset < sectionLength) return false;
        section = decodeSection(in + offset, sectionLength);
        if (!section) return false;
        offset += sectionLength;
    }
    return offset == length;
}
