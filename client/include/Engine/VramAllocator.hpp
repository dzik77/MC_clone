#pragma once

#include <cstddef>
#include <cstdint>
#include <glad/glad.h>
#include <set>
#include <stdexcept>
#include <cstring>

struct VramBlock {
    std::size_t offset;
    std::size_t size;
};
struct CompareBlockByOffset {
    bool operator()(const VramBlock& a, const VramBlock& b) const {
        return a.offset < b.offset;
    }
};
struct CompareBlockBySize {
    bool operator()(const VramBlock& a, const VramBlock& b) const {
        return (a.size < b.size) || (a.size == b.size && a.offset < b.offset);
    }
};

struct BufferAllocation {
    std::size_t vertexBlocks;
    std::size_t indexBlocks;
    std::size_t vertexCount;
    std::size_t indexCount;
};

// Every allocation gets room for this many extra blocks, so that placing a block usually fits
// into the piece the section already has.
constexpr std::size_t BLOCKS_FAT_ALLOCATION = 45;
constexpr std::size_t VERTEX_FAT_ALLOCATION = BLOCKS_FAT_ALLOCATION * 6 * 4;
constexpr std::size_t INDEX_FAT_ALLOCATION = BLOCKS_FAT_ALLOCATION * 6 * 4;

// Hands out pieces of one large vertex buffer and one large index buffer.
//
// Free pieces are kept in two sorted sets: by size, to find the smallest one that fits, and by
// offset, to find the neighbours to merge with when a piece is given back.
class VramAllocator{
    public:
        VramAllocator() {}
        VramAllocator(std::size_t MAX_VERTICES, std::size_t MAX_INDICES);
        ~VramAllocator();

        void initialize(std::size_t MAX_VERTICES, std::size_t MAX_INDICES);
        void clean();

        BufferAllocation allocate(std::size_t vertexCount, std::size_t indexCount);
        void free(const BufferAllocation& allocation);

        BufferAllocation reallocate(const BufferAllocation& oldAllocation, std::size_t newVertexCount, std::size_t newIndexCount);

        GLuint getVertexBufferID() const { return VBO; }
        GLuint getIndexBufferID() const { return EBO; }
        std::size_t getTotalBytes() const { return VBOSize + EBOSize; }

    private:

        std::size_t VBOSize, EBOSize;
        GLuint VBO, EBO;
        std::set<VramBlock, CompareBlockBySize> freeVertexBlocks, freeIndexBlocks;
        std::set<VramBlock, CompareBlockByOffset> freeVertexBlocksOffset, freeIndexBlocksOffset;
    
};