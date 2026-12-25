#pragma once
#include <Engine/Engine.hpp>
#include <Engine/RangeAllocator.hpp>
#include <Engine/Shaders.hpp>
#include <FarTerrain.hpp>
#include <WorldGeneration/Chunk.hpp>
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <chrono>
#include <vector>

// Draws the land between the loaded columns and the horizon.
//
// The client decides which tiles it needs and asks the server for them. Large tiles come first and are
// replaced by four smaller ones only when all four are there, so there is never a hole. Below columns
// that are loaded, the shader leaves the coarse land out; a small map tells it which ones that are.
// So the land is there from the first second, and turns into real blocks as those arrive.
class FarTerrainRenderer {
    public:

        void initialize(GLuint textureArray, GLuint tintMap, GLuint indexBuffer);
        void clean();
        void clear(); // before entering another world

        bool isEnabled = true; // not every dimension has a horizon

        void addTile(const FarTerrain::Tile& tile);
        // Chooses the tiles to draw. Returns those the server should be asked for now.
        std::vector<FarTerrain::Id> update(glm::vec3 playerPosition);

        // Which columns around the center are drawn as real blocks: 0 not, 128 at the edge, 255 inside
        static constexpr int MAP_SIZE = 2 * WorldConfig::VIEW_RADIUS + 3;
        void setColumnMap(glm::ivec2 corner, const std::vector<uint8_t>& map);

        void draw(const glm::mat4& viewProjection, glm::vec3 cameraPosition, bool isCullingEnabled);

        bool isComplete() const { return !isEnabled || (missing == 0 && hasSelected); }
        std::string describe() const { return std::to_string(missing) + " missing, " + std::to_string(wanted.size()) + " wanted, " + std::to_string(requests.size()) + " asked for, " + std::to_string(tiles.size()) + " tiles, " + std::to_string(freeSlots.size()) + " free places"; }
        int getRepeats() const { return repeats; } // tiles that were sent although they were there
        size_t getTileCount() const { return tiles.size(); }
        uint64_t getFacesDrawn() const { return facesDrawn; }
        size_t getGpuBufferBytes() const { return allocator.getCapacity() * sizeof(glm::uvec2); }

    private:

        struct Tile {
            FaceRange faces;
            int slot = 0;
            int lowest = 0, highest = 0; // blocks
            uint64_t lastNeeded = 0;
        };
        using Clock = std::chrono::steady_clock;
        static constexpr size_t MOST_TILES = 1800;
        static constexpr size_t MOST_REQUESTS = 48; // on the way at the same time
        static constexpr int DIRECTIONS = 5;        // the four sides and up

        // Finds the tiles to draw below this one. False when some of its area could not be covered.
        bool select(FarTerrain::Id id, glm::vec2 place);
        void createMesh(const FarTerrain::Tile& tile, std::vector<glm::uvec2>& faces, FaceRange& range) const;
        void upload(Tile& tile, const std::vector<glm::uvec2>& faces);
        int repeats = 0;
        void removeOldTiles();
        void removeFarTiles(glm::vec2 player);
        static constexpr std::chrono::seconds PATIENCE{5};
        Clock::time_point lastArrival{}; // of any tile

        ankerl::unordered_dense::map<FarTerrain::Id, std::unique_ptr<Tile>, FarTerrain::IdHash> tiles;
        ankerl::unordered_dense::map<FarTerrain::Id, Clock::time_point, FarTerrain::IdHash> requests;
        std::vector<std::pair<FarTerrain::Id, Tile*>> chosen;
        std::vector<FarTerrain::Id> wanted;
        glm::ivec2 lastPlace{INT32_MAX};
        bool hasChanged = true, hasSelected = false;
        size_t missing = 0;
        uint64_t selection = 0;

        Shader shader;
        RangeAllocator allocator;
        std::vector<int> freeSlots;
        GLuint textureArray = 0, tintMap = 0, vertexArray = 0, faceBuffer = 0, tileBuffer = 0, commandBuffer = 0, columnMap = 0;
        glm::ivec2 mapCorner{0};
        std::vector<DrawElementsIndirectCommand> commands;
        uint64_t facesDrawn = 0;
};
