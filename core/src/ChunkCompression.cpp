#include <ChunkCompression.hpp>
#include <algorithm>
#include <cstring>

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
        const bool isLayerUniform = std::all_of(layer, layer + BLOCKS_PER_LAYER, [layer](Block block) { return block == layer[0]; });
        out[offset++] = isLayerUniform;
        const size_t count = isLayerUniform ? 1 : BLOCKS_PER_LAYER;
        std::memcpy(out + offset, layer, count);
        offset += count;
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
        const bool isLayerUniform = in[offset++];
        const size_t count = isLayerUniform ? 1 : BLOCKS_PER_LAYER;
        if (length - offset < count) return nullptr;
        Block* layer = &blocks[Section::index(0, y, 0)];
        if (isLayerUniform) std::fill(layer, layer + BLOCKS_PER_LAYER, static_cast<Block>(in[offset]));
        else std::memcpy(layer, in + offset, count);
        offset += count;
    }
    return offset == length ? Section::fromBlocks(blocks) : nullptr;

}
