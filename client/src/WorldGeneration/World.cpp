#include <WorldGeneration/World.hpp>
#include <algorithm>

void World::initialize(unsigned int textureArray) {
    renderer.initialize(textureArray);
    far.initialize(textureArray, renderer.getTintMap(), renderer.getIndexBuffer());
}

void World::clear() {
    workers.removeWhere([](glm::ivec2) { return true; });
    for (auto& [position, column] : columns) renderer.removeColumn(*column);
    columns.clear();
    lightCache.clear();
    far.clear();
    farRequests.clear();
    // A worker may still be busy with a section of the old world and deliver it later.
    firstValidTimestamp = nextTimestamp;
    std::lock_guard<std::mutex> lock(finishedMutex);
    finished.clear();
}

void World::enter(DimensionId dimension) {
    clear();
    // Two columns less than the server sends: a column is meshed when it has all its neighbours.
    viewOffsets = ChunkMath::columnsInRadius(std::min(WorldConfig::VIEW_RADIUS, Dimension::streamRadius(dimension) - 2));
    far.isEnabled = !Dimension::isQuiet(dimension);
    lastMapCenter = glm::ivec2(INT32_MAX);
}

void World::clean() {
    columns.clear();
    far.clean();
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
    const Block before = it->second->blocks.get(local.x, local.y, local.z);
    if (before == block) return;
    if (block == Block::AIR && brokenBlocks.size() < 50) brokenBlocks.push_back({position, before});
    it->second->blocks.set(local.x, local.y, local.z, block);

    const int flat = local.z * WorldConfig::CHUNK_SIZE + local.x;
    const int skyBefore = it->second->skyHeights->lowest[flat], skyAfter = SkyHeights::find(it->second->blocks, local.x, local.z);
    if (skyAfter != skyBefore || position.y == skyAfter - 1) { // the map also wants to know about another block on top
        auto heights = std::make_shared<SkyHeights>(*it->second->skyHeights);
        heights->lowest[flat] = static_cast<uint16_t>(skyAfter);
        it->second->skyHeights = std::move(heights);
    }

    // A block at the edge of its section also changes the faces and shadows of the sections next to it.
    // At a corner of the section that can be up to seven others. They come first. The light can change up
    // to 15 blocks away, so all sections around follow, also along the way where the sky now shines or no
    // longer does.
    const glm::ivec3 inSection(local.x, position.y % WorldConfig::CHUNK_SIZE, local.z);
    const glm::ivec3 section(column.x, position.y / WorldConfig::CHUNK_SIZE, column.y);
    auto touches = [](int coordinate, int offset) {
        return offset == 0 || (offset < 0 ? coordinate == 0 : coordinate == WorldConfig::CHUNK_SIZE - 1);
    };
    const int lowest = std::min(section.y, std::min(skyBefore, skyAfter) / WorldConfig::CHUNK_SIZE) - 1;
    const int highest = std::max(section.y, std::max(skyBefore, skyAfter) / WorldConfig::CHUNK_SIZE) + 1;
    std::vector<glm::ivec3> later;
    for (int y = lowest; y <= highest; y++) {
        for (int dx = -1; dx <= 1; dx++) {
            for (int dz = -1; dz <= 1; dz++) {
                const int dy = y - section.y;
                const bool isNext = std::abs(dy) <= 1 && touches(inSection.x, dx) && touches(inSection.y, dy) && touches(inSection.z, dz);
                if (isNext) meshSectionUrgently({section.x + dx, y, section.z + dz});
                else later.push_back({section.x + dx, y, section.z + dz});
            }
        }
    }
    for (const glm::ivec3& other : later) meshSectionUrgently(other);
    forgetLight(column);

}

void World::forgetLight(glm::ivec2 column) {
    std::erase_if(lightCache, [&](const auto& entry) { return std::abs(entry.section.x - column.x) <= 1 && std::abs(entry.section.z - column.y) <= 1; });
}

uint8_t World::getLightAt(glm::vec3 position) {
    const glm::ivec3 block = glm::floor(position);
    if (block.y >= WorldConfig::MAX_HEIGHT || !hasColumn(ChunkMath::columnOf(block))) return 0xF0;
    if (block.y < 0) return 0;
    const glm::ivec2 column = ChunkMath::columnOf(block);
    const glm::ivec3 section(column.x, block.y / WorldConfig::CHUNK_SIZE, column.y);
    auto it = std::find_if(lightCache.begin(), lightCache.end(), [&](const auto& entry) { return entry.section == section; });
    if (it == lightCache.end()) {
        // Only what nobody asked for lately goes, however many there are. With a fixed number, one creature
        // too many would make every request of every frame a miss.
        if (lightCache.size() >= 64) std::erase_if(lightCache, [&](const CachedLight& entry) { return entry.lastUsed + 30 < frame; });
        lightCache.push_back({section, std::make_unique<SectionLight>(getNeighbourhood(section)), frame});
        it = lightCache.end() - 1;
    }
    it->lastUsed = frame;
    const glm::ivec3 local = ChunkMath::localPosition(block);
    return (*it->light)[SectionLight::index(local.x, block.y % WorldConfig::CHUNK_SIZE, local.z)];
}

int World::getSkyHeight(int x, int z) const {
    const glm::ivec3 block(x, 0, z);
    auto it = columns.find(ChunkMath::columnOf(block));
    if (it == columns.end()) return 0;
    const glm::ivec3 local = ChunkMath::localPosition(block);
    return it->second->skyHeights->lowest[local.z * WorldConfig::CHUNK_SIZE + local.x];
}

std::shared_ptr<const SkyHeights> World::getSkyHeights(glm::ivec2 column) const {
    auto it = columns.find(column);
    return it == columns.end() ? nullptr : it->second->skyHeights;
}

// ---------------------------------------------------------------------------------------------
// Streaming
// ---------------------------------------------------------------------------------------------

void World::loadColumn(ReceivedColumn received) {
    if (!columns.contains(received.position) && !renderer.hasRoomForColumn()) return; // far more than a server should send
    std::unique_ptr<ChunkColumn>& column = columns[received.position];
    if (!column) {
        column = std::make_unique<ChunkColumn>(received.position);
        renderer.addColumn(*column);
    }
    column->blocks = std::move(received.blocks);
    column->climate = received.climate;
    column->skyHeights = SkyHeights::of(column->blocks);
    forgetLight(received.position);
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
    neighbourhood.height = position.y;
    for (int dx = -1; dx <= 1; dx++) {
        for (int dz = -1; dz <= 1; dz++) {
            auto it = columns.find({position.x + dx, position.z + dz});
            if (it == columns.end()) continue;
            neighbourhood.skyHeights[(dz + 1) * 3 + dx + 1] = it->second->skyHeights;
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
    frame++;
    if (hasUnloaded) {
        workers.removeWhere([this](glm::ivec2 position) { return !columns.contains(position); });
        hasUnloaded = false;
    }
    workers.setFocus({ChunkMath::columnOf(playerPosition)});
    uploadFinishedMeshes();
    const glm::ivec2 center = ChunkMath::columnOf(playerPosition);
    if (center != lastMapCenter || renderer.haveColumnsChanged) updateColumnMap(center);
    for (const FarTerrain::Id& id : far.update(playerPosition)) farRequests.push_back(id);
}

void World::addFarTile(const FarTerrain::Tile& tile) {
    far.addTile(tile);
    if (!tile.climate.empty()) renderer.setClimateArea(tile.id.origin(), tile.climate);
}

// Tells the far land where real blocks are drawn, so that it is left out there.
void World::updateColumnMap(glm::ivec2 center) {
    lastMapCenter = center;
    renderer.haveColumnsChanged = false;
    constexpr int SIZE = FarTerrainRenderer::MAP_SIZE;
    std::vector<uint8_t> map(SIZE * SIZE, 0);
    for (const glm::ivec2& offset : viewOffsets) {
        const auto it = columns.find(center + offset);
        if (it != columns.end() && it->second->isComplete()) map[(offset.y + SIZE / 2) * SIZE + offset.x + SIZE / 2] = 255;
    }
    const std::vector<uint8_t> complete = map;
    for (int z = 1; z < SIZE - 1; z++) for (int x = 1; x < SIZE - 1; x++) {
        const int i = z * SIZE + x;
        if (complete[i] && !(complete[i - 1] && complete[i + 1] && complete[i - SIZE] && complete[i + SIZE])) map[i] = 128;
    }
    far.setColumnMap(center - SIZE / 2, map);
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
        if (it == columns.end() || result.timestamp < firstValidTimestamp) continue;
        // Workers can finish out of order. Never replace a newer mesh with an older one.
        Chunk& chunk = it->second->chunks[result.position.y];
        if (chunk.timeStamp > result.timestamp) continue;
        chunk.timeStamp = result.timestamp;
        renderer.uploadMesh(*it->second, result.position.y, result.mesh);
    }
}

void World::beginFrame(glm::vec3 playerPosition, const glm::mat4& projection, const glm::mat4& view) {
    const glm::vec3 cameraPosition(glm::inverse(view)[3]);
    renderer.findReachable(columns, viewOffsets, ChunkMath::columnOf(playerPosition), cameraPosition, isOpaque(getBlockAt(glm::floor(cameraPosition))));
    lastViewProjection = projection * view;
    lastCamera = cameraPosition;
    renderer.beginFrame(columns, viewOffsets, ChunkMath::columnOf(playerPosition), projection * view, cameraPosition);
}

std::string World::describeLoading(glm::vec3 playerPosition) const {
    int missing = 0, unmeshed = 0;
    for (const glm::ivec2& offset : viewOffsets) {
        const auto it = columns.find(ChunkMath::columnOf(playerPosition) + offset);
        if (it == columns.end()) missing++;
        else if (!it->second->isComplete()) unmeshed++;
    }
    return std::to_string(missing) + " columns are missing, " + std::to_string(unmeshed) + " have no mesh, the far land is " + (far.isComplete() ? "complete" : "not complete: " + far.describe())
         + ", the player is at " + std::to_string(playerPosition.x) + " " + std::to_string(playerPosition.y) + " " + std::to_string(playerPosition.z);
}

bool World::isFullyLoaded(glm::vec3 playerPosition) {
    if (columns.empty() || !workers.isIdle() || !far.isComplete()) return false;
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
