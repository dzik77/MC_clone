#pragma once
#include <glad/glad.h>
#include <Entities/RemoteEntities.hpp>
#include <Game/LaunchOptions.hpp>
#include <Inventory.hpp>
#include <chrono>
#include <cstdint>
#include <functional>
#include <glm/glm.hpp>
#include <map>
#include <optional>
#include <memory>
#include <string>
#include <vector>

class Game;

// Plays a scripted scenario inside the real game loop, so tests run the same code as a player.
//
// The window stays hidden. Pixels of a hidden window are undefined in OpenGL, so everything is
// drawn into an offscreen framebuffer and the screenshots are read back from there.
//
// Game::run calls beginFrame before anything is drawn and endFrame after the last draw call.
class TestRunner {
    public:

        TestRunner(Game& game, const LaunchOptions& options);
        ~TestRunner();

        void beginFrame();
        void endFrame();

        bool isFinished() const { return currentStep >= steps.size() || failed; }
        // One game tick per frame instead of real time. The movement scenario and the benchmark use real time.
        bool isLockstep() const { return options.testScenario == "smoke"; }
        // The scripted keys, see PlayerInput.
        uint8_t getInput() const { return input; }

        void fail(const std::string& reason);
        // Writes metrics.json and returns the exit code of the process.
        int finish();

        // Counts OpenGL errors reported by the driver. Installed only outside benchmarks, because
        // synchronous debug output slows the driver down.
        static void APIENTRY onOpenGLMessage(GLenum source, GLenum type, GLuint id, GLenum severity,
                                             GLsizei length, const GLchar* message, const void* userParam);

    private:

        using Clock = std::chrono::steady_clock;

        // A step runs once per frame until it returns true.
        struct Step {
            std::string name;
            std::function<bool()> update;
        };

        Game& game;
        LaunchOptions options;
        std::vector<Step> steps;
        size_t currentStep = 0;
        Clock::time_point stepStart;
        Clock::time_point runStart;
        bool isFirstFrameOfStep = true;
        bool failed = false;
        bool isWaitingForWorld = false;
        uint8_t input = 0;
        std::string pendingScreenshot;
        std::function<void()> onFrameDrawn; // called once, before the picture is gone
        glm::vec3 playerStart{0.0f};
        int correctionsBefore = 0;
        void expectNoCorrections();
        float findFreeDirection() const;
        glm::ivec3 targetBlock{0};
        glm::vec3 cavePosition{0.0f};

        GLuint framebuffer = 0, colorTexture = 0, depthBuffer = 0;
        GLuint timeQueries[4] = {};
        uint64_t frameIndex = 0;
        uint64_t stepFirstFrame = 0;

        std::map<std::string, double> metrics;
        int openGLErrors = 0;

        // Frame time samples of the benchmark section that is running now.
        bool isSampling = false;
        Clock::time_point lastFrameEnd;
        std::vector<double> frameMilliseconds;
        std::vector<double> gpuMilliseconds;

        double secondsInStep() const;

        // Building blocks for scenarios
        void addWaitUntilLoaded();
        // Places are relative to where the player starts and to the ground there.
        // The quiet places: ways along the floor, from the player to the nearest place that fits
        using Fits = std::function<bool(glm::ivec3 place, int steps)>;
        std::vector<glm::vec3> findWay(const Fits& fits) const;
        void addWalk(const std::string& name, Fits fits);
        void buildQuietScenario();
        void buildStrangersScenario();
        void buildOddNightScenario();
        void addEnterForestDoor();
        glm::vec3 aboveGround(glm::vec3 offset) const;
        void addCamera(glm::vec3 position, float yaw, float pitch);
        void addReturnToStart(float yaw, float pitch);
        void addScreenshot(const std::string& name);
        void addHoldInput(uint8_t heldInput, double seconds);
        void addWait(double seconds);
        void addAction(const std::string& name, std::function<void()> action);
        void buildPlayersScenario();
        void buildMenusScenario();
        void buildSurvivalScenario();
        void buildAnimalsScenario();
        void buildCreatureScenario();
        void buildLookScenario();
        void buildLightScenario();
        void buildParticlesScenario();
        void buildSwimScenario();
        void buildWaterScenario();
        void buildChatScenario();
        void buildMapScenario();
        void buildFarmScenario();
        void buildBedScenario();
        void buildDoorScenario();
        void buildSaplingScenario();
        void buildTravelScenario();
        std::optional<glm::ivec3> findCave() const;
        void buildMonstersScenario();
        void addWaitFor(const std::string& name, double seconds, std::function<bool()> condition);
        void addGive(std::vector<Item> items);
        void addFall(float height);
        std::shared_ptr<GameMode> addStartFlying();
        void addWaitForCreature(EntityType type);
        void addGoTo(EntityType type, float distance);
        void addAttack(EntityType type);
        const EntityPose* findCreature(EntityType type) const;
        void lookAt(glm::vec3 target);
        void lookAtCreature(EntityType type);
        void lookAtPlayer(const EntityPose& pose);
        void addCullingCheck(glm::vec3 position, bool isInCave = false);
        void addBenchmark(const std::string& name, double seconds, float degreesPerSecond = 0.0f);

        void buildSmokeScenario();
        void buildBenchScenario();
        void buildMovementScenario();

        std::vector<uint8_t> readPixels() const;
        size_t particlesBefore = 0;
        void writeScreenshot(const std::string& name);
};
