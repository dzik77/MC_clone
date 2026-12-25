#pragma once
#include <cstdint>
#include <WorldConfig.hpp>
#include <Block.hpp>
#include <glm/glm.hpp>

enum class PacketType : uint8_t {
    Chunk = 1,
    RequestChunk = 2,
    PlayerMove = 3,
    ServerAuthoritativeState = 4,
    PlaceBlock = 5,
    DestroyBlock = 6,
    BlockUpdate = 7,
    PlayerInitialPosition = 8,
    UnloadChunkColumn = 9
};

// The structs below are sent byte for byte, so they are packed: no hidden gaps between members.
// The first byte is always the type. Channel 0 carries what must arrive (chunks, edits,
// corrections), channel 1 what may get lost because a newer one follows (moves).
#pragma pack(push, 1)

// In-memory, fully decompressed representation of one vertical chunk (used internally by the
// received-chunks queue and world loading code). This is NOT the wire format anymore -- see
// ChunkPacketHeader + ChunkCompression.hpp for the compressed bytes actually sent over the network.
struct ChunkPacket {
    const PacketType type = PacketType::Chunk;
    int32_t x,y,z;
    Block chunkBlocks[WorldConfig::CHUNK_SIZE * WorldConfig::CHUNK_COLUMN_HEIGHT * WorldConfig::CHUNK_SIZE];
};

// Fixed-size header sent on the wire for PacketType::Chunk, immediately followed by a
// variable-length compressed body (see ChunkCompression::encodeChunk/decodeChunk).
struct ChunkPacketHeader {
    const PacketType type = PacketType::Chunk;
    int32_t x,y,z;
};
struct PlayerMovePacket {
    const PacketType type = PacketType::PlayerMove;
    uint32_t sequenceID;
    glm::vec3 position;
};
struct ServerAuthoritativeStatePacket {
    const PacketType type = PacketType::ServerAuthoritativeState;
    uint32_t lastProcessedInputSequenceID;
    glm::vec3 truePosition;
    bool wasRejected;
};
struct PlaceBlockPacket {
    const PacketType type = PacketType::PlaceBlock;
    glm::ivec3 position;
    Block block;
};
struct DestroyBlockPacket {
    const PacketType type = PacketType::DestroyBlock;
    glm::ivec3 position;
};
struct BlockUpdatePacket {
    const PacketType type = PacketType::BlockUpdate;
    glm::ivec3 position;
    Block block;
};
struct PlayerInitialPositionPacket {
    const PacketType type = PacketType::PlayerInitialPosition;
    glm::vec3 initialPosition;
};
struct UnloadChunkColumnPacket {
    const PacketType type = PacketType::UnloadChunkColumn;
    int32_t chunkColumnX;
    int32_t chunkColumnZ;
};

#pragma pack(pop)