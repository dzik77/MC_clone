// How other players are drawn between the positions the server sends: with even speed, also when packets
// are late, lost or in the wrong order.
#include "check.hpp"
#include <Entities/RemoteEntities.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <random>

namespace {

    constexpr float SPEED = 4.317f; // blocks per second along x

    EntityState stateAt(uint32_t tick, float yaw = 0.0f) {
        EntityState state{};
        state.id = 7;
        state.position = glm::vec3(tick / 60.0f * SPEED, 64.0f, 0.0f);
        state.packedYaw = EntityState::packAngle(yaw);
        return state;
    }

    struct Arrival { double time; uint32_t tick; };

    // Plays the arrivals at 144 frames per second and checks the speed of every frame.
    void checkGlide(std::vector<Arrival> arrivals, float tolerance) {
        std::sort(arrivals.begin(), arrivals.end(), [](const Arrival& a, const Arrival& b) { return a.time < b.time; });
        RemoteEntities entities;
        entities.spawn(7, EntityType::PLAYER, "Ann");
        size_t next = 0;
        float last = 0.0f, slowest = 1e9f, fastest = 0.0f;
        constexpr float FRAME = 1.0f / 144.0f;
        for (int frame = 0; frame < 144 * 10; frame++) {
            const double now = frame * static_cast<double>(FRAME);
            while (next < arrivals.size() && arrivals[next].time <= now) {
                entities.synchronizeClock(arrivals[next].tick, now);
                entities.addState(arrivals[next].tick, stateAt(arrivals[next].tick));
                next++;
            }
            entities.update(now, FRAME);
            if (entities.getPoses().empty()) continue;
            const float x = entities.getPoses()[0].position.x;
            if (now > 2.0) {
                const float speed = (x - last) / FRAME;
                slowest = std::min(slowest, speed);
                fastest = std::max(fastest, speed);
            }
            last = x;
        }
        std::cout << "speed between " << slowest << " and " << fastest << ", should be " << SPEED << std::endl;
        CHECK(slowest > SPEED * (1.0f - tolerance));
        CHECK(fastest < SPEED * (1.0f + tolerance));
        CHECK(entities.getPoses()[0].walkAmount > 0.95f);
    }

}

int main() {

    std::mt19937 random(3);
    std::uniform_real_distribution<double> late(0.0, 0.03), chance(0.0, 1.0);
    std::vector<Arrival> perfect, bumpy;
    bool wasLost = false;
    for (uint32_t tick = 1000; tick < 1000 + 60 * 11; tick += 3) {
        const double sent = (tick - 1000) / 60.0 + 0.02;
        perfect.push_back({sent, tick});
        // Up to 30 ms late, and every tenth packet is lost. Two lost in a row are more than the delay of
        // 150 ms can hide: then the player stops for a moment.
        const bool isLost = !wasLost && chance(random) < 0.1;
        wasLost = isLost;
        if (!isLost) bumpy.push_back({sent + late(random), tick});
    }
    checkGlide(perfect, 0.02f);
    checkGlide(bumpy, 0.10f);

    // Turning takes the short way across the end of the circle.
    RemoteEntities entities;
    entities.spawn(7, EntityType::PLAYER, "Ann");
    entities.synchronizeClock(100, 0.0);
    entities.addState(100, stateAt(100, 350.0f));
    entities.addState(103, stateAt(103, 10.0f));
    entities.addState(101, stateAt(101, 180.0f)); // too late, has to be ignored
    entities.update((1.5 + 9.0) / 60.0, 0.01f);
    CHECK(entities.getPoses().size() == 1);
    CHECK(std::abs(std::remainder(entities.getPoses()[0].headYaw, 360.0f)) < 0.5f);

    // A jump over a long distance is not drawn as a flight.
    EntityState away = stateAt(106);
    away.position.x += 100.0f;
    entities.addState(106, away);
    entities.update((4.5 + 9.0) / 60.0, 0.01f);
    CHECK(entities.getPoses()[0].position.x < 50.0f);
    entities.despawn(7);
    entities.update(1.0, 0.01f);
    CHECK(entities.getPoses().empty());

    for (float angle : {0.0f, 179.9f, -179.9f, 725.0f, -1000.0f}) {
        CHECK(std::abs(std::remainder(EntityState::unpackAngle(EntityState::packAngle(angle)) - angle, 360.0f)) < 0.01f);
    }
    return testResult();

}
