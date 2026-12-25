#pragma once
#include <Engine/Shaders.hpp>
#include <glad/glad.h>

// The picture of the world is drawn here first and then copied to the window. Two reasons: a window has
// no depth buffer of floats, and the finished picture can still be changed as a whole.
class ScreenBuffer {
    public:

        void initialize();
        void clean();
        // Everything after this is drawn into the buffer, until present copies it to where it belongs.
        void begin(int width, int height);
        void present();
        // The same with film grain, faded colours and dark corners
        void presentFaded(float seconds);

    private:

        Shader fadedShader;
        GLuint vertexArray = 0;
        void deletePictures();
        GLuint framebuffer = 0, color = 0, depth = 0;
        GLint target = 0; // the window, or the picture of a test
        int width = 0, height = 0;
};
