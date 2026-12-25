#pragma once
#include <ColumnBlocks.hpp>
#include <glm/glm.hpp>

// A column fresh from the terrain generator.
struct ChunkColumn{
    ColumnBlocks blocks;
    glm::ivec2 position;
};
