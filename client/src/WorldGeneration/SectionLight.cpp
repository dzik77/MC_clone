#include <WorldGeneration/SectionLight.hpp>
#include <algorithm>
#include <vector>

uint16_t SkyHeights::find(const ColumnBlocks& blocks, int x, int z) {
    for (int height = WorldConfig::CHUNK_COLUMN_HEIGHT - 1; height >= 0; height--) {
        const Section& section = *blocks.sections[height];
        if (section.isUniform() && !stopsSky(section.get(0, 0, 0))) continue;
        for (int y = Section::SIZE - 1; y >= 0; y--) {
            if (stopsSky(section.get(x, y, z))) return static_cast<uint16_t>(height * Section::SIZE + y + 1);
        }
    }
    return 0;
}

std::shared_ptr<const SkyHeights> SkyHeights::of(const ColumnBlocks& blocks) {
    auto heights = std::make_shared<SkyHeights>();
    for (int z = 0; z < Section::SIZE; z++) for (int x = 0; x < Section::SIZE; x++) heights->lowest[z * Section::SIZE + x] = find(blocks, x, z);
    return heights;
}

namespace {

    // The 48 blocks of the 27 sections in each direction, and a border of one block that light cannot
    // enter. The border saves asking for every step whether it leaves the area.
    constexpr int REGION = 3 * Section::SIZE + 2;
    constexpr int VOLUME = REGION * REGION * REGION;
    constexpr int indexOf(int x, int y, int z) { return ((y + 1) * REGION + z + 1) * REGION + x + 1; } // from 0 to 47
    constexpr int STEPS[6] = {1, -1, REGION, -REGION, REGION * REGION, -REGION * REGION};

    // Kept for each thread, because making 375 KB anew for every section would cost more than the light.
    struct Workspace {
        std::array<uint8_t, VOLUME> isBlocked;
        std::array<uint8_t, VOLUME> sky, lamps;
        std::vector<int> queue;
    };

    // Light flows from the places in the queue to darker ones next to them, one step weaker each time.
    void spread(std::array<uint8_t, VOLUME>& light, const std::array<uint8_t, VOLUME>& isBlocked, std::vector<int>& queue) {
        for (size_t next = 0; next < queue.size(); next++) {
            const int from = queue[next];
            const int level = light[from] - 1;
            if (level <= 0) continue;
            for (int step : STEPS) {
                const int to = from + step;
                if (isBlocked[to] || light[to] >= level) continue;
                light[to] = static_cast<uint8_t>(level);
                queue.push_back(to);
            }
        }
        queue.clear();
    }

}

SectionLight::SectionLight(const SectionNeighbourhood& neighbourhood) {

    constexpr int SIZE = Section::SIZE;
    const int bottom = (neighbourhood.height - 1) * SIZE; // height of the lowest layer of the region
    bool hasLamps = false, hasSky = false;
    for (const SectionPtr& section : neighbourhood.sections) hasLamps = hasLamps || (section && section->hasLamps());
    for (const auto& heights : neighbourhood.skyHeights) {
        hasSky = hasSky || !heights || *std::min_element(heights->lowest.begin(), heights->lowest.end()) < bottom + 3 * SIZE;
    }
    if (!hasLamps && !hasSky) { // deep in the ground, most sections end here
        light.fill(0);
        return;
    }

    static thread_local Workspace work;
    work.isBlocked.fill(1);
    work.sky.fill(0);
    work.lamps.fill(0);
    Section::Blocks blocks;
    for (int dy = -1; dy <= 1; dy++) for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
        const SectionPtr& section = neighbourhood.at(dx, dy, dz);
        const int startX = (dx + 1) * SIZE, startY = (dy + 1) * SIZE, startZ = (dz + 1) * SIZE;
        if (!section || section->isUniform()) {
            const Block block = section ? section->get(0, 0, 0) : Block::AIR;
            if (isOpaque(block)) continue;
            for (int y = 0; y < SIZE; y++) for (int z = 0; z < SIZE; z++) std::fill_n(&work.isBlocked[indexOf(startX, startY + y, startZ + z)], SIZE, uint8_t(0));
            if (!hasLamps || infoOf(block).light == 0) continue;
        }
        section->copyTo(blocks);
        const bool shines = section->hasLamps();
        for (int y = 0; y < SIZE; y++) for (int z = 0; z < SIZE; z++) {
            const Block* row = &blocks[Section::index(0, y, z)];
            const int start = indexOf(startX, startY + y, startZ + z);
            for (int x = 0; x < SIZE; x++) work.isBlocked[start + x] = isOpaque(row[x]);
            for (int x = 0; shines && x < SIZE; x++) {
                const uint8_t level = infoOf(row[x]).light;
                if (level == 0) continue;
                work.lamps[start + x] = level;
                work.queue.push_back(start + x);
            }
        }
    }
    spread(work.lamps, work.isBlocked, work.queue);

    if (hasSky) {
        // Full light down to the first block that stops it. Only the places at the edge of the shade can
        // pass light on, so only they go into the queue.
        std::array<int, REGION * REGION> lowest; // inside the region, the border counts as closed
        lowest.fill(0);
        for (int z = 0; z < 3 * SIZE; z++) for (int x = 0; x < 3 * SIZE; x++) {
            const auto& heights = neighbourhood.skyHeights[z / SIZE * 3 + x / SIZE];
            const int height = heights ? heights->lowest[z % SIZE * SIZE + x % SIZE] - bottom : 0;
            lowest[(z + 1) * REGION + x + 1] = std::clamp(height, 0, 3 * SIZE);
        }
        for (int z = 0; z < 3 * SIZE; z++) for (int x = 0; x < 3 * SIZE; x++) {
            const int flat = (z + 1) * REGION + x + 1;
            const int from = lowest[flat];
            const int shaded = std::max({lowest[flat - 1], lowest[flat + 1], lowest[flat - REGION], lowest[flat + REGION]});
            for (int y = from; y < 3 * SIZE; y++) {
                const int index = indexOf(x, y, z);
                work.sky[index] = 15;
                if (y == from || y < shaded) work.queue.push_back(index);
            }
        }
        spread(work.sky, work.isBlocked, work.queue);
    }

    for (int y = -1; y <= SIZE; y++) for (int z = -1; z <= SIZE; z++) {
        const int from = indexOf(SIZE - 1, SIZE + y, SIZE + z);
        uint8_t* to = &light[index(-1, y, z)];
        for (int x = 0; x < PADDED; x++) to[x] = static_cast<uint8_t>(work.sky[from + x] << 4 | work.lamps[from + x]);
    }

}
