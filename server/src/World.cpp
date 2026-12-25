#include <World.hpp>
#include <ChunkCompression.hpp>
#include <PacketType.hpp>
#include <algorithm>

World::World(WorldSave& save, DimensionId dimension, std::optional<glm::ivec2> spawn)
    : save(save), dimension(dimension), terrain(dimension == Dimension::NORMAL ? std::make_unique<const TerrainGenerator>(save.getSeed()) : nullptr),
      quietPlace(terrain ? nullptr : createQuietPlace(dimension, save.getSeed())),
      generator(terrain ? static_cast<const ColumnGenerator&>(*terrain) : *quietPlace), spawnPlace(spawn),
      workers(terrain ? WorkerPool::defaultThreadCount() : 2) {} // the quiet places are small and quickly made

World::~World() {
    workers.stop(); // afterwards nothing is added to finished any more
    for (FinishedColumn& result : finished) releasePacket(result.packet);
    for (auto& [position, column] : columns) releasePacket(column.packet);
    for (auto& [id, packet] : finishedFarTiles) releasePacket(packet);
    for (auto& [id, tile] : farTiles) releasePacket(tile.packet);
}

// ---------------------------------------------------------------------------------------------
// Who needs which column
// ---------------------------------------------------------------------------------------------

void World::subscribe(glm::ivec2 position, PlayerId player) {
    LoadedColumn& column = columns[position];
    column.subscribers.push_back(player);
    column.waiting.push_back(player);
    if (column.packet) {
        readyToSend.push_back(position);
    } else if (column.jobId == 0) {
        startJob(position, column);
    }
}

void World::unsubscribe(glm::ivec2 position, PlayerId player) {
    auto it = columns.find(position);
    if (it == columns.end()) return;
    std::erase(it->second.subscribers, player);
    std::erase(it->second.waiting, player);
    if (!it->second.subscribers.empty()) return;
    releasePacket(it->second.packet);
    columns.erase(it);
    hasUnloaded = true;
}

const std::vector<PlayerId>& World::getSubscribers(glm::ivec2 position) const {
    static const std::vector<PlayerId> nobody;
    auto it = columns.find(position);
    return it == columns.end() ? nobody : it->second.subscribers;
}

// ---------------------------------------------------------------------------------------------
// Generating, compressing, sending
// ---------------------------------------------------------------------------------------------

void World::startJob(glm::ivec2 position, LoadedColumn& column) {
    column.jobId = nextJobId++;
    // The edits are looked up here, because the save belongs to the main thread.
    WorldSave::EditedSections edits;
    if (!column.isGenerated) edits = save.getEdits(dimension, position);
    workers.submit(position, [this, position, jobId = column.jobId, isGenerated = column.isGenerated, blocks = column.blocks, climate = column.climate, edits = std::move(edits)]() mutable {
        if (!isGenerated) {
            const auto fresh = generator.generate(position);
            blocks = std::move(fresh->blocks);
            climate = fresh->climate;
            for (const auto& [height, section] : edits) blocks.sections[height] = section;
        }
        ENetPacket* packet = createPacket(position, blocks, climate);
        std::lock_guard<std::mutex> lock(finishedMutex);
        finished.push_back({position, jobId, std::move(blocks), climate, packet});
    });
}

void World::deliverFinished(const std::function<void(PlayerId, ENetPacket*)>& send) {

    if (hasUnloaded) {
        workers.removeWhere([this](glm::ivec2 position) { return !columns.contains(position); });
        hasUnloaded = false;
    }

    std::vector<FinishedColumn> results;
    {
        std::lock_guard<std::mutex> lock(finishedMutex);
        results.swap(finished);
    }
    for (FinishedColumn& result : results) {
        auto it = columns.find(result.position);
        if (it == columns.end() || it->second.jobId != result.jobId) {
            releasePacket(result.packet);
            continue;
        }
        LoadedColumn& column = it->second;
        column.jobId = 0;
        if (!column.isGenerated) {
            column.blocks = std::move(result.blocks);
            column.climate = result.climate;
            column.isGenerated = true;
        }
        column.packet = result.packet;
        readyToSend.push_back(result.position);
    }

    for (const glm::ivec2& position : readyToSend) {
        auto it = columns.find(position);
        if (it == columns.end() || !it->second.packet) continue; // unloaded or edited in the meantime
        for (PlayerId player : it->second.waiting) send(player, it->second.packet);
        it->second.waiting.clear();
    }
    readyToSend.clear();

}

void World::requestFarTile(FarTerrain::Id id, PlayerId player) {
    if (!terrain) return; // there is no horizon
    const bool isNew = !farTiles.contains(id);
    FarTileEntry& tile = farTiles[id];
    tile.lastUsed = ++farTileCounter;
    if (std::find(tile.waiting.begin(), tile.waiting.end(), player) == tile.waiting.end()) tile.waiting.push_back(player);
    if (tile.packet) readyFarTiles.push_back(id);
    if (!isNew) return;
    const glm::ivec2 middle = (id.origin() + FarTerrain::sizeOf(id.level) / 2) / WorldConfig::CHUNK_SIZE;
    workers.submitKept(middle, [this, id] {
        const std::vector<uint8_t> bytes = FarTerrain::encode(*terrain->generateFar(id));
        ENetPacket* packet = enet_packet_create(bytes.data(), bytes.size(), ENET_PACKET_FLAG_RELIABLE);
        packet->referenceCount = 1; // as in createPacket
        std::lock_guard<std::mutex> lock(finishedMutex);
        finishedFarTiles.push_back({id, packet});
    });
}

void World::deliverFarTiles(const std::function<void(PlayerId, ENetPacket*)>& send) {
    {
        std::lock_guard<std::mutex> lock(finishedMutex);
        for (auto& [id, packet] : finishedFarTiles) {
            farTiles[id].packet = packet;
            readyFarTiles.push_back(id);
        }
        finishedFarTiles.clear();
    }
    for (const FarTerrain::Id& id : readyFarTiles) {
        FarTileEntry& tile = farTiles[id];
        for (PlayerId player : tile.waiting) send(player, tile.packet);
        tile.waiting.clear();
    }
    readyFarTiles.clear();

    if (farTiles.size() <= MOST_FAR_TILES) return;
    // Forgets the older half. Tiles that are still being made stay.
    std::vector<uint64_t> ages;
    for (const auto& [id, tile] : farTiles) ages.push_back(tile.lastUsed);
    std::nth_element(ages.begin(), ages.begin() + ages.size() / 2, ages.end());
    const uint64_t oldest = ages[ages.size() / 2];
    for (auto it = farTiles.begin(); it != farTiles.end();) {
        if (!it->second.packet || it->second.lastUsed >= oldest) {
            ++it;
            continue;
        }
        releasePacket(it->second.packet);
        it = farTiles.erase(it);
    }
}

ENetPacket* World::createPacket(glm::ivec2 position, const ColumnBlocks& blocks, const ColumnClimate& climate) {
    ChunkPacketHeader header;
    header.x = position.x;
    header.z = position.y;
    header.climate = climate;
    const uint8_t* headerBytes = reinterpret_cast<const uint8_t*>(&header);
    std::vector<uint8_t> bytes(headerBytes, headerBytes + sizeof(header));
    ChunkCompression::encodeColumn(blocks, bytes);
    ENetPacket* packet = enet_packet_create(bytes.data(), bytes.size(), ENET_PACKET_FLAG_RELIABLE);
    // ENet destroys a packet when its last peer has confirmed it. Our own reference prevents that.
    packet->referenceCount = 1;
    return packet;
}

void World::releasePacket(ENetPacket*& packet) {
    if (packet && --packet->referenceCount == 0) enet_packet_destroy(packet);
    packet = nullptr;
}

// ---------------------------------------------------------------------------------------------
// Blocks
// ---------------------------------------------------------------------------------------------

Biome World::getBiome(glm::ivec3 position) const {
    const glm::ivec2 place = ChunkMath::columnOf(position);
    const auto it = columns.find(place);
    if (it == columns.end() || !it->second.isGenerated) return Biome::NOWHERE;
    // The nearest of the few points where the climate is known
    constexpr int STEP = WorldConfig::CHUNK_SIZE / ColumnClimate::POINTS;
    const glm::ivec2 local = glm::ivec2(position.x, position.z) - place * WorldConfig::CHUNK_SIZE;
    return it->second.climate.biome[(local.y / STEP) * ColumnClimate::POINTS + local.x / STEP];
}

bool World::isGenerated(glm::ivec2 position) const {
    auto it = columns.find(position);
    return it != columns.end() && it->second.isGenerated;
}

glm::vec3 World::getSpawn() {
    constexpr int MIDDLE = WorldConfig::CHUNK_SIZE / 2;
    const auto findTop = [](const ColumnBlocks& blocks, int x, int z) {
        int y = WorldConfig::MAX_HEIGHT - 1;
        while (y > 0 && !isSolid(blocks.get(x, y, z)) && !isLiquid(blocks.get(x, y, z))) y--;
        return y;
    };
    // Only the place is remembered. How high it is can change, because players build and dig there.
    if (!spawnPlace) {
        spawnPlace = glm::ivec2(0);
        // Friendly, flat land close to the middle, found with the cheap first step of the generator.
        for (const glm::ivec2& column : ChunkMath::columnsInRadius(80)) {
            const glm::ivec2 corner = column * WorldConfig::CHUNK_SIZE;
            const auto land = terrain->sampleLand(corner.x + MIDDLE, corner.y + MIDDLE, 1, 1)[0];
            const bool isFriendly = land.biome == Biome::PLAINS || land.biome == Biome::FOREST || land.biome == Biome::BIRCH_FOREST || land.biome == Biome::SAVANNA;
            if (!isFriendly || land.mountain > 0.05f || land.height > WorldConfig::SEA_LEVEL + 25) continue;
            // On grass, not in a tree, and with hardly a slope around. Without the changes of players:
            // otherwise a house next to the spawn would move it somewhere else at the next start.
            const ColumnBlocks blocks = std::move(generator.generate(column)->blocks);
            int lowest = WorldConfig::MAX_HEIGHT, highest = 0;
            for (int x = MIDDLE - 4; x <= MIDDLE + 4; x += 2) for (int z = MIDDLE - 4; z <= MIDDLE + 4; z += 2) {
                const int top = findTop(blocks, x, z);
                lowest = std::min(lowest, blocks.get(x, top, z) == Block::GRASS ? top : 0);
                highest = std::max(highest, top);
            }
            if (highest - lowest > 1) continue;
            spawnPlace = corner + MIDDLE;
            break;
        }
    }
    const glm::ivec3 block(spawnPlace->x, 0, spawnPlace->y);
    const glm::ivec3 local = ChunkMath::localPosition(block);
    const int top = findTop(copyColumn(ChunkMath::columnOf(block)), local.x, local.z);
    return {block.x + 0.5f, top + 1, block.z + 0.5f};
}

glm::vec3 World::findArrival(glm::vec2 near) const {
    constexpr int FLOOR = Dimension::QUIET_FLOOR, SIZE = WorldConfig::CHUNK_SIZE;
    const glm::ivec2 middle = ChunkMath::columnOf(glm::vec3(near.x, 0.0f, near.y));
    float nearest = 1e9f;
    glm::vec3 best(middle.x * SIZE + 4.5f, FLOOR + 1, middle.y * SIZE + 4.5f);
    for (const glm::ivec2& offset : ChunkMath::columnsInRadius(4)) {
        const ColumnBlocks blocks = copyColumn(middle + offset);
        for (int z = 1; z < SIZE - 1; z++) for (int x = 1; x < SIZE - 1; x++) {
            const glm::vec2 place(glm::vec2((middle + offset) * SIZE + glm::ivec2(x, z)) + 0.5f);
            const float distance = glm::distance(place, near);
            if (distance >= nearest) continue;
            bool isFree = true, hasDoor = false;
            for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
                isFree = isFree && isSolid(blocks.get(x + dx, FLOOR, z + dz));
                for (int y = 1; y <= 2; y++) isFree = isFree && blocks.get(x + dx, FLOOR + y, z + dz) == Block::AIR;
            }
            for (int dz = 0; dz < SIZE; dz++) for (int dx = 0; dx < SIZE; dx++) hasDoor = hasDoor || isPortal(blocks.get(dx, FLOOR + 1, dz));
            if (!isFree || hasDoor) continue;
            nearest = distance;
            best = glm::vec3(place.x, FLOOR + 1, place.y);
        }
        if (nearest < SIZE) break; // the other columns are further away
    }
    return best;
}

bool World::isFree(glm::vec3 feet) const {
    ankerl::unordered_dense::map<glm::ivec2, ColumnBlocks, IVec2Hash> blocks;
    for (float x : {-0.3f, 0.3f}) for (float z : {-0.3f, 0.3f}) for (float y : {0.01f, 0.9f, 1.79f}) {
        const glm::ivec3 place = glm::floor(feet + glm::vec3(x, y, z));
        if (!ChunkMath::isInsideHeight(place.y)) continue; // the sky
        const glm::ivec2 column = ChunkMath::columnOf(place);
        if (!blocks.contains(column)) blocks[column] = copyColumn(column);
        const glm::ivec2 local = glm::ivec2(place.x, place.z) - column * WorldConfig::CHUNK_SIZE;
        if (isSolid(blocks[column].get(local.x, place.y, local.y))) return false;
    }
    return true;
}

std::optional<glm::vec3> World::findStandingPlace(glm::vec3 near) const {
    constexpr int WIDE = 6, DOWN = 6, UP = 24;
    ankerl::unordered_dense::map<glm::ivec2, ColumnBlocks, IVec2Hash> columnsAround;
    const auto get = [&](glm::ivec3 place) {
        const glm::ivec2 column = ChunkMath::columnOf(place);
        auto it = columnsAround.find(column);
        if (it == columnsAround.end()) it = columnsAround.emplace(column, copyColumn(column)).first;
        return it->second.get(place.x - column.x * WorldConfig::CHUNK_SIZE, place.y, place.z - column.y * WorldConfig::CHUNK_SIZE);
    };
    const auto isPassable = [&](glm::ivec3 place) { return !isSolid(get(place)) && !isLiquid(get(place)) && !isPortal(get(place)); };
    const glm::ivec3 middle = glm::floor(near);
    std::optional<glm::vec3> best;
    float nearest = 1e9f;
    for (int x = -WIDE; x <= WIDE; x++) for (int z = -WIDE; z <= WIDE; z++) for (int y = -DOWN; y <= UP; y++) {
        const glm::ivec3 place = middle + glm::ivec3(x, y, z);
        const float distance = glm::length(glm::vec3(x, y, z));
        if (distance >= nearest || place.y < 1 || place.y > WorldConfig::MAX_HEIGHT - 3) continue;
        if (!isSolid(get(place - glm::ivec3(0, 1, 0))) || !isPassable(place) || !isPassable(place + glm::ivec3(0, 1, 0))) continue;
        bool hasDoor = false;
        for (int dx = -1; dx <= 1; dx++) for (int dz = -1; dz <= 1; dz++) hasDoor = hasDoor || isPortal(get(place + glm::ivec3(dx, 0, dz)));
        if (hasDoor) continue;
        nearest = distance;
        best = glm::vec3(place) + glm::vec3(0.5f, 0.01f, 0.5f);
    }
    return best;
}

std::optional<glm::vec3> World::findWakeUpPlace(glm::ivec3 bed, glm::vec3 feet) const {
    const auto get = [&](glm::ivec3 place) {
        if (!ChunkMath::isInsideHeight(place.y)) return Block::AIR;
        const glm::ivec3 local = ChunkMath::localPosition(place);
        return copyColumn(ChunkMath::columnOf(place)).get(local.x, local.y, local.z);
    };
    if (get(bed) != Block::BED) return std::nullopt;
    constexpr int DEEPEST_STEP = 3; // a fall of three blocks does not hurt
    bool hasGround = false;
    for (int depth = 0; depth <= DEEPEST_STEP && !hasGround; depth++) {
        const Block below = get(glm::ivec3(glm::floor(feet + glm::vec3(0.0f, 0.1f, 0.0f))) - glm::ivec3(0, depth, 0));
        if (below == Block::LAVA) break; // nobody should wake up in it
        hasGround = isSolid(below);
    }
    return hasGround && isFree(feet) ? std::optional(feet) : findStandingPlace(feet);
}

// The blocks of any column, loaded or not, with everything players have changed.
ColumnBlocks World::copyColumn(glm::ivec2 position) const {
    auto it = columns.find(position);
    if (it != columns.end() && it->second.isGenerated) return it->second.blocks;
    ColumnBlocks blocks = std::move(generator.generate(position)->blocks);
    for (const auto& [height, section] : save.getEdits(dimension, position)) blocks.sections[height] = section;
    return blocks;
}

bool World::isUnderSky(glm::ivec3 position, bool ignoresLeaves) const {
    auto it = columns.find(ChunkMath::columnOf(position));
    if (it == columns.end()) return true;
    const glm::ivec3 local = ChunkMath::localPosition(position);
    for (int y = std::max(0, position.y + 1); y < WorldConfig::MAX_HEIGHT; y++) {
        const SectionPtr& section = it->second.blocks.sections[y / WorldConfig::CHUNK_SIZE];
        if (section->isUniform() && !isOpaque(section->get(0, 0, 0))) {
            y |= WorldConfig::CHUNK_SIZE - 1; // nothing in the rest of this section
            continue;
        }
        const Block block = section->get(local.x, y % WorldConfig::CHUNK_SIZE, local.z);
        if (isOpaque(block) && !(ignoresLeaves && isLeaves(block))) return false;
    }
    return true;
}

Block World::getBlockAt(const glm::ivec3& position) const {
    if (!ChunkMath::isInsideHeight(position.y)) return Block::AIR;
    auto it = columns.find(ChunkMath::columnOf(position));
    if (it == columns.end()) return Block::AIR;
    const glm::ivec3 local = ChunkMath::localPosition(position);
    return it->second.blocks.get(local.x, local.y, local.z);
}

const ColumnBlocks* World::findColumn(glm::ivec2 columnPosition) const {
    const auto it = columns.find(columnPosition);
    return it != columns.end() && it->second.isGenerated ? &it->second.blocks : nullptr;
}

void World::updateBlock(glm::ivec3 position, Block block) {
    if (!ChunkMath::isInsideHeight(position.y)) return;
    const glm::ivec2 columnPosition = ChunkMath::columnOf(position);
    auto it = columns.find(columnPosition);
    if (it == columns.end() || !it->second.isGenerated) return;
    LoadedColumn& column = it->second;
    const glm::ivec3 local = ChunkMath::localPosition(position);
    column.blocks.set(local.x, local.y, local.z, block);
    const int height = position.y / WorldConfig::CHUNK_SIZE;
    save.storeSection(dimension, columnPosition, height, column.blocks.sections[height]);

    // The packet is out of date now. Players who still wait need a new one with the edit in it; for
    // everybody else it is made when the next player asks for the column.
    releasePacket(column.packet);
    column.jobId = 0;
    if (!column.waiting.empty()) startJob(columnPosition, column);
}
