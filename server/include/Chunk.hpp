#pragma once
#include <Biome.hpp>
#include <ColumnBlocks.hpp>
#include <glm/glm.hpp>

// A column fresh from the terrain generator.
struct ChunkColumn{
    ColumnBlocks blocks;
    ColumnClimate climate;
    glm::ivec2 position;
};
