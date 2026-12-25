// The chunk status map of debug builds: one square per column, coloured by how far it got.
#ifdef DEBUG
#include <WorldGeneration/World.hpp>
#include <ChunkMath.hpp>
#include <imgui.h>

void World::renderDebugWindow(glm::vec3 playerPosition) {
    ImGui::Begin("Chunk Status");
    
    glm::ivec2 playerChunkPos(
        static_cast<int>(std::floor(playerPosition.x / WorldConfig::CHUNK_SIZE)),
        static_cast<int>(std::floor(playerPosition.z / WorldConfig::CHUNK_SIZE))
    );

    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    
    float quadSize = 10.0f;
    float spacing = 2.0f;
    
    for (int x = -renderDistance; x <= renderDistance; x++) {
        for (int z = -renderDistance; z <= renderDistance; z++) {
            glm::ivec2 chunkPos = playerChunkPos + glm::ivec2(x, z);
            
            ImU32 color = IM_COL32(50, 50, 50, 255);
            
            if (x*x + z*z <= renderDistance * renderDistance) {
                auto it = chunkColumn.find(chunkPos);
                if (it == chunkColumn.end()) {
                    color = IM_COL32(100, 100, 100, 255);
                } else {
                    auto& col = it->second;
                    switch (col->debugState.load()) {
                        case ChunkColumn::ChunkDebugState::Requested:
                            color = IM_COL32(200, 200, 50, 255);
                            break;
                        case ChunkColumn::ChunkDebugState::InMeshingQueue:
                            color = IM_COL32(200, 100, 50, 255);
                            break;
                        case ChunkColumn::ChunkDebugState::Ready:
                            color = IM_COL32(50, 200, 50, 255);
                            break;
                        default:
                            color = IM_COL32(100, 100, 100, 255);
                            break;
                    }
                }
            }
            
            float px = p.x + (x + renderDistance) * (quadSize + spacing);
            float py = p.y + (z + renderDistance) * (quadSize + spacing);
            draw_list->AddRectFilled(ImVec2(px, py), ImVec2(px + quadSize, py + quadSize), color);
            
            if (x == 0 && z == 0) {
                draw_list->AddRect(ImVec2(px, py), ImVec2(px + quadSize, py + quadSize), IM_COL32(255, 255, 255, 255), 0.0f, 0, 2.0f);
            }
        }
    }
    
    float totalSize = (renderDistance * 2 + 1) * (quadSize + spacing);
    ImGui::Dummy(ImVec2(totalSize, totalSize));
    
    ImGui::TextColored(ImVec4(100/255.f, 100/255.f, 100/255.f, 1.f), "Unrequested / Wait");
    ImGui::TextColored(ImVec4(200/255.f, 200/255.f, 50/255.f, 1.f), "Requested");
    ImGui::TextColored(ImVec4(200/255.f, 100/255.f, 50/255.f, 1.f), "In Meshing Queue");
    ImGui::TextColored(ImVec4(50/255.f, 200/255.f, 50/255.f, 1.f), "Ready");
    
    ImGui::End();
}
#endif
