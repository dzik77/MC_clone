#include <Game/Game.hpp>
#include <filesystem>
#include <Engine/Clock.hpp>
#include <Engine/Tints.hpp>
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
        glfwSetCursorPosCallback(window, mouse_callback);
        glfwSetScrollCallback(window, scroll_callback);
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

    io.Fonts->AddFontDefaultVector(); // stays sharp at any size
    // It only has the letters of western Europe. The missing ones, like the Polish ones in the chat, come from a
    // font of the system. Without any of these files they are shown as question marks.
    for (const char* file : {"/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
                             "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf", "/usr/share/fonts/truetype/ubuntu/UbuntuMono[wght].ttf",
                             "C:\\Windows\\Fonts\\consola.ttf", "/System/Library/Fonts/Menlo.ttc"}) {
        if (!std::filesystem::exists(file)) continue;
        ImFontConfig config;
        config.MergeMode = true;
        io.Fonts->AddFontFromFileTTF(file, 0.0f, &config);
        break;
    }

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 460");
    

    std::cout << "OpenGL " << GLVersion.major << "." << GLVersion.minor << " initialized." << std::endl;
    std::cout << "Renderer: " << glGetString(GL_RENDERER) << std::endl;
    std::cout << "Vendor: " << glGetString(GL_VENDOR) << std::endl;

    glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
    glViewport(0,0,options.width,options.height);
    glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE); // see Projection.hpp
    glDepthFunc(GL_GREATER);
    glClearDepth(0.0);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);

    // Force a buffer swap and event poll to make window visible on some platforms
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glfwSwapBuffers(window);
    glfwPollEvents();

    stbi_set_flip_vertically_on_load(true);

    networking.initialize(player, world, entities, playerState);

    std::cout << "Loading shaders..." << std::endl;
    shaderWorld.initialize(vertexWorldShaderPath, fragmentWorldShaderPath);
    entityRenderer.initialize();
    screenBuffer.initialize();
    sceneRenderer.initialize();
    shaderWorld.use();
    shaderWorld.setInt("textureArray", 0);
    shaderWorld.setInt("tintMap", 1);
    shaderWorld.setInt("waterLayer", static_cast<int>(Texture::water));
    setTintLayers(shaderWorld);
    std::cout << "Shaders loaded." << std::endl;

    loadTextures();

    world.initialize(textureArray.texture);
    itemRenderer.initialize(textureArray.texture);
    particles.initialize(textureArray.texture);
    icons.initialize(textureArray.texture);
    minimap.initialize(textureArray.texture);
    
    
    player.initialize(&world);

    if (!options.isTest()) settings.load(options.dataDirectory / "settings.txt");
    if (!options.hasVsync) settings.hasVsync = false;
    if (options.fpsLimit > 0) settings.fpsLimit = options.fpsLimit;
    applySettings();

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
    sceneRenderer.clean();
    screenBuffer.clean();
    itemRenderer.clean();
    particles.clean();
    icons.clean();
    minimap.clean();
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

    if (options.isTest() && options.testScenario != "menus") connectAndWait();
    else if (options.connectsAtOnce && !options.isTest()) startConnecting(options.host, options.port);
    else menus.open(Screen::TITLE);

    using Clock = std::chrono::steady_clock;
    Clock::time_point lastFrame = Clock::now();
    Clock::time_point lastFPSmeasure = lastFrame;
    int frameCount = 0;
    double fps = 0.0;

    while(!glfwWindowShouldClose(window)){

        const int fpsLimit = options.isTest() ? options.fpsLimit : settings.fpsLimit;
        if (fpsLimit > 0) std::this_thread::sleep_until(lastFrame + std::chrono::nanoseconds(1'000'000'000 / fpsLimit));
        const Clock::time_point currentFrame = Clock::now();
        const double deltaTime = std::chrono::duration<double>(currentFrame - lastFrame).count();
        lastFrame = currentFrame;

        frameCount++;
        const double measured = std::chrono::duration<double>(currentFrame - lastFPSmeasure).count();
        if (measured >= 0.5) {
            fps = frameCount / measured;
            frameCount = 0;
            lastFPSmeasure = currentFrame;
        }

        updateSession();
        if (testRunner) testRunner->beginFrame();
        else handleKeys();

        if (isInWorld) {
            if (freeCameraMode) moveFreeCamera(static_cast<float>(std::min(deltaTime, 0.1)));
            if (testRunner && testRunner->isLockstep()) {
                // One tick per frame however long it takes, so that a test always plays out the same way.
                tick();
                player.updateCamera(1.0f);
            } else {
                for (int due = timestep.advance(deltaTime); due > 0; due--) tick();
                player.updateCamera(timestep.getProgress());
            }
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        menus.followWindowSize(); // the size is known from here on
        ImGui::NewFrame();

        // Nothing of the world may be touched after this: a button can leave it.
        if (isInWorld) drawWorld(static_cast<float>(deltaTime));
        else glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (isInWorld && showsHud) menus.drawHud();
        if (isInWorld) menus.drawDebugInfo(fps);
        menus.draw();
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

    if (login.valid()) login.wait(); // at most five seconds
    networking.disconnect();
    localServer.stop(); // saves the world

    return testRunner ? testRunner->finish() : 0;

}

void Game::error_callback(int error, const char *description) {
    std::cerr << "GLFW Error (" << error << "): " << description << std::endl;
}

uint8_t Game::readInput() const {
    if (testRunner) return testRunner->getInput();
    if (menus.screen != Screen::NONE) return 0; // the keys belong to the menu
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

    if (!isTimeFrozen) playerState.worldTime += 1.0;
    // Clouds gather and leave within half a minute.
    if (playerState.shownRain >= 0.0f) playerState.shownRain += std::clamp(playerState.rain - playerState.shownRain, -0.0006f, 0.0006f);
    if (!isTimeFrozen) tickParticles();
    if (settings.map != Minimap::OFF) minimap.update(world, player.getPosition(), playerState.dimension);
    if (!playerState.isAlive()) return player.standStill(); // the server ignores the dead
    const uint8_t input = readInput();
    // Without the ground below, the player would fall through the world while it loads.
    const bool isWalking = !freeCameraMode && physics && world.hasColumn(ChunkMath::columnOf(player.getPosition()));
    if (isWalking) player.move(input);
    else player.standStill();
    if (!freeCameraMode) player.useHands(input, playerState, entities.getPoses());
    networking.sendPlayerMovePacket(player.getState(input, isWalking));
    for (const HandAction& action : player.takeActions()) {
        switch (action.kind) {
            case HandAction::Kind::START_DIGGING: networking.sendStartDigging(action.position); break;
            case HandAction::Kind::BREAK: networking.sendDestroyBlockPacket(action.position); break;
            case HandAction::Kind::PLACE: networking.sendPlaceBlockPacket(action.position, action.block); break;
            case HandAction::Kind::ATTACK: networking.sendAttack(action.target); break;
            case HandAction::Kind::USE_ITEM: networking.sendUseItem(); break;
            case HandAction::Kind::USE_BUCKET: networking.sendUseBucket(action.position, playerState.heldItem()); break;
            case HandAction::Kind::USE_BLOCK: networking.sendUseBlock(action.position); break;
        }
    }

}

void Game::tickParticles() {
    for (const auto& [position, block] : world.takeBrokenBlocks()) particles.addBrokenBlock(position, block, world);
    const IWorldAccessor& blocks = world;
    static int ticks = 0;
    if (player.getDigProgress() > 0.0f && ticks++ % 4 == 0) {
        const glm::ivec3 place = player.getDigPosition();
        if (blocks.getBlockAt(place) != Block::AIR) particles.addDigging(place, blocks.getBlockAt(place), player.getEyePosition(), world);
    }
    const glm::vec3 feet = player.getPosition();
    const bool isInWater = isWater(blocks.getBlockAt(glm::floor(feet + glm::vec3(0.0f, 0.2f, 0.0f))));
    const float falling = -player.getVelocity().y;
    if (isInWater && !wasInWater && !freeCameraMode && falling > 2.0f) particles.addSplash(glm::vec3(feet.x, std::floor(feet.y + 0.2f) + 0.9f, feet.z), falling, world);
    wasInWater = isInWater;
    particles.tick(freeCameraMode ? freeCamera.getPosition() : player.getEyePosition(), playerState.dimension, world);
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

    // Asked for in every frame, so that a key pressed in a menu does not count when the menu closes.
    const bool isEscape = wasPressed(GLFW_KEY_ESCAPE), isInventoryKey = wasPressed(GLFW_KEY_E), isDropKey = wasPressed(GLFW_KEY_Q);
    const bool isPhysicsKey = wasPressed(GLFW_KEY_P), isViewKey = wasPressed(GLFW_KEY_F5), isCameraKey = wasPressed(GLFW_KEY_F2);
    const bool isChatKey = wasPressed(GLFW_KEY_T), isCommandKey = wasPressed(GLFW_KEY_SLASH), isMapKey = wasPressed(GLFW_KEY_M);
    int slotKey = -1;
    for (int i = 0; i < Inventory::HOTBAR; i++) if (wasPressed(GLFW_KEY_1 + i)) slotKey = i;
    if (wasPressed(GLFW_KEY_F1)) showsHud = !showsHud;
    if (wasPressed(GLFW_KEY_F3)) menus.showsDebugInfo = !menus.showsDebugInfo;
    if (!isInWorld) return;

    if (menus.screen == Screen::PAUSE && isEscape) return menus.open(Screen::NONE);
    if (menus.screen == Screen::INVENTORY && (isEscape || isInventoryKey)) return menus.open(Screen::NONE);
    if (menus.screen == Screen::CHAT && isEscape) return menus.open(Screen::NONE);
    if (menus.screen != Screen::NONE) return;
    if (isChatKey) return menus.openChat("");
    if (isCommandKey) return menus.openChat("/");
    if (isEscape) return menus.open(Screen::PAUSE);
    if (isInventoryKey) return menus.open(Screen::INVENTORY);

    if (slotKey >= 0) selectSlot(slotKey);
    if (isDropKey && playerState.heldItem() != Item::NONE) networking.sendDropItem(playerState.selectedSlot, 1);
    if (isMapKey) {
        settings.map = (settings.map + 1) % 3;
        settings.save(options.dataDirectory / "settings.txt");
    }
    if (isPhysicsKey) physics = !physics;
    if (isViewKey && !freeCameraMode) viewMode = static_cast<ViewMode>((static_cast<int>(viewMode) + 1) % 3);
    if (isCameraKey) {
        freeCameraMode = !freeCameraMode;
        if (freeCameraMode) {
            freeCamera.setPosition(player.getEyePosition());
            freeCamera.setRotation(player.getYaw(), player.getPitch());
        } else {
            player.setRotation(freeCamera.getYaw(), freeCamera.getPitch());
        }
    }

}

void Game::selectSlot(int slot) {
    slot = (slot + Inventory::HOTBAR) % Inventory::HOTBAR;
    if (slot == playerState.selectedSlot) return;
    playerState.selectedSlot = slot;
    networking.sendSelectSlot(playerState.selectedSlot);
}

void Game::scroll_callback(GLFWwindow* window, double, double yoffset) {
    Game* game = static_cast<Game*>(glfwGetWindowUserPointer(window));
    if (game && game->focus && yoffset != 0.0) game->selectSlot(game->playerState.selectedSlot + (yoffset > 0.0 ? -1 : 1));
}

void Game::mouse_callback(GLFWwindow* window, double xpos, double ypos) {
    Game* game = static_cast<Game*>(glfwGetWindowUserPointer(window));
    if (!game) return;
    // The first position after a menu only says where the mouse is, not how far it moved.
    const double xoffset = xpos - game->lastMouseX, yoffset = game->lastMouseY - ypos;
    game->lastMouseX = xpos;
    game->lastMouseY = ypos;
    if (!game->focus || !std::exchange(game->hasMousePosition, true)) return;
    const float scale = game->settings.mouseSensitivity / 0.1f; // the cameras turn 0.1 degrees per unit
    if (game->freeCameraMode) game->freeCamera.MouseInput(xoffset * scale, yoffset * scale);
    else game->player.MouseInput(xoffset * scale, yoffset * scale);
}
