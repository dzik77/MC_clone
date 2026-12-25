#pragma once
#include <EntityState.hpp>
#include <PhysicsEngine.hpp>
#include <World.hpp>
#include <ankerl/unordered_dense.h>
#include <random>
#include <vector>

// Everything on the server that moves by itself: animals, monsters and things lying on the ground.
struct Creature {
    EntityType type = EntityType::ITEM;
    DimensionId dimension = 0;
    Entity body;
    float yaw = 0.0f, pitch = 0.0f;
    float health = 10.0f;
    ItemStack stack;             // only for items
    int age = 0;                 // in ticks
    int hurtTicks = 0;           // shown in red, and fleeing
    int attackCooldown = 0;
    int ticksUntilDecision = 0;
    float heading = 0.0f;        // where it wants to go, in degrees
    bool isWalking = false;
    PlayerId prey = 0;           // whom a monster is after, 0 for nobody
    bool isRemoved = false;
};

// What creatures know about a player.
struct PlayerSight {
    PlayerId id;
    DimensionId dimension;
    glm::vec3 position;
    bool isPrey; // alive and not in creative mode
};

// What happened to players in one tick, for the server to carry out.
struct CreatureEvents {
    struct Hit { PlayerId player; float damage; };
    struct Touch { PlayerId player; EntityId item; };
    std::vector<Hit> hits;
    std::vector<Touch> touches;
};

class Creatures {
    public:

        CreatureEvents update(const std::vector<PlayerSight>& players, World& world, bool isNight, EntityId& nextId);

        // Puts new animals and monsters into the surroundings of the players, a few at a time.
        void spawnNear(const std::vector<PlayerSight>& players, World& world, bool isNight, EntityId& nextId);

        EntityId add(EntityId id, EntityType type, DimensionId dimension, glm::vec3 position);
        EntityId drop(EntityId id, DimensionId dimension, glm::vec3 position, glm::vec3 velocity, ItemStack stack, int ticksUntilPickup);
        // Takes health away and pushes the creature. What it leaves behind is dropped when it dies.
        void hurt(EntityId id, float damage, glm::vec3 from, EntityId& nextId, bool leavesLoot = true);
        void remove(EntityId id) { all.erase(id); }

        Creature* find(EntityId id) { auto it = all.find(id); return it == all.end() ? nullptr : &it->second; }
        const ankerl::unordered_dense::map<EntityId, Creature>& getAll() const { return all; }

    private:

        static constexpr int LONGEST_LIFE_OF_ITEMS = 5 * 60 * 60; // ticks
        static constexpr size_t MOST_ITEMS = 2000;
        static constexpr float FORGET_DISTANCE = 128.0f; // further away from everybody, creatures disappear

        void think(Creature& creature, const std::vector<PlayerSight>& players, const World& world, CreatureEvents& events);
        void move(Creature& creature, const World& world);
        float randomFloat() { return std::uniform_real_distribution<float>(0.0f, 1.0f)(random); }

        ankerl::unordered_dense::map<EntityId, Creature> all;
        std::mt19937 random{std::random_device{}()};
};
