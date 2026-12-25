// A real server and a few clients without a window, in one process, talking over the local network.
#include "check.hpp"
#include <WorldSave.hpp>
#include <World.hpp>
#include <ByteStream.hpp>
#include <ColumnGenerator.hpp>
#include <Dimension.hpp>
#include <ChunkCompression.hpp>
#include <ChunkMath.hpp>
#include <Server.hpp>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <random>

namespace {

    // Different for every run, so that two builds can be tested at the same time
    const uint16_t PORT = static_cast<uint16_t>(20000 + std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 12000);

    // Keeps the world the way the game client does: whole columns, then edits on top.
    struct TestClient {
        ENetHost* host = enet_host_create(nullptr, 1, 2, 0, 0);
        ENetPeer* peer = nullptr;
        std::string name;
        uint16_t version;
        InventoryStatePacket items;
        PlayerStatusPacket status;
        TeleportPacket teleport;
        int teleports = 0;
        bool isLoggedIn = false, isDisconnected = false;
        std::string refusal;
        LoginAcceptedPacket login;
        std::map<EntityId, std::string> entityNames;
        std::map<EntityId, EntityState> entityStates;
        ServerAuthoritativeStatePacket lastAnswer{};
        ankerl::unordered_dense::map<glm::ivec2, ColumnBlocks, IVec2Hash> columns;
        int columnsReceived = 0;
        std::vector<FarTerrain::Id> farTiles;
        void requestFarTile(int level, int x, int z) {
            FarTileRequestPacket packet;
            packet.level = static_cast<uint8_t>(level);
            packet.x = x;
            packet.z = z;
            send(packet);
        }
        int updatesReceived = 0;

        explicit TestClient(std::string name, uint16_t version = PROTOCOL_VERSION) : name(std::move(name)), version(version) {
            ENetAddress address;
            enet_address_set_host(&address, "127.0.0.1");
            address.port = PORT;
            peer = enet_host_connect(host, &address, 2, 0);
        }
        ~TestClient() {
            enet_peer_disconnect_now(peer, 0);
            enet_host_destroy(host);
        }

        void sendLogin(uint16_t version, const std::string& name) {
            ByteWriter out;
            out.write(PacketType::Login);
            out.write(version);
            out.writeString(name);
            sendBytes(out.bytes, 0);
        }
        void sendBytes(const std::vector<uint8_t>& bytes, int channel) {
            enet_peer_send(peer, channel, enet_packet_create(bytes.data(), bytes.size(), ENET_PACKET_FLAG_RELIABLE));
        }
        std::vector<std::string> chat; // sender>text
        bool heard(const std::string& line) const { return std::find(chat.begin(), chat.end(), line) != chat.end(); }
        void say(const std::string& text) {
            ByteWriter out;
            out.write(PacketType::Chat);
            out.writeString(text);
            sendBytes(out.bytes, 0);
        }
        uint8_t teleportCount = 0;
        void moveTo(glm::vec3 position, uint32_t sequence) {
            PlayerMovePacket packet;
            packet.sequenceID = sequence;
            packet.position = position;
            packet.yaw = 90.0f;
            packet.pitch = 10.0f;
            packet.teleportCount = teleportCount;
            enet_peer_send(peer, 1, enet_packet_create(&packet, sizeof(packet), ENET_PACKET_FLAG_RELIABLE));
        }

        void receive() {
            ENetEvent event;
            while (enet_host_service(host, &event, 0) > 0) {
                if (event.type == ENET_EVENT_TYPE_CONNECT && !name.empty()) sendLogin(version, name);
                if (event.type == ENET_EVENT_TYPE_DISCONNECT) isDisconnected = true;
                if (event.type != ENET_EVENT_TYPE_RECEIVE) continue;
                const uint8_t* data = event.packet->data;
                const size_t length = event.packet->dataLength;
                if (static_cast<PacketType>(data[0]) == PacketType::Chunk) {
                    ChunkPacketHeader header;
                    std::memcpy(static_cast<void*>(&header), data, sizeof(header));
                    CHECK(ChunkCompression::decodeColumn(data + sizeof(header), length - sizeof(header), columns[{header.x, header.z}]));
                    columnsReceived++;
                } else if (static_cast<PacketType>(data[0]) == PacketType::FarTile) {
                    const auto tile = FarTerrain::decode(data, length);
                    CHECK(tile);
                    if (tile) farTiles.push_back(tile->id);
                } else if (static_cast<PacketType>(data[0]) == PacketType::BlockUpdate) {
                    BlockUpdatePacket update;
                    std::memcpy(static_cast<void*>(&update), data, sizeof(update));
                    updatesReceived++;
                    set(update.position, update.block);
                } else if (static_cast<PacketType>(data[0]) == PacketType::LoginAccepted) {
                    CHECK(length == sizeof(login));
                    std::memcpy(static_cast<void*>(&login), data, sizeof(login));
                    isLoggedIn = true;
                } else if (const auto newItems = readPacket<InventoryStatePacket>(data, length); newItems && newItems->type == PacketType::InventoryState) {
                    std::memcpy(static_cast<void*>(&items), data, sizeof(items));
                } else if (static_cast<PacketType>(data[0]) == PacketType::PlayerStatus && length == sizeof(status)) {
                    std::memcpy(static_cast<void*>(&status), data, sizeof(status));
                } else if (static_cast<PacketType>(data[0]) == PacketType::Teleport && length == sizeof(teleport)) {
                    std::memcpy(static_cast<void*>(&teleport), data, sizeof(teleport));
                    teleports++;
                } else if (static_cast<PacketType>(data[0]) == PacketType::ServerAuthoritativeState) {
                    std::memcpy(static_cast<void*>(&lastAnswer), data, sizeof(lastAnswer));
                } else {
                    ByteReader in(data, length);
                    const PacketType type = in.read<PacketType>();
                    if (type == PacketType::LoginRejected) refusal = in.readString();
                    if (type == PacketType::ChatLine) {
                        const std::string sender = in.readString();
                        chat.push_back(sender + ">" + in.readString());
                        CHECK(in.isComplete());
                    }
                    if (type == PacketType::EntitySpawn) {
                        const EntityId id = in.read<EntityId>();
                        in.read<EntityType>();
                        entityNames[id] = in.readString();
                    }
                    if (type == PacketType::EntityDespawn) entityNames.erase(readPacket<EntityDespawnPacket>(data, length)->id);
                    if (type == PacketType::EntityStates) {
                        in.read<DimensionId>();
                        in.read<uint32_t>();
                        while (!in.isComplete() && !in.hasFailed()) {
                            const EntityState state = in.read<EntityState>();
                            entityStates[state.id] = state;
                        }
                    }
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

        template <typename Packet>
        void send(const Packet& packet) { enet_peer_send(peer, 0, enet_packet_create(&packet, sizeof(packet), ENET_PACKET_FLAG_RELIABLE)); }

        void destroy(glm::ivec3 position) {
            DestroyBlockPacket packet;
            packet.teleportCount = teleportCount;
            packet.position = position;
            enet_peer_send(peer, 0, enet_packet_create(&packet, sizeof(packet), ENET_PACKET_FLAG_RELIABLE));
            set(position, Block::AIR);
        }
        void place(glm::ivec3 position, Block block) {
            PlaceBlockPacket packet;
            packet.teleportCount = teleportCount;
            packet.position = position;
            packet.block = block;
            enet_peer_send(peer, 0, enet_packet_create(&packet, sizeof(packet), ENET_PACKET_FLAG_RELIABLE));
            set(position, block);
        }
    };

    // Lets the clients talk until the condition holds. False after ten seconds. When one wait has failed,
    // the test has failed, and the others give up sooner.
    bool waitFor(const std::vector<TestClient*>& clients, const std::function<bool()>& condition) {
        static bool hasFailed = false;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(hasFailed ? 4 : 90); // long, because check.sh runs everything at once and sanitizers are slow
        while (std::chrono::steady_clock::now() < deadline) {
            for (TestClient* client : clients) client->receive();
            if (condition()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        hasFailed = true;
        return false;
    }

    void talkFor(const std::vector<TestClient*>& clients, std::chrono::milliseconds time) {
        const auto end = std::chrono::steady_clock::now() + time;
        waitFor(clients, [&] { return std::chrono::steady_clock::now() >= end; });
    }

}

void testStreamingAndEdits();
void testRulesAndLogin();
void testQuietPlaces();
void testSurvival();
void testBeds();

// Building next to the spawn must not send everybody somewhere else after a restart.
void testSpawnStays() {
    const auto folder = std::filesystem::temp_directory_path() / ("mc-spawn-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    for (int seed : {1, 3, 67}) {
        const auto place = folder / std::to_string(seed);
        glm::vec3 before;
        {
            WorldSave save(place, seed);
            World world(save, Dimension::NORMAL);
            before = world.getSpawn();
            const glm::ivec3 side = glm::ivec3(glm::floor(before)) + glm::ivec3(2, 0, 0);
            world.subscribe(ChunkMath::columnOf(side), 1);
            for (int i = 0; i < 5000 && !world.isGenerated(ChunkMath::columnOf(side)); i++) {
                world.deliverFinished([](PlayerId, ENetPacket*) {});
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            world.updateBlock(side, Block::COBBLESTONE);
            CHECK(static_cast<const IWorldAccessor&>(world).getBlockAt(side) == Block::COBBLESTONE);
        }
        WorldSave save(place, seed);
        World world(save, Dimension::NORMAL);
        CHECK(world.getSpawn() == before);
    }
    std::filesystem::remove_all(folder);
}

int main() {
    testSpawnStays();
    testStreamingAndEdits();
    testRulesAndLogin();
    testSurvival();
    testBeds();
    testQuietPlaces();
    return testResult();
}

// Two players go through the same door at the same moment, meet behind it, and come home the same way.
void testQuietPlaces() {

    const auto folder = std::filesystem::temp_directory_path() / ("mc-quiet-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const glm::vec3 door(328.5f, 174.0f, 152.5f); // in a forest of seed 67, found by quiet_test
    ServerOptions options;
    options.port = PORT;
    options.readsConsole = false;
    options.worldFolder = folder.string();
    options.seed = 67;
    options.defaultMode = GameMode::CREATIVE;
    const std::vector<std::string> names = {"Ann", "Bob"};
    glm::vec3 home(300.5f, 200.0f, 150.5f);
    bool hasEntered = false;
    const auto standAt = [&](DimensionId dimension, glm::vec3 position) {
        WorldSave save(folder, 67);
        for (size_t i = 0; i < names.size(); i++) {
            PlayerRecord record = save.findPlayer(names[i]).value_or(PlayerRecord{});
            CHECK(i > 0 || dimension == Dimension::NORMAL || record.dimension == dimension); // saved where they were
            record.mode = GameMode::CREATIVE;
            record.dimension = dimension;
            record.position = position + glm::vec3(0.0f, 0.0f, i == 0 ? 1.2f : -1.2f);
            // Both had flown to the door, so the server looked for a place next to it. From here on they have another one.
            CHECK(i > 0 || dimension == Dimension::NORMAL || !hasEntered || glm::distance(record.wayBack, door) < 8.0f);
            record.wayBack = home;
            save.storePlayer(names[i], record);
        }
    };
    const auto walkThrough = [&](glm::vec3 through, DimensionId target, const std::function<void(TestClient&, TestClient&)>& then) {
        Server server(options);
        std::thread serverThread([&server] { server.run(); });
        {
            TestClient ann("Ann"), bob("Bob");
            CHECK(waitFor({&ann, &bob}, [&] { return ann.columnsReceived > 100 && bob.columnsReceived > 100; }));
            CHECK(ann.login.dimension != target && ann.get(glm::floor(through)) != Block::AIR);
            ann.columns.clear();
            bob.columns.clear();
            for (uint32_t step = 1; step <= 4; step++) {
                const float left = 1.2f * (1.0f - step / 4.0f);
                // Ann's connection stops for a moment. Then all her moves arrive at once, and the last one is behind the door.
                if (step == 4) for (uint32_t late = 1; late <= 4; late++) ann.moveTo(through + glm::vec3(0.0f, 0.0f, 1.2f - 0.6f * static_cast<float>(late)), late);
                bob.moveTo(through - glm::vec3(0.0f, 0.0f, left), step);
                talkFor({&ann, &bob}, std::chrono::milliseconds(50));
            }
            CHECK(waitFor({&ann, &bob}, [&] { return ann.teleports == 1 && bob.teleports == 1 && ann.columnsReceived > 100 && bob.columnsReceived > 100; }));
            CHECK(ann.teleport.dimension == target && bob.teleport.dimension == target);
            CHECK(glm::distance(ann.teleport.position, bob.teleport.position) < 3.0f);
            // A click from before the door must not change what is behind it.
            const glm::ivec3 floor = glm::floor(ann.teleport.position - glm::vec3(0.0f, 0.5f, 0.0f));
            CHECK(waitFor({&ann, &bob}, [&] { return ann.columns.contains(ChunkMath::columnOf(floor)); }));
            const Block before = ann.get(floor);
            const int updates = ann.updatesReceived;
            ann.destroy(floor);
            CHECK(waitFor({&ann, &bob}, [&] { return ann.updatesReceived > updates; }));
            CHECK(ann.get(floor) == before && bob.get(floor) == before);
            ann.teleportCount = ann.teleport.teleportCount;
            bob.teleportCount = bob.teleport.teleportCount;
            CHECK(waitFor({&ann, &bob}, [&] { return ann.get(glm::floor(ann.teleport.position - glm::vec3(0.0f, 0.5f, 0.0f))) != Block::AIR || target == Dimension::NORMAL; }));
            then(ann, bob);
        }
        server.stop();
        serverThread.join();
    };

    standAt(Dimension::NORMAL, door);
    glm::ivec3 torch(0);
    walkThrough(door, Dimension::OFFICES, [&](TestClient& ann, TestClient& bob) {
        // They see each other, and an edit of one reaches the other.
        CHECK(waitFor({&ann, &bob}, [&] { return ann.entityNames.contains(bob.login.playerId) && bob.entityNames.contains(ann.login.playerId); }));
        torch = glm::ivec3(glm::floor(ann.teleport.position)) + glm::ivec3(1, 1, 0);
        CHECK(ann.get(torch) == Block::AIR);
        ann.place(torch, Block::STONE);
        CHECK(waitFor({&ann, &bob}, [&] { return bob.get(torch) == Block::STONE; }));
    });

    // The next evening they stand next to a way out.
    hasEntered = true;
    const auto offices = createQuietPlace(Dimension::OFFICES, 67);
    glm::vec3 exit(0.0f);
    for (const glm::ivec2& column : ChunkMath::columnsInRadius(20)) {
        const auto blocks = offices->generate(column);
        for (int z = 0; z < 16 && exit.y == 0.0f; z++) for (int x = 0; x < 16; x++) {
            if (blocks->blocks.get(x, Dimension::QUIET_FLOOR + 1, z) == Block::DAYLIGHT_DOOR) exit = glm::vec3(column.x * 16 + x + 0.5f, Dimension::QUIET_FLOOR + 1, column.y * 16 + z + 0.5f);
        }
    }
    CHECK(exit.y > 0.0f);
    std::cout << "a way out is at " << exit.x << " " << exit.z << std::endl;
    standAt(Dimension::OFFICES, exit);
    walkThrough(exit, Dimension::NORMAL, [&](TestClient& ann, TestClient&) { CHECK(glm::distance(ann.teleport.position, home) < 0.1f); });
    // Again, but there is rock now where they left.
    home = glm::vec3(300.5f, 120.0f, 150.5f);
    {
        WorldSave save(folder, 67);
        for (const std::string& name : names) {
            PlayerRecord record = *save.findPlayer(name);
            record.dimension = Dimension::OFFICES;
            save.storePlayer(name, record);
        }
    }
    hasEntered = false;
    standAt(Dimension::OFFICES, exit);
    walkThrough(exit, Dimension::NORMAL, [&](TestClient& ann, TestClient& bob) {
        const glm::ivec3 feet = glm::floor(ann.teleport.position);
        CHECK(waitFor({&ann, &bob}, [&] { return ann.columns.contains(ChunkMath::columnOf(feet)); }));
        CHECK(!isSolid(ann.get(feet)) && !isSolid(ann.get(feet + glm::ivec3(0, 1, 0))) && isSolid(ann.get(feet - glm::ivec3(0, 1, 0))));
    });
    {
        const WorldSave save(folder, 67);
        const auto edits = save.getEdits(Dimension::OFFICES, ChunkMath::columnOf(torch));
        CHECK(edits.size() == 1 && save.getEdits(Dimension::NORMAL, ChunkMath::columnOf(torch)).empty());
        CHECK(save.findPlayer("Ann")->dimension == Dimension::NORMAL);
    }
    std::filesystem::remove_all(folder); // made by this test

}

// Sleeping together, and waking up at the bed after dying
void testBeds() {
    ServerOptions options; // in memory only
    options.port = PORT;
    options.readsConsole = false;
    Server server(options);
    std::thread serverThread([&server] { server.run(); });
    {
        TestClient ann("Ann"), bob("Bob");
        const auto wait = [&](auto condition) { return waitFor({&ann, &bob}, condition); };
        CHECK(wait([&] { return ann.isLoggedIn && bob.isLoggedIn && ann.columnsReceived > 200 && bob.columnsReceived > 200; }));
        // High in the air, so that the place cannot be mistaken for the start. Nobody falls here without telling the server.
        const glm::vec3 start = ann.login.position, home = start + glm::vec3(0.0f, 20.0f, 0.0f);
        uint32_t sequence = 1;
        for (TestClient* one : {&ann, &bob}) for (float y = 4.0f; y <= 20.0f; y += 4.0f) one->moveTo(start + glm::vec3(0.0f, y, 0.0f), sequence++);
        // The answer to a move may get lost, so the last move is repeated until there is one.
        const auto isHome = [&](const TestClient& one) { return glm::distance(one.lastAnswer.truePosition, home) < 0.01f; };
        for (int i = 0; i < 200 && !(isHome(ann) && isHome(bob)); i++) {
            for (TestClient* one : {&ann, &bob}) one->moveTo(home, sequence++);
            talkFor({&ann, &bob}, std::chrono::milliseconds(50));
        }
        CHECK(isHome(ann) && isHome(bob));
        UseBlockPacket use;
        use.position = glm::ivec3(glm::floor(home)) + glm::ivec3(2, 0, 0);
        const auto countOf = [](const TestClient& client, const std::string& line) { return std::count(client.chat.begin(), client.chat.end(), line); };

        ann.place(glm::ivec3(glm::floor(home + glm::vec3(0.0f, 0.1f, 0.0f))) - glm::ivec3(0, 1, 0), Block::STONE); // something to stand on
        ann.send(use); // there is no bed yet
        ann.place(use.position, Block::BED);
        CHECK(wait([&] { return bob.get(use.position) == Block::BED; }));
        CHECK(!ann.heard(">From now on you wake up here."));
        ann.send(use);
        CHECK(wait([&] { return ann.heard(">From now on you wake up here."); }));
        talkFor({&ann, &bob}, std::chrono::milliseconds(600)); // the server ignores faster clicks
        ann.send(use);
        CHECK(wait([&] { return ann.heard(">You can only sleep at night."); }));

        ann.say("/time midnight");
        CHECK(wait([&] { return ann.heard(">Ann set the time to midnight"); }));
        talkFor({&ann, &bob}, std::chrono::milliseconds(600));
        ann.send(use);
        CHECK(wait([&] { return bob.heard(">Ann is in bed. Still awake: 1"); }));
        talkFor({&ann, &bob}, std::chrono::milliseconds(2500));
        CHECK(!ann.heard(">Good morning!")); // Bob is still up
        bob.send(use);
        CHECK(wait([&] { return ann.heard(">Good morning!") && bob.heard(">Good morning!"); }));
        talkFor({&ann, &bob}, std::chrono::milliseconds(600));
        CHECK(countOf(ann, ">You can only sleep at night.") == 1);
        ann.send(use);
        CHECK(wait([&] { return countOf(ann, ">You can only sleep at night.") == 2; })); // it really is day again

        // A door: both halves come, open, close and go together. The upper half cannot be placed alone.
        const glm::ivec3 door = use.position + glm::ivec3(-2, 0, 2), top = door + glm::ivec3(0, 1, 0);
        const auto isForm = [&](int form) { return bob.get(door) == doorOf(form) && bob.get(top) == doorOf(form | DoorForm::UPPER); };
        ann.place(door, doorOf(DoorForm::UPPER));
        ann.place(door, doorOf(DoorForm::OPEN));
        ann.place(door, Block::DOOR); // nothing to stand on
        ann.place(door - glm::ivec3(0, 1, 0), Block::STONE);
        CHECK(wait([&] { return bob.get(door - glm::ivec3(0, 1, 0)) == Block::STONE; }));
        CHECK(bob.get(door) == Block::AIR);
        bob.moveTo(glm::vec3(top) + glm::vec3(0.5f, 0.0f, 0.5f), sequence++); // somebody floats where the upper half would be
        talkFor({&ann, &bob}, std::chrono::milliseconds(300));
        ann.place(door, Block::DOOR);
        talkFor({&ann, &bob}, std::chrono::milliseconds(300));
        CHECK(bob.get(door) == Block::AIR && bob.get(top) == Block::AIR);
        bob.moveTo(home, sequence++);
        talkFor({&ann, &bob}, std::chrono::milliseconds(300));
        ann.place(door, doorOf(DoorForm::ALONG_Z));
        CHECK(wait([&] { return isForm(DoorForm::ALONG_Z); }));
        UseBlockPacket knock;
        knock.position = top;
        ann.send(knock);
        CHECK(wait([&] { return isForm(DoorForm::ALONG_Z | DoorForm::OPEN); }));
        bob.moveTo(glm::vec3(door) + glm::vec3(0.5f, 0.0f, 0.5f), sequence++); // somebody stands in it
        talkFor({&ann, &bob}, std::chrono::milliseconds(300));
        ann.send(knock);
        talkFor({&ann, &bob}, std::chrono::milliseconds(300));
        CHECK(isForm(DoorForm::ALONG_Z | DoorForm::OPEN));
        bob.moveTo(home, sequence++);
        talkFor({&ann, &bob}, std::chrono::milliseconds(300));
        ann.send(knock);
        CHECK(wait([&] { return isForm(DoorForm::ALONG_Z); }));
        ann.destroy(top);
        CHECK(wait([&] { return bob.get(door) == Block::AIR && bob.get(top) == Block::AIR; }));

        // Dying: once with the bed, once after Bob has broken it
        const auto die = [&](auto meanwhile) {
            SetGameModePacket mode;
            mode.mode = GameMode::SURVIVAL;
            ann.send(mode);
            ann.teleportCount = ann.teleports ? ann.teleport.teleportCount : 0;
            for (float y = 24.0f; y <= 90.0f; y += 6.0f) ann.moveTo(start + glm::vec3(0.0f, y, 0.0f), sequence++);
            for (float y = 90.0f; y > -8.0f; y -= 6.0f) ann.moveTo(start + glm::vec3(0.0f, y, 0.0f), sequence++);
            CHECK(wait([&] { return ann.status.mode == GameMode::SURVIVAL && ann.status.health == 0; }));
            meanwhile();
            const int before = ann.teleports;
            ann.send(RespawnPacket{});
            CHECK(wait([&] { return ann.teleports == before + 1 && ann.status.health == 20; }));
        };
        die([] {});
        CHECK(glm::distance(ann.teleport.position, home) < 0.01f);
        const glm::ivec3 spot = glm::floor(home + glm::vec3(0.0f, 0.1f, 0.0f));
        die([&] { // somebody builds where she wants to wake up
            bob.moveTo(home + glm::vec3(-2.0f, 0.0f, 0.0f), sequence++);
            talkFor({&ann, &bob}, std::chrono::milliseconds(300));
            bob.place(spot, Block::STONE);
            CHECK(wait([&] { return ann.get(spot) == Block::STONE; })); // Bob sees his own block before the server has agreed
        });
        CHECK(glm::distance(ann.teleport.position, home) > 0.5f && glm::distance(ann.teleport.position, home) < 4.0f);
        CHECK(glm::ivec3(glm::floor(ann.teleport.position)) != spot);
        die([&] { // and takes away everything one could stand on: better far away than falling to death again and again
            for (glm::ivec3 gone : {spot, spot - glm::ivec3(0, 1, 0), door - glm::ivec3(0, 1, 0)}) bob.destroy(gone);
            CHECK(wait([&] { return ann.get(spot) == Block::AIR && ann.get(spot - glm::ivec3(0, 1, 0)) == Block::AIR && ann.get(door - glm::ivec3(0, 1, 0)) == Block::AIR; }));
        });
        CHECK(glm::distance(ann.teleport.position, home) < 4.0f && ann.teleport.position.y > home.y + 0.5f); // on the bed itself
        die([&] {
            bob.destroy(use.position);
            CHECK(wait([&] { return ann.get(use.position) == Block::AIR; }));
        });
        CHECK(glm::distance(ann.teleport.position, start) < 3.0f);
    }
    server.stop();
    serverThread.join();
}

// Who may join, what a player may do, and what happens to nonsense.
void testRulesAndLogin() {

    const auto folder = std::filesystem::temp_directory_path() / ("mc-network-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ServerOptions options;
    options.port = PORT;
    options.readsConsole = false;
    options.worldFolder = folder.string();
    options.loginSeconds = 2;
    glm::ivec3 edited(0);
    glm::vec3 leftAt(0.0f);
    {
        Server server(options);
        std::thread serverThread([&server] { server.run(); });
        {
            TestClient ann("Ann"), bob("Bob");
            CHECK(waitFor({&ann, &bob}, [&] { return ann.isLoggedIn && bob.isLoggedIn && ann.columnsReceived > 200 && bob.columnsReceived > 200; }));

            TestClient sameName("Ann"), oldGame("Old", PROTOCOL_VERSION - 1), badName("no spaces");
            CHECK(waitFor({&ann, &sameName, &oldGame, &badName}, [&] { return sameName.isDisconnected && oldGame.isDisconnected && badName.isDisconnected; }));
            CHECK(!sameName.refusal.empty() && !oldGame.refusal.empty() && !badName.refusal.empty());

            TestClient silent(""); // connects and never says who it is
            CHECK(waitFor({&ann, &silent}, [&] { return silent.isDisconnected; }));

            // Chat: everybody hears it, without control characters, and nobody can speak for somebody else.
            ann.say("  hello\n<Bob> \x01\xC2\x9Bthere ");
            CHECK(waitFor({&ann, &bob}, [&] { return bob.heard("Ann>hello<Bob> there") && ann.heard("Ann>hello<Bob> there"); }));
            CHECK(ann.heard(">Bob joined") || bob.heard(">Ann joined"));
            bob.say(std::string(199, 'x') + "\xC5\xBC"); // the last letter would be cut in half
            CHECK(waitFor({&ann, &bob}, [&] { return ann.heard("Bob>" + std::string(199, 'x')); }));
            ann.say("/players");
            CHECK(waitFor({&ann, &bob}, [&] { return ann.heard(">2 here: Ann, Bob") || ann.heard(">2 here: Bob, Ann"); }));
            ann.sendBytes({static_cast<uint8_t>(PacketType::Chat), 50, 'a'}, 0); // promises more than there is
            for (int i = 0; i < 20; i++) bob.say("spam " + std::to_string(i));
            CHECK(waitFor({&ann, &bob}, [&] { return bob.heard(">Not so fast, please."); }));
            CHECK(std::count_if(ann.chat.begin(), ann.chat.end(), [](const std::string& line) { return line.starts_with("Bob>spam"); }) <= 5);
            CHECK(std::none_of(bob.chat.begin(), bob.chat.end(), [](const std::string& line) { return line.starts_with(">2 here"); }));

            // Both see each other, with names, and moves arrive.
            CHECK(waitFor({&ann, &bob}, [&] { return bob.entityStates.contains(ann.login.playerId) && ann.entityStates.contains(bob.login.playerId); }));
            CHECK(bob.entityNames[ann.login.playerId] == "Ann" && !bob.entityNames.contains(bob.login.playerId));
            const glm::vec3 start = ann.login.position;
            ann.moveTo(start + glm::vec3(0.0f, 1.0f, 0.0f), 1);
            CHECK(waitFor({&ann, &bob}, [&] { return std::abs(bob.entityStates[ann.login.playerId].position.y - start.y - 1.0f) < 0.01f; }));
            CHECK(std::abs(bob.entityStates[ann.login.playerId].yaw() - 90.0f) < 0.1f);
            CHECK(!ann.lastAnswer.wasRejected);

            // Impossible moves are refused and leave the player where they are.
            const float infinity = std::numeric_limits<float>::infinity(), nan = std::nanf("");
            uint32_t sequence = 2;
            for (glm::vec3 target : {glm::vec3(nan, nan, nan), glm::vec3(infinity, 0, 0), glm::vec3(1e30f), start - glm::vec3(0, 12.0f, 0)}) {
                ann.moveTo(target, sequence);
                CHECK(waitFor({&ann, &bob}, [&] { return ann.lastAnswer.lastProcessedInputSequenceID == sequence; }));
                CHECK(ann.lastAnswer.wasRejected && glm::distance(ann.lastAnswer.truePosition, start) < 2.0f);
                sequence++;
            }

            // The free camera can be far ahead. The server follows it, but not through half the world at once.
            const glm::vec3 far = start + glm::vec3(5000.0f, 100.0f, 0.0f);
            ann.moveTo(far, sequence);
            CHECK(waitFor({&ann, &bob}, [&] { return ann.lastAnswer.lastProcessedInputSequenceID == sequence; }));
            CHECK(ann.lastAnswer.wasRejected && glm::distance(ann.lastAnswer.truePosition, start) > 50.0f && glm::distance(ann.lastAnswer.truePosition, start) < 302.0f);
            sequence++;
            ann.moveTo(start, sequence);
            CHECK(waitFor({&ann, &bob}, [&] { return ann.lastAnswer.lastProcessedInputSequenceID == sequence; }));
            CHECK(!ann.lastAnswer.wasRejected && ann.lastAnswer.truePosition == start);
            sequence++;

            // Placing: within reach yes, far away, on top of a player, or an invalid block no.
            const glm::ivec3 feet = glm::floor(start);
            edited = feet + glm::ivec3(2, 1, 0);
            const auto placeAndSee = [&](glm::ivec3 position, Block block) {
                const int before = ann.updatesReceived;
                ann.place(position, block);
                CHECK(waitFor({&ann, &bob}, [&] { return ann.updatesReceived > before; })); // there is always an answer
                return ann.get(position) == block && waitFor({&ann, &bob}, [&] { return bob.get(position) == block; });
            };
            CHECK(placeAndSee(edited, Block::STONE));
            CHECK(!placeAndSee(edited, Block::OAK_LOG));                             // occupied
            CHECK(ann.get(edited) == Block::STONE);                              // and the author learns the truth
            CHECK(!placeAndSee(feet + glm::ivec3(20, 1, 0), Block::STONE));      // too far
            CHECK(!placeAndSee(feet, Block::STONE));                             // players stand here
            CHECK(!placeAndSee(edited + glm::ivec3(0, 1, 0), static_cast<Block>(200)));

            // The lowest layer cannot be broken, and extreme coordinates do no harm.
            for (glm::ivec3 position : {glm::ivec3(feet.x, 0, feet.z), glm::ivec3(std::numeric_limits<int>::min(), 70, 5), glm::ivec3(std::numeric_limits<int>::max(), 70, std::numeric_limits<int>::min())}) ann.destroy(position);

            // Random bytes on both channels. The server has to survive and still answer afterwards.
            std::mt19937 random(5);
            for (int i = 0; i < 5000; i++) {
                std::vector<uint8_t> bytes(random() % 40);
                for (uint8_t& byte : bytes) byte = static_cast<uint8_t>(random());
                if (!bytes.empty()) bytes[0] = static_cast<uint8_t>(random() % 40);
                bob.sendBytes(bytes, static_cast<int>(random() % 2));
                if (i % 100 == 0) waitFor({&ann, &bob}, [] { return true; });
            }
            // Who leaves disappears for the others.
            EntityId leaver = 0;
            {
                TestClient leaving("Leaver");
                CHECK(waitFor({&ann, &bob, &leaving}, [&] { return leaving.isLoggedIn && ann.entityNames.contains(leaving.login.playerId); }));
                leaver = leaving.login.playerId;
            }
            CHECK(waitFor({&ann, &bob}, [&] { return !ann.entityNames.contains(leaver); }));

            TestClient late("Late");
            CHECK(waitFor({&ann, &bob, &late}, [&] { return late.isLoggedIn; }));

            leftAt = ann.lastAnswer.truePosition;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        server.stop();
        serverThread.join();
    }
    {
        // After a restart the block and the position are still there.
        Server server(options);
        std::thread serverThread([&server] { server.run(); });
        {
            TestClient ann("Ann");
            CHECK(waitFor({&ann}, [&] { return ann.isLoggedIn && ann.columns.contains(ChunkMath::columnOf(edited)); }));
            CHECK(ann.get(edited) == Block::STONE);
            CHECK(glm::distance(ann.login.position, leftAt) < 0.01f);
        }
        server.stop();
        serverThread.join();
    }
    std::filesystem::remove_all(folder); // made by this test

}

void testStreamingAndEdits() {

    ServerOptions options;
    options.port = PORT;
    options.readsConsole = false;
    options.checksReach = false;
    Server server(options);
    std::thread serverThread([&server] { server.run(); });

    {
        const int columnsInReach = static_cast<int>(ChunkMath::columnsInRadius(WorldConfig::STREAM_RADIUS).size());
        TestClient first("First"), second("Second");
        CHECK(waitFor({&first, &second}, [&] { return first.columnsReceived >= columnsInReach && second.columnsReceived >= columnsInReach; }));
        CHECK(static_cast<int>(first.columns.size()) == columnsInReach);

        // An edit reaches the other player, and comes back to its author as a confirmation.
        const glm::ivec3 position = glm::ivec3(glm::floor(first.login.position)) + glm::ivec3(2, 150, 0);
        first.place(position, Block::STONE);
        CHECK(waitFor({&first, &second}, [&] { return first.updatesReceived == 1 && second.updatesReceived == 1; }));
        CHECK(second.get(position) == Block::STONE);

        // Two players change the same block at the same moment: one breaks it, one places it, or both
        // place. Whatever the server decided, both have to see the same afterwards.
        for (int round = 0; round < 20; round++) {
            const int before = first.updatesReceived + second.updatesReceived;
            if (round % 2 == 0) first.destroy(position);
            else first.place(position, Block::OAK_LOG);
            second.place(position, Block::DIRT);
            // An accepted edit is told to both, a refused one only to its author, and one is accepted at least.
            CHECK(waitFor({&first, &second}, [&] { return first.updatesReceived + second.updatesReceived >= before + 3; }));
            talkFor({&first, &second}, std::chrono::milliseconds(60));
            CHECK(first.get(position) == second.get(position));
            if (first.get(position) != Block::AIR) { // clean up
                const int updates = second.updatesReceived;
                first.destroy(position);
                CHECK(waitFor({&first, &second}, [&] { return second.updatesReceived > updates; }));
            }
            if (round % 2 == 1) { // the next round breaks something
                const int updates = second.updatesReceived;
                first.place(position, Block::STONE);
                CHECK(waitFor({&first, &second}, [&] { return second.updatesReceived > updates; }));
            }
        }
        const int updatesSoFar = second.updatesReceived;
        const Block lastBlock = second.get(position);

        // Edits all over the map while a third player is still loading it. Each one has to arrive,
        // either inside the column or after it.
        TestClient third("Third");
        CHECK(waitFor({&first, &second, &third}, [&] { return third.columnsReceived > 0; }));
        std::vector<glm::ivec3> edits;
        const glm::ivec2 middle = ChunkMath::columnOf(first.login.position) * WorldConfig::CHUNK_SIZE;
        for (int i = 0; i < 1000; i++) {
            const glm::ivec3 edit(middle.x + (i * 37) % 900 - 450, static_cast<int>(first.login.position.y) + 60 + i % 60, middle.y + (i * 91) % 500 - 250);
            if (first.get(edit) != Block::AIR) continue; // inside a mountain
            edits.push_back(edit);
            first.place(edit, Block::OAK_LOG);
            if (i % 20 == 0) {
                for (int wait = 0; wait < 10; wait++) {
                    for (TestClient* client : {&first, &second, &third}) client->receive();
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            }
        }
        CHECK(waitFor({&first, &second, &third}, [&] { return third.columnsReceived >= columnsInReach && second.updatesReceived >= updatesSoFar + static_cast<int>(edits.size()); }));
        waitFor({&third}, [&, start = std::chrono::steady_clock::now()] { return std::chrono::steady_clock::now() - start > std::chrono::milliseconds(200); });
        CHECK(third.columnsReceived == columnsInReach); // and nothing is sent twice
        int lost = 0;
        for (const glm::ivec3& edit : edits) {
            if (first.columns.contains(ChunkMath::columnOf(edit)) && third.get(edit) != Block::OAK_LOG) lost++;
        }
        CHECK(lost == 0);
        CHECK(third.get(position) == lastBlock);
        std::cout << "third player: " << third.updatesReceived << " of " << edits.size() << " edits came as updates, the rest inside columns" << std::endl;
    }

    server.stop();
    serverThread.join();
}

// In survival the server decides how long digging takes, what is in the hands, and who is hurt.
void testSurvival() {

    ServerOptions options;
    options.port = PORT;
    options.readsConsole = false;
    options.defaultMode = GameMode::SURVIVAL;
    options.canChangeMode = false;
    Server server(options);
    std::thread serverThread([&server] { server.run(); });
    {
        TestClient ann("Ann");
        CHECK(waitFor({&ann}, [&] { return ann.isLoggedIn && ann.columns.contains(ChunkMath::columnOf(ann.login.position)) && ann.status.health == 20; }));
        // The first moves go down until the player stands.
        uint32_t sequence = 1;
        glm::vec3 start = ann.login.position;
        glm::ivec3 ground = glm::ivec3(glm::floor(start)) - glm::ivec3(0, 1, 0);
        while (!isSolid(ann.get(ground))) ground.y--;
        start.y = ground.y + 1.0f;
        ann.moveTo(start, sequence++);
        const Block block = ann.get(ground);
        const Item drop = dropOf(block, Item::NONE);
        CHECK(drop != Item::NONE);

        const auto breakAfter = [&](double seconds, bool announces) {
            if (announces) {
                StartDiggingPacket dig;
                dig.position = ground;
                ann.send(dig);
                SelectSlotPacket slot; // from one empty hand to another, which must not disturb the digging
                slot.slot = 1;
                ann.send(slot);
            }
            talkFor({&ann}, std::chrono::milliseconds(static_cast<int>(seconds * 1000)));
            const int before = ann.updatesReceived;
            ann.destroy(ground);
            CHECK(waitFor({&ann}, [&] { return ann.updatesReceived > before; }));
            return ann.get(ground) == Block::AIR;
        };
        // The land far away: answered twice when asked twice, but not for nonsense
        ann.requestFarTile(2, 1, -1);
        ann.requestFarTile(3, 0, 0);
        ann.requestFarTile(0, 2000000000, 5);
        ann.requestFarTile(1, std::numeric_limits<int>::min(), 0);
        ann.requestFarTile(0, 200, 0);
        ann.requestFarTile(0, 3, 4);
        CHECK(waitFor({&ann}, [&] { return ann.farTiles.size() == 2; }));
        ann.requestFarTile(2, 1, -1);
        CHECK(waitFor({&ann}, [&] { return ann.farTiles.size() == 3; }));
        CHECK(ann.farTiles.back() == (FarTerrain::Id{2, {1, -1}}));
        CHECK(!breakAfter(0.0, false));  // without digging
        CHECK(!breakAfter(0.0, true));   // too fast. No waiting in between: on a busy computer that can take any time
        CHECK(breakAfter(secondsToBreak(block, Item::NONE) + 0.05, true));
        start.y -= 1.0f; // into the hole, where the item lies
        ann.moveTo(start, sequence++);
        CHECK(waitFor({&ann}, [&] { return ann.items.inventory.countOf(drop) == 1; }));
        // Whoever comes now starts in the hole, not where the ground used to be.
        {
            TestClient bob("Bob");
            CHECK(waitFor({&ann, &bob}, [&] { return bob.isLoggedIn; }));
            CHECK(static_cast<int>(std::floor(bob.login.position.y)) == ground.y);
        }

        // Only what is in the hand can be placed, and it is gone afterwards.
        ann.place(ground, Block::DIAMOND_BLOCK);
        talkFor({&ann}, std::chrono::milliseconds(100));
        CHECK(ann.get(ground) == Block::AIR);
        TakeCreativePacket gift; // not allowed here
        gift.slot = 1;
        gift.item = Item::DIAMOND;
        ann.send(gift);
        SetGameModePacket creative;
        creative.mode = GameMode::CREATIVE;
        ann.send(creative);
        CraftPacket craft;
        craft.recipe = 0;
        ann.send(craft);
        talkFor({&ann}, std::chrono::milliseconds(100));
        CHECK(ann.status.mode == GameMode::SURVIVAL && ann.items.inventory.countOf(Item::DIAMOND) == 0 && ann.items.inventory.countOf(drop) == 1);

        // Falling from high up hurts, from very high up it kills. The dead come back at the start.
        const auto fallFrom = [&](float height) {
            const glm::vec3 low = ann.teleports ? ann.teleport.position : start;
            const float step = height / 12.0f; // the server reads 100 packets per tick at most
            for (float y = step; y < height; y += step) ann.moveTo(low + glm::vec3(0.0f, y, 0.0f), sequence++);
            for (float y = height; y > -2.0f * step; y -= step) ann.moveTo(low + glm::vec3(0.0f, y, 0.0f), sequence++);
        };
        fallFrom(10.0f);
        CHECK(waitFor({&ann}, [&] { return ann.status.health < 20; }));
        CHECK(ann.status.health >= 8);
        fallFrom(60.0f);
        CHECK(waitFor({&ann}, [&] { return ann.status.health == 0; }));
        ann.send(RespawnPacket{});
        CHECK(waitFor({&ann}, [&] { return ann.teleports == 1 && ann.status.health == 20; }));

        // A move from before the teleport is ignored, one that knows about it counts.
        ann.moveTo(ann.teleport.position + glm::vec3(0.0f, 1.0f, 0.0f), sequence++);
        talkFor({&ann}, std::chrono::milliseconds(100));
        CHECK(ann.lastAnswer.lastProcessedInputSequenceID < sequence - 1);
        ann.teleportCount = ann.teleport.teleportCount;
        ann.moveTo(ann.teleport.position + glm::vec3(0.0f, 1.0f, 0.0f), sequence++);
        CHECK(waitFor({&ann}, [&] { return ann.lastAnswer.lastProcessedInputSequenceID == sequence - 1; }));
    }
    server.stop();
    serverThread.join();

}
