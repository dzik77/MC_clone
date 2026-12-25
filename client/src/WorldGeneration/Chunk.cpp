#include <WorldGeneration/Chunk.hpp>

Chunk::~Chunk() {
    if (!vramAllocator) return;
    for (const BufferAllocation& allocation : {chunkAllocationOpaque, chunkAllocationTransparent}) {
        if (allocation.vertexCount > 0) vramAllocator->free(allocation);
    }
}

ChunkColumn::ChunkColumn(glm::ivec2 position, VramAllocator* vramAllocator) : position(position) {
    for (Chunk& chunk : chunks) chunk.vramAllocator = vramAllocator;
}
