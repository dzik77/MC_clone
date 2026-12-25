#include <Engine/SceneRenderer.hpp>
#include <DayTime.hpp>
#include <cmath>

void SceneData::setSky(double worldTime, float rain) {

    const float day = DayTime::daylight(worldTime), height = DayTime::sunHeight(worldTime);
    const float angle = DayTime::partOfDay(worldTime) * 6.2831853f;
    const float clear = 1.0f - rain;
    // Strongest when the sun touches the horizon
    const float red = std::exp(-height * height * 22.0f) * (1.0f - 0.85f * rain);

    const glm::vec3 nightZenith(0.010f, 0.014f, 0.040f), dayZenith(0.24f, 0.47f, 0.86f), rainZenith(0.42f, 0.46f, 0.52f);
    const glm::vec3 nightHorizon(0.035f, 0.050f, 0.095f), dayHorizon(0.66f, 0.80f, 0.94f), rainHorizon(0.56f, 0.60f, 0.65f);
    const float dimmed = 0.12f + 0.88f * day; // clouds at night are dark as well
    zenith = glm::vec4(glm::mix(glm::mix(nightZenith, dayZenith, day), rainZenith * dimmed, rain * 0.9f), rain);
    horizon = glm::vec4(glm::mix(glm::mix(nightHorizon, dayHorizon, day), rainHorizon * dimmed, rain * 0.9f), red);
    sunDirection = glm::vec4(std::cos(angle), std::sin(angle), 0.0f, 1.0f);

    glm::vec3 light = glm::mix(glm::vec3(0.15f, 0.18f, 0.25f), glm::vec3(1.0f), day);
    light *= glm::mix(glm::vec3(1.0f), glm::vec3(1.0f, 0.86f, 0.72f), red * day);
    light *= 1.0f - 0.32f * rain;
    skyLight = glm::vec4(light, (1.0f - day) * clear);

}

void SceneData::setQuietPlace(DimensionId dimension) {
    sunDirection = glm::vec4(1.0f, 0.04f, 0.0f, 0.0f);
    switch (dimension) {
        case Dimension::OFFICES: // old lamps, and the air is thick
            zenith = horizon = glm::vec4(0.230f, 0.205f, 0.125f, 0.0f);
            skyLight = glm::vec4(0.0f);
            lampLight = glm::vec4(1.0f, 0.95f, 0.74f, lampLight.w + 0.10f);
            fog = glm::vec4(30.0f, 84.0f, 0.016f, 0.0f);
            break;
        case Dimension::POOLS: // damp and bright
            zenith = horizon = glm::vec4(0.34f, 0.47f, 0.47f, 0.0f);
            skyLight = glm::vec4(0.0f);
            lampLight = glm::vec4(0.88f, 1.0f, 0.98f, lampLight.w + 0.14f);
            fog = glm::vec4(40.0f, 100.0f, 0.010f, 0.0f);
            break;
        default: // the sun has just gone, and it stays that way
            zenith = glm::vec4(0.085f, 0.090f, 0.190f, 0.0f);
            horizon = glm::vec4(0.330f, 0.250f, 0.330f, 0.55f);
            skyLight = glm::vec4(0.30f, 0.29f, 0.42f, 0.0f);
            fog = glm::vec4(60.0f, 160.0f, 0.007f, 0.0f);
            break;
    }
}

glm::vec3 SceneData::lightColor(float sky, float lamps) const {
    const glm::vec3 fromSky = glm::vec3(skyLight) * std::pow(sky, 1.7f), fromLamps = glm::vec3(lampLight) * std::pow(lamps, 1.7f);
    return glm::vec3(lampLight.w) + (1.0f - lampLight.w) * (fromSky + fromLamps * (1.0f - fromSky));
}

void SceneRenderer::initialize() {
    skyShader.initialize("Shaders/vertexSky.glsl", "Shaders/fragmentSky.glsl");
    rainShader.initialize("Shaders/vertexRain.glsl", "Shaders/fragmentRain.glsl");
    glCreateVertexArrays(1, &vertexArray);
    glCreateBuffers(1, &sceneBuffer);
    glNamedBufferStorage(sceneBuffer, sizeof(SceneData), nullptr, GL_DYNAMIC_STORAGE_BIT);

    auto createMap = [](GLuint& texture, GLenum format) {
        glCreateTextures(GL_TEXTURE_2D, 1, &texture);
        glTextureStorage2D(texture, 1, format, RAIN_AREA, RAIN_AREA);
        glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    };
    createMap(roofTexture, GL_R32F);
    createMap(dropsTexture, GL_R8);
}

void SceneRenderer::clean() {
    glDeleteBuffers(1, &sceneBuffer);
    glDeleteVertexArrays(1, &vertexArray);
    glDeleteTextures(1, &roofTexture);
    glDeleteTextures(1, &dropsTexture);
}

void SceneRenderer::begin(const SceneData& scene) {
    glNamedBufferSubData(sceneBuffer, 0, sizeof(SceneData), &scene);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, sceneBuffer);
}

void SceneRenderer::drawSky() const {
    skyShader.use();
    glBindVertexArray(vertexArray);
    glDepthFunc(GL_GEQUAL); // the sky lies exactly at the far end
    glDepthMask(GL_FALSE);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_GREATER);
}

void SceneRenderer::setRainMap(const RainMap& map) {
    rainCorner = map.corner;
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTextureSubImage2D(roofTexture, 0, 0, 0, RAIN_AREA, RAIN_AREA, GL_RED, GL_FLOAT, map.roofs.data());
    glTextureSubImage2D(dropsTexture, 0, 0, 0, RAIN_AREA, RAIN_AREA, GL_RED, GL_UNSIGNED_BYTE, map.drops.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}

void SceneRenderer::drawRain(float strength) const {
    const int count = static_cast<int>(strength * MOST_DROPS);
    if (count == 0) return;
    rainShader.use();
    rainShader.setInt("roofs", 2);
    rainShader.setInt("climate", 3);
    rainShader.setVec2("roofsCorner", glm::vec2(rainCorner));
    glBindTextureUnit(2, roofTexture);
    glBindTextureUnit(3, dropsTexture);
    glBindVertexArray(vertexArray);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, count);
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}
