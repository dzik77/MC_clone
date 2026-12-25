#include <Server.hpp>
#include <Water.hpp>
#include <ByteStream.hpp>
#include <ChunkCompression.hpp>
#include <DayTime.hpp>
#include <ProcessStats.hpp>
#include <algorithm>
#include <cmath>
#include <utility>

Server::Server(const ServerOptions& options) : options(options), save(options.worldFolder, options.seed) {
    worlds[Dimension::NORMAL] = std::make_unique<World>(save, Dimension::NORMAL, options.spawn);
    if (options.onlyCreature != 0) creatures.setOnlyType(static_cast<EntityType>(options.onlyCreature));
    if (enet_initialize() != 0) {
        throw std::runtime_error("Failed to initialize ENet");
    }

    address.host = ENET_HOST_ANY; // everybody who can reach this computer
    if (!options.bindAddress.empty() && enet_address_set_host_ip(&address, options.bindAddress.c_str()) < 0) {
        throw std::runtime_error("Not an address: " + options.bindAddress);
    }
    address.port = options.port;

    server = enet_host_create(&address, 32, 2, 0, 0);
    if (server == nullptr) {
        throw std::runtime_error("Failed to create ENet server host");
    }

    // Limits what a client can make the server collect in memory. ENet uses the same limit for sending,
    // so the largest possible column has to fit.
    server->maximumPacketSize = 2 * WorldConfig::CHUNK_COLUMN_HEIGHT * ChunkCompression::MAX_BODY_SIZE;

    std::cout << "Server initialized and listening on port " << address.port << std::endl;
}

Server::~Server() {
    enet_host_destroy(server);
    enet_deinitialize();
}

World& Server::worldOf(DimensionId dimension) {
    if (!worlds[dimension]) worlds[dimension] = std::make_unique<World>(save, dimension);
    return *worlds[dimension];
}

void Server::run() {

    for (const ItemRecord& record : save.getItems()) {
        const EntityId id = nextEntityId++;
        creatures.add(id, EntityType::ITEM, record.dimension, record.position);
        creatures.find(id)->stack = {record.item, record.count};
        creatures.find(id)->age = record.age;
    }
    worlds[Dimension::NORMAL]->getSpawn(); // finding it takes a moment, better now than when the first player waits
    if (options.readsConsole) consoleThread = std::thread(&Server::consoleInput, this);

    using Clock = std::chrono::steady_clock;
    Clock::time_point nextTick = Clock::now();

    while (running) {

        const Clock::time_point tickStart = Clock::now();

        for (auto& [id, player] : players) {
            player.packetsThisTick = player.movesThisTick = 0;
            // ENet keeps everything that has not been confirmed yet, without a limit of its own. A slow
            // connection gets new columns only when most of the old ones have arrived, and one that never
            // confirms anything is cut off.
            const size_t queued = enet_list_size(&player.peer->outgoingSendReliableCommands) + enet_list_size(&player.peer->outgoingCommands);
            if (queued > MAX_QUEUED_COMMANDS) enet_peer_disconnect(player.peer, 0);
            // A slow line gets a shorter queue, or everything else would wait for seconds behind the columns.
            else if (queued < std::max(LEAST_QUEUED_COMMANDS, PAUSE_QUEUED_COMMANDS * player.peer->windowSize / LARGEST_WINDOW)) updateStreaming(id, player);
            if (currentTick % TICKS_BETWEEN_LINE_CHECKS == 0) adaptToLine(player);
        }
        sendColumns();
        save.worldTime++;
        for (auto& [id, player] : players) updatePlayer(id, player);
        if (currentTick % TICKS_BETWEEN_WATER_STEPS == 0) updateWater();
        growPlants();
        updateSleep();
        if (options.hasCreatures || options.hasStrangers || !creatures.getAll().empty()) updateCreatures();
        for (auto& [id, player] : players) sendPlayerChanges(player);
        if (currentTick % TICKS_BETWEEN_ENTITY_STATES == 0) sendEntities();
        dropSilentConnections();
        if (currentTick % TICKS_BETWEEN_SAVES == 0) savePlayersAndWorld();
        currentTick++;
        runConsoleCommands();
        // Hands everything that was queued during the tick to the network now, not at the next tick.
        enet_host_flush(server);

        const Clock::time_point tickEnd = Clock::now();

        // Ticks follow a fixed timetable, so a late one does not delay all the following ones. After a
        // long pause the timetable starts again instead of rushing through everything missed.
        nextTick += TICK_DURATION;
        if (tickEnd > nextTick + 10 * TICK_DURATION) {
            std::cout << "Warning: the server is running behind, last tick took "
                      << std::chrono::duration_cast<std::chrono::milliseconds>(tickEnd - tickStart).count() << "ms" << std::endl;
            nextTick = tickEnd;
        }
        const Clock::duration receiveTime = receivePacketsUntil(nextTick);

        if (!options.metricsFile.empty()) {
            tickMilliseconds.push_back(std::chrono::duration<double, std::milli>(tickEnd - tickStart + receiveTime).count());
        }

    }

    savePlayersAndWorld();
    save.waitUntilWritten();
    for (auto& [id, player] : players) enet_peer_disconnect_now(player.peer, 0);
    enet_host_flush(server);

    // getline cannot be interrupted, so the thread is left behind and ends with the process.
    if (consoleThread.joinable()) consoleThread.detach();
    if (!options.metricsFile.empty()) writeMetrics();

}

// Fills the time until the next tick with listening, instead of sleeping through it. ENet has at most
// 64 KB on the way to a player until they are confirmed. Confirmations read only once per tick would
// limit a player to 4 MB per second, however fast the connection is.
// Returns the time spent on packets, without the waiting.
std::chrono::steady_clock::duration Server::receivePacketsUntil(std::chrono::steady_clock::time_point end) {
    using Clock = std::chrono::steady_clock;
    Clock::duration busy{0};
    while (true) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now());
        ENetEvent event;
        // Always looks at least once, so that a server that is running late still hears its players.
        const bool hasEvent = enet_host_service(server, &event, static_cast<uint32_t>(std::max<int64_t>(0, remaining.count()))) > 0;
        const Clock::time_point start = Clock::now();
        if (hasEvent) {
            handleEvent(event);
            busy += Clock::now() - start;
        } else if (remaining.count() <= 0) {
            break;
        }
        // A flood of packets must not hold up the tick forever. The rest waits in the socket.
        if (start > end + TICK_DURATION) break;
    }
    std::this_thread::sleep_until(end); // the last fraction of a millisecond
    return busy;
}

void Server::handleEvent(ENetEvent& event) {
    switch (event.type) {
        case ENET_EVENT_TYPE_CONNECT:
            event.peer->data = nullptr; // nobody until the login
            enet_peer_timeout(event.peer, PEER_TIMEOUT_LIMIT, PEER_TIMEOUT_MIN, PEER_TIMEOUT_MAX);
            loginDeadlines[event.peer] = currentTick + options.loginSeconds * TARGET_TPS;
            break;
        case ENET_EVENT_TYPE_RECEIVE:
            handlePacket(event.peer, event.packet->data, event.packet->dataLength);
            enet_packet_destroy(event.packet);
            break;
        case ENET_EVENT_TYPE_DISCONNECT:
            removePlayer(event.peer);
            break;
        case ENET_EVENT_TYPE_NONE:
            break;
    }
}

namespace {
    PlayerRecord recordOf(const Player& player) {
        return {player.position, player.yaw, player.pitch, player.health, player.mode, player.dimension, player.selectedSlot, 0, player.wayBack, player.inventory};
    }
}

void Server::addPlayer(ENetPeer* peer, const std::string& name) {
    loginDeadlines.erase(peer);
    const PlayerId id = nextEntityId++;
    peer->data = reinterpret_cast<void*>(static_cast<uintptr_t>(id));
    Player& player = players[id];
    player.peer = peer;
    player.name = name;
    const auto record = save.findPlayer(name);
    if (record && isInsideWorld(record->position) && record->position.y >= 0.0f) {
        player.dimension = record->dimension;
        player.wayBack = record->wayBack;
        player.position = record->position;
        player.yaw = record->yaw;
        player.pitch = record->pitch;
        player.health = record->health;
        player.mode = record->mode;
        player.inventory = record->inventory;
        player.selectedSlot = std::min<uint8_t>(record->selectedSlot, Inventory::HOTBAR - 1);
    } else {
        player.position = worlds[Dimension::NORMAL]->getSpawn();
        player.dimension = options.startDimension;
        if (Dimension::isQuiet(player.dimension)) player.position = worldOf(player).findArrival({player.position.x, player.position.z});
        player.mode = options.defaultMode;
    }
    player.highestFall = player.position.y;

    LoginAcceptedPacket packet;
    packet.playerId = id;
    packet.dimension = player.dimension;
    packet.position = player.position;
    packet.yaw = player.yaw;
    packet.pitch = player.pitch;
    send(peer, packet);
    std::cout << name << " joined (" << players.size() << " online)" << std::endl;
    announce("", name + " joined");
}

void Server::removePlayer(ENetPeer* peer) {
    const PlayerId id = idOf(peer);
    peer->data = nullptr;
    loginDeadlines.erase(peer);
    auto it = players.find(id);
    if (it == players.end()) return;
    Player& player = it->second;
    leaveColumns(id, player);
    save.storePlayer(player.name, recordOf(player));
    std::cout << player.name << " left (" << players.size() - 1 << " online)" << std::endl;
    const std::string name = player.name;
    players.erase(it); // the next sendEntities tells the others
    announce("", name + " left");
}

void Server::leaveColumns(PlayerId id, Player& player) {
    for (const glm::ivec2& position : player.loadedChunkColumns) worldOf(player).unsubscribe(position, id);
    player.loadedChunkColumns.clear();
    player.isStreaming = false;
}

// Doors and walls one can walk into. They lead to the same x and z in the other dimension, so players who
// use the same door meet again behind it. Coming home leads back to where the player left.
void Server::usePortal(PlayerId id, Player& player) {
    const World& world = worldOf(player);
    const glm::vec3 place = std::exchange(player.enteredPortal, std::nullopt).value_or(player.position);
    const Block feet = world.getBlockAt(glm::floor(place + glm::vec3(0.0f, 0.3f, 0.0f)));
    if (!isPortal(feet)) {
        // The last place without a door near it: nobody should come home in the middle of one.
        if (player.dimension != Dimension::NORMAL || !player.onGround || currentTick % 30 != 0) return;
        const glm::ivec3 middle = glm::floor(player.position);
        for (int x = -2; x <= 2; x++) for (int z = -2; z <= 2; z++) for (int y = 0; y <= 1; y++) if (isPortal(world.getBlockAt(middle + glm::ivec3(x, y, z)))) return;
        player.wayBack = player.position;
        return;
    }
    const DimensionId target = Dimension::behind(player.dimension, feet);
    std::cout << player.name << " walks from place " << static_cast<int>(player.dimension) << " to " << static_cast<int>(target) << std::endl;
    if (target != Dimension::NORMAL) {
        // Whoever flew here last stood on the ground somewhere far away.
        constexpr float NEAR_DOOR = 8.0f;
        if (player.dimension == Dimension::NORMAL && glm::distance(player.wayBack, place) > NEAR_DOOR) player.wayBack = world.findStandingPlace(place).value_or(player.wayBack);
        return teleport(id, player, target, worldOf(target).findArrival({place.x, place.z}), player.yaw, player.pitch);
    }
    World& home = worldOf(target);
    // Somebody may have built there in the meantime.
    glm::vec3 arrival = player.wayBack;
    if (arrival == glm::vec3(0.0f)) arrival = home.getSpawn();
    else if (!home.isFree(arrival)) arrival = home.findStandingPlace(arrival).value_or(home.getSpawn());
    teleport(id, player, target, arrival, player.yaw + 180.0f, 0.0f);
}

// Health: falling, lava, drowning, and slow healing.
void Server::updatePlayer(PlayerId id, Player& player) {
    if (!player.isAlive()) return;
    usePortal(id, player);
    const World& world = worldOf(player);
    const Block atFeet = world.getBlockAt(glm::floor(player.position + glm::vec3(0.0f, 0.1f, 0.0f)));
    const Block atEyes = world.getBlockAt(glm::floor(player.position + glm::vec3(0.0f, PLAYER_EYE_HEIGHT, 0.0f)));
    // A thin film of water does not break a fall.
    const bool isSoft = atFeet == Block::LAVA || waterLevel(atFeet) >= STILL_WATER / 2 || (isWater(atFeet) && isWater(atEyes));
    if (player.mode == GameMode::CREATIVE || isSoft) player.highestFall = player.position.y;
    player.highestFall = std::max(player.highestFall, player.position.y);
    if (player.onGround) {
        const float damage = std::floor(player.highestFall - player.position.y - 3.0f);
        player.highestFall = player.position.y;
        if (damage > 0.0f) hurtPlayer(player, damage);
    }
    if (atFeet == Block::LAVA && currentTick % 30 == 0) hurtPlayer(player, 4.0f);
    constexpr int BREATH = 15 * TARGET_TPS;
    player.ticksUnderWater = isWater(atEyes) && isInLiquid(world, player.position + glm::vec3(0.0f, PLAYER_EYE_HEIGHT, 0.0f)) ? player.ticksUnderWater + 1 : 0;
    if (player.ticksUnderWater > BREATH && player.ticksUnderWater % TARGET_TPS == 0) hurtPlayer(player, 2.0f);

    if (player.health < Player::FULL_HEALTH && currentTick - player.lastHurtTick > 5 * TARGET_TPS && currentTick % (3 * TARGET_TPS) == 0) {
        player.health = std::min(player.health + 1.0f, Player::FULL_HEALTH);
        player.hasStatusChanged = true;
    }
}

void Server::hurtPlayer(Player& player, float damage) {
    if (player.mode == GameMode::CREATIVE || !player.isAlive()) return;
    player.health = std::max(0.0f, player.health - damage);
    player.lastHurtTick = currentTick;
    player.hasStatusChanged = true;
    if (player.isAlive()) return;
    std::cout << player.name << " died" << std::endl;
    announce("", player.name + " died");
}

// The client has to follow. Until it has, its moves still start from the old place and are ignored.
void Server::teleport(PlayerId id, Player& player, DimensionId dimension, glm::vec3 position, float yaw, float pitch) {
    if (dimension != player.dimension) {
        // The client forgets everything around it by itself when the dimension changes. All columns that
        // were sent before this packet arrive before it, and all others after it.
        leaveColumns(id, player);
        player.dimension = dimension;
        player.knownEntities.clear();
    }
    player.position = position;
    player.highestFall = position.y;
    player.yaw = yaw;
    player.pitch = pitch;
    player.isDigging = false;
    player.enteredPortal.reset();
    TeleportPacket packet;
    packet.teleportCount = ++player.teleportCount;
    packet.dimension = player.dimension;
    packet.position = position;
    packet.yaw = yaw;
    packet.pitch = pitch;
    send(player.peer, packet);
}

void Server::sendPlayerChanges(Player& player) {
    if (std::exchange(player.hasInventoryChanged, false)) {
        InventoryStatePacket packet;
        packet.selectedSlot = player.selectedSlot;
        packet.inventory = player.inventory;
        send(player.peer, packet);
    }
    if (std::exchange(player.hasStatusChanged, false)) {
        PlayerStatusPacket packet;
        packet.mode = player.mode;
        packet.health = static_cast<uint8_t>(std::ceil(player.health));
        send(player.peer, packet);
    }
    if (currentTick % (5 * TARGET_TPS) == 0 || player.isNew) {
        sendWorldTime(player);
        player.isNew = false;
    }
}

void Server::sendWorldTime(Player& player) {
    WorldTimePacket packet;
    packet.time = static_cast<uint32_t>(getTime());
    packet.rain = static_cast<uint8_t>(std::clamp(getRain(), 0.0f, 1.0f) * 255.0f);
    send(player.peer, packet);
}

void Server::updateWater() {
    for (DimensionId dimension = 0; dimension < Dimension::COUNT; dimension++) {
        if (waterFlows[dimension].isResting()) continue;
        World& world = worldOf(dimension);
        for (const auto& [position, block] : waterFlows[dimension].step(world)) {
            const Block now = world.getBlockAt(position);
            if (needsGround(now) && !isWater(now)) breakBlock(dimension, position, Item::NONE, true); // a torch is washed away
            changeBlock(dimension, position, block);
        }
    }
}

void Server::growSapling(DimensionId dimension, glm::ivec3 place, Block sapling) {
    constexpr int REACH = 8;
    const World& world = worldOf(dimension);
    for (int x : {-REACH, REACH}) for (int z : {-REACH, REACH}) if (!world.isGenerated(ChunkMath::columnOf(place + glm::ivec3(x, 0, z)))) return;
    const auto changes = TerrainGenerator::growTree(sapling, place, static_cast<uint32_t>(random()), world);
    // Nobody gets stuck in the wood. The tree tries again later.
    for (const auto& [id, player] : players) {
        if (player.dimension != dimension) continue;
        const glm::vec3 low = player.position - glm::vec3(0.4f, 0.1f, 0.4f), high = player.position + glm::vec3(0.4f, 1.9f, 0.4f);
        for (const auto& [position, block] : changes) {
            const glm::vec3 corner(position);
            if (glm::all(glm::lessThan(low, corner + 1.0f)) && glm::all(glm::lessThan(corner, high))) return;
        }
    }
    for (const auto& [position, block] : changes) {
        // A torch or another plant in the way of the trunk falls down, and is not lost.
        if (position != place && needsGround(world.getBlockAt(position))) breakBlock(dimension, position, Item::NONE, true);
        changeBlock(dimension, position, block);
    }
}

// Looks at a few random places around each player in every tick. If something is planted there, it grows, or it does not. So
// nobody has to remember where that is. A place is looked at about once in 36 seconds: near water wheat needs two minutes
// to get ripe, in dry soil five.
void Server::growPlants() {
    constexpr int DISTANCE = 40, UP_DOWN = 12, PLACES = 3;
    const auto randomInt = [&](int below) { return static_cast<int>(random() >> 7) % below; };
    for (const auto& [id, player] : players) {
        if (Dimension::isQuiet(player.dimension)) continue;
        const World& world = worldOf(player);
        const glm::ivec3 feet = glm::floor(player.position);
        for (int i = 0; i < PLACES * options.growthSpeed; i++) {
            glm::ivec3 place = feet + glm::ivec3(randomInt(2 * DISTANCE + 1) - DISTANCE, UP_DOWN, randomInt(2 * DISTANCE + 1) - DISTANCE);
            const ColumnBlocks* column = world.findColumn(ChunkMath::columnOf(place));
            if (!column) continue;
            const glm::ivec3 local = ChunkMath::localPosition(place);
            for (; place.y >= feet.y - UP_DOWN; place.y--) {
                if (!ChunkMath::isInsideHeight(place.y)) continue;
                const Block block = column->get(local.x, place.y, local.z);
                if (isSapling(block)) {
                    if (randomInt(100) < 20) growSapling(player.dimension, place, block);
                    break;
                }
                if (!isWheat(block) || block == Block::WHEAT_4) continue;
                bool isWet = false;
                for (int x = -4; x <= 4; x++) for (int z = -4; z <= 4; z++) {
                    const glm::ivec3 ground = place + glm::ivec3(x, -1, z);
                    isWet = isWet || (world.isGenerated(ChunkMath::columnOf(ground)) && isWater(world.getBlockAt(ground)));
                }
                if (randomInt(100) < (isWet ? 90 : 36)) changeBlock(player.dimension, place, static_cast<Block>(static_cast<int>(block) + 1));
                break;
            }
        }
    }
}

void Server::updateCreatures() {
    std::vector<PlayerSight> sights;
    for (auto& [id, player] : players) {
        sights.push_back({id, player.dimension, player.position, player.isAlive() && player.mode == GameMode::SURVIVAL, player.isAlive(), player.yaw, player.pitch, player.creepiness, player.name});
    }
    const bool isNight = DayTime::isNight(getTime());
    const uint32_t day = static_cast<uint32_t>(getTime() / DayTime::DAY_LENGTH);
    if (options.hasCreatures && currentTick % (2 * TARGET_TPS) == 0) creatures.spawnNear(sights, *worlds[Dimension::NORMAL], isNight && !Creatures::isOddNight(isNight, day), nextEntityId);
    if (options.hasStrangers && currentTick % TARGET_TPS == 0) creatures.spawnStrangers(sights, getWorlds(), options.strangerRate, nextEntityId);

    const CreatureEvents events = creatures.update(sights, getWorlds(), isNight, day, nextEntityId);
    for (const auto& hit : events.hits) hurtPlayer(players.at(hit.player), hit.damage);
    for (PlayerId id : events.lost) {
        // Not hurt, but somewhere else in the same place
        Player& player = players.at(id);
        const float angle = static_cast<float>(nextEntityId % 360) * 0.0174533f;
        const glm::vec2 far = glm::vec2(player.position.x, player.position.z) + glm::vec2(std::cos(angle), std::sin(angle)) * 220.0f;
        teleport(id, player, player.dimension, worldOf(player).findArrival(far), player.yaw, 0.0f);
    }
    for (const auto& touch : events.touches) {
        Player& player = players.at(touch.player);
        Creature* item = creatures.find(touch.item);
        if (!item || item->isRemoved || !player.isAlive()) continue;
        const int left = player.inventory.add(item->stack.item, item->stack.count);
        if (left == item->stack.count) continue; // no room
        player.hasInventoryChanged = true;
        item->stack.count = static_cast<uint8_t>(left);
        if (left == 0) creatures.remove(touch.item);
    }
}

// A connection without a login would take the place of a player for ever.
void Server::dropSilentConnections() {
    std::vector<ENetPeer*> late;
    for (const auto& [peer, deadline] : loginDeadlines) {
        if (currentTick >= deadline) late.push_back(peer);
    }
    for (ENetPeer* peer : late) {
        loginDeadlines.erase(peer);
        enet_peer_disconnect(peer, 0);
    }
}

void Server::savePlayersAndWorld() {
    for (const auto& [id, player] : players) save.storePlayer(player.name, recordOf(player));
    std::vector<ItemRecord> items;
    for (const auto& [id, creature] : creatures.getAll()) {
        if (creature.type == EntityType::ITEM && !creature.isRemoved) items.push_back({creature.body.position, creature.dimension, 0, creature.stack.item, creature.stack.count, 0, creature.age});
    }
    save.storeItems(std::move(items));
    save.saveChanges();
}

// Tells every player about the entities around them. Appearing and disappearing must arrive, so it is
// reliable; a lost position does not matter, the next one is on its way.
void Server::sendEntities() {
    struct Visible {
        EntityState state;
        EntityType type;
        const std::string* name;
        DimensionId dimension;
        bool isStranger = false;
    };
    ankerl::unordered_dense::map<EntityId, Visible> entities;
    for (const auto& [id, player] : players) {
        const uint8_t flags = player.onGround ? EntityFlags::ON_GROUND : 0;
        entities[id] = {{id, player.position, EntityState::packAngle(player.yaw), EntityState::packAngle(player.pitch), flags},
                        EntityType::PLAYER, &player.name, player.dimension};
        entities[id].state.heldItem = player.heldItem();
        if (!player.isAlive()) entities.erase(id);
        else if (player.lastHurtTick != 0 && currentTick - player.lastHurtTick < 20) entities[id].state.flags |= EntityFlags::HURT;
    }
    static const std::string NO_NAME;
    for (const auto& [id, creature] : creatures.getAll()) {
        uint8_t flags = creature.body.onGround ? EntityFlags::ON_GROUND : 0;
        if (creature.hurtTicks > 160) flags |= EntityFlags::HURT;
        entities[id] = {{id, creature.body.position, EntityState::packAngle(creature.yaw), EntityState::packAngle(creature.pitch), flags, 0, creature.stack.item},
                        creature.type == EntityType::DOUBLE ? EntityType::PLAYER : creature.type, creature.name.empty() ? &NO_NAME : &creature.name, creature.dimension, creature.isStranger()};
    }

    // Must stay below the size of one network packet: ENet sends larger ones reliably, and then an old
    // position could hold up everything after it.
    constexpr size_t MAX_STATES_PER_PACKET = 1100 / sizeof(EntityState);
    for (auto& [viewerId, viewer] : players) {
        auto isVisible = [&](EntityId id) {
            auto it = entities.find(id);
            if (it != entities.end() && viewer.creepiness == Creepiness::OFF && it->second.isStranger) return false;
            return it != entities.end() && id != viewerId && it->second.dimension == viewer.dimension
                && glm::distance(it->second.state.position, viewer.position) <= ENTITY_VIEW_DISTANCE;
        };
        std::vector<EntityId> gone;
        for (EntityId id : viewer.knownEntities) {
            if (!isVisible(id)) gone.push_back(id);
        }
        for (EntityId id : gone) {
            viewer.knownEntities.erase(id);
            EntityDespawnPacket packet;
            packet.id = id;
            send(viewer.peer, packet);
        }

        ByteWriter states;
        size_t count = 0;
        auto flush = [&] {
            if (count == 0) return;
            sendBytes(viewer.peer, 1, states.bytes.data(), states.bytes.size(), 0);
            states.bytes.clear();
            count = 0;
        };
        for (const auto& [id, entity] : entities) {
            if (!isVisible(id)) continue;
            if (viewer.knownEntities.insert(id).second) {
                ByteWriter spawn;
                spawn.write(PacketType::EntitySpawn);
                spawn.write(id);
                spawn.write(entity.type);
                spawn.writeString(*entity.name);
                sendBytes(viewer.peer, 0, spawn.bytes.data(), spawn.bytes.size(), ENET_PACKET_FLAG_RELIABLE);
            }
            if (count == 0) {
                states.write(PacketType::EntityStates);
                states.write(viewer.dimension);
                states.write(currentTick);
            }
            states.write(entity.state);
            if (++count == MAX_STATES_PER_PACKET) flush();
        }
        flush();
    }
}

// ENet keeps up to 64 KB on the way to a player at any time. The router in front of a slow line cannot hold that much and
// throws the rest away, again and again, until ENet gives up the connection. So this does what TCP does: less at once when
// much gets lost, and slowly more when not. A few lost packets are normal, on a radio link for example, and no reason to
// slow down. A fast line stays at the maximum.
void Server::adaptToLine(Player& player) {
    const ENetPeer& peer = *player.peer;
    const uint32_t lostBefore = std::exchange(player.packetsLost, peer.packetsLost), sentBefore = std::exchange(player.packetsSent, peer.packetsSent);
    // ENet starts both counts from zero every ten seconds.
    const bool isNewCount = peer.packetsSent < sentBefore || peer.packetsLost < lostBefore;
    const uint32_t lost = peer.packetsLost - (isNewCount ? 0 : lostBefore), sent = peer.packetsSent - (isNewCount ? 0 : sentBefore);
    enet_uint32& window = player.peer->windowSize;
    // On a very busy computer late answers count as lost too. Waiting for a second check would sort that out, but it is
    // too late for a router with little room: ENet gives up after a few losses in a row.
    if (lost > MOST_LOST && lost * 100 > sent * MOST_PERCENT_LOST) window = std::max(SMALLEST_WINDOW, window * 7 / 10);
    else window = std::min(LARGEST_WINDOW, window + WINDOW_GROWTH);
}

void Server::updateStreaming(PlayerId id, Player& player) {

    const glm::ivec2 center = ChunkMath::columnOf(player.position);
    const int radius = Dimension::streamRadius(player.dimension);
    if (center != player.streamCenter || !player.isStreaming) {
        player.streamCenter = center;
        player.nextStreamOffset = 0;
        player.isStreaming = true;

        std::vector<glm::ivec2> outOfReach;
        for (const glm::ivec2& position : player.loadedChunkColumns) {
            const glm::ivec2 distance = position - center;
            if (distance.x * distance.x + distance.y * distance.y > radius * radius) outOfReach.push_back(position);
        }
        for (const glm::ivec2& position : outOfReach) {
            player.loadedChunkColumns.erase(position);
            worldOf(player).unsubscribe(position, id);
            sendUnloadChunkColumnPacket(player.peer, position);
        }
    }

    for (int requested = 0; requested < MAX_COLUMNS_REQUESTED_PER_TICK && player.nextStreamOffset < streamOffsets.size(); player.nextStreamOffset++) {
        const glm::ivec2 offset = streamOffsets[player.nextStreamOffset];
        if (offset.x * offset.x + offset.y * offset.y > radius * radius) break; // sorted from near to far
        const glm::ivec2 position = center + offset;
        if (!player.loadedChunkColumns.insert(position).second) continue;
        worldOf(player).subscribe(position, id);
        requested++;
    }

}

void Server::sendColumns() {
    for (DimensionId dimension = 0; dimension < Dimension::COUNT; dimension++) {
        if (!worlds[dimension]) continue;
        World& world = *worlds[dimension];
        std::vector<glm::ivec2> playerColumns;
        for (const auto& [id, player] : players) if (player.dimension == dimension) playerColumns.push_back(player.streamCenter);
        world.setPlayerColumns(std::move(playerColumns));

        world.deliverFinished([this](PlayerId id, ENetPacket* packet) {
            if (enet_peer_send(players.at(id).peer, 0, packet) < 0) {
                std::cerr << "Warning: could not send a column of " << packet->dataLength << " bytes" << std::endl;
            }
            columnsSent++;
            columnBytesSent += packet->dataLength;
        });
        world.deliverFarTiles([this, dimension](PlayerId id, ENetPacket* packet) {
            const auto it = players.find(id); // may have left in the meantime
            if (it != players.end() && it->second.dimension == dimension) enet_peer_send(it->second.peer, 0, packet);
        });
    }
}

void Server::runConsoleCommands() {
    std::queue<std::string> commands;
    {
        std::lock_guard<std::mutex> lock(commandMutex);
        commands.swap(commandQueue);
    }
    for (; !commands.empty(); commands.pop()) {
        if (commands.front() == "exit") {
            std::cout << "Shutting down server..." << std::endl;
            running = false;
        } else if (commands.front().starts_with("say ")) {
            announce("", commands.front().substr(4, MAX_CHAT_LENGTH));
        } else {
            std::cout << "Unknown command: " << commands.front() << std::endl;
        }
    }
}

void Server::writeMetrics() const {
    std::ofstream file(options.metricsFile);
    file << "{\n"
         << "  \"ticks\": " << tickMilliseconds.size() << ",\n"
         << "  \"tick_ms_median\": " << ProcessStats::percentile(tickMilliseconds, 0.5) << ",\n"
         << "  \"tick_ms_p99\": " << ProcessStats::percentile(tickMilliseconds, 0.99) << ",\n"
         << "  \"tick_ms_max\": " << ProcessStats::percentile(tickMilliseconds, 1.0) << ",\n"
         << "  \"columns_sent\": " << columnsSent << ",\n"
         << "  \"bytes_per_column\": " << (columnsSent ? columnBytesSent / columnsSent : 0) << ",\n"
         << "  \"rss_mib\": " << ProcessStats::residentMiB() << ",\n"
         << "  \"rss_peak_mib\": " << ProcessStats::peakResidentMiB() << "\n"
         << "}\n";
}

void Server::consoleInput() {

    std::string line;
    while (running && std::getline(std::cin, line)) {
        if (!line.empty()) {
            std::lock_guard<std::mutex> lock(commandMutex);
            commandQueue.push(line);
        }
    }
    if (options.stopsWithConsole) stop();

}
