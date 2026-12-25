// The real Player in small pools: getting out of the water has to be possible, but not a way to fly.
#include "check.hpp"
#include <Engine/Player.hpp>

namespace {
    // Water up to and including y = 9 in front of a bank at x >= 2, which is as high as wanted.
    class Pool : public IWorldAccessor {
        public:
            int bottom = 0, bankTop = 9;
            Block getBlockAt(const glm::ivec3& p) const override {
                if (p.y < bottom || (p.x >= 2 && p.y <= bankTop)) return Block::STONE;
                return p.y <= 9 ? Block::WATER : Block::AIR;
            }
            void updateBlock(glm::ivec3, Block) override {}
    };

    // How many ticks it takes to stand on the bank. -1 if that does not work within ten seconds.
    int ticksToClimbOut(const Pool& pool) {
        Pool world = pool;
        Player player;
        player.initialize(&world);
        player.setPosition({0.5f, static_cast<float>(std::max(world.bottom, 7)), 0.5f});
        player.setRotation(0.0f, 0.0f); // towards the bank
        for (int tick = 0; tick < 600; tick++) {
            player.move(PlayerInput::FORWARD | PlayerInput::JUMP);
            if (player.getPosition().x > 2.5f) return tick;
        }
        return -1;
    }
}

int main() {
    for (int bottom : {0, 8, 9}) { // deep, two blocks and one block of water
        Pool pool;
        pool.bottom = bottom;
        for (int bankTop : {9, 10}) { // level with the water, and one block higher like the ice around a hole
            pool.bankTop = bankTop;
            const int ticks = ticksToClimbOut(pool);
            std::cout << "bottom " << bottom << ", bank " << bankTop << ": " << ticks << " ticks" << std::endl;
            CHECK(ticks >= 0);
        }
        pool.bankTop = 12; // three blocks are a wall
        CHECK(ticksToClimbOut(pool) == -1);
    }

    // Swimming up along a wall is not faster than in open water.
    float heights[2];
    for (bool isAtWall : {false, true}) {
        Pool pool;
        pool.bottom = -100;
        pool.bankTop = isAtWall ? 50 : -1000;
        Player player;
        player.initialize(&pool);
        player.setPosition({1.6f, -90.0f, 0.5f});
        player.setRotation(0.0f, 0.0f);
        for (int tick = 0; tick < 300; tick++) player.move(PlayerInput::FORWARD | PlayerInput::JUMP);
        heights[isAtWall] = player.getPosition().y;
    }
    CHECK(std::abs(heights[0] - heights[1]) < 0.5f);
    return testResult();
}
