#include <WorldGeneration/World.hpp>

void World::initialize(unsigned int textureArray) {
    renderer.initialize(textureArray);
    setRenderDistance(renderDistance);
}

void World::clean() {
    meshWorkers.stop();
    chunkColumn.clear();
    renderer.clean();
}

void World::setRenderDistance(int distance) {
    renderDistance = distance;
    chunksToLoadOffset = ChunkMath::columnsInRadius(distance);
}

// ---------------------------------------------------------------------------------------------
// Blocks
// ---------------------------------------------------------------------------------------------

Block World::getBlockAt(const glm::ivec3& position) const {
    if (!ChunkMath::isInsideHeight(position.y)) return Block::AIR;
    auto it = chunkColumn.find(ChunkMath::columnOf(position));
    if (it == chunkColumn.end()) return Block::AIR;
    const glm::ivec3 local = ChunkMath::localPosition(position);
    return it->second->blocks[local.x][local.y][local.z];
}

void World::updateBlock(glm::ivec3 position, Block block) {

    if (!ChunkMath::isInsideHeight(position.y)) return;
    const glm::ivec2 column = ChunkMath::columnOf(position);
    auto it = chunkColumn.find(column);
    if (it == chunkColumn.end()) return;

    const glm::ivec3 local = ChunkMath::localPosition(position);
    Block& stored = it->second->blocks[local.x][local.y][local.z];
    if (stored == block) return;
    stored = block;

    // A block at the edge of its section also changes which faces the neighbour shows.
    const glm::ivec3 chunkPos(column.x, position.y / WorldConfig::CHUNK_SIZE, column.y);
    const int localY = position.y % WorldConfig::CHUNK_SIZE;
    regenerateMeshForChunk(chunkPos);
    if (local.x == 0){
        regenerateMeshForChunk({chunkPos.x-1, chunkPos.y, chunkPos.z});
    } else if (local.x == WorldConfig::CHUNK_SIZE-1){
        regenerateMeshForChunk({chunkPos.x+1, chunkPos.y, chunkPos.z});
    }
    if (local.z == 0){
        regenerateMeshForChunk({chunkPos.x, chunkPos.y, chunkPos.z-1});
    } else if (local.z == WorldConfig::CHUNK_SIZE-1){
        regenerateMeshForChunk({chunkPos.x, chunkPos.y, chunkPos.z+1});
    }
    if (localY == 0){
        regenerateMeshForChunk({chunkPos.x, chunkPos.y-1, chunkPos.z});
    } else if (localY == WorldConfig::CHUNK_SIZE-1){
        regenerateMeshForChunk({chunkPos.x, chunkPos.y+1, chunkPos.z});
    }

}

// ---------------------------------------------------------------------------------------------
// Streaming
// ---------------------------------------------------------------------------------------------

void World::loadChunks(glm::vec3 playerPosition) {

    // The server decides what to unload, so that both sides always agree on what is loaded.
    // This runs every frame, so an unload also finishes while the player stands still.
    processPendingUnloads();

    const glm::ivec2 center = ChunkMath::columnOf(playerPosition);
    if (center == lastPlayerChunkPosition && chunkColumn.contains(center)) return;
    lastPlayerChunkPosition = center;

    for (auto offset : chunksToLoadOffset) {
        const glm::ivec2 position = center + offset;
        if (chunkColumn.contains(position)) continue;
        auto column = std::make_shared<ChunkColumn>(position, renderer.getAllocator());
        renderer.addColumn(*column);
#ifdef DEBUG
        column->debugState = ChunkColumn::ChunkDebugState::Requested;
#endif
        chunkColumn[position] = std::move(column);
    }

}

void World::loadTerrain() {

    for (; !receivedChunks.empty(); receivedChunks.pop()) {

        const ChunkPacket& packet = receivedChunks.front();
        if (packet.y < 0 || packet.y >= WorldConfig::CHUNK_COLUMN_HEIGHT) continue;
        auto it = chunkColumn.find({packet.x, packet.z});
        if (it == chunkColumn.end()) continue;

        for (int x = 0; x < WorldConfig::CHUNK_SIZE; x++) {
            for (int y = 0; y < WorldConfig::CHUNK_SIZE; y++) {
                for (int z = 0; z < WorldConfig::CHUNK_SIZE; z++) {
                    it->second->blocks[x][y + packet.y * WorldConfig::CHUNK_SIZE][z] = packet.chunkBlocks[x * WorldConfig::CHUNK_SIZE * WorldConfig::CHUNK_SIZE + y * WorldConfig::CHUNK_SIZE + z];
                }
            }
        }
        it->second->loadedChunks++;
        if (it->second->loadedChunks == WorldConfig::CHUNK_COLUMN_HEIGHT) {
            chunksToGenerateMesh.push(it->first);
#ifdef DEBUG
            it->second->debugState = ChunkColumn::ChunkDebugState::InMeshingQueue;
#endif
        }
    }

}

void World::unloadChunkColumn(glm::ivec2 chunkColumnPos) {
    pendingChunkUnloads.push_back(chunkColumnPos);
}

void World::processPendingUnloads() {
    std::erase_if(pendingChunkUnloads, [this](const glm::ivec2& position) {
        auto it = chunkColumn.find(position);
        if (it == chunkColumn.end()) return true;
        if (it->second.use_count() > 1) return false; // a mesh job still reads it, try again next frame
        renderer.removeColumn(*it->second);
        chunkColumn.erase(it);
        return true;
    });
}

// ---------------------------------------------------------------------------------------------
// Meshing and drawing
// ---------------------------------------------------------------------------------------------

MeshJob World::createMeshJob(const std::shared_ptr<ChunkColumn>& column, glm::ivec2 position, int height, bool priority) {
    auto neighbour = [&](int dx, int dz) -> std::shared_ptr<ChunkColumn> {
        auto it = chunkColumn.find(position + glm::ivec2(dx, dz));
        return it == chunkColumn.end() ? nullptr : it->second;
    };
    return {column, height, neighbour(0, 1), neighbour(0, -1), neighbour(-1, 0), neighbour(1, 0), timeStamp++, priority};
}

void World::queueColumnForMeshing(glm::ivec2 position) {
    auto it = chunkColumn.find(position);
    if (it == chunkColumn.end()) return;
    std::vector<MeshJob> jobs;
    for (int height = 0; height < WorldConfig::CHUNK_COLUMN_HEIGHT; height++) {
        jobs.push_back(createMeshJob(it->second, position, height, false));
    }
    meshWorkers.push(std::move(jobs));
}

void World::regenerateMeshForChunk(glm::ivec3 position) {
    if (position.y < 0 || position.y >= WorldConfig::CHUNK_COLUMN_HEIGHT) return;
    const glm::ivec2 column(position.x, position.z);
    auto it = chunkColumn.find(column);
    if (it == chunkColumn.end()) return;
    meshWorkers.pushFirst(createMeshJob(it->second, column, position.y, true));
}

void World::generateMesh() {

    const bool hasEdgeWork = !chunksGeneratedOnEdge.empty();
    for (const glm::ivec2& position : chunksGeneratedOnEdge) queueColumnForMeshing(position);
    chunksGeneratedOnEdge.clear();

    for (; !chunksToGenerateMesh.empty(); chunksToGenerateMesh.pop()) {
        const glm::ivec2 position = chunksToGenerateMesh.top();
        queueColumnForMeshing(position);
        // Neighbours meshed earlier treated this column as air and drew walls towards it.
        for (const glm::ivec2 offset : {glm::ivec2(-1, 0), glm::ivec2(1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)}) {
            if (chunkColumn.contains(position + offset)) chunksGeneratedOnEdge.insert(position + offset);
        }
    }

    if (hasEdgeWork) meshWorkers.wakeOne();

}

void World::uploadChunksToGPU() {

    for (int uploads = 0; uploads < MAX_UPLOADS_PER_FRAME;) {
        const std::optional<glm::ivec3> position = meshWorkers.takeFinished();
        if (!position) return;
        auto it = chunkColumn.find({position->x, position->z});
        if (it == chunkColumn.end()) continue;

        Chunk& chunk = it->second->chunks[position->y];
        // When a worker is meshing this section again, it will also announce it again.
        std::unique_lock<std::mutex> lock(chunk.meshMutex, std::try_to_lock);
        if (!lock.owns_lock() || !chunk.hasMeshToUpload) continue;
        renderer.uploadMesh(chunk);
        uploads++;

#ifdef DEBUG
        bool allMeshed = true;
        for (int i = 0; i < WorldConfig::CHUNK_COLUMN_HEIGHT; i++) {
            if (!it->second->chunks[i].isMeshGenerated) {
                allMeshed = false;
                break;
            }
        }
        if (allMeshed) {
            it->second->debugState = ChunkColumn::ChunkDebugState::Ready;
        }
#endif
    }

}

void World::renderOpaque(glm::vec3 playerPosition) {
    renderer.renderOpaque(chunkColumn, chunksToLoadOffset, ChunkMath::columnOf(playerPosition));
}

void World::renderTransparent(glm::vec3 playerPosition) {
    renderer.renderTransparent(chunkColumn, chunksToLoadOffset, ChunkMath::columnOf(playerPosition));
}

bool World::isFullyLoaded(glm::vec3 playerPosition) {
    if (chunkColumn.empty() || !receivedChunks.empty() || !chunksToGenerateMesh.empty() || !chunksGeneratedOnEdge.empty()) return false;
    if (!meshWorkers.isIdle()) return false;
    const glm::ivec2 center = ChunkMath::columnOf(playerPosition);
    for (auto offset : chunksToLoadOffset) {
        auto it = chunkColumn.find(center + offset);
        if (it == chunkColumn.end()) return false;
        for (const Chunk& chunk : it->second->chunks) {
            if (!chunk.isMeshGenerated) return false;
        }
    }
    return true;
}
