#include <World.hpp>
#include <ChunkCompression.hpp>
#include <PacketType.hpp>
#include <algorithm>

World::~World() {
    workers.stop(); // afterwards nothing is added to finished any more
    for (FinishedColumn& result : finished) releasePacket(result.packet);
    for (auto& [position, column] : columns) releasePacket(column.packet);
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
    if (!column.isGenerated) edits = save.getEdits(position);
    workers.submit(position, [this, position, jobId = column.jobId, isGenerated = column.isGenerated, blocks = column.blocks, edits = std::move(edits)]() mutable {
        if (!isGenerated) {
            blocks = std::move(generator.generate(position)->blocks);
            for (const auto& [height, section] : edits) blocks.sections[height] = section;
        }
        ENetPacket* packet = createPacket(position, blocks);
        std::lock_guard<std::mutex> lock(finishedMutex);
        finished.push_back({position, jobId, std::move(blocks), packet});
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

ENetPacket* World::createPacket(glm::ivec2 position, const ColumnBlocks& blocks) {
    ChunkPacketHeader header;
    header.x = position.x;
    header.z = position.y;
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

bool World::isGenerated(glm::ivec2 position) const {
    auto it = columns.find(position);
    return it != columns.end() && it->second.isGenerated;
}

glm::vec3 World::getSpawn() {
    if (spawn) return *spawn;
    constexpr int MIDDLE = WorldConfig::CHUNK_SIZE / 2;
    for (const glm::ivec2& position : ChunkMath::columnsInRadius(12)) {
        const auto column = generator.generate(position);
        int y = WorldConfig::MAX_HEIGHT - 1;
        while (y > 0 && column->blocks.get(MIDDLE, y, MIDDLE) == Block::AIR) y--;
        const Block ground = column->blocks.get(MIDDLE, y, MIDDLE);
        spawn = glm::vec3(position.x * WorldConfig::CHUNK_SIZE + MIDDLE + 0.5f, y + 1, position.y * WorldConfig::CHUNK_SIZE + MIDDLE + 0.5f);
        if (isSolid(ground) && ground != Block::OAK_LEAVES) break;
    }
    return *spawn; // nothing but water around: on the surface
}

Block World::getBlockAt(const glm::ivec3& position) const {
    if (!ChunkMath::isInsideHeight(position.y)) return Block::AIR;
    auto it = columns.find(ChunkMath::columnOf(position));
    if (it == columns.end()) return Block::AIR;
    const glm::ivec3 local = ChunkMath::localPosition(position);
    return it->second.blocks.get(local.x, local.y, local.z);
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
    save.storeSection(columnPosition, height, column.blocks.sections[height]);

    // The packet is out of date now. Players who still wait need a new one with the edit in it; for
    // everybody else it is made when the next player asks for the column.
    releasePacket(column.packet);
    column.jobId = 0;
    if (!column.waiting.empty()) startJob(columnPosition, column);
}
