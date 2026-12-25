#include <Engine/Player.hpp>
#include <Engine/FixedTimestep.hpp>

void Player::setPosition(glm::vec3 position) {
    this->position = previousPosition = position;
    setBoundingBoxForPlayer(*this);
    updateCamera(1.0f);
}

void Player::restoreMotion(glm::vec3 velocity, bool onGround) {
    this->velocity = velocity;
    this->onGround = onGround;
}

void Player::setRotation(float yaw, float pitch) {
    Yaw = yaw;
    Pitch = glm::clamp(pitch, -89.0f, 89.0f);
    Front = glm::vec3(cos(glm::radians(Yaw)), 0.0f, sin(glm::radians(Yaw)));
    Right = glm::cross(Front, glm::vec3(0.0f, 1.0f, 0.0f));
    camera.updateAngles(Yaw, Pitch);
}

void Player::MouseInput(float xoffset, float yoffset) {
    setRotation(Yaw + xoffset * MOUSE_SENSITIVITY, Pitch + yoffset * MOUSE_SENSITIVITY);
}

void Player::move(uint8_t input) {

    glm::vec3 movement(0.0f);
    if (input & PlayerInput::FORWARD) movement += Front;
    if (input & PlayerInput::BACK) movement -= Front;
    if (input & PlayerInput::LEFT) movement -= Right;
    if (input & PlayerInput::RIGHT) movement += Right;
    if (glm::length(movement) > 0.0f) movement = glm::normalize(movement) * MOVEMENT_SPEED;
    if ((input & PlayerInput::JUMP) && onGround) velocity.y = JUMP_SPEED;
    velocity = glm::vec3(movement.x, velocity.y, movement.z);

    previousPosition = position;
    applyGravity(*this, FixedTimestep::TICK_SECONDS);
    updateEntity(*this, FixedTimestep::TICK_SECONDS, *worldAccessor);
    onGround = checkOnGround(*this, *worldAccessor);

}

void Player::useHands(uint8_t input) {

    if (!(input & (PlayerInput::BREAK | PlayerInput::PLACE))) {
        ticksUntilAction = 0; // a new click always counts at once
        return;
    }
    if (ticksUntilAction-- > 0) return;
    ticksUntilAction = TICKS_BETWEEN_ACTIONS - 1;

    const RaycastResult aim = raycast(getEyePosition(), camera.getFront(), PLAYER_REACH, *worldAccessor, RayStop::TARGETABLE);
    if (!aim.hit) return;
    if (input & PlayerInput::BREAK) {
        blockUpdates.push_back({glm::ivec3(aim.hitVoxel), Block::AIR});
    } else {
        const AABB placed{aim.placementVoxel, aim.placementVoxel + glm::vec3(1.0f)};
        if (placed.intersects(boundingBox)) return;
        blockUpdates.push_back({glm::ivec3(aim.placementVoxel), Block::STONE});
    }
    worldAccessor->updateBlock(blockUpdates.back().position, blockUpdates.back().block);

}
