#pragma once
#include <EntityState.hpp>
#include <ankerl/unordered_dense.h>
#include <deque>
#include <string>
#include <vector>

// How to draw one entity in this frame.
struct EntityPose {
    EntityId id = 0;
    EntityType type = EntityType::PLAYER;
    std::string name;
    glm::vec3 position{0.0f}; // of the feet
    float headYaw = 0.0f, headPitch = 0.0f;
    float bodyYaw = 0.0f;     // the body follows the head with a delay
    float walkPhase = 0.0f;   // grows with the distance walked, swings arms and legs
    float walkAmount = 0.0f;  // 0 standing, 1 walking
    Item heldItem = Item::NONE; // or the item itself, when it lies on the ground
    bool isHurt = false;
    glm::vec2 light{1.0f, 0.0f}; // where it stands, from the sky and from lamps, 0 to 1
};

// Moves the body behind the head and swings the limbs. Shared by the other players and your own
// body in the outside views.
class WalkAnimation {
    public:
        void update(EntityPose& pose, glm::vec3 velocity, float seconds);
    private:
        float bodyYaw = 0.0f, phase = 0.0f, amount = 0.0f;
        bool hasStarted = false;
};

// The other players and later the mobs, as far as the server has told us about them.
//
// The server sends positions 20 times per second. They are drawn 150 ms in the past, because then
// there is nearly always a later position too, and the entity can glide between the two, even when one
// packet got lost and the next is late.
class RemoteEntities {
    public:

        void spawn(EntityId id, EntityType type, std::string name);
        void despawn(EntityId id) { entities.erase(id); }
        void clear() { entities.clear(); hasClock = hasDrawnOffset = false; }

        // The tick says when the server measured the positions, `now` is the local time in seconds.
        void addState(uint32_t serverTick, const EntityState& state);
        void synchronizeClock(uint32_t serverTick, double now);

        // Once per frame.
        void update(double now, float frameSeconds);
        const std::vector<EntityPose>& getPoses() const { return poses; }
        double getPoseTime() const { return poseTime; } // the `now` that the poses belong to

    private:

        static constexpr double TICKS_PER_SECOND = 60.0;
        static constexpr double DELAY_TICKS = 9.0;
        static constexpr float TELEPORT_DISTANCE = 8.0f; // further in one step is a jump, not a walk

        struct Snapshot { uint32_t tick; EntityState state; };
        struct Entity {
            EntityType type;
            std::string name;
            std::deque<Snapshot> snapshots; // oldest first
            WalkAnimation animation;
        };

        ankerl::unordered_dense::map<EntityId, Entity> entities;
        std::vector<EntityPose> poses;
        double poseTime = 0.0;
        // Difference between the local clock and the server's, in ticks
        double clockOffset = 0.0;
        bool hasClock = false;
        double drawnOffset = 0.0; // follows clockOffset without jumps
        bool hasDrawnOffset = false;
};
