#pragma once
#include <Section.hpp>
#include <array>

// The blocks of one column: 16 sections from bottom to top. Used by the client and the server.
// x and z are positions inside the column (0..15), y is the height in the world.
struct ColumnBlocks {

    std::array<SectionPtr, WorldConfig::CHUNK_COLUMN_HEIGHT> sections;

    ColumnBlocks() { sections.fill(Section::uniform(Block::AIR)); }

    Block get(int x, int y, int z) const {
        return sections[y / Section::SIZE]->get(x, y % Section::SIZE, z);
    }
    void set(int x, int y, int z, Block block) {
        SectionPtr& section = sections[y / Section::SIZE];
        section = section->with(x, y % Section::SIZE, z, block);
    }
    size_t getMemoryBytes() const {
        size_t bytes = sizeof(ColumnBlocks);
        for (const auto& section : sections) {
            if (!section->isUniform()) bytes += section->getMemoryBytes(); // uniform ones are shared
        }
        return bytes;
    }
};
