#pragma once
#include <Item.hpp>
#include <cstdint>
#include <glm/glm.hpp>
#include <cmath>

// Everything that moves and is not a block. The server gives each one a number that is never reused.
using EntityId = uint32_t;
using DimensionId = uint8_t; // see Dimension.hpp

enum class EntityType : uint8_t {
    PLAYER = 0,
    ITEM = 1,   // lies on the ground, heldItem says what it is
    GRAZER = 2, // peaceful, eats grass
    GHOUL = 3,  // comes out at night
    // Only in the quiet places
    WATCHER = 4,     // moves when nobody looks, and is gone when somebody comes close
    LAMPLIGHTER = 5, // the lights go out around it
    DOUBLE = 6,      // looks like a player. The server says PLAYER to the clients, so they cannot tell.
    // More animals and monsters
    CLUCKER = 7,  // a small bird on the ground
    BRISTLER = 8, // lives in forests, peaceful until somebody hurts it
    SKITTER = 9,  // eight legs, fast, climbs walls
    FISH = 10,
    SETTLER = 11, // lives in a village
};

namespace EntityFlags {
    constexpr uint8_t ON_GROUND = 1 << 0;
    constexpr uint8_t HURT = 1 << 1; // has just lost health, drawn in red
}

// Where an entity is, 24 bytes. Sent 20 times per second for everything near a player.
struct EntityState {
    EntityId id;
    glm::vec3 position;
    int16_t packedYaw, packedPitch; // a full turn is 65536
    uint8_t flags;
    uint8_t unused = 0;
    Item heldItem = Item::NONE;

    // Turning on and on makes the angle grow without limit; only the part within one turn is sent.
    static int16_t packAngle(float degrees) {
        return static_cast<int16_t>(static_cast<uint16_t>(static_cast<int64_t>(std::lround(std::remainder(degrees, 360.0f) / 360.0f * 65536.0f))));
    }
    static float unpackAngle(int16_t packed) { return packed * 360.0f / 65536.0f; }
    float yaw() const { return unpackAngle(packedYaw); }
    float pitch() const { return unpackAngle(packedPitch); }
};
static_assert(sizeof(EntityState) == 24, "EntityState has a hidden gap");

// What players can hit. Of a stranger they only learn that there was nothing.
inline bool isLiving(EntityType type) {
    return type == EntityType::GRAZER || type == EntityType::GHOUL || (type >= EntityType::CLUCKER && type <= EntityType::SETTLER);
}

// Width and height in blocks. The server moves entities with this box, the client aims at it.
inline glm::vec2 sizeOf(EntityType type) {
    switch (type) {
        case EntityType::ITEM: return {0.25f, 0.25f};
        case EntityType::GRAZER: return {0.9f, 1.3f};
        case EntityType::CLUCKER: return {0.4f, 0.75f};
        case EntityType::BRISTLER: return {0.9f, 0.95f};
        case EntityType::SKITTER: return {0.95f, 0.75f}; // less than a block, or it would begin its life stuck in a wall
        case EntityType::FISH: return {0.35f, 0.35f};
        case EntityType::WATCHER: return {0.6f, 2.7f};
        case EntityType::LAMPLIGHTER: return {0.7f, 2.9f};
        default: return {0.6f, 1.8f};
    }
}
