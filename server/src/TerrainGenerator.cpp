#include <TerrainGenerator.hpp>
#include <ChunkMath.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

namespace {

    constexpr int SIZE = WorldConfig::CHUNK_SIZE;
    constexpr int SEA = WorldConfig::SEA_LEVEL;
    constexpr int HEIGHT = WorldConfig::MAX_HEIGHT;

    // 0 below from, 1 above to, a soft curve in between. Also works with from > to.
    float smooth(float from, float to, float value) {
        const float t = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }
    float mix(float a, float b, float t) { return a + (b - a) * t; }

    // Small series of random numbers from one hash
    struct Random {
        uint32_t state;
        uint32_t next() {
            state = state * 1664525u + 1013904223u;
            return state >> 8;
        }
        int below(int limit) { return static_cast<int>(next() % static_cast<uint32_t>(limit)); }
        float fraction() { return static_cast<float>(next() & 0xFFFF) / 65536.0f; }
    };

    constexpr float COLD = -0.38f; // below this temperature snow lies and water freezes

    constexpr Block leavesOf(Block log) { return static_cast<Block>(static_cast<int>(log) - static_cast<int>(Block::OAK_LOG) + static_cast<int>(Block::OAK_LEAVES)); }
    constexpr bool isLog(Block block) { return block >= Block::OAK_LOG && block <= Block::ACACIA_LOG; }

}

// ---------------------------------------------------------------------------------------------
// Noise
// ---------------------------------------------------------------------------------------------

TerrainGenerator::Noise TerrainGenerator::createNoise(float scale, int octaves, float gain, bool isRidged) {
    auto source = FastNoise::New<FastNoise::Simplex>();
    source->SetScale(scale);
    if (octaves == 1) return source;
    auto setUp = [&](auto fractal) -> Noise {
        fractal->SetSource(source);
        fractal->SetOctaveCount(octaves);
        fractal->SetGain(gain);
        return fractal;
    };
    if (isRidged) return setUp(FastNoise::New<FastNoise::FractalRidged>());
    return setUp(FastNoise::New<FastNoise::FractalFBm>());
}

TerrainGenerator::TerrainGenerator(int seed) : seed(seed) {

    // The scale is roughly the distance in blocks from one hill of the noise to the next.
    continent = createNoise(1900.0f, 5, 0.45f);
    erosion = createNoise(1700.0f, 4, 0.42f);
    ridges = createNoise(1050.0f, 6, 0.46f, true);
    hills = createNoise(210.0f, 3, 0.38f);
    river = createNoise(1300.0f, 3, 0.35f);
    lake = createNoise(420.0f, 2);
    temperature = createNoise(2100.0f, 3, 0.35f);
    humidity = createNoise(1500.0f, 3, 0.4f);
    entrance = createNoise(150.0f, 1);

    overhang = createNoise(95.0f, 3, 0.45f);
    cavern = createNoise(120.0f, 3, 0.4f);
    tunnel = createNoise(105.0f, 1);
    crack = createNoise(260.0f, 2, 0.3f);
    patches = createNoise(26.0f, 2);

    // Height without hills and mountains. The steep part around -0.5 is the edge of the shallow sea.
    continentSpline.addPoint({-1.0f, 36.0f});
    continentSpline.addPoint({-0.66f, 58.0f});
    continentSpline.addPoint({-0.47f, 104.0f});
    continentSpline.addPoint({-0.31f, 121.0f});
    continentSpline.addPoint({-0.25f, 129.0f});  // coast
    continentSpline.addPoint({-0.17f, 133.0f});
    continentSpline.addPoint({0.3f, 146.0f});
    continentSpline.addPoint({1.0f, 172.0f});

    // What a mountain adds, from its foot to its summit
    ridgeSpline.addPoint({-1.0f, 0.0f});
    ridgeSpline.addPoint({-0.3f, 45.0f});
    ridgeSpline.addPoint({0.15f, 130.0f});
    ridgeSpline.addPoint({0.55f, 250.0f});
    ridgeSpline.addPoint({1.0f, 430.0f});

}

void TerrainGenerator::sample(const Noise& noise, int kind, std::vector<float>& out, int originX, int originZ, int count, int step) const {
    out.resize(count * count);
    noise->GenUniformGrid2D(out.data(), static_cast<float>(originX), static_cast<float>(originZ), count, count,
                            static_cast<float>(step), static_cast<float>(step), seed + kind * 1013);
}

// ---------------------------------------------------------------------------------------------
// 1. Height, climate and biome from flat noise
// ---------------------------------------------------------------------------------------------

std::vector<TerrainGenerator::LandPoint> TerrainGenerator::sampleLand(int originX, int originZ, int count, int step) const {

    std::vector<float> continents, erosions, ridge, hill, rivers, lakes, temperatures, humidities, entrances;
    const auto fill = [&](const Noise& noise, int kind, std::vector<float>& out) { sample(noise, kind, out, originX, originZ, count, step); };
    fill(continent, 1, continents);
    fill(erosion, 2, erosions);
    fill(ridges, 3, ridge);
    fill(hills, 4, hill);
    fill(river, 5, rivers);
    fill(lake, 6, lakes);
    fill(temperature, 7, temperatures);
    fill(humidity, 8, humidities);
    fill(entrance, 9, entrances);

    std::vector<LandPoint> result(count * count);
    for (int i = 0; i < count * count; i++) {

        LandPoint& land = result[i];
        // Noise rarely comes near its limits. Stretching it makes hot, cold, wet and dry places common enough.
        land.temperature = std::clamp(temperatures[i] * 1.2f, -1.0f, 1.0f);
        land.humidity = std::clamp(humidities[i] * 1.35f, -1.0f, 1.0f);
        land.entrance = entrances[i];
        const float inland = smooth(-0.25f, -0.03f, continents[i]);
        const float riverDistance = std::abs(rivers[i]);

        float height = continentSpline.evaluateHeight(continents[i]);

        // Mountains stand where erosion is low, and make room for rivers.
        land.mountain = smooth(0.06f, -0.55f, erosions[i]) * inland * smooth(0.02f, 0.2f, riverDistance);
        height += land.mountain * ridgeSpline.evaluateHeight(ridge[i]);

        // Hills, lower on plains and in deserts
        const float hilliness = mix(3.0f, 15.0f, smooth(0.35f, -0.25f, erosions[i])) * mix(0.4f, 1.0f, inland);
        height += hill[i] * hilliness;

        // Swamps are flat and lie so low that every dip is a pool.
        const float swamp = smooth(0.24f, 0.4f, land.humidity) * smooth(0.1f, 0.25f, land.temperature) * (1.0f - land.mountain) * inland;
        height = mix(height, SEA + 0.6f + hill[i] * 3.0f, swamp * smooth(172.0f, 150.0f, height));

        // Lakes and rivers cut down below the level of the sea. Because all their water has the height of the
        // sea, a river needs no way downhill: wherever it meets the coast, it flows into the sea.
        const float inLake = smooth(0.56f, 0.7f, lakes[i]) * smooth(168.0f, 150.0f, height) * inland;
        height = mix(height, std::min(height, SEA - 9.0f + hill[i] * 4.0f), inLake);
        const float valley = smooth(0.1f + 0.06f * land.mountain, 0.014f, riverDistance);
        height = mix(height, std::min(height, SEA - 6.0f + hill[i] * 2.0f), valley);

        // Overhangs only high up, so that water always lies on smooth ground.
        const float roughness = 52.0f * smooth(0.12f, 0.6f, land.mountain) * smooth(SEA + 20.0f, SEA + 80.0f, height);
        land.roughness = roughness < 1.0f ? 0.0f : roughness;
        land.height = std::clamp(height, 4.0f, HEIGHT - 70.0f);

        const int x = originX + i % count * step, z = originZ + i / count * step;
        land.biome = chooseBiome(land, continents[i], riverDistance, hashCell(x, z, 1));

    }
    return result;

}

Biome TerrainGenerator::chooseBiome(const LandPoint& land, float continent, float river, uint32_t random) const {

    // A little chance in the climate dissolves the border between two biomes into single blocks.
    const float temperature = land.temperature + ((random & 0xFF) / 255.0f - 0.5f) * 0.03f;
    const float humidity = land.humidity + ((random >> 8 & 0xFF) / 255.0f - 0.5f) * 0.03f;
    const bool isSwamp = temperature > 0.17f && humidity > 0.32f && land.mountain < 0.3f;

    if (land.height < SEA) {
        if (continent < -0.22f) return Biome::OCEAN;
        return isSwamp && river > 0.05f ? Biome::SWAMP : Biome::RIVER;
    }
    if (continent < -0.17f && land.height < SEA + 4) return Biome::BEACH;
    if (land.mountain > 0.15f && land.height > SEA + 52) return Biome::MOUNTAINS;
    if (isSwamp && land.height < SEA + 14) return Biome::SWAMP;

    if (temperature < -0.38f) return humidity > 0.05f ? Biome::TAIGA : Biome::SNOWY_PLAINS;
    if (temperature < -0.14f) return humidity > -0.1f ? Biome::TAIGA : humidity > -0.38f ? Biome::BIRCH_FOREST : Biome::PLAINS;
    if (temperature < 0.24f) {
        if (humidity < -0.16f) return Biome::PLAINS;
        if (humidity < 0.14f) return Biome::FOREST;
        return humidity < 0.34f ? Biome::BIRCH_FOREST : Biome::DARK_FOREST;
    }
    if (temperature < 0.42f) return humidity < -0.12f ? Biome::SAVANNA : humidity < 0.1f ? Biome::PLAINS : Biome::FOREST;
    if (humidity < 0.05f) return Biome::DESERT;
    return humidity < 0.25f ? Biome::SAVANNA : Biome::FOREST;

}

// ---------------------------------------------------------------------------------------------
// The column being made
// ---------------------------------------------------------------------------------------------

// Everything with "padded" positions also covers the margin: 0 is MARGIN blocks before the column.
struct TerrainGenerator::ColumnWork {

    glm::ivec2 column;
    int originX, originZ; // world position of the padded corner
    std::vector<LandPoint> land;
    std::optional<Village> village;
    std::array<int, PADDED * PADDED> surface; // height of the topmost solid block
    // Work on plain arrays and pack them at the end: changing packed sections block by block is slow.
    std::vector<Section::Blocks> sections;

    // Overhang noise on a grid of 4 blocks
    static constexpr int GRID = 4, GRID_COUNT = PADDED / GRID + 1;
    std::vector<float> overhangs;
    int overhangBottom = 0, overhangLevels = 0;

    static int at(int x, int z) { return z * PADDED + x; }
    const LandPoint& landAt(int x, int z) const { return land[at(x, z)]; }
    int surfaceAt(int x, int z) const { return surface[at(x, z)]; }

    // Position inside the column, not padded
    Block& block(int x, int y, int z) { return sections[y / Section::SIZE][Section::index(x, y % Section::SIZE, z)]; }

    // Padded position. Places outside the column or the world are left out, the neighbour does them.
    Block* find(int x, int y, int z) {
        x -= MARGIN;
        z -= MARGIN;
        if (x < 0 || x >= SIZE || z < 0 || z >= SIZE || y < 0 || y >= HEIGHT) return nullptr;
        return &block(x, y, z);
    }

    // How far the ground drops or rises next to a place
    int steepness(int x, int z) const {
        const int here = surfaceAt(x, z);
        return std::max({std::abs(surfaceAt(x - 1, z) - here), std::abs(surfaceAt(x + 1, z) - here),
                         std::abs(surfaceAt(x, z - 1) - here), std::abs(surfaceAt(x, z + 1) - here)});
    }

    // Overhang noise at a padded place for all levels of the grid, mixed from the four nearest grid lines
    void overhangLine(int x, int z, std::vector<float>& line) const {
        const int cellX = x / GRID, cellZ = z / GRID;
        const float fx = (x % GRID) / static_cast<float>(GRID), fz = (z % GRID) / static_cast<float>(GRID);
        for (int level = 0; level < overhangLevels; level++) {
            const float* row = &overhangs[(cellZ * overhangLevels + level) * GRID_COUNT + cellX];
            const float* next = row + overhangLevels * GRID_COUNT;
            const float noise = std::clamp(mix(mix(row[0], row[1], fx), mix(next[0], next[1], fx), fz), -1.0f, 1.0f);
            line[level] = noise > 0.0f ? noise * 0.65f : noise; // less upwards, or too many rocks would float in the air
        }
    }
    bool isSolidAt(const LandPoint& point, const std::vector<float>& line, int y) const {
        const int offset = y - overhangBottom;
        const float t = (offset % GRID) / static_cast<float>(GRID);
        const float noise = mix(line[offset / GRID], line[offset / GRID + 1], t);
        return point.height + point.roughness * noise >= static_cast<float>(y);
    }
};

std::shared_ptr<ChunkColumn> TerrainGenerator::generate(glm::ivec2 chunkColumnPosition) const {

    ColumnWork work;
    work.column = chunkColumnPosition;
    work.originX = chunkColumnPosition.x * SIZE - MARGIN;
    work.originZ = chunkColumnPosition.y * SIZE - MARGIN;
    work.land = sampleLand(work.originX, work.originZ, PADDED, 1);
    work.sections.resize(WorldConfig::CHUNK_COLUMN_HEIGHT);
    for (auto& section : work.sections) section.fill(Block::AIR);

    work.village = findVillage(chunkColumnPosition);

    findSurface(work);
    fillGround(work);
    carveCaves(work);
    addOres(work);
    addTrees(work);
    addVillage(work); // before the plants, so that none grow on the paths
    addPlants(work);
    addStrangeThings(work);

    auto result = std::make_shared<ChunkColumn>();
    result->position = chunkColumnPosition;
    for (size_t i = 0; i < work.sections.size(); i++) result->blocks.sections[i] = Section::fromBlocks(work.sections[i]);
    for (int i = 0; i < ColumnClimate::POINTS * ColumnClimate::POINTS; i++) {
        constexpr int SPACING = SIZE / ColumnClimate::POINTS;
        const LandPoint& land = work.landAt(MARGIN + SPACING / 2 + i % ColumnClimate::POINTS * SPACING, MARGIN + SPACING / 2 + i / ColumnClimate::POINTS * SPACING);
        result->climate.temperature[i] = static_cast<uint8_t>((land.temperature + 1.0f) * 127.5f);
        result->climate.humidity[i] = static_cast<uint8_t>((land.humidity + 1.0f) * 127.5f);
        result->climate.biome[i] = land.biome;
    }
    return result;

}

// ---------------------------------------------------------------------------------------------
// 2. and 3. Surface, stone, soil, water
// ---------------------------------------------------------------------------------------------

void TerrainGenerator::findSurface(ColumnWork& work) const {

    float lowest = HEIGHT, highest = 0.0f;
    for (const LandPoint& land : work.land) {
        if (land.roughness == 0.0f) continue;
        lowest = std::min(lowest, land.height - land.roughness);
        highest = std::max(highest, land.height + land.roughness);
    }
    if (highest > 0.0f) {
        constexpr int GRID = ColumnWork::GRID;
        work.overhangBottom = std::max(0, static_cast<int>(lowest) / GRID * GRID - GRID);
        work.overhangLevels = (static_cast<int>(highest) - work.overhangBottom) / GRID + 3;
        work.overhangs.resize(ColumnWork::GRID_COUNT * ColumnWork::GRID_COUNT * work.overhangLevels);
        overhang->GenUniformGrid3D(work.overhangs.data(), static_cast<float>(work.originX), static_cast<float>(work.overhangBottom), static_cast<float>(work.originZ),
                                   ColumnWork::GRID_COUNT, work.overhangLevels, ColumnWork::GRID_COUNT, GRID, GRID, GRID, seed + 20 * 1013);
    }

    std::vector<float> line(work.overhangLevels);
    for (int z = 0; z < PADDED; z++) for (int x = 0; x < PADDED; x++) {
        const LandPoint& land = work.landAt(x, z);
        int y = static_cast<int>(land.height);
        if (land.roughness > 0.0f) {
            work.overhangLine(x, z, line);
            y = std::min(HEIGHT - 1, static_cast<int>(land.height + land.roughness));
            while (y > 0 && !work.isSolidAt(land, line, y)) y--;
        }
        work.surface[ColumnWork::at(x, z)] = y;
    }

}

TerrainGenerator::Ground TerrainGenerator::chooseGround(const LandPoint& land, int surface, int steepness, float noise, uint32_t& state) {
    Random random{state};
    // Snow lies lower where it is cold.
    const int snowLine = 262 + static_cast<int>(land.temperature * 75.0f + noise * 14.0f);
    const bool isCold = land.temperature < COLD;

    Block top = Block::GRASS, soil = Block::DIRT;
    int depth = 3 + random.below(2);
    switch (land.biome) {
        case Biome::OCEAN:
            top = soil = surface < 95 ? Block::GRAVEL : noise > 0.6f ? Block::CLAY : noise < -0.6f ? Block::GRAVEL : Block::SAND;
            break;
        case Biome::RIVER:
            top = soil = noise > 0.35f ? Block::CLAY : noise < -0.2f ? Block::GRAVEL : surface > SEA - 5 ? Block::SAND : Block::DIRT;
            break;
        case Biome::BEACH: top = soil = Block::SAND; depth = 5; break;
        case Biome::DESERT: top = soil = Block::SAND; depth = 5 + random.below(2); break;
        case Biome::SWAMP: top = noise > 0.2f || surface < SEA ? Block::MUD : Block::GRASS; break;
        case Biome::TAIGA: top = isCold ? Block::SNOWY_GRASS : noise > 0.3f ? Block::PODZOL : Block::GRASS; break;
        case Biome::DARK_FOREST: top = noise > 0.45f ? Block::PODZOL : Block::GRASS; break;
        case Biome::SNOWY_PLAINS: top = Block::SNOWY_GRASS; break;
        default: break;
    }
    if (land.biome == Biome::MOUNTAINS || surface > SEA + 60) {
        if (surface > snowLine && steepness <= 4) { top = soil = Block::SNOW; depth = 2 + random.below(3); }
        else if (steepness >= 3 || surface > snowLine - 25 + random.below(8)) { top = soil = noise > 0.5f ? Block::GRAVEL : Block::STONE; }
    } else if (steepness >= 4 && soil == Block::DIRT) {
        top = soil = Block::STONE; // bare cliffs along canyons
    }
    state = random.state;
    return {top, soil, depth};
}

void TerrainGenerator::fillGround(ColumnWork& work) const {

    std::vector<float> patch;
    sample(patches, 21, patch, work.originX, work.originZ, PADDED, 1);
    std::vector<float> line(work.overhangLevels);

    for (int z = MARGIN; z < MARGIN + SIZE; z++) for (int x = MARGIN; x < MARGIN + SIZE; x++) {

        const LandPoint& land = work.landAt(x, z);
        const int surface = work.surfaceAt(x, z);
        const int steepness = work.steepness(x, z);
        const float noise = patch[ColumnWork::at(x, z)];
        Random random{hashCell(work.originX + x, work.originZ + z, 2)};
        const int slateHeight = 34 + static_cast<int>(noise * 9.0f) + random.below(3);
        const int bedrockHeight = 1 + random.below(3);
        const bool isCold = land.temperature < COLD;
        const auto [top, soil, depth] = chooseGround(land, surface, steepness, noise, random.state);
        const Block below = top == Block::SAND ? Block::SANDSTONE : Block::STONE;

        const bool isRough = land.roughness > 0.0f;
        if (isRough) work.overhangLine(x, z, line);
        int covered = 0; // solid blocks since the last air above
        for (int y = std::max(surface, SEA); y >= 0; y--) {
            Block& block = work.block(x - MARGIN, y, z - MARGIN);
            const bool isGround = y <= surface && (!isRough || y < work.overhangBottom || work.isSolidAt(land, line, y));
            if (!isGround) {
                covered = 0;
                if (y <= SEA) block = y == SEA && isCold ? Block::ICE : Block::WATER;
                continue;
            }
            covered++;
            if (y < bedrockHeight) block = Block::BEDROCK;
            else if (covered == 1) block = y < SEA && top == Block::GRASS ? Block::DIRT : top;
            else if (covered <= depth) block = soil;
            else if (covered <= depth + 4) block = below;
            else block = y < slateHeight ? Block::SLATE : Block::STONE;
        }

    }

}

// ---------------------------------------------------------------------------------------------
// 4. Caves
// ---------------------------------------------------------------------------------------------

void TerrainGenerator::carveCaves(ColumnWork& work) const {

    constexpr int LAVA_HEIGHT = 11;       // empty space up to here is full of lava
    constexpr int LAKE_HEIGHT = 46;       // the water level of underground lakes,
    constexpr int LAKE_FLOOR = 24;        // which have nothing but rock below this
    constexpr float LAKE = 0.42f, LAKE_SHORE = 0.36f;
    constexpr int ROOF = 7;               // rock left between caves and the surface

    // Up to which height caves are allowed. Close to water they stay below the lowest ground near by, so
    // that no sea ever drains into a cave.
    std::array<int, SIZE * SIZE> limits;
    int highest = 0;
    for (int z = 0; z < SIZE; z++) for (int x = 0; x < SIZE; x++) {
        int lowestNear = HEIGHT;
        for (int dz = -4; dz <= 4; dz += 2) for (int dx = -4; dx <= 4; dx += 2) lowestNear = std::min(lowestNear, work.surfaceAt(x + MARGIN + dx, z + MARGIN + dz));
        const bool isOpen = lowestNear > SEA + 1 && work.landAt(x + MARGIN, z + MARGIN).entrance > ENTRANCE;
        const int limit = isOpen ? work.surfaceAt(x + MARGIN, z + MARGIN) : lowestNear - ROOF;
        limits[z * SIZE + x] = limit;
        highest = std::max(highest, limit);
    }
    constexpr int LOWEST = 5;
    const int levels = highest - LOWEST + 1;
    if (levels <= 0) return;

    const int worldX = work.column.x * SIZE, worldZ = work.column.y * SIZE;
    thread_local std::vector<float> caverns, firstTunnel, secondTunnel;
    const auto fill = [&](const Noise& noise, int kind, float squash, std::vector<float>& out) {
        out.resize(SIZE * SIZE * levels);
        noise->GenUniformGrid3D(out.data(), static_cast<float>(worldX), LOWEST * squash, static_cast<float>(worldZ), SIZE, levels, SIZE, 1.0f, squash, 1.0f, seed + kind * 1013);
    };
    fill(cavern, 30, 1.7f, caverns); // caverns are wider than high
    fill(tunnel, 31, 1.4f, firstTunnel);
    fill(tunnel, 32, 1.4f, secondTunnel);
    std::vector<float> cracks, crackAreas, lakes;
    sample(crack, 33, cracks, worldX, worldZ, SIZE, 1);
    sample(crack, 34, crackAreas, worldX, worldZ, SIZE, 1);
    sample(crack, 35, lakes, worldX, worldZ, SIZE, 1);

    for (int z = 0; z < SIZE; z++) for (int x = 0; x < SIZE; x++) {
        const int flat = z * SIZE + x;
        const float lakeValue = lakes[flat];
        // Caves close up towards the wall around a lake, so that the wall does not cut them off.
        const float nearLake = smooth(LAKE_SHORE - 0.1f, LAKE_SHORE, lakeValue) * smooth(LAKE + 0.08f, LAKE, lakeValue);
        for (int y = LOWEST; y <= limits[flat]; y++) {

            const int i = (z * levels + y - LOWEST) * SIZE + x;
            // Caverns get rarer towards the surface.
            const float shore = nearLake * smooth(LAKE_HEIGHT + 14.0f, LAKE_HEIGHT, static_cast<float>(y));
            const float cavernLimit = 0.42f + 0.32f * smooth(50.0f, 135.0f, static_cast<float>(y)) + 0.6f * shore;
            bool isEmpty = caverns[i] > cavernLimit;
            // Two noises are both near zero only along lines: that makes a tunnel.
            const float tunnelWidth = 0.0058f + 0.004f * smooth(90.0f, 20.0f, static_cast<float>(y));
            isEmpty |= shore < 0.5f && firstTunnel[i] * firstTunnel[i] + secondTunnel[i] * secondTunnel[i] < tunnelWidth;
            // Cracks: long, narrow and high, widest in the middle
            const float crackProfile = smooth(22.0f, 50.0f, static_cast<float>(y)) * smooth(112.0f, 80.0f, static_cast<float>(y));
            isEmpty |= crackAreas[flat] > 0.25f && std::abs(cracks[flat]) < 0.03f * crackProfile;
            if (!isEmpty) continue;

            Block content = y <= LAVA_HEIGHT ? Block::LAVA : Block::AIR;
            if (lakeValue > LAKE_SHORE && y <= LAKE_HEIGHT) {
                // A lake is an area where every cave is full of water. A wall of rock around it and a floor
                // below keep the water in.
                if (lakeValue < LAKE || y < LAKE_FLOOR) continue;
                content = Block::WATER;
            }
            Block& block = work.block(x, y, z);
            if (block == Block::BEDROCK || isLiquid(block) || block == Block::ICE) continue;
            block = content;

        }
    }

}

// ---------------------------------------------------------------------------------------------
// 5. Ores, trees, plants
// ---------------------------------------------------------------------------------------------

void TerrainGenerator::addOres(ColumnWork& work) const {

    // A vein is most likely in the middle of its range. Each column owns its veins, and they never cross the border.
    struct Ore { Block block; float veins; int lowest, highest, size; };
    static constexpr Ore ORES[] = {
        {Block::COAL_ORE, 13.0f, 50, 190, 13},   {Block::COAL_ORE, 9.0f, 150, 420, 13},
        {Block::COPPER_ORE, 10.0f, 50, 150, 10}, {Block::IRON_ORE, 11.0f, 10, 120, 8},
        {Block::IRON_ORE, 8.0f, 170, 420, 8},    {Block::GOLD_ORE, 4.0f, 5, 62, 7},
        {Block::REDSTONE_ORE, 6.0f, 3, 38, 7},   {Block::LAPIS_ORE, 2.5f, 8, 72, 6},
        {Block::DIAMOND_ORE, 3.0f, 3, 32, 5},    {Block::EMERALD_ORE, 7.0f, 120, 460, 2},
        {Block::GRAVEL, 4.0f, 20, 130, 30},      {Block::CLAY, 1.5f, 60, 125, 22},
    };
    const bool isMountain = work.landAt(PADDED / 2, PADDED / 2).biome == Biome::MOUNTAINS;
    Random random{hashCell(work.column.x, work.column.y, 3)};
    for (const Ore& ore : ORES) {
        if (ore.block == Block::EMERALD_ORE && !isMountain) continue;
        const int veins = static_cast<int>(ore.veins + random.fraction());
        for (int vein = 0; vein < veins; vein++) {
            glm::ivec3 place(random.below(SIZE), ore.lowest, random.below(SIZE));
            place.y += static_cast<int>((random.fraction() + random.fraction()) * 0.5f * static_cast<float>(ore.highest - ore.lowest));
            const glm::ivec3 start = place;
            for (int i = 0; i < ore.size; i++) {
                Block& block = work.block(place.x, place.y, place.z);
                if (block == Block::STONE || block == Block::SLATE) block = ore.block;
                // The next block touches one near the start, which keeps the vein together.
                if (i % 4 == 3) place = start;
                const int axis = random.below(3);
                place[axis] += random.below(2) * 2 - 1;
                if (axis != 1) place[axis] = std::clamp(place[axis], 0, SIZE - 1);
                else place.y = std::clamp(place.y, 3, HEIGHT - 1);
            }
        }
    }

}

namespace {

    // Places the parts of a tree. Trunks replace leaves and leaves only replace air, so it does not matter
    // which of two trees that touch is drawn first.
    template <typename Find>
    struct TreePainter {
        Find find;
        void log(int x, int y, int z, Block block) {
            Block* place = find(x, y, z);
            if (place && (*place == Block::AIR || isLeaves(*place) || infoOf(*place).shape == BlockShape::CROSS)) *place = block;
        }
        void leaf(int x, int y, int z, Block block) {
            Block* place = find(x, y, z);
            if (place && *place == Block::AIR) *place = block;
        }
        // A round layer. The corners are left out at random to make every crown different.
        void layer(int x, int y, int z, float radius, Block block, Random& random) {
            const int reach = static_cast<int>(radius);
            for (int dz = -reach; dz <= reach; dz++) for (int dx = -reach; dx <= reach; dx++) {
                const float distance = static_cast<float>(dx * dx + dz * dz);
                const bool isKept = random.below(4) != 0; // asked every time, so all columns get the same series
                if (distance > radius * radius + 0.5f) continue;
                if (distance > radius * radius - radius && !isKept) continue;
                leaf(x + dx, y, z + dz, block);
            }
        }
    };

    // One tree. Everything about its shape comes from the random numbers, so the same ones give the same tree. baseAt says for
    // a place where the ground ends, because a wide trunk can stand on a slope.
    template <typename Find, typename BaseAt>
    void paintTree(TreePainter<Find>& paint, int x, int base, int z, Block log, bool isInSwamp, Random& random, BaseAt baseAt) {
        const Block leaves = leavesOf(log);
        if (log == Block::SPRUCE_LOG) {
            // A cone whose layers get wider and narrower again
            const int height = 7 + random.below(7);
            const int bare = 1 + random.below(3);
            const float width = 2.2f + random.fraction() * 1.3f;
            for (int y = bare; y <= height; y++) {
                const float share = 1.0f - static_cast<float>(y - bare) / static_cast<float>(height - bare + 1);
                const float radius = width * share * ((height - y) % 2 == 0 ? 0.62f : 1.0f) + 0.5f;
                paint.layer(x, base + y, z, radius, leaves, random);
            }
            for (int y = 0; y < height; y++) paint.log(x, base + y, z, log);
            paint.leaf(x, base + height + 1, z, leaves);
        } else if (log == Block::DARK_OAK_LOG) {
            // A trunk of 2x2 blocks below a wide, flat roof of leaves
            const int height = 6 + random.below(3);
            for (int part = 0; part < 4; part++) {
                const int px = x + (part & 1), pz = z + (part >> 1);
                for (int y = std::min(base, baseAt(px, pz)); y < base + height; y++) paint.log(px, y, pz, log);
            }
            paint.layer(x, base + height - 2, z, 3.0f, leaves, random);
            paint.layer(x + 1, base + height - 1, z + 1, 4.0f, leaves, random);
            paint.layer(x, base + height, z, 3.4f, leaves, random);
            paint.layer(x + 1, base + height + 1, z, 1.6f, leaves, random);
        } else if (log == Block::ACACIA_LOG) {
            // The trunk bends to one side and carries a flat crown.
            const int height = 5 + random.below(3), bend = 2 + random.below(2);
            const int dx = random.below(3) - 1, dz = dx == 0 ? random.below(2) * 2 - 1 : 0;
            int px = x, pz = z;
            for (int y = 0; y < height; y++) {
                if (y >= height - bend) { px += dx; pz += dz; }
                paint.log(px, base + y, pz, log);
            }
            paint.layer(px, base + height, pz, 3.4f, leaves, random);
            paint.layer(px, base + height + 1, pz, 1.8f, leaves, random);
        } else {
            const bool isLarge = log == Block::OAK_LOG && random.below(9) == 0;
            const int height = (log == Block::BIRCH_LOG ? 6 : 4) + random.below(3) + (isLarge ? 3 : 0);
            const float radius = isInSwamp ? 3.2f : isLarge ? 3.3f : 2.2f;
            for (int y = 0; y < height; y++) paint.log(x, base + y, z, log);
            if (isLarge) paint.layer(x, base + height - 4, z, 2.4f, leaves, random);
            paint.layer(x, base + height - 3, z, isLarge ? radius : radius - 0.2f, leaves, random);
            paint.layer(x, base + height - 2, z, radius, leaves, random);
            paint.layer(x, base + height - 1, z, radius - 0.8f, leaves, random);
            paint.layer(x, base + height, z, 1.2f, leaves, random);
        }
    }

}

std::vector<std::pair<glm::ivec3, Block>> TerrainGenerator::growTree(Block sapling, glm::ivec3 place, uint32_t seed, const IWorldAccessor& world) {
    constexpr int SPACE = 6; // free blocks above the sapling, or it stays small
    if (!ChunkMath::isInsideHeight(place.y + SPACE)) return {};
    for (int y = 1; y <= SPACE; y++) {
        const Block above = world.getBlockAt(place + glm::ivec3(0, y, 0));
        if (above != Block::AIR && !isLeaves(above)) return {};
    }
    // The painter works on this copy of the few blocks it asks for.
    struct Hash { size_t operator()(const glm::ivec3& p) const { return static_cast<size_t>(p.x * 73856093) ^ static_cast<size_t>(p.y * 19349663) ^ static_cast<size_t>(p.z * 83492791); } };
    std::unordered_map<glm::ivec3, std::pair<Block, Block>, Hash> blocks; // before and after. The addresses in it stay valid.
    const auto find = [&](int x, int y, int z) -> Block* {
        if (!ChunkMath::isInsideHeight(y)) return nullptr;
        const auto [it, isNew] = blocks.try_emplace({x, y, z});
        if (isNew) it->second.first = it->second.second = world.getBlockAt({x, y, z});
        return &it->second.second;
    };
    TreePainter<decltype(find)> paint{find};
    Random random{seed};
    paintTree(paint, place.x, place.y, place.z, logOf(sapling), false, random, [&](int x, int z) {
        int y = place.y;
        while (y > place.y - 3 && !isSolid(world.getBlockAt({x, y - 1, z}))) y--;
        return y;
    });
    std::vector<std::pair<glm::ivec3, Block>> changes;
    for (const auto& [position, block] : blocks) if (block.first != block.second) changes.push_back({position, block.second});
    return changes;
}

// The chance that a cell has a tree
float TerrainGenerator::treeDensity(Biome biome, int ground) {
    switch (biome) {
        case Biome::FOREST: return 0.52f;
        case Biome::BIRCH_FOREST: return 0.48f;
        case Biome::DARK_FOREST: return 0.86f;
        case Biome::TAIGA: return 0.5f;
        case Biome::SWAMP: return 0.2f;
        case Biome::SAVANNA: return 0.045f;
        case Biome::PLAINS: return 0.012f;
        case Biome::SNOWY_PLAINS: return 0.02f;
        case Biome::MOUNTAINS: return ground < 205 ? 0.16f : 0.0f;
        default: return 0.0f;
    }
}

Block TerrainGenerator::chooseTree(Biome biome, float kind) {
    if (biome == Biome::BIRCH_FOREST || (biome == Biome::FOREST && kind < 0.18f)) return Block::BIRCH_LOG;
    if (biome == Biome::TAIGA || biome == Biome::SNOWY_PLAINS || biome == Biome::MOUNTAINS) return Block::SPRUCE_LOG;
    if (biome == Biome::DARK_FOREST && kind < 0.75f) return Block::DARK_OAK_LOG;
    return biome == Biome::SAVANNA ? Block::ACACIA_LOG : Block::OAK_LOG;
}

void TerrainGenerator::addTrees(ColumnWork& work) const {

    auto find = [&work](int x, int y, int z) { return work.find(x, y, z); };
    TreePainter<decltype(find)> paint{find};
    auto floorToCell = [](int v) { return v - (((v % TREE_CELL) + TREE_CELL) % TREE_CELL); };

    // The world is divided into cells with at most one tree each, placed by a hash of the cell. A
    // neighbouring column finds the same tree and draws its own part of it.
    for (int cellZ = floorToCell(work.originZ); cellZ < work.originZ + PADDED; cellZ += TREE_CELL)
    for (int cellX = floorToCell(work.originX); cellX < work.originX + PADDED; cellX += TREE_CELL) {

        Random random{hashCell(cellX, cellZ, 4)};
        const int x = cellX + random.below(TREE_CELL - 1) - work.originX, z = cellZ + random.below(TREE_CELL - 1) - work.originZ;
        const float chance = random.fraction();
        if (x < 1 || z < 1 || x >= PADDED - 2 || z >= PADDED - 2) continue; // too far away to reach this column

        const LandPoint& land = work.landAt(x, z);
        const int ground = work.surfaceAt(x, z);
        if (ground <= SEA - (land.biome == Biome::SWAMP) || land.entrance > ENTRANCE - 0.02f) continue;

        if (chance >= treeDensity(land.biome, ground) || work.steepness(x, z) > 2) continue;
        if (work.village && work.village->isUsed(work.originX + x, work.originZ + z, 5)) continue;
        const int base = ground + 1;

        // What stands here. Mixed woods are more interesting than a hundred equal trees.
        const float kind = random.fraction();
        const Block log = chooseTree(land.biome, kind);
        paintTree(paint, x, base, z, log, land.biome == Biome::SWAMP, random, [&](int px, int pz) { return work.surfaceAt(px, pz) + 1; });

    }

}

void TerrainGenerator::addPlants(ColumnWork& work) const {

    std::vector<float> patch;
    sample(patches, 22, patch, work.originX, work.originZ, PADDED, 1);

    for (int z = MARGIN; z < MARGIN + SIZE; z++) for (int x = MARGIN; x < MARGIN + SIZE; x++) {

        const LandPoint& land = work.landAt(x, z);
        const int ground = work.surfaceAt(x, z);
        Random random{hashCell(work.originX + x, work.originZ + z, 5)};
        const float chance = random.fraction(), kind = random.fraction();
        const float noise = patch[ColumnWork::at(x, z)];

        // Mushrooms on the floor of dark caves
        if (random.below(3) == 0) {
            const int y = 12 + random.below(90);
            Block& place = work.block(x - MARGIN, y, z - MARGIN);
            const Block floor = work.block(x - MARGIN, y - 1, z - MARGIN);
            if (place == Block::AIR && y < ground - 8 && (floor == Block::STONE || floor == Block::SLATE)) place = Block::MUSHROOM;
        }

        if (ground < SEA || ground + 4 >= HEIGHT) continue;
        const Block soil = work.block(x - MARGIN, ground, z - MARGIN);
        Block* above = work.find(x, ground + 1, z);
        if (*above != Block::AIR) continue;

        // Reeds stand at the edge of the water, which is one block below the ground they grow on.
        if (ground == SEA && land.temperature > -0.35f && (soil == Block::GRASS || soil == Block::SAND || soil == Block::MUD || soil == Block::DIRT)) {
            const bool isShore = std::min({work.surfaceAt(x - 1, z), work.surfaceAt(x + 1, z), work.surfaceAt(x, z - 1), work.surfaceAt(x, z + 1)}) < SEA;
            if (isShore && noise > 0.05f && chance < 0.45f) {
                const int height = 1 + random.below(3);
                for (int y = 1; y <= height && *work.find(x, ground + y, z) == Block::AIR; y++) *work.find(x, ground + y, z) = Block::REEDS;
                continue;
            }
        }

        if (soil == Block::SAND && land.biome == Biome::DESERT) {
            if (chance < 0.005f && work.steepness(x, z) <= 1) {
                const int height = 1 + random.below(3);
                for (int y = 1; y <= height; y++) *work.find(x, ground + y, z) = Block::CACTUS;
            } else if (chance < 0.013f) *above = Block::DEAD_BUSH;
            continue;
        }
        if (soil == Block::MUD) {
            if (chance < 0.12f) *above = kind < 0.15f ? Block::MUSHROOM : Block::TALL_GRASS;
            continue;
        }
        if (soil == Block::PODZOL) {
            if (chance < 0.2f) *above = kind < 0.12f ? Block::MUSHROOM : Block::FERN;
            continue;
        }
        if (soil != Block::GRASS) continue;

        float grass = 0.12f, flowers = 0.012f;
        switch (land.biome) {
            case Biome::PLAINS: grass = 0.3f + noise * 0.3f; flowers = 0.03f; break;
            case Biome::SAVANNA: grass = 0.42f; flowers = 0.0f; break;
            case Biome::BIRCH_FOREST: grass = 0.16f; flowers = 0.05f; break;
            case Biome::DARK_FOREST: grass = 0.1f; flowers = 0.004f; break;
            case Biome::TAIGA: grass = 0.2f; flowers = 0.004f; break;
            case Biome::SWAMP: grass = 0.22f; break;
            case Biome::MOUNTAINS: grass = 0.07f; flowers = 0.008f; break;
            default: break;
        }
        if (noise > 0.35f) flowers *= 6.0f; // flowers like company
        if (chance < flowers) {
            constexpr Block FLOWERS[] = {Block::POPPY, Block::BUTTERCUP, Block::BLUEBELL, Block::DAISY};
            // The same kind grows in the same area.
            const uint32_t area = hashCell((work.originX + x) >> 4, (work.originZ + z) >> 4, 6);
            *above = FLOWERS[(area + (kind < 0.25f)) & 3];
        } else if (chance < flowers + grass) {
            const bool isFern = land.biome == Biome::TAIGA || (land.biome == Biome::DARK_FOREST && kind < 0.4f);
            *above = isFern ? Block::FERN : Block::TALL_GRASS;
        } else if (land.biome == Biome::DARK_FOREST && kind < 0.012f) *above = Block::MUSHROOM;

    }

}

// ---------------------------------------------------------------------------------------------
// 6. Things that should not be there
// ---------------------------------------------------------------------------------------------

// All of them are very rare and lie within one column, so no neighbour has to know. The first two lead to
// the quiet places (Dimension.hpp), the others lead nowhere.
void TerrainGenerator::addStrangeThings(ColumnWork& work) const {

    Random random{hashCell(work.column.x, work.column.y, 9)};
    const int kind = random.below(12000);

    // A piece of wall deep in a cave that nobody is stopped by. It looks nearly like the stone around it.
    if (random.below(12) == 0) {
        for (int attempt = 0; attempt < 250; attempt++) {
            const int x = 3 + random.below(SIZE - 6), z = 3 + random.below(SIZE - 6), y = 42 + random.below(45);
            const bool isAlongX = random.below(2) == 0;
            const int side = random.below(2) == 0 ? 1 : -1;
            const auto at = [&](int step, int height) -> Block& { return work.block(x + (isAlongX ? step * side : 0), y + height, z + (isAlongX ? 0 : step * side)); };
            bool fits = isOpaque(at(0, -1)) && at(0, 0) == Block::AIR && at(0, 1) == Block::AIR;
            for (int step = 1; step <= 2; step++) for (int height = -1; height <= 2; height++) fits = fits && at(step, height) == Block::STONE;
            if (!fits) continue;
            for (int step = 1; step <= 2; step++) for (int height = 0; height <= 1; height++) at(step, height) = Block::STRANGE_STONE;
            break;
        }
    }

    if (kind >= 110 || work.village) return;
    int lowest = HEIGHT, highest = 0;
    for (int z = 2; z < 14; z++) for (int x = 2; x < 14; x++) {
        const int surface = work.surfaceAt(x + MARGIN, z + MARGIN);
        lowest = std::min(lowest, surface);
        highest = std::max(highest, surface);
    }
    const Biome biome = work.landAt(MARGIN + 8, MARGIN + 8).biome;
    const bool isForest = biome == Biome::FOREST || biome == Biome::BIRCH_FOREST || biome == Biome::DARK_FOREST || biome == Biome::TAIGA;
    if (lowest <= SEA + 1 || highest - lowest > 5) return;
    const auto fill = [&](glm::ivec3 low, glm::ivec3 high, Block block) {
        for (int y = low.y; y <= high.y; y++) for (int z = low.z; z <= high.z; z++) for (int x = low.x; x <= high.x; x++) work.block(x, y, z) = block;
    };

    if (kind < 30 && isForest) {
        // A lit door, alone between the trees
        const int ground = work.surfaceAt(MARGIN + 8, MARGIN + 8);
        fill({6, ground + 1, 6}, {10, ground + 4, 10}, Block::AIR);
        fill({6, ground - 2, 6}, {10, ground, 10}, Block::DIRT);
        fill({6, ground, 6}, {10, ground, 10}, Block::PODZOL);
        fill({7, ground + 1, 8}, {9, ground + 3, 8}, Block::DOOR_FRAME);
        fill({8, ground + 1, 8}, {8, ground + 2, 8}, Block::COLD_DOOR);
    } else if (kind >= 30 && kind < 38) {
        // A house with the lights on, and no door
        fill({3, lowest - 3, 3}, {12, highest, 12}, Block::COBBLESTONE);
        fill({3, highest + 1, 3}, {12, highest + 4, 12}, Block::SPRUCE_PLANKS);
        fill({4, highest + 1, 4}, {11, highest + 4, 11}, Block::AIR);
        for (int i = 0; i < 6; i++) fill({2 + i, highest + 5 + i, 2 + i}, {13 - i, highest + 5 + i, 13 - i}, Block::DARK_OAK_PLANKS);
        for (int x : {5, 9}) for (int z : {3, 12}) fill({x, highest + 2, z}, {x + 1, highest + 3, z}, Block::GLASS);
        work.block(8, highest + 5, 8) = Block::LAMP;
    } else if (kind >= 43) {
        addRuin(work, lowest, highest, random.next());
    } else if (kind >= 38) {
        // A square hole, much too exact. Nothing lies at the bottom.
        fill({4, 40, 4}, {11, std::min(highest + 12, HEIGHT - 1), 11}, Block::AIR);
        for (int y = 39; y <= lowest; y++) for (int i = 3; i <= 12; i++) {
            for (Block* block : {&work.block(i, y, 3), &work.block(i, y, 12), &work.block(3, y, i), &work.block(12, y, i)}) {
                if (y < lowest - 4 && (*block == Block::AIR || isLiquid(*block))) *block = Block::STONE; // cuts through no cave
            }
        }
        fill({4, 38, 4}, {11, 39, 11}, Block::STONE);
    }

}

// The walls of a small building that nobody remembers, with steps down into a cellar. What was hidden
// there is still in the walls.
void TerrainGenerator::addRuin(ColumnWork& work, int lowest, int highest, uint32_t ruinSeed) const {

    Random random{ruinSeed};
    const auto stone = [&] {
        const int kind = random.below(10);
        return kind < 4 ? Block::MOSSY_COBBLESTONE : kind < 7 ? Block::STONE_BRICKS : Block::COBBLESTONE;
    };
    const int floor = (lowest + highest) / 2, cellar = floor - 6;
    for (int z = 3; z <= 12; z++) for (int x = 3; x <= 12; x++) {
        const bool isWall = x == 3 || x == 12 || z == 3 || z == 12;
        for (int y = floor + 1; y <= highest + 1; y++) work.block(x, y, z) = Block::AIR;
        for (int y = cellar - 1; y <= floor; y++) {
            const bool isRoom = !isWall && y >= cellar && y <= cellar + 3;
            work.block(x, y, z) = isRoom ? Block::AIR : stone();
        }
        // Higher at the corners, with gaps in between
        const int fromCorner = std::min(std::min(x - 3, 12 - x), 99) + std::min(z - 3, 12 - z);
        const int height = isWall ? std::max(0, 5 - fromCorner + random.below(3) - 1) : random.below(14) == 0 ? 1 : 0;
        for (int y = floor + 1; y <= floor + height; y++) work.block(x, y, z) = stone();
    }
    // Steps along one wall, from the floor down to the bottom of the cellar
    for (int step = 0; step < 6; step++) {
        for (int y = floor - step + 1; y <= std::min(floor - step + 3, floor); y++) for (int z = 4; z <= 5; z++) work.block(4 + step, y, z) = Block::AIR;
        for (int z = 4; z <= 5; z++) work.block(4 + step, floor - step, z) = step == 0 ? Block::STONE_BRICKS : step == 5 ? Block::AIR : Block::COBBLESTONE;
    }
    for (int x = 4; x <= 11; x++) for (int z = 4; z <= 5; z++) if (work.block(x, cellar - 1, z) == Block::AIR) work.block(x, cellar - 1, z) = Block::COBBLESTONE;
    // The way down stays open even when the hole above it was closed by the floor.
    for (int step = 1; step < 6; step++) for (int y = floor - step + 1; y <= floor; y++) for (int z = 4; z <= 5; z++) if (y - (floor - step) <= 3) work.block(4 + step, y, z) = Block::AIR;

    const int treasures = 3 + random.below(4);
    for (int i = 0; i < treasures; i++) {
        const int kind = random.below(20);
        const Block ore = kind < 9 ? Block::IRON_ORE : kind < 15 ? Block::GOLD_ORE : kind < 17 ? Block::EMERALD_ORE : kind < 18 ? Block::GOLD_BLOCK : Block::DIAMOND_ORE;
        work.block(4 + random.below(8), cellar + random.below(2), 12) = ore; // in the wall opposite the steps
    }
    work.block(11, cellar, 11) = Block::BOOKSHELF;
    if (random.below(2) == 0) work.block(10, cellar, 11) = Block::MUSHROOM;

}

// ---------------------------------------------------------------------------------------------
// Villages
// ---------------------------------------------------------------------------------------------

std::optional<Village> TerrainGenerator::findVillage(glm::ivec2 column) const {

    constexpr int REGION = 28 * SIZE, EDGE = Village::RADIUS + 10; // stays inside its region
    const auto regionOf = [](int block) { return block >= 0 ? block / REGION : -((-block - 1) / REGION) - 1; };
    const glm::ivec2 corner = column * SIZE;
    const glm::ivec2 region(regionOf(corner.x), regionOf(corner.y));
    Random random{hashCell(region.x, region.y, 11)};
    random.next();
    if (random.below(100) >= 75) return std::nullopt;

    Village village;
    village.middle = region * REGION + EDGE + glm::ivec2(random.below(REGION - 2 * EDGE), random.below(REGION - 2 * EDGE));
    // Most columns are done here, before anything has to be worked out.
    const glm::ivec2 distance = glm::abs(corner + SIZE / 2 - village.middle);
    if (std::max(distance.x, distance.y) > Village::RADIUS + SIZE) return std::nullopt;

    constexpr int STEP = 2, COUNT = 2 * (Village::RADIUS + 4) / STEP + 1;
    const glm::ivec2 origin = village.middle - (Village::RADIUS + 4);
    const LandPoint middle = sampleLand(village.middle.x, village.middle.y, 1, 1)[0];
    village.biome = middle.biome;
    const bool isFriendly = middle.biome == Biome::PLAINS || middle.biome == Biome::SAVANNA || middle.biome == Biome::DESERT || middle.biome == Biome::SNOWY_PLAINS
                         || middle.biome == Biome::TAIGA || middle.biome == Biome::BIRCH_FOREST || middle.biome == Biome::FOREST;
    if (!isFriendly || middle.roughness > 0.0f || middle.height < SEA + 3) return std::nullopt;
    const std::vector<LandPoint> land = sampleLand(origin.x, origin.y, COUNT, STEP);
    const auto heightAt = [&](glm::ivec2 place) {
        const glm::ivec2 cell = glm::clamp((place - origin) / STEP, 0, COUNT - 1);
        const LandPoint& point = land[cell.y * COUNT + cell.x];
        return point.roughness > 0.0f ? -1000 : static_cast<int>(point.height); // a cliff is no place for a house
    };

    const auto tryToBuild = [&](Village::Kind kind, glm::ivec2 low, glm::ivec2 size) {
        const glm::ivec2 high = low + size - 1, center = (low + high) / 2;
        for (const Village::Building& other : village.buildings) {
            if (low.x - 3 <= other.high.x && high.x + 3 >= other.low.x && low.y - 3 <= other.high.y && high.y + 3 >= other.low.y) return false;
        }
        int lowest = HEIGHT, highest = -HEIGHT;
        for (int z = low.y - 1; z <= high.y + 1; z++) for (int x = low.x - 1; x <= high.x + 1; x++) {
            lowest = std::min(lowest, heightAt({x, z}));
            highest = std::max(highest, heightAt({x, z}));
        }
        if (highest - lowest > (kind == Village::Kind::FIELD ? 1 : 3) || lowest < SEA + 2) return false;
        // The door looks to the middle of the village.
        const glm::ivec2 toMiddle = village.middle - center;
        const bool isAlongX = std::abs(toMiddle.x) > std::abs(toMiddle.y);
        const glm::ivec2 way = isAlongX ? glm::ivec2(toMiddle.x > 0 ? 1 : -1, 0) : glm::ivec2(0, toMiddle.y > 0 ? 1 : -1);
        const glm::ivec2 door(way.x == 0 ? center.x : way.x > 0 ? high.x : low.x, way.y == 0 ? center.y : way.y > 0 ? high.y : low.y);
        const int floor = kind == Village::Kind::FIELD ? highest : heightAt(door + way * 2);
        village.buildings.push_back({kind, low, high, floor, way, door, random.next()});
        return true;
    };

    if (!tryToBuild(Village::Kind::WELL, village.middle - 2, glm::ivec2(5))) return std::nullopt;
    const int houses = 5 + random.below(5), fields = 1 + random.below(3), towers = random.below(3) == 0 ? 0 : 1;
    int built = 0;
    for (int number = 0; number < houses + fields + towers; number++) {
        const Village::Kind kind = number < houses ? Village::Kind::HOUSE : number < houses + fields ? Village::Kind::FIELD : Village::Kind::TOWER;
        for (int attempt = 0; attempt < 12; attempt++) {
            glm::ivec2 size = kind == Village::Kind::HOUSE ? glm::ivec2(7, 7 + 2 * random.below(2)) : kind == Village::Kind::FIELD ? glm::ivec2(7, 9) : glm::ivec2(5);
            if (random.below(2) == 0) std::swap(size.x, size.y);
            const float angle = random.fraction() * 6.2831853f, away = 11.0f + random.fraction() * (12.0f + static_cast<float>(number) * 2.0f);
            const glm::ivec2 center = village.middle + glm::ivec2(static_cast<int>(std::cos(angle) * away), static_cast<int>(std::sin(angle) * away));
            if (!tryToBuild(kind, center - size / 2, size)) continue;
            built += kind == Village::Kind::HOUSE;
            break;
        }
    }
    if (built < 3) return std::nullopt; // the land is too steep for a village

    // From every door to the well, first in the direction of the door, then across
    for (size_t i = 1; i < village.buildings.size(); i++) {
        const Village::Building& building = village.buildings[i];
        const glm::ivec2 start = building.door + building.way, end = village.middle;
        const glm::ivec2 bend = building.way.x != 0 ? glm::ivec2(end.x, start.y) : glm::ivec2(start.x, end.y);
        village.paths.push_back({glm::min(start, bend), glm::max(start, bend) + (building.way.x != 0 ? glm::ivec2(0, 1) : glm::ivec2(1, 0))});
        village.paths.push_back({glm::min(bend, end), glm::max(bend, end) + (building.way.x != 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1))});
    }
    return village;

}

void TerrainGenerator::addVillage(ColumnWork& work) const {

    if (!work.village) return;
    const Village& village = *work.village;
    struct Style { Block log, planks, roof, base, path; };
    const auto styleOf = [&]() -> Style {
        switch (village.biome) {
            case Biome::DESERT: return {Block::SANDSTONE, Block::SANDSTONE, Block::SANDSTONE, Block::SANDSTONE, Block::SANDSTONE};
            case Biome::SAVANNA: return {Block::ACACIA_LOG, Block::ACACIA_PLANKS, Block::BRICKS, Block::COBBLESTONE, Block::GRAVEL};
            case Biome::SNOWY_PLAINS:
            case Biome::TAIGA: return {Block::SPRUCE_LOG, Block::SPRUCE_PLANKS, Block::DARK_OAK_PLANKS, Block::COBBLESTONE, Block::GRAVEL};
            case Biome::BIRCH_FOREST: return {Block::BIRCH_LOG, Block::BIRCH_PLANKS, Block::BRICKS, Block::STONE_BRICKS, Block::GRAVEL};
            default: return {Block::OAK_LOG, Block::OAK_PLANKS, Block::SPRUCE_PLANKS, Block::COBBLESTONE, Block::GRAVEL};
        }
    };
    const Style style = styleOf();
    // In places of the world. What lies in another column is left to that one.
    const auto put = [&](int x, int y, int z, Block block) {
        if (Block* place = work.find(x - work.originX, y, z - work.originZ)) *place = block;
    };

    // Paths follow the ground, whatever its height is.
    for (int z = MARGIN; z < MARGIN + SIZE; z++) for (int x = MARGIN; x < MARGIN + SIZE; x++) {
        const int worldX = work.originX + x, worldZ = work.originZ + z;
        for (const Village::Path& path : village.paths) {
            if (worldX < path.low.x || worldX > path.high.x || worldZ < path.low.y || worldZ > path.high.y) continue;
            const int ground = work.surfaceAt(x, z);
            Block* top = work.find(x, ground, z);
            if (ground > SEA && isSolid(*top) && hashCell(worldX, worldZ, 12) % 8 != 0) *top = style.path;
            break;
        }
    }

    for (const Village::Building& building : village.buildings) {
        const glm::ivec2 low = building.low, high = building.high, size = high - low + 1;
        // Not in this column, with the roof and the place in front of the door
        const glm::ivec2 first(work.originX + MARGIN, work.originZ + MARGIN), last = first + SIZE - 1;
        if (high.x + 2 < first.x || low.x - 2 > last.x || high.y + 2 < first.y || low.y - 2 > last.y) continue;
        const int floor = building.floor;
        const bool isField = building.kind == Village::Kind::FIELD;
        // Level ground: a foundation below, air above
        for (int z = low.y; z <= high.y; z++) for (int x = low.x; x <= high.x; x++) {
            for (int y = floor - 4; y <= floor; y++) put(x, y, z, isField ? Block::DIRT : style.base);
            for (int y = floor + 1; y <= floor + 5; y++) put(x, y, z, Block::AIR);
        }

        if (building.kind == Village::Kind::WELL) {
            for (int z = low.y; z <= high.y; z++) for (int x = low.x; x <= high.x; x++) {
                const bool isEdge = x == low.x || x == high.x || z == low.y || z == high.y;
                const bool isCorner = (x == low.x || x == high.x) && (z == low.y || z == high.y);
                put(x, floor + 1, z, isEdge ? style.base : Block::AIR);
                if (!isEdge) for (int y = floor - 1; y <= floor; y++) put(x, y, z, Block::WATER);
                if (isCorner) for (int y = floor + 2; y <= floor + 3; y++) put(x, y, z, style.log);
                put(x, floor + 4, z, style.roof);
                if (!isEdge) put(x, floor + 5, z, style.roof);
            }
        } else if (isField) {
            // Rows along the longer side, with a ditch in the middle
            const bool isLongX = size.x > size.y;
            const bool isWheatField = building.random % 4 < 2;
            const Block other = building.random % 4 == 2 ? Block::FERN : Block::REEDS;
            for (int z = low.y; z <= high.y; z++) for (int x = low.x; x <= high.x; x++) {
                const bool isEdge = x == low.x || x == high.x || z == low.y || z == high.y;
                const int row = isLongX ? z - low.y : x - low.x;
                put(x, floor, z, isEdge ? style.log : row == 3 ? Block::WATER : Block::MUD);
                if (!isEdge && row != 3 && hashCell(x, z, 13) % 6 != 0) put(x, floor + 1, z, isWheatField ? static_cast<Block>(static_cast<int>(Block::WHEAT_2) + hashCell(x, z, 14) % 3) : other);
            }
        } else if (building.kind == Village::Kind::TOWER) {
            constexpr int TOP = 11;
            // The ring inside the walls, in the order of the steps
            constexpr glm::ivec2 RING[8] = {{1, 1}, {2, 1}, {3, 1}, {3, 2}, {3, 3}, {2, 3}, {1, 3}, {1, 2}};
            for (int z = low.y; z <= high.y; z++) for (int x = low.x; x <= high.x; x++) {
                const bool isEdge = x == low.x || x == high.x || z == low.y || z == high.y;
                const bool isSlit = x - low.x == 2 || z - low.y == 2;
                for (int y = 1; y <= TOP; y++) put(x, floor + y, z, !isEdge ? Block::AIR : isSlit && y % 4 == 3 ? Block::GLASS : style.base);
                put(x, floor + TOP + 1, z, isEdge && (x + z - low.x - low.y) % 2 == 0 ? style.base : Block::AIR);
            }
            for (int y = 1; y <= TOP; y++) put(low.x + 2, floor + y, low.y + 2, style.log);
            put(low.x + 2, floor + TOP + 1, low.y + 2, Block::TORCH);
            for (int step = 0; step < TOP; step++) {
                const glm::ivec2 place = low + RING[(step + building.random) % 8];
                put(place.x, floor + 1 + step, place.y, style.planks);
            }
            for (int y = 1; y <= 2; y++) put(building.door.x, floor + y, building.door.y, Block::AIR);
        } else {
            constexpr int WALL = 4;
            const bool isFlatRoof = village.biome == Biome::DESERT;
            for (int z = low.y; z <= high.y; z++) for (int x = low.x; x <= high.x; x++) {
                const bool isX = x == low.x || x == high.x, isZ = z == low.y || z == high.y;
                put(x, floor, z, style.planks);
                if (!isX && !isZ) continue;
                // Windows in the middle of each half of a wall
                const int along = isX ? z - low.y : x - low.x, length = isX ? size.y : size.x;
                const bool isWindow = !(isX && isZ) && (along == 2 || along == length - 3);
                for (int y = 1; y <= WALL; y++) put(x, floor + y, z, isX && isZ ? style.log : isWindow && (y == 2 || y == 3) ? Block::GLASS : y == 1 ? style.base : style.planks);
            }
            // The roof rises over the shorter side and reaches one block over the walls.
            const bool isRidgeX = size.x >= size.y;
            const int width = isRidgeX ? size.y : size.x;
            if (isFlatRoof) {
                for (int z = low.y; z <= high.y; z++) for (int x = low.x; x <= high.x; x++) {
                    const bool isEdge = x == low.x || x == high.x || z == low.y || z == high.y;
                    put(x, floor + WALL + 1, z, style.roof);
                    if (isEdge && (x + z) % 2 == 0) put(x, floor + WALL + 2, z, style.roof);
                }
            } else {
                for (int layer = 0; layer <= width / 2 + 1; layer++) {
                    const int y = floor + WALL + layer;
                    const glm::ivec2 a = isRidgeX ? glm::ivec2(low.x - 1, low.y - 1 + layer) : glm::ivec2(low.x - 1 + layer, low.y - 1);
                    const glm::ivec2 b = isRidgeX ? glm::ivec2(high.x + 1, high.y + 1 - layer) : glm::ivec2(high.x + 1 - layer, high.y + 1);
                    for (int z = a.y; z <= b.y; z++) for (int x = a.x; x <= b.x; x++) {
                        const bool isSlope = isRidgeX ? z == a.y || z == b.y : x == a.x || x == b.x;
                        const bool isGable = isRidgeX ? x == low.x || x == high.x : z == low.y || z == high.y;
                        const bool isInside = building.contains(x, z);
                        if (isSlope) put(x, y, z, style.roof);
                        else if (isGable && isInside) { if (layer > 0) put(x, y, z, style.planks); }
                        else if (isInside && layer > 0) put(x, y, z, Block::AIR);
                    }
                }
            }
            for (int y = 1; y <= 2; y++) put(building.door.x, floor + y, building.door.y, Block::AIR);
            // Somebody lives here: a table or books, more books, a bed, and light.
            const glm::ivec2 back = building.door - building.way * ((building.way.x != 0 ? size.x : size.y) - 2), across(building.way.y, building.way.x);
            put(back.x, floor + 1, back.y, building.random % 2 == 0 ? Block::BOOKSHELF : Block::CRAFTING_TABLE);
            put(back.x, floor + 2, back.y, Block::TORCH);
            put(back.x + across.x * 2, floor + 1, back.y + across.y * 2, Block::BOOKSHELF);
            put(back.x - across.x * 2, floor + 1, back.y - across.y * 2, Block::BED);
        }
        if (building.kind == Village::Kind::WELL || isField) continue;
        // Nobody should have to dig to the door.
        for (int step = 1; step <= 2; step++) {
            const glm::ivec2 place = building.door + building.way * step;
            for (int y = 1; y <= 3; y++) put(place.x, floor + y, place.y, Block::AIR);
            put(place.x, floor, place.y, style.path);
            for (int y = 1; y <= 3; y++) {
                Block* below = work.find(place.x - work.originX, floor - y, place.y - work.originZ);
                if (below && !isSolid(*below)) *below = style.base;
            }
        }
    }

}

// ---------------------------------------------------------------------------------------------
// The view into the distance
// ---------------------------------------------------------------------------------------------

std::shared_ptr<FarTerrain::Tile> TerrainGenerator::generateFar(FarTerrain::Id id) const {

    constexpr int COUNT = FarTerrain::PADDED;
    const int step = FarTerrain::stepOf(id.level);
    // Every cell is described by the place in its middle.
    const glm::ivec2 origin = id.origin() - step + step / 2;
    const std::vector<LandPoint> land = sampleLand(origin.x, origin.y, COUNT, step);

    // Mountains: search from the top for the first solid block, as findSurface does, but with the noise
    // only at every fourth height and a straight line in between. Overhangs can lift the ground far above
    // the height of the land, so nothing short of a search finds the same surface.
    std::vector<float> height(land.size());
    std::vector<float> xs, ys, zs;
    constexpr float SPACING = 4.0f;
    const auto levelsOf = [](const LandPoint& place) { return static_cast<int>(1.65f * place.roughness / SPACING) + 2; };
    const auto topOf = [](const LandPoint& place) { return place.height + 0.65f * place.roughness; };
    for (int i = 0; i < COUNT * COUNT; i++) {
        height[i] = land[i].height;
        if (land[i].roughness <= 0.0f) continue;
        for (int level = 0; level < levelsOf(land[i]); level++) {
            xs.push_back(static_cast<float>(origin.x + i % COUNT * step));
            ys.push_back(topOf(land[i]) - level * SPACING);
            zs.push_back(static_cast<float>(origin.y + i / COUNT * step));
        }
    }
    if (!xs.empty()) {
        std::vector<float> noise(xs.size());
        overhang->GenPositionArray3D(noise.data(), static_cast<int>(xs.size()), xs.data(), ys.data(), zs.data(), 0.0f, 0.0f, 0.0f, seed + 20 * 1013);
        size_t sample = 0;
        for (int i = 0; i < COUNT * COUNT; i++) {
            if (land[i].roughness <= 0.0f) continue;
            const int levels = levelsOf(land[i]);
            // How far the ground reaches above this height; negative in the air
            const auto depthAt = [&](int level) {
                const float value = std::clamp(noise[sample + level], -1.0f, 1.0f);
                return land[i].height + land[i].roughness * (value > 0.0f ? value * 0.65f : value) - ys[sample + level];
            };
            float above = depthAt(0);
            height[i] = above >= 0.0f ? ys[sample] : ys[sample + levels - 1];
            for (int level = 1; above < 0.0f && level < levels; level++) {
                const float below = depthAt(level);
                if (below >= 0.0f) height[i] = ys[sample + level] + SPACING * below / (below - above);
                above = below;
            }
            sample += levels;
        }
    }

    std::vector<float> patch;
    sample(patches, 21, patch, origin.x, origin.y, COUNT, step);
    auto tile = std::make_shared<FarTerrain::Tile>();
    tile->id = id;
    std::vector<int> steepness(COUNT * COUNT, 0);
    const auto groundAt = [&](int x, int z) { return static_cast<int>(height[std::clamp(z, 0, COUNT - 1) * COUNT + std::clamp(x, 0, COUNT - 1)]); };
    for (int z = 0; z < COUNT; z++) for (int x = 0; x < COUNT; x++) {
        const int i = z * COUNT + x;
        const int surface = std::clamp(groundAt(x, z), 0, HEIGHT - 1);
        FarTerrain::Cell& cell = tile->cells[i];
        if (surface < SEA) {
            cell = {static_cast<uint16_t>(SEA), land[i].temperature < COLD ? Block::ICE : Block::WATER};
            continue;
        }
        steepness[i] = std::max({std::abs(groundAt(x - 1, z) - surface), std::abs(groundAt(x + 1, z) - surface),
                                        std::abs(groundAt(x, z - 1) - surface), std::abs(groundAt(x, z + 1) - surface)}) / step;
        uint32_t random = hashCell(origin.x + x * step, origin.y + z * step, 2);
        cell = {static_cast<uint16_t>(surface), chooseGround(land[i], surface, steepness[i], patch[i], random).top};
    }

    // The same trees as in addTrees, found in the same way: a cell below a crown becomes a pillar of leaves.
    const std::array<FarTerrain::Cell, COUNT * COUNT> bare = tile->cells;
    const auto floorToCell = [](int value) { return ChunkMath::floorDiv(value, TREE_CELL) * TREE_CELL; };
    const glm::ivec2 corner = id.origin() - step, end = corner + COUNT * step;
    for (int cellZ = floorToCell(corner.y) - TREE_CELL; cellZ < end.y + TREE_CELL; cellZ += TREE_CELL)
    for (int cellX = floorToCell(corner.x) - TREE_CELL; cellX < end.x + TREE_CELL; cellX += TREE_CELL) {
        Random random{hashCell(cellX, cellZ, 4)};
        const int treeX = cellX + random.below(TREE_CELL - 1), treeZ = cellZ + random.below(TREE_CELL - 1);
        const float chance = random.fraction();
        const int x = std::clamp(ChunkMath::floorDiv(treeX - corner.x, step), 0, COUNT - 1), z = std::clamp(ChunkMath::floorDiv(treeZ - corner.y, step), 0, COUNT - 1);
        const LandPoint& place = land[z * COUNT + x];
        const FarTerrain::Cell& ground = bare[z * COUNT + x];
        if (isLiquid(ground.block) || ground.block == Block::ICE || steepness[z * COUNT + x] > 1 || place.entrance > ENTRANCE - 0.02f || chance >= treeDensity(place.biome, ground.height)) continue;
        const Block log = chooseTree(place.biome, random.fraction());
        const bool isCone = log == Block::SPRUCE_LOG;
        const int top = ground.height + (isCone ? 9 + random.below(7) : log == Block::DARK_OAK_LOG ? 8 + random.below(3) : 6 + random.below(3));
        const float radius = isCone ? 2.6f : log == Block::DARK_OAK_LOG || log == Block::ACACIA_LOG ? 3.6f : 2.4f;
        const int reach = static_cast<int>(radius) / step + 1;
        for (int dz = -reach; dz <= reach; dz++) for (int dx = -reach; dx <= reach; dx++) {
            if (x + dx < 0 || x + dx >= COUNT || z + dz < 0 || z + dz >= COUNT) continue;
            const float distance = glm::length(glm::vec2(corner + glm::ivec2(x + dx, z + dz) * step + step / 2 - glm::ivec2(treeX, treeZ)));
            if ((dx != 0 || dz != 0) && distance > radius) continue;
            const int crown = std::min(HEIGHT - 1, top - (isCone ? static_cast<int>(std::min(distance, 3.0f) * 2.5f) : 0));
            FarTerrain::Cell& cell = tile->cells[(z + dz) * COUNT + x + dx];
            if (crown > cell.height) cell = {static_cast<uint16_t>(crown), leavesOf(log)};
        }
    }

    if (id.level == FarTerrain::CLIMATE_LEVEL) {
        for (int z = 1; z <= FarTerrain::CELLS; z++) for (int x = 1; x <= FarTerrain::CELLS; x++) {
            const LandPoint& place = land[z * COUNT + x];
            tile->climate.push_back({static_cast<uint8_t>((place.temperature + 1.0f) * 127.5f), static_cast<uint8_t>((place.humidity + 1.0f) * 127.5f), place.biome});
        }
    }
    return tile;

}
