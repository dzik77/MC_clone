// What the server does with each packet from a client. Everything here runs on the main thread.
//
// Nothing in a packet is trusted. Its length is checked before it is read, and every wish of a player
// is checked against the rules before the world changes.
#include <Server.hpp>
#include <ByteStream.hpp>
#include <PlayerName.hpp>
#include <cmath>

namespace {
    // Far more than a player can move in a tick. It limits how much work one packet can cause.
    constexpr float MAX_MOVE = 300.0f;
    constexpr int MAX_PACKETS_PER_TICK = 100;
    // The server hears of moves and clicks at slightly different times, so it is a little more generous.
    constexpr float REACH_TOLERANCE = 1.5f;
    constexpr float WORLD_LIMIT = 8'000'000.0f; // beyond this a float cannot tell half blocks apart

}

bool Server::isInsideWorld(glm::vec3 position) {
    // Written so that NaN fails too
    return std::abs(position.x) <= WORLD_LIMIT && std::abs(position.y) <= WORLD_LIMIT && std::abs(position.z) <= WORLD_LIMIT;
}

void Server::sendBytes(ENetPeer* peer, int channel, const void* data, size_t length, uint32_t flags) {
    ENetPacket* packet = enet_packet_create(data, length, flags);
    // Fails when the connection is just being closed.
    if (enet_peer_send(peer, channel, packet) < 0) enet_packet_destroy(packet);
}

void Server::sendUnloadChunkColumnPacket(ENetPeer* peer, glm::ivec2 chunkColumnPos) {
    UnloadChunkColumnPacket packet;
    packet.chunkColumnX = chunkColumnPos.x;
    packet.chunkColumnZ = chunkColumnPos.y;
    send(peer, packet);
}

void Server::handlePacket(ENetPeer* peer, const uint8_t* data, size_t length) {

    if (length == 0) return;
    const PacketType type = static_cast<PacketType>(data[0]);
    auto it = players.find(idOf(peer));
    if (it == players.end()) {
        if (type == PacketType::Login) handleLogin(peer, data, length);
        return;
    }
    if (++it->second.packetsThisTick > MAX_PACKETS_PER_TICK) return;
    switch (type) {
        case PacketType::PlayerMove:
            if (const auto packet = readPacket<PlayerMovePacket>(data, length)) handleMove(it->second, *packet);
            break;
        case PacketType::PlaceBlock:
            if (const auto packet = readPacket<PlaceBlockPacket>(data, length)) {
                if (packet->block != Block::AIR) editBlock(it->first, packet->position, packet->block);
            }
            break;
        case PacketType::DestroyBlock:
            if (const auto packet = readPacket<DestroyBlockPacket>(data, length)) editBlock(it->first, packet->position, Block::AIR);
            break;
        default:
            break;
    }

}

// ---------------------------------------------------------------------------------------------
// Login
// ---------------------------------------------------------------------------------------------

void Server::handleLogin(ENetPeer* peer, const uint8_t* data, size_t length) {
    ByteReader in(data, length);
    in.read<PacketType>();
    const uint16_t version = in.read<uint16_t>();
    // The rest of the packet may look different in another version, so this is checked first.
    if (in.hasFailed() || version != PROTOCOL_VERSION) {
        return rejectLogin(peer, version < PROTOCOL_VERSION ? "Your game is older than the server. Please update it."
                                                            : "The server is older than your game.");
    }
    const std::string name = in.readString();
    if (!in.isComplete() || !isValidPlayerName(name)) {
        return rejectLogin(peer, "A name has 1 to 16 letters, digits or underscores.");
    }
    for (const auto& [id, player] : players) {
        if (player.name != name) continue;
        // After a crash the old connection stays open for a while. A living client answers twice a second.
        constexpr enet_uint32 SILENCE = 3000; // milliseconds
        if (enet_time_get() - player.peer->lastReceiveTime < SILENCE) return rejectLogin(peer, name + " is already playing here.");
        ENetPeer* old = player.peer;
        removePlayer(old);
        enet_peer_reset(old);
        break;
    }
    addPlayer(peer, name);
}

void Server::rejectLogin(ENetPeer* peer, const std::string& reason) {
    ByteWriter out;
    out.write(PacketType::LoginRejected);
    out.writeString(reason);
    sendBytes(peer, 0, out.bytes.data(), out.bytes.size(), ENET_PACKET_FLAG_RELIABLE);
    enet_peer_disconnect_later(peer, 0); // after the reason has arrived
    std::cout << "Login refused: " << reason << std::endl;
}

// ---------------------------------------------------------------------------------------------
// Moving
// ---------------------------------------------------------------------------------------------

void Server::handleMove(Player& player, const PlayerMovePacket& packet) {

    if (packet.sequenceID <= player.lastProcessedInputSequenceID) return; // arrived late
    player.lastProcessedInputSequenceID = packet.sequenceID;

    if (std::isfinite(packet.yaw) && std::isfinite(packet.pitch)) {
        player.yaw = std::remainder(packet.yaw, 360.0f);
        player.pitch = glm::clamp(packet.pitch, -90.0f, 90.0f);
    }

    // The server walks its own copy of the player towards the wanted position. Where the ground has not
    // been generated yet, the player waits.
    const bool isPossible = isInsideWorld(packet.position) && glm::distance(packet.position, player.position) <= MAX_MOVE
                         && world.isGenerated(ChunkMath::columnOf(player.position)) && world.isGenerated(ChunkMath::columnOf(packet.position));
    if (isPossible) {
        Entity entity;
        entity.position = player.position;
        entity.velocity = packet.position - player.position;
        setBoundingBoxForPlayer(entity);
        player.position += updateEntity(entity, 1.0f, world);
        player.onGround = checkOnGround(entity, world);
    }

    ServerAuthoritativeStatePacket answer;
    answer.lastProcessedInputSequenceID = packet.sequenceID;
    answer.truePosition = player.position;
    const glm::vec3 difference = glm::abs(player.position - packet.position);
    answer.wasRejected = !(difference.x <= 0.001f && difference.y <= 0.001f && difference.z <= 0.001f);
    if (answer.wasRejected) {
        send(player.peer, answer); // a correction must arrive
    } else {
        // A confirmation may get lost: the next one confirms everything before it as well.
        sendBytes(player.peer, 1, &answer, sizeof(answer), 0);
    }

}

// ---------------------------------------------------------------------------------------------
// Breaking and placing
// ---------------------------------------------------------------------------------------------

namespace {
    // The lowest layer stays, or players would fall out of the world.
    bool isEditable(glm::ivec3 position) {
        constexpr int LIMIT = static_cast<int>(WORLD_LIMIT);
        return position.y >= 1 && ChunkMath::isInsideHeight(position.y) && position.x > -LIMIT && position.x < LIMIT && position.z > -LIMIT && position.z < LIMIT;
    }
}

std::string Server::checkEdit(const Player& player, glm::ivec3 position, Block block) const {
    if (!isEditable(position)) return "outside the world";
    if (!isKnownBlock(block) || isLiquid(block)) return "not a block that can be placed";
    const glm::vec3 lowest(position), highest = lowest + 1.0f;
    if (options.checksReach) {
        const glm::vec3 eyes = player.position + glm::vec3(0.0f, PLAYER_EYE_HEIGHT, 0.0f);
        if (glm::distance(eyes, glm::clamp(eyes, lowest, highest)) > PLAYER_REACH + REACH_TOLERANCE) return "too far away";
    }
    const glm::ivec2 column = ChunkMath::columnOf(position);
    if (!world.isGenerated(column) || !player.loadedChunkColumns.contains(column)) return "not loaded";

    const Block current = world.getBlockAt(position);
    if (block == Block::AIR) return isTargetable(current) && infoOf(current).hardness >= 0.0f ? "" : "nothing to break";
    if (!isReplaceable(current)) return "occupied";
    if (!isSolid(block)) return "";
    for (const auto& [id, other] : players) {
        Entity body;
        body.position = other.position;
        setBoundingBoxForPlayer(body);
        // Standing right next to the block is fine.
        constexpr float MARGIN = 0.05f;
        if (glm::all(glm::lessThan(body.boundingBox.min + MARGIN, highest)) && glm::all(glm::greaterThan(body.boundingBox.max - MARGIN, lowest))) {
            return "a player is in the way";
        }
    }
    return "";
}

void Server::editBlock(PlayerId authorId, glm::ivec3 position, Block block) {

    const Player& author = players.at(authorId);
    BlockUpdatePacket packet;
    packet.position = position;
    if (!checkEdit(author, position, block).empty()) {
        // The author has already changed the block on their own screen. Tell them what is really there.
        if (!isEditable(position) || !world.isGenerated(ChunkMath::columnOf(position))) return;
        packet.block = world.getBlockAt(position);
        send(author.peer, packet);
        return;
    }
    world.updateBlock(position, block);
    packet.block = block;
    // Everybody who can see the column, the author too. When two players edit the same block at the same
    // time, all of them then end up with what the server decided last.
    for (PlayerId id : world.getSubscribers(ChunkMath::columnOf(position))) send(players.at(id).peer, packet);

}
