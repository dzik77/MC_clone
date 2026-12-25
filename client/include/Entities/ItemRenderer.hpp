#pragma once
#include <Engine/Shaders.hpp>
#include <Item.hpp>
#include <glad/glad.h>
#include <glm/glm.hpp>

// Draws single blocks and items: in hands and on the ground. Also the frame around the block the
// player aims at, and how far it is broken.
class ItemRenderer {
    public:

        void initialize(GLuint textureArray);
        void clean();

        // In the hand of this player there is no fog in between.
        void begin(const glm::mat4& viewProjection, bool isInHand);
        // Fills the cube from (0, 0, 0) to (1, 1, 1) of the model space. The light is that of EntityPose.
        void draw(Item item, const glm::mat4& model, glm::vec2 light) const;

        void drawOutline(glm::vec3 block, float progress, const glm::mat4& viewProjection) const;

        // Items that are drawn as a flat picture and not as a small block
        static bool isFlat(Item item) { return !isBlockItem(item) || infoOf(blockOf(item)).shape != BlockShape::CUBE; }

    private:

        Shader shader, outlineShader;
        GLuint textureArray = 0, vertexArray = 0;
};
