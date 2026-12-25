#include <Engine/Networking.hpp>
#include <Engine/Player.hpp>
#include <WorldGeneration/World.hpp>
#include <ByteStream.hpp>
#include <ChunkCompression.hpp>
#include <Entities/RemoteEntities.hpp>
#include <Engine/Clock.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>

namespace {
    // Copies the packet out of the received bytes. False when the length is wrong.
    template <typename Packet>
    bool read(const std::vector<uint8_t>& bytes, Packet& packet) {
        if (bytes.size() != sizeof(Packet)) {
            std::cerr << "Warning: Packet of type " << static_cast<int>(bytes[0]) << " has the wrong length: " << bytes.size() << std::endl;
            return false;
        }
        std::memcpy(static_cast<void*>(&packet), bytes.data(), sizeof(Packet));
        return true;
    }
}

Networking::~Networking() {
    disconnect();
    if (client) enet_host_destroy(client);
}

void Networking::initialize(Player& player, World& world, RemoteEntities& entities, PlayerState& state) {
    this->state = &state;
    this->entities = &entities;
    this->player = &player;
    this->world = &world;
    client = enet_host_create(nullptr, 1, 2, 0, 0);
    if (client == nullptr) {
        throw std::runtime_error("Failed to create ENet client host.");
    }
}

// ---------------------------------------------------------------------------------------------
// Connection
// ---------------------------------------------------------------------------------------------

Networking::LoginResult Networking::connectToServer(const std::string& host, uint16_t port, const std::string& name) {

    using Clock = std::chrono::steady_clock;
    disconnect();
    messages.clear();
    clientStateHistory.clear();
    currentSequenceID = 1;
    lastAnsweredSequenceID = 0;
    teleportCount = 0;
    *state = {};
    entities->clear();
    problem = "The server at " + host + ":" + std::to_string(port) + " does not answer.";

    ENetAddress address;
    if (enet_address_set_host(&address, host.c_str()) != 0) {
        problem = "There is no computer called " + host + ".";
        return LoginResult::REFUSED; // trying again would not help
    }
    address.port = port;
    serverPeer = enet_host_connect(client, &address, 2, 0);
    if (!serverPeer) return LoginResult::NO_ANSWER;
    enet_peer_timeout(serverPeer, PEER_TIMEOUT_LIMIT, PEER_TIMEOUT_MIN, PEER_TIMEOUT_MAX);

    std::optional<LoginResult> result;
    const Clock::time_point deadline = Clock::now() + std::chrono::seconds(5);
    while (!result && Clock::now() < deadline && !isStopping) {
        ENetEvent event;
        if (enet_host_service(client, &event, 50) <= 0) continue;
        if (event.type == ENET_EVENT_TYPE_CONNECT) {
            ByteWriter login;
            login.write(PacketType::Login);
            login.write(PROTOCOL_VERSION);
            login.writeString(name);
            enet_peer_send(serverPeer, 0, enet_packet_create(login.bytes.data(), login.bytes.size(), ENET_PACKET_FLAG_RELIABLE));
            enet_host_flush(client);
        } else if (event.type == ENET_EVENT_TYPE_DISCONNECT) {
            serverPeer = nullptr;
            return LoginResult::NO_ANSWER;
        } else if (event.type == ENET_EVENT_TYPE_RECEIVE) {
            const uint8_t* data = event.packet->data;
            const size_t length = event.packet->dataLength;
            if (const auto accepted = readPacket<LoginAcceptedPacket>(data, length); accepted && accepted->type == PacketType::LoginAccepted) {
                player->setPosition(accepted->position);
                player->setRotation(accepted->yaw, accepted->pitch);
                state->dimension = std::min<DimensionId>(accepted->dimension, Dimension::COUNT - 1); // Game enters it
                result = LoginResult::ACCEPTED;
            } else if (length > 0 && static_cast<PacketType>(data[0]) == PacketType::LoginRejected) {
                ByteReader in(data, length);
                in.read<PacketType>();
                problem = in.readString();
                result = LoginResult::REFUSED;
            }
            enet_packet_destroy(event.packet);
        }
    }
    if (result != LoginResult::ACCEPTED) {
        enet_peer_disconnect_now(serverPeer, 0); // so that the server does not keep the name
        serverPeer = nullptr;
        return result.value_or(LoginResult::NO_ANSWER);
    }
    problem.clear();
    isServerThere = true;
    isReceiving = true;
    receiver = std::thread(&Networking::receiveInBackground, this);
    return *result;

}

void Networking::disconnect() {
    isReceiving = false;
    if (receiver.joinable()) receiver.join();
    // Without this the server keeps the player until its connection times out.
    if (!serverPeer) return;
    enet_peer_disconnect_now(serverPeer, 0);
    enet_host_flush(client);
    serverPeer = nullptr;
    isServerThere = false;
}

// ---------------------------------------------------------------------------------------------
// Sending
// ---------------------------------------------------------------------------------------------

template <typename Packet>
void Networking::send(const Packet& packet, int channel, uint32_t flags) {
    std::lock_guard<std::mutex> lock(hostMutex);
    if (!serverPeer) return;
    ENetPacket* enetPacket = enet_packet_create(&packet, sizeof(Packet), flags);
    if (enet_peer_send(serverPeer, channel, enetPacket) < 0) enet_packet_destroy(enetPacket);
    enet_host_flush(client);
}

void Networking::sendPlayerMovePacket(SavedClientState state) {

    state.sequenceID = currentSequenceID++;

    PlayerMovePacket packet;
    packet.sequenceID = state.sequenceID;
    packet.position = state.predictedPosition;
    packet.yaw = state.yaw;
    packet.pitch = state.pitch;
    packet.teleportCount = teleportCount;
    send(packet, 1, 0);

    clientStateHistory.push_back(state);

}

void Networking::sendPlaceBlockPacket(glm::ivec3 position, Block block) {
    PlaceBlockPacket packet;
    packet.teleportCount = teleportCount;
    packet.position = position;
    packet.block = block;
    send(packet, 0, ENET_PACKET_FLAG_RELIABLE);
}

void Networking::sendDestroyBlockPacket(glm::ivec3 position) {
    DestroyBlockPacket packet;
    packet.teleportCount = teleportCount;
    packet.position = position;
    send(packet, 0, ENET_PACKET_FLAG_RELIABLE);
}

void Networking::sendSelectSlot(int slot) {
    SelectSlotPacket packet;
    packet.slot = static_cast<uint8_t>(slot);
    send(packet);
}

void Networking::sendMoveItems(int from, int to, int count) {
    MoveItemsPacket packet;
    packet.from = static_cast<uint8_t>(from);
    packet.to = static_cast<uint8_t>(to);
    packet.count = static_cast<uint8_t>(count);
    state->inventory.move(from, to, count); // shown at once, the server's answer replaces it
    send(packet);
}

void Networking::sendCraft(int recipe) {
    CraftPacket packet;
    packet.recipe = static_cast<uint16_t>(recipe);
    send(packet);
}

void Networking::sendTakeCreative(int slot, Item item) {
    TakeCreativePacket packet;
    packet.slot = static_cast<uint8_t>(slot);
    packet.item = item;
    send(packet);
}

void Networking::sendSetGameMode(GameMode mode) {
    SetGameModePacket packet;
    packet.mode = mode;
    send(packet);
}

void Networking::sendStartDigging(glm::ivec3 position) {
    StartDiggingPacket packet;
    packet.teleportCount = teleportCount;
    packet.position = position;
    send(packet);
}

void Networking::sendAttack(EntityId target) {
    AttackPacket packet;
    packet.target = target;
    send(packet);
}

void Networking::sendUseItem() { send(UseItemPacket{}); }

void Networking::sendChat(const std::string& text) {
    ByteWriter out;
    out.write(PacketType::Chat);
    out.writeString(text.substr(0, MAX_CHAT_LENGTH));
    std::lock_guard<std::mutex> lock(hostMutex);
    if (serverPeer) enet_peer_send(serverPeer, 0, enet_packet_create(out.bytes.data(), out.bytes.size(), ENET_PACKET_FLAG_RELIABLE));
}

void Networking::sendUseBucket(glm::ivec3 position, Item bucket) {
    UseBucketPacket packet;
    packet.item = bucket;
    packet.teleportCount = teleportCount;
    packet.position = position;
    send(packet);
}
void Networking::sendUseBlock(glm::ivec3 position) {
    UseBlockPacket packet;
    packet.teleportCount = teleportCount;
    packet.position = position;
    send(packet);
}

void Networking::sendDropItem(int slot, int count) {
    DropItemPacket packet;
    packet.slot = static_cast<uint8_t>(slot);
    packet.count = static_cast<uint8_t>(count);
    send(packet);
}

void Networking::sendFarTileRequest(FarTerrain::Id id) {
    FarTileRequestPacket packet;
    packet.level = static_cast<uint8_t>(id.level);
    packet.x = id.position.x;
    packet.z = id.position.y;
    send(packet);
}

void Networking::sendCreepiness(Creepiness creepiness) {
    SetCreepinessPacket packet;
    packet.creepiness = creepiness;
    send(packet);
}

void Networking::sendRespawn() { send(RespawnPacket{}); }

// ---------------------------------------------------------------------------------------------
// Receiving
// ---------------------------------------------------------------------------------------------

void Networking::receiveInBackground() {
    while (isReceiving) {
        std::vector<ENetPacket*> packets;
        {
            std::lock_guard<std::mutex> lock(hostMutex);
            ENetEvent event;
            while (enet_host_service(client, &event, 0) > 0) {
                if (event.type == ENET_EVENT_TYPE_RECEIVE) packets.push_back(event.packet);
                if (event.type == ENET_EVENT_TYPE_DISCONNECT) {
                    std::cout << "Disconnected from server." << std::endl;
                    serverPeer = nullptr;
                    isServerThere = false;
                    std::lock_guard<std::mutex> messageLock(messagesMutex);
                    problem = "The connection to the server ended.";
                }
            }
        }
        // Unpacking takes a while, so it happens without the lock.
        std::vector<Message> unpacked;
        for (ENetPacket* packet : packets) {
            if (auto message = unpack(*packet)) unpacked.push_back(std::move(*message));
            enet_packet_destroy(packet);
        }
        if (!unpacked.empty()) {
            std::lock_guard<std::mutex> lock(messagesMutex);
            std::move(unpacked.begin(), unpacked.end(), std::back_inserter(messages));
        }
        // Sleeps until something arrives, but at most two milliseconds: ENet also has to repeat lost packets.
        enet_uint32 condition = ENET_SOCKET_WAIT_RECEIVE;
        enet_socket_wait(client->socket, &condition, 2);
    }
}

std::optional<Networking::Message> Networking::unpack(const ENetPacket& packet) {
    if (packet.dataLength == 0) return std::nullopt;
    Message message;
    if (static_cast<PacketType>(packet.data[0]) == PacketType::FarTile) {
        message.farTile = FarTerrain::decode(packet.data, packet.dataLength);
        if (!message.farTile) return std::nullopt;
        return message;
    }
    if (static_cast<PacketType>(packet.data[0]) != PacketType::Chunk) {
        message.bytes.assign(packet.data, packet.data + packet.dataLength);
        return message;
    }
    ChunkPacketHeader header;
    ReceivedColumn column;
    if (packet.dataLength < sizeof(header)
        || !ChunkCompression::decodeColumn(packet.data + sizeof(header), packet.dataLength - sizeof(header), column.blocks)) {
        std::cerr << "Warning: Received a damaged column" << std::endl;
        return std::nullopt;
    }
    std::memcpy(static_cast<void*>(&header), packet.data, sizeof(header));
    column.position = {header.x, header.z};
    column.climate = header.climate;
    for (Biome& biome : column.climate.biome) if (biome >= Biome::COUNT) biome = Biome::PLAINS;
    message.column = std::move(column);
    return message;
}

void Networking::pollEvents() {
    std::vector<Message> received;
    {
        std::lock_guard<std::mutex> lock(messagesMutex);
        received.swap(messages);
    }
    // In the order they came, so that an edit always finds the column it belongs to.
    for (Message& message : received) handleMessage(message);
}

void Networking::handleMessage(Message& message) {

    if (message.column) {
        world->loadColumn(std::move(*message.column));
        return;
    }
    if (message.farTile) return world->addFarTile(*message.farTile);
    switch (static_cast<PacketType>(message.bytes[0])) {
        case PacketType::ServerAuthoritativeState: {
            ServerAuthoritativeStatePacket packet;
            if (read(message.bytes, packet)) handleServerState(packet);
            break;
        }
        case PacketType::BlockUpdate: {
            BlockUpdatePacket packet;
            if (read(message.bytes, packet)) world->updateBlock(packet.position, packet.block);
            break;
        }
        case PacketType::UnloadChunkColumn: {
            UnloadChunkColumnPacket packet;
            if (read(message.bytes, packet)) world->unloadChunkColumn({packet.chunkColumnX, packet.chunkColumnZ});
            break;
        }
        case PacketType::InventoryState: {
            InventoryStatePacket packet;
            if (!read(message.bytes, packet)) break;
            state->inventory = packet.inventory;
            if (!state->hasInventory) state->selectedSlot = std::min<int>(packet.selectedSlot, Inventory::HOTBAR - 1);
            state->hasInventory = true;
            break;
        }
        case PacketType::PlayerStatus: {
            PlayerStatusPacket packet;
            if (!read(message.bytes, packet)) break;
            state->mode = packet.mode;
            state->health = packet.health;
            break;
        }
        case PacketType::Teleport: {
            TeleportPacket packet;
            if (read(message.bytes, packet)) handleTeleport(packet);
            break;
        }
        case PacketType::WorldTime: {
            WorldTimePacket packet;
            // A small difference is only the way through the network. Correcting it would make the sun twitch.
            if (!read(message.bytes, packet)) break;
            if (std::abs(state->worldTime - packet.time) > 30.0) state->worldTime = packet.time;
            state->rain = packet.rain / 255.0f;
            if (state->shownRain < 0.0f) state->shownRain = state->rain;
            break;
        }
        case PacketType::ChatLine: {
            ByteReader in(message.bytes.data(), message.bytes.size());
            in.read<PacketType>();
            const std::string sender = in.readString(), text = in.readString();
            if (!in.isComplete()) break;
            state->chat.push_back({sender, text, secondsSinceStart()});
            if (state->chat.size() > 100) state->chat.pop_front();
            break;
        }
        case PacketType::EntitySpawn:
        case PacketType::EntityDespawn:
        case PacketType::EntityStates:
            handleEntities(message);
            break;
        default:
            std::cerr << "Unknown packet type received: " << static_cast<int>(message.bytes[0]) << std::endl;
            break;
    }

}

void Networking::handleEntities(const Message& message) {
    ByteReader in(message.bytes.data(), message.bytes.size());
    switch (in.read<PacketType>()) {
        case PacketType::EntitySpawn: {
            const EntityId id = in.read<EntityId>();
            const EntityType type = in.read<EntityType>();
            const std::string name = in.readString();
            if (in.isComplete()) entities->spawn(id, type, name);
            break;
        }
        case PacketType::EntityDespawn: {
            if (const auto packet = readPacket<EntityDespawnPacket>(message.bytes.data(), message.bytes.size())) entities->despawn(packet->id);
            break;
        }
        case PacketType::EntityStates: {
            // These packets may overtake or follow a teleport. What is said about another place is of no use.
            if (in.read<DimensionId>() != state->dimension) break;
            const uint32_t tick = in.read<uint32_t>();
            if (in.hasFailed()) break;
            entities->synchronizeClock(tick, secondsSinceStart());
            while (!in.isComplete()) {
                const EntityState state = in.read<EntityState>();
                if (in.hasFailed()) break;
                entities->addState(tick, state);
            }
            break;
        }
        default:
            break;
    }
}

void Networking::handleTeleport(const TeleportPacket& teleport) {
    teleportCount = teleport.teleportCount;
    if (teleport.dimension != state->dimension && teleport.dimension < Dimension::COUNT) {
        // Everything known so far is about the place we have left. The server sends the new one from here on.
        state->dimension = teleport.dimension;
        world->enter(teleport.dimension);
        entities->clear();
    }
    player->setPosition(teleport.position);
    player->setRotation(teleport.yaw, teleport.pitch);
    player->restoreMotion(glm::vec3(0.0f), false);
    state->wasTeleported = true;
    // Whatever the server still says about older moves is about the old place.
    clientStateHistory.clear();
    lastAnsweredSequenceID = currentSequenceID - 1;
}

void Networking::handleServerState(const ServerAuthoritativeStatePacket& serverState) {

    // Corrections and confirmations travel on different channels, so a correction can arrive after the
    // confirmation of a later move. By then the server has moved on, and following it would throw the
    // player back.
    if (serverState.lastProcessedInputSequenceID <= lastAnsweredSequenceID) return;
    lastAnsweredSequenceID = serverState.lastProcessedInputSequenceID;

    std::optional<SavedClientState> confirmed;
    while (!clientStateHistory.empty() && clientStateHistory.front().sequenceID <= serverState.lastProcessedInputSequenceID) {
        confirmed = clientStateHistory.front();
        clientStateHistory.pop_front();
    }
    if (!serverState.wasRejected) return;

    correctionCount++;
    player->setPosition(serverState.truePosition);
    if (clientStateHistory.size() > MAX_CLIENT_STATE_HISTORY) {
        // Too much to play again without a visible pause (this happens when answers get delayed).
        std::cerr << "Warning: dropping " << clientStateHistory.size() << " unacknowledged inputs after large desync." << std::endl;
        clientStateHistory.clear();
        return;
    }
    if (confirmed) player->restoreMotion(confirmed->velocity, confirmed->onGround);

    // The mouse has moved on since these moves were made. Replay them looking the way the player
    // looked back then, and return to the present view afterwards.
    const float yaw = player->getYaw(), pitch = player->getPitch();
    for (SavedClientState& state : clientStateHistory) {
        player->setRotation(state.yaw, state.pitch);
        if (state.wasSimulated) player->move(state.input);
        else player->standStill();
        const uint32_t sequenceID = state.sequenceID;
        state = player->getState(state.input, state.wasSimulated);
        state.sequenceID = sequenceID;
    }
    player->setRotation(yaw, pitch);

}
