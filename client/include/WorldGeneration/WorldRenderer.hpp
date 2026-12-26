#pragma once
#include <Engine/Engine.hpp>
#include <Engine/VramAllocator.hpp>
#include <WorldGeneration/Chunk.hpp>
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <stack>
#include <vector>

// Owns everything the terrain needs on the GPU and draws it.
//
// All sections share one vertex buffer and one index buffer. Each frame a list of draw commands is
// written, one per visible section, and a single glMultiDrawElementsIndirect call draws them all.
// The shader finds the position of a section in a storage buffer, using the command's baseInstance.
class WorldRenderer {
    public:

        void initialize(GLuint textureArray);
        void clean();

        VramAllocator* getAllocator() { return &vramAllocator; }
        size_t getGpuBufferBytes() const;

        // A column needs a slot in the position buffer for each section before it can be drawn.
        void addColumn(ChunkColumn& column);
        void removeColumn(ChunkColumn& column);

        // Copies a finished mesh to the GPU. The caller holds the section's meshMutex.
        void uploadMesh(Chunk& section);

        // Opaque blocks first, then water from far to near. The two calls of a frame belong together:
        // the first one picks the half of the command buffer that both of them use.
        void renderOpaque(const ColumnMap& columns, const std::vector<glm::ivec2>& offsets, glm::ivec2 center);
        void renderTransparent(const ColumnMap& columns, const std::vector<glm::ivec2>& offsets, glm::ivec2 center);

    private:

        static constexpr int MAX_SECTIONS = 150000;

        void draw(const std::vector<DrawElementsIndirectCommand>& commands, int bufferSlot);
        void waitForFence(int bufferIndex);

        GLuint textureArray = 0;
        VramAllocator vramAllocator;
        GLuint globalVAO = 0;

        GLuint positionBuffer = 0;
        ChunkPosition* mappedPositions = nullptr;
        std::stack<int> freePositionSlots;

        GLuint indirectCommandBuffer = 0;
        DrawElementsIndirectCommand* mappedIndirectCommands = nullptr;
        size_t indirectCommandBufferSize = 0;

        // The CPU writes one half of the command buffer while the GPU may still read the other.
        int currentFrame = 0;
        int currentBufferIndex = 0;
        // One for each half: reached when the GPU has finished the frame that used it.
        GLsync fences[2] = {};
};
