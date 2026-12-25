#include "World.hpp"

World::World(int seed) : generator(seed) {}

void World::sentAndLoadChunkColumn(glm::ivec2 chunkColumnPosition, ENetPeer* peer) {

    ChunkToGenerate chunkToGenerate;
    chunkToGenerate.x = chunkColumnPosition.x;
    chunkToGenerate.z = chunkColumnPosition.y;
    chunkToGenerate.peer = peer;
    if (chunkColumns.find(chunkColumnPosition) == chunkColumns.end()) {
        std::lock_guard<std::mutex> lock(chunksToGenerateMutex);
        chunksToGenerate.push(chunkToGenerate);
        chunksToGenerateCV.notify_one();
    } else {
        // If the chunk column already exists, we still need to send it to the player
        ChunkToSend chunkToSend;
        chunkToSend.chunkPacket = chunkColumns[chunkColumnPosition];
        chunkToSend.upload = false;
        chunkToSend.peer = peer;
        std::lock_guard<std::mutex> lock(chunksToSendMutex);
        chunksToSend.push(chunkToSend);
    }

}

ChunkSendBuffer* World::chunkColumnToPacket(ChunkColumn& chunkColumn){
    ChunkSendBuffer* buffers = new ChunkSendBuffer[WorldConfig::CHUNK_COLUMN_HEIGHT];

    for (int y = 0; y < WorldConfig::CHUNK_COLUMN_HEIGHT; y++){
        ChunkPacketHeader header;
        header.x = chunkColumn.position.x;
        header.z = chunkColumn.position.y;
        header.y = y;
        std::memcpy(buffers[y].data, &header, sizeof(header));

        size_t bodyLength = ChunkCompression::encodeSection(*chunkColumn.blocks.sections[y], buffers[y].data + sizeof(header));
        buffers[y].length = sizeof(header) + bodyLength;
    }

    return buffers;
}

void World::unloadChunkColumns(std::vector<glm::ivec2> &chunkColumnsToUnload) {

    for (auto& chunkColumnPos : chunkColumnsToUnload) {
        chunkColumnPlayersLoadedCount[chunkColumnPos]--;
        if (chunkColumnPlayersLoadedCount[chunkColumnPos] <= 0) {
            chunkColumnPlayersLoadedCount.erase(chunkColumnPos);
            if (chunkColumns.find(chunkColumnPos) != chunkColumns.end()) {
                chunkColumns.erase(chunkColumnPos);
            }
        }
    }

}

void World::terrainGenerationWorkerThread() {

    while (terrainGenerationThreadsRunning) {

        ChunkToGenerate chunkToGenerate[chunkToGeneratePerThread];
        int chunksToGenerateCount = 0;

        {
            std::unique_lock<std::mutex> lock(chunksToGenerateMutex);

            chunksToGenerateCV.wait(lock, [this] { 
                return !chunksToGenerate.empty() || !terrainGenerationThreadsRunning;
            });

            if (!terrainGenerationThreadsRunning) {
                break; // Exit the thread if the flag is set to false
            }

            while (chunksToGenerateCount < chunkToGeneratePerThread && !chunksToGenerate.empty()) {
                chunkToGenerate[chunksToGenerateCount] = chunksToGenerate.front();
                chunksToGenerate.pop();
                chunksToGenerateCount++;
            }
        }


        for (int i = 0; i < chunksToGenerateCount; i++){
            ChunkToSend chunkToSend;
            chunkToSend.chunkPacket = generator.generate({chunkToGenerate[i].x, chunkToGenerate[i].z});
            chunkToSend.upload = true;
            chunkToSend.peer = chunkToGenerate[i].peer;
            std::lock_guard<std::mutex> lock(chunksToSendMutex);
            chunksToSend.push(std::move(chunkToSend));
        }

    }

}

Block World::getBlockAt(const glm::ivec3& position) const {
    if (!ChunkMath::isInsideHeight(position.y)) return Block::AIR;
    auto it = chunkColumns.find(ChunkMath::columnOf(position));
    if (it == chunkColumns.end()) return Block::AIR;
    const glm::ivec3 local = ChunkMath::localPosition(position);
    return it->second->blocks.get(local.x, local.y, local.z);
}

void World::updateBlock(glm::ivec3 position, Block block) {
    if (!ChunkMath::isInsideHeight(position.y)) return;
    auto it = chunkColumns.find(ChunkMath::columnOf(position));
    if (it == chunkColumns.end()) return;
    const glm::ivec3 local = ChunkMath::localPosition(position);
    it->second->blocks.set(local.x, local.y, local.z, block);
}
