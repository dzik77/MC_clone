#include <WorldGeneration/World.hpp>

void World::initialize(unsigned int textureArray) {
    renderer.initialize(textureArray);
}

void World::clear() {
    workers.removeWhere([](glm::ivec2) { return true; });
    for (auto& [position, column] : columns) renderer.removeColumn(*column);
    columns.clear();
    std::lock_guard<std::mutex> lock(finishedMutex);
    finished.clear();
}

void World::clean() {
    columns.clear();
    renderer.clean();
}

// ---------------------------------------------------------------------------------------------
// Blocks
// ---------------------------------------------------------------------------------------------

Block World::getBlockAt(const glm::ivec3& position) const {
    if (!ChunkMath::isInsideHeight(position.y)) return Block::AIR;
    auto it = columns.find(ChunkMath::columnOf(position));
    if (it == columns.end()) return Block::AIR;
    const glm::ivec3 local = ChunkMath::localPosition(position);
    return it->second->blocks.get(local.x, local.y, local.z);
}

World::LocalClimate World::getClimateAt(glm::vec3 position) const {
    const glm::ivec3 block = glm::floor(position);
    auto it = columns.find(ChunkMath::columnOf(block));
    if (it == columns.end()) return {};
    constexpr int SPACING = WorldConfig::CHUNK_SIZE / ColumnClimate::POINTS;
    const glm::ivec3 local = ChunkMath::localPosition(block);
    const int point = local.z / SPACING * ColumnClimate::POINTS + local.x / SPACING;
    const ColumnClimate& climate = it->second->climate;
    return {climate.temperature[point] / 255.0f, climate.humidity[point] / 255.0f, climate.biome[point]};
}

void World::updateBlock(glm::ivec3 position, Block block) {

    if (!ChunkMath::isInsideHeight(position.y)) return;
    const glm::ivec2 column = ChunkMath::columnOf(position);
    auto it = columns.find(column);
    if (it == columns.end()) return;

    const glm::ivec3 local = ChunkMath::localPosition(position);
    if (it->second->blocks.get(local.x, local.y, local.z) == block) return;
    it->second->blocks.set(local.x, local.y, local.z, block);

    // A block at the edge of its section also changes the faces and shadows of the sections next to it.
    // At a corner of the section that can be up to seven others.
    const glm::ivec3 inSection(local.x, position.y % WorldConfig::CHUNK_SIZE, local.z);
    const glm::ivec3 section(column.x, position.y / WorldConfig::CHUNK_SIZE, column.y);
    auto touches = [](int coordinate, int offset) {
        return offset == 0 || (offset < 0 ? coordinate == 0 : coordinate == WorldConfig::CHUNK_SIZE - 1);
    };
    for (int dx = -1; dx <= 1; dx++) {
        for (int dy = -1; dy <= 1; dy++) {
            for (int dz = -1; dz <= 1; dz++) {
                if (touches(inSection.x, dx) && touches(inSection.y, dy) && touches(inSection.z, dz)) meshSectionUrgently(section + glm::ivec3(dx, dy, dz));
            }
        }
    }

}

// ---------------------------------------------------------------------------------------------
// Streaming
// ---------------------------------------------------------------------------------------------

void World::loadColumn(ReceivedColumn received) {
    std::unique_ptr<ChunkColumn>& column = columns[received.position];
    if (!column) {
        column = std::make_unique<ChunkColumn>(received.position);
        renderer.addColumn(*column);
    }
    column->blocks = std::move(received.blocks);
    column->climate = received.climate;
    renderer.setClimate(received.position, received.climate);
    // It may have been the last missing neighbour of any of the columns around it.
    for (int dx = -1; dx <= 1; dx++) {
        for (int dz = -1; dz <= 1; dz++) meshColumnIfReady(received.position + glm::ivec2(dx, dz));
    }
}

void World::unloadChunkColumn(glm::ivec2 position) {
    auto it = columns.find(position);
    if (it == columns.end()) return;
    renderer.removeColumn(*it->second);
    columns.erase(it);
    hasUnloaded = true;
    // Somebody may edit the column while we do not have it. When it comes back, the columns next to it
    // have to be meshed again.
    for (int dx = -1; dx <= 1; dx++) {
        for (int dz = -1; dz <= 1; dz++) {
            auto neighbour = columns.find(position + glm::ivec2(dx, dz));
            if (neighbour != columns.end()) neighbour->second->isMeshRequested = false;
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Meshing
// ---------------------------------------------------------------------------------------------

SectionNeighbourhood World::getNeighbourhood(glm::ivec3 position) const {
    SectionNeighbourhood neighbourhood;
    for (int dx = -1; dx <= 1; dx++) {
        for (int dz = -1; dz <= 1; dz++) {
            auto it = columns.find({position.x + dx, position.z + dz});
            if (it == columns.end()) continue;
            for (int dy = -1; dy <= 1; dy++) {
                const int height = position.y + dy;
                if (height < 0 || height >= WorldConfig::CHUNK_COLUMN_HEIGHT) continue;
                neighbourhood.at(dx, dy, dz) = it->second->blocks.sections[height];
            }
        }
    }
    return neighbourhood;
}

void World::meshColumnIfReady(glm::ivec2 position) {

    auto it = columns.find(position);
    if (it == columns.end() || it->second->isMeshRequested) return;
    for (int dx = -1; dx <= 1; dx++) {
        for (int dz = -1; dz <= 1; dz++) {
            if (!columns.contains(position + glm::ivec2(dx, dz))) return;
        }
    }
    it->second->isMeshRequested = true;

    std::vector<SectionNeighbourhood> snapshots;
    for (int height = 0; height < WorldConfig::CHUNK_COLUMN_HEIGHT; height++) {
        snapshots.push_back(getNeighbourhood({position.x, height, position.y}));
    }
    workers.submit(position, [this, position, timestamp = nextTimestamp++, snapshots = std::move(snapshots)] {
        std::vector<MeshResult> results;
        for (int height = 0; height < WorldConfig::CHUNK_COLUMN_HEIGHT; height++) {
            results.push_back({{position.x, height, position.y}, timestamp, meshSection(snapshots[height])});
        }
        std::lock_guard<std::mutex> lock(finishedMutex);
        for (MeshResult& result : results) finished.push_back(std::move(result));
    });

}

void World::meshSectionUrgently(glm::ivec3 position) {
    if (position.y < 0 || position.y >= WorldConfig::CHUNK_COLUMN_HEIGHT) return;
    auto it = columns.find({position.x, position.z});
    // A column that was not meshed yet will get the edit with its first mesh.
    if (it == columns.end() || !it->second->isMeshRequested) return;
    workers.submitUrgent({position.x, position.z}, [this, position, timestamp = nextTimestamp++, snapshot = getNeighbourhood(position)] {
        MeshResult result{position, timestamp, meshSection(snapshot)};
        std::lock_guard<std::mutex> lock(finishedMutex);
        finished.push_front(std::move(result)); // also before all other uploads
    });
}

// ---------------------------------------------------------------------------------------------
// Every frame
// ---------------------------------------------------------------------------------------------

void World::update(glm::vec3 playerPosition) {
    if (hasUnloaded) {
        workers.removeWhere([this](glm::ivec2 position) { return !columns.contains(position); });
        hasUnloaded = false;
    }
    workers.setFocus({ChunkMath::columnOf(playerPosition)});
    uploadFinishedMeshes();
}

void World::uploadFinishedMeshes() {
    const auto deadline = std::chrono::steady_clock::now() + UPLOAD_BUDGET;
    while (std::chrono::steady_clock::now() < deadline) {
        MeshResult result;
        {
            std::lock_guard<std::mutex> lock(finishedMutex);
            if (finished.empty()) return;
            result = std::move(finished.front());
            finished.pop_front();
        }
        auto it = columns.find({result.position.x, result.position.z});
        if (it == columns.end()) continue;
        // Workers can finish out of order. Never replace a newer mesh with an older one.
        Chunk& chunk = it->second->chunks[result.position.y];
        if (chunk.timeStamp > result.timestamp) continue;
        chunk.timeStamp = result.timestamp;
        renderer.uploadMesh(chunk, result.mesh);
    }
}

void World::beginFrame(glm::vec3 playerPosition, const glm::mat4& projection, const glm::mat4& view) {
    const glm::vec3 cameraPosition(glm::inverse(view)[3]);
    renderer.beginFrame(columns, viewOffsets, ChunkMath::columnOf(playerPosition), projection * view, cameraPosition);
}

bool World::isFullyLoaded(glm::vec3 playerPosition) {
    if (columns.empty() || !workers.isIdle()) return false;
    {
        std::lock_guard<std::mutex> lock(finishedMutex);
        if (!finished.empty()) return false;
    }
    const glm::ivec2 center = ChunkMath::columnOf(playerPosition);
    for (const glm::ivec2& offset : viewOffsets) {
        auto it = columns.find(center + offset);
        if (it == columns.end()) return false;
        for (const Chunk& chunk : it->second->chunks) {
            if (!chunk.isMeshGenerated) return false;
        }
    }
    return true;
}
