#pragma once
#include <Engine/Shaders.hpp>
#include <Entities/RemoteEntities.hpp>
#include <glad/glad.h>
#include <array>
#include <vector>

// Draws players: six textured boxes, each turning around its own joint.
class EntityRenderer {
    public:

        void initialize();
        void clean();
        void draw(const std::vector<EntityPose>& poses, const glm::mat4& projection, const glm::mat4& view) const;

    private:

        // The order of partTransforms in vertexPlayer.glsl
        enum Part : int32_t { HEAD, TORSO, RIGHT_ARM, LEFT_ARM, RIGHT_LEG, LEFT_LEG, PART_COUNT };
        struct Vertex {
            glm::vec3 position; // relative to the joint of its part, in blocks
            glm::vec2 texCoords;
            int32_t packed;     // (part << 3) | face
        };
        void addBox(Part part, glm::vec3 size, glm::vec3 origin, glm::vec2 uvOffset);
        static std::array<glm::mat4, PART_COUNT> poseParts(const EntityPose& pose);

        Shader shader;
        std::vector<Vertex> vertices;
        std::vector<uint16_t> indices;
        GLuint vertexArray = 0, vertexBuffer = 0, indexBuffer = 0, skin = 0;
};
