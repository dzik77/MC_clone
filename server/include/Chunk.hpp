#pragma once
#include <ColumnBlocks.hpp>
#include <enet/enet.h>
#include <glm/glm.hpp>
#include <memory>

struct ChunkColumn{
    ColumnBlocks blocks;
    glm::ivec2 position;
};
struct ChunkToGenerate {
    int x;
    int z;
    ENetPeer* peer;
};
struct ChunkToSend {
    std::shared_ptr<ChunkColumn> chunkPacket;
    bool upload = false;
    ENetPeer* peer;
};