#pragma once
#include <Engine/Engine.hpp>
#include <Engine/RangeAllocator.hpp>
#include <FarTerrain.hpp>
#include <WorldGeneration/Chunk.hpp>
#include <WorldGeneration/ChunkMesher.hpp>
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <array>
#include <vector>

// Owns everything the terrain needs on the GPU and draws it.
//
// The faces of all sections share one storage buffer, 8 bytes per face. There are no vertices: the
// shader reads the face and works out its corners. Each frame a list of draw commands is written, one
// per visible section, and a single glMultiDrawElementsIndirect call draws them all. The shader finds
// the position of a section in a second storage buffer, using the command's baseInstance.
//
// The CPU works ahead of the GPU by up to FRAMES frames. Memory that both can reach directly therefore
// exists once per frame, and a fence tells when the GPU has finished with it.
class WorldRenderer {
    public:

        void initialize(GLuint textureArray);
        void clean();

        bool hasRoomForColumn() const { return freePositionSlots.size() >= WorldConfig::CHUNK_COLUMN_HEIGHT; }
        size_t getGpuBufferBytes() const;
        GLuint getIndexBuffer() const { return indexBuffer; }
        GLuint getTintMap() const { return tintMap; }
        // The same colours for a square of places, beginning at a multiple of eight blocks
        void setClimateArea(glm::ivec2 corner, const std::vector<FarTerrain::Tile::Climate>& climate);
        bool haveColumnsChanged = true; // a column was finished or removed

        // A column needs a slot in the position buffer for each section before it can be drawn.
        void addColumn(ChunkColumn& column);
        void removeColumn(ChunkColumn& column);
        // Colours for grass, leaves and water in this column
        void setClimate(glm::ivec2 column, const ColumnClimate& climate);

        // Copies a finished mesh to the GPU.
        void uploadMesh(ChunkColumn& column, int height, const SectionMesh& mesh);

        // Finds out which sections can be seen at all from where the camera is, whatever way it looks. Works
        // only when the camera has entered another section or a mesh has changed.
        void findReachable(const ColumnMap& columns, const std::vector<glm::ivec2>& offsets, glm::ivec2 center, glm::vec3 camera, bool isInsideRock);

        double getLongestSearch() const { return longestSearch; } // in milliseconds, for tests

        // Once per frame, in this order. The offsets are the columns in view, nearest first.
        void beginFrame(const ColumnMap& columns, const std::vector<glm::ivec2>& offsets, glm::ivec2 center,
                        const glm::mat4& viewProjection, glm::vec3 cameraPosition);
        void renderOpaque();
        void renderTransparent();
        void endFrame();

        bool isCullingEnabled = true; // tests switch it off to compare
        uint64_t getFacesDrawn() const { return facesDrawn; }

    private:

        static constexpr int MAX_SECTIONS = 260000; // twice the whole view: after a far teleport the old one is freed frames later
        static constexpr size_t INITIAL_FACES = 1 << 20; // 8 MiB, doubles whenever it is full
        // The numbers of four corners per face have to fit into 16 bits. No section comes close: a
        // checkerboard of blocks, the worst case, has 12288 faces.
        static constexpr int MAX_FACES_PER_SECTION = 65536 / 4;

        void upload(FaceRange& range, const std::vector<Face>& faces);
        void growFaceBuffer();
        using Commands = std::vector<DrawElementsIndirectCommand>;
        void addCommands(Commands& commands, const Chunk& section, const FaceRange& range, uint32_t visibleDirections);
        void draw(size_t first, size_t count);

        GLuint textureArray = 0;
        // Three layers with the colours of grass, leaves and water, one pixel for each 8x8 blocks. The map
        // repeats: a place far away uses the pixels of one that is out of sight by then. Reading between
        // the pixels lets the colours of two biomes flow into each other.
        static constexpr int TINT_MAP_SIZE = 512; // as in fragmentWorld.glsl
        GLuint tintMap = 0;
        GLuint vertexArray = 0; // has only the index buffer, no vertices

        GLuint faceBuffer = 0;
        RangeAllocator faceAllocator; // counts in faces

        // Two triangles for each of four corners, the same for every section
        GLuint indexBuffer = 0;

        GLuint positionBuffer = 0;
        glm::vec4* mappedPositions = nullptr;
        std::vector<int> freePositionSlots;

        struct Frame {
            GLsync fence = nullptr;
            GLuint commandBuffer = 0;
            DrawElementsIndirectCommand* mappedCommands = nullptr;
            size_t commandCapacity = 0;
            // Slots of columns that were removed after this frame was drawn. They can only be used again
            // when the GPU has finished it.
            std::vector<int> retiredPositionSlots;
        };
        static constexpr int FRAMES = 3;
        std::array<Frame, FRAMES> frames;
        int currentFrame = 0;

        // For findReachable
        glm::ivec4 lastSearch{INT32_MAX}; // section of the camera, and whether it is inside rock
        glm::ivec2 lastSearchCenter{INT32_MAX};
        bool haveExitsChanged = true;
        double longestSearch = 0.0;
        std::vector<ChunkColumn*> searchGrid;
        std::vector<std::array<uint32_t, 6>> searchEntered;

        // Only for the frame being built. Members, so that their memory is reused.
        std::vector<std::pair<const ChunkColumn*, uint32_t>> visibleColumns; // with a bit per visible section
        Commands opaqueCommands, transparentCommands;
        uint64_t facesDrawn = 0;
};
