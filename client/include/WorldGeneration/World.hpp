#pragma once
#include <glm/glm.hpp>
#include <WorldGeneration/Chunk.hpp>
#include <vector>
#include <Engine/Shaders.hpp>
#include <Engine/TextureManager.hpp>
#include <FastNoise/FastNoise.h>
#include <set>
#include <Engine/VramAllocator.hpp>
#include <Engine/Engine.hpp>
#include <stack>
#include <map>
#include <queue>
#include <deque>
#include <numeric>
#include <IWorldAccesor.hpp>
#include <mutex>
#include <thread>
#include <condition_variable>
#include <memory>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/hash.hpp>
#include <ankerl/unordered_dense.h>
#include <hash.hpp>

#include <enet/enet.h>
#include <PacketType.hpp>

constexpr int PREALLOCATE_CHUNKS = 150000;

class World : public IWorldAccessor {
    public:
    
        World();
        void initialize(unsigned int textureArray);
        void generateTerrain(ChunkColumn &chunkColumn);
        void loadTerrain();
        void generateMesh();
        void loadChunks(glm::vec3 playerPosition);
        void updateBlock(glm::ivec3 position, Block block) override;
        void unloadChunkColumn(glm::ivec2 chunkColumnPos);
        void requestChunk(glm::ivec2 chunkColumnPos);
        void renderOpaque(glm::vec3 playerPosition);
        void renderTransparent(glm::vec3 playerPosition);
#ifdef DEBUG
        void renderDebugWindow(glm::vec3 playerPosition);
#endif
        void clean();
        void setServerPeer(ENetPeer* peer) { serverPeer = peer; }
        ~World();

        std::queue<ChunkPacket> receivedChunks;

        void setRenderDistance(int distance);
        
        void startMeshGenerationThreads() {
            meshGenerationThreadsRunning = true;
            for (int i = 0; i < meshGenerationThreadCount; i++) {
                meshGenerationThreads.emplace_back(&World::meshGenerationWorkerThread, this);
            }
        }
        void stopMeshGenerationThreads() {
            meshGenerationThreadsRunning = false;
            chunksToGenerateMeshQueue_cv.notify_all();
            for (auto& thread : meshGenerationThreads) {
                if (thread.joinable()) {
                    thread.join();
                }
            }
            meshGenerationThreads.clear();
        }

        // multithreading
        void uploadChunksToGPU();

        // True when every column in view has arrived, is meshed and is on the GPU.
        bool isFullyLoaded(glm::vec3 playerPosition);
        // Size of all buffers this class reserved on the GPU.
        size_t getGpuBufferBytes() const;
        
        private:
        
        // networking
        ENetPeer* serverPeer; // MUST BE SET
        
        // textures
        unsigned int textureArray;

        // render distance
        int renderDistance = 32;
        std::vector<glm::ivec2> chunksToLoadOffset; // based on render distance, calculated in setRenderDistance
        
        // allocator
        VramAllocator vramAllocator;
        GLuint globalVAO;
        
        // Chunks data proccesing
        glm::ivec2 lastPlayerChunkPosition = glm::ivec2(0, 0);
        ankerl::unordered_dense::map<glm::ivec2, std::shared_ptr<ChunkColumn>, IVec2Hash> chunkColumn;
        std::stack<int> freeChunkPositionIndices;
        std::stack<glm::ivec2> chunksToGenerateMesh;
        ankerl::unordered_dense::set<glm::ivec2, IVec2Hash> chunksGeneratedOnEdge;

        // Chunk columns the server has told us to unload; processed opportunistically since a
        // column can still be referenced by an in-flight mesh job (see processPendingUnloads)
        std::vector<glm::ivec2> pendingChunkUnloads;
        void processPendingUnloads();
        
        // Chunks waiting for mesh generation
        void regenerateMeshForChunk(glm::ivec3 position);
        struct MeshJob {
            std::shared_ptr<ChunkColumn> chunkColumn;
            int columnHeight;
            std::shared_ptr<ChunkColumn> chunkColumn_Front;
            std::shared_ptr<ChunkColumn> chunkColumn_Back;
            std::shared_ptr<ChunkColumn> chunkColumn_Left;
            std::shared_ptr<ChunkColumn> chunkColumn_Right;
            int timestamp;
            bool priority; // block edits jump the upload queue too, not just the mesh queue
        };
        int timeStamp = 0;
        std::deque<MeshJob> chunksToGenerateMeshQueue;
        int meshJobsInProgress = 0; // taken from the queue, not yet handed to the upload queue
        std::mutex chunksToGenerateMeshQueue_mutex;
        std::condition_variable chunksToGenerateMeshQueue_cv;
        const int meshesToGeneratePerThread = 10;
        const int meshGenerationThreadCount = 4;
        bool meshGenerationThreadsRunning = true;
        void meshGenerationWorkerThread(); // Worker thread for mesh generation
        std::vector<std::thread> meshGenerationThreads;

        // Chunks waiting for mesh upload to GPU
        std::deque<glm::ivec3> chunksToUploadToGPU;
        std::mutex chunksToUploadToGPU_mutex;

        const int chunksToUploadToGPUPerFrame = 100; // Limit the number of chunks uploaded to GPU per frame to avoid stalling the GPU

        // IWorldAccessor implementation
        Block getBlockAt(const glm::ivec3& position) const override;

        // Shader Storage Buffer Object (SSBO) for chunk positions
        GLuint chunkSSBO;
        ChunkPosition* ssboData;

        // Indirect draw commands buffer
        GLuint indirectCommandBuffer;
        DrawElementsIndirectCommand* mappedIndirectCommands;
        size_t indirectCommandBufferSize;

        // Double-buffering state shared between renderOpaque and renderTransparent
        // (both must use the same buffer slot within a frame; advanced once per frame by renderOpaque)
        int currentFrame = 0;
        int currentBufferIndex = 0;

};