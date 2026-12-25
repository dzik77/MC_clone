#pragma once
#include <Engine/Engine.hpp>
#include <Engine/RangeAllocator.hpp>
#include <WorldGeneration/Chunk.hpp>
#include <WorldGeneration/ChunkMesher.hpp>
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <vector>

// Owns everything the terrain needs on the GPU and draws it.
//
// The faces of all sections share one storage buffer, 8 bytes per face. There are no vertices: the
// shader reads the face and works out its corners. Each frame a list of draw commands is written, one
// per visible section, and a single glMultiDrawElementsIndirect call draws them all. The shader finds
// the position of a section in a second storage buffer, using the command's baseInstance.
class WorldRenderer {
    public:

        void initialize(GLuint textureArray);
        void clean();

        size_t getGpuBufferBytes() const;

        // A column needs a slot in the position buffer for each section before it can be drawn.
        void addColumn(ChunkColumn& column);
        void removeColumn(ChunkColumn& column);

        // Copies a finished mesh to the GPU.
        void uploadMesh(Chunk& section, const SectionMesh& mesh);

        // Opaque blocks first, then water from far to near. The two calls of a frame belong together:
        // the first one picks the half of the command buffer that both of them use.
        void renderOpaque(const ColumnMap& columns, const std::vector<glm::ivec2>& offsets, glm::ivec2 center);
        void renderTransparent(const ColumnMap& columns, const std::vector<glm::ivec2>& offsets, glm::ivec2 center);

    private:

        static constexpr int MAX_SECTIONS = 150000;
        static constexpr size_t INITIAL_FACES = 1 << 20; // 8 MiB, doubles whenever it is full
        // The numbers of four corners per face have to fit into 16 bits. No section comes close: a
        // checkerboard of blocks, the worst case, has 12288 faces.
        static constexpr int MAX_FACES_PER_SECTION = 65536 / 4;

        void upload(FaceRange& range, const std::vector<Face>& faces);
        void growFaceBuffer();
        void addCommand(const Chunk& section, const FaceRange& range);
        void draw(int bufferSlot);

        GLuint textureArray = 0;
        GLuint vertexArray = 0; // has only the index buffer, no vertices

        GLuint faceBuffer = 0;
        RangeAllocator faceAllocator; // counts in faces

        // Two triangles for each of four corners, the same for every section
        GLuint indexBuffer = 0;

        GLuint positionBuffer = 0;
        glm::vec4* mappedPositions = nullptr;
        std::vector<int> freePositionSlots;

        std::vector<DrawElementsIndirectCommand> commands; // kept between frames to reuse its memory
        GLuint indirectCommandBuffer = 0;
        DrawElementsIndirectCommand* mappedIndirectCommands = nullptr;
        size_t indirectCommandBufferSize = 0;

        // The CPU writes one half of the command buffer while the GPU may still read the other.
        int currentFrame = 0;
        int currentBufferIndex = 0;
};
