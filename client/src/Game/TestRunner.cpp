#include <Game/TestRunner.hpp>
#include <Game/Game.hpp>
#include <ProcessStats.hpp>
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
    addCamera(glm::vec3(0.0f, 200.0f, 0.0f), -45.0f, -35.0f);
    addScreenshot("above");
    addCamera(glm::vec3(8.0f, 110.0f, 8.0f), 60.0f, -20.0f);
    addScreenshot("hillside");
    addCullingCheck(glm::vec3(8.0f, 110.0f, 8.0f));
    addCullingCheck(glm::vec3(-70.3f, 75.5f, 40.7f)); // low, between the hills
    addAction("walk again", [this] {
        game.freeCameraMode = false;
        game.player.setPosition(playerStart);
        game.player.setRotation(0.0f, -35.0f);
    });
    addWait(0.5);
    addAction("aim", [this] {
        const RaycastResult aim = raycast(game.player.camera.getPosition(), game.player.camera.getFront(), 5.0f, game.world);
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
    addAction("aim again", [this] {
        // On a slope the ray can leave the hole, so ask where the new block belongs.
        const RaycastResult aim = raycast(game.player.camera.getPosition(), game.player.camera.getFront(), 5.0f, game.world);
        if (!aim.hit) return fail("Nothing to place a block against");
        targetBlock = glm::ivec3(aim.placementVoxel);
    });
    addHoldInput(PlayerInput::PLACE, 0.0);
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
    });
    addWaitUntilLoaded();
    addScreenshot("walked");
}

void TestRunner::buildBenchScenario() {
    addWaitUntilLoaded();
    addCamera(glm::vec3(0.0f, 100.0f, 0.0f), 0.0f, -5.0f);
    addWait(1.0);
    addBenchmark("horizon", 3.0);
    addAction("count faces", [this] { metrics["horizon_faces"] = static_cast<double>(game.world.getFacesDrawn()); });
    addScreenshot("horizon");
    addBenchmark("turning", 4.0, 90.0f);
    addCamera(glm::vec3(0.0f, 220.0f, 0.0f), 45.0f, -40.0f);
    addWait(0.5);
    addBenchmark("above", 3.0);
    addScreenshot("above");
    addCamera(glm::vec3(0.0f, 100.0f, 0.0f), 0.0f, -89.0f);
    addWait(0.5);
    addBenchmark("ground", 2.0);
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
            if (secondsInStep() > LOAD_TIMEOUT_SECONDS) fail("The world did not finish loading");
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

void TestRunner::addCamera(glm::vec3 position, float yaw, float pitch) {
    steps.push_back({"camera", [this, position, yaw, pitch] {
        game.freeCameraMode = true;
        game.freeCamera.setPosition(position);
        game.freeCamera.setRotation(yaw, pitch);
        return true;
    }});
}

void TestRunner::addScreenshot(const std::string& name) {
    steps.push_back({"screenshot " + name, [this, name] {
        // Let one full frame pass so changes made by the step before are visible.
        if (isFirstFrameOfStep) {
            pendingScreenshot = name;
            return false;
        }
        return true;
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
void TestRunner::addCullingCheck(glm::vec3 position) {
    struct State {
        int view = 0, attempts = 0;
        bool isReference = false;
        std::vector<uint8_t> reference;
        uint64_t facesWithout = 0, facesWith = 0;
    };
    auto state = std::make_shared<State>();
    steps.push_back({"compare culling", [this, position, state] {
        constexpr int VIEWS = 40;
        if (state->view == VIEWS) {
            game.world.setCullingEnabled(true);
            metrics["culling_kept_percent"] = 100.0 * state->facesWith / std::max<uint64_t>(1, state->facesWithout);
            return true;
        }
        game.freeCameraMode = true;
        game.freeCamera.setPosition(position);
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
    } else if (options.testScenario != "bench" && !isWaitingForWorld) {
        // Play the scripted parts at a normal frame rate, like a real player would.
        std::this_thread::sleep_until(lastFrameEnd + std::chrono::microseconds(16667));
    }
    lastFrameEnd = Clock::now();
}

double TestRunner::secondsInStep() const {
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
