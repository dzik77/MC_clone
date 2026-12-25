#pragma once
#include <Dimension.hpp>
#include <Entities/RemoteEntities.hpp>
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <imgui.h>
#include <array>
#include <climits>
#include <memory>
#include <vector>

class World;
struct SkyHeights;

// The land around the player from above, one pixel for each block, north at the top.
//
// The picture is 256 pixels wide and wraps around: the block at x is always in pixel x mod 256. So nothing has to be
// moved when the player walks, only the columns that come into reach are painted over the ones left behind.
class Minimap {
    public:

        enum Size { OFF, SMALL, LARGE };

        void initialize(GLuint textureArray); // of the blocks, for their colours
        void clean();
        // Forgets the picture, for another world.
        void clear() { squares = {}; }
        // Once per tick. Paints what is new or has changed.
        void update(const World& world, glm::vec3 player, DimensionId dimension);
        void draw(ImDrawList* drawList, Size size, float scale, glm::vec3 player, float yaw, const std::vector<EntityPose>& entities) const;

        // For tests
        uint32_t colorAt(const World& world, int x, int z) const;
        uint32_t readPixel(int x, int z) const;

    private:

        static constexpr int WIDTH = 256, COLUMNS = WIDTH / 16;
        static constexpr int PAINTED_PER_TICK = 6;

        // One column of the picture
        struct Square {
            glm::ivec2 column{INT32_MAX};
            std::shared_ptr<const SkyHeights> heights; // when it was painted. An edit makes new ones.
            bool isEdgeOld = false;                    // the column north or west of it has changed, and with it a slope
        };
        void paint(const World& world, glm::ivec2 column);
        static int slotOf(glm::ivec2 column) { return (column.y & (COLUMNS - 1)) * COLUMNS + (column.x & (COLUMNS - 1)); }

        GLuint texture = 0;
        std::vector<glm::vec3> colors; // the average of each texture
        std::array<Square, COLUMNS * COLUMNS> squares;
        DimensionId shownDimension = Dimension::NORMAL;
};
