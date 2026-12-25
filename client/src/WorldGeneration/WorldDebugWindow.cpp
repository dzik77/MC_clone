// The chunk status map of debug builds: one square per column, coloured by how far it got.
#ifdef DEBUG
#include <WorldGeneration/World.hpp>
#include <algorithm>
#include <imgui.h>

void World::renderDebugWindow(glm::vec3 playerPosition) {

    struct Status { ImU32 color; const char* name; };
    static constexpr Status MISSING{IM_COL32(100, 100, 100, 255), "Not received"};
    static constexpr Status WAITING{IM_COL32(200, 200, 50, 255), "Waiting for its neighbours"};
    static constexpr Status MESHING{IM_COL32(200, 100, 50, 255), "Being meshed or uploaded"};
    static constexpr Status READY{IM_COL32(50, 200, 50, 255), "Ready"};

    constexpr float STEP = 12.0f, SQUARE = 10.0f;
    constexpr int RADIUS = WorldConfig::STREAM_RADIUS;
    const glm::ivec2 center = ChunkMath::columnOf(playerPosition);

    ImGui::Begin("Chunk Status");
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    for (int x = -RADIUS; x <= RADIUS; x++) {
        for (int z = -RADIUS; z <= RADIUS; z++) {
            if (x * x + z * z > RADIUS * RADIUS) continue;
            Status status = MISSING;
            auto it = columns.find(center + glm::ivec2(x, z));
            if (it != columns.end()) {
                const auto& chunks = it->second->chunks;
                const bool isReady = std::all_of(std::begin(chunks), std::end(chunks), [](const Chunk& chunk) { return chunk.isMeshGenerated; });
                status = isReady ? READY : it->second->isMeshRequested ? MESHING : WAITING;
            }
            const ImVec2 corner(origin.x + (x + RADIUS) * STEP, origin.y + (z + RADIUS) * STEP);
            const ImVec2 opposite(corner.x + SQUARE, corner.y + SQUARE);
            drawList->AddRectFilled(corner, opposite, status.color);
            if (x == 0 && z == 0) drawList->AddRect(corner, opposite, IM_COL32_WHITE, 0.0f, 0, 2.0f);
        }
    }
    ImGui::Dummy(ImVec2((2 * RADIUS + 1) * STEP, (2 * RADIUS + 1) * STEP));
    for (const Status& status : {MISSING, WAITING, MESHING, READY}) {
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(status.color), "%s", status.name);
    }
    ImGui::End();

}
#endif
