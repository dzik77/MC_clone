#pragma once
#include <Item.hpp>
#include <glad/glad.h>
#include <imgui.h>
#include <vector>

// Pictures of items for the user interface. ImGui can only draw plain textures, so every layer of the
// texture array gets a view of its own; the pixels are not copied.
class ItemIcons {
    public:

        void initialize(GLuint textureArray);
        void clean();

        // Blocks are drawn as a small cube, everything else flat.
        void draw(ImDrawList* drawList, Item item, ImVec2 corner, float size) const;
        // With the number of items in the lower right corner
        void drawStack(ImDrawList* drawList, const ItemStack& stack, ImVec2 corner, float size) const;

    private:

        std::vector<GLuint> views; // by texture number, 0 is empty
};
