#pragma once

#include <enet/enet.h>

#include <iostream>
#include <thread>
#include <mutex>
#include <atomic>
#include <queue>
#include <string>
#include <World.hpp>
#include <PacketType.hpp>
#include <ankerl/unordered_dense.h>
#include <Player.hpp>
#include <PhysicsEngine.hpp>
#include <chrono>
#include <fstream>

struct ServerOptions {
    uint16_t port = 1234;
    int seed = 67;
    bool readsConsole = true;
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
        void handlePacket(ENetEvent& event);
        void editBlock(ENetPeer* author, glm::ivec3 position, Block block);
        void sendUnloadChunkColumnPacket(ENetPeer* peer, glm::ivec2 chunkColumnPos);

        // Players. ENet keeps the id of each player with the connection (peer->data).
        ankerl::unordered_dense::map<PlayerId, Player> players;
        PlayerId nextPlayerId = 1; // never reused, so late results cannot reach the wrong player
        static PlayerId idOf(const ENetPeer* peer) { return static_cast<PlayerId>(reinterpret_cast<uintptr_t>(peer->data)); }
        void addPlayer(ENetPeer* peer);
        void removePlayer(ENetPeer* peer);

        // The parts of a tick
        std::chrono::steady_clock::duration receivePacketsUntil(std::chrono::steady_clock::time_point end);
        void handleEvent(ENetEvent& event);
        void updateStreaming(PlayerId id, Player& player);
        void sendColumns();
        void runConsoleCommands();

        // Console input handling

        std::thread consoleThread;
        std::queue<std::string> commandQueue;
        std::mutex commandMutex;

        void consoleInput();

        // World and streaming
        static constexpr int MAX_COLUMNS_REQUESTED_PER_TICK = 50; // per player
        const std::vector<glm::ivec2> streamOffsets = ChunkMath::columnsInRadius(WorldConfig::STREAM_RADIUS);
        World world;

};
