#pragma once
#include <Biome.hpp>
#include <ColumnBlocks.hpp>
#include <Engine/RangeAllocator.hpp>
#include <ankerl/unordered_dense.h>
#include <glm/glm.hpp>
#include <hash.hpp>
#include <WorldGeneration/ChunkMesher.hpp>
#include <WorldGeneration/Face.hpp>
#include <array>
#include <memory>

// A piece of the face buffer on the GPU. Gives it back when destroyed.
struct FaceRange {
    FaceRange() = default;
    ~FaceRange() { release(); }
    FaceRange(const FaceRange&) = delete;
    FaceRange& operator=(const FaceRange&) = delete;

    void release() {
        if (capacity > 0) allocator->free(offset, capacity);
        capacity = count = 0;
    }

    RangeAllocator* allocator = nullptr;
    uint32_t offset = 0;
    uint32_t capacity = 0; // a little more than count, so that an edit usually fits
    uint32_t count = 0;    // faces to draw
    // Where the faces of each direction start. They are stored direction by direction, so that the
    // ones facing away from the camera can be left out.
    std::array<uint16_t, FACE_DIRECTIONS + 1> directionStarts{};
};

// The mesh of one 16x16x16 section.
struct Chunk {
    bool isMeshGenerated = false;
    int timeStamp = 0; // of the newest mesh, so that an older one arriving late is ignored
    int positionSlot = -1; // where the shader finds the position of the section
    FaceRange opaque, transparent;
};

// One loaded column: its blocks and the meshes of its sections.
struct ChunkColumn {
    explicit ChunkColumn(glm::ivec2 position) : position(position) {}

    const glm::ivec2 position;
    ColumnBlocks blocks;
    ColumnClimate climate;
    std::shared_ptr<const SkyHeights> skyHeights;
    uint32_t reachable = ~0u; // a bit for each section that can be seen from the camera through air
    // The exits of all sections, turned around for a fast search: passages[in][out] has a bit for each
    // section that one can look through from side `in` to side `out`.
    std::array<std::array<uint32_t, 6>, 6> passages = [] {
        std::array<std::array<uint32_t, 6>, 6> open;
        for (auto& sides : open) sides.fill(~0u);
        return open;
    }();
    Chunk chunks[WorldConfig::CHUNK_COLUMN_HEIGHT];
    int meshedSections = 0;
    bool isComplete() const { return meshedSections == WorldConfig::CHUNK_COLUMN_HEIGHT; }
    bool isMeshRequested = false; // a worker has or had the job for all of its sections
};

// All loaded columns by their (x, z) position.
using ColumnMap = ankerl::unordered_dense::map<glm::ivec2, std::unique_ptr<ChunkColumn>, IVec2Hash>;
