// How animals and monsters behave, on a stone stage high above the land where nothing else is.
#include "check.hpp"
#include <Creatures.hpp>
#include <WorldSave.hpp>
#include <chrono>
#include <thread>

namespace {

    constexpr int FLOOR = 400;

    struct Stage {
        WorldSave save{"", 67};
        World world{save, Dimension::NORMAL};
        Creatures creatures;
        EntityId nextId = 1;
        std::vector<PlayerSight> players;
        float damage = 0.0f;

        Stage() {
            for (int x = -2; x <= 2; x++) for (int z = -2; z <= 2; z++) world.subscribe({x, z}, 1);
            const auto isReady = [&] {
                for (int x = -2; x <= 2; x++) for (int z = -2; z <= 2; z++) if (!world.isGenerated({x, z})) return false;
                return true;
            };
            while (!isReady()) {
                world.deliverFinished([](PlayerId, ENetPacket*) {});
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            fill({-14, FLOOR - 1, -14}, {14, FLOOR - 1, 14}, Block::STONE);
            players.push_back({1, Dimension::NORMAL, {0.5f, FLOOR, 0.5f}, true, true, 0.0f, 0.0f, Creepiness::NORMAL, "Ann"});
        }
        void fill(glm::ivec3 low, glm::ivec3 high, Block block) {
            for (int x = low.x; x <= high.x; x++) for (int y = low.y; y <= high.y; y++) for (int z = low.z; z <= high.z; z++) world.updateBlock({x, y, z}, block);
        }
        EntityId add(EntityType type, glm::vec3 position) { return creatures.add(nextId++, type, Dimension::NORMAL, position); }
        void run(float seconds, bool isNight = true) {
            Creatures::Worlds worlds{};
            worlds[Dimension::NORMAL] = &world;
            for (int i = 0; i < seconds * 60.0f; i++) for (const auto& hit : creatures.update(players, worlds, isNight, 0, nextId).hits) damage += hit.damage;
        }
        void clear() {
            std::vector<EntityId> ids;
            for (const auto& [id, creature] : creatures.getAll()) ids.push_back(id);
            for (EntityId id : ids) creatures.remove(id);
            damage = 0.0f;
        }
    };

}

int main() {

    Stage stage;

    // Monsters find somebody they see. Those that climb also get over a wall.
    for (EntityType type : {EntityType::GHOUL, EntityType::SKITTER}) {
        stage.add(type, {8.5f, FLOOR, 0.5f});
        stage.run(8.0f);
        CHECK(stage.damage > 0.0f);
        stage.clear();
    }
    stage.fill({4, FLOOR, -14}, {4, FLOOR + 3, 14}, Block::STONE);
    for (EntityType type : {EntityType::GHOUL, EntityType::SKITTER}) {
        // It sees the player through a hole and then goes straight towards them.
        stage.fill({4, FLOOR, 0}, {4, FLOOR + 1, 0}, Block::AIR);
        const EntityId id = stage.add(type, {8.5f, FLOOR, 0.5f});
        for (int i = 0; i < 30 && stage.creatures.find(id)->prey == 0; i++) stage.run(0.05f);
        CHECK(stage.creatures.find(id)->prey == 1);
        stage.fill({4, FLOOR, 0}, {4, FLOOR + 1, 0}, Block::STONE);
        stage.run(8.0f);
        CHECK((stage.damage > 0.0f) == (type == EntityType::SKITTER));
        stage.clear();
    }
    // The same wall with a door: closed it keeps a ghoul out, open it does not. And nobody may close it on a creature.
    const auto setDoor = [&](int form) {
        stage.world.updateBlock({4, FLOOR, 0}, doorOf(form | DoorForm::ALONG_Z));
        stage.world.updateBlock({4, FLOOR + 1, 0}, doorOf(form | DoorForm::ALONG_Z | DoorForm::UPPER));
    };
    for (bool isOpen : {false, true}) {
        setDoor(DoorForm::OPEN);
        const EntityId id = stage.add(EntityType::GHOUL, {8.5f, FLOOR, 0.5f});
        for (int i = 0; i < 30 && stage.creatures.find(id)->prey == 0; i++) stage.run(0.05f);
        CHECK(stage.creatures.find(id)->prey == 1);
        if (!isOpen) setDoor(0);
        stage.run(8.0f);
        CHECK((stage.damage > 0.0f) == isOpen);
        stage.clear();
    }
    CHECK(!stage.creatures.isIn(Dimension::NORMAL, {4, FLOOR, 0}));
    stage.add(EntityType::GHOUL, {4.5f, FLOOR, 0.5f});
    CHECK(stage.creatures.isIn(Dimension::NORMAL, {4, FLOOR, 0}) && stage.creatures.isIn(Dimension::NORMAL, {4, FLOOR + 1, 0}));
    CHECK(!stage.creatures.isIn(Dimension::NORMAL, {8, FLOOR, 0}));
    stage.clear();
    stage.fill({4, FLOOR, -14}, {4, FLOOR + 3, 14}, Block::AIR);

    // A Bristler does nothing until it is hurt. Then it bites back, and after a while it forgets.
    const EntityId bristler = stage.add(EntityType::BRISTLER, {2.5f, FLOOR, 0.5f});
    stage.run(5.0f);
    CHECK(stage.damage == 0.0f);
    stage.creatures.hurt(bristler, 1.0f, stage.players[0].position, stage.nextId, true, 1);
    stage.run(6.0f);
    CHECK(stage.damage > 0.0f);
    stage.run(8.0f);
    const float before = stage.damage;
    stage.run(5.0f);
    CHECK(stage.damage == before && stage.creatures.find(bristler)->prey == 0);
    stage.clear();

    // Nobody is followed into another dimension.
    stage.add(EntityType::GHOUL, {3.5f, FLOOR, 0.5f});
    stage.run(0.6f);
    stage.players.push_back({2, Dimension::NORMAL, {10.5f, FLOOR, 10.5f}, false, true, 0.0f, 0.0f, Creepiness::NORMAL, "Bob"});
    stage.players[0].dimension = Dimension::OFFICES;
    stage.damage = 0.0f;
    stage.run(5.0f);
    CHECK(stage.damage == 0.0f);
    stage.players[0].dimension = Dimension::NORMAL;
    stage.players.pop_back();
    stage.clear();

    // Fish stay in their pond, and die outside of it.
    stage.fill({5, FLOOR, 5}, {13, FLOOR + 5, 13}, Block::STONE);
    stage.fill({6, FLOOR, 6}, {12, FLOOR + 4, 12}, Block::WATER);
    stage.fill({6, FLOOR + 5, 6}, {12, FLOOR + 5, 12}, Block::AIR);
    std::vector<EntityId> fish;
    for (int i = 0; i < 6; i++) fish.push_back(stage.add(EntityType::FISH, {8.5f + i * 0.4f, FLOOR + 2.0f, 9.5f}));
    float travelled = 0.0f;
    for (int second = 0; second < 60; second++) {
        const glm::vec3 last = stage.creatures.find(fish[0]) ? stage.creatures.find(fish[0])->body.position : glm::vec3(0.0f);
        stage.run(1.0f);
        for (EntityId id : fish) CHECK(stage.creatures.find(id) && stage.world.getBlockAt(glm::floor(stage.creatures.find(id)->body.position + glm::vec3(0.0f, 0.1f, 0.0f))) == Block::WATER);
        if (stage.creatures.find(fish[0])) travelled += glm::distance(last, stage.creatures.find(fish[0])->body.position);
    }
    CHECK(travelled > 15.0f);
    stage.clear();
    const EntityId stranded = stage.add(EntityType::FISH, {-5.5f, FLOOR, 0.5f});
    stage.run(5.0f);
    CHECK(!stage.creatures.find(stranded));
    stage.clear();

    // Things on the ground wait while nobody is there. Animals do not.
    const EntityId item = stage.creatures.drop(stage.nextId++, Dimension::NORMAL, {0.5f, FLOOR, 6.5f}, glm::vec3(0.0f), {Item::DIAMOND, 5}, 0);
    const EntityId grazer = stage.add(EntityType::GRAZER, {-5.5f, FLOOR, 0.5f});
    const std::vector<PlayerSight> players = std::exchange(stage.players, {});
    stage.run(1.0f);
    CHECK(stage.creatures.find(item) && !stage.creatures.find(grazer));
    stage.players = players;
    stage.run(1.0f);
    CHECK(stage.creatures.find(item) && stage.creatures.find(item)->stack.count == 5);

    // Only monsters close by keep somebody from sleeping: no animal, no thing on the ground, nothing in another place.
    stage.clear();
    const glm::vec3 bed(0.5f, FLOOR, 0.5f);
    stage.add(EntityType::GRAZER, {2.5f, FLOOR, 0.5f});
    stage.creatures.drop(stage.nextId++, Dimension::NORMAL, bed, glm::vec3(0.0f), {Item::DIAMOND, 1}, 0);
    CHECK(!stage.creatures.isMonsterNear(Dimension::NORMAL, bed, 10.0f));
    stage.add(EntityType::GHOUL, {8.5f, FLOOR, 0.5f});
    CHECK(stage.creatures.isMonsterNear(Dimension::NORMAL, bed, 10.0f));
    CHECK(!stage.creatures.isMonsterNear(Dimension::NORMAL, bed, 7.0f));
    CHECK(!stage.creatures.isMonsterNear(Dimension::NORMAL + 1, bed, 10.0f));

    return testResult();
}
