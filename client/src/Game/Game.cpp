#include <Game/Game.hpp>
#include <Engine/Clock.hpp>
#include <Entities/NameTags.hpp>
#include <chrono>
#include <thread>
#include <utility>

Game::Game(const LaunchOptions& options) : options(options) {
    if (enet_initialize() != 0) {
        std::cerr << "Failed to initialize ENet." << std::endl;
        throw std::runtime_error("Failed to initialize ENet.");
    }
    
    glfwSetErrorCallback(error_callback);

#ifdef __linux__
    // Try to use X11 to avoid Wayland libdecor heap corruption
    glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11); 
#endif

    if (!glfwInit()) {
        std::cerr << "Failed to initialize GLFW." << std::endl;
        enet_deinitialize();
        throw std::runtime_error("Failed to initialize GLFW.");
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    if (options.isTest()) {
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
        glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, options.testScenario == "bench" ? GLFW_FALSE : GLFW_TRUE);
    }

    window = glfwCreateWindow(options.width, options.height, "Introduction Game", nullptr, nullptr);
    if (!window) {
        std::cerr << "Failed to create GLFW window." << std::endl;
        glfwTerminate();
        enet_deinitialize();
        throw std::runtime_error("Failed to create GLFW window."); 
    }
    std::cout << "GLFW Window created successfully." << std::endl;

    glfwSetWindowUserPointer(window, this);
    glfwMakeContextCurrent(window);
    glfwSwapInterval(options.hasVsync && !options.isTest() ? 1 : 0);
    if (!options.isTest()) {
        // A test must never take the mouse away from the desktop.
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
        glfwSetCursorPosCallback(window, mouse_callback);
    }

    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
        std::cerr << "Failed to initialize GLAD." << std::endl;
        glfwDestroyWindow(window);
        glfwTerminate();
        enet_deinitialize();
        throw std::runtime_error("Failed to initialize GLAD.");
    }

    #ifdef DEBUG
    glEnable(GL_DEBUG_OUTPUT);
    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS); 
    glDebugMessageCallback([](GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length, const GLchar* message, const void* userParam) {
        if (severity == GL_DEBUG_SEVERITY_HIGH || severity == GL_DEBUG_SEVERITY_MEDIUM) {
            std::cerr << "GL CALLBACK: type = " << type << ", severity = " << severity << ", message = " << message << "\n";
        }
    }, nullptr); 
    #endif

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // do not leave a settings file behind
#ifdef DEBUG
    io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable; // debug windows can leave the game window
#endif

    ImGui::StyleColorsDark();

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 460");
    

    std::cout << "OpenGL " << GLVersion.major << "." << GLVersion.minor << " initialized." << std::endl;
    std::cout << "Renderer: " << glGetString(GL_RENDERER) << std::endl;
    std::cout << "Vendor: " << glGetString(GL_VENDOR) << std::endl;

    glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
    glViewport(0,0,options.width,options.height);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);

    // Force a buffer swap and event poll to make window visible on some platforms
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glfwSwapBuffers(window);
    glfwPollEvents();

    stbi_set_flip_vertically_on_load(true);

    networking.initialize(player, world, entities);

    std::cout << "Loading shaders..." << std::endl;
    shaderWorld.initialize(vertexWorldShaderPath, fragmentWorldShaderPath);
    entityRenderer.initialize();
    std::cout << "Shaders loaded." << std::endl;

    loadTextures();

    world.initialize(textureArray.texture);
    
    
    player.initialize(&world);

    if (options.isTest()) {
        testRunner = std::make_unique<TestRunner>(*this, options);
        if (options.testScenario != "bench") {
            glEnable(GL_DEBUG_OUTPUT);
            glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
            glDebugMessageCallback(TestRunner::onOpenGLMessage, testRunner.get());
        }
    }

}

void Game::loadTextures() {
    std::cout << "Loading textures..." << std::endl;
    std::vector<std::filesystem::path> paths;
    for (const char* name : TEXTURE_NAMES) paths.push_back("textures/tiles/" + std::string(name) + ".png");
    textureArray.createTextureArray(paths, 16, 16);
    std::cout << "Textures loaded." << std::endl; 
}

Game::~Game(){

    testRunner.reset();
    // Everything that owns OpenGL objects has to go before the window takes the context with it.
    entityRenderer.clean();
    world.clean();
    textureArray.clean();

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();

    glfwDestroyWindow(window);
    glfwTerminate();
    enet_deinitialize();
}

int Game::run() {
    
    std::cout << "Connecting to " << options.host << ":" << options.port << " as " << options.playerName << "..." << std::endl;
    for (int attempt = 1;; attempt++) {
        const Networking::LoginResult result = networking.connectToServer(options.host, options.port, options.playerName);
        if (result == Networking::LoginResult::ACCEPTED) break;
        glfwPollEvents();
        if (glfwWindowShouldClose(window)) return 0;
        std::cout << networking.getProblem() << std::endl;
        // A server that is still starting may answer later; one that has refused will do so again.
        if (result == Networking::LoginResult::REFUSED || (options.isTest() && attempt == 3)) throw std::runtime_error(networking.getProblem());
    }
    std::cout << "Connected to server!" << std::endl;

    shaderWorld.use();
    shaderWorld.setInt("textureArray", 0);
    shaderWorld.setIVec3("lastTinted", glm::ivec3(static_cast<int>(LAST_GRASS_TINTED), static_cast<int>(LAST_FOLIAGE_TINTED), static_cast<int>(LAST_WATER_TINTED)));
    shaderWorld.setVec3("grassTint", glm::vec3(0.50f, 0.74f, 0.34f));
    shaderWorld.setVec3("foliageTint", glm::vec3(0.40f, 0.66f, 0.26f));
    shaderWorld.setVec3("waterTint", glm::vec3(0.27f, 0.47f, 0.92f));
    projection = glm::perspective(glm::radians(90.0f), (float)options.width / (float)options.height, 0.1f, 1000.f);
    shaderWorld.setMat4("model", glm::mat4(1.f));

    using Clock = std::chrono::steady_clock;
    Clock::time_point lastFrame = Clock::now();
    Clock::time_point lastFPSmeasure = lastFrame;
    int frameCount = 0;

    while(!glfwWindowShouldClose(window)){

        if (options.fpsLimit > 0) {
            std::this_thread::sleep_until(lastFrame + std::chrono::nanoseconds(1'000'000'000 / options.fpsLimit));
        }
        const Clock::time_point currentFrame = Clock::now();
        const double deltaTime = std::chrono::duration<double>(currentFrame - lastFrame).count();
        lastFrame = currentFrame;

        frameCount++;
        if (currentFrame - lastFPSmeasure >= std::chrono::seconds(1)){
            std::string  title = "FPS: " + std::to_string(frameCount);
            glfwSetWindowTitle(window, title.c_str());
            frameCount = 0;
            lastFPSmeasure = currentFrame;
        }

        if (testRunner) testRunner->beginFrame();
        else handleKeys();

        networking.pollEvents();
        if (!networking.isConnected()) {
            std::cout << networking.getProblem() << std::endl;
            if (testRunner) testRunner->fail(networking.getProblem());
            break;
        }
        if (freeCameraMode) moveFreeCamera(static_cast<float>(std::min(deltaTime, 0.1)));
        if (testRunner && testRunner->isLockstep()) {
            // One tick per frame however long it takes, so that a test always plays out the same way.
            tick();
            player.updateCamera(1.0f);
        } else {
            for (int due = timestep.advance(deltaTime); due > 0; due--) tick();
            player.updateCamera(timestep.getProgress());
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        glClearColor(0.2f,0.3f,0.3f,1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        shaderWorld.use();
        shaderWorld.setMat4("projection", projection);
        shaderWorld.setMat4("view", getActiveView());
        
        world.update(player.getPosition());
        world.beginFrame(player.getPosition(), projection, getActiveView());
        world.renderOpaque();
        
        entities.update(secondsSinceStart(), static_cast<float>(deltaTime));
        std::vector<EntityPose> poses = entities.getPoses();
        if (!showsEntities) poses.clear();
        else if (!freeCameraMode && viewMode != ViewMode::FirstPerson) poses.push_back(getOwnPose(static_cast<float>(deltaTime)));
        entityRenderer.draw(poses, projection, getActiveView());
        
        shaderWorld.use();
        world.renderTransparent();
        world.endFrame();

        const glm::mat4 view = getActiveView();
        if (showsEntities) drawNameTags(entities.getPoses(), projection * view, glm::vec3(glm::inverse(view)[3]), world);
#ifdef DEBUG
        world.renderDebugWindow(player.getPosition());
#endif
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

#ifdef DEBUG
        if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
        {
            GLFWwindow* backup_current_context = glfwGetCurrentContext();
            ImGui::UpdatePlatformWindows();
            ImGui::RenderPlatformWindowsDefault();
            glfwMakeContextCurrent(backup_current_context);
        }
#endif

        if (testRunner) {
            testRunner->endFrame();
            if (testRunner->isFinished()) break;
        }

        glfwSwapBuffers(window);
        glfwPollEvents();
    }

    networking.disconnect();

    return testRunner ? testRunner->finish() : 0;

}

void Game::error_callback(int error, const char *description) {
    std::cerr << "GLFW Error (" << error << "): " << description << std::endl;
}

void Game::framebuffer_size_callback(GLFWwindow *window, int width, int height) {
    glViewport(0,0,width,height);
    Game* game = static_cast<Game*>(glfwGetWindowUserPointer(window));
    if (game && height > 0) {
        game->projection = glm::perspective(glm::radians(90.0f), (float)width / (float)height, 0.1f, 1000.f);
    }
}

glm::mat4 Game::getActiveView() {
    if (freeCameraMode){
        return freeCamera.getView();
    }
    if (viewMode == ViewMode::FirstPerson){
        return player.camera.getView();
    }

    glm::vec3 eyePos = player.camera.getPosition();
    glm::vec3 front = player.camera.getFront();
    glm::vec3 up(0.0f, 1.0f, 0.0f);
    // ThirdPersonBack: camera trails behind the player looking the same way.
    // ThirdPersonFront: camera floats in front ("selfie"), looking back at the player.
    glm::vec3 castDir = (viewMode == ViewMode::ThirdPersonBack) ? -front : front;

    float allowedDistance = THIRD_PERSON_DISTANCE;
    RaycastResult raycastResult = raycast(eyePos, castDir, THIRD_PERSON_DISTANCE, world);
    if (raycastResult.hit){
        glm::vec3 voxelCenter = raycastResult.placementVoxel + glm::vec3(0.5f);
        float hitDistance = glm::length(voxelCenter - eyePos);
        allowedDistance = glm::clamp(hitDistance - THIRD_PERSON_COLLISION_MARGIN,
                                      THIRD_PERSON_MIN_DISTANCE, THIRD_PERSON_DISTANCE);
    }

    glm::vec3 camPos = eyePos + castDir * allowedDistance;

    if (viewMode == ViewMode::ThirdPersonBack){
        return glm::lookAt(camPos, camPos + front, up);
    }
    return glm::lookAt(camPos, eyePos, up);
}

// Your own body, for the views from outside
EntityPose Game::getOwnPose(float seconds) {
    EntityPose pose;
    pose.position = player.getDrawnPosition();
    pose.headYaw = player.getYaw();
    pose.headPitch = player.getPitch();
    ownAnimation.update(pose, player.getVelocity(), seconds);
    return pose;
}

uint8_t Game::readInput() const {
    if (testRunner) return testRunner->getInput();
    uint8_t input = 0;
    auto addKey = [&](int key, uint8_t bit) { if (glfwGetKey(window, key) == GLFW_PRESS) input |= bit; };
    auto addButton = [&](int button, uint8_t bit) { if (glfwGetMouseButton(window, button) == GLFW_PRESS) input |= bit; };
    addKey(GLFW_KEY_W, PlayerInput::FORWARD);
    addKey(GLFW_KEY_S, PlayerInput::BACK);
    addKey(GLFW_KEY_A, PlayerInput::LEFT);
    addKey(GLFW_KEY_D, PlayerInput::RIGHT);
    addKey(GLFW_KEY_SPACE, PlayerInput::JUMP);
    addKey(GLFW_KEY_LEFT_SHIFT, PlayerInput::DOWN);
    addButton(GLFW_MOUSE_BUTTON_RIGHT, PlayerInput::PLACE);
    addButton(GLFW_MOUSE_BUTTON_LEFT, PlayerInput::BREAK);
    return input;
}

// Everything that happens 60 times per second, however fast the screen is redrawn.
void Game::tick() {

    const uint8_t input = readInput();
    // Without the ground below, the player would fall through the world while it loads.
    const bool isWalking = !freeCameraMode && physics && world.hasColumn(ChunkMath::columnOf(player.getPosition()));
    if (isWalking) player.move(input);
    else player.standStill();
    if (!freeCameraMode) {
        player.useHands(input);
    }
    networking.sendPlayerMovePacket(player.getState(input, isWalking));
    for (const BlockUpdate& update : player.takeBlockUpdates()) {
        if (update.block == Block::AIR) networking.sendDestroyBlockPacket(update.position);
        else networking.sendPlaceBlockPacket(update.position, update.block);
    }

}

// The free camera is for looking around, so it moves with every frame. The player is taken along.
void Game::moveFreeCamera(float deltaTime) {
    freeCamera.KeyboardInput(readInput(), deltaTime);
    player.setPosition(freeCamera.getPosition() - glm::vec3(0.0f, PLAYER_EYE_HEIGHT, 0.0f));
}

bool Game::wasPressed(int key) {
    const bool isDown = glfwGetKey(window, key) == GLFW_PRESS;
    return !std::exchange(wasKeyDown[key], isDown) && isDown;
}

// Keys that do something once when pressed
void Game::handleKeys() {
    if (wasPressed(GLFW_KEY_ESCAPE)) glfwSetWindowShouldClose(window, true);
    if (wasPressed(GLFW_KEY_P)) physics = !physics;
    if (wasPressed(GLFW_KEY_F5) && !freeCameraMode) viewMode = static_cast<ViewMode>((static_cast<int>(viewMode) + 1) % 3);
    if (wasPressed(GLFW_KEY_F2)) {
        freeCameraMode = !freeCameraMode;
        if (freeCameraMode) {
            freeCamera.setPosition(player.getEyePosition());
            freeCamera.setRotation(player.getYaw(), player.getPitch());
        } else {
            player.setRotation(freeCamera.getYaw(), freeCamera.getPitch());
        }
    }
    if (wasPressed(GLFW_KEY_F1)) {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
        focus = false;
    } else if (!focus && glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS) {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
        focus = true;
    }
}

void Game::mouse_callback(GLFWwindow* window, double xpos, double ypos) {
    Game* game = static_cast<Game*>(glfwGetWindowUserPointer(window));
    if (!game) return;

    static bool firstCallback = true;
    if (game->focus) {
        static double lastX, lastY;
    
        if (firstCallback){
            lastX = xpos;
            lastY = ypos;
            firstCallback = false;
        }
        double xoffset = xpos - lastX;
        double yoffset = lastY - ypos;
        lastX = xpos;
        lastY =  ypos;
        
        if (game->freeCameraMode){
            game->freeCamera.MouseInput(xoffset, yoffset);
        } else {
            game->player.MouseInput(xoffset, yoffset);
        }
    } else {
        firstCallback = true;
    }


}
