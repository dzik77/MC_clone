#pragma once
#include <glm/glm.hpp>
#include <PlayerInput.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <PhysicsEngine.hpp>
#include <Engine/Camera.hpp>
#include <Engine/Networking.hpp>
#include <glad/glad.h>
#include <utility>
#include <vector>

// A block this player broke or placed, to be sent to the server.
struct BlockUpdate{
    glm::ivec3 position;
    Block block;
};

// The player at this computer: movement, breaking and placing blocks, camera and body.
//
// Moves happen in ticks of a fixed length. The camera is drawn between the last two positions, so that
// it glides at any frame rate.
class Player : Entity {

    public:

        Player() : Entity() {
            setPosition(glm::vec3(0.0f, 80.0f, 0.0f));
            setRotation(-90.0f, 0.0f);
            mesh = Mesh::buildHumanoid();
        }

        Camera camera;

        void initialize(IWorldAccessor* worldAccessor) {
            this->worldAccessor = worldAccessor;
            mesh.create();
        }

        float getYaw() const { return Yaw; }
        float getPitch() const { return Pitch; }
        void setRotation(float yaw, float pitch);
        void MouseInput(float xoffset, float yoffset);

        glm::vec3 getPosition() const { return position; }
        glm::vec3 getEyePosition() const { return position + EYE_OFFSET; }
        // Puts the player somewhere at once, without gliding there.
        void setPosition(glm::vec3 position);
        void restoreMotion(glm::vec3 velocity, bool onGround);

        // One tick of walking, jumping and falling.
        void move(uint8_t input);
        // A tick without moving. The camera must not go on gliding between two old positions.
        void standStill() { previousPosition = position; }
        // One tick of breaking and placing. Separate, because a replay after a correction repeats only the moves.
        void useHands(uint8_t input);
        std::vector<BlockUpdate> takeBlockUpdates() { return std::exchange(blockUpdates, {}); }

        SavedClientState getState(uint8_t input, bool wasSimulated) const { return {0, input, wasSimulated, Yaw, Pitch, position, velocity, onGround}; }

        // Places the camera between the last two ticks, 0 is the older one.
        void updateCamera(float progress) { camera.setPosition(glm::mix(previousPosition, position, progress) + EYE_OFFSET); }

        struct Vertex {
            glm::vec3 position;
            glm::vec2 texCoords;
            int32_t packed; // (partID << 3) | faceID)
        };
        enum class BodyPart : int32_t {
            // Same order as the partTransforms array in the player shader
            Head = 0, Torso, RightArm, LeftArm, RightLeg, LeftLeg, Count
        };
        struct Mesh {
            std::vector<Vertex> vertices;
            std::vector<uint16_t> indices;
            GLuint VAO = 0, VBO = 0, EBO = 0;

            void create();
            void render();
            void destroy();

            static constexpr float TEX_SIZE  = 64.0f;  // skin is 64x64
            static constexpr float PX_PER_M  = 16.0f;  // 16 pixels per block

            // size    : box dimensions in pixels (w, h, d)
            // origin  : min corner relative to this part's pivot, in pixels
            // uvOffset: top-left of this box's region in the skin, in pixels
            // inflate : 0.0 for base layer, 0.5 for hat/jacket overlay
            void addBox(BodyPart part, glm::vec3 size, glm::vec3 origin,
                        glm::vec2 uvOffset, float inflate = 0.0f);

            static Mesh buildHumanoid(bool withOverlay = false);
        };
                
        Mesh mesh;

    private:

        static constexpr glm::vec3 EYE_OFFSET{0.0f, 1.62f, 0.0f};
        static constexpr float REACH = 5.0f;
        static constexpr float MOVEMENT_SPEED = 4.317f; // blocks per second
        static constexpr float JUMP_SPEED = 8.4f;
        static constexpr float MOUSE_SENSITIVITY = 0.1f;
        static constexpr int TICKS_BETWEEN_ACTIONS = 12; // while the button is held

        IWorldAccessor* worldAccessor = nullptr;
        std::vector<BlockUpdate> blockUpdates;
        int ticksUntilAction = 0;

        glm::vec3 previousPosition{0.0f};
        glm::vec3 Front{0.0f, 0.0f, -1.0f}, Right{1.0f, 0.0f, 0.0f}; // horizontal, for walking
        float Yaw = -90.0f, Pitch = 0.0f;

};