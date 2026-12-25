#pragma once
#include <ColumnBlocks.hpp>
#include <cstddef>
#include <cstdint>
#include <vector>

// How a section looks on its way through the network. The server encodes, the client decodes.
//
//   uint8_t isUniform
//   if isUniform: Block                                     the whole section is one block
//   else, for each of the 16 layers from bottom to top:
//       uint8_t runs                                        0: every block follows, row by row, x fastest
//       runs times: Block, uint8_t length - 1               otherwise: so many equal blocks in a row
//
// Rock with ores and caves is mostly long runs. This is about a fifth of the size of plain blocks.
namespace ChunkCompression {

    constexpr int BLOCKS_PER_LAYER = Section::SIZE * Section::SIZE;
    // Worst case: the first flag, and for each layer the number of runs and all its blocks
    constexpr size_t MAX_BODY_SIZE = 1 + Section::SIZE * (1 + BLOCKS_PER_LAYER);

    // out needs room for MAX_BODY_SIZE bytes. Returns the number of bytes written.
    size_t encodeSection(const Section& section, uint8_t* out);

    // Returns nullptr when the data is cut off or too long, and never reads past its end.
    SectionPtr decodeSection(const uint8_t* in, size_t length);

    // All sections of a column behind each other, each with its length in front. Appends to out.
    void encodeColumn(const ColumnBlocks& column, std::vector<uint8_t>& out);
    // Returns false when anything is wrong with the data.
    bool decodeColumn(const uint8_t* in, size_t length, ColumnBlocks& column);

}
