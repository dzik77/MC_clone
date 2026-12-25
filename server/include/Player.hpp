#pragma once
#include <ankerl/unordered_dense.h>
#include <enet/enet.h>
#include <glm/glm.hpp>
#include <hash.hpp>
#include <cstdint>

struct Player {
    ENetPeer* peer = nullptr;
    glm::vec3 position{0.0f, 80.0f, 0.0f};
    uint32_t lastProcessedInputSequenceID = 0;

    // Streaming. The server walks through the columns around the player from near to far, a few per
    // tick, and starts over when the player enters another column.
    ankerl::unordered_dense::set<glm::ivec2, IVec2Hash> loadedChunkColumns;
    glm::ivec2 streamCenter{0, 0};
    size_t nextStreamOffset = 0;
    bool isStreaming = false; // false until the first scan
};
