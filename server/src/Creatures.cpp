#include <Creatures.hpp>
#include <ChunkMath.hpp>
#include <algorithm>
#include <climits>
#include <cmath>

namespace {

    constexpr float TICK = 1.0f / 60.0f;
    constexpr float WANDER_SPEED = 1.2f, FLEE_SPEED = 3.4f, CHASE_SPEED = 3.1f; // blocks per second
    constexpr float SIGHT = 18.0f;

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
    creature.health = type == EntityType::GHOUL ? 20.0f : 8.0f;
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

void Creatures::hurt(EntityId id, float damage, glm::vec3 from, EntityId& nextId, bool leavesLoot) {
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
    if (creature->health > 0.0f) return;

    creature->isRemoved = true;
    if (!leavesLoot) return;
    const bool isMonster = creature->type == EntityType::GHOUL;
    const ItemStack loot{isMonster ? Item::BONE : Item::RAW_MEAT, static_cast<uint8_t>(random() % 3 + (isMonster ? 0 : 1))};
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
        const bool isTooOld = creature.type == EntityType::ITEM && creature.age > LONGEST_LIFE_OF_ITEMS;
        if (creature.isRemoved || nearest >= FORGET_DISTANCE || isTooOld || creature.body.position.y < -20.0f) {
            gone.push_back(id);
            continue;
        }
        if (!worlds[creature.dimension]) continue;
        World& world = *worlds[creature.dimension];
        if (!world.isGenerated(ChunkMath::columnOf(creature.body.position))) continue; // waits for the ground
        if (creature.isStranger()) {
            thinkStranger(creature, players, world, events);
            continue;
        }
        if (creature.type == EntityType::GRAZER && isOdd && creature.hurtTicks == 0) {
            creature.isWalking = false;
            creature.heading = static_cast<float>(day * 73 % 360);
            creature.pitch = 0.0f;
        } else if (creature.type != EntityType::ITEM) {
            think(creature, players, world, events);
        }
        move(creature, world);
        // Monsters do not survive the morning, unless they are below a roof.
        if (creature.type == EntityType::GHOUL && !isNight && creature.age % 60 == 0 && world.isUnderSky(glm::floor(creature.body.position), true)) burnt.push_back(id);
        if (creature.age % 30 == 0 && world.getBlockAt(glm::floor(creature.body.position)) == Block::LAVA) burnt.push_back(id);
    }
    for (EntityId id : gone) all.erase(id);
    for (EntityId id : burnt) {
        if (Creature* creature = find(id); creature && creature->type == EntityType::ITEM) creature->isRemoved = true;
        else hurt(id, 5.0f, creature ? creature->body.position : glm::vec3(0.0f), nextId, false);
    }
    return events;
}

void Creatures::think(Creature& creature, const std::vector<PlayerSight>& players, const World& world, CreatureEvents& events) {

    const glm::vec3 position = creature.body.position;
    if (creature.type == EntityType::GHOUL) {
        // Looks around twice a second. Walls hide a player, but whoever has been seen is followed for a while.
        if (creature.age % 30 == 0) {
            float nearest = SIGHT;
            PlayerId seen = 0;
            for (const PlayerSight& player : players) {
                if (!player.isPrey || player.dimension != creature.dimension) continue;
                const glm::vec3 eyes = position + glm::vec3(0.0f, 1.6f, 0.0f), way = player.position + glm::vec3(0.0f, 1.5f, 0.0f) - eyes;
                const float distance = glm::length(way);
                if (distance >= nearest || (player.id != creature.prey && distance > 0.1f && raycast(eyes, way / distance, distance, world).hit)) continue;
                nearest = distance;
                seen = player.id;
            }
            creature.prey = seen;
        }
        for (const PlayerSight& player : players) {
            if (player.id != creature.prey || creature.prey == 0) continue;
            const glm::vec3 way = player.position - position;
            const float distance = glm::length(glm::vec2(way.x, way.z));
            creature.heading = glm::degrees(std::atan2(way.z, way.x));
            creature.pitch = 0.0f;
            creature.isWalking = distance > 0.8f;
            if (distance < 1.3f && std::abs(way.y) < 1.6f && creature.attackCooldown == 0 && player.isPrey) {
                events.hits.push_back({player.id, 3.0f});
                creature.attackCooldown = 60;
            }
            return;
        }
    }

    if (creature.ticksUntilDecision-- <= 0) {
        creature.isWalking = randomFloat() < 0.45f;
        if (creature.isWalking) creature.heading = randomFloat() * 360.0f;
        creature.pitch = !creature.isWalking && creature.type == EntityType::GRAZER && randomFloat() < 0.6f ? -55.0f : 0.0f; // eats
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
    const bool isInWater = world.getBlockAt(glm::floor(body.position + glm::vec3(0.0f, 0.4f, 0.0f))) == Block::WATER;
    glm::vec2 wanted(0.0f);
    if (creature.type != EntityType::ITEM && creature.isWalking) {
        const float speed = creature.prey ? CHASE_SPEED : creature.hurtTicks > 0 && creature.type == EntityType::GRAZER ? FLEE_SPEED : WANDER_SPEED;
        const float angle = glm::radians(creature.heading);
        wanted = glm::vec2(std::cos(angle), std::sin(angle)) * speed;
    }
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
    if (creature.isWalking && (body.onGround || isInWater) && moved < glm::length(wanted) * TICK * 0.3f) body.velocity.y = 8.4f;
    // Turns towards the heading, not at once
    creature.yaw += std::clamp(std::remainder(creature.heading - creature.yaw, 360.0f), -6.0f, 6.0f);

}

void Creatures::spawnNear(const std::vector<PlayerSight>& players, World& world, bool isNight, EntityId& nextId) {

    constexpr int MOST_GRAZERS = 8, MOST_GHOULS = 10;
    for (const PlayerSight& player : players) {
        if (player.dimension != 0) continue;
        int grazers = 0, ghouls = 0;
        for (const auto& [id, creature] : all) {
            if (creature.dimension != player.dimension || glm::distance(creature.body.position, player.position) > 80.0f) continue;
            grazers += creature.type == EntityType::GRAZER;
            ghouls += creature.type == EntityType::GHOUL;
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
            if ((isNight || !hasSky) && ghouls < MOST_GHOULS) {
                add(nextId++, EntityType::GHOUL, player.dimension, position);
                ghouls++;
            } else if (hasSky && (ground == Block::GRASS || ground == Block::SNOWY_GRASS) && grazers < MOST_GRAZERS) {
                for (int i = 0; i < 2; i++) add(nextId++, EntityType::GRAZER, player.dimension, position);
                grazers += 2;
            }
        }
    }

}
