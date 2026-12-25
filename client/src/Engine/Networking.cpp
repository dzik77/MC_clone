#include <Engine/Networking.hpp>
#include <Engine/Player.hpp>
#include <WorldGeneration/World.hpp>
#include <ChunkCompression.hpp>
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

void Networking::initialize(Player& player, World& world) {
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

bool Networking::connectToServer(std::string ip, uint16_t port)
{

    ENetAddress address;
    enet_address_set_host(&address, ip.c_str());
    address.port = port;

    serverPeer = enet_host_connect(client, &address, 2, 0);
    if (serverPeer == nullptr) {
        std::cerr << "No available peers for initiating an ENet connection." << std::endl;
        return false;
    }

    std::cout << "Attempting to connect to server at " << ip << ":" << port << "..." << std::endl;

    ENetEvent event;
    // Wait up to 5 seconds for the connection attempt to succeed
    if (enet_host_service(client, &event, 5000) > 0 &&
        event.type == ENET_EVENT_TYPE_CONNECT)
    {
        std::cout << "Successfully connected to server at " << ip << ":" << port << std::endl;
        enet_host_flush(client); // Ensure all packets are sent (3 step handshake)
        isReceiving = true;
        receiver = std::thread(&Networking::receiveInBackground, this);
        return true;
    }
    else
    {
        // Connection failed or timed out
        enet_peer_reset(serverPeer);
        serverPeer = nullptr;
        std::cout << "Failed to connect to server at " << ip << ":" << port << std::endl;
        return false;
    }
}

void Networking::disconnect() {
    isReceiving = false;
    if (receiver.joinable()) receiver.join();
    // Without this the server keeps the player until its connection times out.
    if (!serverPeer) return;
    enet_peer_disconnect_now(serverPeer, 0);
    enet_host_flush(client);
    serverPeer = nullptr;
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
    send(packet, 1, 0);

    clientStateHistory.push_back(state);

}

void Networking::sendPlaceBlockPacket(glm::ivec3 position, Block block) {
    PlaceBlockPacket packet;
    packet.position = position;
    packet.block = block;
    send(packet, 0, ENET_PACKET_FLAG_RELIABLE);
}

void Networking::sendDestroyBlockPacket(glm::ivec3 position) {
    DestroyBlockPacket packet;
    packet.position = position;
    send(packet, 0, ENET_PACKET_FLAG_RELIABLE);
}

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
        default:
            std::cerr << "Unknown packet type received: " << static_cast<int>(message.bytes[0]) << std::endl;
            break;
    }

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
