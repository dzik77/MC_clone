#include <Entities/EntityRenderer.hpp>
#include <Engine/stb_image.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>

namespace {
    constexpr float SKIN_SIZE = 64.0f;
    constexpr float PIXELS_PER_BLOCK = 16.0f;
    constexpr float MODEL_SCALE = 1.8f / 2.0f; // 32 pixels high, but a player is 1.8 blocks tall

    // The joints in pixels above the feet
    constexpr glm::vec3 NECK(0, 24, 0), SHOULDER(6, 22, 0), HIP(2, 12, 0);
    constexpr glm::vec3 MIRROR(-1, 1, 1);
    constexpr glm::vec3 ANIMAL_NECK(0, 16, 7), FRONT_LEG(3, 9, 6), BACK_LEG(3, 9, -6);
}

void EntityRenderer::initialize() {

    shader.initialize("Shaders/vertexPlayer.glsl", "Shaders/fragmentPlayer.glsl");

    addHumanoidBoxes();
    humanoid.indexCount = static_cast<GLsizei>(indices.size());
    addGrazerBoxes();
    grazer.firstIndex = humanoid.indexCount;
    grazer.indexCount = static_cast<GLsizei>(indices.size()) - grazer.firstIndex;
    ghoul = watcher = lamplighter = humanoid;
    watcher.skin = loadSkin("textures/skin_watcher.png");
    lamplighter.skin = loadSkin("textures/skin_lamplighter.png");
    humanoid.skin = loadSkin("textures/skin_player.png");
    ghoul.skin = loadSkin("textures/skin_ghoul.png");
    grazer.skin = loadSkin("textures/skin_grazer.png");

    glCreateVertexArrays(1, &vertexArray);
    glCreateBuffers(1, &vertexBuffer);
    glCreateBuffers(1, &indexBuffer);
    glNamedBufferStorage(vertexBuffer, vertices.size() * sizeof(Vertex), vertices.data(), 0);
    glNamedBufferStorage(indexBuffer, indices.size() * sizeof(uint16_t), indices.data(), 0);
    glVertexArrayVertexBuffer(vertexArray, 0, vertexBuffer, 0, sizeof(Vertex));
    glVertexArrayElementBuffer(vertexArray, indexBuffer);
    for (GLuint attribute = 0; attribute < 3; attribute++) {
        glEnableVertexArrayAttrib(vertexArray, attribute);
        glVertexArrayAttribBinding(vertexArray, attribute, 0);
    }
    glVertexArrayAttribFormat(vertexArray, 0, 3, GL_FLOAT, GL_FALSE, offsetof(Vertex, position));
    glVertexArrayAttribFormat(vertexArray, 1, 2, GL_FLOAT, GL_FALSE, offsetof(Vertex, texCoords));
    glVertexArrayAttribIFormat(vertexArray, 2, 1, GL_INT, offsetof(Vertex, packed));

}

GLuint EntityRenderer::loadSkin(const char* path) {
    // The texture coordinates count from the top, so this image is not flipped like the block textures.
    stbi_set_flip_vertically_on_load(false);
    int width, height, channels;
    unsigned char* pixels = stbi_load(path, &width, &height, &channels, STBI_rgb_alpha);
    stbi_set_flip_vertically_on_load(true);
    if (!pixels) throw std::runtime_error(std::string("Failed to load texture: ") + path);
    GLuint skin;
    glCreateTextures(GL_TEXTURE_2D, 1, &skin);
    glTextureStorage2D(skin, 1, GL_RGBA8, width, height);
    glTextureSubImage2D(skin, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glTextureParameteri(skin, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(skin, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    stbi_image_free(pixels);
    return skin;
}

// Boxes in pixels, measured from their joint: size, corner, place in the skin. Models look towards +z.
void EntityRenderer::addHumanoidBoxes() {
    addBox(HEAD,      {8, 8, 8},  {-4, 0, -4},   {0, 0});
    addBox(TORSO,     {8, 12, 4}, {-4, 12, -2},  {16, 16});
    addBox(RIGHT_ARM, {4, 12, 4}, {-2, -10, -2}, {40, 16});
    addBox(LEFT_ARM,  {4, 12, 4}, {-2, -10, -2}, {32, 48});
    addBox(RIGHT_LEG, {4, 12, 4}, {-2, -12, -2}, {0, 16});
    addBox(LEFT_LEG,  {4, 12, 4}, {-2, -12, -2}, {16, 48});
}

void EntityRenderer::addGrazerBoxes() {
    addBox(HEAD,  {6, 6, 7},    {-3, -3, 0},  {0, 0});
    addBox(TORSO, {10, 10, 16}, {-5, 8, -8},  {0, 14});
    for (Part leg : {RIGHT_ARM, LEFT_ARM, RIGHT_LEG, LEFT_LEG}) addBox(leg, {3, 9, 3}, {-1.5f, -9, -1.5f}, {28, 0});
}

void EntityRenderer::clean() {
    glDeleteVertexArrays(1, &vertexArray);
    glDeleteBuffers(1, &vertexBuffer);
    glDeleteBuffers(1, &indexBuffer);
    for (const Model& model : {humanoid, ghoul, grazer, watcher, lamplighter}) glDeleteTextures(1, &model.skin);
}

void EntityRenderer::addBox(Part part, glm::vec3 size, glm::vec3 origin, glm::vec2 uvOffset) {
    const float w = size.x, h = size.y, d = size.z;
    const float u = uvOffset.x, v = uvOffset.y;

    const glm::vec3 mn = origin / PIXELS_PER_BLOCK;
    const glm::vec3 mx = (origin + size) / PIXELS_PER_BLOCK;

    // Face order must match FACE_NORMALS in vertexPlayer.glsl:
    // 0:+X  1:-X  2:+Y  3:-Y  4:+Z  5:-Z
    // Corners are CCW seen from outside: bottom-left, bottom-right, top-right, top-left
    const glm::vec3 corners[6][4] = {
        {{mx.x,mn.y,mx.z},{mx.x,mn.y,mn.z},{mx.x,mx.y,mn.z},{mx.x,mx.y,mx.z}},
        {{mn.x,mn.y,mn.z},{mn.x,mn.y,mx.z},{mn.x,mx.y,mx.z},{mn.x,mx.y,mn.z}},
        {{mn.x,mx.y,mx.z},{mx.x,mx.y,mx.z},{mx.x,mx.y,mn.z},{mn.x,mx.y,mn.z}},
        {{mn.x,mn.y,mn.z},{mx.x,mn.y,mn.z},{mx.x,mn.y,mx.z},{mn.x,mn.y,mx.z}},
        {{mn.x,mn.y,mx.z},{mx.x,mn.y,mx.z},{mx.x,mx.y,mx.z},{mn.x,mx.y,mx.z}},
        {{mx.x,mn.y,mn.z},{mn.x,mn.y,mn.z},{mn.x,mx.y,mn.z},{mx.x,mx.y,mn.z}},
    };

    // Atlas rect per face: {x, y, width, height} in pixels, y measured from the top
    const glm::vec4 rects[6] = {
        { u,             v + d, d, h },
        { u + d + w,     v + d, d, h },
        { u + d,         v,     w, d },
        { u + d + w,     v,     w, d },
        { u + d,         v + d, w, h },
        { u + d + w + d, v + d, w, h },
    };

    for (int f = 0; f < 6; ++f) {
        const float u0 =  rects[f].x                / SKIN_SIZE;
        const float u1 = (rects[f].x + rects[f].z)  / SKIN_SIZE;
        const float v0 =  rects[f].y                / SKIN_SIZE;
        const float v1 = (rects[f].y + rects[f].w)  / SKIN_SIZE;

        const glm::vec2 uvs[4] = {{u0,v1},{u1,v1},{u1,v0},{u0,v0}};

        const uint16_t base = static_cast<uint16_t>(vertices.size());
        const int32_t  packed = (part << 3) | f;

        for (int i = 0; i < 4; ++i)
            vertices.push_back({ corners[f][i], uvs[i], packed });

        indices.insert(indices.end(), {
            base, static_cast<uint16_t>(base + 1), static_cast<uint16_t>(base + 2),
            base, static_cast<uint16_t>(base + 2), static_cast<uint16_t>(base + 3)
        });
    }
}

std::array<glm::mat4, EntityRenderer::PART_COUNT> EntityRenderer::poseParts(const EntityPose& pose) {
    auto joint = [](glm::vec3 pixels) { return glm::translate(glm::mat4(1.0f), pixels / PIXELS_PER_BLOCK); };
    auto swing = [](float angle) { return glm::rotate(glm::mat4(1.0f), angle, glm::vec3(1, 0, 0)); };
    // Arms and legs on the same side move in opposite directions.
    const float angle = std::sin(pose.walkPhase) * pose.walkAmount * 0.8f;
    const float idle = std::sin(pose.walkPhase * 0.3f) * 0.02f;

    std::array<glm::mat4, PART_COUNT> parts;
    if (pose.type == EntityType::GRAZER) {
        // Opposite legs move together.
        parts[HEAD] = joint(ANIMAL_NECK) * glm::rotate(glm::mat4(1.0f), glm::radians(pose.bodyYaw - pose.headYaw), glm::vec3(0, 1, 0)) * swing(-glm::radians(pose.headPitch));
        parts[TORSO] = glm::mat4(1.0f);
        parts[RIGHT_ARM] = joint(FRONT_LEG * MIRROR) * swing(angle);
        parts[LEFT_ARM] = joint(FRONT_LEG) * swing(-angle);
        parts[RIGHT_LEG] = joint(BACK_LEG * MIRROR) * swing(-angle);
        parts[LEFT_LEG] = joint(BACK_LEG) * swing(angle);
        return parts;
    }
    parts[HEAD] = joint(NECK) * glm::rotate(glm::mat4(1.0f), glm::radians(pose.bodyYaw - pose.headYaw), glm::vec3(0, 1, 0)) * swing(-glm::radians(pose.headPitch));
    parts[TORSO] = glm::mat4(1.0f);
    parts[RIGHT_ARM] = joint(SHOULDER * MIRROR) * swing(angle + idle);
    parts[LEFT_ARM] = joint(SHOULDER) * swing(-angle - idle);
    if (pose.type == EntityType::GHOUL) { // reaches forward
        parts[RIGHT_ARM] = joint(SHOULDER * MIRROR) * swing(-1.4f + idle * 3.0f + angle * 0.15f);
        parts[LEFT_ARM] = joint(SHOULDER) * swing(-1.3f - idle * 3.0f - angle * 0.15f);
    } else if (pose.heldItem != Item::NONE) {
        parts[RIGHT_ARM] = joint(SHOULDER * MIRROR) * swing(angle * 0.6f + idle - 0.3f);
    }
    parts[RIGHT_LEG] = joint(HIP * MIRROR) * swing(-angle);
    parts[LEFT_LEG] = joint(HIP) * swing(angle);
    return parts;
}

glm::mat4 EntityRenderer::getBodyTransform(const EntityPose& pose) {
    // A yaw of 0 looks towards +x, the model towards +z.
    glm::mat4 model = glm::translate(glm::mat4(1.0f), pose.position);
    model = glm::rotate(model, glm::radians(90.0f - pose.bodyYaw), glm::vec3(0, 1, 0));
    if (pose.type == EntityType::GRAZER) return model;
    // The strangers have the shape of people, but not their proportions.
    if (pose.type == EntityType::WATCHER) return glm::scale(model, glm::vec3(0.72f, 1.35f, 0.72f));
    if (pose.type == EntityType::LAMPLIGHTER) return glm::scale(model, glm::vec3(0.95f, 1.45f, 0.8f));
    return glm::scale(model, glm::vec3(MODEL_SCALE));
}

glm::mat4 EntityRenderer::getHandTransform(const EntityPose& pose, bool isFlat) {
    glm::mat4 hand = getBodyTransform(pose) * poseParts(pose)[RIGHT_ARM];
    hand = glm::translate(hand, glm::vec3(0.0f, -9.0f, 1.0f) / PIXELS_PER_BLOCK);
    if (!isFlat) return glm::translate(glm::scale(hand, glm::vec3(0.36f)), glm::vec3(-0.5f, -0.6f, 0.0f));
    // The lower left corner of the picture is the handle. It lies in the hand, the rest points forward.
    hand = glm::rotate(hand, glm::radians(-90.0f), glm::vec3(0, 1, 0));
    return glm::translate(glm::scale(hand, glm::vec3(0.8f)), glm::vec3(-0.15f, -0.2f, -0.5f));
}

const EntityRenderer::Model& EntityRenderer::modelOf(EntityType type) const {
    switch (type) {
        case EntityType::GRAZER: return grazer;
        case EntityType::GHOUL: return ghoul;
        case EntityType::WATCHER: return watcher;
        case EntityType::LAMPLIGHTER: return lamplighter;
        default: return humanoid;
    }
}

void EntityRenderer::draw(const std::vector<EntityPose>& poses) const {
    if (poses.empty()) return;
    shader.use();
    shader.setInt("skin", 0);
    glBindVertexArray(vertexArray);
    for (const EntityPose& pose : poses) {
        if (pose.type == EntityType::ITEM) continue; // see ItemRenderer
        const Model& model = modelOf(pose.type);
        glBindTextureUnit(0, model.skin);
        shader.setMat4("model", getBodyTransform(pose));
        shader.setVec3("tint", pose.isHurt ? glm::vec3(1.0f, 0.45f, 0.45f) : glm::vec3(1.0f));
        shader.setVec2("light", pose.light);
        const auto parts = poseParts(pose);
        glUniformMatrix4fv(glGetUniformLocation(shader.getID(), "partTransforms"), PART_COUNT, GL_FALSE, glm::value_ptr(parts[0]));
        glDrawElements(GL_TRIANGLES, model.indexCount, GL_UNSIGNED_SHORT, reinterpret_cast<void*>(model.firstIndex * sizeof(uint16_t)));
    }
}
