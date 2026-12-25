#pragma once
#include <Section.hpp>
#include <WorldGeneration/Face.hpp>
#include <array>
#include <cstdint>
#include <vector>

// A section and the 26 around it. A corner of a face is shaded by blocks that can lie in any of them.
// Sections that are not loaded are null and count as air.
struct SectionNeighbourhood {
    std::array<SectionPtr, 27> sections;

    // Offsets from -1 to 1, (0, 0, 0) is the section itself.
    SectionPtr& at(int dx, int dy, int dz) { return sections[(dy + 1) * 9 + (dz + 1) * 3 + dx + 1]; }
    const SectionPtr& at(int dx, int dy, int dz) const { return sections[(dy + 1) * 9 + (dz + 1) * 3 + dx + 1]; }
};

struct SectionMesh {
    std::vector<Face> opaque, transparent; // sorted by direction
};

// Finds the visible faces of a section and how dark each of their corners is. Reads nothing but its argument, so it
// can run on any thread.
SectionMesh meshSection(const SectionNeighbourhood& neighbourhood);
