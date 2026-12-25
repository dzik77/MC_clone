#pragma once
#include <Block.hpp>
#include <Dimension.hpp>
#include <Engine/Shaders.hpp>
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <random>
#include <vector>

class World;

// Small things that fly around for a moment: pieces of a broken block, smoke and flames of torches,
// sparks of lava, drops of water, dust in the air of the quiet places. Only the client knows about them,
// nothing in the game depends on them.
//
// They move 60 times per second like everything else and are drawn between two of these steps, all with
// one call: the shader turns every entry of a buffer into a small square that faces the camera.
class Particles {
    public:

        void initialize(GLuint textureArray);
        void clean();
        void clear() { all.clear(); }

        void addBrokenBlock(glm::ivec3 position, Block block, World& world);
        // A few pieces from the side of a block that somebody works on
        void addDigging(glm::ivec3 position, Block block, glm::vec3 eyes, World& world);
        void addSplash(glm::vec3 position, float speed, World& world);

        // One step. Also looks for torches and lava around the player.
        void tick(glm::vec3 player, DimensionId dimension, World& world);
        // How much time has passed since the last step, 0 to 1
        void draw(float partOfTick);
        size_t getCount() const { return all.size(); }

    private:

        static constexpr size_t MOST = 4000;
        struct Particle {
            glm::vec3 position, lastPosition, velocity;
            glm::vec3 color;
            glm::vec2 piece{0.0f};       // corner of the piece of the texture, 0 to 1
            glm::vec2 light{1.0f, 0.0f}; // like in EntityPose, measured once
            int layer = -1;              // of the texture, -1 for a plain colour
            float size, gravity, drag = 0.98f;
            int age = 0, life;
            bool isSolid = true;         // stops at blocks
        };
        struct Drawn { glm::vec4 place, color, piece, light; }; // the same as in vertexParticle.glsl

        void add(Particle particle, World& world);
        Particle pieceOf(glm::ivec3 position, Block block, World& world);
        void lookAround(glm::vec3 player, DimensionId dimension, World& world);
        float randomFloat() { return static_cast<float>(random() >> 7) / 16777216.0f; } // it has 31 bits
        glm::vec3 randomVector() { return {randomFloat() * 2.0f - 1.0f, randomFloat() * 2.0f - 1.0f, randomFloat() * 2.0f - 1.0f}; }

        std::vector<Particle> all;
        std::vector<Drawn> drawn;
        std::minstd_rand random{7}; // the same every time, so tests see the same
        Shader shader;
        GLuint buffer = 0, vertexArray = 0, textureArray = 0;
};
