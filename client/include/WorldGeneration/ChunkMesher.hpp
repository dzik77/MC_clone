#pragma once
#include <Section.hpp>
#include <WorldGeneration/Face.hpp>
#include <WorldGeneration/SectionLight.hpp>
#include <array>
#include <cstdint>
#include <vector>

// Through which sides of a section one can look, coming in through another one. For each side, a bit per
// side (numbered like Direction). Rock in between closes the way, and what is only behind closed ways
// does not have to be drawn.
using SectionExits = std::array<uint8_t, 6>;
constexpr SectionExits OPEN_SECTION = {0b111111, 0b111111, 0b111111, 0b111111, 0b111111, 0b111111};

struct SectionMesh {
    std::vector<Face> opaque, transparent; // sorted by direction
    SectionExits exits = OPEN_SECTION;
};

// Finds the visible faces of a section, how bright each of their corners is, and the exits. Reads nothing but its argument, so it
// can run on any thread.
SectionMesh meshSection(const SectionNeighbourhood& neighbourhood);
