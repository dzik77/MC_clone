#pragma once
#include <Game/PlayerState.hpp>
#include <ColumnBlocks.hpp>
#include <PacketType.hpp>
#include <FarTerrain.hpp>
#include <enet/enet.h>
#include <glm/glm.hpp>
#include <atomic>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

class Player;
class World;
class RemoteEntities;

// A column as it came from the network, waiting to be put into the world.
struct ReceivedColumn {
    glm::ivec2 position;
    ColumnBlocks blocks;
    ColumnClimate climate;
};

// One move that the server has not confirmed yet, with everything needed to repeat it.
struct SavedClientState {
    uint32_t sequenceID;
    uint8_t input;
    bool wasSimulated; // false when the free camera or the P key kept the player from walking
    float yaw, pitch;
    // After the move
    glm::vec3 predictedPosition;
    glm::vec3 velocity;
    bool onGround;
};

// The connection to the server.
//
// Moves are shown at once and sent afterwards. Each one is remembered until the server answers.
// If the server disagrees, the player goes back to the server's position and all newer moves are
// played again on top, so a correction does not swallow the keys pressed in the meantime.
//
// A thread keeps the connection busy between frames: it confirms what has arrived, so that the server
// can send more, and unpacks columns. The game itself only changes in pollEvents, on the main thread.
class Networking {

    public:

        Networking() = default;
        ~Networking();
        void initialize(Player& player, World& world, RemoteEntities& entities, PlayerState& state);
        void sendPlayerMovePacket(SavedClientState state);
        void sendPlaceBlockPacket(glm::ivec3 position, Block block);
        void sendDestroyBlockPacket(glm::ivec3 position);
        void sendSelectSlot(int slot);
        void sendMoveItems(int from, int to, int count);
        void sendCraft(int recipe);
        void sendTakeCreative(int slot, Item item);
        void sendSetGameMode(GameMode mode);
        void sendStartDigging(glm::ivec3 position);
        void sendAttack(EntityId target);
        void sendUseItem();
        void sendUseBucket(glm::ivec3 position, Item bucket);
        void sendUseBlock(glm::ivec3 position);
        void sendDropItem(int slot, int count);
        void sendChat(const std::string& text);
        // Around connectToServer, from another thread: allow it before that thread starts, and end it early.
        void allowConnecting() { isStopping = false; }
        void stopConnecting() { isStopping = true; }
        void sendRespawn();
        void sendCreepiness(Creepiness creepiness);
        void sendFarTileRequest(FarTerrain::Id id);
        enum class LoginResult { ACCEPTED, REFUSED, NO_ANSWER };
        // Connects and logs in. Waits a few seconds for the server at most.
        LoginResult connectToServer(const std::string& host, uint16_t port, const std::string& name);
        // Why the last login failed or the connection ended, for the player to read
        std::string getProblem() { std::lock_guard<std::mutex> lock(messagesMutex); return problem; }
        bool isConnected() const { return isServerThere; }
        void disconnect();
        // Applies everything that has arrived since the last call.
        void pollEvents();
        // How often the server disagreed with a move.
        int getCorrectionCount() const { return correctionCount; }

    private:

        std::atomic<bool> isStopping = false;
        struct Message {
            std::vector<uint8_t> bytes;
            std::optional<ReceivedColumn> column; // instead of the bytes
            std::shared_ptr<FarTerrain::Tile> farTile;
        };

        template <typename Packet>
        void send(const Packet& packet, int channel = 0, uint32_t flags = ENET_PACKET_FLAG_RELIABLE);
        void receiveInBackground();
        static std::optional<Message> unpack(const ENetPacket& packet);
        void handleMessage(Message& message);
        void handleEntities(const Message& message);
        void handleServerState(const ServerAuthoritativeStatePacket& serverState);

        std::mutex hostMutex; // ENet is not made for threads: protects client and serverPeer
        ENetHost* client = nullptr;
        ENetPeer* serverPeer = nullptr;

        std::mutex messagesMutex; // protects messages and problem
        std::string problem;
        std::vector<Message> messages;

        std::thread receiver;
        std::atomic<bool> isReceiving = false;
        std::atomic<bool> isServerThere = false;

        Player* player = nullptr;
        World* world = nullptr;
        RemoteEntities* entities = nullptr;
        PlayerState* state = nullptr;
        uint8_t teleportCount = 0;
        void handleTeleport(const TeleportPacket& teleport);
        int correctionCount = 0;
        uint32_t currentSequenceID = 1;
        uint32_t lastAnsweredSequenceID = 0;
        std::deque<SavedClientState> clientStateHistory;
        // If a rejection ever needs to replay more than this many buffered inputs (e.g. after a
        // network stall backs up clientStateHistory), replaying them all synchronously would stall
        // the main thread, so we snap to the server position and drop the backlog instead.
        static constexpr size_t MAX_CLIENT_STATE_HISTORY = 60;

};
