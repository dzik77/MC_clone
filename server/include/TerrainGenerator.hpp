#pragma once
#include <Biome.hpp>
#include <Chunk.hpp>
#include <IWorldAccesor.hpp>
#include <ColumnGenerator.hpp>
#include <FarTerrain.hpp>
#include <FastNoise/FastNoise.h>
#include <TerrainSpline.hpp>
#include <Village.hpp>
#include <WorldConfig.hpp>
#include <glm/glm.hpp>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

// Creates the blocks of a column from the seed and its position, and nothing else. It keeps no state
// between calls, so any number of threads can use one generator at the same time.
//
// The steps, each in its own function:
//   1. sampleLand   flat noise decides height, climate and biome of every place
//   2. findSurface  mountains get cliffs and overhangs from noise in three dimensions
//   3. fillGround   stone, soil and water, depending on the biome
//   4. carveCaves   caverns, tunnels and cracks, with lakes and lava at the bottom
//   5. addOres, addTrees, addVillage, addPlants
//   6. addStrangeThings, ruins among them
//
// A column cannot look at its neighbours, because they may not exist yet. Where something reaches over
// the border (a tree, a slope), steps 1 and 2 are done for a margin around the column as well, and both
// columns come to the same result on their own.
class TerrainGenerator : public ColumnGenerator {
    public:

        // What changes when a sapling becomes a tree, drawn in the same way as the trees of the world. Empty if there is
        // no room for it. The world has to be generated for eight blocks around.
        static std::vector<std::pair<glm::ivec3, Block>> growTree(Block sapling, glm::ivec3 place, uint32_t seed, const IWorldAccessor& world);

        explicit TerrainGenerator(int seed);

        std::shared_ptr<ChunkColumn> generate(glm::ivec2 chunkColumnPosition) const override;

        // The same land in coarse cells, for the view into the distance. Without caves and plants.
        std::shared_ptr<FarTerrain::Tile> generateFar(FarTerrain::Id id) const;

        // What flat noise says about one place
        struct LandPoint {
            float height = 0.0f;      // of the topmost block, before roughness
            float roughness = 0.0f;   // how far noise in three dimensions may push the surface up and down
            float mountain = 0.0f;    // 0 to 1
            float temperature = 0.0f; // both from -1 to 1
            float humidity = 0.0f;
            float entrance = 0.0f;    // caves reach the surface where this is above ENTRANCE
            Biome biome = Biome::PLAINS;
        };
        // A square of count x count places, step blocks apart, row by row along x.
        std::vector<LandPoint> sampleLand(int originX, int originZ, int count, int step) const;

        // The village that may reach into this column. The world is divided into regions with at most one each.
        std::optional<Village> findVillage(glm::ivec2 column) const;

    private:

        // Extra blocks on each side of a column that are worked out as well. A tree may reach 6 blocks
        // from its trunk, and a slope is measured one block further.
        static constexpr int MARGIN = 8;
        static constexpr int PADDED = WorldConfig::CHUNK_SIZE + 2 * MARGIN;
        static constexpr int TREE_CELL = 5; // at most one tree in each square of this size
        static constexpr float ENTRANCE = 0.45f;

        struct ColumnWork; // everything known about the column being made
        // The top block of a place, the soil below it and how deep the soil is
        struct Ground { Block top, soil; int depth; };
        static Ground chooseGround(const LandPoint& land, int surface, int steepness, float noise, uint32_t& random);
        static float treeDensity(Biome biome, int ground);
        static Block chooseTree(Biome biome, float kind); // the kind of log
        void findSurface(ColumnWork& work) const;
        void fillGround(ColumnWork& work) const;
        void carveCaves(ColumnWork& work) const;
        void addOres(ColumnWork& work) const;
        void addTrees(ColumnWork& work) const;
        void addPlants(ColumnWork& work) const;
        void addVillage(ColumnWork& work) const;
        void addStrangeThings(ColumnWork& work) const;
        void addRuin(ColumnWork& work, int lowest, int highest, uint32_t seed) const;

        Biome chooseBiome(const LandPoint& land, float continent, float river, uint32_t random) const;

        const int seed;

        using Noise = FastNoise::SmartNode<FastNoise::Generator>;
        static Noise createNoise(float scale, int octaves, float gain = 0.5f, bool isRidged = false);
        // Fills a square with one kind of noise. Each kind has its own number, which changes the seed.
        void sample(const Noise& noise, int kind, std::vector<float>& out, int originX, int originZ, int count, int step) const;

        Noise continent, erosion, ridges, hills, river, lake, temperature, humidity, entrance; // flat
        Noise overhang, cavern, tunnel, crack, patches;

        TerrainSpline continentSpline; // from ocean floor to inland
        TerrainSpline ridgeSpline;     // from valley to summit

        uint32_t squirrel3(uint32_t n, uint32_t seed) const {
            constexpr uint32_t BIT_NOISE1 = 0x68E31DA4;
            constexpr uint32_t BIT_NOISE2 = 0xB5297A4D;
            constexpr uint32_t BIT_NOISE3 = 0x1B56C4E9;
            n *= BIT_NOISE1;
            n += seed;
            n ^= (n >> 8);
            n += BIT_NOISE2;
            n ^= (n << 8);
            n *= BIT_NOISE3;
            n ^= (n >> 8);
            return n;
        }
        uint32_t hashCell(int cellX, int cellZ, uint32_t kind = 0) const {
            constexpr uint32_t PRIME = 198491317u;
            return squirrel3(static_cast<uint32_t>(cellX) + PRIME * static_cast<uint32_t>(cellZ), static_cast<uint32_t>(seed) + kind * 7919u);
        }
};
