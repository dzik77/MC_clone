// A box with a visible point must never be culled, and boxes behind the camera must be.
#include "check.hpp"
#include <Engine/Frustum.hpp>
#include <Engine/Projection.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <random>

int main() {
    std::mt19937 random(11);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    const glm::mat4 projection = reversedPerspective(glm::radians(90.0f), 16.0f / 9.0f, 0.1f);
    int culled = 0, visible = 0;
    for (int round = 0; round < 20000; round++) {
        const glm::vec3 eye = (glm::vec3(unit(random), unit(random), unit(random)) - 0.5f) * 1000.0f;
        const glm::vec3 direction = glm::normalize(glm::vec3(unit(random), unit(random), unit(random)) - 0.5f);
        const glm::mat4 viewProjection = projection * glm::lookAt(eye, eye + direction, glm::vec3(0, 1, 0));
        const Frustum frustum(viewProjection);
        const glm::vec3 lowest = eye + (glm::vec3(unit(random), unit(random), unit(random)) - 0.5f) * 300.0f;
        const glm::vec3 size(16.0f, unit(random) < 0.5f ? 16.0f : 256.0f, 16.0f);

        bool hasVisiblePoint = false;
        for (int sample = 0; sample < 50 && !hasVisiblePoint; sample++) {
            const glm::vec4 clip = viewProjection * glm::vec4(lowest + size * glm::vec3(unit(random), unit(random), unit(random)), 1.0f);
            hasVisiblePoint = std::abs(clip.x) < clip.w && std::abs(clip.y) < clip.w && clip.z > 0.0f && clip.z < clip.w;
        }
        const bool isKept = frustum.mayContain(lowest, lowest + size);
        if (hasVisiblePoint) CHECK(isKept);
        hasVisiblePoint ? visible++ : 0;
        isKept ? 0 : culled++;
    }
    CHECK(visible > 1000);
    CHECK(culled > 10000); // otherwise it would "pass" by keeping everything
    return testResult();
}
