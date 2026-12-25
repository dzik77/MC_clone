#pragma once
#include <ChunkMath.hpp>
#include <IWorldAccesor.hpp>
#include <TerrainGenerator.hpp>
#include <WorkerPool.hpp>
#include <WorldSave.hpp>
#include <ankerl/unordered_dense.h>
#include <enet/enet.h>
#include <functional>
#include <glm/glm.hpp>
#include <hash.hpp>
#include <mutex>
#include <optional>
#include <vector>

using PlayerId = uint32_t;

// One dimension: all of its columns that at least one player needs.
//
// The way of a column: a player subscribes to it, a worker generates and compresses it, and at the
// next tick deliverFinished stores it and sends it to everybody who waits. The compressed packet is
// kept until the column changes, so ten players in one place cost one compression, not ten.
//
// Only the main thread touches the columns. Workers get a snapshot and put their result into a
// queue with a lock.
class World : public IWorldAccessor {
    public:

        // Edited sections come from the save and go back to it.
        World(WorldSave& save, DimensionId dimension, std::optional<glm::ivec2> spawn = std::nullopt);
        ~World();

        void subscribe(glm::ivec2 position, PlayerId player);
        void unsubscribe(glm::ivec2 position, PlayerId player);
        // Everybody who has the column or will get it.
        const std::vector<PlayerId>& getSubscribers(glm::ivec2 position) const;

        // The columns the players stand in. Work close to them is done first.
        void setPlayerColumns(std::vector<glm::ivec2> columns) { workers.setFocus(std::move(columns)); }

        // Stores what the workers finished and calls send for each player that waited for it.
        void deliverFinished(const std::function<void(PlayerId, ENetPacket*)>& send);

        // The land far away. The answer comes with deliverFarTiles, which may be some ticks later.
        void requestFarTile(FarTerrain::Id id, PlayerId player);
        void deliverFarTiles(const std::function<void(PlayerId, ENetPacket*)>& send);

        bool isGenerated(glm::ivec2 position) const;
        std::optional<Village> findVillage(glm::vec3 position) const { return terrain ? terrain->findVillage(ChunkMath::columnOf(position)) : std::nullopt; }
        Biome getBiome(glm::ivec3 position) const; // only where the column is generated
        // Where new players start: dry land near the middle of the world, on top of whatever is there now.
        glm::vec3 getSpawn();
        // In a quiet place: the nearest free floor, with some room and no door next to it.
        glm::vec3 findArrival(glm::vec2 near) const;
        // Whether a player fits in there. These two also work where nothing is loaded.
        bool isFree(glm::vec3 feet) const;
        // For somebody who slept in this bed: the spot next to it, or a place nearby if there is no longer room or no ground.
        // Nothing if the bed is gone. Works where nothing is loaded, too.
        std::optional<glm::vec3> findWakeUpPlace(glm::ivec3 bed, glm::vec3 feet) const;
        // The nearest ground within a few blocks where a player can stand, not next to a door
        std::optional<glm::vec3> findStandingPlace(glm::vec3 near) const;
        // No opaque block above. Trees keep the light of the sky away, but they are no roof.
        bool isUnderSky(glm::ivec3 position, bool ignoresLeaves) const;

        // IWorldAccessor
        Block getBlockAt(const glm::ivec3& position) const override;
        // For looking at many blocks of one column: finds the column only once. Null if it is not generated.
        const ColumnBlocks* findColumn(glm::ivec2 columnPosition) const;
        void updateBlock(glm::ivec3 position, Block block) override;

    private:

        struct LoadedColumn {
            ColumnBlocks blocks;
            ColumnClimate climate;
            bool isGenerated = false;
            // Number of the newest job for this column. A result with another number is out of date,
            // because the column was edited or unloaded in the meantime. 0 means no job is running.
            uint64_t jobId = 0;
            ENetPacket* packet = nullptr; // compressed and ready to send, null after an edit
            std::vector<PlayerId> subscribers;
            std::vector<PlayerId> waiting; // subscribers that have not got the column yet
        };
        struct FinishedColumn {
            glm::ivec2 position;
            uint64_t jobId;
            ColumnBlocks blocks;
            ColumnClimate climate;
            ENetPacket* packet;
        };

        void startJob(glm::ivec2 position, LoadedColumn& column);
        ColumnBlocks copyColumn(glm::ivec2 position) const;
        static ENetPacket* createPacket(glm::ivec2 position, const ColumnBlocks& blocks, const ColumnClimate& climate);
        static void releasePacket(ENetPacket*& packet);

        WorldSave& save;
        const DimensionId dimension;
        std::unique_ptr<const TerrainGenerator> terrain;   // only in the normal world
        std::unique_ptr<const ColumnGenerator> quietPlace; // only in the others
        const ColumnGenerator& generator;
        std::optional<glm::ivec2> spawnPlace; // x and z of a block
        ankerl::unordered_dense::map<glm::ivec2, LoadedColumn, IVec2Hash> columns;
        std::vector<glm::ivec2> readyToSend; // columns with a packet and players waiting for it
        bool hasUnloaded = false;
        uint64_t nextJobId = 1;

        // Far tiles are kept for a while, because players walk back and forth and in groups.
        struct FarTileEntry {
            ENetPacket* packet = nullptr; // null while a worker makes it
            std::vector<PlayerId> waiting;
            uint64_t lastUsed = 0;
        };
        static constexpr size_t MOST_FAR_TILES = 6000; // about 24 MB
        ankerl::unordered_dense::map<FarTerrain::Id, FarTileEntry, FarTerrain::IdHash> farTiles;
        std::vector<FarTerrain::Id> readyFarTiles;
        uint64_t farTileCounter = 0;

        std::mutex finishedMutex; // protects finished and finishedFarTiles
        std::vector<FinishedColumn> finished;
        std::vector<std::pair<FarTerrain::Id, ENetPacket*>> finishedFarTiles;

        WorkerPool workers; // last member: stops before anything it uses is destroyed
};
