#pragma once
#include <Dimension.hpp>
#include <Engine/Shaders.hpp>
#include <glm/glm.hpp>
#include <array>
#include <cstdint>

// What every shader needs to know in a frame. The block Scene in scene.glsl has the same fields in the
// same order, they are explained there.
struct SceneData {
    glm::mat4 viewProjection{1.0f}, directionOfPixel{1.0f};
    glm::vec4 cameraPosition{0.0f}, skyLight{1.0f, 1.0f, 1.0f, 0.0f}, lampLight{1.0f}, zenith{0.0f}, horizon{0.0f}, sunDirection{0.0f}, fog{0.0f}, inside{0.0f}, lamps{0.0f};

    // The sky and its light at a time of day. How much it rains goes from 0 to 1.
    void setSky(double worldTime, float rain);
    // One of the quiet places: no sun, no weather, always the same hour
    void setQuietPlace(DimensionId dimension);
    // The light on a surface, with the same result as lightColor in scene.glsl
    glm::vec3 lightColor(float sky, float lamps) const;
};

// Sends the scene to the graphics card and draws what belongs to no block: sky, sun, clouds, rain, snow.
class SceneRenderer {
    public:

        void initialize();
        void clean();

        void begin(const SceneData& scene);
        // After everything opaque: the sky fills only the pixels that are still empty.
        void drawSky() const;

        // The rain falls around the camera. For each of the 64x64 places there: how far down it reaches,
        // and whether it is rain or snow.
        static constexpr int RAIN_AREA = 64;
        enum Drops : uint8_t { DRY = 0, RAIN = 128, SNOW = 255 };
        struct RainMap {
            glm::ivec2 corner{INT32_MAX};
            std::array<float, RAIN_AREA * RAIN_AREA> roofs{};
            std::array<uint8_t, RAIN_AREA * RAIN_AREA> drops{};
        };
        void setRainMap(const RainMap& map);
        void drawRain(float strength) const;

    private:

        static constexpr int MOST_DROPS = 7000;
        Shader skyShader, rainShader;
        GLuint sceneBuffer = 0, vertexArray = 0, roofTexture = 0, dropsTexture = 0;
        glm::ivec2 rainCorner{0};
};
