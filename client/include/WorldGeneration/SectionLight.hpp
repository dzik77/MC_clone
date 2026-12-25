#pragma once
#include <ColumnBlocks.hpp>
#include <array>
#include <cstdint>
#include <memory>

// For each place of a column, the lowest height that the sky shines on directly. Water stops the direct
// light too, it gets darker with every block below the surface.
// Like a section it never changes: an edit makes a new one, so workers can go on reading the old one.
struct SkyHeights {
    std::array<uint16_t, Section::SIZE * Section::SIZE> lowest;

    static bool stopsSky(Block block) { return isOpaque(block) || isLiquid(block); }
    static uint16_t find(const ColumnBlocks& blocks, int x, int z);
    static std::shared_ptr<const SkyHeights> of(const ColumnBlocks& blocks);
};

// A section and everything around it that has an influence on its mesh: a corner of a face is shaded by
// blocks next to the section, and light reaches up to 15 blocks far.
// Sections that are not loaded are null and count as air.
struct SectionNeighbourhood {
    std::array<SectionPtr, 27> sections;
    std::array<std::shared_ptr<const SkyHeights>, 9> skyHeights; // null means open to the sky
    int height = 0; // of the section in the middle, counted in sections

    // Offsets from -1 to 1, (0, 0, 0) is the section itself.
    SectionPtr& at(int dx, int dy, int dz) { return sections[(dy + 1) * 9 + (dz + 1) * 3 + dx + 1]; }
    const SectionPtr& at(int dx, int dy, int dz) const { return sections[(dy + 1) * 9 + (dz + 1) * 3 + dx + 1]; }
};

// How bright it is in a section and one block around it.
//
// Two lights are kept apart, because only one of them changes with the time of day: sky light and the
// light of lamps, torches and lava. Both lose one step per block. Nothing is stored or passed on between
// sections: light reaches 15 blocks and a section is 16 wide, so the 27 sections around hold every lamp
// that matters, and any worker can work it out alone.
class SectionLight {
    public:

        explicit SectionLight(const SectionNeighbourhood& neighbourhood);

        // From -1 to 16 in each direction
        static constexpr int PADDED = Section::SIZE + 2;
        static constexpr int index(int x, int y, int z) { return ((y + 1) * PADDED + z + 1) * PADDED + x + 1; }

        // Sky light in the upper four bits, lamps in the lower four, each from 0 to 15
        uint8_t operator[](int index) const { return light[index]; }

    private:

        std::array<uint8_t, PADDED * PADDED * PADDED> light;
};
