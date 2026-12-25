#include <TerrainGenerator.hpp>
#include <algorithm>
#include <vector>

TerrainGenerator::TerrainGenerator(int seed) : seed(seed) {

    // Initialize noise generators for terrain generation 
    continentalness = FastNoise::New<FastNoise::Simplex>();
    continentalness->SetScale(1000.f);
    
    erosion = FastNoise::New<FastNoise::Simplex>();
    erosion->SetScale(250.f);
    erosionFractal = FastNoise::New<FastNoise::FractalFBm>();
    erosionFractal->SetSource(erosion);
    erosionFractal->SetOctaveCount(5);
    erosionFractal->SetLacunarity(2.2f);
    erosionFractal->SetGain(0.3f);

    peaksAndValleys = FastNoise::New<FastNoise::Simplex>();
    peaksAndValleys->SetScale(500.f);
    peaksAndValleysFractal = FastNoise::New<FastNoise::FractalFBm>();
    peaksAndValleysFractal->SetSource(peaksAndValleys);
    peaksAndValleysFractal->SetOctaveCount(3);

    vegetation = FastNoise::New<FastNoise::Simplex>();
    vegetation->SetScale(1000.f);

    // ---------------------------------------------------------
    // 1. Continentalness (Base Heights)
    // ---------------------------------------------------------
    // Oceans floor at Y=20, highest inland plateaus base at Y=90.
    continentalnessSpline.addPoint({-1.0f, 30.0f});  // Deep Ocean Floor
    continentalnessSpline.addPoint({-0.5f, 62.0f});   // Coastline / Sea level (usually 62/63 in MC)
    continentalnessSpline.addPoint({0.8f, 85.0f});   // Inland Plateau
    continentalnessSpline.addPoint({1.0f, 90.0f});   // High Mainland

    // ---------------------------------------------------------
    // 2. Erosion (The Multiplier)
    // ---------------------------------------------------------
    // Remember: This does NOT output block height! It outputs a scalar (multiplier)
    // that determines how heavily the Peaks and Valleys are allowed to affect the terrain.
    erosionSpline.addPoint({-1.0f, 1.6f});   // Low erosion: Allow massive PV scaling (Mountains)
    erosionSpline.addPoint({0.0f, 0.5f});    // Mid erosion: Standard rolling hills
    erosionSpline.addPoint({1.0f, 0.0f});    // High erosion: Completely nullify PV (Plains/Swamps)

    // ---------------------------------------------------------
    // 3. Peaks and Valleys (The Amplitude)
    // ---------------------------------------------------------
    // The maximum localized block variation allowed to be added/subtracted 
    // from the Continentalness base height.
    peaksAndValleysSpline.addPoint({-1.0f, -12.0f}); // Low PV: Deep river trenches (max -12 * 1.6 = -19 blocks)
    peaksAndValleysSpline.addPoint({0.0f, 0.0f});    // Mid PV: No localized effect
    peaksAndValleysSpline.addPoint({0.6f, 40.0f});   // High-ish PV: Foothills
    peaksAndValleysSpline.addPoint({1.0f, 100.0f});  // Extreme PV: Sharp spires (max 100 * 1.6 = +160 blocks)

}

std::shared_ptr<ChunkColumn> TerrainGenerator::generate(glm::ivec2 chunkColumnPosition) const {

    // Noise is sampled over a (CHUNK_SIZE + 2*borderMargin) square centered on the column so a
    // later decoration pass can read past the column's edge without needing neighboring columns.
    constexpr int paddedSize = WorldConfig::CHUNK_SIZE + 2 * borderMargin;
    int noiseOriginX = chunkColumnPosition.x * WorldConfig::CHUNK_SIZE - borderMargin;
    int noiseOriginZ = chunkColumnPosition.y * WorldConfig::CHUNK_SIZE - borderMargin;

    // Generate noise values for the chunk column (SIMD optimized)
    std::vector<float> continentalnessBuffer(paddedSize * paddedSize), erosionBuffer(paddedSize * paddedSize), peaksAndValleysBuffer(paddedSize * paddedSize), vegetationBuffer(paddedSize * paddedSize);
    continentalness->GenUniformGrid2D(continentalnessBuffer.data(), noiseOriginX, noiseOriginZ, paddedSize, paddedSize, 1.f, 1.f, seed);
    erosionFractal->GenUniformGrid2D(erosionBuffer.data(), noiseOriginX, noiseOriginZ, paddedSize, paddedSize, 1.f, 1.f, seed);
    peaksAndValleysFractal->GenUniformGrid2D(peaksAndValleysBuffer.data(), noiseOriginX, noiseOriginZ, paddedSize, paddedSize, 1.f, 1.f, seed);
    vegetation->GenUniformGrid2D(vegetationBuffer.data(), noiseOriginX, noiseOriginZ, paddedSize, paddedSize, 1.f, 1.f, seed);

    auto result = std::make_shared<ChunkColumn>();
    result->position = chunkColumnPosition;
    // Work on plain arrays and pack them at the end: changing packed sections block by block is slow.
    std::vector<Section::Blocks> sections(WorldConfig::CHUNK_COLUMN_HEIGHT);
    for (auto& section : sections) section.fill(Block::AIR);
    auto blockAt = [&sections](int x, int y, int z) -> Block& {
        return sections[y / Section::SIZE][Section::index(x, y % Section::SIZE, z)];
    };

    // Combine the noise values to determine the final height of each column in the chunk
    for (int x = 0; x < WorldConfig::CHUNK_SIZE; x++){
        for (int z = 0; z < WorldConfig::CHUNK_SIZE; z++){
            int bufferIndex = (z + borderMargin) * paddedSize + (x + borderMargin);
            float continentalnessValue = continentalnessSpline.evaluateHeight(continentalnessBuffer[bufferIndex]);
            float erosionValue = erosionSpline.evaluateHeight(erosionBuffer[bufferIndex]);
            float peaksAndValleysValue = peaksAndValleysSpline.evaluateHeight(peaksAndValleysBuffer[bufferIndex]);
            int height = continentalnessValue + (erosionValue * peaksAndValleysValue);
            height = std::clamp(height, 1, WorldConfig::MAX_HEIGHT - 1);
            int fillHeight = std::max(height, waterLevel);
            for (int y = 0; y <= fillHeight; y++){
                blockAt(x, y, z) = getBlockFromHeight(y, height);
            }
        }
    }

    // Trees. The world is divided into cells of treeMargin blocks with at most one tree each, placed by
    // a hash of the cell. A neighbouring column finds the same tree and draws its own half of it.

    auto setBlockIfAir = [&](int x, int y, int z, Block block) {
        if (x < borderMargin || x >= paddedSize - borderMargin || z < borderMargin || z >= paddedSize - borderMargin || y < 0 || y >= WorldConfig::CHUNK_COLUMN_HEIGHT* WorldConfig::CHUNK_SIZE) return;
        if (blockAt(x - borderMargin, y, z - borderMargin) == Block::AIR) {
            blockAt(x - borderMargin, y, z - borderMargin) = block;
        }
    };

    int startx = chunkColumnPosition.x * WorldConfig::CHUNK_SIZE - borderMargin;
    int endx = (chunkColumnPosition.x+1) * WorldConfig::CHUNK_SIZE + borderMargin;
    int startz = chunkColumnPosition.y * WorldConfig::CHUNK_SIZE - borderMargin;
    int endz = (chunkColumnPosition.y+1) * WorldConfig::CHUNK_SIZE + borderMargin;
    auto floorToMultiple = [](int v, int m) { return v - (((v % m) + m) % m); };
    for (int x = floorToMultiple(startx, treeMargin); x < endx; x+= treeMargin){
        for (int z = floorToMultiple(startz, treeMargin); z < endz; z+= treeMargin){

            uint32_t hash = hashCell(x, z);
            int hashX = hash & (0xFFFF);
            int hashZ = (hash >> 16) & (0xFFFF);
            int worldX = hashX % treeMargin + x;
            int worldZ = hashZ % treeMargin + z;
            if (worldX < startx || worldX >= endx || worldZ < startz || worldZ >= endz) continue;

            int bufferIndex = ((worldZ - startz) * paddedSize) + (worldX - startx);
            float vegetationValue = vegetationBuffer[bufferIndex];

            float continentalnessValue = continentalnessSpline.evaluateHeight(continentalnessBuffer[bufferIndex]);
            float erosionValue = erosionSpline.evaluateHeight(erosionBuffer[bufferIndex]);
            float peaksAndValleysValue = peaksAndValleysSpline.evaluateHeight(peaksAndValleysBuffer[bufferIndex]);

            int height = continentalnessValue + (erosionValue * peaksAndValleysValue);
            height = std::clamp(height, 1, WorldConfig::MAX_HEIGHT - 1);

            if (vegetationValue > 0.5f && height > waterLevel){

                int localTreeX = worldX - startx;
                int localTreeZ = worldZ - startz;

                for (int y = height + 1; y <= height + 5; y++){
                    setBlockIfAir(localTreeX, y, localTreeZ, Block::OAK_LOG);
                }
                for (int y = height + 3; y <= height + 4; y++){
                    for (int dx = -2; dx <= 2; dx++){
                        for (int dz = -2; dz <= 2; dz++){
                            if (dx*dx+dz*dz <= 4){
                                setBlockIfAir(localTreeX + dx, y, localTreeZ + dz, Block::OAK_LEAVES);
                            }
                        }
                    }
                }
                for (int dx = -1; dx <= 1; dx++){
                    for (int dz = -1; dz <= 1; dz++){
                        if (dx*dx+dz*dz <= 1){
                            setBlockIfAir(localTreeX + dx, height + 5, localTreeZ + dz, Block::OAK_LEAVES);
                        }
                    }
                }
                setBlockIfAir(localTreeX, height + 6, localTreeZ, Block::OAK_LEAVES);
               

            }
        }
    }

    for (size_t i = 0; i < sections.size(); i++) result->blocks.sections[i] = Section::fromBlocks(sections[i]);
    return result;

}
