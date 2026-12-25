#pragma once
#include <glm/glm.hpp>
#include <cmath>

// A view without a far end and with a reversed depth: 1 right in front of the camera, 0 infinitely far
// away. A float has most of its precision near 0, and dividing by the distance takes most of it away far
// from the camera. Reversed, the two cancel out, so even mountains 1500 blocks away do not flicker.
// Needs glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE), GL_GREATER, a depth cleared to 0 and stored as float.
inline glm::mat4 reversedPerspective(float fieldOfViewRadians, float aspect, float nearest) {
    const float scale = 1.0f / std::tan(fieldOfViewRadians / 2.0f);
    glm::mat4 matrix(0.0f);
    matrix[0][0] = scale / aspect;
    matrix[1][1] = scale;
    matrix[2][3] = -1.0f;
    matrix[3][2] = nearest;
    return matrix;
}
