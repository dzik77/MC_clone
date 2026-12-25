#pragma once
#include <ChunkMath.hpp>
#include <Dimension.hpp>
#include <Engine/Networking.hpp>
#include <IWorldAccesor.hpp>
#include <WorkerPool.hpp>
#include <WorldGeneration/Chunk.hpp>
#include <WorldGeneration/ChunkMesher.hpp>
#include <WorldGeneration/FarTerrainRenderer.hpp>
#include <WorldGeneration/WorldRenderer.hpp>
#include <glm/glm.hpp>
#include <chrono>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

// The client's copy of the world around the player.
//
// The server decides which columns the client has; this class only follows. A received column waits
// until its eight neighbours are there too, because they influence the faces and shadows at its edge.
// Then a worker meshes it, once, and the main thread copies the result to the GPU.
class World : public IWorldAccessor {
    public:

        void initialize(unsigned int textureArray);
        void clean();

        // Streaming, called when the server sends something
        void loadColumn(ReceivedColumn received);
        void unloadChunkColumn(glm::ivec2 position);
        void addFarTile(const FarTerrain::Tile& tile);
        // Tiles of the land far away that the server should be asked for now
        std::vector<FarTerrain::Id> takeFarRequests() { return std::exchange(farRequests, {}); }

        // Once per frame: sorts the waiting work by distance and uploads finished meshes.
        void update(glm::vec3 playerPosition);
        // Once per frame, in this order. The camera is not always where the player is.
        void beginFrame(glm::vec3 playerPosition, const glm::mat4& projection, const glm::mat4& view);
        void renderOpaque() { renderer.renderOpaque(); }
        void renderFar() { far.draw(lastViewProjection, lastCamera, renderer.isCullingEnabled); }
        void renderTransparent() { renderer.renderTransparent(); }
        void endFrame() { renderer.endFrame(); }
#ifdef DEBUG
        void renderDebugWindow(glm::vec3 playerPosition);
#endif

        // IWorldAccessor
        Block getBlockAt(const glm::ivec3& position) const override;
        void updateBlock(glm::ivec3 position, Block block) override;

        // Blocks that have disappeared since the last call, for the pieces that fly around
        std::vector<std::pair<glm::ivec3, Block>> takeBrokenBlocks() { return std::exchange(brokenBlocks, {}); }

        // Climate where somebody stands, mild where nothing is known. For sky, fog and weather.
        struct LocalClimate { float temperature = 0.5f, humidity = 0.5f; Biome biome = Biome::PLAINS; };
        LocalClimate getClimateAt(glm::vec3 position) const;

        // Sky light in the upper four bits, lamps in the lower four. For everything that is not a block.
        uint8_t getLightAt(glm::vec3 position);
        // The lowest height that rain and sun reach directly
        int getSkyHeight(int x, int z) const;
        // Of a whole column, null if it is not loaded. Another object after every edit that can be seen from above.
        std::shared_ptr<const SkyHeights> getSkyHeights(glm::ivec2 column) const;

        bool hasColumn(glm::ivec2 position) const { return columns.contains(position); }
        // True when every column in view has arrived, is meshed and is on the GPU.
        bool isFullyLoaded(glm::vec3 playerPosition);
        // What isFullyLoaded is waiting for, for the log of a test
        std::string describeLoading(glm::vec3 playerPosition) const;
        size_t getGpuBufferBytes() const { return renderer.getGpuBufferBytes() + far.getGpuBufferBytes(); }
        uint64_t getFarFacesDrawn() const { return far.getFacesDrawn(); }
        int getFarTileRepeats() const { return far.getRepeats(); }
        size_t getFarTileCount() const { return far.getTileCount(); }
        size_t getColumnCount() const { return columns.size(); }
        // Forgets everything, before entering another world.
        void clear();
        // The same, and the world is another place from now on. How far one can see depends on it.
        void enter(DimensionId dimension);
        uint64_t getFacesDrawn() const { return renderer.getFacesDrawn() + far.getFacesDrawn(); }
        double getLongestSearch() const { return renderer.getLongestSearch(); }
        void setCullingEnabled(bool isEnabled) { renderer.isCullingEnabled = isEnabled; }

    private:

        // Uploading stops for this frame after this long, so that loading does not cause stutter.
        static constexpr std::chrono::microseconds UPLOAD_BUDGET{2000};

        struct MeshResult {
            glm::ivec3 position; // column x, height, column z
            int timestamp;
            SectionMesh mesh;
        };

        SectionNeighbourhood getNeighbourhood(glm::ivec3 position) const;
        void meshColumnIfReady(glm::ivec2 position);
        void meshSectionUrgently(glm::ivec3 position);
        void uploadFinishedMeshes();

        // Columns in view relative to the player, nearest first
        std::vector<glm::ivec2> viewOffsets = ChunkMath::columnsInRadius(WorldConfig::VIEW_RADIUS);

        WorldRenderer renderer; // declared before the columns: they give their GPU memory back when destroyed
        FarTerrainRenderer far;
        std::vector<FarTerrain::Id> farRequests;
        std::vector<std::pair<glm::ivec3, Block>> brokenBlocks;
        glm::ivec2 lastMapCenter{INT32_MAX};
        void updateColumnMap(glm::ivec2 center);
        glm::mat4 lastViewProjection{1.0f};
        glm::vec3 lastCamera{0.0f};
        ColumnMap columns;
        int firstValidTimestamp = 1; // older meshes belong to a world that was cleared
        int nextTimestamp = 1; // grows with every mesh job, so that old results can be told from new ones
        void forgetLight(glm::ivec2 column); // after a change there
        bool hasUnloaded = false;
        struct CachedLight {
            glm::ivec3 section;
            std::unique_ptr<SectionLight> light;
            uint64_t lastUsed; // frame
        };
        std::vector<CachedLight> lightCache; // the sections asked for in the last frames
        uint64_t frame = 0;

        std::mutex finishedMutex; // protects finished
        std::deque<MeshResult> finished;

        WorkerPool workers; // last member: stops before anything it uses is destroyed
};
