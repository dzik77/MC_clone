#pragma once
#include <Engine/Shaders.hpp>
#include <Textures.hpp>

// The colours for the grey textures where no biome is known, for example in the inventory.
constexpr glm::vec3 DEFAULT_GRASS_TINT(0.50f, 0.74f, 0.34f), DEFAULT_FOLIAGE_TINT(0.40f, 0.66f, 0.26f), DEFAULT_WATER_TINT(0.27f, 0.47f, 0.92f);

// The world has a map of colours instead (WorldRenderer.hpp) and only needs the first part.
inline void setTintLayers(const Shader& shader) {
    shader.setIVec3("lastTinted", glm::ivec3(static_cast<int>(LAST_GRASS_TINTED), static_cast<int>(LAST_FOLIAGE_TINTED), static_cast<int>(LAST_WATER_TINTED)));
}

inline void setTints(const Shader& shader) {
    setTintLayers(shader);
    shader.setVec3("grassTint", DEFAULT_GRASS_TINT);
    shader.setVec3("foliageTint", DEFAULT_FOLIAGE_TINT);
}
