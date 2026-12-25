#include <Engine/ScreenBuffer.hpp>
#include <stdexcept>

void ScreenBuffer::initialize() {
    fadedShader.initialize("Shaders/vertexScreen.glsl", "Shaders/fragmentScreen.glsl");
    glCreateVertexArrays(1, &vertexArray);
}

void ScreenBuffer::clean() {
    deletePictures();
    glDeleteVertexArrays(1, &vertexArray);
}

void ScreenBuffer::deletePictures() {
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteTextures(1, &color);
    glDeleteTextures(1, &depth);
    framebuffer = color = depth = 0;
}

void ScreenBuffer::begin(int newWidth, int newHeight) {
    if (newWidth != width || newHeight != height || framebuffer == 0) {
        deletePictures();
        width = newWidth;
        height = newHeight;
        glCreateTextures(GL_TEXTURE_2D, 1, &color);
        glTextureStorage2D(color, 1, GL_RGBA8, width, height);
        glCreateTextures(GL_TEXTURE_2D, 1, &depth);
        glTextureStorage2D(depth, 1, GL_DEPTH_COMPONENT32F, width, height);
        glCreateFramebuffers(1, &framebuffer);
        glNamedFramebufferTexture(framebuffer, GL_COLOR_ATTACHMENT0, color, 0);
        glNamedFramebufferTexture(framebuffer, GL_DEPTH_ATTACHMENT, depth, 0);
        if (glCheckNamedFramebufferStatus(framebuffer, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) throw std::runtime_error("Screen buffer is incomplete.");
    }
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
}

void ScreenBuffer::present() {
    glBlitNamedFramebuffer(framebuffer, static_cast<GLuint>(target), 0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(target));
}

void ScreenBuffer::presentFaded(float seconds) {
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(target));
    fadedShader.use();
    fadedShader.setInt("picture", 0);
    fadedShader.setFloat("seconds", seconds);
    glBindTextureUnit(0, color);
    glBindVertexArray(vertexArray);
    glDisable(GL_DEPTH_TEST);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glEnable(GL_DEPTH_TEST);
}
