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
    constexpr uint32_t TICKS_BETWEEN_DROPS = 6; // or one player could cover the ground with items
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
    // After a pause of the network many moves arrive at once. The ones left out do not matter, because each
    // says where the player is, not how far it went. A lost click would matter, so moves are counted apart.
    if (type == PacketType::PlayerMove) {
        if (++it->second.movesThisTick > MAX_PACKETS_PER_TICK) return;
        if (const auto packet = readPacket<PlayerMovePacket>(data, length)) handleMove(it->second, *packet);
        return;
    }
    if (++it->second.packetsThisTick > MAX_PACKETS_PER_TICK) return;
    switch (type) {
        case PacketType::SelectSlot:
            // Also for the dead, or the client would hold something else than the server believes.
            if (const auto packet = readPacket<SelectSlotPacket>(data, length); packet && packet->slot < Inventory::HOTBAR) {
                const Item before = it->second.heldItem();
                it->second.selectedSlot = packet->slot;
                if (it->second.heldItem() != before) it->second.isDigging = false; // another tool starts again
            }
            break;
        case PacketType::MoveItems:
        case PacketType::Craft:
        case PacketType::TakeCreative:
        case PacketType::SetGameMode:
        case PacketType::UseItem:
        case PacketType::DropItem:
            handleInventoryPacket(it->first, it->second, data, length);
            break;
        case PacketType::StartDigging:
            if (const auto packet = readPacket<StartDiggingPacket>(data, length); packet && packet->teleportCount == it->second.teleportCount) {
                it->second.digPosition = packet->position;
                it->second.digStartTick = currentTick;
                it->second.isDigging = true;
            }
            break;
        case PacketType::Chat:
            handleChat(it->first, it->second, data, length);
            break;
        case PacketType::UseBucket:
            if (const auto packet = readPacket<UseBucketPacket>(data, length); packet && packet->teleportCount == it->second.teleportCount) useBucket(it->second, packet->position, packet->item);
            break;
        case PacketType::UseBlock:
            if (const auto packet = readPacket<UseBlockPacket>(data, length); packet && packet->teleportCount == it->second.teleportCount) useBlock(it->second, packet->position);
            break;
        case PacketType::FarTileRequest:
            if (const auto packet = readPacket<FarTileRequestPacket>(data, length); packet && packet->level < FarTerrain::LEVELS) {
                // Checked before anything is multiplied, so that huge numbers cannot overflow.
                constexpr int LIMIT = static_cast<int>(WORLD_LIMIT) / 64;
                if (std::abs(static_cast<int64_t>(packet->x)) > LIMIT || std::abs(static_cast<int64_t>(packet->z)) > LIMIT) break;
                const FarTerrain::Id id{packet->level, {packet->x, packet->z}};
                if (id.distanceTo({it->second.position.x, it->second.position.z}) <= FarTerrain::REQUEST_RADIUS) worldOf(it->second).requestFarTile(id, it->first);
            }
            break;
        case PacketType::SetCreepiness:
            if (const auto packet = readPacket<SetCreepinessPacket>(data, length); packet && packet->creepiness <= Creepiness::NORMAL) it->second.creepiness = packet->creepiness;
            break;
        case PacketType::Attack:
            if (const auto packet = readPacket<AttackPacket>(data, length)) attack(it->first, it->second, packet->target);
            break;
        case PacketType::Respawn:
            if (!it->second.isAlive()) {
                it->second.health = Player::FULL_HEALTH;
                it->second.hasStatusChanged = true;
                World& home = *worlds[Dimension::NORMAL];
                const std::optional<BedRecord> bed = save.findBed(it->second.name);
                const std::optional<glm::vec3> place = bed ? home.findWakeUpPlace(bed->position, bed->feet) : std::nullopt;
                if (bed && !place) sendChat(it->second.peer, "", "Your bed is gone, or there is no room next to it.");
                teleport(it->first, it->second, Dimension::NORMAL, place.value_or(home.getSpawn()), 0.0f, 0.0f);
            }
            break;
        case PacketType::PlaceBlock:
            if (const auto packet = readPacket<PlaceBlockPacket>(data, length)) {
                if (packet->block != Block::AIR) editBlock(it->first, packet->position, packet->block, packet->teleportCount);
            }
            break;
        case PacketType::DestroyBlock:
            if (const auto packet = readPacket<DestroyBlockPacket>(data, length)) editBlock(it->first, packet->position, Block::AIR, packet->teleportCount);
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

// The free camera of the creative mode flies through mountains, and faster than the world is made. The copy
// on the server would stop at the first rock and never catch up, and the player would get no more land.
// So it jumps after the camera as soon as it is further behind than anybody could walk.
void Server::followFlight(Player& player, glm::vec3 target) const {
    constexpr float FURTHEST_WALK = 16.0f;
    const World& world = worldOf(player);
    glm::vec3 way = target - player.position;
    if (player.mode != GameMode::CREATIVE || glm::length(way) <= FURTHEST_WALK) return;
    if (glm::length(way) > MAX_MOVE) way *= MAX_MOVE / glm::length(way);
    // To the target, or else half as far, and so on, until there is a place with air
    for (; glm::length(way) > 1.0f; way *= 0.5f) {
        const glm::vec3 place = player.position + way;
        if (!world.isGenerated(ChunkMath::columnOf(place))) continue;
        bool isFree = place.y > 0.0f;
        for (float x : {-0.3f, 0.3f}) for (float z : {-0.3f, 0.3f}) for (float y : {0.0f, 0.9f, 1.8f}) isFree = isFree && !isSolid(world.getBlockAt(glm::floor(place + glm::vec3(x, y, z))));
        if (!isFree) continue;
        player.position = place;
        return;
    }
}

void Server::handleMove(Player& player, const PlayerMovePacket& packet) {

    if (packet.sequenceID <= player.lastProcessedInputSequenceID) return; // arrived late
    player.lastProcessedInputSequenceID = packet.sequenceID;
    if (packet.teleportCount != player.teleportCount || !player.isAlive()) return;

    if (std::isfinite(packet.yaw) && std::isfinite(packet.pitch)) {
        player.yaw = std::remainder(packet.yaw, 360.0f);
        player.pitch = glm::clamp(packet.pitch, -90.0f, 90.0f);
    }

    World& world = worldOf(player);
    // The server walks its own copy of the player towards the wanted position. Where the ground has not
    // been generated yet, the player waits.
    if (isInsideWorld(packet.position)) followFlight(player, packet.position);
    const bool isPossible = isInsideWorld(packet.position) && glm::distance(packet.position, player.position) <= MAX_MOVE
                         && world.isGenerated(ChunkMath::columnOf(player.position)) && world.isGenerated(ChunkMath::columnOf(packet.position));
    if (isPossible) {
        Entity entity;
        entity.position = player.position;
        entity.velocity = packet.position - player.position;
        setBoundingBoxForPlayer(entity);
        player.position += updateEntity(entity, 1.0f, world);
        player.onGround = checkOnGround(entity, world);
        player.highestFall = std::max(player.highestFall, player.position.y); // several moves can arrive in one tick
        // Also for doors: the last of these moves may already be on the other side.
        const glm::vec3 feet = player.position + glm::vec3(0.0f, 0.3f, 0.0f);
        if (!player.enteredPortal && isPortal(world.getBlockAt(glm::floor(feet)))) player.enteredPortal = player.position;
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

namespace {
    bool isNearTable(glm::vec3 player, const World& world) {
        constexpr int RADIUS = 5;
        const glm::ivec3 middle = glm::floor(player);
        for (int x = -RADIUS; x <= RADIUS; x++) for (int y = -RADIUS; y <= RADIUS; y++) for (int z = -RADIUS; z <= RADIUS; z++) {
            if (world.getBlockAt(middle + glm::ivec3(x, y, z)) == Block::CRAFTING_TABLE) return true;
        }
        return false;
    }
}

bool Server::isSomebodyIn(DimensionId dimension, glm::ivec3 position) const {
    const glm::vec3 lowest(position), highest = lowest + 1.0f;
    return std::any_of(players.begin(), players.end(), [&](const auto& entry) {
        const Player& other = entry.second;
        if (!other.isAlive() || other.dimension != dimension) return false; // nobody can see them
        Entity body;
        body.position = other.position;
        setBoundingBoxForPlayer(body);
        // Standing right next to the block is fine.
        constexpr float MARGIN = 0.05f;
        return glm::all(glm::lessThan(body.boundingBox.min + MARGIN, highest)) && glm::all(glm::greaterThan(body.boundingBox.max - MARGIN, lowest));
    });
}

std::string Server::checkEdit(const Player& player, glm::ivec3 position, Block block) const {
    if (!isEditable(position)) return "outside the world";
    if (!player.isAlive()) return "dead";
    if (block != Block::AIR && !isKnownItem(itemOf(carriedForm(block)))) return "not a block that can be placed";
    const World& world = worldOf(player);
    const glm::vec3 lowest(position), highest = lowest + 1.0f;
    if (options.checksReach) {
        const glm::vec3 eyes = player.position + glm::vec3(0.0f, PLAYER_EYE_HEIGHT, 0.0f);
        if (glm::distance(eyes, glm::clamp(eyes, lowest, highest)) > PLAYER_REACH + REACH_TOLERANCE) return "too far away";
    }
    const glm::ivec2 column = ChunkMath::columnOf(position);
    if (!world.isGenerated(column) || !player.loadedChunkColumns.contains(column)) return "not loaded";

    const Block current = world.getBlockAt(position);
    const bool isSurvival = player.mode == GameMode::SURVIVAL;
    if (block == Block::AIR) {
        if (!isTargetable(current)) return "nothing to break";
        if (!isSurvival) return "";
        const float seconds = secondsToBreak(current, player.heldItem());
        if (seconds < 0.0f) return "unbreakable";
        if (seconds == 0.0f) return "";
        // The two messages can be delayed differently, so a little less time is accepted.
        const float elapsed = (currentTick - player.digStartTick) / static_cast<float>(TARGET_TPS);
        return player.isDigging && player.digPosition == position && elapsed >= seconds * 0.8f - 0.1f ? "" : "too fast";
    }
    if (isSurvival && blockOf(player.heldItem()) != carriedForm(block)) return "not in the hand";
    if (isDoor(block) && (!isEditable(position + glm::ivec3(0, 1, 0)) || !isReplaceable(world.getBlockAt(position + glm::ivec3(0, 1, 0))) || !isOpaque(world.getBlockAt(position - glm::ivec3(0, 1, 0))))) return "no room for a door";
    if (needsGround(block) && !carries(world.getBlockAt(position - glm::ivec3(0, 1, 0)), block)) return "needs ground";
    if (!isReplaceable(current)) return "occupied";
    if (!isSolid(block)) return "";
    return isSomebodyIn(player.dimension, position) || (isDoor(block) && isSomebodyIn(player.dimension, position + glm::ivec3(0, 1, 0))) ? "a player is in the way" : "";
}

void Server::editBlock(PlayerId authorId, glm::ivec3 position, Block block, uint8_t teleportCount) {

    Player& author = players.at(authorId);
    const World& world = worldOf(author);
    BlockUpdatePacket packet;
    packet.position = position;
    if (teleportCount != author.teleportCount || !checkEdit(author, position, block).empty()) {
        // The author has already changed the block on their own screen. Tell them what is really there.
        if (!ChunkMath::isInsideHeight(position.y) || !world.isGenerated(ChunkMath::columnOf(position))) return;
        packet.block = world.getBlockAt(position);
        send(author.peer, packet);
        author.hasInventoryChanged = true;
        return;
    }
    const bool isSurvival = author.mode == GameMode::SURVIVAL;
    if (block == Block::AIR) {
        author.isDigging = false;
        return breakBlock(author.dimension, position, author.heldItem(), isSurvival);
    }
    changeBlock(author.dimension, position, block);
    if (isDoor(block)) changeBlock(author.dimension, position + glm::ivec3(0, 1, 0), doorOf(doorForm(block) | DoorForm::UPPER));
    if (isSurvival) {
        ItemStack& held = author.inventory.slots[author.selectedSlot];
        if (--held.count == 0) held = {};
        author.hasInventoryChanged = true;
    }

}

void Server::useBlock(Player& player, glm::ivec3 position) {
    if (!canTouch(player, position)) return;
    const Block block = worldOf(player).getBlockAt(position);
    if (block == Block::BED) useBed(player, position);
    if (isDoor(block)) useDoor(player, position);
}

void Server::useDoor(Player& player, glm::ivec3 position) {
    const World& world = worldOf(player);
    const glm::ivec3 lower = position - glm::ivec3(0, doorForm(world.getBlockAt(position)) & DoorForm::UPPER ? 1 : 0, 0);
    const bool isOpen = doorForm(world.getBlockAt(position)) & DoorForm::OPEN;
    if (currentTick - player.lastDoorTick < 6) return; // everybody around is told each time
    player.lastDoorTick = currentTick;
    // A closed door is solid, so nobody may stand in it when it closes.
    if (isOpen) for (int half = 0; half < 2; half++) {
        const glm::ivec3 place = lower + glm::ivec3(0, half, 0);
        if (isSomebodyIn(player.dimension, place) || creatures.isIn(player.dimension, place)) return;
    }
    for (int half = 0; half < 2; half++) {
        const glm::ivec3 place = lower + glm::ivec3(0, half, 0);
        const Block now = world.getBlockAt(place);
        if (isDoor(now)) changeBlock(player.dimension, place, doorOf(doorForm(now) ^ DoorForm::OPEN));
    }
}

bool Server::canTouch(const Player& player, glm::ivec3 position) const {
    if (!player.isAlive() || !isEditable(position)) return false;
    const glm::vec3 eyes = player.position + glm::vec3(0.0f, PLAYER_EYE_HEIGHT, 0.0f), lowest(position);
    if (options.checksReach && glm::distance(eyes, glm::clamp(eyes, lowest, lowest + 1.0f)) > PLAYER_REACH + REACH_TOLERANCE) return false;
    const glm::ivec2 column = ChunkMath::columnOf(position);
    return worldOf(player).isGenerated(column) && player.loadedChunkColumns.contains(column);
}

void Server::useBucket(Player& player, glm::ivec3 position, Item meant) {
    ItemStack& held = player.inventory.slots[player.selectedSlot];
    const bool isEmpty = held.item == Item::BUCKET;
    if (held.item != meant) return; // the answer to the last click was still on its way
    // The same rules as for a block: near enough, inside the world, and there has to be room for it.
    if (!canTouch(player, position) || (!isEmpty && held.item != Item::WATER_BUCKET)) return;
    const Block now = worldOf(player).getBlockAt(position);
    if (isEmpty ? now != Block::WATER : !isReplaceable(now) || now == Block::WATER || now == Block::LAVA) return;
    changeBlock(player.dimension, position, isEmpty ? Block::AIR : Block::WATER);
    if (player.mode == GameMode::CREATIVE) return;
    held.item = isEmpty ? Item::WATER_BUCKET : Item::BUCKET;
    player.hasInventoryChanged = true;
}

void Server::changeBlock(DimensionId dimension, glm::ivec3 position, Block block) {
    World& world = worldOf(dimension);
    const Block before = world.getBlockAt(position);
    world.updateBlock(position, block);
    waterFlows[dimension].touch(position, before, block);
    if (before == Block::BED && dimension == Dimension::NORMAL) save.forgetBedsAt(position);
    BlockUpdatePacket packet;
    packet.position = position;
    packet.block = block;
    // Everybody who can see the column, the author too. When two players edit the same block at the same
    // time, all of them then end up with what the server decided last.
    for (PlayerId id : world.getSubscribers(ChunkMath::columnOf(position))) send(players.at(id).peer, packet);
}

void Server::breakBlock(DimensionId dimension, glm::ivec3 position, Item tool, bool dropsItems) {
    const World& world = worldOf(dimension);
    const Block block = world.getBlockAt(position);
    changeBlock(dimension, position, Block::AIR);
    if (isDoor(block)) { // the other half
        const glm::ivec3 other = position + glm::ivec3(0, doorForm(block) & DoorForm::UPPER ? -1 : 1, 0);
        if (isDoor(world.getBlockAt(other))) changeBlock(dimension, other, Block::AIR);
    }
    if (dropsItems) {
        Item item = dropOf(block, tool);
        const int luck = static_cast<int>((random() >> 7) % 12);
        if (isLeaves(block) && luck == 0) item = block == Block::OAK_LEAVES ? Item::APPLE : Item::STICK;
        if (isLeaves(block) && luck == 1) item = itemOf(saplingOf(block));
        if ((block == Block::TALL_GRASS || block == Block::FERN) && luck < 2) item = itemOf(Block::WHEAT_1);
        const glm::vec3 center = glm::vec3(position) + glm::vec3(0.5f, 0.3f, 0.5f);
        if (block == Block::WHEAT_4) creatures.drop(nextEntityId++, dimension, center, {0.6f, 2.5f, 0.0f}, {itemOf(Block::WHEAT_1), static_cast<uint8_t>(1 + luck % 2)}, 20);
        const EntityId id = nextEntityId++;
        if (item != Item::NONE) creatures.drop(id, dimension, center, {0.0f, 2.5f, 0.0f}, {item, 1}, 20);
    }
    // What stood on the block falls as well.
    const glm::ivec3 above = position + glm::ivec3(0, 1, 0);
    if (ChunkMath::isInsideHeight(above.y) && (needsGround(world.getBlockAt(above)) || isDoor(world.getBlockAt(above)))) breakBlock(dimension, above, Item::NONE, dropsItems);
}

// ---------------------------------------------------------------------------------------------
// Inventory and fighting
// ---------------------------------------------------------------------------------------------

void Server::handleInventoryPacket(PlayerId id, Player& player, const uint8_t* data, size_t length) {

    // Whatever comes out of this, the client gets the true state at the end of the tick. The choice of a slot
    // is not among these packets: the client knows already, and an echo could overtake the next choice.
    player.hasInventoryChanged = true;
    if (!player.isAlive()) return;
    switch (static_cast<PacketType>(data[0])) {
        case PacketType::MoveItems:
            if (const auto packet = readPacket<MoveItemsPacket>(data, length)) player.inventory.move(packet->from, packet->to, packet->count);
            break;
        case PacketType::Craft:
            if (const auto packet = readPacket<CraftPacket>(data, length); packet && packet->recipe < getRecipes().size()) {
                const Recipe& recipe = getRecipes()[packet->recipe];
                if (!recipe.needsTable || isNearTable(player.position, worldOf(player))) craft(player.inventory, recipe);
            }
            break;
        case PacketType::TakeCreative:
            if (const auto packet = readPacket<TakeCreativePacket>(data, length); packet && player.mode == GameMode::CREATIVE && packet->slot < Inventory::SLOTS) {
                if (packet->item == Item::NONE) player.inventory.slots[packet->slot] = {};
                else if (isKnownItem(packet->item)) player.inventory.slots[packet->slot] = {packet->item, infoOf(packet->item).maxCount};
            }
            break;
        case PacketType::SetGameMode:
            if (const auto packet = readPacket<SetGameModePacket>(data, length); packet && options.canChangeMode && packet->mode <= GameMode::CREATIVE) {
                player.mode = packet->mode;
                player.highestFall = player.position.y;
                player.hasStatusChanged = true;
            }
            break;
        case PacketType::UseItem: {
            ItemStack& held = player.inventory.slots[player.selectedSlot];
            const int food = infoOf(held.item).food;
            if (food == 0 || player.health >= Player::FULL_HEALTH) break;
            player.health = std::min(player.health + food, Player::FULL_HEALTH);
            player.hasStatusChanged = true;
            if (--held.count == 0) held = {};
            break;
        }
        case PacketType::DropItem:
            if (const auto packet = readPacket<DropItemPacket>(data, length); packet && packet->slot < Inventory::SLOTS && currentTick - player.lastDropTick >= TICKS_BETWEEN_DROPS) {
                ItemStack& slot = player.inventory.slots[packet->slot];
                const uint8_t count = std::min(packet->count, slot.count);
                if (count == 0) break;
                player.lastDropTick = currentTick;
                const float yaw = glm::radians(player.yaw);
                const glm::vec3 forward(std::cos(yaw), 0.25f, std::sin(yaw));
                const EntityId item = nextEntityId++;
                if (creatures.drop(item, player.dimension, player.position + glm::vec3(0.0f, 1.4f, 0.0f), forward * 5.0f, {slot.item, count}, 90) == 0) break;
                slot.count = static_cast<uint8_t>(slot.count - count);
                if (slot.isEmpty()) slot = {};
            }
            break;
        default:
            break;
    }

}

void Server::attack(PlayerId id, Player& player, EntityId target) {
    constexpr uint32_t TICKS_BETWEEN_ATTACKS = 15;
    const Creature* creature = creatures.find(target);
    if (!creature || !player.isAlive() || creature->dimension != player.dimension || currentTick - player.lastAttackTick < TICKS_BETWEEN_ATTACKS) return;
    const glm::vec3 eyes = player.position + glm::vec3(0.0f, PLAYER_EYE_HEIGHT, 0.0f);
    const glm::vec3 nearest = glm::clamp(eyes, creature->body.boundingBox.min, creature->body.boundingBox.max);
    if (glm::distance(eyes, nearest) > PLAYER_REACH) return;
    player.lastAttackTick = currentTick;
    const float damage = player.mode == GameMode::CREATIVE ? 1000.0f : infoOf(player.heldItem()).damage;
    creatures.hurt(target, damage, player.position, nextEntityId, true, player.mode == GameMode::SURVIVAL ? id : 0);
}
