#pragma once
#include <Entities/RemoteEntities.hpp>
#include <IWorldAccesor.hpp>
#include <vector>

// Writes the name of each player above their head. Names fade with the distance and are hidden while
// blocks are in the way. Call between ImGui::NewFrame and ImGui::Render.
void drawNameTags(const std::vector<EntityPose>& poses, const glm::mat4& viewProjection, glm::vec3 cameraPosition, const IWorldAccessor& world);
