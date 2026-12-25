#include <WorldGeneration/Chunk.hpp>
#include <glad/glad.h>
#include <cstring>

Chunk::Chunk() {
    vramAllocator = nullptr;
    chunkAllocationOpaque = {0, 0, 0, 0};
    chunkAllocationTransparent = {0, 0, 0, 0};
}
Chunk::Chunk(VramAllocator* vramAllocator) : vramAllocator(vramAllocator) {
    chunkAllocationOpaque = {0, 0, 0, 0};
    chunkAllocationTransparent = {0, 0, 0, 0};
}
Chunk::Chunk(Chunk&& other) noexcept 
    : verticesCountOpaque(other.verticesCountOpaque), indiciesCountOpaque(other.indiciesCountOpaque),
      verticesCountTransparent(other.verticesCountTransparent), indiciesCountTransparent(other.indiciesCountTransparent),
      ssboIndex(other.ssboIndex), vramAllocator(other.vramAllocator),
      chunkAllocationOpaque(other.chunkAllocationOpaque), chunkAllocationTransparent(other.chunkAllocationTransparent) {
    other.vramAllocator = nullptr;
    other.chunkAllocationOpaque = {0, 0, 0, 0};
    other.chunkAllocationTransparent = {0, 0, 0, 0};
    other.verticesCountOpaque = 0;
    other.indiciesCountOpaque = 0;
    other.verticesCountTransparent = 0;
    other.indiciesCountTransparent = 0;
}

Chunk& Chunk::operator=(Chunk&& other) noexcept {
    if (this != &other) {
        if (vramAllocator && (chunkAllocationOpaque.vertexCount > 0 || chunkAllocationOpaque.indexCount > 0)) {
            vramAllocator->free(chunkAllocationOpaque);
        }
        if (vramAllocator && (chunkAllocationTransparent.vertexCount > 0 || chunkAllocationTransparent.indexCount > 0)) {
            vramAllocator->free(chunkAllocationTransparent);
        }
        verticesCountOpaque = other.verticesCountOpaque;
        indiciesCountOpaque = other.indiciesCountOpaque;
        verticesCountTransparent = other.verticesCountTransparent;
        indiciesCountTransparent = other.indiciesCountTransparent;
        ssboIndex = other.ssboIndex;
        chunkAllocationOpaque = other.chunkAllocationOpaque;
        chunkAllocationTransparent = other.chunkAllocationTransparent;
        vramAllocator = other.vramAllocator;

        other.vramAllocator = nullptr;
        other.chunkAllocationOpaque = {0, 0, 0, 0};
        other.chunkAllocationTransparent = {0, 0, 0, 0};
        other.verticesCountOpaque = 0;
        other.indiciesCountOpaque = 0;
        other.verticesCountTransparent = 0;
        other.indiciesCountTransparent = 0;
    }
    return *this;
}

Chunk::~Chunk(){
    if (vramAllocator && (chunkAllocationOpaque.vertexCount > 0 || chunkAllocationOpaque.indexCount > 0)) {
        vramAllocator->free(chunkAllocationOpaque);
    }
    if (vramAllocator && (chunkAllocationTransparent.vertexCount > 0 || chunkAllocationTransparent.indexCount > 0)) {
        vramAllocator->free(chunkAllocationTransparent);
    }
}

void Chunk::init(VramAllocator *vramAllocator){
    this->vramAllocator = vramAllocator;
}

ChunkColumn::ChunkColumn(glm::vec2 position, VramAllocator* vramAllocator) 
    : position(position), vramAllocator(vramAllocator)
{
    std::memset(blocks, 0, sizeof(blocks));
    for (int i = 0; i < WorldConfig::CHUNK_COLUMN_HEIGHT; i++) {
        chunks[i].init(vramAllocator);
    }
}

ChunkColumn::~ChunkColumn()
{
}

ChunkColumn::ChunkColumn(ChunkColumn &&other) noexcept 
    : position(other.position) 
{
    std::memcpy(blocks, other.blocks, sizeof(blocks));
    for (int i = 0; i < WorldConfig::CHUNK_COLUMN_HEIGHT; i++) {
        chunks[i] = std::move(other.chunks[i]);
    }
}

ChunkColumn &ChunkColumn::operator=(ChunkColumn &&other) noexcept
{
    if (this != &other) {
        position = other.position;
        std::memcpy(blocks, other.blocks, sizeof(blocks));
        for (int i = 0; i < WorldConfig::CHUNK_COLUMN_HEIGHT; i++) {
            chunks[i] = std::move(other.chunks[i]);
        }
    }
    return *this;
}
