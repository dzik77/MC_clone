#pragma once

#include <enet/enet.h>

#include <iostream>
#include <thread>
#include <mutex>
#include <atomic>
#include <queue>
#include <random>
#include <string>
#include <WaterFlow.hpp>
#include <World.hpp>
#include <Weather.hpp>
#include <WorldSave.hpp>
#include <PacketType.hpp>
#include <ankerl/unordered_dense.h>
#include <Player.hpp>
#include <PhysicsEngine.hpp>
#include <Creatures.hpp>
#include <chrono>
#include <fstream>

struct ServerOptions {
    uint16_t port = 1234;
    int seed = 67;                  // only for a new world, an existing one keeps its seed
    std::string worldFolder;        // empty means that nothing is saved
    int loginSeconds = 10;          // who has not logged in by then is disconnected
    bool checksReach = true;        // tests switch it off to edit everywhere
    bool readsConsole = true;
    bool stopsWithConsole = false; // save and stop when nobody can write to the console any more
    std::string bindAddress;        // only for connections to this address of the computer; empty means all
    GameMode defaultMode = GameMode::CREATIVE; // for players who are new in this world
    bool canChangeMode = true;      // players may switch between survival and creative
    bool hasCreatures = false;
    int onlyCreature = 0;           // the number of an EntityType, for tests: no other kind appears
    bool hasStrangers = false;      // something may be there in the quiet places
    int strangerRate = 1;           // how many times as often, for tests
    DimensionId startDimension = Dimension::NORMAL; // of players who are new in this world
    int growthSpeed = 1;            // of wheat, for tests
    int64_t fixedTime = -1;         // stops the sun, in ticks; negative lets it move
    int fixedRain = -1;             // 0 to 100 percent keeps the weather as it is; negative lets it change
    std::optional<glm::ivec2> spawn; // x and z where new players start, empty means a friendly place
    std::string metricsFile; // written on shutdown, empty means none
};

// Owns the true state of the game. Everything happens in ticks on the main thread; only terrain is
// generated in the background.
class Server{
    public:

        explicit Server(const ServerOptions& options);
        ~Server();
        void run();
        void stop() { running = false; } // safe to call from a signal handler

    private:

        // Server constants
        static constexpr int TARGET_TPS = 60; // Target ticks per second
        static constexpr std::chrono::nanoseconds TICK_DURATION{1'000'000'000 / TARGET_TPS};

        ServerOptions options;
        std::atomic<bool> running{true};

        // Collected for the metrics file
        std::vector<double> tickMilliseconds;
        uint64_t columnsSent = 0;
        uint64_t columnBytesSent = 0;
        void writeMetrics() const;

        // networking
        ENetHost* server;
        ENetAddress address;
        void handlePacket(ENetPeer* peer, const uint8_t* data, size_t length);
        static bool isInsideWorld(glm::vec3 position);
        void handleLogin(ENetPeer* peer, const uint8_t* data, size_t length);
        void rejectLogin(ENetPeer* peer, const std::string& reason);
        void handleMove(Player& player, const PlayerMovePacket& packet);
        void followFlight(Player& player, glm::vec3 target) const;
        // Empty when the player may do this, otherwise the reason against it.
        std::string checkEdit(const Player& player, glm::ivec3 position, Block block) const;
        void editBlock(PlayerId authorId, glm::ivec3 position, Block block, uint8_t teleportCount);
        void changeBlock(DimensionId dimension, glm::ivec3 position, Block block); // and tells everybody who can see it
        void breakBlock(DimensionId dimension, glm::ivec3 position, Item tool, bool dropsItems);
        void handleInventoryPacket(PlayerId id, Player& player, const uint8_t* data, size_t length);
        void attack(PlayerId id, Player& player, EntityId target);
        void hurtPlayer(Player& player, float damage);
        void teleport(PlayerId id, Player& player, DimensionId dimension, glm::vec3 position, float yaw, float pitch);
        void usePortal(PlayerId id, Player& player);
        void leaveColumns(PlayerId id, Player& player);
        template <typename Packet>
        static void send(ENetPeer* peer, const Packet& packet) { sendBytes(peer, 0, &packet, sizeof(Packet), ENET_PACKET_FLAG_RELIABLE); }
        static void sendBytes(ENetPeer* peer, int channel, const void* data, size_t length, uint32_t flags);
        void sendUnloadChunkColumnPacket(ENetPeer* peer, glm::ivec2 chunkColumnPos);

        // Players that have logged in. ENet keeps the id with the connection (peer->data), 0 before the login.
        ankerl::unordered_dense::map<PlayerId, Player> players;
        ankerl::unordered_dense::map<ENetPeer*, uint32_t> loginDeadlines; // in ticks, for connections without a player
        void dropSilentConnections();
        EntityId nextEntityId = 1; // never reused, so late results cannot reach the wrong player
        static PlayerId idOf(const ENetPeer* peer) { return static_cast<PlayerId>(reinterpret_cast<uintptr_t>(peer->data)); }
        void addPlayer(ENetPeer* peer, const std::string& name);
        void removePlayer(ENetPeer* peer);

        // The parts of a tick
        std::chrono::steady_clock::duration receivePacketsUntil(std::chrono::steady_clock::time_point end);
        void handleEvent(ENetEvent& event);
        static void adaptToLine(Player& player);
        void updateStreaming(PlayerId id, Player& player);
        void sendColumns();
        void sendEntities();
        void updateCreatures();
        void updateWater();
        void growPlants();
        void growSapling(DimensionId dimension, glm::ivec3 place, Block sapling);
        std::minstd_rand random{std::random_device{}()};
        // ServerChat.cpp
        void sendChat(ENetPeer* peer, const std::string& sender, const std::string& text);
        void announce(const std::string& sender, const std::string& text); // to everybody
        void handleChat(PlayerId id, Player& player, const uint8_t* data, size_t length);
        void runPlayerCommand(PlayerId id, Player& player, const std::string& command);
        void sendWorldTime(Player& player);
        void useBucket(Player& player, glm::ivec3 position, Item meant);
        // Alive, near enough, and the player has been sent this place
        bool canTouch(const Player& player, glm::ivec3 position) const;
        void useBlock(Player& player, glm::ivec3 position);
        void useBed(Player& player, glm::ivec3 position);
        void useDoor(Player& player, glm::ivec3 position);
        // Alive players whose body reaches into this block
        bool isSomebodyIn(DimensionId dimension, glm::ivec3 position) const;
        void updateSleep(); // morning comes when everybody is in bed
        void moveTimeTo(float partOfDay);
        std::array<WaterFlow, Dimension::COUNT> waterFlows;
        void updatePlayer(PlayerId id, Player& player);
        void sendPlayerChanges(Player& player);
        void savePlayersAndWorld();
        void runConsoleCommands();

        // Console input handling

        std::thread consoleThread;
        std::queue<std::string> commandQueue;
        std::mutex commandMutex;

        void consoleInput();

        // World and streaming
        static constexpr int MAX_COLUMNS_REQUESTED_PER_TICK = 50; // per player
        const std::vector<glm::ivec2> streamOffsets = ChunkMath::columnsInRadius(WorldConfig::STREAM_RADIUS);
        WorldSave save;
        // After save: they stop before it. The quiet places begin to exist when the first player enters.
        std::array<std::unique_ptr<World>, Dimension::COUNT> worlds;
        World& worldOf(DimensionId dimension);
        std::array<World*, Dimension::COUNT> getWorlds() const { return {worlds[0].get(), worlds[1].get(), worlds[2].get(), worlds[3].get()}; }
        World& worldOf(const Player& player) { return worldOf(player.dimension); }
        const World& worldOf(const Player& player) const { return *worlds[player.dimension]; }

        Creatures creatures;

        uint32_t currentTick = 0;
        float getRain() const { return options.fixedRain >= 0 ? static_cast<float>(options.fixedRain) / 100.0f : Weather::rain(save.getSeed(), static_cast<double>(save.worldTime)); }
        double getTime() const { return options.fixedTime >= 0 ? static_cast<double>(options.fixedTime) : static_cast<double>(save.worldTime); }
        static constexpr uint32_t TICKS_BETWEEN_ENTITY_STATES = 3;
        static constexpr uint32_t TICKS_BETWEEN_WATER_STEPS = 10;
        static constexpr uint32_t TICKS_BETWEEN_SAVES = 10 * TARGET_TPS;
        // Pieces of packets waiting for one player. A column is about three.
        static constexpr uint32_t SMALLEST_WINDOW = 8 * 1024, LARGEST_WINDOW = ENET_PROTOCOL_MAXIMUM_WINDOW_SIZE, WINDOW_GROWTH = 1024; // bytes
        static constexpr uint32_t TICKS_BETWEEN_LINE_CHECKS = 15, MOST_PERCENT_LOST = 5, MOST_LOST = 2;
        static constexpr size_t PAUSE_QUEUED_COMMANDS = 1000, LEAST_QUEUED_COMMANDS = 100, MAX_QUEUED_COMMANDS = 50000;
        static constexpr float ENTITY_VIEW_DISTANCE = 160.0f; // blocks

};
