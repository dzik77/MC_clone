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
#include <WorldGeneration/Particles.hpp>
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
#include <Game/LocalServer.hpp>
#include <Game/PlayerState.hpp>
#include <Game/Settings.hpp>
#include <Game/TestRunner.hpp>
#include <Entities/ItemRenderer.hpp>
#include <Engine/SceneRenderer.hpp>
#include <Engine/ScreenBuffer.hpp>
#include <UI/ItemIcons.hpp>
#include <UI/Minimap.hpp>
#include <UI/Menus.hpp>
#include <future>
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
        friend class Menus;
        LaunchOptions options;
        std::unique_ptr<TestRunner> testRunner; // only in test mode

        GLFWwindow* window;
        World world;
        glm::mat4 projection;
        glm::ivec2 screenSize{1};
        const std::filesystem::path vertexWorldShaderPath{"Shaders/vertexWorld.glsl"};
        const std::filesystem::path fragmentWorldShaderPath{"Shaders/fragmentWorld.glsl"};
        Shader shaderWorld;

        //Texture
        TextureArray textureArray;
        void loadTextures();

        // The other players
        RemoteEntities entities;
        EntityRenderer entityRenderer;
        Particles particles;
        bool wasInWater = false;
        void tickParticles();
        WalkAnimation ownAnimation;
        bool showsEntities = true; // tests hide them to compare pictures
        EntityPose getOwnPose(float seconds);

        ItemRenderer itemRenderer;
        PlayerState playerState; // before networking, which writes into it

        Networking networking;
        LocalServer localServer; // only when playing alone
        std::string localProblem; // why it could not open the world

        Settings settings;
        ItemIcons icons;
        Minimap minimap;
        Menus menus{*this};
        bool showsHud = true;

        // Between the title screen and the game. Logging in happens on another thread, so that the
        // window goes on living. See GameSession.cpp.
        bool isInWorld = false;
        std::future<Networking::LoginResult> login;
        void connectAndWait();
        void playWorld(const std::string& name, const std::string& seed, bool isCreative);
        void startConnecting(const std::string& host, uint16_t port);
        void updateSession();
        void leaveWorld(const std::string& reason);
        void enterWorld(); // after the login
        void applySettings();
        void updateCursor(); // free in menus, captured in the game
        void selectSlot(int slot);
        bool isNearCraftingTable() const;

        // GameView.cpp
        void updateProjection();
        SceneRenderer sceneRenderer;
        ScreenBuffer screenBuffer;
        SceneData scene;
        SceneRenderer::RainMap rainMap;
        double nextRainMap = 0.0;
        glm::vec2 darkPlace{0.0f};  // where the Lamplighter is or was, and how far it is dark around it
        float darkRadius = 0.0f;
        float skyAround = 1.0f;     // how open the sky is around the camera, changes slowly
        bool isTimeFrozen = false;  // tests compare pictures, then nothing may move by itself
        double shownSeconds = 0.0;  // moves water and clouds
        void updateScene(const glm::mat4& view, float seconds);
        void updateRainMap(glm::vec3 camera);
        glm::vec2 getLightAt(glm::vec3 position);
        void drawWorld(float seconds);
        void drawHeldItem();
        void drawOutline();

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
        bool focus = false; // the mouse turns the view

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
        static void scroll_callback(GLFWwindow* window, double xoffset, double yoffset);
        double lastMouseX = 0.0, lastMouseY = 0.0;
        bool hasMousePosition = false;
        
};  
