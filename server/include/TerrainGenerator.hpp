#pragma once
#include <Chunk.hpp>
#include <FastNoise/FastNoise.h>
#include <TerrainSpline.hpp>
#include <WorldConfig.hpp>
#include <glm/glm.hpp>
#include <memory>

// Creates the blocks of a column from the seed and its position, and nothing else. It keeps no state
// between calls, so any number of threads can use one generator at the same time.
class TerrainGenerator {
    public:

        explicit TerrainGenerator(int seed);

        std::shared_ptr<ChunkColumn> generate(glm::ivec2 chunkColumnPosition) const;

    private:

        const int seed;

        // Noise generator for terrain generation
        FastNoise::SmartNode<FastNoise::Simplex> continentalness, erosion, peaksAndValleys, vegetation;
        FastNoise::SmartNode<FastNoise::FractalFBm> erosionFractal;
        FastNoise::SmartNode<FastNoise::FractalFBm> peaksAndValleysFractal;

        // Terrain spline for height evaluation
        TerrainSpline continentalnessSpline;
        TerrainSpline erosionSpline;
        TerrainSpline peaksAndValleysSpline;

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
        uint32_t hashCell(int cellX, int cellZ) const {
            constexpr uint32_t PRIME = 198491317u;
            return squirrel3(static_cast<uint32_t>(cellX) + PRIME * static_cast<uint32_t>(cellZ), static_cast<uint32_t>(seed));
        }

        // Margin of extra noise sampled past each column's edge, for a future decoration pass to read without needing neighboring columns generated
        static constexpr int borderMargin = 8;
        static constexpr int treeMargin = 5;

        Block getBlockFromHeight(int y, int height) const {
            if (y <= height-3){
                return Block::STONE;
            } else if (y <= height-1 || (y == height && height < waterLevel)){
                return Block::DIRT;
            } else if (y == height){
                return Block::GRASS;
            } else if (y > height && y <= waterLevel){
                return Block::WATER;
            } else {
                return Block::AIR;
            }
        }
        const int waterLevel = 62; // Water level in the world
};
