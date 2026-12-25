#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <glm/glm.hpp>

// What grows somewhere and how it looks there. The generator chooses the biome from temperature and
// humidity; the client uses it for colours, fog and weather.
enum class Biome : uint8_t {
    OCEAN, RIVER, BEACH, PLAINS, FOREST, BIRCH_FOREST, DARK_FOREST, TAIGA, SNOWY_PLAINS, DESERT, SAVANNA, SWAMP, MOUNTAINS,
    NOWHERE, // the quiet places have no climate, only faded colours
    COUNT
};

constexpr const char* BIOME_NAMES[] = {"Ocean", "River", "Beach", "Plains", "Forest", "Birch forest", "Dark forest", "Taiga",
                                       "Snowy plains", "Desert", "Savanna", "Swamp", "Mountains", "?"};

// The climate of a column at four points, in the middle of each quarter of 8x8 blocks. The client turns
// it into colours and lets them flow into each other, so there is no hard line between two biomes.
struct ColumnClimate {
    static constexpr int POINTS = 2; // along each side
    std::array<uint8_t, POINTS * POINTS> temperature{}, humidity{}; // 0 to 255
    std::array<Biome, POINTS * POINTS> biome{};
};
static_assert(sizeof(ColumnClimate) == 12);

namespace BiomeColor {

    // Between four corners: cold and dry, hot and dry, cold and wet, hot and wet
    inline glm::vec3 mix4(glm::vec3 coldDry, glm::vec3 hotDry, glm::vec3 coldWet, glm::vec3 hotWet, float temperature, float humidity) {
        return glm::mix(glm::mix(coldDry, hotDry, temperature), glm::mix(coldWet, hotWet, temperature), humidity);
    }

    inline glm::vec3 grass(float temperature, float humidity, Biome biome) {
        const glm::vec3 color = mix4({0.56f, 0.70f, 0.52f}, {0.78f, 0.73f, 0.36f}, {0.40f, 0.68f, 0.46f}, {0.33f, 0.74f, 0.22f}, temperature, humidity);
        if (biome == Biome::SWAMP) return {0.42f, 0.47f, 0.24f};
        if (biome == Biome::NOWHERE) return {0.46f, 0.56f, 0.38f};
        if (biome == Biome::DARK_FOREST) return color * 0.82f;
        return color;
    }
    inline glm::vec3 foliage(float temperature, float humidity, Biome biome) {
        const glm::vec3 color = mix4({0.42f, 0.58f, 0.42f}, {0.68f, 0.66f, 0.26f}, {0.30f, 0.56f, 0.34f}, {0.24f, 0.64f, 0.14f}, temperature, humidity);
        if (biome == Biome::SWAMP) return {0.38f, 0.44f, 0.20f};
        if (biome == Biome::NOWHERE) return {0.36f, 0.46f, 0.32f};
        if (biome == Biome::DARK_FOREST) return color * 0.78f;
        return color;
    }
    inline glm::vec3 water(float temperature, float, Biome biome) {
        if (biome == Biome::SWAMP) return {0.34f, 0.42f, 0.26f};
        if (biome == Biome::NOWHERE) return {0.42f, 0.86f, 0.84f};
        return glm::mix(glm::vec3(0.22f, 0.32f, 0.72f), glm::vec3(0.16f, 0.58f, 0.86f), temperature);
    }

}
