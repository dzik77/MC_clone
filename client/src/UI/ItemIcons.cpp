#include <UI/ItemIcons.hpp>
#include <Engine/Tints.hpp>
#include <Entities/ItemRenderer.hpp>
#include <string>

void ItemIcons::initialize(GLuint textureArray) {
    const int count = static_cast<int>(Texture::COUNT);
    views.assign(count, 0);
    glGenTextures(count - 1, views.data() + 1);
    for (int i = 1; i < count; i++) {
        glTextureView(views[i], GL_TEXTURE_2D, textureArray, GL_RGBA8, 0, 1, i - 1, 1);
        glTextureParameteri(views[i], GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTextureParameteri(views[i], GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
}

void ItemIcons::clean() {
    if (!views.empty()) glDeleteTextures(static_cast<GLsizei>(views.size() - 1), views.data() + 1);
    views.clear();
}

namespace {
    ImU32 tintOf(Texture texture, float shade) {
        glm::vec3 tint(1.0f);
        if (texture <= LAST_GRASS_TINTED) tint = texture == Texture::grass_side ? glm::vec3(0.8f, 0.85f, 0.7f) : DEFAULT_GRASS_TINT;
        else if (texture <= LAST_FOLIAGE_TINTED) tint = DEFAULT_FOLIAGE_TINT;
        tint *= shade * 255.0f;
        return IM_COL32(static_cast<int>(tint.r), static_cast<int>(tint.g), static_cast<int>(tint.b), 255);
    }
}

void ItemIcons::draw(ImDrawList* drawList, Item item, ImVec2 corner, float size) const {
    if (item == Item::NONE) return;
    auto view = [&](Texture texture) { return static_cast<ImTextureID>(views[static_cast<int>(texture)]); };
    auto at = [&](float x, float y) { return ImVec2(corner.x + x * size, corner.y + y * size); };
    // The images were loaded upside down for OpenGL, so v runs from 1 (top) to 0 (bottom).
    if (ItemRenderer::isFlat(item)) {
        const Texture texture = infoOf(item).texture;
        drawList->AddImage(view(texture), at(0.06f, 0.06f), at(0.94f, 0.94f), ImVec2(0, 1), ImVec2(1, 0), tintOf(texture, 1.0f));
        return;
    }
    const BlockInfo& block = infoOf(blockOf(item));
    const ImVec2 topLeft(0, 1), topRight(1, 1), bottomRight(1, 0), bottomLeft(0, 0);
    drawList->AddImageQuad(view(block.top), at(0.5f, 0.04f), at(0.93f, 0.26f), at(0.5f, 0.48f), at(0.07f, 0.26f), topLeft, topRight, bottomRight, bottomLeft, tintOf(block.top, 1.0f));
    drawList->AddImageQuad(view(block.side), at(0.07f, 0.26f), at(0.5f, 0.48f), at(0.5f, 0.97f), at(0.07f, 0.75f), topLeft, topRight, bottomRight, bottomLeft, tintOf(block.side, 0.8f));
    drawList->AddImageQuad(view(block.side), at(0.5f, 0.48f), at(0.93f, 0.26f), at(0.93f, 0.75f), at(0.5f, 0.97f), topLeft, topRight, bottomRight, bottomLeft, tintOf(block.side, 0.6f));
}

void ItemIcons::drawStack(ImDrawList* drawList, const ItemStack& stack, ImVec2 corner, float size) const {
    if (stack.isEmpty()) return;
    draw(drawList, stack.item, corner, size);
    if (stack.count < 2) return;
    const std::string text = std::to_string(stack.count);
    const float textSize = size * 0.42f;
    const ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(textSize, FLT_MAX, 0.0f, text.c_str());
    const ImVec2 position(corner.x + size - extent.x + 1.0f, corner.y + size - extent.y + 2.0f);
    drawList->AddText(ImGui::GetFont(), textSize, ImVec2(position.x + 1.5f, position.y + 1.5f), IM_COL32(0, 0, 0, 220), text.c_str());
    drawList->AddText(ImGui::GetFont(), textSize, position, IM_COL32_WHITE, text.c_str());
}
