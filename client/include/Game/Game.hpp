#pragma once
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <enet/enet.h>
#include <iostream>
#include <Engine/Shaders.hpp>
#include <filesystem>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <Engine/Camera.hpp>
#include <WorldGeneration/World.hpp>
#include <string>
#include <Engine/stb_image.h>
#include <Engine/Networking.hpp>
#include <Engine/Player.hpp>
#include <Entities/EntityRenderer.hpp>
#include <Entities/RemoteEntities.hpp>
#include <Engine/FixedTimestep.hpp>
#include <Engine/FreeCamera.hpp>
#include <Engine/TextureManager.hpp>
#include <PhysicsEngine.hpp>
#include <Game/LaunchOptions.hpp>
#include <Game/TestRunner.hpp>
#include <array>
#include <memory>

// DEBUGGING

#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_opengl3.h>

// #define DEBUG handled by CMake

class Game{
    public:

        explicit Game(const LaunchOptions& options);
        ~Game();
        // Returns the exit code of the process.
        int run();

    private:

        friend class TestRunner;
        LaunchOptions options;
        std::unique_ptr<TestRunner> testRunner; // only in test mode

        GLFWwindow* window;
        World world;
        glm::mat4 projection;
        const std::filesystem::path vertexWorldShaderPath{"Shaders/vertexWorld.glsl"};
        const std::filesystem::path fragmentWorldShaderPath{"Shaders/fragmentWorld.glsl"};
        Shader shaderWorld;

        //Texture
        TextureArray textureArray;
        void loadTextures();
        const std::vector<std::filesystem::path> texturePaths = {
            "textures/dirt.png",
            "textures/grass_block_side.png",
            "textures/grass_block_top_item.png",
            "textures/stone.png",
            "textures/water_still.png",
            "textures/log.png",
            "textures/top_log.png",
            "textures/leaves.png"
        };

        // The other players
        RemoteEntities entities;
        EntityRenderer entityRenderer;
        WalkAnimation ownAnimation;
        bool showsEntities = true; // tests hide them to compare pictures
        EntityPose getOwnPose(float seconds);

        Networking networking;

        // Main Player
        Player player;
        FreeCamera freeCamera;
        bool freeCameraMode = false;

        // Camera view modes (F5)
        enum class ViewMode { FirstPerson, ThirdPersonBack, ThirdPersonFront };
        ViewMode viewMode = ViewMode::FirstPerson;

        static constexpr float THIRD_PERSON_DISTANCE = 4.0f;
        static constexpr float THIRD_PERSON_COLLISION_MARGIN = 0.2f;
        static constexpr float THIRD_PERSON_MIN_DISTANCE = 0.1f;

        glm::mat4 getActiveView();

        //physics
        bool physics = true;

        // ui inputs
        bool focus = true;

        FixedTimestep timestep;
        void tick();
        uint8_t readInput() const;
        void moveFreeCamera(float deltaTime);
        void handleKeys();
        bool wasPressed(int key); // true once per press
        std::array<bool, GLFW_KEY_LAST + 1> wasKeyDown{};
        static void error_callback(int error, const char* description);
        static void framebuffer_size_callback(GLFWwindow* window, int width, int height);
        static void mouse_callback(GLFWwindow* Window, double xpos, double ypos);
        
};  
