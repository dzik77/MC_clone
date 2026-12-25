// Movement and ray casts in a small hand-made world.
#include "check.hpp"
#include <PhysicsEngine.hpp>
#include <cmath>
#include <random>

namespace {
    // Ground below y = 10, a wall at x = 5, and a ceiling at y = 14 over negative x.
    class TestWorld : public IWorldAccessor {
        public:
            Block getBlockAt(const glm::ivec3& p) const override {
                const bool isSolid = p.y < 10 || p.x == 5 || (p.y == 14 && p.x < 0);
                return isSolid ? Block::STONE : Block::AIR;
            }
            void updateBlock(glm::ivec3, Block) override {}
    };

    Entity playerAt(glm::vec3 position) {
        Entity entity{};
        entity.position = position;
        setBoundingBoxForPlayer(entity);
        return entity;
    }

    bool isInsideBlock(const Entity& entity, const IWorldAccessor& world) {
        constexpr float TOLERANCE = 1e-3f;
        const glm::ivec3 low = glm::floor(entity.boundingBox.min + TOLERANCE), high = glm::floor(entity.boundingBox.max - TOLERANCE);
        for (int x = low.x; x <= high.x; x++)
            for (int y = low.y; y <= high.y; y++)
                for (int z = low.z; z <= high.z; z++)
                    if (isSolid(world.getBlockAt({x, y, z}))) return true;
        return false;
    }
}

int main() {
    TestWorld world;

    // Falling stops exactly on the ground.
    Entity falling = playerAt({0.5f, 12.0f, 0.5f});
    for (int i = 0; i < 120; i++) {
        applyGravity(falling, 1.0f / 60.0f);
        updateEntity(falling, 1.0f / 60.0f, world);
        falling.onGround = checkOnGround(falling, world);
    }
    CHECK(falling.onGround);
    CHECK(std::abs(falling.position.y - 10.0f) < 1e-3f);

    // The wall stops sideways movement at half the player's width, even at high speed.
    Entity runner = playerAt({2.5f, 10.0f, 0.5f});
    runner.velocity = {500.0f, 0.0f, 0.0f};
    updateEntity(runner, 1.0f, world);
    CHECK(std::abs(runner.position.x - 4.7f) < 1e-3f);

    // Jumping under a ceiling stops at the ceiling.
    Entity jumper = playerAt({-3.5f, 10.0f, 0.5f});
    jumper.velocity = {0.0f, 50.0f, 0.0f};
    updateEntity(jumper, 1.0f, world);
    CHECK(std::abs(jumper.position.y - (14.0f - 1.8f)) < 1e-3f);

    // A door that closed on the edge of a body: it can go back, but not through.
    for (float inside : {0.03f, 0.4f}) {
        Entity caught = playerAt({4.7f + inside, 10.0f, 0.5f});
        caught.velocity = {3.0f, 0.0f, 0.0f};
        updateEntity(caught, 1.0f, world);
        CHECK(std::abs(caught.position.x - 4.7f - inside) < 1e-3f);
        caught.velocity = {-1.0f, 0.0f, 0.0f};
        updateEntity(caught, 1.0f, world);
        CHECK(std::abs(caught.position.x - 3.7f - inside) < 1e-3f);
        caught.velocity = {3.0f, 0.0f, 0.0f};
        updateEntity(caught, 1.0f, world);
        CHECK(std::abs(caught.position.x - 4.7f) < 1e-3f);
    }

    // However it moves, a player never ends up inside a block.
    std::mt19937 random(3);
    std::uniform_real_distribution<float> speed(-30.0f, 30.0f);
    Entity wanderer = playerAt({0.5f, 11.0f, 0.5f});
    int timesInside = 0;
    for (int i = 0; i < 20000; i++) {
        wanderer.velocity = {speed(random), speed(random), speed(random)};
        updateEntity(wanderer, 1.0f / 60.0f, world);
        timesInside += isInsideBlock(wanderer, world);
    }
    CHECK(timesInside == 0);

    // Ray casts: the hit block and the free block in front of it.
    const RaycastResult down = raycast({0.5f, 11.6f, 0.5f}, {0.0f, -1.0f, 0.0f}, 5.0f, world);
    CHECK(down.hit && glm::ivec3(down.hitVoxel) == glm::ivec3(0, 9, 0));
    CHECK(glm::ivec3(down.placementVoxel) == glm::ivec3(0, 10, 0));
    CHECK(!raycast({0.5f, 11.6f, 0.5f}, {0.0f, 1.0f, 0.0f}, 5.0f, world).hit);
    return testResult();
}
