#pragma once
#include <ankerl/unordered_dense.h>
#include <enet/enet.h>
#include <glm/glm.hpp>
#include <hash.hpp>
#include <EntityState.hpp>
#include <cstdint>
#include <string>

struct Player {
    ENetPeer* peer = nullptr;
    std::string name;
    glm::vec3 position{0.0f};
    float yaw = 0.0f, pitch = 0.0f;
    bool onGround = false;
    DimensionId dimension = 0;
    uint32_t lastProcessedInputSequenceID = 0;
    int packetsThisTick = 0;

    // The entities this player has been told about
    ankerl::unordered_dense::set<EntityId> knownEntities;

    // Streaming. The server walks through the columns around the player from near to far, a few per
    // tick, and starts over when the player enters another column.
    ankerl::unordered_dense::set<glm::ivec2, IVec2Hash> loadedChunkColumns;
    glm::ivec2 streamCenter{0, 0};
    size_t nextStreamOffset = 0;
    bool isStreaming = false; // false until the first scan
};
