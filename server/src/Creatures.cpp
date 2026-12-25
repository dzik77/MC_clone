#include <Creatures.hpp>
#include <Water.hpp>
#include <ChunkMath.hpp>
#include <algorithm>
#include <climits>
#include <cmath>

namespace {

    constexpr float TICK = 1.0f / 60.0f;
    constexpr float SIGHT = 18.0f;

    // What makes one kind different from another. Speeds in blocks per second, a player walks 4.3.
    struct Nature {
        float health;
        float wanderSpeed, fastSpeed; // fast when fleeing or hunting
        float damage;                 // of one bite, 0 for those that never bite
        bool isMonster;               // hunts everybody it sees. The others with damage only bite back.
        bool climbs;                  // walks up walls
        Item loot;
        int leastLoot;                // up to two more
    };
    const Nature& natureOf(EntityType type) {
        static constexpr Nature GRAZER{8.0f, 1.2f, 3.4f, 0.0f, false, false, Item::RAW_MEAT, 1};
        static constexpr Nature CLUCKER{4.0f, 1.0f, 3.2f, 0.0f, false, false, Item::RAW_MEAT, 0};
        static constexpr Nature BRISTLER{14.0f, 1.1f, 3.8f, 4.0f, false, false, Item::RAW_MEAT, 2};
        static constexpr Nature FISH{3.0f, 1.0f, 3.0f, 0.0f, false, false, Item::RAW_MEAT, 0};
        static constexpr Nature SETTLER{20.0f, 1.3f, 3.6f, 0.0f, false, false, Item::APPLE, 0};
        static constexpr Nature GHOUL{20.0f, 1.2f, 3.1f, 3.0f, true, false, Item::BONE, 0};
        static constexpr Nature SKITTER{12.0f, 1.6f, 3.9f, 2.0f, true, true, Item::BONE, 0};
        switch (type) {
            case EntityType::CLUCKER: return CLUCKER;
            case EntityType::BRISTLER: return BRISTLER;
            case EntityType::FISH: return FISH;
            case EntityType::SETTLER: return SETTLER;
            case EntityType::GHOUL: return GHOUL;
            case EntityType::SKITTER: return SKITTER;
            default: return GRAZER;
        }
    }

    void setBox(Creature& creature) {
        const glm::vec2 size = sizeOf(creature.type);
        creature.body.boundingBox.min = creature.body.position - glm::vec3(size.x / 2, 0.0f, size.x / 2);
        creature.body.boundingBox.max = creature.body.position + glm::vec3(size.x / 2, size.y, size.x / 2);
    }

}

EntityId Creatures::add(EntityId id, EntityType type, DimensionId dimension, glm::vec3 position) {
    Creature& creature = all[id];
    creature.type = type;
    creature.dimension = dimension;
    creature.body.position = position;
    creature.body.velocity = glm::vec3(0.0f);
    creature.yaw = creature.heading = randomFloat() * 360.0f;
    creature.health = natureOf(type).health;
    setBox(creature);
    return id;
}

EntityId Creatures::drop(EntityId id, DimensionId dimension, glm::vec3 position, glm::vec3 velocity, ItemStack stack, int ticksUntilPickup) {
    if (stack.isEmpty()) return 0;
    // Equal things close together become one, and when there are too many, the oldest makes room.
    size_t items = 0;
    std::pair<int, EntityId> oldest{INT_MIN, 0};
    for (auto& [otherId, other] : all) {
        if (other.type != EntityType::ITEM || other.isRemoved) continue;
        items++;
        oldest = std::max(oldest, {other.age, otherId});
        const bool isTogether = other.dimension == dimension && other.stack.item == stack.item && glm::distance(other.body.position, position) < 0.8f;
        if (!isTogether || other.stack.count + stack.count > infoOf(stack.item).maxCount) continue;
        other.stack.count = static_cast<uint8_t>(other.stack.count + stack.count);
        other.age = std::min(other.age, -ticksUntilPickup);
        return otherId;
    }
    if (items >= MOST_ITEMS) all.erase(oldest.second);
    add(id, EntityType::ITEM, dimension, position);
    Creature& item = all[id];
    item.stack = stack;
    item.body.velocity = velocity;
    item.age = -ticksUntilPickup;
    return id;
}

void Creatures::hurt(EntityId id, float damage, glm::vec3 from, EntityId& nextId, bool leavesLoot, PlayerId attacker) {
    Creature* creature = find(id);
    if (!creature || creature->type == EntityType::ITEM || creature->isRemoved) return;
    if (creature->isStranger()) { // there was nothing there
        creature->isRemoved = true;
        return;
    }
    creature->health -= damage;
    creature->hurtTicks = 180;
    glm::vec3 away = creature->body.position - from;
    away.y = 0.0f;
    away = glm::length(away) > 0.01f ? glm::normalize(away) : glm::vec3(1.0f, 0.0f, 0.0f);
    creature->body.velocity = away * 6.0f + glm::vec3(0.0f, 5.0f, 0.0f);
    creature->heading = glm::degrees(std::atan2(away.z, away.x));
    creature->isWalking = true;
    creature->ticksUntilDecision = 60;
    const Nature& nature = natureOf(creature->type);
    if (attacker != 0 && nature.damage > 0.0f && !nature.isMonster) {
        creature->prey = attacker;
        creature->angryTicks = 12 * 60;
        creature->attackCooldown = 40; // time to step back
    }
    if (creature->health > 0.0f) return;

    creature->isRemoved = true;
    if (!leavesLoot) return;
    const ItemStack loot{nature.loot, static_cast<uint8_t>(random() % 3 + nature.leastLoot)};
    const glm::vec3 position = creature->body.position + glm::vec3(0.0f, 0.5f, 0.0f);
    drop(nextId++, creature->dimension, position, {0.0f, 3.0f, 0.0f}, loot, 30); // creature points nowhere after this
}

CreatureEvents Creatures::update(const std::vector<PlayerSight>& players, const Worlds& worlds, bool isNight, uint32_t day, EntityId& nextId) {
    const bool isOdd = isOddNight(isNight, day);
    CreatureEvents events;
    std::vector<EntityId> gone, burnt;
    for (auto& [id, creature] : all) {
        creature.age++;
        creature.hurtTicks = std::max(0, creature.hurtTicks - 1);
        creature.attackCooldown = std::max(0, creature.attackCooldown - 1);

        float nearest = FORGET_DISTANCE;
        for (const PlayerSight& player : players) {
            if (player.dimension != creature.dimension) continue;
            const float distance = glm::distance(player.position + glm::vec3(0.0f, 0.8f, 0.0f), creature.body.position);
            nearest = std::min(nearest, distance);
            // Also out of a hole next to the player
            const glm::vec3 way = creature.body.position - player.position;
            const bool isInReach = glm::length(glm::vec2(way.x, way.z)) < 1.6f && way.y > -1.6f && way.y < 2.0f;
            if (creature.type == EntityType::ITEM && creature.age > 0 && isInReach) events.touches.push_back({player.id, id});
        }
        // Things stay where they are when everybody has left, also after a restart. Only creatures disappear.
        const bool isForgotten = nearest >= FORGET_DISTANCE && creature.type != EntityType::ITEM;
        const bool isTooOld = creature.type == EntityType::ITEM && creature.age > LONGEST_LIFE_OF_ITEMS;
        if (creature.isRemoved || isForgotten || isTooOld || creature.body.position.y < -20.0f) {
            gone.push_back(id);
            continue;
        }
        if (!worlds[creature.dimension] || !worlds[creature.dimension]->isGenerated(ChunkMath::columnOf(creature.body.position))) {
            creature.age--; // waits for the ground, and does not grow older while nobody is there
            continue;
        }
        World& world = *worlds[creature.dimension];
        if (creature.isStranger()) {
            thinkStranger(creature, players, world, events);
            continue;
        }
        if (creature.type == EntityType::FISH) {
            swim(creature, world);
            if (creature.age % 60 == 0 && !isLiquid(world.getBlockAt(glm::floor(creature.body.position + glm::vec3(0.0f, 0.1f, 0.0f))))) burnt.push_back(id); // no air to breathe
            continue;
        }
        if (creature.type != EntityType::ITEM && creature.type != EntityType::SETTLER && !natureOf(creature.type).isMonster && isOdd && creature.hurtTicks == 0) {
            creature.isWalking = false;
            creature.heading = static_cast<float>(day * 73 % 360);
            creature.pitch = 0.0f;
        } else if (creature.type != EntityType::ITEM) {
            think(creature, players, world, events);
        }
        move(creature, world);
        // Monsters do not survive the morning, unless they are below a roof.
        if (creature.type != EntityType::ITEM && natureOf(creature.type).isMonster && !isNight && creature.age % 60 == 0 && world.isUnderSky(glm::floor(creature.body.position), true)) burnt.push_back(id);
        if (creature.age % 30 == 0 && world.getBlockAt(glm::floor(creature.body.position)) == Block::LAVA) burnt.push_back(id);
    }
    for (EntityId id : gone) all.erase(id);
    for (EntityId id : burnt) {
        if (Creature* creature = find(id); creature && creature->type == EntityType::ITEM) creature->isRemoved = true;
        else hurt(id, 5.0f, creature ? creature->body.position : glm::vec3(0.0f), nextId, false);
    }
    return events;
}

bool Creatures::isIn(DimensionId dimension, glm::ivec3 block) const {
    const glm::vec3 lowest(block), highest = lowest + 1.0f;
    return std::any_of(all.begin(), all.end(), [&](const auto& entry) {
        const Creature& creature = entry.second;
        const AABB& box = creature.body.boundingBox;
        return isLiving(creature.type) && creature.dimension == dimension && glm::all(glm::lessThan(box.min, highest)) && glm::all(glm::greaterThan(box.max, lowest));
    });
}

bool Creatures::isMonsterNear(DimensionId dimension, glm::vec3 position, float distance) const {
    return std::any_of(all.begin(), all.end(), [&](const auto& entry) {
        const Creature& creature = entry.second;
        return isLiving(creature.type) && !creature.isStranger() && natureOf(creature.type).isMonster && creature.dimension == dimension
            && glm::distance(creature.body.position, position) < distance;
    });
}

void Creatures::think(Creature& creature, const std::vector<PlayerSight>& players, const World& world, CreatureEvents& events) {

    const glm::vec3 position = creature.body.position;
    const Nature& nature = natureOf(creature.type);
    if (!nature.isMonster && creature.prey != 0 && --creature.angryTicks <= 0) creature.prey = 0;
    if (nature.isMonster) {
        // Looks around twice a second. Walls hide a player, but whoever has been seen is followed for a while.
        if (creature.age % 30 == 0) {
            float nearest = SIGHT;
            PlayerId seen = 0;
            for (const PlayerSight& player : players) {
                if (!player.isPrey || player.dimension != creature.dimension) continue;
                // At least so high that a single step in the ground hides nobody from the low ones
                const glm::vec3 eyes = position + glm::vec3(0.0f, std::max(1.3f, sizeOf(creature.type).y * 0.9f), 0.0f), way = player.position + glm::vec3(0.0f, 1.5f, 0.0f) - eyes;
                const float distance = glm::length(way);
                if (distance >= nearest || (player.id != creature.prey && distance > 0.1f && raycast(eyes, way / distance, distance, world).hit)) continue;
                nearest = distance;
                seen = player.id;
            }
            creature.prey = seen;
        }
    }
    if (creature.prey != 0) {
        const auto prey = std::find_if(players.begin(), players.end(), [&](const PlayerSight& player) { return player.id == creature.prey; });
        const bool isThere = prey != players.end() && prey->isPrey && prey->dimension == creature.dimension && glm::distance(prey->position, position) < 2.0f * SIGHT;
        if (isThere) return hunt(creature, *prey, events);
        creature.prey = 0;
    }

    if (creature.type == EntityType::SETTLER && creature.hurtTicks == 0) {
        // Stops and looks at whoever comes close.
        for (const PlayerSight& player : players) {
            const glm::vec3 way = player.position - position;
            if (player.dimension != creature.dimension || !player.isAlive || glm::length(way) > 4.0f) continue;
            creature.isWalking = false;
            creature.heading = glm::degrees(std::atan2(way.z, way.x));
            creature.pitch = std::clamp(glm::degrees(std::atan2(way.y, glm::length(glm::vec2(way.x, way.z)))), -40.0f, 40.0f);
            creature.ticksUntilDecision = 30;
            return;
        }
        const glm::vec2 back(creature.home.x - position.x, creature.home.z - position.z);
        if (glm::length(back) > 22.0f && creature.ticksUntilDecision <= 0) {
            creature.heading = glm::degrees(std::atan2(back.y, back.x));
            creature.pitch = 0.0f;
            creature.isWalking = true;
            creature.ticksUntilDecision = 180;
        }
    }
    if (creature.ticksUntilDecision-- <= 0) {
        creature.isWalking = randomFloat() < 0.45f;
        if (creature.isWalking) creature.heading = randomFloat() * 360.0f;
        creature.pitch = !creature.isWalking && !nature.isMonster && creature.type != EntityType::SETTLER && randomFloat() < 0.6f ? -55.0f : 0.0f; // eats
        creature.ticksUntilDecision = 60 + static_cast<int>(random() % 180);
    }
    // Turns round at a drop or at the water, except in a panic.
    if (creature.isWalking && creature.hurtTicks == 0 && creature.age % 6 == 0) {
        const float angle = glm::radians(creature.heading);
        const glm::ivec3 ahead = glm::floor(position + glm::vec3(std::cos(angle), 0.0f, std::sin(angle)));
        bool hasGround = false;
        for (int depth = -1; depth <= 3; depth++) hasGround = hasGround || isSolid(world.getBlockAt(ahead - glm::ivec3(0, depth, 0)));
        if (!hasGround || isLiquid(world.getBlockAt(ahead - glm::ivec3(0, 1, 0)))) creature.heading += 120.0f + randomFloat() * 120.0f;
    }

}

void Creatures::hunt(Creature& creature, const PlayerSight& player, CreatureEvents& events) {
    const glm::vec3 way = player.position - creature.body.position;
    const float distance = glm::length(glm::vec2(way.x, way.z));
    creature.heading = glm::degrees(std::atan2(way.z, way.x));
    creature.pitch = 0.0f;
    creature.isWalking = distance > 0.8f || way.y > 1.2f; // right below somebody it still tries to climb up
    if (distance < 1.0f + sizeOf(creature.type).x / 2 && std::abs(way.y) < 1.6f && creature.attackCooldown == 0) {
        events.hits.push_back({player.id, natureOf(creature.type).damage});
        creature.attackCooldown = 60;
    }
}

// Fish swim up and down as well. Out of the water they jump about helplessly.
void Creatures::swim(Creature& creature, const World& world) {
    Entity& body = creature.body;
    const auto isWet = [&](glm::vec3 place) { return isWater(world.getBlockAt(glm::floor(place))); };
    const auto wayOf = [&] {
        const float yaw = glm::radians(creature.heading), pitch = glm::radians(creature.pitch);
        return glm::vec3(std::cos(yaw) * std::cos(pitch), std::sin(pitch), std::sin(yaw) * std::cos(pitch));
    };
    if (isWet(body.position + glm::vec3(0.0f, 0.1f, 0.0f))) {
        if (creature.ticksUntilDecision-- <= 0) {
            creature.heading += (randomFloat() - 0.5f) * 140.0f;
            creature.pitch = (randomFloat() - 0.5f) * 40.0f;
            creature.ticksUntilDecision = 60 + static_cast<int>(random() % 240);
        }
        // Looks one block ahead for the shore, the ground and the surface.
        if (creature.age % 6 == 0) {
            for (int attempt = 0; attempt < 6 && !isWet(body.position + wayOf() + glm::vec3(0.0f, 0.4f, 0.0f)); attempt++) {
                creature.heading += 50.0f + randomFloat() * 80.0f;
                creature.pitch = -creature.pitch * 0.5f;
            }
        }
        const Nature& nature = natureOf(creature.type);
        const glm::vec3 wanted = wayOf() * (creature.hurtTicks > 0 ? nature.fastSpeed : nature.wanderSpeed);
        body.velocity += (wanted - body.velocity) * 0.06f;
    } else {
        applyGravity(body, TICK);
        if (body.onGround) {
            body.velocity = glm::vec3(randomFloat() - 0.5f, 0.0f, randomFloat() - 0.5f) * 3.0f;
            body.velocity.y = 4.0f;
        }
    }
    setBox(creature);
    updateEntity(body, TICK, world);
    body.onGround = checkOnGround(body, world);
    creature.yaw += std::clamp(std::remainder(creature.heading - creature.yaw, 360.0f), -5.0f, 5.0f);
}

// ---------------------------------------------------------------------------------------------
// Strangers
// ---------------------------------------------------------------------------------------------

namespace {
    glm::vec3 directionOf(float yaw, float pitch) {
        const float y = glm::radians(yaw), p = glm::radians(pitch);
        return {std::cos(y) * std::cos(p), std::sin(p), std::sin(y) * std::cos(p)};
    }
}

// Whether anybody could have this place on the screen, with no wall in between.
bool Creatures::isSeen(glm::vec3 feet, DimensionId dimension, const std::vector<PlayerSight>& players, const World& world) {
    for (const PlayerSight& player : players) {
        if (player.dimension != dimension || !player.isAlive) continue;
        const glm::vec3 eyes = player.position + glm::vec3(0.0f, PLAYER_EYE_HEIGHT, 0.0f);
        for (float height : {0.4f, 1.4f, 2.5f}) {
            const glm::vec3 way = feet + glm::vec3(0.0f, height, 0.0f) - eyes;
            const float distance = glm::length(way);
            if (distance > 64.0f) continue;
            if (distance < 1.0f) return true;
            constexpr float EDGE_OF_SCREEN = 0.42f; // cosine of 65 degrees, a little more than the widest view
            if (glm::dot(way / distance, directionOf(player.yaw, player.pitch)) < EDGE_OF_SCREEN) continue;
            if (!raycast(eyes, way / distance, distance, world).hit) return true;
        }
    }
    return false;
}

void Creatures::thinkStranger(Creature& creature, const std::vector<PlayerSight>& players, const World& world, CreatureEvents& events) {

    const auto prey = std::find_if(players.begin(), players.end(), [&](const PlayerSight& player) { return player.id == creature.prey; });
    constexpr int LONGEST_STAY = 100 * 60;
    if (prey != players.end() && prey->creepiness == Creepiness::OFF) {
        creature.isRemoved = true;
        return;
    }
    if (prey == players.end() || prey->dimension != creature.dimension || !prey->isAlive || creature.age > LONGEST_STAY) {
        // Nobody should see it disappear.
        if (creature.age > 2 * LONGEST_STAY || creature.type == EntityType::LAMPLIGHTER || !isSeen(creature.body.position, creature.dimension, players, world)) creature.isRemoved = true;
        return;
    }
    glm::vec3& position = creature.body.position;
    const glm::vec2 way(prey->position.x - position.x, prey->position.z - position.z);
    const float distance = glm::length(way), towards = glm::degrees(std::atan2(way.y, way.x));

    if (creature.type == EntityType::LAMPLIGHTER) {
        // Walls mean nothing to it. It is slow, so whoever walks away in time is safe.
        creature.yaw = creature.heading = towards;
        const glm::vec2 step = way / std::max(distance, 0.01f) * 1.5f * TICK;
        position += glm::vec3(step.x, 0.0f, step.y);
        if (distance < 1.5f) {
            events.lost.push_back(prey->id);
            creature.isRemoved = true;
        }
    } else if (creature.type == EntityType::DOUBLE) {
        // Does what its player does, some way off.
        const glm::vec3 step = prey->position - creature.lastPreyPosition;
        creature.lastPreyPosition = prey->position;
        creature.yaw = prey->yaw;
        creature.pitch = prey->pitch;
        const bool isWalk = glm::length(step) < 1.0f;
        creature.body.velocity.x = isWalk ? step.x / TICK : 0.0f;
        creature.body.velocity.z = isWalk ? step.z / TICK : 0.0f;
        applyGravity(creature.body, TICK);
        updateEntity(creature.body, TICK, world);
        creature.body.onGround = checkOnGround(creature.body, world);
        if (distance < 7.0f || distance > 70.0f) creature.isRemoved = true;
    } else {
        // Comes closer while nobody looks, but never quite. Gone when somebody walks up to it.
        if (distance < 6.5f) creature.isRemoved = true;
        if (creature.age % 3 == 0) creature.isWalking = !isSeen(position, creature.dimension, players, world);
        const float speed = creature.isWalking && distance > 11.0f ? 4.0f : 0.0f;
        if (creature.isWalking) creature.yaw = creature.heading = towards;
        const glm::vec2 wanted = way / std::max(distance, 0.01f) * speed;
        creature.body.velocity.x = wanted.x;
        creature.body.velocity.z = wanted.y;
        applyGravity(creature.body, TICK);
        updateEntity(creature.body, TICK, world);
        creature.body.onGround = checkOnGround(creature.body, world);
    }
    setBox(creature);

}

std::string Creatures::misspell(const std::string& name, const std::vector<PlayerSight>& players) {
    const auto isTaken = [&](const std::string& other) { return std::any_of(players.begin(), players.end(), [&](const PlayerSight& player) { return player.name == other; }); };
    for (int attempt = 0; attempt < 20; attempt++) {
        std::string wrong = name;
        char& letter = wrong[random() % wrong.size()];
        const char replacement = static_cast<char>('a' + random() % 26);
        letter = letter >= 'A' && letter <= 'Z' ? static_cast<char>(replacement - 'a' + 'A') : replacement;
        if (wrong != name && !isTaken(wrong)) return wrong;
    }
    return name + "_";
}

void Creatures::spawnStrangers(const std::vector<PlayerSight>& players, const Worlds& worlds, int rate, EntityId& nextId) {

    for (const PlayerSight& player : players) {
        if (!Dimension::isQuiet(player.dimension) || !worlds[player.dimension] || !player.isAlive || player.creepiness == Creepiness::OFF) continue;
        if (std::any_of(all.begin(), all.end(), [&](const auto& entry) { return entry.second.isStranger() && entry.second.prey == player.id; })) continue;
        // On average once in one to five minutes, in the pools much more seldom
        const float chance = (player.creepiness == Creepiness::NORMAL ? 1.0f / 70.0f : 1.0f / 300.0f) * (player.dimension == Dimension::POOLS ? 0.25f : 1.0f);
        if (randomFloat() > chance * rate) continue;

        const World& world = *worlds[player.dimension];
        const float choice = randomFloat();
        EntityType type = EntityType::WATCHER;
        if (player.dimension == Dimension::OFFICES) type = choice < 0.45f ? EntityType::WATCHER : choice < 0.7f ? EntityType::DOUBLE : EntityType::LAMPLIGHTER;
        if (player.dimension == Dimension::STREET && choice < 0.55f) type = EntityType::DOUBLE;
        // Best is a place in plain sight, but behind the back: whoever turns around sees it. In a maze there is
        // not always one far away, so later attempts look closer, and the last ones take any place.
        constexpr int ATTEMPTS = 80;
        for (int attempt = 0; attempt < ATTEMPTS; attempt++) {
            const float close = 1.0f - 0.55f * static_cast<float>(attempt) / ATTEMPTS;
            const float angle = randomFloat() * 6.2831853f;
            const float distance = type == EntityType::DOUBLE ? (18.0f + randomFloat() * 10.0f) * close : type == EntityType::WATCHER ? (24.0f + randomFloat() * 12.0f) * close : 45.0f;
            const glm::ivec3 place = glm::floor(glm::vec3(player.position.x + std::cos(angle) * distance, Dimension::QUIET_FLOOR + 1, player.position.z + std::sin(angle) * distance));
            if (!world.isGenerated(ChunkMath::columnOf(place))) continue;
            bool isFree = isSolid(world.getBlockAt(place - glm::ivec3(0, 1, 0)));
            for (int y = 0; y < 3; y++) isFree = isFree && world.getBlockAt(place + glm::ivec3(0, y, 0)) == Block::AIR;
            const glm::vec3 position = glm::vec3(place) + glm::vec3(0.5f, 0.0f, 0.5f);
            if (type != EntityType::LAMPLIGHTER && (!isFree || isSeen(position, player.dimension, players, world))) continue;
            const glm::vec3 eyes = player.position + glm::vec3(0.0f, PLAYER_EYE_HEIGHT, 0.0f), way = position + glm::vec3(0.0f, 1.5f, 0.0f) - eyes;
            const bool isHidden = raycast(eyes, glm::normalize(way), glm::length(way), world).hit;
            if (type != EntityType::LAMPLIGHTER && isHidden && attempt < ATTEMPTS - 10) continue;
            Creature& creature = all[add(nextId++, type, player.dimension, position)];
            creature.prey = player.id;
            creature.lastPreyPosition = player.position;
            creature.yaw = creature.heading = glm::degrees(std::atan2(player.position.z - position.z, player.position.x - position.x));
            if (type == EntityType::DOUBLE) creature.name = misspell(player.name, players);
            break;
        }
    }

}

void Creatures::move(Creature& creature, const World& world) {

    Entity& body = creature.body;
    const bool isInWater = isWater(world.getBlockAt(glm::floor(body.position + glm::vec3(0.0f, 0.4f, 0.0f)))) && isInLiquid(world, body.position + glm::vec3(0.0f, 0.4f, 0.0f));
    glm::vec2 wanted(0.0f);
    if (creature.type != EntityType::ITEM && creature.isWalking) {
        const Nature& nature = natureOf(creature.type);
        const float speed = creature.prey != 0 || (creature.hurtTicks > 0 && !nature.isMonster) ? nature.fastSpeed : nature.wanderSpeed;
        const float angle = glm::radians(creature.heading);
        wanted = glm::vec2(std::cos(angle), std::sin(angle)) * speed;
    }
    wanted += flowDirection(world, glm::floor(body.position + glm::vec3(0.0f, 0.1f, 0.0f))) * 1.5f; // a stream takes along what lies in it
    // Speeds change gradually, on the ground faster than in the air. That also lets a push die out.
    const float grip = body.onGround ? 0.25f : 0.04f;
    body.velocity.x += (wanted.x - body.velocity.x) * grip;
    body.velocity.z += (wanted.y - body.velocity.z) * grip;

    applyGravity(body, TICK);
    if (isInWater) body.velocity.y = std::min(body.velocity.y + 50.0f * TICK, 2.0f); // floats up
    const glm::vec2 before(body.position.x, body.position.z);
    setBox(creature);
    updateEntity(body, TICK, world);
    body.onGround = checkOnGround(body, world);
    if (body.onGround && body.velocity.y < 0.0f) body.velocity.y = 0.0f;

    if (creature.type == EntityType::ITEM) return;
    const float moved = glm::distance(before, glm::vec2(body.position.x, body.position.z));
    if (creature.isWalking && moved < glm::length(wanted) * TICK * 0.3f) { // something is in the way
        if (natureOf(creature.type).climbs && creature.prey != 0) body.velocity.y = 3.0f;
        else if (body.onGround || isInWater) body.velocity.y = 8.4f;
    }
    // Turns towards the heading, not at once
    creature.yaw += std::clamp(std::remainder(creature.heading - creature.yaw, 360.0f), -6.0f, 6.0f);

}

// Settlers step out of the doors of a village, one house after the other.
void Creatures::spawnSettler(const PlayerSight& player, const World& world, EntityId& nextId) {
    const std::optional<Village> village = world.findVillage(player.position);
    if (!village) return;
    const Village::Building& house = village->buildings[random() % village->buildings.size()];
    const glm::ivec2 place = house.door + house.way;
    const glm::vec3 home(static_cast<float>(place.x) + 0.5f, static_cast<float>(house.floor) + 1.01f, static_cast<float>(place.y) + 0.5f);
    if (house.kind != Village::Kind::HOUSE || !world.isGenerated(ChunkMath::columnOf(home)) || isSolid(world.getBlockAt(glm::floor(home)))) return;
    for (const auto& [id, creature] : all) if (creature.type == EntityType::SETTLER && glm::distance(creature.home, home) < 1.0f) return; // somebody lives here
    Creature& settler = all[add(nextId++, EntityType::SETTLER, player.dimension, home)];
    settler.home = home;
    settler.yaw = settler.heading = glm::degrees(std::atan2(static_cast<float>(house.way.y), static_cast<float>(house.way.x)));
    settler.isWalking = true;
    settler.ticksUntilDecision = 90;
}

void Creatures::spawnFish(const PlayerSight& player, const World& world, EntityId& nextId) {
    constexpr int MOST_FISH = 12;
    int fish = 0;
    for (const auto& [id, creature] : all) fish += creature.type == EntityType::FISH && creature.dimension == player.dimension && glm::distance(creature.body.position, player.position) < 64.0f;
    for (int attempt = 0; attempt < 12 && fish < MOST_FISH; attempt++) {
        const float angle = randomFloat() * 6.2831853f, distance = 10.0f + randomFloat() * 26.0f;
        const glm::ivec3 place = glm::floor(player.position + glm::vec3(std::cos(angle) * distance, randomFloat() * 24.0f - 18.0f, std::sin(angle) * distance));
        if (!world.isGenerated(ChunkMath::columnOf(place))) continue;
        bool isDeep = true;
        for (int y = -1; y <= 1; y++) isDeep = isDeep && world.getBlockAt(place + glm::ivec3(0, y, 0)) == Block::WATER;
        if (!isDeep) continue;
        // A small shoal that begins in the same direction
        const float heading = randomFloat() * 360.0f;
        for (int i = 0; i < 4; i++) {
            Creature& one = all[add(nextId++, EntityType::FISH, player.dimension, glm::vec3(place) + 0.2f + glm::vec3(randomFloat(), randomFloat(), randomFloat()) * 0.6f)];
            one.yaw = one.heading = heading + (randomFloat() - 0.5f) * 30.0f;
            one.ticksUntilDecision = 180;
        }
        fish += 4;
    }
}

void Creatures::spawnNear(const std::vector<PlayerSight>& players, World& world, bool isNight, EntityId& nextId) {

    constexpr int MOST_ANIMALS = 10, MOST_MONSTERS = 10;
    for (const PlayerSight& player : players) {
        if (player.dimension != Dimension::NORMAL) continue;
        if (!onlyType || onlyType == EntityType::FISH) spawnFish(player, world, nextId);
        if (!isNight && (!onlyType || onlyType == EntityType::SETTLER)) spawnSettler(player, world, nextId);
        if (onlyType == EntityType::FISH || onlyType == EntityType::SETTLER) continue;
        int animals = 0, monsters = 0;
        for (const auto& [id, creature] : all) {
            if (creature.dimension != player.dimension || !isLiving(creature.type) || creature.type == EntityType::FISH || creature.type == EntityType::SETTLER) continue;
            if (glm::distance(creature.body.position, player.position) > 80.0f) continue;
            (natureOf(creature.type).isMonster ? monsters : animals)++;
        }
        for (int attempt = 0; attempt < 6; attempt++) {
            const float angle = randomFloat() * 6.2831853f, distance = 24.0f + randomFloat() * 40.0f;
            glm::ivec3 place = glm::floor(player.position + glm::vec3(std::cos(angle), 0.0f, std::sin(angle)) * distance);
            if (!world.isGenerated(ChunkMath::columnOf(place))) continue;
            // Down from a random height to the first floor with room to stand
            place.y = std::min(WorldConfig::MAX_HEIGHT - 3, place.y + static_cast<int>(random() % 50) - 10);
            int steps = 0;
            while (steps++ < 50 && place.y > 1 && !(isSolid(world.getBlockAt(place - glm::ivec3(0, 1, 0))) && world.getBlockAt(place) == Block::AIR
                                                    && world.getBlockAt(place + glm::ivec3(0, 1, 0)) == Block::AIR)) place.y--;
            if (steps > 50 || place.y <= 1) continue;
            const Block ground = world.getBlockAt(place - glm::ivec3(0, 1, 0));
            const glm::vec3 position = glm::vec3(place) + glm::vec3(0.5f, 0.01f, 0.5f);
            const bool hasSky = world.isUnderSky(place, true);
            if (isLeaves(ground)) continue;
            if (isNight || !hasSky) {
                const EntityType type = onlyType.value_or(randomFloat() < 0.35f ? EntityType::SKITTER : EntityType::GHOUL);
                if (monsters >= MOST_MONSTERS || !natureOf(type).isMonster) continue;
                add(nextId++, type, player.dimension, position);
                monsters++;
            } else if ((ground == Block::GRASS || ground == Block::SNOWY_GRASS) && animals < MOST_ANIMALS) {
                const Biome biome = world.getBiome(place);
                const bool isForest = biome == Biome::FOREST || biome == Biome::BIRCH_FOREST || biome == Biome::DARK_FOREST || biome == Biome::TAIGA || biome == Biome::SWAMP;
                const float choice = randomFloat();
                const EntityType type = onlyType.value_or(isForest && choice < 0.5f ? EntityType::BRISTLER : choice > 0.72f ? EntityType::CLUCKER : EntityType::GRAZER);
                if (natureOf(type).isMonster) continue;
                const int count = type == EntityType::CLUCKER ? 3 : 2;
                for (int i = 0; i < count; i++) add(nextId++, type, player.dimension, position);
                animals += count;
            }
        }
    }

}
