#pragma once
#include <ColumnBlocks.hpp>
#include <Dimension.hpp>
#include <EntityState.hpp>
#include <Inventory.hpp>
#include <WorkerPool.hpp>
#include <ankerl/unordered_dense.h>
#include <array>
#include <filesystem>
#include <glm/glm.hpp>
#include <hash.hpp>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

// What a player gets back after logging in again.
struct PlayerRecord {
    glm::vec3 position{0.0f};
    float yaw = 0.0f, pitch = 0.0f;
    float health = 20.0f;
    GameMode mode = GameMode::SURVIVAL;
    DimensionId dimension = 0;
    uint8_t selectedSlot = 0;
    uint8_t unused = 0; // records are written byte for byte
    glm::vec3 wayBack{0.0f}; // where in the normal world the player left it. All zero means nowhere.
    Inventory inventory;
};
static_assert(sizeof(PlayerRecord) == 40 + 4 * Inventory::SLOTS);

// Where somebody has slept last. They wake up there again after dying.
struct BedRecord {
    glm::ivec3 position{0};
    glm::vec3 feet{0.0f}; // where they stood when they lay down. See World::findWakeUpPlace
};

// Something lying on the ground.
struct ItemRecord {
    glm::vec3 position{0.0f};
    DimensionId dimension = 0;
    uint8_t unused = 0;
    Item item = Item::NONE;
    uint8_t count = 0;
    uint8_t unused2 = 0;
    int32_t age = 0;
};

// Everything that cannot be made again from the seed: edited sections and players.
//
// All edits stay in memory, which is cheap because only edited sections count. Files are grouped into
// regions of 32x32 columns and rewritten when something in them changed. A file is first written under
// another name and then renamed, so a power cut leaves either the old file or the new one.
//
// Sections never change once they are made. The thread that writes the files therefore only needs
// pointers to them, and the main thread can carry on editing meanwhile.
class WorldSave {
    public:

        using EditedSections = std::map<int, SectionPtr>; // by height

        // Without a folder nothing is written, and the edits last as long as the server runs.
        // An existing world keeps its own seed.
        WorldSave(std::filesystem::path folder, int seed);
        ~WorldSave();

        int getSeed() const { return seed; }
        uint64_t worldTime = 3600; // in ticks, saved with the world. A new one begins in the early morning.

        void storeSection(DimensionId dimension, glm::ivec2 column, int height, SectionPtr section);
        // Empty when the column looks the way the generator made it.
        EditedSections getEdits(DimensionId dimension, glm::ivec2 column) const;

        void storePlayer(const std::string& name, const PlayerRecord& record);
        std::optional<PlayerRecord> findPlayer(const std::string& name) const;

        // Beds are only in the normal world. A bed that is broken is forgotten by all who slept in it, also by those who
        // are not here at the moment.
        void storeBed(const std::string& name, const BedRecord& bed);
        std::optional<BedRecord> findBed(const std::string& name) const;
        void forgetBedsAt(glm::ivec3 position);

        // Things on the ground belong to no player and no section, so they are saved as a list.
        void storeItems(std::vector<ItemRecord> records);
        const std::vector<ItemRecord>& getItems() const { return items; }

        // Writes what has changed since the last call, in the background.
        void saveChanges();
        void waitUntilWritten();

    private:

        static constexpr int REGION_SIZE = 32;
        struct Region {
            ankerl::unordered_dense::map<glm::ivec2, EditedSections, IVec2Hash> columns;
            bool hasChanged = false;
        };
        static glm::ivec2 regionOf(glm::ivec2 column) { return {column.x >> 5, column.y >> 5}; }
        using Regions = ankerl::unordered_dense::map<glm::ivec2, Region, IVec2Hash>;
        std::filesystem::path folderOf(DimensionId dimension) const;
        void loadRegion(Regions& regions, const std::filesystem::path& file);
        void loadPlayers();
        void lockFolder();
        std::vector<uint8_t> packSettings() const;
        static bool writeFile(const std::filesystem::path& file, const std::vector<uint8_t>& bytes);
        static std::vector<uint8_t> packRegion(const Region& region);

        std::filesystem::path folder;
        int seed;
        std::array<Regions, Dimension::COUNT> regions;
        std::map<std::string, PlayerRecord> players;
        std::vector<ItemRecord> items;
        std::map<std::string, BedRecord> beds;
        void loadBeds();
        bool havePlayersChanged = false;
        int lockFile = -1;
        void* lockHandle = nullptr; // the same on Windows

        std::mutex failedMutex; // protects the two below, which the writer thread fills
        std::vector<std::pair<DimensionId, glm::ivec2>> failedRegions;
        bool havePlayersFailed = false;

        WorkerPool writer{1}; // one thread, so files are written in the order they changed
};
