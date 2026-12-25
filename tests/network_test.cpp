// A real server and a few clients without a window, in one process, talking over the local network.
#include "check.hpp"
#include <ChunkCompression.hpp>
#include <ChunkMath.hpp>
#include <Server.hpp>
#include <cstring>
#include <functional>

namespace {

    constexpr uint16_t PORT = 45999;

    // Keeps the world the way the game client does: whole columns, then edits on top.
    struct TestClient {
        ENetHost* host = enet_host_create(nullptr, 1, 2, 0, 0);
        ENetPeer* peer = nullptr;
        bool isConnected = false;
        ankerl::unordered_dense::map<glm::ivec2, ColumnBlocks, IVec2Hash> columns;
        int columnsReceived = 0;
        int updatesReceived = 0;

        TestClient() {
            ENetAddress address;
            enet_address_set_host(&address, "127.0.0.1");
            address.port = PORT;
            peer = enet_host_connect(host, &address, 2, 0);
        }
        ~TestClient() {
            enet_peer_disconnect_now(peer, 0);
            enet_host_destroy(host);
        }

        void receive() {
            ENetEvent event;
            while (enet_host_service(host, &event, 0) > 0) {
                if (event.type == ENET_EVENT_TYPE_CONNECT) isConnected = true;
                if (event.type != ENET_EVENT_TYPE_RECEIVE) continue;
                const uint8_t* data = event.packet->data;
                const size_t length = event.packet->dataLength;
                if (static_cast<PacketType>(data[0]) == PacketType::Chunk) {
                    ChunkPacketHeader header;
                    std::memcpy(static_cast<void*>(&header), data, sizeof(header));
                    CHECK(ChunkCompression::decodeColumn(data + sizeof(header), length - sizeof(header), columns[{header.x, header.z}]));
                    columnsReceived++;
                } else if (static_cast<PacketType>(data[0]) == PacketType::BlockUpdate) {
                    BlockUpdatePacket update;
                    std::memcpy(static_cast<void*>(&update), data, sizeof(update));
                    updatesReceived++;
                    set(update.position, update.block);
                }
                enet_packet_destroy(event.packet);
            }
        }

        void set(glm::ivec3 position, Block block) {
            auto it = columns.find(ChunkMath::columnOf(position));
            if (it == columns.end()) return;
            const glm::ivec3 local = ChunkMath::localPosition(position);
            it->second.set(local.x, local.y, local.z, block);
        }

        Block get(glm::ivec3 position) const {
            auto it = columns.find(ChunkMath::columnOf(position));
            if (it == columns.end()) return Block::AIR;
            const glm::ivec3 local = ChunkMath::localPosition(position);
            return it->second.get(local.x, local.y, local.z);
        }

        void place(glm::ivec3 position, Block block) {
            PlaceBlockPacket packet;
            packet.position = position;
            packet.block = block;
            enet_peer_send(peer, 0, enet_packet_create(&packet, sizeof(packet), ENET_PACKET_FLAG_RELIABLE));
            set(position, block);
        }
    };

    // Lets the clients talk until the condition holds. False after ten seconds.
    bool waitFor(const std::vector<TestClient*>& clients, const std::function<bool()>& condition) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (std::chrono::steady_clock::now() < deadline) {
            for (TestClient* client : clients) client->receive();
            if (condition()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    }

}

int main() {

    ServerOptions options;
    options.port = PORT;
    options.readsConsole = false;
    Server server(options);
    std::thread serverThread([&server] { server.run(); });

    {
        const int columnsInReach = static_cast<int>(ChunkMath::columnsInRadius(WorldConfig::STREAM_RADIUS).size());
        TestClient first, second;
        CHECK(waitFor({&first, &second}, [&] { return first.columnsReceived >= columnsInReach && second.columnsReceived >= columnsInReach; }));
        CHECK(static_cast<int>(first.columns.size()) == columnsInReach);

        // An edit reaches the other player, and comes back to its author as a confirmation.
        const glm::ivec3 position(2, 200, 0);
        first.place(position, Block::STONE);
        CHECK(waitFor({&first, &second}, [&] { return first.updatesReceived == 1 && second.updatesReceived == 1; }));
        CHECK(second.get(position) == Block::STONE);

        // Two players change the same block at the same moment. Whoever was second wins, for both.
        for (int round = 0; round < 20; round++) {
            const int before = first.updatesReceived;
            first.place(position, Block::LOG);
            second.place(position, Block::DIRT);
            CHECK(waitFor({&first, &second}, [&] { return first.updatesReceived == before + 2 && second.updatesReceived == before + 2; }));
            CHECK(first.get(position) == second.get(position));
        }
        const int updatesSoFar = second.updatesReceived;
        const Block lastBlock = second.get(position);

        // Edits all over the map while a third player is still loading it. Each one has to arrive,
        // either inside the column or after it.
        TestClient third;
        CHECK(waitFor({&first, &second, &third}, [&] { return third.columnsReceived > 0; }));
        std::vector<glm::ivec3> edits;
        for (int i = 0; i < 1000; i++) {
            edits.push_back({(i * 37) % 900 - 450, 180 + i % 60, (i * 91) % 500 - 250});
            first.place(edits.back(), Block::LOG);
            if (i % 20 == 0) {
                for (int wait = 0; wait < 10; wait++) {
                    for (TestClient* client : {&first, &second, &third}) client->receive();
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            }
        }
        CHECK(waitFor({&first, &second, &third}, [&] { return third.columnsReceived >= columnsInReach && second.updatesReceived >= updatesSoFar + 1000; }));
        waitFor({&third}, [&, start = std::chrono::steady_clock::now()] { return std::chrono::steady_clock::now() - start > std::chrono::milliseconds(200); });
        CHECK(third.columnsReceived == columnsInReach); // and nothing is sent twice
        int lost = 0;
        for (const glm::ivec3& edit : edits) {
            if (first.columns.contains(ChunkMath::columnOf(edit)) && third.get(edit) != Block::LOG) lost++;
        }
        CHECK(lost == 0);
        CHECK(third.get(position) == lastBlock);
        std::cout << "third player: " << third.updatesReceived << " of " << edits.size() << " edits came as updates, the rest inside columns" << std::endl;
    }

    server.stop();
    serverThread.join();
    return testResult();
}
