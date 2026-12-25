#pragma once
#include <vector>
#include <filesystem>
#include <string>
#include <glad/glad.h>
#include <Engine/stb_image.h>

namespace fs = std::filesystem;

// All block textures in one OpenGL texture with a layer per image. The whole world can then be drawn
// without switching textures, and tiles do not bleed into each other like in an atlas.
class TextureArray{
    public:
        TextureArray() : texture(0) {};
        void clean(){
            if (texture != 0)
                glDeleteTextures(1, &texture);
            texture = 0;
        }
        void createTextureArray(const std::vector<fs::path> texturePaths, int tileWidth, int tileHeight);
        unsigned int texture = 0;
};