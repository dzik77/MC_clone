#pragma once
#include <ChunkMath.hpp>
#include <IWorldAccesor.hpp>
#include <PacketType.hpp>
#include <WorldGeneration/Chunk.hpp>
#include <WorldGeneration/MeshWorkers.hpp>
#include <WorldGeneration/WorldRenderer.hpp>
#include <ankerl/unordered_dense.h>
#include <glm/glm.hpp>
#include <hash.hpp>
#include <queue>
#include <stack>
#include <vector>

// The client's copy of the world around the player.
//
// The server alone decides which columns are here: one is made when its first blocks arrive, and goes
// away when the server says so.
//
// Networking fills receivedChunks. Every frame the game calls, in this order: freeUnloadedColumns,
// generateMesh (hand new columns to the mesh workers), uploadChunksToGPU, the two render passes, and
// loadTerrain (copy received blocks into their columns).
class World : public IWorldAccessor {
    public:

        void initialize(unsigned int textureArray);
        void clean();

        void setRenderDistance(int distance);
        void startMeshGenerationThreads() { meshWorkers.start(); }
        void stopMeshGenerationThreads() { meshWorkers.stop(); }

        // Streaming
        std::queue<ChunkPacket> receivedChunks;
        void loadTerrain();
        void unloadChunkColumn(glm::ivec2 chunkColumnPos);
        void freeUnloadedColumns();

        // Meshing and drawing
        void generateMesh();
        void uploadChunksToGPU();
        void renderOpaque(glm::vec3 playerPosition);
        void renderTransparent(glm::vec3 playerPosition);
#ifdef DEBUG
        void renderDebugWindow(glm::vec3 playerPosition);
#endif

        // IWorldAccessor
        Block getBlockAt(const glm::ivec3& position) const override;
        void updateBlock(glm::ivec3 position, Block block) override;

        // True when every column in view has arrived, is meshed and is on the GPU.
        bool isFullyLoaded(glm::vec3 playerPosition);
        size_t getGpuBufferBytes() const { return renderer.getGpuBufferBytes(); }

    private:

        static constexpr int MAX_UPLOADS_PER_FRAME = 100; // more would make single frames visibly longer

        int renderDistance = 32;
        std::vector<glm::ivec2> chunksToLoadOffset; // columns in view relative to the player, nearest first

        WorldRenderer renderer; // declared before the columns: they give their GPU memory back when destroyed
        ColumnMap chunkColumn;
        MeshWorkers meshWorkers;

        // Meshing
        int timeStamp = 0; // grows with every mesh job, so workers can tell old jobs from new ones
        std::stack<glm::ivec2> chunksToGenerateMesh; // columns that just became complete
        ankerl::unordered_dense::set<glm::ivec2, IVec2Hash> chunksGeneratedOnEdge; // their neighbours, meshed again
        MeshJob createMeshJob(const std::shared_ptr<ChunkColumn>& column, glm::ivec2 position, int height, bool priority);
        void queueColumnForMeshing(glm::ivec2 position);
        void regenerateMeshForChunk(glm::ivec3 position);

        // Columns the server told us to unload. They are no longer part of the world, but a mesh job may
        // still read one, so their memory is given back as soon as nobody does.
        std::vector<std::shared_ptr<ChunkColumn>> unloadedColumns;
};
