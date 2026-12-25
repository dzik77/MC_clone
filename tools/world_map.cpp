// Draws the world from above and from the side without starting the game, and looks for mistakes in it.
//   world_map <seed> <blocks> <folder>
// Writes <seed>-biomes.ppm (from above, 1 pixel = 4 blocks), <seed>-relief.ppm, <seed>-slice.ppm (from
// the side, 1 pixel = 1 block) and prints a few counts.
#include <TerrainGenerator.hpp>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>

namespace {

    using Color = std::array<uint8_t, 3>;

    struct Image {
        int width, height;
        std::vector<Color> pixels;
        Image(int width, int height) : width(width), height(height), pixels(width * height) {}
        void set(int x, int y, Color color) { if (x >= 0 && y >= 0 && x < width && y < height) pixels[y * width + x] = color; }
        void save(const std::string& path) const {
            std::ofstream file(path, std::ios::binary);
            file << "P6\n" << width << " " << height << "\n255\n";
            file.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size() * 3));
        }
    };

    Color colorOf(Biome biome) {
        constexpr Color COLORS[] = {{40, 80, 170}, {70, 130, 220}, {235, 220, 150}, {150, 200, 90}, {60, 150, 60}, {130, 190, 130}, {30, 80, 35},
                                    {50, 110, 100}, {235, 240, 250}, {240, 200, 100}, {190, 180, 70}, {90, 100, 50}, {130, 130, 135}};
        return COLORS[static_cast<int>(biome)];
    }

    Color colorOf(Block block) {
        switch (block) {
            case Block::AIR: return {190, 215, 245};
            case Block::WATER: return {50, 100, 210};
            case Block::LAVA: return {250, 110, 20};
            case Block::STONE: return {125, 125, 128};
            case Block::SLATE: return {75, 75, 85};
            case Block::BEDROCK: return {20, 20, 20};
            case Block::DIRT: return {120, 85, 55};
            case Block::GRASS: return {90, 170, 60};
            case Block::SAND: return {230, 215, 150};
            case Block::SANDSTONE: return {205, 185, 120};
            case Block::GRAVEL: return {150, 145, 140};
            case Block::CLAY: return {155, 165, 180};
            case Block::SNOW: case Block::SNOWY_GRASS: return {245, 248, 255};
            case Block::ICE: return {160, 200, 250};
            case Block::MUD: return {70, 60, 50};
            case Block::PODZOL: return {110, 80, 35};
            case Block::COAL_ORE: return {10, 10, 10};
            case Block::IRON_ORE: return {230, 180, 150};
            case Block::GOLD_ORE: return {255, 220, 0};
            case Block::DIAMOND_ORE: return {0, 255, 240};
            case Block::EMERALD_ORE: return {0, 255, 80};
            case Block::REDSTONE_ORE: return {230, 0, 0};
            case Block::LAPIS_ORE: return {20, 40, 200};
            case Block::COPPER_ORE: return {200, 110, 60};
            case Block::MUSHROOM: return {255, 0, 255};
            default:
                if (block >= Block::OAK_LOG && block <= Block::ACACIA_LOG) return {95, 65, 35};
                if (block >= Block::OAK_LEAVES && block <= Block::ACACIA_LEAVES) return {40, 110, 35};
                return {200, 80, 120};
        }
    }

    void forAll(int count, const std::function<void(int)>& work) {
        std::atomic<int> next = 0;
        std::vector<std::jthread> threads;
        for (unsigned i = 0; i < std::thread::hardware_concurrency(); i++) threads.emplace_back([&] { for (int n; (n = next++) < count;) work(n); });
    }

}

int main(int argc, char** argv) {

    const int seed = argc > 1 ? std::atoi(argv[1]) : 67;
    const int size = (argc > 2 ? std::atoi(argv[2]) : 8192) / 64 * 64;
    const std::string start = std::string(argc > 3 ? argv[3] : ".") + "/" + std::to_string(seed);
    const TerrainGenerator generator(seed);

    // From above: only the flat noise, which is fast enough for many kilometres.
    constexpr int STEP = 4, TILE = 64;
    const int tiles = size / STEP / TILE;
    Image biomes(size / STEP, size / STEP), relief(size / STEP, size / STEP);
    std::vector<std::map<Biome, int>> counts(tiles * tiles);
    std::vector<float> peaks(tiles * tiles);
    forAll(tiles * tiles, [&](int tile) {
        const int px = tile % tiles * TILE, pz = tile / tiles * TILE;
        const auto land = generator.sampleLand(px * STEP - size / 2, pz * STEP - size / 2, TILE, STEP);
        for (int i = 0; i < TILE * TILE; i++) {
            const auto& point = land[i];
            counts[tile][point.biome]++;
            peaks[tile] = std::max(peaks[tile], point.height);
            const float next = i % TILE ? land[i - 1].height : point.height;
            const float shade = std::clamp(1.0f + (point.height - next) * 0.06f, 0.55f, 1.4f) * (point.height < WorldConfig::SEA_LEVEL ? 0.4f + point.height / 210.0f : 1.0f);
            Color color = colorOf(point.biome);
            for (uint8_t& part : color) part = static_cast<uint8_t>(std::min(255.0f, part * shade));
            biomes.set(px + i % TILE, pz + i / TILE, color);
            const uint8_t grey = static_cast<uint8_t>(std::min(255.0f, point.height / 2.0f));
            relief.set(px + i % TILE, pz + i / TILE, point.height < WorldConfig::SEA_LEVEL ? Color{20, 40, static_cast<uint8_t>(grey * 3)} : Color{grey, grey, grey});
        }
    });
    biomes.save(start + "-biomes.ppm");
    relief.save(start + "-relief.ppm");
    std::map<Biome, int> total;
    for (const auto& count : counts) for (const auto& [biome, n] : count) total[biome] += n;
    std::printf("seed %d, highest %.0f:", seed, *std::max_element(peaks.begin(), peaks.end()));
    for (int i = 0; i < static_cast<int>(Biome::COUNT); i++) std::printf(" %s %.1f%%", BIOME_NAMES[i], 100.0 * total[static_cast<Biome>(i)] / (size / STEP) / (size / STEP));
    std::printf("\n");

    // The place of each biome closest to the middle, for looking at it: play_test.py look --server-args="--spawn-x ... --spawn-z ..."
    for (int i = 0; i < static_cast<int>(Biome::COUNT); i++) {
        glm::ivec2 best(1 << 20);
        for (int z = -4096; z < 4096; z += 512) for (int x = -4096; x < 4096; x += 512) {
            const auto land = generator.sampleLand(x, z, 32, 16);
            for (int n = 0; n < 32 * 32; n++) {
                const glm::ivec2 place(x + n % 32 * 16, z + n / 32 * 16);
                bool isInside = land[n].biome == static_cast<Biome>(i) && n % 32 > 2 && n % 32 < 29 && n / 32 > 2 && n / 32 < 29;
                for (int side : {-2, 2, -64, 64}) isInside = isInside && land[std::clamp(n + side, 0, 1023)].biome == static_cast<Biome>(i);
                if (isInside && std::abs(place.x) + std::abs(place.y) < std::abs(best.x) + std::abs(best.y)) best = place;
            }
        }
        std::printf("%s %d %d\n", BIOME_NAMES[i], best.x, best.y);
    }

    // From the side: real columns along x, three slices below each other, each through the middle of its row.
    constexpr int COLUMNS = 120, ROWS = 3;
    Image slice(COLUMNS * 16, ROWS * WorldConfig::MAX_HEIGHT);
    std::vector<std::shared_ptr<ChunkColumn>> columns(COLUMNS * ROWS * 3); // three deep, to look at neighbours
    const auto begin = std::chrono::steady_clock::now();
    forAll(static_cast<int>(columns.size()), [&](int i) { columns[i] = generator.generate({i % COLUMNS - COLUMNS / 2, i / COLUMNS / 3 * 40 - 40 + i / COLUMNS % 3}); });
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();

    int wetEdges = 0, floating = 0;
    for (int row = 0; row < ROWS; row++) for (int c = 0; c < COLUMNS; c++) {
        const ColumnBlocks& blocks = columns[(row * 3 + 1) * COLUMNS + c]->blocks;
        for (int x = 0; x < 16; x++) for (int y = 0; y < WorldConfig::MAX_HEIGHT; y++) {
            slice.set(c * 16 + x, row * WorldConfig::MAX_HEIGHT + WorldConfig::MAX_HEIGHT - 1 - y, colorOf(blocks.get(x, y, 8)));
        }
        // Water or lava with air beside or below it would hang in the air.
        for (int z = 0; z < 16; z++) for (int x = 0; x < 16; x++) for (int y = 1; y < WorldConfig::MAX_HEIGHT; y++) {
            const Block block = blocks.get(x, y, z);
            if (!isLiquid(block)) continue;
            auto isEmpty = [&](int nx, int nz) {
                const int cx = c + (nx < 0 ? -1 : nx > 15), cz = row * 3 + 1 + (nz < 0 ? -1 : nz > 15);
                return cx >= 0 && cx < COLUMNS && columns[cz * COLUMNS + cx]->blocks.get(nx & 15, y, nz & 15) == Block::AIR;
            };
            if (isEmpty(x - 1, z) || isEmpty(x + 1, z) || isEmpty(x, z - 1) || isEmpty(x, z + 1)) wetEdges++;
            if (blocks.get(x, y - 1, z) == Block::AIR) floating++;
        }
    }
    slice.save(start + "-slice.ppm");
    std::printf("%.2f ms per column on one thread, liquid beside air %d, liquid above air %d\n",
                seconds * 1000.0 * std::thread::hardware_concurrency() / static_cast<double>(columns.size()), wetEdges, floating);
    return 0;

}
