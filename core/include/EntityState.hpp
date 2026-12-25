#pragma once
#include <cstdint>
#include <glm/glm.hpp>
#include <cmath>

// Everything that moves and is not a block. The server gives each one a number that is never reused.
using EntityId = uint32_t;
using DimensionId = uint8_t; // 0 is the normal world; others follow in phase 7

enum class EntityType : uint8_t {
    PLAYER = 0,
};

namespace EntityFlags {
    constexpr uint8_t ON_GROUND = 1 << 0;
}

// Where an entity is, 24 bytes. Sent 20 times per second for everything near a player.
struct EntityState {
    EntityId id;
    glm::vec3 position;
    int16_t packedYaw, packedPitch; // a full turn is 65536
    uint8_t flags;
    uint8_t unused[3] = {};

    // Turning on and on makes the angle grow without limit; only the part within one turn is sent.
    static int16_t packAngle(float degrees) {
        return static_cast<int16_t>(static_cast<uint16_t>(static_cast<int64_t>(std::lround(std::remainder(degrees, 360.0f) / 360.0f * 65536.0f))));
    }
    static float unpackAngle(int16_t packed) { return packed * 360.0f / 65536.0f; }
    float yaw() const { return unpackAngle(packedYaw); }
    float pitch() const { return unpackAngle(packedPitch); }
};
static_assert(sizeof(EntityState) == 24, "EntityState has a hidden gap");
