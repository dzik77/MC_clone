#pragma once
#include <Block.hpp>
#include <EntityState.hpp>
#include <WorldConfig.hpp>

// The places one can be in. Each is a world of its own: with its own blocks, saved in its own folder,
// and players only see others who are in the same one. The normal world is the first; the quiet places
// follow. They should have people in them, and do not.
namespace Dimension {

    constexpr DimensionId NORMAL = 0;
    constexpr DimensionId OFFICES = 1; // endless yellow rooms
    constexpr DimensionId POOLS = 2;   // white tiles and still water
    constexpr DimensionId STREET = 3;  // the same house again and again, at dusk
    constexpr DimensionId COUNT = 4;

    constexpr bool isQuiet(DimensionId dimension) { return dimension != NORMAL; }

    // How many columns around a player are loaded. The quiet places end in the fog long before that.
    constexpr int streamRadius(DimensionId dimension) {
        constexpr int RADIUS[COUNT] = {WorldConfig::STREAM_RADIUS, 8, 9, 13};
        return RADIUS[dimension];
    }

    // In all quiet places the floor has the same height, so everybody who arrives stands on it.
    constexpr int QUIET_FLOOR = 64;

    // Where a block leads that one can walk into. Daylight always leads home, cold light deeper in.
    constexpr DimensionId behind(DimensionId from, Block portal) {
        if (from == NORMAL) return OFFICES;
        if (portal == Block::DAYLIGHT_DOOR) return NORMAL;
        return from == OFFICES ? POOLS : from == POOLS ? STREET : OFFICES;
    }

}

// How often a player wants to meet something in the quiet places.
enum class Creepiness : uint8_t { OFF, RARE, NORMAL };
