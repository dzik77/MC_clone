#include <Engine/FreeCamera.hpp>

void FreeCamera::KeyboardInput(uint8_t input, float deltaTime) {
    float Velocity = MovementSpeed * deltaTime;
    if (input & PlayerInput::FORWARD) Position += Front * Velocity;
    if (input & PlayerInput::BACK) Position -= Front * Velocity;
    if (input & PlayerInput::LEFT) Position -= Right * Velocity;
    if (input & PlayerInput::RIGHT) Position += Right * Velocity;
    if (input & PlayerInput::JUMP) Position += WorldUp * Velocity;
    if (input & PlayerInput::DOWN) Position -= WorldUp * Velocity;
}

void FreeCamera::MouseInput(float xoffset, float yoffset) {
    xoffset *= MouseSensivity;
    yoffset *= MouseSensivity;

    Pitch += yoffset;
    Yaw += xoffset;

    if (Pitch > 89.0f)
        Pitch = 89.0f;
    if (Pitch < -89.0f)
        Pitch = -89.0f;

    updateVectors();
}

void FreeCamera::updateVectors() {
    Front.x = cos(glm::radians(Yaw)) * cos(glm::radians(Pitch)); 
    Front.y = sin(glm::radians(Pitch));
    Front.z = sin(glm::radians(Yaw)) * cos(glm::radians(Pitch)); 
    Front = glm::normalize(Front);
    Right = glm::normalize(glm::cross(Front, WorldUp));
    Up = glm::normalize(glm::cross(Right, Front));
}
