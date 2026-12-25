#pragma once
#include <WorldGeneration/Chunk.hpp>
#include <memory>

// Turns the blocks of one section into vertices and indices, stored in that section.
// Runs on the mesh workers and needs the section's meshMutex. A missing neighbour counts as air.
// Front is +z, back -z, left -x, right +x.
void generateMeshForChunkThreadSafe(
    std::shared_ptr<ChunkColumn> chunkColumn, int columnHeight,
    std::shared_ptr<ChunkColumn> chunkColumn_Front,
    std::shared_ptr<ChunkColumn> chunkColumn_Back,
    std::shared_ptr<ChunkColumn> chunkColumn_Left,
    std::shared_ptr<ChunkColumn> chunkColumn_Right
);
