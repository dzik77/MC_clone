#pragma once
#include <Biome.hpp>
#include <cstdint>
#include <cstring>
#include <optional>
#include <WorldConfig.hpp>
#include <Block.hpp>
#include <Dimension.hpp>
#include <EntityState.hpp>
#include <Inventory.hpp>
#include <glm/glm.hpp>

// Goes up with every change to the messages below. The server refuses clients with another number,
// because the two would misread each other.
constexpr uint16_t PROTOCOL_VERSION = 15;
constexpr size_t MAX_CHAT_LENGTH = 200; // bytes

// When ENet gives up on a connection. While the world loads over a slow line, single packets get lost again and
// again and wait longer each time. The usual limits (32 attempts, 5 and 30 seconds) cut such players off.
constexpr uint32_t PEER_TIMEOUT_LIMIT = 128, PEER_TIMEOUT_MIN = 10'000, PEER_TIMEOUT_MAX = 60'000; // times in milliseconds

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
    EntityStates = 15,
    // From the client. The server answers changes with InventoryState.
    SelectSlot = 16,
    MoveItems = 17,
    Craft = 18,
    TakeCreative = 19,
    SetGameMode = 20,
    StartDigging = 21, // DestroyBlock follows when the time is up
    Attack = 22,
    UseItem = 23, // eat what is in the hand
    DropItem = 24,
    Respawn = 25,
    FarTileRequest = 26, // answered with FarTile
    SetCreepiness = 27,
    UseBucket = 28, // fill or empty the one in the hand
    Chat = 29, // string text, a command if it begins with /
    UseBlock = 30, // sleep in a bed, open a door
    // From the server
    InventoryState = 32,
    PlayerStatus = 33,
    Teleport = 34,
    WorldTime = 35,
    FarTile = 36, // see FarTerrain.hpp
    ChatLine = 37 // string name of the player, empty if the server itself speaks, string text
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
    ColumnClimate climate;
};
struct PlayerMovePacket {
    const PacketType type = PacketType::PlayerMove;
    uint8_t teleportCount = 0; // of the last Teleport the client has followed
    uint8_t unused[2] = {};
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
    uint8_t teleportCount = 0; // as in PlayerMovePacket: a late click must not change the place behind a door
    uint8_t unused = 0;
    glm::ivec3 position;
};
struct DestroyBlockPacket {
    const PacketType type = PacketType::DestroyBlock;
    uint8_t teleportCount = 0;
    uint8_t unused[2] = {};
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
struct SelectSlotPacket {
    const PacketType type = PacketType::SelectSlot;
    uint8_t slot;
};
struct MoveItemsPacket {
    const PacketType type = PacketType::MoveItems;
    uint8_t from, to, count;
};
struct CraftPacket {
    const PacketType type = PacketType::Craft;
    uint8_t unused = 0;
    uint16_t recipe;
};
// Creative mode: puts a full stack into a slot. Item::NONE empties the slot.
struct TakeCreativePacket {
    const PacketType type = PacketType::TakeCreative;
    uint8_t slot;
    Item item;
};
struct SetGameModePacket {
    const PacketType type = PacketType::SetGameMode;
    GameMode mode;
};
struct StartDiggingPacket {
    const PacketType type = PacketType::StartDigging;
    uint8_t teleportCount = 0;
    uint8_t unused[2] = {};
    glm::ivec3 position;
};
struct AttackPacket {
    const PacketType type = PacketType::Attack;
    uint8_t unused[3] = {};
    EntityId target;
};
struct UseItemPacket { const PacketType type = PacketType::UseItem; };
struct UseBucketPacket {
    const PacketType type = PacketType::UseBucket;
    uint8_t teleportCount = 0;
    Item item = Item::NONE; // the bucket the player had in the hand, full or empty
    glm::ivec3 position;    // of the water, or of the place for it
};
struct UseBlockPacket {
    const PacketType type = PacketType::UseBlock;
    uint8_t teleportCount = 0;
    uint8_t unused[2] = {};
    glm::ivec3 position;
};
struct DropItemPacket {
    const PacketType type = PacketType::DropItem;
    uint8_t slot, count;
};
struct RespawnPacket { const PacketType type = PacketType::Respawn; };

struct InventoryStatePacket {
    const PacketType type = PacketType::InventoryState;
    uint8_t selectedSlot;
    uint8_t unused[2] = {};
    Inventory inventory;
};
struct PlayerStatusPacket {
    const PacketType type = PacketType::PlayerStatus;
    GameMode mode;
    uint8_t health; // 0 to 20, at 0 the player has to respawn
    uint8_t unused = 0;
};
// The server puts the player somewhere else. Moves from before are ignored: they carry the old count.
struct TeleportPacket {
    const PacketType type = PacketType::Teleport;
    uint8_t teleportCount;
    DimensionId dimension;
    uint8_t unused = 0;
    glm::vec3 position;
    float yaw, pitch;
};
struct WorldTimePacket {
    const PacketType type = PacketType::WorldTime;
    uint8_t rain = 0; // how hard it rains, 0 to 255
    uint8_t unused[2] = {};
    uint32_t time; // ticks since the first morning
};
struct SetCreepinessPacket {
    const PacketType type = PacketType::SetCreepiness;
    Creepiness creepiness;
};
struct FarTileRequestPacket {
    const PacketType type = PacketType::FarTileRequest;
    uint8_t level;
    uint8_t unused[2] = {};
    int32_t x, z;
};
struct FarTilePacketHeader {
    const PacketType type = PacketType::FarTile;
    uint8_t level;
    uint8_t unused[2] = {};
    int32_t x, z;
};
static_assert(sizeof(SetCreepinessPacket) == 2 && sizeof(FarTileRequestPacket) == 12 && sizeof(FarTilePacketHeader) == 12, "A packet has a hidden gap");
static_assert(sizeof(SelectSlotPacket) == 2 && sizeof(MoveItemsPacket) == 4 && sizeof(CraftPacket) == 4 && sizeof(TakeCreativePacket) == 4
              && sizeof(SetGameModePacket) == 2 && sizeof(StartDiggingPacket) == 16 && sizeof(AttackPacket) == 8 && sizeof(UseItemPacket) == 1
              && sizeof(DropItemPacket) == 3 && sizeof(RespawnPacket) == 1 && sizeof(InventoryStatePacket) == 148
              && sizeof(PlayerStatusPacket) == 4 && sizeof(TeleportPacket) == 24 && sizeof(WorldTimePacket) == 8, "A packet has a hidden gap");
static_assert(sizeof(ChunkPacketHeader) == 24 && sizeof(PlayerMovePacket) == 28 && sizeof(ServerAuthoritativeStatePacket) == 20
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
