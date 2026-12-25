#include <Entities/ItemRenderer.hpp>
#include <Engine/Tints.hpp>
#include <algorithm>

void ItemRenderer::initialize(GLuint textureArray) {
    this->textureArray = textureArray;
    shader.initialize("Shaders/vertexItem.glsl", "Shaders/fragmentItem.glsl");
    outlineShader.initialize("Shaders/vertexOutline.glsl", "Shaders/fragmentOutline.glsl");
    glCreateVertexArrays(1, &vertexArray); // OpenGL wants one, even without vertex data
}

void ItemRenderer::clean() {
    glDeleteVertexArrays(1, &vertexArray);
}

void ItemRenderer::begin(const glm::mat4& viewProjection, bool isInHand) {
    shader.use();
    setTints(shader);
    shader.setInt("textureArray", 0);
    shader.setBool("isInHand", isInHand);
    shader.setMat4("camera", viewProjection);
    glBindTextureUnit(0, textureArray);
    glBindVertexArray(vertexArray);
}

void ItemRenderer::draw(Item item, const glm::mat4& model, glm::vec2 light) const {
    const bool flat = isFlat(item);
    glm::ivec3 layers(static_cast<int>(infoOf(item).texture));
    if (!flat) {
        const BlockInfo& block = infoOf(blockOf(item));
        layers = {static_cast<int>(block.side), static_cast<int>(block.top), static_cast<int>(block.bottom)};
    }
    shader.setMat4("model", model);
    // A torch or lamp is as bright as itself wherever it is.
    if (isBlockItem(item)) light.y = std::max(light.y, infoOf(blockOf(item)).light / 15.0f);
    shader.setVec2("light", light);
    shader.setIVec3("layers", layers);
    shader.setBool("isFlat", flat);
    glDrawArrays(GL_TRIANGLES, 0, flat ? 12 : 36);
}

void ItemRenderer::drawOutline(glm::vec3 block, float progress, const glm::mat4& viewProjection) const {
    outlineShader.use();
    outlineShader.setMat4("viewProjection", viewProjection);
    outlineShader.setVec3("block", block);
    outlineShader.setFloat("progress", progress);
    glBindVertexArray(vertexArray);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (progress > 0.0f) {
        outlineShader.setBool("isSolid", true);
        glDrawArrays(GL_TRIANGLES, 0, 36);
    }
    outlineShader.setBool("isSolid", false);
    glDrawArrays(GL_LINES, 0, 24);
    glDisable(GL_BLEND);
}
