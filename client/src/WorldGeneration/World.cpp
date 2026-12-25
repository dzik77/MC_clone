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
    return it->second->blocks.get(local.x, local.y, local.z);
}

void World::updateBlock(glm::ivec3 position, Block block) {

    if (!ChunkMath::isInsideHeight(position.y)) return;
    const glm::ivec2 column = ChunkMath::columnOf(position);
    auto it = chunkColumn.find(column);
    if (it == chunkColumn.end()) return;

    const glm::ivec3 local = ChunkMath::localPosition(position);
    if (it->second->blocks.get(local.x, local.y, local.z) == block) return;
    it->second->blocks.set(local.x, local.y, local.z, block);

    // A block at the edge of its section also changes the faces and shadows of the sections next to it.
    // At a corner of the section that can be up to seven others.
    const glm::ivec3 low = glm::ivec3(local.x, position.y % WorldConfig::CHUNK_SIZE, local.z);
    const glm::ivec3 section(column.x, position.y / WorldConfig::CHUNK_SIZE, column.y);
    auto touches = [](int coordinate, int offset) {
        return offset == 0 || (offset < 0 ? coordinate == 0 : coordinate == WorldConfig::CHUNK_SIZE - 1);
    };
    for (int dx = -1; dx <= 1; dx++) {
        for (int dy = -1; dy <= 1; dy++) {
            for (int dz = -1; dz <= 1; dz++) {
                if (touches(low.x, dx) && touches(low.y, dy) && touches(low.z, dz)) regenerateMeshForChunk(section + glm::ivec3(dx, dy, dz));
            }
        }
    }

}

// ---------------------------------------------------------------------------------------------
// Streaming
// ---------------------------------------------------------------------------------------------

void World::loadChunks(glm::vec3 playerPosition) {

    const glm::ivec2 center = ChunkMath::columnOf(playerPosition);
    if (center == lastPlayerChunkPosition && chunkColumn.contains(center)) return;
    lastPlayerChunkPosition = center;

    for (auto offset : chunksToLoadOffset) {
        const glm::ivec2 position = center + offset;
        if (chunkColumn.contains(position)) continue;
        auto column = std::make_unique<ChunkColumn>(position, renderer.getAllocator());
        renderer.addColumn(*column);
#ifdef DEBUG
        column->debugState = ChunkColumn::ChunkDebugState::Requested;
#endif
        chunkColumn[position] = std::move(column);
    }

}

void World::loadTerrain() {

    for (; !receivedChunks.empty(); receivedChunks.pop()) {

        ReceivedSection& received = receivedChunks.front();
        if (received.y < 0 || received.y >= WorldConfig::CHUNK_COLUMN_HEIGHT) continue;
        auto it = chunkColumn.find({received.x, received.z});
        if (it == chunkColumn.end()) continue;

        it->second->blocks.sections[received.y] = std::move(received.section);
        it->second->loadedChunks++;
        if (it->second->loadedChunks == WorldConfig::CHUNK_COLUMN_HEIGHT) {
            chunksToGenerateMesh.push(it->first);
#ifdef DEBUG
            it->second->debugState = ChunkColumn::ChunkDebugState::InMeshingQueue;
#endif
        }
    }

}

// The server decides what to unload, so that both sides always agree on what is loaded.
void World::unloadChunkColumn(glm::ivec2 chunkColumnPos) {
    auto it = chunkColumn.find(chunkColumnPos);
    if (it == chunkColumn.end()) return;
    renderer.removeColumn(*it->second);
    chunkColumn.erase(it);
}

// ---------------------------------------------------------------------------------------------
// Meshing and drawing
// ---------------------------------------------------------------------------------------------

MeshJob World::createMeshJob(glm::ivec3 position, bool priority) {
    MeshJob job{position, {}, timeStamp++, priority};
    for (int dx = -1; dx <= 1; dx++) {
        for (int dz = -1; dz <= 1; dz++) {
            auto it = chunkColumn.find({position.x + dx, position.z + dz});
            if (it == chunkColumn.end()) continue;
            for (int dy = -1; dy <= 1; dy++) {
                const int height = position.y + dy;
                if (height < 0 || height >= WorldConfig::CHUNK_COLUMN_HEIGHT) continue;
                job.blocks.at(dx, dy, dz) = it->second->blocks.sections[height];
            }
        }
    }
    return job;
}

void World::queueColumnForMeshing(glm::ivec2 position) {
    if (!chunkColumn.contains(position)) return;
    std::vector<MeshJob> jobs;
    for (int height = 0; height < WorldConfig::CHUNK_COLUMN_HEIGHT; height++) {
        jobs.push_back(createMeshJob({position.x, height, position.y}, false));
    }
    meshWorkers.push(std::move(jobs));
}

void World::regenerateMeshForChunk(glm::ivec3 position) {
    if (position.y < 0 || position.y >= WorldConfig::CHUNK_COLUMN_HEIGHT) return;
    if (!chunkColumn.contains({position.x, position.z})) return;
    meshWorkers.pushFirst(createMeshJob(position, true));
}

void World::generateMesh() {

    const bool hasEdgeWork = !chunksGeneratedOnEdge.empty();
    for (const glm::ivec2& position : chunksGeneratedOnEdge) queueColumnForMeshing(position);
    chunksGeneratedOnEdge.clear();

    for (; !chunksToGenerateMesh.empty(); chunksToGenerateMesh.pop()) {
        const glm::ivec2 position = chunksToGenerateMesh.top();
        queueColumnForMeshing(position);
        // Neighbours meshed earlier treated this column as air and drew walls towards it.
        for (const glm::ivec2 offset : {glm::ivec2(-1, 0), glm::ivec2(1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1),
                                        glm::ivec2(-1, -1), glm::ivec2(1, -1), glm::ivec2(-1, 1), glm::ivec2(1, 1)}) {
            if (chunkColumn.contains(position + offset)) chunksGeneratedOnEdge.insert(position + offset);
        }
    }

    if (hasEdgeWork) meshWorkers.wakeOne();

}

void World::uploadChunksToGPU() {

    for (int uploads = 0; uploads < MAX_UPLOADS_PER_FRAME;) {
        const std::optional<MeshResult> result = meshWorkers.takeFinished();
        if (!result) return;
        const glm::ivec3 position = result->position;
        auto it = chunkColumn.find({position.x, position.z});
        if (it == chunkColumn.end()) continue;

        // Workers can finish out of order. Never replace a newer mesh with an older one.
        Chunk& chunk = it->second->chunks[position.y];
        if (chunk.timeStamp > result->timestamp) continue;
        chunk.timeStamp = result->timestamp;
        renderer.uploadMesh(chunk, result->mesh);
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
