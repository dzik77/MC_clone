#pragma once
#include <optional>
#include <ankerl/unordered_dense.h>
#include <enet/enet.h>
#include <glm/glm.hpp>
#include <hash.hpp>
#include <Dimension.hpp>
#include <EntityState.hpp>
#include <Inventory.hpp>
#include <cstdint>
#include <string>

struct Player {
    ENetPeer* peer = nullptr;
    std::string name;
    glm::vec3 position{0.0f};
    float yaw = 0.0f, pitch = 0.0f;
    bool onGround = false;
    DimensionId dimension = Dimension::NORMAL;
    glm::vec3 wayBack{0.0f}; // see PlayerRecord
    std::optional<glm::vec3> enteredPortal; // where a move of this tick went into a door
    Creepiness creepiness = Creepiness::RARE;
    uint32_t lastProcessedInputSequenceID = 0;
    uint32_t packetsLost = 0, packetsSent = 0; // when the line was looked at last, see Server::adaptToLine
    int packetsThisTick = 0, movesThisTick = 0;
    uint8_t teleportCount = 0; // moves with another count are from before the last teleport

    GameMode mode = GameMode::SURVIVAL;
    Inventory inventory;
    uint8_t selectedSlot = 0;
    Item heldItem() const { return inventory.slots[selectedSlot].item; }

    static constexpr float FULL_HEALTH = 20.0f;
    float health = FULL_HEALTH;
    bool isAlive() const { return health > 0.0f; }
    uint32_t lastHurtTick = 0, lastAttackTick = 0, lastDropTick = 0;
    uint32_t chatUsedUntil = 0; // each line uses up a second
    // In bed until they move, are hurt or it gets light
    std::optional<glm::vec3> liesAt;
    uint32_t liesSinceTick = 0, lastBedTick = 0, lastDoorTick = 0;
    uint32_t nextBedLineTick = 0; // the others are not told more often than this
    float highestFall = 0.0f;  // where the current fall began
    int ticksUnderWater = 0;
    bool isNew = true;
    bool hasInventoryChanged = true, hasStatusChanged = true; // sent at the end of the tick

    // Digging takes time. The server remembers the start and checks the end.
    glm::ivec3 digPosition{0};
    uint32_t digStartTick = 0;
    bool isDigging = false;

    // The entities this player has been told about
    ankerl::unordered_dense::set<EntityId> knownEntities;

    // Streaming. The server walks through the columns around the player from near to far, a few per
    // tick, and starts over when the player enters another column.
    ankerl::unordered_dense::set<glm::ivec2, IVec2Hash> loadedChunkColumns;
    glm::ivec2 streamCenter{0, 0};
    size_t nextStreamOffset = 0;
    bool isStreaming = false; // false until the first scan
};
