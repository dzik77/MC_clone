#pragma once
#include <ColumnBlocks.hpp>
#include <Engine/VramAllocator.hpp>
#include <ankerl/unordered_dense.h>
#include <glm/glm.hpp>
#include <hash.hpp>
#include <atomic>
#include <memory>

struct ChunkPosition{
    glm::vec4 position;
};

// Where the mesh of one 16x16x16 section is on the GPU. Gives the memory back when destroyed.
class Chunk{
    public:

        Chunk() = default;
        ~Chunk();
        Chunk(const Chunk&) = delete;
        Chunk& operator=(const Chunk&) = delete;

        bool isMeshGenerated = false;
        int timeStamp = 0; // of the newest mesh, so that an older one arriving late is ignored

        int verticesCountOpaque = 0;
        int indiciesCountOpaque = 0;
        int verticesCountTransparent = 0;
        int indiciesCountTransparent = 0;
        uint32_t ssboIndex = -1;
        VramAllocator* vramAllocator = nullptr;
        BufferAllocation chunkAllocationOpaque{}, chunkAllocationTransparent{};
};

inline uint32_t create_vertex(int x, int y, int z, uint8_t TextureID, int Direction, int UVCoordinate, int AmbientOcclusion = 0) {
    /*
        x - 5 bits
        y - 5 bits
        z - 5 bits
        TextureID - 8 bits
        Direction - 3 bits
        UVCoordinate - 2bits
        AmbientOcclusion - 2 bits
    */
    return ((x & 0x1F) | ((y & 0x1F) << 5) | ((z & 0x1F) << 10) | ((TextureID & 0xFF) << 15) | ((Direction & 0x7) << 23) | ((UVCoordinate & 0x3) << 26)) | ((AmbientOcclusion & 0x3) << 28);
}
inline int calculateVertexAO(bool side1, bool side2, bool corner) {
    if (side1 && side2) return 3;
    return side1 + side2 + corner;
}

// One loaded column: its blocks and the meshes of its 16 sections.
class ChunkColumn{
    public:

        ChunkColumn(glm::ivec2 position, VramAllocator* vramAllocator);

        const glm::ivec2 position;
        ColumnBlocks blocks;
        Chunk chunks[WorldConfig::CHUNK_COLUMN_HEIGHT];
        int loadedChunks = 0; // sections received from the server

#ifdef DEBUG
        enum class ChunkDebugState {
            Unrequested,
            Requested,
            InMeshingQueue,
            Ready
        };
        std::atomic<ChunkDebugState> debugState{ChunkDebugState::Unrequested};
#endif
};

// All loaded columns by their (x, z) position.
using ColumnMap = ankerl::unordered_dense::map<glm::ivec2, std::unique_ptr<ChunkColumn>, IVec2Hash>;
