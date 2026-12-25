#pragma once
#include <Engine/Shaders.hpp>
#include <Entities/RemoteEntities.hpp>
#include <glad/glad.h>
#include <array>
#include <vector>

// Draws players, animals and monsters: six parts each, every one turning around its own joint. A part is
// one textured box, or a few that move together.
class EntityRenderer {
    public:

        void initialize();
        void clean();
        void draw(const std::vector<EntityPose>& poses) const;
        // Where a player holds an item: maps the cube from 0 to 1 into the right hand.
        static glm::mat4 getHandTransform(const EntityPose& pose, bool isFlat);

    private:

        // The order of partTransforms in vertexPlayer.glsl. The arms of an animal are its front legs.
        enum Part : int32_t { HEAD, TORSO, RIGHT_ARM, LEFT_ARM, RIGHT_LEG, LEFT_LEG, PART_COUNT };
        struct Model { GLuint skin = 0; GLsizei firstIndex = 0, indexCount = 0; };
        Model humanoid, ghoul, grazer, watcher, lamplighter, clucker, bristler, skitter, fish, settler;
        const Model& modelOf(EntityType type) const;
        void addHumanoidBoxes();
        void addGrazerBoxes();
        void addCluckerBoxes();
        void addBristlerBoxes();
        void addSkitterBoxes();
        void addFishBoxes();
        // The boxes added since the last model, with this skin
        Model finishModel(const char* skin);
        GLsizei finishedIndices = 0;
        static GLuint loadSkin(const char* path);
        struct Vertex {
            glm::vec3 position; // relative to the joint of its part, in blocks
            glm::vec2 texCoords;
            int32_t packed;     // (part << 3) | face
        };
        void addBox(Part part, glm::vec3 size, glm::vec3 origin, glm::vec2 uvOffset);
        static std::array<glm::mat4, PART_COUNT> poseParts(const EntityPose& pose);
        static glm::mat4 getBodyTransform(const EntityPose& pose);

        Shader shader;
        std::vector<Vertex> vertices;
        std::vector<uint16_t> indices;
        GLuint vertexArray = 0, vertexBuffer = 0, indexBuffer = 0;
};
