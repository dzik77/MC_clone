#pragma once
#include <cstdint>
#include <cstring>
#include <optional>
#include <WorldConfig.hpp>
#include <Block.hpp>
#include <EntityState.hpp>
#include <glm/glm.hpp>

// Goes up with every change to the messages below. The server refuses clients with another number,
// because the two would misread each other.
constexpr uint16_t PROTOCOL_VERSION = 2;

enum class PacketType : uint8_t {
    Chunk = 1,
    PlayerMove = 3,
    ServerAuthoritativeState = 4,
    PlaceBlock = 5,
    DestroyBlock = 6,
    BlockUpdate = 7,
    UnloadChunkColumn = 9,
    // Login: uint16_t protocol version, string name. Must be the first packet of a client.
    Login = 10,
    LoginAccepted = 11,
    // LoginRejected: string with the reason, written for the player to read.
    LoginRejected = 12,
    // EntitySpawn: EntityId, EntityType, string name. Comes before the first state of an entity.
    EntitySpawn = 13,
    EntityDespawn = 14,
    // EntityStates: DimensionId, uint32_t server tick, then as many EntityState as fit.
    EntityStates = 15
};

// The structs below are sent byte for byte. Their members are arranged so that every number starts at
// a multiple of its own size. The compiler then adds no hidden gaps, which would contain random bytes;
// where one is needed it is written down as `unused`. The sizes are checked at the end.
//
// The first byte is always the type. Channel 0 carries what must arrive (chunks, edits, corrections),
// channel 1 what may get lost because a newer one follows (moves, positions of entities).

// A whole column. After the header come its 16 sections from bottom to top, each as a uint16_t
// length and that many bytes (see ChunkCompression::encodeColumn).
struct ChunkPacketHeader {
    const PacketType type = PacketType::Chunk;
    uint8_t unused[3] = {};
    int32_t x,z;
};
struct PlayerMovePacket {
    const PacketType type = PacketType::PlayerMove;
    uint8_t unused[3] = {};
    uint32_t sequenceID;
    glm::vec3 position;
    float yaw, pitch;
};
struct ServerAuthoritativeStatePacket {
    const PacketType type = PacketType::ServerAuthoritativeState;
    bool wasRejected;
    uint8_t unused[2] = {};
    uint32_t lastProcessedInputSequenceID;
    glm::vec3 truePosition;
};
struct PlaceBlockPacket {
    const PacketType type = PacketType::PlaceBlock;
    Block block;
    uint8_t unused[2] = {};
    glm::ivec3 position;
};
struct DestroyBlockPacket {
    const PacketType type = PacketType::DestroyBlock;
    uint8_t unused[3] = {};
    glm::ivec3 position;
};
struct BlockUpdatePacket {
    const PacketType type = PacketType::BlockUpdate;
    Block block;
    uint8_t unused[2] = {};
    glm::ivec3 position;
};
struct LoginAcceptedPacket {
    const PacketType type = PacketType::LoginAccepted;
    DimensionId dimension;
    uint8_t unused[2] = {};
    EntityId playerId;
    glm::vec3 position;
    float yaw, pitch;
};
struct EntityDespawnPacket {
    const PacketType type = PacketType::EntityDespawn;
    uint8_t unused[3] = {};
    EntityId id;
};
struct UnloadChunkColumnPacket {
    const PacketType type = PacketType::UnloadChunkColumn;
    uint8_t unused[3] = {};
    int32_t chunkColumnX;
    int32_t chunkColumnZ;
};
static_assert(sizeof(ChunkPacketHeader) == 12 && sizeof(PlayerMovePacket) == 28 && sizeof(ServerAuthoritativeStatePacket) == 20
              && sizeof(PlaceBlockPacket) == 16 && sizeof(DestroyBlockPacket) == 16 && sizeof(BlockUpdatePacket) == 16
              && sizeof(LoginAcceptedPacket) == 28 && sizeof(EntityDespawnPacket) == 8 && sizeof(UnloadChunkColumnPacket) == 12,
              "A packet has a hidden gap");

// Copies a packet out of received bytes. Empty when the length does not fit, so that nothing is ever
// read past the end of what was sent.
template <typename Packet>
std::optional<Packet> readPacket(const uint8_t* data, size_t length) {
    if (length != sizeof(Packet)) return std::nullopt;
    Packet packet;
    std::memcpy(static_cast<void*>(&packet), data, sizeof(Packet));
    return packet;
}
