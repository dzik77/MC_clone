#include <Game/Game.hpp>

// How Game gets into a world and out of it again.

// For tests: there is nobody who could look at a title screen.
void Game::connectAndWait() {
    std::cout << "Connecting to " << options.host << ":" << options.port << " as " << options.playerName << "..." << std::endl;
    for (int attempt = 1; networking.connectToServer(options.host, options.port, options.playerName) != Networking::LoginResult::ACCEPTED; attempt++) {
        std::cout << networking.getProblem() << std::endl;
        if (attempt == 3) throw std::runtime_error(networking.getProblem());
    }
    enterWorld();
}

void Game::enterWorld() {
    isInWorld = true;
    world.enter(playerState.dimension);
    particles.clear();
    networking.sendCreepiness(static_cast<Creepiness>(settings.creepiness));
}

void Game::playWorld(const std::string& name, const std::string& seed, bool isCreative) {
    const std::string problem = localServer.start(options.dataDirectory / "worlds" / name, seed, isCreative);
    if (!problem.empty()) return leaveWorld(problem);
    startConnecting("127.0.0.1", localServer.getPort());
}

void Game::startConnecting(const std::string& host, uint16_t port) {
    menus.open(Screen::CONNECTING);
    localProblem.clear();
    networking.allowConnecting();
    login = std::async(std::launch::async, [this, host, port, name = options.playerName] { return networking.connectToServer(host, port, name); });
}

// Once per frame: follows the login, the connection and the health of the player.
void Game::updateSession() {

    if (login.valid() && localProblem.empty()) {
        localProblem = localServer.findProblem();
        if (!localProblem.empty()) networking.stopConnecting(); // nobody will answer
    }
    if (login.valid() && login.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        if (login.get() != Networking::LoginResult::ACCEPTED) return leaveWorld(localProblem.empty() ? networking.getProblem() : localProblem);
        enterWorld();
        freeCameraMode = false;
        physics = true;
        viewMode = ViewMode::FirstPerson;
        ownAnimation = {};
    }
    if (!isInWorld) return;

    networking.pollEvents();
    if (std::exchange(playerState.wasTeleported, false)) {
        freeCameraMode = false; // it would carry the player back
        particles.clear();
    }
    if (!networking.isConnected()) {
        if (testRunner) testRunner->fail(networking.getProblem());
        return leaveWorld(networking.getProblem());
    }
    if (menus.screen == Screen::CONNECTING && world.hasColumn(ChunkMath::columnOf(player.getPosition()))) menus.open(Screen::NONE);
    if (!playerState.isAlive() && menus.screen != Screen::DEAD && menus.screen != Screen::CONNECTING) {
        player.resetHands();
        menus.open(Screen::DEAD);
    }
    if (playerState.isAlive() && menus.screen == Screen::DEAD) menus.open(Screen::NONE);

}

// Back to the title screen. An empty reason means that the player wanted it.
void Game::leaveWorld(const std::string& reason) {
    minimap.clear();
    if (!reason.empty()) std::cout << reason << std::endl;
    networking.disconnect();
    localServer.stop();
    isInWorld = false;
    world.clear();
    entities.clear();
    menus.message = reason;
    menus.open(Screen::TITLE);
}

void Game::applySettings() {
    if (options.isTest()) settings.hasVsync = false;
    glfwSwapInterval(settings.hasVsync ? 1 : 0);
    updateProjection();
    networking.sendCreepiness(static_cast<Creepiness>(settings.creepiness)); // only if there is a server
    menus.applyStyle();
}

void Game::updateCursor() {
    focus = isInWorld && menus.screen == Screen::NONE;
    hasMousePosition = false;
    if (options.isTest()) return; // a test must never take the mouse away from the desktop
    glfwSetInputMode(window, GLFW_CURSOR, focus ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
}

bool Game::isNearCraftingTable() const {
    constexpr int RADIUS = 5; // the same as in ServerPackets.cpp
    const IWorldAccessor& blocks = world;
    const glm::ivec3 middle = glm::floor(player.getPosition());
    for (int x = -RADIUS; x <= RADIUS; x++) for (int y = -RADIUS; y <= RADIUS; y++) for (int z = -RADIUS; z <= RADIUS; z++) {
        if (blocks.getBlockAt(middle + glm::ivec3(x, y, z)) == Block::CRAFTING_TABLE) return true;
    }
    return false;
}
