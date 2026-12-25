#pragma once
#include <Block.hpp>
#include <WorldConfig.hpp>
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

class Section;
using SectionPtr = std::shared_ptr<const Section>;

// The blocks of one 16x16x16 section, stored small.
//
// Most sections are only air or only stone. Those keep no per-block data at all, and all of them
// share one object per block type. A section with up to 16 different blocks stores a list of them
// (the palette) and 4 bits per block. Only more than that needs a full byte per block.
//
// A section never changes after it was built. An edit creates a new one with with(), and the column
// swaps its pointer. Another thread that still reads the old section is not disturbed, so meshing,
// compressing and saving need no lock.
class Section {
    public:

        static constexpr int SIZE = WorldConfig::CHUNK_SIZE;
        static constexpr int VOLUME = SIZE * SIZE * SIZE;

        // Layer by layer from the bottom, so that equal neighbours lie next to each other in memory.
        static constexpr int index(int x, int y, int z) { return (y * SIZE + z) * SIZE + x; }

        using Blocks = std::array<Block, VOLUME>;

        static SectionPtr uniform(Block block);
        static SectionPtr fromBlocks(const Blocks& blocks);

        Block get(int x, int y, int z) const { return getAt(index(x, y, z)); }
        SectionPtr with(int x, int y, int z, Block block) const;
        void copyTo(Blocks& blocks) const;

        bool isUniform() const { return bitsPerBlock == 0; }
        bool hasLamps() const { return containsLamps; } // any block that shines
        size_t getMemoryBytes() const { return sizeof(Section) + palette.capacity() + data.capacity(); }

    private:

        Block getAt(int i) const {
            if (bitsPerBlock == 0) return palette[0];
            if (bitsPerBlock == 4) return palette[(data[i >> 1] >> ((i & 1) * 4)) & 0xF];
            return static_cast<Block>(data[i]);
        }

        uint8_t bitsPerBlock = 0;   // 0, 4 or 8
        bool containsLamps = false;
        std::vector<Block> palette; // empty with 8 bits
        std::vector<uint8_t> data;
};
