#include <Game/TestRunner.hpp>
#include <Game/Game.hpp>
#include <ProcessStats.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <fstream>
#include <iostream>
#include <thread>
#include <utility>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <Engine/stb_image_write.h>

namespace {
    constexpr double LOAD_TIMEOUT_SECONDS = 120.0;
}

TestRunner::TestRunner(Game& game, const LaunchOptions& options) : game(game), options(options) {

    std::filesystem::create_directories(options.outputDirectory);

    glCreateTextures(GL_TEXTURE_2D, 1, &colorTexture);
    glTextureStorage2D(colorTexture, 1, GL_RGBA8, options.width, options.height);
    glCreateRenderbuffers(1, &depthBuffer);
    glNamedRenderbufferStorage(depthBuffer, GL_DEPTH_COMPONENT32F, options.width, options.height);
    glCreateFramebuffers(1, &framebuffer);
    glNamedFramebufferTexture(framebuffer, GL_COLOR_ATTACHMENT0, colorTexture, 0);
    glNamedFramebufferRenderbuffer(framebuffer, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthBuffer);
    if (glCheckNamedFramebufferStatus(framebuffer, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        throw std::runtime_error("Test framebuffer is incomplete.");
    }
    glCreateQueries(GL_TIME_ELAPSED, 4, timeQueries);

    if (options.testScenario == "smoke") {
        buildSmokeScenario();
    } else if (options.testScenario == "bench") {
        buildBenchScenario();
    } else if (options.testScenario == "movement") {
        buildMovementScenario();
    } else if (options.testScenario == "players") {
        buildPlayersScenario();
    } else if (options.testScenario == "menus") {
        buildMenusScenario();
    } else if (options.testScenario == "survival") {
        buildSurvivalScenario();
    } else if (options.testScenario == "look") {
        buildLookScenario();
    } else if (options.testScenario == "light") {
        buildLightScenario();
    } else if (options.testScenario == "particles") {
        buildParticlesScenario();
    } else if (options.testScenario == "water") {
        buildWaterScenario();
    } else if (options.testScenario == "chat") {
        buildChatScenario();
    } else if (options.testScenario == "map") {
        buildMapScenario();
    } else if (options.testScenario == "bed") {
        buildBedScenario();
    } else if (options.testScenario == "sapling") {
        buildSaplingScenario();
    } else if (options.testScenario == "door") {
        buildDoorScenario();
    } else if (options.testScenario == "farm") {
        buildFarmScenario();
    } else if (options.testScenario == "swim") {
        buildSwimScenario();
    } else if (options.testScenario == "travel") {
        buildTravelScenario();
    } else if (options.testScenario == "quiet") {
        buildQuietScenario();
    } else if (options.testScenario == "strangers") {
        buildStrangersScenario();
    } else if (options.testScenario == "oddnight") {
        buildOddNightScenario();
    } else if (options.testScenario == "animals") {
        buildAnimalsScenario();
    } else if (options.testScenario == "creature") {
        buildCreatureScenario();
    } else if (options.testScenario == "monsters") {
        buildMonstersScenario();
    } else {
        throw std::runtime_error("Unknown test scenario: " + options.testScenario);
    }

    runStart = stepStart = Clock::now();
}

TestRunner::~TestRunner() {
    glDebugMessageCallback(nullptr, nullptr); // it points to this object
    glDeleteQueries(4, timeQueries);
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteRenderbuffers(1, &depthBuffer);
    glDeleteTextures(1, &colorTexture);
}

// ---------------------------------------------------------------------------------------------
// Scenarios
// ---------------------------------------------------------------------------------------------

void TestRunner::buildSmokeScenario() {
    addWaitUntilLoaded();
    addScreenshot("spawn");
    // From high up, to catch missing columns, holes and wrong heights at a glance.
    addCamera(glm::vec3(0.0f, 90.0f, 0.0f), -45.0f, -35.0f);
    addScreenshot("above");
    addCamera(glm::vec3(8.0f, 25.0f, 8.0f), 60.0f, -20.0f);
    addScreenshot("hillside");
    addCullingCheck(glm::vec3(8.0f, 25.0f, 8.0f));
    addCullingCheck(glm::vec3(-70.3f, 3.5f, 40.7f)); // low, between the hills
    addCullingCheck(glm::vec3(20.3f, -40.5f, 40.7f)); // in the ground
    addGive({Item::STONE_PICKAXE, itemOf(Block::STONE)});
    addReturnToStart(0.0f, -35.0f);
    addAction("aim", [this] {
        const RaycastResult aim = raycast(game.player.getEyePosition(), game.player.camera.getFront(), 5.0f, game.world, RayStop::TARGETABLE);
        if (!aim.hit) return fail("Nothing to break in front of the player");
        targetBlock = glm::ivec3(aim.hitVoxel);
    });
    // One frame of input each, so exactly one block is broken and one placed.
    addHoldInput(PlayerInput::BREAK, 0.0);
    addWait(0.4);
    addAction("check broken", [this] {
        const IWorldAccessor& world = game.world;
        if (world.getBlockAt(targetBlock) != Block::AIR) fail("The block was not broken");
    });
    addScreenshot("broken");
    addAction("take the stone", [this] { game.selectSlot(1); });
    addAction("aim again", [this] {
        // On a slope the ray can leave the hole, so ask where the new block belongs.
        const RaycastResult aim = raycast(game.player.getEyePosition(), game.player.camera.getFront(), 5.0f, game.world, RayStop::TARGETABLE);
        if (!aim.hit) return fail("Nothing to place a block against");
        targetBlock = glm::ivec3(aim.placementVoxel);
    });
    // Bots start at the same place, and nobody can be walled in.
    addWaitFor("nobody in the way", 20.0, [this] {
        const auto& poses = game.entities.getPoses();
        return std::none_of(poses.begin(), poses.end(), [this](const EntityPose& pose) { return glm::distance(pose.position, glm::vec3(targetBlock) + 0.5f) < 3.0f; });
    });
    addHoldInput(PlayerInput::PLACE, 0.1); // longer than a tick, or it can fall between two
    addWait(0.4);
    addAction("check placed", [this] {
        const IWorldAccessor& world = game.world;
        if (world.getBlockAt(targetBlock) != Block::STONE) {
            fail("The block was not placed at " + std::to_string(targetBlock.x) + " " + std::to_string(targetBlock.y) + " "
                 + std::to_string(targetBlock.z) + ", player at " + std::to_string(game.player.getPosition().x) + " "
                 + std::to_string(game.player.getPosition().y) + " " + std::to_string(game.player.getPosition().z));
        }
    });
    addScreenshot("placed");
    addAction("look ahead", [this] { game.player.setRotation(0.0f, -10.0f); });
    addHoldInput(PlayerInput::FORWARD | PlayerInput::JUMP, 4.0);
    addAction("measure walk", [this] {
        metrics["walk_distance"] = glm::length(game.player.getPosition() - playerStart);
        if (metrics["walk_distance"] < 2.0) fail("The player did not walk");
        expectNoCorrections();
    });
    addWaitUntilLoaded();
    addScreenshot("walked");
}

// Four pictures around the start and one from above. Together with the server's --spawn-x and --spawn-z
// this shows any place in the world.
void TestRunner::buildLookScenario() {
    addWaitUntilLoaded();
    const float height = static_cast<float>(options.testHeight);
    for (int i = 0; i < 4; i++) {
        addCamera(glm::vec3(0.0f, height, 0.0f), 45.0f + i * 90.0f, -8.0f);
        addScreenshot("look" + std::to_string(i));
    }
}

// A place under the ground with some room and no light at all, near the start
std::optional<glm::ivec3> TestRunner::findCave() const {
    const IWorldAccessor& blocks = game.world;
    const glm::ivec3 start = glm::floor(playerStart);
    for (int radius = 0; radius < 100; radius += 4) {
        for (int x = -radius; x <= radius; x += 4) for (int z = -radius; z <= radius; z += 4) {
            if (std::max(std::abs(x), std::abs(z)) != radius) continue;
            for (int y = 40; y < start.y - 25; y += 3) {
                const glm::ivec3 place(start.x + x, y, start.z + z);
                bool isFree = isSolid(blocks.getBlockAt(place - glm::ivec3(0, 1, 0)));
                for (int dx = -2; dx <= 2 && isFree; dx++) for (int dz = -2; dz <= 2 && isFree; dz++) for (int dy = 0; dy < 4; dy++) {
                    isFree = isFree && blocks.getBlockAt(place + glm::ivec3(dx, dy, dz)) == Block::AIR;
                }
                if (isFree && game.world.getLightAt(place) == 0) return place;
            }
        }
    }
    return std::nullopt;
}

// A cave is dark, a torch lights it, and without the torch it is exactly as dark as before.
// Pieces of blocks, torches and lava next to the start. The blocks are changed only on the client.
void TestRunner::buildParticlesScenario() {
    addWaitUntilLoaded();
    const auto place = [this](int forward, int up, int side) {
        return glm::ivec3(glm::floor(playerStart)) + glm::ivec3(forward, up, side);
    };
    const auto set = [this](glm::ivec3 position, Block block) { static_cast<IWorldAccessor&>(game.world).updateBlock(position, block); };
    addAction("build", [this, place, set] {
        game.showsHud = false;
        for (int x = 1; x <= 6; x++) for (int z = -4; z <= 4; z++) for (int y = 0; y <= 4; y++) set(place(x, y, z), y == 0 ? Block::STONE : Block::AIR);
        for (int z = -3; z <= 3; z++) set(place(5, 1, z), z == -3 ? Block::GRASS : z == 0 ? Block::OAK_LEAVES : z == 3 ? Block::LAVA : Block::STONE);
        set(place(3, 1, -1), Block::TORCH);
        set(place(3, 1, 2), Block::TORCH);
        game.freeCameraMode = true;
        game.freeCamera.setPosition(glm::vec3(place(0, 2, 0)) + glm::vec3(0.0f, 0.9f, 0.5f));
        game.freeCamera.setRotation(0.0f, -18.0f);
        game.particles.clear();
    });
    addWait(4.0);
    addAction("torches", [this] {
        metrics["particles_torches"] = static_cast<double>(game.particles.getCount());
        if (game.particles.getCount() < 2) fail("The torches make no smoke");
    });
    addScreenshot("torches");
    addAction("break", [this, place, set] {
        particlesBefore = game.particles.getCount();
        for (int z : {-3, 0, 1}) set(place(5, 1, z), Block::AIR);
    });
    addWait(0.15);
    addAction("pieces", [this] {
        metrics["particles_broken"] = static_cast<double>(game.particles.getCount());
        if (game.particles.getCount() < particlesBefore + 60) fail("Broken blocks leave no pieces");
    });
    addScreenshot("broken");
    // All of them must go away again. What stays comes from the torches and the lava.
    addAction("clean up", [this, place, set] { for (glm::ivec3 position : {place(3, 1, -1), place(3, 1, 2), place(5, 1, 3)}) set(position, Block::AIR); });
    addWait(3.0);
    addAction("gone", [this] {
        metrics["particles_left"] = static_cast<double>(game.particles.getCount());
        if (game.particles.getCount() > 5) fail("The pieces do not go away");
    });
}

void TestRunner::buildLightScenario() {
    addWaitUntilLoaded();
    auto cave = std::make_shared<glm::ivec3>(0);
    struct Pictures { std::vector<uint8_t> dark, lit, after; };
    auto pictures = std::make_shared<Pictures>();
    const auto addPicture = [this, pictures](std::vector<uint8_t> Pictures::* picture) {
        addAction("read", [this, pictures, picture] { onFrameDrawn = [this, pictures, picture] { (*pictures).*picture = readPixels(); }; });
        addWait(0.1);
    };
    const auto setTorch = [this, cave](Block block) {
        addAction("torch", [this, cave, block] { static_cast<IWorldAccessor&>(game.world).updateBlock(*cave + glm::ivec3(1, 0, 1), block); });
        addWait(0.5);
    };
    addAction("find a cave", [this, cave] {
        const auto found = findCave();
        if (!found) return fail("There is no cave near the start");
        *cave = *found;
        game.isTimeFrozen = true;
        game.showsHud = false;
        game.freeCameraMode = true;
        game.freeCamera.setPosition(glm::vec3(*cave) + glm::vec3(-1.5f, 2.2f, -1.5f));
        game.freeCamera.setRotation(45.0f, -25.0f);
    });
    addWaitUntilLoaded();
    addScreenshot("dark");
    addPicture(&Pictures::dark);
    addAction("count faces", [this] { metrics["faces_drawn_in_cave"] = static_cast<double>(game.world.getFacesDrawn()); });
    setTorch(Block::TORCH);
    addScreenshot("torch");
    addPicture(&Pictures::lit);
    setTorch(Block::AIR);
    addPicture(&Pictures::after);
    addAction("compare", [this, pictures] {
        const auto brightness = [](const std::vector<uint8_t>& pixels) {
            double sum = 0;
            for (uint8_t value : pixels) sum += value;
            return sum / static_cast<double>(std::max<size_t>(1, pixels.size()));
        };
        metrics["cave_dark"] = brightness(pictures->dark);
        metrics["cave_lit"] = brightness(pictures->lit);
        if (metrics["cave_dark"] > 15.0) fail("The cave is not dark");
        if (metrics["cave_lit"] < metrics["cave_dark"] + 15.0) fail("The torch gives no light");
        if (pictures->dark != pictures->after) fail("The light of the torch stays after it is gone");
    });
    // Every part of the cave has to be found by the search for visible sections as well.
    addAction("where the cave is", [this, cave] { cavePosition = glm::vec3(*cave) + glm::vec3(0.5f, 1.5f, 0.5f); });
    addCullingCheck(glm::vec3(0.0f), true);
    addAction("time goes on", [this] { game.isTimeFrozen = false; });
}

// Flies 2400 blocks in a straight line, faster than anybody can walk. The land has to keep up without
// long frames, without a hole down to the sky, and without collecting tiles for ever.
void TestRunner::buildTravelScenario() {
    addWaitUntilLoaded();
    auto longest = std::make_shared<double>(0.0);
    auto last = std::make_shared<Clock::time_point>();
    auto frames = std::make_shared<std::vector<double>>();
    steps.push_back({"fly", [this, longest, last, frames] {
        const float speed = static_cast<float>(options.testSpeed);
        const Clock::time_point now = Clock::now();
        if (!isFirstFrameOfStep) frames->push_back(std::chrono::duration<double, std::milli>(now - *last).count());
        *last = now;
        const float seconds = static_cast<float>(secondsInStep());
        game.freeCameraMode = true;
        game.freeCamera.setPosition(glm::vec3(playerStart.x + seconds * speed, 330.0f, playerStart.z));
        game.freeCamera.setRotation(0.0f, -15.0f);
        if (seconds > 15.0f && pendingScreenshot.empty() && !metrics.count("flight")) {
            pendingScreenshot = "flight"; // while everything is moving
            metrics["flight"] = 1.0;
        }
        return seconds >= 30.0f;
    }});
    addAction("measure", [this, frames] {
        metrics["flight_frame_ms_median"] = ProcessStats::percentile(*frames, 0.5);
        metrics["flight_frame_ms_p99"] = ProcessStats::percentile(*frames, 0.99);
        metrics["flight_frame_ms_max"] = ProcessStats::percentile(*frames, 1.0);
        if (metrics["flight_frame_ms_p99"] > 16.0) fail("The game stutters while flying");
    });
    addWaitUntilLoaded();
    addScreenshot("arrived");
    addAction("count", [this] { if (game.world.getFarTileCount() > 2100) fail("Tiles of the land far away are never thrown away"); });
}

// Walks through one of the quiet places and takes pictures. If the test begins in the normal world, it
// first goes through a door in the forest next to the start. In the end it looks for the way home.
void TestRunner::buildQuietScenario() {

    addWaitUntilLoaded();
    addEnterForestDoor();
    addWaitUntilLoaded();
    addAction("look around", [this] {
        if (!Dimension::isQuiet(game.playerState.dimension)) fail("This is still the normal world");
        metrics["dimension"] = game.playerState.dimension;
        correctionsBefore = game.networking.getCorrectionCount();
    });
    addScreenshot("arrival");
    for (int leg = 0; leg < 6; leg++) {
        // Always further away from where the walk began, so that it does not go in circles
        addWalk("walk " + std::to_string(leg), [this, leg](glm::ivec3 place, int steps) {
            const glm::vec2 way(place.x - playerStart.x, place.z - playerStart.z);
            return steps > 18 + leg * 3 && (way.x + way.y * 0.3f) * (leg < 4 ? 1.0f : -1.0f) > 0.0f + (leg < 4 ? leg * 14.0f : -40.0f);
        });
        addWaitUntilLoaded();
        addScreenshot("walk" + std::to_string(leg));
    }
    addAction("no corrections", [this] {
        expectNoCorrections();
        cavePosition = game.freeCamera.getPosition();
    });
    addCullingCheck(glm::vec3(0.0f), true);
    addAction("own eyes", [this] { game.freeCameraMode = false; });
    addAction("look for the way home", [this] { metrics["knows_exit"] = !findWay([this](glm::ivec3 place, int) { return static_cast<const IWorldAccessor&>(game.world).getBlockAt(place) == Block::DAYLIGHT_DOOR; }).empty(); });
    const auto isHome = [this](glm::ivec3 place, int) { return static_cast<const IWorldAccessor&>(game.world).getBlockAt(place) == Block::DAYLIGHT_DOOR; };
    addWalk("way home", isHome);
    addWaitFor("home again", 5.0, [this] { return metrics["knows_exit"] == 0.0 || game.playerState.dimension == Dimension::NORMAL; });
    addWaitUntilLoaded();
    addScreenshot("end");

}

// Waits in the offices for the three strangers, one after the other, and looks at them. The server is
// told to send them often.
void TestRunner::buildStrangersScenario() {
    addWaitUntilLoaded();
    addAction("want everything", [this] { game.networking.sendCreepiness(Creepiness::NORMAL); });
    auto seen = std::make_shared<std::map<std::string, bool>>();
    auto since = std::make_shared<double>(0.0);
    steps.push_back({"meet strangers", [this, seen, since] {
        const auto kindOf = [](const EntityPose& pose) -> std::string {
            if (pose.type == EntityType::WATCHER) return "watcher";
            if (pose.type == EntityType::LAMPLIGHTER) return "lamplighter";
            return pose.type == EntityType::PLAYER ? "double" : "";
        };
        const std::vector<EntityPose>& poses = game.entities.getPoses();
        if (poses.empty()) {
            *since = secondsInStep();
            game.networking.sendCreepiness(Creepiness::NORMAL);
        }
        // One that is known already, or does not show itself, makes room for the next.
        const bool isKnown = !poses.empty() && (*seen)[kindOf(poses[0])], isSlow = !poses.empty() && poses[0].type == EntityType::LAMPLIGHTER;
        if (secondsInStep() - *since > (isKnown ? 0.5 : isSlow ? 32.0 : 6.0)) game.networking.sendCreepiness(Creepiness::OFF);
        for (const EntityPose& pose : poses) {
            const std::string kind = kindOf(pose);
            if (kind.empty()) continue;
            const glm::vec3 eyes = game.player.getEyePosition(), way = pose.position + glm::vec3(0.0f, 1.5f, 0.0f) - eyes;
            const bool isVisible = !raycast(eyes, glm::normalize(way), glm::length(way), game.world).hit;
            metrics["met_" + kind] = 1;
            if (kind == "double" && metrics["wrong_letters"] == 0.0) {
                if (pose.name.size() != options.playerName.size()) fail("The double is called " + pose.name);
                for (size_t i = 0; i < pose.name.size(); i++) metrics["wrong_letters"] += pose.name[i] != options.playerName[i];
            }
            // The Lamplighter comes through the walls, so a picture of it has to wait until it is close.
            if ((*seen)[kind] || !isVisible || (kind == "lamplighter" && glm::length(way) > 14.0f) || !pendingScreenshot.empty()) continue;
            lookAt(pose.position + glm::vec3(0.0f, 1.4f, 0.0f));
            if (secondsInStep() < 0.2) continue;
            pendingScreenshot = kind;
            (*seen)[kind] = true;
        }
        if (seen->size() == 3 && std::all_of(seen->begin(), seen->end(), [](const auto& entry) { return entry.second; })) return true;
        if (secondsInStep() < 100.0) return false;
        for (const char* kind : {"watcher", "lamplighter", "double"}) if (metrics[std::string("met_") + kind] == 0.0) fail(std::string("Never met: ") + kind);
        return true;
    }});
    addAction("names", [this] { if (metrics["wrong_letters"] != 1.0) fail("The double's name has the wrong number of wrong letters"); });
    addAction("turn it off", [this] { game.networking.sendCreepiness(Creepiness::OFF); });
    addWaitFor("nobody there", 3.0, [this] { return game.entities.getPoses().empty(); });
    addScreenshot("alone");
}

void TestRunner::addEnterForestDoor() {
    auto door = std::make_shared<glm::vec3>(0.0f);
    addAction("find the door", [this, door] {
        if (Dimension::isQuiet(game.playerState.dimension)) return;
        const IWorldAccessor& blocks = game.world;
        const glm::ivec3 middle = glm::floor(playerStart);
        for (int x = -40; x <= 40; x++) for (int z = -40; z <= 40; z++) for (int y = 30; y >= -30; y--) {
            if (blocks.getBlockAt(middle + glm::ivec3(x, y, z)) == Block::COLD_DOOR) *door = glm::vec3(middle + glm::ivec3(x, y, z)) + glm::vec3(0.5f, 0.0f, 0.5f);
        }
        if (door->y == 0.0f) return fail("There is no door near the start");
        game.freeCameraMode = true;
        game.freeCamera.setPosition(playerStart + glm::vec3(0.0f, 60.0f, 0.0f));
    });
    const std::array<glm::vec3, 3> way = {glm::vec3(0.0f, 60.0f, 2.0f), glm::vec3(0.0f, 0.5f, 2.0f), glm::vec3(0.0f, 0.1f, 0.0f)};
    for (size_t i = 0; i < way.size(); i++) {
        addWait(0.3);
        addAction("to the door", [this, door, position = way[i], i] {
            if (Dimension::isQuiet(game.playerState.dimension)) return;
            game.freeCamera.setPosition(*door + position + glm::vec3(0.0f, PLAYER_EYE_HEIGHT, 0.0f));
            game.freeCamera.setRotation(-90.0f, -5.0f);
            if (i == 1) pendingScreenshot = "door";
        });
    }
    addWaitFor("another place", 5.0, [this] { return Dimension::isQuiet(game.playerState.dimension); });
}

std::vector<glm::vec3> TestRunner::findWay(const Fits& fits) const {
    const IWorldAccessor& blocks = game.world;
    glm::ivec3 start = glm::floor(game.player.getPosition() + glm::vec3(0.0f, 0.1f, 0.0f));
    start.y = Dimension::QUIET_FLOOR + 1;
    std::map<std::pair<int, int>, std::pair<int, int>> cameFrom{{{start.x, start.z}, {start.x, start.z}}};
    std::deque<std::pair<glm::ivec3, int>> open{{start, 0}};
    while (!open.empty()) {
        const auto [place, steps] = open.front();
        open.pop_front();
        if (fits(place, steps)) {
            std::vector<glm::vec3> way;
            for (std::pair<int, int> at{place.x, place.z}; at != cameFrom.at(at); at = cameFrom.at(at)) way.push_back(glm::vec3(at.first + 0.5f, place.y, at.second + 0.5f));
            std::reverse(way.begin(), way.end());
            return way;
        }
        for (const glm::ivec3 side : {glm::ivec3(1, 0, 0), glm::ivec3(0, 0, 1), glm::ivec3(-1, 0, 0), glm::ivec3(0, 0, -1)}) {
            const glm::ivec3 next = place + side;
            const Block below = blocks.getBlockAt(next - glm::ivec3(0, 1, 0)), feet = blocks.getBlockAt(next);
            if (below == Block::AIR || isSolid(feet) || isSolid(blocks.getBlockAt(next + glm::ivec3(0, 1, 0)))) continue;
            // Only the last step may lead into a door
            if ((isPortal(feet) && !fits(next, steps + 1)) || !cameFrom.insert({{next.x, next.z}, {place.x, place.z}}).second) continue;
            open.push_back({next, steps + 1});
        }
    }
    return {};
}

void TestRunner::addWalk(const std::string& name, Fits fits) {
    auto way = std::make_shared<std::vector<glm::vec3>>();
    steps.push_back({name, [this, fits, way] {
        constexpr double PLACES_PER_SECOND = 9.0;
        if (isFirstFrameOfStep) {
            *way = findWay(fits);
            if (way->empty()) return true; // nothing like that is near
            game.freeCameraMode = true;
        }
        if (!game.freeCameraMode) return true; // a door was at the end
        const double progress = secondsInStep() * PLACES_PER_SECOND;
        const size_t next = static_cast<size_t>(progress);
        if (next + 1 >= way->size()) {
            game.freeCamera.setPosition(way->back() + glm::vec3(0.0f, PLAYER_EYE_HEIGHT + 0.01f, 0.0f));
            return secondsInStep() * PLACES_PER_SECOND > static_cast<double>(way->size()) + 2.0;
        }
        const glm::vec3 position = glm::mix((*way)[next], (*way)[next + 1], static_cast<float>(progress - next));
        const glm::vec3 ahead = (*way)[std::min(next + 5, way->size() - 1)] - position;
        game.freeCamera.setPosition(position + glm::vec3(0.0f, PLAYER_EYE_HEIGHT + 0.01f, 0.0f));
        if (glm::length(ahead) > 1.0f) game.freeCamera.setRotation(glm::degrees(std::atan2(ahead.z, ahead.x)), -4.0f);
        return false;
    }});
}

// Writes with the same key events as a keyboard would send.
void TestRunner::buildChatScenario() {
    const auto write = [this](const char* start, const std::string& text) {
        addAction("open the chat", [this, start] { game.menus.openChat(start); });
        addWait(0.2);
        addAction("write", [text] { ImGui::GetIO().AddInputCharactersUTF8(text.c_str()); });
        addWait(0.2);
    };
    const auto pressEnter = [this] {
        addAction("enter", [] { ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true); });
        addWait(0.1);
        addAction("let go", [] { ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false); });
    };
    const auto waitForLine = [this](const std::string& sender, const std::string& text) {
        addWaitFor("line: " + text, 3.0, [this, sender, text] {
            return !game.playerState.chat.empty() && game.playerState.chat.back().sender == sender && game.playerState.chat.back().text == text;
        });
    };
    addWaitUntilLoaded();
    addAction("joined", [this] { if (game.playerState.chat.empty()) fail("Nobody said that we joined"); });
    write("", "Zażółć gęślą jaźń! Is anybody here?");
    addScreenshot("writing");
    pressEnter();
    waitForLine(game.options.playerName, "Zażółć gęślą jaźń! Is anybody here?");
    addAction("closed", [this] { if (game.menus.screen != Screen::NONE) fail("The chat did not close"); });
    write("/", "time midnight");
    pressEnter();
    waitForLine("", game.options.playerName + " set the time to midnight");
    addWaitFor("midnight", 3.0, [this] { return DayTime::isNight(game.playerState.worldTime); });
    write("/", "dance");
    pressEnter();
    waitForLine("", "There is no command /dance. Try /help");
    write("", "A longer line, to see that it goes on below: " + std::string("the quick brown fox jumps over the lazy dog and runs away into the forest."));
    pressEnter();
    addWait(0.5);
    addScreenshot("night");
    addWait(9.5);
    addScreenshot("gone");
}

// Puts a bed down, tries it by day and sleeps through a night.
void TestRunner::buildBedScenario() {
    const auto heard = [this](const std::string& text) {
        const auto& chat = game.playerState.chat;
        return std::any_of(chat.begin(), chat.end(), [&](const auto& line) { return line.sender.empty() && line.text == text; });
    };
    addWaitUntilLoaded();
    addGive({itemOf(Block::BED)});
    addAction("look down", [this] { game.player.setRotation(findFreeDirection(), -40.0f); });
    addHoldInput(PlayerInput::PLACE, 0.1);
    addWait(0.5);
    addAction("a bed", [this] {
        const RaycastResult aim = raycast(game.player.getEyePosition(), game.player.camera.getFront(), PLAYER_REACH, game.world, RayStop::TARGETABLE);
        if (static_cast<const IWorldAccessor&>(game.world).getBlockAt(glm::ivec3(aim.hitVoxel)) != Block::BED) fail("There is no bed");
    });
    addScreenshot("day");
    addHoldInput(PlayerInput::PLACE, 1.0); // held for long, but it counts once
    addWaitFor("the new place", 3.0, [heard] { return heard("From now on you wake up here."); });
    addAction("only once", [this, heard] { if (heard("You can only sleep at night.")) fail("Holding the button used the bed again"); });
    addAction("night", [this] { game.networking.sendChat("/time midnight"); });
    addWaitFor("night", 3.0, [this] { return DayTime::isNight(game.playerState.worldTime); });
    addWait(0.6);
    addScreenshot("night");
    addHoldInput(PlayerInput::PLACE, 0.1);
    addWaitFor("morning", 6.0, [this, heard] { return heard("Good morning!") && !DayTime::isNight(game.playerState.worldTime); });
    addScreenshot("morning");
}

// Puts up a door, runs against it, opens it, walks through and breaks it.
void TestRunner::buildDoorScenario() {
    const auto formAt = [this](int above) {
        const Block block = static_cast<const IWorldAccessor&>(game.world).getBlockAt(targetBlock + glm::ivec3(0, above, 0));
        return isDoor(block) ? doorForm(block) : -1;
    };
    const auto lookAtDoor = [this] { lookAt(glm::vec3(targetBlock) + glm::vec3(0.5f, 1.0f, 0.5f)); };
    auto start = std::make_shared<glm::vec3>();
    const auto walked = [this, start] { return glm::distance(glm::vec2(game.player.getPosition().x, game.player.getPosition().z), glm::vec2(start->x, start->z)); };
    addWaitUntilLoaded();
    addGive({itemOf(Block::DOOR)});
    addAction("look down", [this, start] {
        *start = game.player.getPosition();
        game.player.setRotation(findFreeDirection(), -45.0f);
    });
    addHoldInput(PlayerInput::PLACE, 0.1);
    addWait(0.3);
    addAction("where", [this] {
        const RaycastResult aim = raycast(game.player.getEyePosition(), game.player.camera.getFront(), PLAYER_REACH, game.world, RayStop::TARGETABLE);
        targetBlock = glm::ivec3(aim.hitVoxel);
        const Block hit = static_cast<const IWorldAccessor&>(game.world).getBlockAt(targetBlock);
        if (isDoor(hit) && (doorForm(hit) & DoorForm::UPPER)) targetBlock.y--;
    });
    addWaitFor("both halves", 3.0, [formAt] { return formAt(0) >= 0 && formAt(1) == (formAt(0) | DoorForm::UPPER) && !(formAt(0) & DoorForm::OPEN); });
    addAction("look at it", lookAtDoor);
    addWait(0.3);
    addScreenshot("closed");
    addHoldInput(PlayerInput::FORWARD, 1.0);
    addAction("stopped", [this, walked] { if (walked() > 1.6f) fail("Walked through a closed door"); });
    addAction("look at it", lookAtDoor);
    addHoldInput(PlayerInput::PLACE, 0.8); // held for long, but it opens only once
    addWaitFor("open", 3.0, [formAt] { return (formAt(0) & DoorForm::OPEN) && (formAt(1) & DoorForm::OPEN); });
    addScreenshot("open");
    // The same door in a wall. The wall is only in this game, the server does not know it.
    const auto setWall = [this, formAt](Block block) {
        const glm::ivec3 along = formAt(0) & DoorForm::ALONG_Z ? glm::ivec3(0, 0, 1) : glm::ivec3(1, 0, 0);
        for (int side : {-1, 1}) for (int height = 0; height < 2; height++) game.world.updateBlock(targetBlock + along * side + glm::ivec3(0, height, 0), block);
    };
    addAction("wall", [setWall] { setWall(Block::STONE); });
    addWait(0.3);
    addScreenshot("open_in_a_wall");
    addAction("no wall", [setWall] { setWall(Block::AIR); });
    addWait(0.3);
    addHoldInput(PlayerInput::FORWARD, 1.0);
    addAction("through", [this, walked] { if (walked() < 2.5f) fail("Cannot walk through an open door"); });
    addAction("look back", lookAtDoor);
    addWait(0.3);
    addScreenshot("behind");
    addHoldInput(PlayerInput::PLACE, 0.1);
    addWaitFor("closed again", 3.0, [formAt] { return formAt(0) >= 0 && !(formAt(0) & DoorForm::OPEN); });
    addHoldInput(PlayerInput::BREAK, 2.5);
    addWaitFor("gone", 3.0, [formAt] { return formAt(0) < 0 && formAt(1) < 0; });
}

// Needs a server with --growth. Plants a sapling, steps back and waits for the tree.
void TestRunner::buildSaplingScenario() {
    addWaitUntilLoaded();
    addGive({itemOf(Block::BIRCH_SAPLING)});
    addAction("look down", [this] { game.player.setRotation(findFreeDirection(), -50.0f); });
    addHoldInput(PlayerInput::PLACE, 0.1);
    addWait(0.3);
    addAction("planted", [this] {
        const RaycastResult aim = raycast(game.player.getEyePosition(), game.player.camera.getFront(), PLAYER_REACH, game.world, RayStop::TARGETABLE);
        targetBlock = glm::ivec3(aim.hitVoxel);
        const Block planted = static_cast<const IWorldAccessor&>(game.world).getBlockAt(targetBlock);
        if (planted != Block::BIRCH_SAPLING && planted != Block::BIRCH_LOG) fail("There is no sapling"); // it can be quick
    });
    addScreenshot("sapling");
    addHoldInput(PlayerInput::BACK, 1.5);
    addWaitFor("a tree", 40.0, [this] { return static_cast<const IWorldAccessor&>(game.world).getBlockAt(targetBlock) == Block::BIRCH_LOG; });
    addWait(0.5);
    addAction("look at it", [this] { lookAt(glm::vec3(targetBlock) + glm::vec3(0.5f, 3.5f, 0.5f)); });
    addWait(0.2);
    addScreenshot("tree");
}

// Needs a server with --growth, or it would take minutes. Sows, waits, reaps, and makes nothing of a stone floor.
void TestRunner::buildFarmScenario() {
    const auto blockAt = [this](glm::ivec3 place) { return static_cast<const IWorldAccessor&>(game.world).getBlockAt(place); };
    const auto look = [this] { game.player.setRotation(findFreeDirection(), -50.0f); };
    addWaitUntilLoaded();
    addAction("look at the field", [this] {
        game.freeCameraMode = true;
        game.freeCamera.setPosition(playerStart + glm::vec3(0.0f, 5.0f, 3.0f));
        game.freeCamera.setRotation(-90.0f, -30.0f);
    });
    addWait(0.3);
    addScreenshot("field");
    addAction("back", [this] { game.freeCameraMode = false; });
    addReturnToStart(0.0f, -50.0f); // the free camera has taken the player along
    addWait(1.0);
    addGive({itemOf(Block::WHEAT_1)});
    addAction("look down", look);
    addHoldInput(PlayerInput::PLACE, 0.1);
    addWait(0.3);
    addAction("sown", [this, blockAt] {
        const RaycastResult aim = raycast(game.player.getEyePosition(), game.player.camera.getFront(), PLAYER_REACH, game.world, RayStop::TARGETABLE);
        targetBlock = glm::ivec3(aim.hitVoxel);
        if (!isWheat(blockAt(targetBlock))) {
            fail(std::string("Nothing was sown, aiming at ") + infoOf(blockAt(targetBlock)).name + " on " + infoOf(blockAt(targetBlock - glm::ivec3(0, 1, 0))).name
                 + ", " + std::to_string(glm::distance(game.player.getEyePosition(), aim.hitVoxel)) + " away" + (aim.hit ? "" : ", too far"));
        }
        metrics["seeds"] = game.playerState.inventory.countOf(itemOf(Block::WHEAT_1));
    });
    addScreenshot("sown");
    addWaitFor("ripe", 30.0, [this, blockAt] { return blockAt(targetBlock) == Block::WHEAT_4; });
    addScreenshot("ripe");
    addAction("look at it", [this] { lookAt(glm::vec3(targetBlock) + 0.5f); });
    addHoldInput(PlayerInput::BREAK, 0.3);
    addWaitFor("harvest", 8.0, [this] {
        for (const EntityPose& pose : game.entities.getPoses()) if (pose.type == EntityType::ITEM) lookAt(pose.position);
        input = PlayerInput::FORWARD;
        return game.playerState.inventory.countOf(Item::WHEAT) == 1 && game.playerState.inventory.countOf(itemOf(Block::WHEAT_1)) > metrics["seeds"];
    });
    addAction("stand", [this] { input = 0; });
    addScreenshot("harvest");
}

// Compares the picture of the map with the land itself, before and after a flight, and after building something.
void TestRunner::buildMapScenario() {
    const auto check = [this](const std::string& when) {
        addAction("compare the map " + when, [this, when] {
            const glm::ivec3 middle = glm::floor(game.player.getPosition());
            int wrong = 0;
            for (int z = -104; z < 104; z += 3) for (int x = -104; x < 104; x += 5) {
                const uint32_t expected = game.minimap.colorAt(game.world, middle.x + x, middle.z + z);
                wrong += expected == 0 || game.minimap.readPixel(middle.x + x, middle.z + z) != expected;
            }
            metrics["map_wrong_" + when] = wrong;
            if (wrong > 0) fail("The map is wrong in " + std::to_string(wrong) + " places " + when);
        });
    };
    addWaitUntilLoaded();
    addWait(3.0); // columns next to missing ones get their slopes in the second round
    check("at_first");
    addScreenshot("small");
    addAction("large", [this] { game.settings.map = Minimap::LARGE; });
    addWait(0.1);
    addScreenshot("large");
    addAction("build", [this] {
        const glm::ivec3 place = glm::floor(playerStart) + glm::vec3(3.0f, 0.0f, 0.0f);
        targetBlock = {place.x, game.world.getSkyHeight(place.x, place.z), place.z};
        metrics["pixel_before"] = game.minimap.readPixel(place.x, place.z);
        game.networking.sendPlaceBlockPacket(targetBlock, Block::GOLD_BLOCK);
    });
    addWaitFor("the block is on the map", 5.0, [this] { return game.minimap.readPixel(targetBlock.x, targetBlock.z) != static_cast<uint32_t>(metrics["pixel_before"]); });
    addAction("fly", [this] {
        game.freeCameraMode = true;
        game.freeCamera.setPosition(playerStart + glm::vec3(150.0f, 60.0f, 90.0f));
        game.player.setPosition(playerStart + glm::vec3(150.0f, 60.0f, 90.0f));
    });
    addWait(1.0);
    addWaitUntilLoaded();
    addWait(3.0);
    check("after_a_flight");
    addScreenshot("after");
    addAction("off", [this] { game.settings.map = Minimap::OFF; });
}

// Pours out a bucket of water, stands in the stream, and takes the water back.
void TestRunner::buildWaterScenario() {
    const auto countWater = [this] {
        int wet = 0;
        const glm::ivec3 middle = glm::floor(playerStart);
        const IWorldAccessor& blocks = game.world;
        for (int x = -10; x <= 10; x++) for (int y = -12; y <= 3; y++) for (int z = -10; z <= 10; z++) wet += isWater(blocks.getBlockAt(middle + glm::ivec3(x, y, z)));
        return wet;
    };
    const auto look = [this](const std::string& name) {
        addAction("from above", [this] {
            game.freeCameraMode = true;
            game.freeCamera.setPosition(playerStart + glm::vec3(-5.0f, 7.0f, -4.0f));
            game.freeCamera.setRotation(40.0f, -38.0f);
        });
        addWait(0.3);
        addScreenshot(name);
        addAction("back", [this] { game.freeCameraMode = false; });
        addWait(0.3);
    };
    addWaitUntilLoaded();
    addGive({Item::WATER_BUCKET});
    addAction("look down", [this, countWater] {
        game.player.setRotation(0.0f, -45.0f);
        metrics["water_before"] = countWater();
        correctionsBefore = game.networking.getCorrectionCount();
    });
    addHoldInput(PlayerInput::PLACE, 1.0); // held for long, but it must not fill the bucket again
    addWaitFor("the bucket is empty", 3.0, [this] { return game.playerState.heldItem() == Item::BUCKET; });
    addWait(4.0);
    addAction("it flows", [this, countWater] {
        metrics["water_poured"] = countWater();
        if (metrics["water_poured"] < metrics["water_before"] + 20) fail("The water does not flow");
    });
    addScreenshot("poured");
    addWait(1.0);
    addAction("carried away", [this] {
        metrics["carried"] = glm::distance(game.player.getPosition(), playerStart);
        if (metrics["carried"] < 0.5) fail("The stream does not carry the player along");
        expectNoCorrections();
    });
    look("stream");
    addAction("find the source", [this] {
        const IWorldAccessor& blocks = game.world;
        const glm::ivec3 middle = glm::floor(playerStart);
        for (int x = -4; x <= 4; x++) for (int y = -3; y <= 2; y++) for (int z = -4; z <= 4; z++) {
            if (blocks.getBlockAt(middle + glm::ivec3(x, y, z)) == Block::WATER) targetBlock = middle + glm::ivec3(x, y, z);
        }
    });
    addWaitFor("the bucket is full again", 15.0, [this] {
        const glm::vec3 source = glm::vec3(targetBlock) + 0.5f;
        lookAt(source);
        input = glm::distance(source, game.player.getEyePosition()) > 3.0f ? PlayerInput::FORWARD | PlayerInput::JUMP : PlayerInput::PLACE;
        if (game.playerState.heldItem() != Item::WATER_BUCKET) return false;
        input = 0;
        return true;
    });
    addWaitFor("dry", 10.0, [this, countWater] { return countWater() <= metrics["water_before"]; });
    look("dry");
}

// Needs a start in the water. Sinks slowly, comes up again, stays on top and swims without corrections.
void TestRunner::buildSwimScenario() {
    addWaitUntilLoaded();
    addAction("look", [this] {
        game.player.setRotation(0.0f, -15.0f);
        correctionsBefore = game.networking.getCorrectionCount();
    });
    const auto addCheck = [this](const std::string& name, bool isUnder) {
        addAction(name, [this, name, isUnder] {
            const Block block = static_cast<const IWorldAccessor&>(game.world).getBlockAt(glm::floor(game.player.getEyePosition()));
            metrics[name] = game.player.getPosition().y;
            if (isWater(block) != isUnder) fail(name + ": the eyes are in the wrong place at " + std::to_string(game.player.getEyePosition().y));
        });
    };
    addHoldInput(PlayerInput::DOWN, 2.0);
    addCheck("under water", true);
    addScreenshot("under_water");
    addAction("look up", [this] { game.player.setRotation(0.0f, 60.0f); });
    addScreenshot("surface_from_below");
    addAction("look", [this] { game.player.setRotation(0.0f, -15.0f); });
    addHoldInput(PlayerInput::JUMP, 5.0);
    addCheck("on top", false);
    addScreenshot("on_top");
    addAction("before", [this] { targetBlock = glm::ivec3(glm::floor(game.player.getPosition())); });
    addHoldInput(PlayerInput::JUMP | PlayerInput::FORWARD, 2.0);
    addAction("distance", [this] {
        metrics["swim_distance"] = glm::length(glm::vec2(game.player.getPosition().x - targetBlock.x, game.player.getPosition().z - targetBlock.z));
        if (metrics["swim_distance"] < 3.0) fail("The player does not swim forward");
        expectNoCorrections();
        game.particles.clear();
    });
    addFall(8.0f);
    addWaitFor("splash", 5.0, [this] { return game.particles.getCount() > 20; });
    addWait(0.12);
    addScreenshot("splash");
}

void TestRunner::buildBenchScenario() {
    addWaitUntilLoaded();
    addCamera(glm::vec3(0.0f, 30.0f, 0.0f), 0.0f, -5.0f);
    addWait(1.0);
    addBenchmark("horizon", 3.0);
    addAction("count faces", [this] { metrics["horizon_faces"] = static_cast<double>(game.world.getFacesDrawn()); metrics["horizon_far_faces"] = static_cast<double>(game.world.getFarFacesDrawn()); });
    addScreenshot("horizon");
    addBenchmark("turning", 4.0, 90.0f);
    addCamera(glm::vec3(0.0f, 130.0f, 0.0f), 45.0f, -40.0f);
    addWait(0.5);
    addBenchmark("above", 3.0);
    addScreenshot("above");
    addCamera(glm::vec3(0.0f, 30.0f, 0.0f), 0.0f, -89.0f);
    addWait(0.5);
    addBenchmark("ground", 2.0);
}

// Walks the same way at three frame rates. The distance must not depend on the frame rate, and the
// camera has to glide: at a high frame rate it moves a little in nearly every frame, not once per tick.
void TestRunner::buildMovementScenario() {
    addWaitUntilLoaded();
    for (int fps : {25, 60, 400}) {
        auto start = std::make_shared<glm::vec3>();
        auto last = std::make_shared<glm::vec3>();
        auto frames = std::make_shared<std::pair<int, int>>(); // all, and those in which the camera moved
        addReturnToStart(0.0f, 0.0f);
        addAction("start at " + std::to_string(fps), [this, fps, start, last] {
            game.options.fpsLimit = fps;
            game.player.setRotation(findFreeDirection(), 0.0f);
            *start = *last = game.player.getPosition();
        });
        steps.push_back({"walk", [this, last, frames] {
            input = PlayerInput::FORWARD;
            const glm::vec3 camera = game.player.camera.getPosition();
            frames->first++;
            if (camera != *last) frames->second++;
            *last = camera;
            return secondsInStep() >= 1.5;
        }});
        addAction("stop", [this, fps, start, frames] {
            input = 0;
            expectNoCorrections();
            const std::string name = "walk_at_" + std::to_string(fps);
            metrics[name] = glm::length(glm::vec2(game.player.getPosition().x - start->x, game.player.getPosition().z - start->z));
            metrics[name + "_moving_frames"] = static_cast<double>(frames->second) / frames->first;
            if (frames->second < 0.9 * frames->first) fail("The camera does not glide at " + std::to_string(fps) + " fps");
        });
    }
    addAction("compare", [this] {
        const double expected = metrics["walk_at_60"];
        // One frame at 25 fps is 0.17 blocks
        for (const char* name : {"walk_at_25", "walk_at_400"}) {
            if (expected < 3.0 || std::abs(metrics[name] - expected) > 0.25) fail(std::string(name) + " covers another distance than at 60 fps");
        }
    });

    // Cheat: jump into the ground while turning. The server has to refuse, and the correction may move
    // the player but must not touch the view.
    addReturnToStart(0.0f, 0.0f);
    addAction("cheat", [this] { game.player.setPosition(playerStart - glm::vec3(0.0f, 4.0f, 0.0f)); });
    auto turned = std::make_shared<float>(0.0f);
    steps.push_back({"turn", [this, turned] {
        game.player.MouseInput(3.0f, 0.0f);
        *turned += 3.0f * 0.1f;
        return secondsInStep() >= 0.7;
    }});
    addAction("check correction", [this, turned] {
        if (game.networking.getCorrectionCount() == correctionsBefore) fail("The server accepted a jump into the ground");
        if (std::abs(game.player.getYaw() - *turned) > 0.01f) fail("The correction turned the view");
        if (glm::length(game.player.getPosition() - playerStart) > 0.5f) fail("The correction left the player in the wrong place");
    });
}

// Needs bots. The other players have to appear with their names, be visible, and glide.
void TestRunner::buildPlayersScenario() {
    addWaitUntilLoaded();
    steps.push_back({"wait for others", [this] {
        game.options.fpsLimit = 120; // the speed is measured from frame to frame
        if (secondsInStep() > 10.0) fail("No other player appeared");
        return !game.entities.getPoses().empty();
    }});

    struct Watch {
        EntityId id = 0;
        glm::vec3 last{0.0f};
        double lastTime = 0.0;
        int frames = 0, movingFrames = 0;
        double topSpeed = 0.0;
        std::vector<uint8_t> empty;
    };
    auto watch = std::make_shared<Watch>();
    steps.push_back({"watch a player", [this, watch] {
        const auto& poses = game.entities.getPoses();
        if (isFirstFrameOfStep) watch->id = poses.front().id;
        auto pose = std::find_if(poses.begin(), poses.end(), [&](const EntityPose& other) { return other.id == watch->id; });
        if (pose == poses.end()) {
            fail("The other player disappeared");
            return true;
        }
        if (pose->name.empty()) fail("The other player has no name");
        // The time the positions belong to, not the time now: the work of this frame lies between the two.
        const double now = game.entities.getPoseTime();
        if (watch->frames++ > 0) {
            const glm::vec3 step = pose->position - watch->last;
            const double seconds = now - watch->lastTime;
            if (glm::length(step) > 0.0001f) watch->movingFrames++;
            if (seconds > 0.004) watch->topSpeed = std::max(watch->topSpeed, glm::length(glm::vec2(step.x, step.z)) / seconds);
        }
        watch->last = pose->position;
        watch->lastTime = now;
        lookAtPlayer(*pose);
        if (secondsInStep() < 5.0) return false;
        metrics["other_player_moving_frames"] = static_cast<double>(watch->movingFrames) / watch->frames;
        metrics["other_player_top_speed"] = watch->topSpeed;
        // Bots walk at 4.3 blocks per second, 3 moves between two states of the server. On a busy computer 5 or
        // 6 of their moves can reach it in that time, which gives 7.2 or 8.6. Jerks are faster than that.
        if (watch->topSpeed < 2.0) fail("The other player does not walk");
        if (watch->topSpeed > 12.0) fail("The other player jerks");
        return true;
    }});
    addScreenshot("close");
    steps.push_back({"compare with an empty picture", [this, watch] {
        game.showsEntities = !isFirstFrameOfStep;
        const bool isEmpty = isFirstFrameOfStep;
        onFrameDrawn = [this, watch, isEmpty] {
            std::vector<uint8_t> pixels = readPixels();
            if (isEmpty) {
                watch->empty = std::move(pixels);
                return;
            }
            size_t different = 0;
            for (size_t i = 0; i < pixels.size(); i++) different += pixels[i] != watch->empty[i];
            metrics["other_player_bytes_changed"] = static_cast<double>(different);
            if (different < 3000) fail("The other player is not visible");
        };
        return !isFirstFrameOfStep;
    }});
    addReturnToStart(0.0f, 0.0f);
    addAction("own body", [this] {
        game.player.setRotation(findFreeDirection(), 0.0f);
        game.viewMode = Game::ViewMode::ThirdPersonFront;
    });
    addWait(0.3);
    addScreenshot("own_body");
    addHoldInput(PlayerInput::FORWARD, 0.8);
    addScreenshot("own_walk");
}

// Through all screens before and in the game, with a server that the game starts by itself.
void TestRunner::buildMenusScenario() {
    game.options.dataDirectory = options.outputDirectory;
    std::filesystem::remove_all(options.outputDirectory / "worlds" / "Test world"); // from the last run
    for (const auto& [screen, name] : {std::pair(Screen::TITLE, "title"), std::pair(Screen::WORLDS, "worlds"), std::pair(Screen::MULTIPLAYER, "multiplayer"), std::pair(Screen::SETTINGS, "settings")}) {
        addAction(name, [this, screen] { game.menus.open(screen); });
        addScreenshot(name);
    }
    addAction("join nobody", [this] { game.startConnecting("127.0.0.1", 9); });
    addScreenshot("connecting");
    addWaitFor("back at the title", 8.0, [this] { return game.menus.screen == Screen::TITLE; });
    addAction("check message", [this] { if (game.menus.message.empty()) fail("Nobody says why the connection failed"); });
    addScreenshot("no_server");

    // A world of an older version: the reason has to reach the title screen, and at once.
    addAction("old world", [this] {
        const std::filesystem::path folder = options.outputDirectory / "worlds" / "Old world";
        std::filesystem::create_directories(folder);
        std::ofstream(folder / "world.txt") << "version 3\nseed 1\ntime 0\n";
        game.playWorld("Old world", "", true);
    });
    addWaitFor("told about it", 3.0, [this] { return game.menus.screen == Screen::TITLE; });
    addAction("check reason", [this] { if (game.menus.message.find("another version") == std::string::npos) fail("The message does not say what is wrong with the old world: " + game.menus.message); });

    auto position = std::make_shared<glm::vec3>();
    for (int visit = 0; visit < 2; visit++) {
        addAction("play", [this, visit] { game.playWorld("Test world", visit == 0 ? "a word" : "", true); });
        addWaitFor("in the world", 10.0, [this] { return game.isInWorld && game.menus.screen == Screen::NONE; });
        addWait(1.5);
        addAction("same place", [this, visit, position] {
            if (visit == 0) *position = game.player.getPosition();
            else if (glm::distance(*position, game.player.getPosition()) > 1.0f) fail("The world or the place was not saved");
            game.menus.open(Screen::PAUSE);
        });
        addScreenshot(visit == 0 ? "pause" : "second_visit");
        addAction("leave", [this] {
            if (game.playerState.mode != GameMode::CREATIVE) fail("The new world is not creative");
            game.leaveWorld("");
            if (game.localServer.isRunning()) fail("The server goes on running");
        });
        addWait(0.2);
    }
    addAction("list", [this] { game.menus.open(Screen::WORLDS); });
    addScreenshot("world_list");
}

// Digging, picking up, placing, crafting, falling, eating, dying and coming back.
void TestRunner::buildSurvivalScenario() {
    addWaitUntilLoaded();
    addReturnToStart(0.0f, -50.0f);
    addAction("turn", [this] { game.player.setRotation(findFreeDirection(), -50.0f); });
    addScreenshot("hud");
    auto drop = std::make_shared<Item>();
    addAction("aim", [this, drop] {
        const IWorldAccessor& blocks = game.world;
        // Something that takes time to dig, not a tuft of grass
        RaycastResult aim;
        for (int turn = 0; turn < 24; turn++) {
            game.player.setRotation(game.player.getYaw() + 15.0f, -50.0f);
            aim = raycast(game.player.getEyePosition(), game.player.camera.getFront(), 5.0f, game.world, RayStop::TARGETABLE);
            if (aim.hit && isSolid(blocks.getBlockAt(glm::ivec3(aim.hitVoxel)))) break;
        }
        if (!aim.hit) return fail("Nothing to dig");
        targetBlock = glm::ivec3(aim.hitVoxel);
        *drop = dropOf(blocks.getBlockAt(targetBlock), Item::NONE);
    });
    steps.push_back({"dig", [this] {
        const IWorldAccessor& blocks = game.world;
        input = PlayerInput::BREAK;
        const bool isGone = blocks.getBlockAt(targetBlock) == Block::AIR;
        if (game.player.getDigProgress() > 0.5f && pendingScreenshot.empty() && !metrics.count("dig_seconds")) {
            pendingScreenshot = "digging";
            metrics["dig_seconds"] = 0.0;
        }
        if (isGone) {
            input = 0;
            metrics["dig_seconds"] = secondsInStep();
            if (secondsInStep() < 0.3) fail("Digging by hand takes no time");
        }
        if (secondsInStep() > 5.0) fail("The block does not break");
        return isGone;
    }});
    addWait(0.1);
    addScreenshot("dropped");
    addWaitFor("pick up", 4.0, [this, drop] { return game.playerState.inventory.countOf(*drop) == 1; });
    addAction("select", [this, drop] { for (int i = 0; i < Inventory::HOTBAR; i++) if (game.playerState.inventory.slots[i].item == *drop) game.selectSlot(i); });
    addReturnToStart(0.0f, -45.0f);
    addAction("turn", [this] { game.player.setRotation(findFreeDirection(), -45.0f); });
    addHoldInput(PlayerInput::PLACE, 0.1);
    addWait(0.4);
    addAction("check placed", [this, drop] { if (game.playerState.inventory.countOf(*drop) != 0) fail("The placed block is still in the hand"); });

    addGive({itemOf(Block::OAK_LOG), itemOf(Block::CRAFTING_TABLE), Item::IRON_PICKAXE, Item::COOKED_MEAT, itemOf(Block::TORCH), itemOf(Block::COBBLESTONE)});
    addAction("creative inventory", [this] { game.networking.sendSetGameMode(GameMode::CREATIVE); });
    addWait(0.3);
    addAction("open", [this] { game.menus.open(Screen::INVENTORY); });
    addScreenshot("inventory_creative");
    addAction("survival inventory", [this] { game.networking.sendSetGameMode(GameMode::SURVIVAL); });
    addWait(0.3);
    addAction("craft planks", [this] { game.networking.sendCraft(0); });
    addWaitFor("planks", 2.0, [this] { return game.playerState.inventory.countOf(itemOf(Block::OAK_PLANKS)) == 4 && game.playerState.inventory.countOf(itemOf(Block::OAK_LOG)) == 63; });
    addAction("split a stack", [this] {
        game.menus.clickSlot(0, true, false);  // takes half of the logs
        game.menus.clickSlot(20, false, false);
    });
    addWait(0.3);
    addAction("check split", [this] { if (game.playerState.inventory.slots[0].count != 31 || game.playerState.inventory.slots[20].count != 32) fail("Splitting a stack went wrong"); });
    addScreenshot("inventory_survival");
    addAction("close", [this] {
        game.menus.open(Screen::NONE);
        game.selectSlot(2);
    });
    addScreenshot("pickaxe");
    addAction("look from outside", [this] { game.viewMode = Game::ViewMode::ThirdPersonFront; });
    addWait(0.3);
    addScreenshot("pickaxe_outside");
    addAction("back", [this] { game.viewMode = Game::ViewMode::FirstPerson; });

    addFall(9.0f);
    addWaitFor("hurt", 4.0, [this] { return game.playerState.health < 20; });
    addAction("take the meat", [this] {
        metrics["health_after_fall"] = game.playerState.health;
        game.selectSlot(3);
    });
    addScreenshot("hurt");
    addHoldInput(PlayerInput::PLACE, 0.1);
    addWait(0.3);
    addAction("eaten", [this] { if (game.playerState.health <= metrics["health_after_fall"]) fail("Eating does not help"); });
    addFall(60.0f);
    addWaitFor("dead", 8.0, [this] { return game.menus.screen == Screen::DEAD; });
    addScreenshot("dead");
    addAction("wake up", [this] { game.networking.sendRespawn(); });
    addWaitFor("alive", 3.0, [this] { return game.playerState.isAlive() && game.menus.screen == Screen::NONE; });
    addWait(0.5);
    addAction("check place", [this] {
        if (glm::distance(game.player.getPosition(), playerStart) > 4.0f) fail("Woke up in the wrong place");
        correctionsBefore = game.networking.getCorrectionCount();
    });
    addHoldInput(PlayerInput::FORWARD, 0.5);
    addAction("no corrections", [this] { expectNoCorrections(); });
}

// One of the nights in which all animals look the same way
void TestRunner::buildOddNightScenario() {
    addWaitUntilLoaded();
    const auto count = [this] { return std::count_if(game.entities.getPoses().begin(), game.entities.getPoses().end(), [](const EntityPose& pose) { return pose.type == EntityType::GRAZER; }); };
    addWaitFor("a few animals", 40.0, [count] { return count() >= 6; });
    addWait(2.0);
    addGoTo(EntityType::GRAZER, 6.0f);
    // A newborn one needs a moment to turn its head.
    addWaitFor("all look the same way", 8.0, [this] {
        const EntityPose* first = findCreature(EntityType::GRAZER);
        const auto& poses = game.entities.getPoses();
        return first && std::all_of(poses.begin(), poses.end(), [first](const EntityPose& pose) {
            return pose.type != EntityType::GRAZER || std::abs(std::remainder(pose.headYaw - first->headYaw, 360.0f)) <= 2.0f;
        });
    });
    addAction("look at them", [this, count] {
        metrics["animals"] = static_cast<double>(count());
        const EntityPose* first = findCreature(EntityType::GRAZER);
        if (!first) return fail("The animals are gone");
        lookAt(first->position + glm::vec3(0.0f, 0.8f, 0.0f));
    });
    addScreenshot("oddnight");
}

void TestRunner::buildAnimalsScenario() {
    addWaitUntilLoaded();
    addGive({Item::IRON_SWORD});
    addWaitForCreature(EntityType::GRAZER);
    addGoTo(EntityType::GRAZER, 2.6f);
    addScreenshot("animal");
    addAttack(EntityType::GRAZER);
    addWaitFor("meat", 12.0, [this] {
        // Walks to where it lies. It can have fallen behind a step.
        const auto& poses = game.entities.getPoses();
        const auto item = std::find_if(poses.begin(), poses.end(), [](const EntityPose& pose) { return pose.type == EntityType::ITEM; });
        if (item != poses.end()) lookAt(item->position);
        const glm::vec3 velocity = game.player.getVelocity();
        const bool isStuck = glm::length(glm::vec2(velocity.x, velocity.z)) < 0.5f && secondsInStep() > 0.2;
        input = PlayerInput::FORWARD | (isStuck ? PlayerInput::JUMP : 0);
        if (secondsInStep() > 11.9) {
            if (item == poses.end()) std::cout << "[test] there is nothing on the ground" << std::endl;
            else std::cout << "[test] it lies " << item->position.x - game.player.getPosition().x << " " << item->position.y - game.player.getPosition().y << " " << item->position.z - game.player.getPosition().z << " away" << std::endl;
        }
        return game.playerState.inventory.countOf(Item::RAW_MEAT) > 0;
    });
    addAction("stand", [this] { input = 0; });
}

// Meets one kind of creature, given with --creature. The server should be told --only-creature.
void TestRunner::buildCreatureScenario() {
    const EntityType type = static_cast<EntityType>(options.testCreature);
    const auto watch = [this, type](float distance, float height) {
        const EntityPose* creature = findCreature(type);
        if (!creature) return fail("The creature is gone");
        const float angle = glm::radians(creature->bodyYaw + 50.0f); // a little from the side
        game.freeCameraMode = true;
        game.freeCamera.setPosition(creature->position + glm::vec3(std::cos(angle) * distance, height, std::sin(angle) * distance));
        const glm::vec3 way = glm::normalize(creature->position + glm::vec3(0.0f, 0.4f, 0.0f) - game.freeCamera.getPosition());
        game.freeCamera.setRotation(glm::degrees(std::atan2(way.z, way.x)), glm::degrees(std::asin(way.y)));
    };
    addWaitUntilLoaded();
    addAction("clear view", [this] { game.showsHud = false; });
    addWaitForCreature(type);
    if (type == EntityType::FISH) {
        for (const std::string name : {"creature", "creature2"}) {
            addAction("watch", [watch] { watch(2.6f, 0.6f); });
            addWait(0.2);
            addAction("watch", [watch] { watch(2.6f, 0.6f); });
            addScreenshot(name);
            addWait(2.0);
        }
        return;
    }
    if (type == EntityType::SETTLER) {
        addGoTo(type, 2.5f);
        addWait(1.0);
        addScreenshot("met");
        addAction("is looked at", [this, type] {
            const EntityPose* settler = findCreature(type);
            if (!settler) return fail("The settler is gone");
            const glm::vec3 way = game.player.getPosition() - settler->position;
            const float away = std::abs(std::remainder(settler->headYaw - glm::degrees(std::atan2(way.z, way.x)), 360.0f));
            metrics["looks_past"] = away;
            if (glm::length(way) < 3.5f && away > 20.0f) fail("The settler looks somewhere else");
        });
        return;
    }
    // Weak enough that it takes several blows, or the first one is missed when the computer is busy
    addGive({type == EntityType::CLUCKER ? Item::STICK : Item::WOODEN_SWORD});
    addGoTo(type, 3.5f);
    addScreenshot("met");
    if (type == EntityType::BRISTLER) {
        addWait(2.0);
        addAction("peaceful", [this] { if (game.playerState.health < 20) fail("It bites without a reason"); });
        addWaitFor("angry", 15.0, [this, type] {
            lookAtCreature(type);
            const EntityPose* creature = findCreature(type);
            const bool isNear = creature && glm::distance(creature->position, game.player.getPosition()) < 2.2f;
            input = static_cast<uint8_t>((metrics.count("struck") ? 0 : PlayerInput::BREAK) | (isNear ? 0 : PlayerInput::FORWARD));
            if (creature && creature->isHurt) metrics["struck"] = metrics["hits"] = 1.0;
            return game.playerState.health < 20;
        });
    } else if (type == EntityType::SKITTER) {
        addWaitFor("bitten", 20.0, [this, type] {
            lookAtCreature(type);
            input = secondsInStep() > 8.0 ? PlayerInput::FORWARD | PlayerInput::JUMP : 0; // it may be stuck somewhere
            if (const EntityPose* creature = findCreature(type)) { // for the log, when it never comes
                const glm::vec3 way = creature->position - game.player.getPosition();
                metrics["way_x"] = way.x;
                metrics["way_y"] = way.y;
                metrics["way_z"] = way.z;
            }
            if (secondsInStep() > 9.0 && !metrics.count("late")) {
                metrics["late"] = 1.0;
                pendingScreenshot = "late";
            }
            return game.playerState.health < 20;
        });
    }
    addScreenshot("close");
    addAttack(type);
}

void TestRunner::buildMonstersScenario() {
    addWaitUntilLoaded();
    addScreenshot("night");
    addGive({Item::DIAMOND_SWORD});
    addWaitForCreature(EntityType::GHOUL);
    addGoTo(EntityType::GHOUL, 4.0f);
    addScreenshot("monster");
    addWaitFor("bitten", 10.0, [this] {
        lookAtCreature(EntityType::GHOUL);
        return game.playerState.health < 20;
    });
    addScreenshot("bitten");
    addAttack(EntityType::GHOUL);
}

// ---------------------------------------------------------------------------------------------
// Building blocks for creatures and items
// ---------------------------------------------------------------------------------------------

void TestRunner::addWaitFor(const std::string& name, double seconds, std::function<bool()> condition) {
    steps.push_back({name, [this, name, seconds, condition] {
        if (condition()) return true;
        if (secondsInStep() > seconds) fail("Waited too long: " + name);
        return false;
    }});
}

// Fills the first slots of the hotbar, by a short visit to creative mode.
void TestRunner::addGive(std::vector<Item> items) {
    auto before = std::make_shared<GameMode>();
    addAction("creative", [this, before] {
        *before = game.playerState.mode;
        game.networking.sendSetGameMode(GameMode::CREATIVE);
    });
    addAction("take", [this, items] { for (size_t i = 0; i < items.size(); i++) game.networking.sendTakeCreative(static_cast<int>(i), items[i]); });
    addAction("mode back", [this, before] {
        game.networking.sendSetGameMode(*before);
        game.selectSlot(0);
    });
    addWaitFor("items", 3.0, [this, items] { return game.playerState.inventory.slots[items.size() - 1].item == items.back(); });
    addWait(0.2);
}

// In survival the way down through the sky would be a deadly fall. Returns the mode to go back to.
std::shared_ptr<GameMode> TestRunner::addStartFlying() {
    auto before = std::make_shared<GameMode>();
    addAction("creative for the flight", [this, before] {
        *before = game.playerState.mode;
        game.networking.sendSetGameMode(GameMode::CREATIVE);
    });
    return before;
}

// Lets go of the player high above the start.
void TestRunner::addFall(float height) {
    addAction("go up", [this, height] {
        game.freeCameraMode = true;
        game.freeCamera.setPosition(playerStart + glm::vec3(0.0f, height + PLAYER_EYE_HEIGHT, 0.0f));
    });
    addWait(0.2);
    addAction("let go", [this] { game.freeCameraMode = false; });
}

const EntityPose* TestRunner::findCreature(EntityType type) const {
    const EntityPose* nearest = nullptr;
    for (const EntityPose& pose : game.entities.getPoses()) {
        if (pose.type != type) continue;
        if (!nearest || glm::distance(pose.position, game.player.getPosition()) < glm::distance(nearest->position, game.player.getPosition())) nearest = &pose;
    }
    return nearest;
}

void TestRunner::lookAt(glm::vec3 target) {
    const glm::vec3 way = glm::normalize(target - game.player.getEyePosition());
    game.player.setRotation(glm::degrees(std::atan2(way.z, way.x)), glm::degrees(std::asin(way.y)));
}

void TestRunner::lookAtCreature(EntityType type) {
    if (const EntityPose* creature = findCreature(type)) lookAt(creature->position + glm::vec3(0.0f, sizeOf(type).y * 0.6f, 0.0f));
}

void TestRunner::addWaitForCreature(EntityType type) {
    addWaitFor("a creature appears", 40.0, [this, type] { return findCreature(type) != nullptr; });
}

// Through the sky to a place next to the nearest creature, where there is room to stand.
void TestRunner::addGoTo(EntityType type, float distance) {
    auto target = std::make_shared<glm::vec3>();
    const std::shared_ptr<GameMode> before = addStartFlying();
    for (int leg = 0; leg < 3; leg++) {
        addAction("go to a creature", [this, type, distance, target, leg] {
            const EntityPose* creature = findCreature(type);
            if (!creature) return fail("The creature is gone");
            const float HIGH = creature->position.y + 45.0f; // creatures further away than 128 blocks from everybody disappear
            glm::vec3 position = game.player.getPosition();
            if (leg == 1) {
                const IWorldAccessor& blocks = game.world;
                for (int turn = 0; turn < 12; turn++) {
                    const float angle = turn * 0.5236f;
                    *target = creature->position + glm::vec3(std::cos(angle), 0.0f, std::sin(angle)) * distance;
                    target->y = HIGH;
                    while (!isSolid(blocks.getBlockAt(glm::floor(*target)))) target->y -= 1.0f;
                    target->y = std::floor(target->y) + 1.02f;
                    if (std::abs(target->y - creature->position.y) < 1.6f) break;
                }
            }
            position = leg == 0 ? glm::vec3(position.x, HIGH, position.z) : glm::vec3(target->x, leg == 1 ? HIGH : target->y, target->z);
            game.freeCameraMode = true;
            game.freeCamera.setPosition(position + glm::vec3(0.0f, PLAYER_EYE_HEIGHT, 0.0f));
        });
        addWait(0.1);
    }
    addAction("stand", [this, type, before] {
        game.freeCameraMode = false;
        game.networking.sendSetGameMode(*before);
        lookAtCreature(type);
    });
    addWait(0.1);
    addAction("look", [this, type] { lookAtCreature(type); });
}

// Runs after the nearest creature and hits it until it is dead.
void TestRunner::addAttack(EntityType type) {
    auto target = std::make_shared<EntityId>(0);
    addAction("choose", [this, type, target] { if (const EntityPose* creature = findCreature(type)) *target = creature->id; });
    auto nextChoice = std::make_shared<double>(12.0);
    addWaitFor("fight", 40.0, [this, type, target, nextChoice] {
        // The way there is a straight line, which a cliff can make impossible. Then another one may be easier to reach.
        if (secondsInStep() > *nextChoice) {
            *nextChoice += 12.0;
            if (const EntityPose* creature = findCreature(type)) {
                const glm::vec3 way = creature->position - game.player.getPosition();
                std::cout << "[test] still fighting, the nearest one is " << way.x << " " << way.y << " " << way.z << " away" << std::endl;
                *target = creature->id;
            }
        }
        for (const EntityPose& pose : game.entities.getPoses()) {
            if (pose.id != *target) continue;
            lookAt(pose.position + glm::vec3(0.0f, sizeOf(type).y * 0.6f, 0.0f));
            input = PlayerInput::BREAK | (glm::distance(pose.position, game.player.getPosition()) > 1.8f ? PlayerInput::FORWARD : 0);
            const glm::vec3 velocity = game.player.getVelocity();
            if (glm::length(glm::vec2(velocity.x, velocity.z)) < 0.5f && secondsInStep() > 0.2) input |= PlayerInput::JUMP;
            if (pose.isHurt && !metrics.count("hits")) {
                metrics["hits"] = 1;
                pendingScreenshot = "hit";
            }
            return false;
        }
        input = 0;
        return true;
    });
    addAction("was hit", [this] { if (!metrics.count("hits")) fail("No hit was seen"); });
}

// Puts the free camera a few steps in front of the player, where no block is in the way.
void TestRunner::lookAtPlayer(const EntityPose& pose) {
    const glm::vec3 target = pose.position + glm::vec3(0.0f, 1.1f, 0.0f);
    for (int turn = 0; turn < 12; turn++) {
        const float yaw = glm::radians(pose.headYaw + 30.0f + turn * 30.0f);
        const glm::vec3 direction = glm::normalize(glm::vec3(std::cos(yaw), 0.25f, std::sin(yaw)));
        if (raycast(target, direction, 3.7f, game.world).hit && turn < 11) continue;
        const glm::vec3 look = -direction;
        game.freeCameraMode = true;
        game.freeCamera.setPosition(target + direction * 3.2f);
        game.freeCamera.setRotation(glm::degrees(std::atan2(look.z, look.x)), glm::degrees(std::asin(look.y)));
        return;
    }
}

// ---------------------------------------------------------------------------------------------
// Building blocks
// ---------------------------------------------------------------------------------------------

void TestRunner::addWaitUntilLoaded() {
    steps.push_back({"wait until loaded", [this] {
        // Movement can start new work a few ticks later, so the world has to stay quiet for a while.
        static Clock::time_point quietSince;
        if (isFirstFrameOfStep) quietSince = Clock::time_point::max();
        const bool isLoaded = game.world.isFullyLoaded(game.player.getPosition());
        isWaitingForWorld = !isLoaded;
        if (!isLoaded) {
            quietSince = Clock::time_point::max();
            if (secondsInStep() > LOAD_TIMEOUT_SECONDS) fail("The world did not finish loading: " + game.world.describeLoading(game.player.getPosition()));
            return false;
        }
        if (quietSince == Clock::time_point::max()) quietSince = Clock::now();
        if (Clock::now() - quietSince < std::chrono::milliseconds(500)) return false;
        if (!metrics.count("load_seconds")) {
            metrics["load_seconds"] = std::chrono::duration<double>(quietSince - runStart).count();
            playerStart = game.player.getPosition();
        }
        return true;
    }});
}

// The scenarios should not depend on how the land happens to look, so places are given relative to
// where the player starts, and the height from the ground there.
glm::vec3 TestRunner::aboveGround(glm::vec3 offset) const {
    glm::vec3 position = playerStart + glm::vec3(offset.x, 0.0f, offset.z);
    position.y = WorldConfig::MAX_HEIGHT - 1.0f;
    const IWorldAccessor& blocks = game.world;
    while (position.y > 0.0f && blocks.getBlockAt(glm::floor(position)) == Block::AIR) position.y -= 1.0f;
    position.y = std::floor(position.y) + 1.0f + offset.y;
    return position;
}

void TestRunner::addCamera(glm::vec3 position, float yaw, float pitch) {
    steps.push_back({"camera", [this, position, yaw, pitch] {
        game.freeCameraMode = true;
        game.freeCamera.setPosition(aboveGround(position));
        game.freeCamera.setRotation(yaw, pitch);
        return true;
    }});
}

// The server checks every move for collisions, so a jump back through a hill would be refused. Goes
// up, across and down instead, like the free camera could.
void TestRunner::addReturnToStart(float yaw, float pitch) {
    const std::shared_ptr<GameMode> before = addStartFlying();
    for (int leg = 0; leg < 3; leg++) {
        addAction("return to start", [this, leg] {
            constexpr float HIGH = 420.0f; // over all but the highest mountains
            const glm::vec3 position = game.player.getPosition();
            game.freeCameraMode = true;
            game.freeCamera.setPosition((leg == 0   ? glm::vec3(position.x, HIGH, position.z)
                                         : leg == 1 ? glm::vec3(playerStart.x, HIGH, playerStart.z)
                                                    : playerStart + glm::vec3(0.0f, 0.01f, 0.0f)) + glm::vec3(0.0f, 1.62f, 0.0f));
        });
        addWait(0.2); // the server has to receive at least one move from here
    }
    addAction("stand at start", [this, yaw, pitch, before] {
        game.freeCameraMode = false;
        game.networking.sendSetGameMode(*before);
        game.player.setRotation(yaw, pitch);
    });
    addWait(0.5);
    addAction("count corrections from here", [this] { correctionsBefore = game.networking.getCorrectionCount(); });
}

// Client and server run the same physics on the same blocks, so they have to agree on every step.
void TestRunner::expectNoCorrections() {
    const int corrections = game.networking.getCorrectionCount() - correctionsBefore;
    metrics["corrections"] += corrections;
    if (corrections > 0) fail("The server corrected " + std::to_string(corrections) + " moves");
}

float TestRunner::findFreeDirection() const {
    for (float yaw = 0.0f; yaw < 360.0f; yaw += 15.0f) {
        const glm::vec3 direction(cos(glm::radians(yaw)), 0.0f, sin(glm::radians(yaw)));
        const glm::vec3 side(-direction.z, 0.0f, direction.x);
        bool isFree = true;
        for (float height : {0.1f, 1.1f, 1.7f}) {
            for (float offset : {-0.5f, 0.0f, 0.5f}) {
                isFree = isFree && !raycast(game.player.getPosition() + side * offset + glm::vec3(0.0f, height, 0.0f), direction, 9.0f, game.world).hit;
            }
        }
        if (isFree) return yaw;
    }
    return 0.0f;
}

void TestRunner::addScreenshot(const std::string& name) {
    steps.push_back({"screenshot " + name, [this, name] {
        // Let a few frames pass so changes made by the step before are visible. Menus need two to find their size.
        if (frameIndex - stepFirstFrame == 3) pendingScreenshot = name;
        return frameIndex - stepFirstFrame > 3;
    }});
}

void TestRunner::addHoldInput(uint8_t heldInput, double seconds) {
    steps.push_back({"hold input", [this, heldInput, seconds] {
        const bool isDone = secondsInStep() >= seconds && !isFirstFrameOfStep;
        input = isDone ? 0 : heldInput;
        return isDone;
    }});
}

// Looks around and draws every view twice, with culling and without. Culling may only leave out what
// cannot be seen, so both pictures have to be the same down to the last pixel.
void TestRunner::addCullingCheck(glm::vec3 position, bool isInCave) {
    struct State {
        int view = 0, attempts = 0;
        bool isReference = false;
        std::vector<uint8_t> reference;
        uint64_t facesWithout = 0, facesWith = 0;
    };
    auto state = std::make_shared<State>();
    steps.push_back({"compare culling", [this, position, isInCave, state] {
        constexpr int VIEWS = 40;
        // Other players do not stand still between two pictures, and lines of the chat fade away.
        game.showsEntities = game.showsHud = state->view == VIEWS;
        game.isTimeFrozen = state->view != VIEWS;
        if (state->view == VIEWS) {
            game.world.setCullingEnabled(true);
            metrics["culling_kept_percent"] = 100.0 * state->facesWith / std::max<uint64_t>(1, state->facesWithout);
            return true;
        }
        game.freeCameraMode = true;
        game.freeCamera.setPosition(isInCave ? cavePosition : aboveGround(position));
        game.freeCamera.setRotation(state->view * 47.0f, static_cast<float>(state->view * 29 % 178 - 89));
        state->isReference = !state->isReference;
        game.world.setCullingEnabled(!state->isReference);
        onFrameDrawn = [this, state] {
            std::vector<uint8_t> pixels = readPixels();
            if (state->isReference) {
                state->facesWithout += game.world.getFacesDrawn();
                state->reference = std::move(pixels);
                return;
            }
            state->facesWith += game.world.getFacesDrawn();
            if (pixels == state->reference) {
                state->view++;
                state->attempts = 0;
            } else if (++state->attempts == 5) { // a bot may have edited a block between the two pictures
                fail("Culling changed the picture of view " + std::to_string(state->view));
            }
        };
        return false;
    }});
}

void TestRunner::addWait(double seconds) {
    steps.push_back({"wait", [this, seconds] { return secondsInStep() >= seconds; }});
}

void TestRunner::addAction(const std::string& name, std::function<void()> action) {
    steps.push_back({name, [action] {
        action();
        return true;
    }});
}

void TestRunner::addBenchmark(const std::string& name, double seconds, float degreesPerSecond) {
    steps.push_back({"benchmark " + name, [this, name, seconds, degreesPerSecond] {
        if (isFirstFrameOfStep) {
            isSampling = true;
            frameMilliseconds.clear();
            gpuMilliseconds.clear();
            lastFrameEnd = Clock::now();
        }
        if (degreesPerSecond != 0.0f) {
            game.freeCamera.setRotation(static_cast<float>(secondsInStep()) * degreesPerSecond, -5.0f);
        }
        if (secondsInStep() < seconds) return false;

        isSampling = false;
        double total = 0;
        for (double sample : frameMilliseconds) total += sample;
        double gpuTotal = 0;
        for (double sample : gpuMilliseconds) gpuTotal += sample;
        metrics[name + "_frame_ms_avg"] = total / std::max<size_t>(1, frameMilliseconds.size());
        // "1% low": the slowest frame out of every hundred.
        metrics[name + "_frame_ms_p99"] = ProcessStats::percentile(frameMilliseconds, 0.99);
        metrics[name + "_gpu_ms_avg"] = gpuTotal / std::max<size_t>(1, gpuMilliseconds.size());
        return true;
    }});
}

// ---------------------------------------------------------------------------------------------
// Frame hooks
// ---------------------------------------------------------------------------------------------

void TestRunner::beginFrame() {
    while (!isFinished()) {
        const bool isStepDone = steps[currentStep].update();
        isFirstFrameOfStep = false;
        if (!isStepDone) break;
        std::cout << "[test] done: " << steps[currentStep].name << std::endl;
        currentStep++;
        stepStart = Clock::now();
        stepFirstFrame = frameIndex;
        isFirstFrameOfStep = true;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glViewport(0, 0, options.width, options.height);

    // A query result is read four frames later, when the GPU has surely finished it, so that
    // measuring does not make the CPU wait.
    const GLuint query = timeQueries[frameIndex % 4];
    if (frameIndex >= 4) {
        GLuint64 nanoseconds = 0;
        glGetQueryObjectui64v(query, GL_QUERY_RESULT, &nanoseconds);
        if (isSampling) gpuMilliseconds.push_back(nanoseconds / 1e6);
    }
    glBeginQuery(GL_TIME_ELAPSED, query);
}

void TestRunner::endFrame() {
    glEndQuery(GL_TIME_ELAPSED);
    frameIndex++;

    if (onFrameDrawn) std::exchange(onFrameDrawn, nullptr)();
    if (!pendingScreenshot.empty()) {
        writeScreenshot(pendingScreenshot);
        pendingScreenshot.clear();
    }
    for (GLenum error = glGetError(); error != GL_NO_ERROR; error = glGetError()) {
        openGLErrors++;
        std::cerr << "[test] OpenGL error 0x" << std::hex << error << std::dec << std::endl;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    const Clock::time_point now = Clock::now();
    if (isSampling) {
        frameMilliseconds.push_back(std::chrono::duration<double, std::milli>(now - lastFrameEnd).count());
    } else if (isLockstep() && !isWaitingForWorld) {
        // Play the scripted parts at a normal frame rate, like a real player would.
        std::this_thread::sleep_until(lastFrameEnd + std::chrono::microseconds(16667));
    }
    lastFrameEnd = Clock::now();
}

double TestRunner::secondsInStep() const {
    // In lockstep the scripts count frames, so that keys are held for the same number of ticks every time.
    if (isLockstep() && !isWaitingForWorld) return (frameIndex - stepFirstFrame) / 60.0;
    return std::chrono::duration<double>(Clock::now() - stepStart).count();
}

void TestRunner::fail(const std::string& reason) {
    failed = true;
    std::cerr << "[test] FAILED: " << reason << std::endl;
}

void APIENTRY TestRunner::onOpenGLMessage(GLenum, GLenum type, GLuint, GLenum severity,
                                          GLsizei, const GLchar* message, const void* userParam) {
    if (type != GL_DEBUG_TYPE_ERROR && severity != GL_DEBUG_SEVERITY_HIGH) return;
    const_cast<TestRunner*>(static_cast<const TestRunner*>(userParam))->openGLErrors++;
    std::cerr << "[test] OpenGL: " << message << std::endl;
}

std::vector<uint8_t> TestRunner::readPixels() const {
    std::vector<uint8_t> pixels(static_cast<size_t>(options.width) * options.height * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, options.width, options.height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    return pixels;
}

void TestRunner::writeScreenshot(const std::string& name) {
    const std::vector<uint8_t> pixels = readPixels();
    // OpenGL stores the bottom row first, PNG the top row.
    stbi_flip_vertically_on_write(true);
    const std::string path = (options.outputDirectory / (name + ".png")).string();
    if (!stbi_write_png(path.c_str(), options.width, options.height, 3, pixels.data(), options.width * 3)) {
        fail("Could not write " + path);
    }
}

int TestRunner::finish() {
    if (openGLErrors > 0) fail(std::to_string(openGLErrors) + " OpenGL errors");

    metrics["opengl_errors"] = openGLErrors;
    metrics["rss_mib"] = ProcessStats::residentMiB();
    metrics["rss_peak_mib"] = ProcessStats::peakResidentMiB();
    metrics["particles"] = static_cast<double>(game.particles.getCount());
    metrics["far_tiles_sent_twice"] = game.world.getFarTileRepeats();
    metrics["far_tiles"] = static_cast<double>(game.world.getFarTileCount());
    metrics["visibility_search_ms_max"] = game.world.getLongestSearch();
    metrics["gpu_buffers_mib"] = game.world.getGpuBufferBytes() / 1048576.0;

    std::ofstream file(options.outputDirectory / "metrics.json");
    file << "{\n  \"scenario\": \"" << options.testScenario << "\",\n";
    file << "  \"renderer\": \"" << glGetString(GL_RENDERER) << "\",\n";
    file << "  \"passed\": " << (failed ? "false" : "true");
    for (const auto& [name, value] : metrics) file << ",\n  \"" << name << "\": " << value;
    file << "\n}\n";

    std::cout << "[test] " << (failed ? "FAILED" : "passed") << std::endl;
    return failed ? 1 : 0;
}
