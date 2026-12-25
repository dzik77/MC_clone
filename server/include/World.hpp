#pragma once

#include <TerrainGenerator.hpp>
#include <ChunkMath.hpp>
#include <WorldConfig.hpp>
#include <glm/glm.hpp>
#include <PacketType.hpp>
#include <ankerl/unordered_dense.h>
#include <IWorldAccesor.hpp>
#include <memory>
#include <Chunk.hpp>
#include <queue>
#include <mutex>
#include <hash.hpp>
#include <iostream>
#include <thread>
#include <atomic>
#include <condition_variable>
#include <ChunkCompression.hpp>
#include <cstring>

// One compressed, ready-to-send chunk packet (header + variable-length compressed body).
struct ChunkSendBuffer {
    uint8_t data[sizeof(ChunkPacketHeader) + ChunkCompression::MAX_BODY_SIZE];
    size_t length;
};

// All columns that at least one player can see.
//
// The main thread asks for a column with sentAndLoadChunkColumn. If it is missing, a generator thread
// creates it and puts it into chunksToSend, from where the main thread stores and sends it. The map
// itself is only ever touched by the main thread, so it needs no lock.
class World : public IWorldAccessor {
    public:

        explicit World(int seed);

        // terain generation
        void playerLoadedChunkColumn(glm::ivec2 chunkColumnPosition){
            chunkColumnPlayersLoadedCount[chunkColumnPosition]++;
        }
        int playersLoadedChunkColumn(glm::ivec2 chunkColumnPosition){
            if (chunkColumnPlayersLoadedCount.find(chunkColumnPosition) != chunkColumnPlayersLoadedCount.end()){
                return chunkColumnPlayersLoadedCount[chunkColumnPosition];
            } else {
                return 0;
            }
        }
        void sentAndLoadChunkColumn(glm::ivec2 chunkColumnPosition, ENetPeer* peer);
        ChunkSendBuffer* chunkColumnToPacket(ChunkColumn& chunkColumn);
        void uploadChunk(std::shared_ptr<ChunkColumn> chunkColumn){
            chunkColumns[chunkColumn->position] = std::move(chunkColumn);
        }

        void unloadChunkColumns(std::vector<glm::ivec2> &chunkColumnsToUnload);

        // IWorldAccessor interface
        void updateBlock(glm::ivec3 position, Block block) override;
        
        // Multithreading
        std::condition_variable chunksToGenerateCV;
       
        std::queue<ChunkToSend> chunksToSend;
        std::mutex chunksToSendMutex;
        
        void startTerrainGenerationThreads() {
            terrainGenerationThreadsRunning = true;
            for (int i = 0; i < terrainGenerationThreadsCount; i++) {
                terrainGenerationThreads.emplace_back(&World::terrainGenerationWorkerThread, this);
            }
        }
        void stopTerrainGenerationThreads() {
            terrainGenerationThreadsRunning = false;
            chunksToGenerateCV.notify_all();
            for (auto& thread : terrainGenerationThreads) {
                if (thread.joinable()) {
                    thread.join();
                }
            }
            terrainGenerationThreads.clear();
        }

    private:
        
    const TerrainGenerator generator;

    // Chunk data
    ankerl::unordered_dense::map<glm::ivec2, std::shared_ptr<ChunkColumn>, IVec2Hash> chunkColumns; // access only on main thread
    ankerl::unordered_dense::map<glm::ivec2, int, IVec2Hash> chunkColumnPlayersLoadedCount; // access only on main thread

    // Multithreading
    const int chunkToGeneratePerThread = 10;
    const int terrainGenerationThreadsCount = 4;
    std::atomic<bool> terrainGenerationThreadsRunning = true;
    void terrainGenerationWorkerThread();
    std::vector<std::thread> terrainGenerationThreads;

    // Multithreading synchronization
    std::queue<ChunkToGenerate> chunksToGenerate;
    std::mutex chunksToGenerateMutex;

    Block getBlockAt(const glm::ivec3& position) const override;

};
