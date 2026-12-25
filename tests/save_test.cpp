// A saved world comes back the same, and a damaged file neither crashes the server nor gets lost.
#include "check.hpp"
#include <WorldSave.hpp>
#include <cmath>
#include <fstream>

int main() {
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / ("mc-save-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    ColumnBlocks column;
    column.set(1, 2, 3, Block::STONE);
    column.set(15, 200, 0, Block::OAK_LOG);
    for (int form = 0; form < 8; form++) column.set(form, 5, 9, doorOf(form));
    const glm::ivec2 negative(-1, -33), positive(40, 5);
    {
        WorldSave save(folder, 123);
        CHECK(save.getEdits(Dimension::NORMAL, negative).empty());
        save.storeSection(Dimension::NORMAL, negative, 0, column.sections[0]);
        save.storeSection(Dimension::NORMAL, negative, 12, column.sections[12]);
        save.storeSection(Dimension::NORMAL, positive, 12, column.sections[12]);
        PlayerRecord ann;
        ann.position = {1.5f, 70.0f, -8.25f};
        ann.inventory.add(Item::DIAMOND, 70);
        save.storePlayer("Ann", ann);
        // Values that no honest server writes are put right when they are read.
        PlayerRecord broken = ann;
        broken.health = std::nanf("");
        broken.mode = static_cast<GameMode>(9);
        broken.inventory.slots[3] = {Item::DIAMOND, 0};
        broken.inventory.slots[4] = {static_cast<Item>(60000), 5};
        broken.inventory.slots[5] = {Item::DIAMOND, 255};
        save.storePlayer("Broken", broken);
        save.storeItems({{glm::vec3(1.0f, 80.0f, 2.0f), 0, 0, Item::DIAMOND, 7, 0, 100}});
        save.storeBed("Ann", {{1, 69, -8}, {1.5f, 70.0f, -8.25f}});
        save.storeBed("Bob", {{5, 69, -8}, {5.5f, 70.0f, -8.25f}});
        save.storeBed("Broken", {{5, 69, -9}, {std::nanf(""), 70.0f, 0.0f}});
        save.storeBed("Cid", {{5, 69, -8}, {5.5f, 70.0f, -7.0f}});
        save.forgetBedsAt({5, 69, -8}); // two slept in it
        save.worldTime = 777;
        save.saveChanges();
        // Edits after the save was started belong to the next one.
        column.set(1, 2, 4, Block::DIRT);
        save.storeSection(Dimension::NORMAL, negative, 0, column.sections[0]);
    }
    {
        WorldSave save(folder, 999);
        CHECK(save.getSeed() == 123); // the world keeps its seed
        const auto edits = save.getEdits(Dimension::NORMAL, negative);
        CHECK(edits.size() == 2);
        CHECK(edits.at(0)->get(1, 2, 3) == Block::STONE && edits.at(0)->get(1, 2, 4) == Block::DIRT);
        CHECK(edits.at(12)->get(15, 8, 0) == Block::OAK_LOG);
        for (int form = 0; form < 8; form++) CHECK(edits.at(0)->get(form, 5, 9) == doorOf(form)); // doors stay as they were left
        CHECK(save.getEdits(Dimension::NORMAL, positive).size() == 1);
        CHECK(save.getEdits(Dimension::NORMAL, {0, 0}).empty());
        CHECK(save.findPlayer("Ann") && save.findPlayer("Ann")->position == glm::vec3(1.5f, 70.0f, -8.25f));
        CHECK(save.findPlayer("Ann")->inventory.countOf(Item::DIAMOND) == 70 && save.worldTime == 777);
        CHECK(!save.findPlayer("Bob"));
        CHECK(save.findBed("Ann") && save.findBed("Ann")->feet == glm::vec3(1.5f, 70.0f, -8.25f));
        CHECK(!save.findBed("Bob") && !save.findBed("Cid") && !save.findBed("Broken"));
        const PlayerRecord repaired = *save.findPlayer("Broken");
        CHECK(repaired.health == 20.0f && repaired.mode == GameMode::SURVIVAL);
        CHECK(repaired.inventory.slots[3].isEmpty() && repaired.inventory.slots[4].isEmpty() && repaired.inventory.slots[5].count == 64);
        CHECK(save.getItems().size() == 1 && save.getItems()[0].count == 7 && save.getItems()[0].age == 100);
    }
    const fs::path file = folder / "regions" / "-1.-2.region";
    {
        // Only one server may use a world at a time.
        WorldSave save(folder, 1);
        bool wasRefused = false;
        try { WorldSave second(folder, 1); } catch (const std::exception&) { wasRefused = true; }
        CHECK(wasRefused);

        // A write that fails is tried again. A folder in the way makes it fail.
        const fs::path blocked = folder / "regions" / "3.3.region";
        fs::create_directories(blocked / "something");
        save.storeSection(Dimension::NORMAL, {100, 100}, 2, column.sections[0]);
        save.saveChanges();
        save.waitUntilWritten();
        CHECK(fs::is_directory(blocked));
        fs::remove_all(blocked);
        save.saveChanges();
        save.waitUntilWritten();
        CHECK(fs::is_regular_file(blocked));
    }
    CHECK(fs::exists(file));
    fs::resize_file(file, fs::file_size(file) - 3);
    std::ofstream(folder / "players.dat", std::ios::binary) << "nonsense";
    {
        WorldSave save(folder, 1);
        CHECK(save.getEdits(Dimension::NORMAL, negative).empty());
        CHECK(save.getEdits(Dimension::NORMAL, positive).size() == 1); // the other region is not affected
        CHECK(!save.findPlayer("Ann"));
        save.storeSection(Dimension::NORMAL, negative, 3, column.sections[0]);
    }
    CHECK(fs::exists(file.string() + ".damaged") && fs::exists(file));
    fs::remove_all(folder); // made by this test

    WorldSave memoryOnly("", 5);
    memoryOnly.storeSection(Dimension::NORMAL, {0, 0}, 1, column.sections[0]);
    CHECK(memoryOnly.getEdits(Dimension::NORMAL, {0, 0}).size() == 1);
    return testResult();
}
