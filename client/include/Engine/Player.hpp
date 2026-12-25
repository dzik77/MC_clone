#pragma once
#include <glm/glm.hpp>
#include <PlayerInput.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <PhysicsEngine.hpp>
#include <Engine/Camera.hpp>
#include <Engine/Networking.hpp>
#include <Entities/RemoteEntities.hpp>
#include <Game/PlayerState.hpp>
#include <algorithm>
#include <utility>
#include <vector>

// Something this player did with their hands, to be sent to the server.
struct HandAction {
    enum class Kind { START_DIGGING, BREAK, PLACE, ATTACK, USE_ITEM, USE_BUCKET, USE_BLOCK } kind;
    glm::ivec3 position{0};
    Block block = Block::AIR;
    EntityId target = 0;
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
        }

        Camera camera;

        void initialize(IWorldAccessor* worldAccessor) {
            this->worldAccessor = worldAccessor;
        }

        float getYaw() const { return Yaw; }
        float getPitch() const { return Pitch; }
        void setRotation(float yaw, float pitch);
        void MouseInput(float xoffset, float yoffset);

        glm::vec3 getPosition() const { return position; }
        glm::vec3 getVelocity() const { return velocity; }
        // Of the feet, between the last two ticks like the camera
        glm::vec3 getDrawnPosition() { return camera.getPosition() - EYE_OFFSET; }
        glm::vec3 getEyePosition() const { return position + EYE_OFFSET; }
        // Puts the player somewhere at once, without gliding there.
        void setPosition(glm::vec3 position);
        void restoreMotion(glm::vec3 velocity, bool onGround);

        // One tick of walking, jumping and falling.
        void move(uint8_t input);
        // A tick without moving. The camera must not go on gliding between two old positions.
        void standStill() { previousPosition = position; }
        // One tick of breaking and placing. Separate, because a replay after a correction repeats only the moves.
        // The entities are those that can be hit.
        void useHands(uint8_t input, PlayerState& state, const std::vector<EntityPose>& entities);
        std::vector<HandAction> takeActions() { return std::exchange(actions, {}); }
        void resetHands() { isDigging = false; }
        // How far the block in front is broken, 0 to 1
        float getDigProgress() const { return isDigging && digSeconds > 0.0f ? std::min(1.0f, digTicks / (60.0f * digSeconds)) : 0.0f; }
        glm::ivec3 getDigPosition() const { return digPosition; }
        // 1 right after an action, then falling to 0. Moves the hand.
        float getSwing() const { return swing; }

        SavedClientState getState(uint8_t input, bool wasSimulated) const { return {0, input, wasSimulated, Yaw, Pitch, position, velocity, onGround}; }

        // Places the camera between the last two ticks, 0 is the older one.
        void updateCamera(float progress) { camera.setPosition(glm::mix(previousPosition, position, progress) + EYE_OFFSET); }

    private:

        static constexpr glm::vec3 EYE_OFFSET{0.0f, PLAYER_EYE_HEIGHT, 0.0f};
        static constexpr float MOVEMENT_SPEED = 4.317f; // blocks per second
        static constexpr float JUMP_SPEED = 8.4f;
        static constexpr float MOUSE_SENSITIVITY = 0.1f;
        static constexpr int TICKS_BETWEEN_ACTIONS = 12; // while the button is held

        IWorldAccessor* worldAccessor = nullptr;
        std::vector<HandAction> actions;
        bool isPlaceHeld = false; // since the last tick
        int ticksUntilAction = 0;
        bool isDigging = false;
        glm::ivec3 digPosition{0};
        Item digTool = Item::NONE;
        int digTicks = 0;
        float digSeconds = 0.0f, swing = 0.0f;
        void breakBlock(glm::ivec3 position, PlayerState& state);
        void placeBlock(const RaycastResult& aim, PlayerState& state);

        glm::vec3 previousPosition{0.0f};
        glm::vec3 Front{0.0f, 0.0f, -1.0f}, Right{1.0f, 0.0f, 0.0f}; // horizontal, for walking
        float Yaw = -90.0f, Pitch = 0.0f;

};