// Headless players for load tests: they connect, walk around, and place and break blocks.
//
// A bot keeps no copy of the world. It asks for a small step from the last position the server
// confirmed and lets the server's own collision check decide how far it got. That is enough to
// exercise movement, chunk streaming and block edits without a second world per bot.

#include <enet/enet.h>
#include <ByteStream.hpp>
#include <CommandLine.hpp>
#include <PacketType.hpp>
#include <ProcessStats.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstring>
#include <iostream>
#include <random>
#include <thread>
#include <vector>

namespace {

    std::atomic<bool> running{true};

    constexpr float WALK_SPEED = 4.317f;   // blocks per second, same as a player
    constexpr float FALL_STEP = 0.4f;      // blocks per tick
    constexpr float JUMP_STEP = 0.45f;
    constexpr int TICKS_PER_SECOND = 60;

    struct Bot {
        // One socket per bot: the server tells players apart by address and port.
        ENetHost* host = nullptr;
        ENetPeer* peer = nullptr;
        std::mt19937 random;
        glm::vec3 position{0.0f, 200.0f, 0.0f};
        glm::vec3 lastPosition = position;
        float heading = 0.0f;
        uint32_t sequence = 1;
        int jumpTicksLeft = 0;
        int ticksUntilTurn = 0;
        int ticksUntilEdit = 0;
        int ticksSinceMove = 0;
        bool hasAnswer = true; // the server has told the result of the last move
        bool hasPlacedBlock = false;
        glm::ivec3 placedBlock{0};
        bool isConnected = false;
        std::string name;
        uint64_t statesReceived = 0;
        uint64_t bytesReceived = 0;
        uint64_t chunksReceived = 0;
    };

    template <typename Packet>
    void send(Bot& bot, const Packet& packet, int channel, uint32_t flags) {
        enet_peer_send(bot.peer, channel, enet_packet_create(&packet, sizeof(packet), flags));
    }

    void move(Bot& bot) {
        std::uniform_real_distribution<float> angle(0.0f, 6.2831853f);
        if (bot.ticksUntilTurn-- <= 0) {
            bot.heading = angle(bot.random);
            bot.ticksUntilTurn = 120 + static_cast<int>(bot.random() % 240);
        }

        // The next step starts where the last one ended, so the bot has to know that first. If the answer
        // got lost, it goes on after a while. A longer wait makes a longer step.
        bot.ticksSinceMove++;
        if (!bot.hasAnswer && bot.ticksSinceMove < 15) return;
        const float stepLength = WALK_SPEED / TICKS_PER_SECOND * std::min(bot.ticksSinceMove, 4);
        const glm::vec3 step(std::cos(bot.heading) * stepLength, 0.0f, std::sin(bot.heading) * stepLength);

        // Standing still although we asked to walk means a block is in the way: jump over it.
        const glm::vec2 progress(bot.position.x - bot.lastPosition.x, bot.position.z - bot.lastPosition.z);
        if (bot.jumpTicksLeft == 0 && bot.hasAnswer && glm::length(progress) < 0.2f * WALK_SPEED / TICKS_PER_SECOND) bot.jumpTicksLeft = 6;
        bot.lastPosition = bot.position;
        bot.hasAnswer = false;
        bot.ticksSinceMove = 0;

        PlayerMovePacket packet;
        packet.sequenceID = bot.sequence++;
        packet.position = bot.position + step;
        packet.yaw = glm::degrees(bot.heading);
        packet.pitch = 0.0f;
        if (bot.jumpTicksLeft > 0) {
            packet.position.y += JUMP_STEP;
            bot.jumpTicksLeft--;
        } else {
            packet.position.y -= FALL_STEP;
        }
        send(bot, packet, 1, 0);
    }

    void editBlocks(Bot& bot) {
        if (bot.ticksUntilEdit-- > 0) return;
        bot.ticksUntilEdit = 60 + static_cast<int>(bot.random() % 60);
        if (bot.hasPlacedBlock) {
            DestroyBlockPacket packet;
            packet.position = bot.placedBlock;
            send(bot, packet, 0, ENET_PACKET_FLAG_RELIABLE);
            bot.hasPlacedBlock = false;
        } else {
            PlaceBlockPacket packet;
            packet.position = glm::ivec3(glm::floor(bot.position)) + glm::ivec3(2, 1, 0);
            packet.block = Block::STONE;
            send(bot, packet, 0, ENET_PACKET_FLAG_RELIABLE);
            bot.placedBlock = packet.position;
            bot.hasPlacedBlock = true;
        }
    }

    void receive(Bot& bot, const ENetPacket& packet) {
        bot.bytesReceived += packet.dataLength;
        if (packet.dataLength == 0) return;
        const PacketType type = static_cast<PacketType>(packet.data[0]);
        if (type == PacketType::LoginAccepted && packet.dataLength == sizeof(LoginAcceptedPacket)) {
            LoginAcceptedPacket login;
            std::memcpy(static_cast<void*>(&login), packet.data, sizeof(login));
            bot.position = bot.lastPosition = login.position;
            bot.isConnected = true;
        } else if (type == PacketType::EntityStates) {
            bot.statesReceived++;
        } else if (type == PacketType::ServerAuthoritativeState && packet.dataLength == sizeof(ServerAuthoritativeStatePacket)) {
            ServerAuthoritativeStatePacket state;
            std::memcpy(static_cast<void*>(&state), packet.data, sizeof(state));
            bot.position = state.truePosition;
            if (state.lastProcessedInputSequenceID + 1 >= bot.sequence) bot.hasAnswer = true;
        } else if (type == PacketType::Chunk) {
            bot.chunksReceived++;
        }
    }

}

int main(int argc, char** argv) {
    std::signal(SIGINT, [](int) { running = false; });
    std::signal(SIGTERM, [](int) { running = false; });

    try {
        const CommandLine commandLine(argc, argv);
        const int count = commandLine.getInt("--count", 1);
        const int seconds = commandLine.getInt("--seconds", 0); // 0 means until stopped

        if (enet_initialize() != 0) throw std::runtime_error("Failed to initialize ENet");

        ENetAddress address;
        enet_address_set_host(&address, commandLine.getString("--host", "127.0.0.1").c_str());
        address.port = static_cast<uint16_t>(commandLine.getInt("--port", 1234));

        std::vector<Bot> bots(count);
        for (int i = 0; i < count; i++) {
            bots[i].random.seed(1000 + i);
            bots[i].name = commandLine.getString("--name", "Bot") + std::to_string(i + 1);
            bots[i].host = enet_host_create(nullptr, 1, 2, 0, 0);
            if (!bots[i].host) throw std::runtime_error("Failed to create an ENet host");
            bots[i].peer = enet_host_connect(bots[i].host, &address, 2, 0);
        }

        int connected = 0, disconnected = 0;
        const auto start = std::chrono::steady_clock::now();
        for (int64_t tick = 0; running; tick++) {
            for (Bot& bot : bots) {
                ENetEvent event;
                while (enet_host_service(bot.host, &event, 0) > 0) {
                    if (event.type == ENET_EVENT_TYPE_CONNECT) {
                        ByteWriter login;
                        login.write(PacketType::Login);
                        login.write(PROTOCOL_VERSION);
                        login.writeString(bot.name);
                        enet_peer_send(bot.peer, 0, enet_packet_create(login.bytes.data(), login.bytes.size(), ENET_PACKET_FLAG_RELIABLE));
                    } else if (event.type == ENET_EVENT_TYPE_DISCONNECT) {
                        if (bot.isConnected) disconnected++;
                        bot.isConnected = false;
                    } else if (event.type == ENET_EVENT_TYPE_RECEIVE) {
                        const bool wasConnected = bot.isConnected;
                        receive(bot, *event.packet);
                        if (bot.isConnected && !wasConnected) connected++;
                        enet_packet_destroy(event.packet);
                    }
                }
                if (!bot.isConnected) continue;
                move(bot);
                editBlocks(bot);
            }
            if (seconds > 0 && tick >= static_cast<int64_t>(seconds) * TICKS_PER_SECOND) break;
            std::this_thread::sleep_until(start + std::chrono::microseconds((tick + 1) * 1000000 / TICKS_PER_SECOND));
        }

        uint64_t bytes = 0, chunks = 0;
        double distance = 0;
        for (Bot& bot : bots) {
            bytes += bot.bytesReceived;
            chunks += bot.chunksReceived;
            distance += glm::length(glm::vec2(bot.position.x, bot.position.z));
            if (bot.isConnected) enet_peer_disconnect_now(bot.peer, 0);
            enet_host_flush(bot.host);
            enet_host_destroy(bot.host);
        }
        enet_deinitialize();

        std::cout << "connected " << connected << " of " << count << ", dropped " << disconnected
                  << ", received " << bytes / 1048576.0 << " MiB in " << chunks << " chunks"
                  << ", average distance from spawn " << distance / count << std::endl;
        return connected == count && disconnected == 0 ? 0 : 1;
    }
    catch (const std::exception& e) {
        std::cerr << "Fatal error: " << e.what() << std::endl;
        return 1;
    }
}
