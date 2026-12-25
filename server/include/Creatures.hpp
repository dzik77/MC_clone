#pragma once
#include <EntityState.hpp>
#include <PhysicsEngine.hpp>
#include <World.hpp>
#include <ankerl/unordered_dense.h>
#include <optional>
#include <random>
#include <array>
#include <string>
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
    PlayerId prey = 0;           // whom a monster or an angry animal is after, 0 for nobody
    int angryTicks = 0;
    glm::vec3 home{0.0f};        // of a settler, who does not go far from it
    bool isRemoved = false;

    // Strangers, the things in the quiet places. Each is there for one player, the prey.
    std::string name;            // of the Double: that of a player with one letter wrong
    glm::vec3 lastPreyPosition{0.0f};
    bool isStranger() const { return type == EntityType::WATCHER || type == EntityType::LAMPLIGHTER || type == EntityType::DOUBLE; }
};

// What creatures know about a player.
struct PlayerSight {
    PlayerId id;
    DimensionId dimension;
    glm::vec3 position;
    bool isPrey; // alive and not in creative mode
    bool isAlive;
    float yaw, pitch;
    Creepiness creepiness;
    std::string name;
};

// What happened to players in one tick, for the server to carry out.
struct CreatureEvents {
    struct Hit { PlayerId player; float damage; };
    struct Touch { PlayerId player; EntityId item; };
    std::vector<Hit> hits;
    std::vector<Touch> touches;
    std::vector<PlayerId> lost; // the Lamplighter has reached them
};

class Creatures {
    public:

        using Worlds = std::array<World*, Dimension::COUNT>; // null where nobody has been yet
        // In some nights no monsters come. All animals stand still and look the same way, nobody knows at what.
        static bool isOddNight(bool isNight, uint32_t day) { return isNight && day % 9 == 4; }
        CreatureEvents update(const std::vector<PlayerSight>& players, const Worlds& worlds, bool isNight, uint32_t day, EntityId& nextId);

        // Puts new animals and monsters into the surroundings of the players, a few at a time.
        void spawnNear(const std::vector<PlayerSight>& players, World& world, bool isNight, EntityId& nextId);

        // Once per second: perhaps something comes to a player in a quiet place.
        void spawnStrangers(const std::vector<PlayerSight>& players, const Worlds& worlds, int rate, EntityId& nextId);

        EntityId add(EntityId id, EntityType type, DimensionId dimension, glm::vec3 position);
        EntityId drop(EntityId id, DimensionId dimension, glm::vec3 position, glm::vec3 velocity, ItemStack stack, int ticksUntilPickup);
        // Takes health away and pushes the creature. What it leaves behind is dropped when it dies.
        // Some animals go after the attacker, 0 for nobody.
        void hurt(EntityId id, float damage, glm::vec3 from, EntityId& nextId, bool leavesLoot = true, PlayerId attacker = 0);
        void remove(EntityId id) { all.erase(id); }
        // For tests: nothing but this appears.
        void setOnlyType(EntityType type) { onlyType = type; }

        Creature* find(EntityId id) { auto it = all.find(id); return it == all.end() ? nullptr : &it->second; }
        const ankerl::unordered_dense::map<EntityId, Creature>& getAll() const { return all; }
        bool isIn(DimensionId dimension, glm::ivec3 block) const; // any living creature
        bool isMonsterNear(DimensionId dimension, glm::vec3 position, float distance) const;

    private:

        static constexpr int LONGEST_LIFE_OF_ITEMS = 5 * 60 * 60; // ticks
        static constexpr size_t MOST_ITEMS = 2000;
        static constexpr float FORGET_DISTANCE = 128.0f; // further away from everybody, creatures disappear

        void think(Creature& creature, const std::vector<PlayerSight>& players, const World& world, CreatureEvents& events);
        void move(Creature& creature, const World& world);
        void swim(Creature& creature, const World& world);
        void spawnSettler(const PlayerSight& player, const World& world, EntityId& nextId);
        void spawnFish(const PlayerSight& player, const World& world, EntityId& nextId);
        void hunt(Creature& creature, const PlayerSight& player, CreatureEvents& events);
        void thinkStranger(Creature& creature, const std::vector<PlayerSight>& players, const World& world, CreatureEvents& events);
        static bool isSeen(glm::vec3 feet, DimensionId dimension, const std::vector<PlayerSight>& players, const World& world);
        std::string misspell(const std::string& name, const std::vector<PlayerSight>& players);
        float randomFloat() { return std::uniform_real_distribution<float>(0.0f, 1.0f)(random); }

        ankerl::unordered_dense::map<EntityId, Creature> all;
        std::optional<EntityType> onlyType;
        std::mt19937 random{std::random_device{}()};
};
