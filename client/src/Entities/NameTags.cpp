#include <Entities/NameTags.hpp>
#include <PhysicsEngine.hpp>
#include <algorithm>
#include <imgui.h>

void drawNameTags(const std::vector<EntityPose>& poses, const glm::mat4& viewProjection, glm::vec3 cameraPosition, const IWorldAccessor& world) {
    constexpr float FADE_START = 24.0f, FADE_END = 48.0f;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    ImDrawList* drawList = ImGui::GetBackgroundDrawList();
    for (const EntityPose& pose : poses) {
        if (pose.name.empty()) continue;
        const glm::vec3 anchor = pose.position + glm::vec3(0.0f, 2.05f, 0.0f);
        const float distance = glm::distance(anchor, cameraPosition);
        const float opacity = std::clamp((FADE_END - distance) / (FADE_END - FADE_START), 0.0f, 1.0f);
        if (opacity <= 0.0f || distance < 0.1f) continue;

        const glm::vec4 clip = viewProjection * glm::vec4(anchor, 1.0f);
        if (clip.w <= 0.0f) continue; // behind the camera
        // Hidden when the line from the camera to the face meets a block first
        const glm::vec3 toHead = pose.position + glm::vec3(0.0f, PLAYER_EYE_HEIGHT, 0.0f) - cameraPosition;
        const float headDistance = glm::length(toHead);
        if (headDistance > 0.5f && raycast(cameraPosition, toHead / headDistance, headDistance - 0.4f, world).hit) continue;

        const ImVec2 point((clip.x / clip.w * 0.5f + 0.5f) * screen.x, (0.5f - clip.y / clip.w * 0.5f) * screen.y);
        ImFont* font = ImGui::GetFont();
        const float size = std::clamp(26.0f - distance * 0.4f, 13.0f, 24.0f);
        const ImVec2 textSize = font->CalcTextSizeA(size, FLT_MAX, 0.0f, pose.name.c_str());
        const ImVec2 corner(point.x - textSize.x / 2, point.y - textSize.y);
        const int alpha = static_cast<int>(opacity * 255);
        drawList->AddRectFilled(ImVec2(corner.x - 5, corner.y - 2), ImVec2(corner.x + textSize.x + 5, corner.y + textSize.y + 2), IM_COL32(0, 0, 0, alpha * 2 / 5), 3.0f);
        drawList->AddText(font, size, corner, IM_COL32(255, 255, 255, alpha), pose.name.c_str());
    }
}
