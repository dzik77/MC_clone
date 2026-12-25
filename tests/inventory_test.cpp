// Items may never appear out of nothing or vanish, whatever a client asks for.
#include "check.hpp"
#include <Inventory.hpp>
#include <random>
#include <set>

int main() {

    Inventory inventory;
    CHECK(inventory.add(Item::STICK, 100) == 0);
    CHECK(inventory.slots[0].count == 64 && inventory.slots[1].count == 36 && inventory.countOf(Item::STICK) == 100);
    CHECK(!inventory.remove(Item::STICK, 101) && inventory.countOf(Item::STICK) == 100);
    CHECK(inventory.remove(Item::STICK, 70) && inventory.countOf(Item::STICK) == 30);

    // A full inventory gives back what does not fit. Tools do not stack.
    Inventory full;
    CHECK(full.add(Item::IRON_PICKAXE, 40) == 40 - Inventory::SLOTS);
    CHECK(full.add(Item::COAL, 1) == 1 && full.countOf(Item::COAL) == 0);

    // Any moves, also nonsense, keep the number of every item.
    Inventory mixed;
    mixed.add(Item::STICK, 150);
    mixed.add(Item::COAL, 90);
    mixed.add(Item::IRON_PICKAXE, 3);
    std::mt19937 random(1);
    for (int i = 0; i < 100000; i++) mixed.move(static_cast<int>(random() % 40) - 2, static_cast<int>(random() % 40) - 2, static_cast<int>(random() % 70) - 2);
    CHECK(mixed.countOf(Item::STICK) == 150 && mixed.countOf(Item::COAL) == 90 && mixed.countOf(Item::IRON_PICKAXE) == 3);
    for (const ItemStack& slot : mixed.slots) CHECK((slot.count == 0) == (slot.item == Item::NONE) && (slot.isEmpty() || slot.count <= infoOf(slot.item).maxCount));

    // Every recipe works with exactly its ingredients and not with one less.
    for (const Recipe& recipe : getRecipes()) {
        CHECK(isKnownItem(recipe.result.item) && recipe.result.count > 0 && !recipe.ingredients.empty());
        Inventory exact;
        for (const Ingredient& ingredient : recipe.ingredients) CHECK(isKnownItem(ingredient.item) && exact.add(ingredient.item, ingredient.count) == 0);
        Inventory missing = exact;
        missing.remove(recipe.ingredients.back().item, 1);
        CHECK(!craft(missing, recipe));
        CHECK(craft(exact, recipe) && exact.countOf(recipe.result.item) == recipe.result.count);
        for (const Ingredient& ingredient : recipe.ingredients) CHECK(exact.countOf(ingredient.item) == 0);
        // Without room for the result, the ingredients stay.
        Inventory crowded;
        crowded.add(Item::WOODEN_SWORD, Inventory::SLOTS - static_cast<int>(recipe.ingredients.size()));
        for (const Ingredient& ingredient : recipe.ingredients) crowded.add(ingredient.item, infoOf(ingredient.item).maxCount);
        const Inventory before = crowded;
        if (!craft(crowded, recipe)) CHECK(crowded.countOf(recipe.ingredients[0].item) == before.countOf(recipe.ingredients[0].item));
    }

    // Starting with nothing but what can be broken by hand, everything else has to be reachable.
    std::set<Item> known;
    for (bool hasGrown = true; hasGrown;) {
        const size_t before = known.size();
        for (int i = 1; i < static_cast<int>(Block::COUNT); i++) {
            const Block block = static_cast<Block>(i);
            if (!isTargetable(block) || infoOf(block).hardness < 0.0f) continue;
            // Blocks that only exist after crafting do not count as found in the world.
            bool isCrafted = false;
            for (const Recipe& recipe : getRecipes()) isCrafted = isCrafted || recipe.result.item == itemOf(block);
            if (isCrafted && block != Block::STONE && block != Block::SANDSTONE) continue;
            std::vector<Item> tools(known.begin(), known.end());
            tools.push_back(Item::NONE);
            for (Item tool : tools) if (const Item drop = dropOf(block, tool); drop != Item::NONE) known.insert(drop);
        }
        for (const Recipe& recipe : getRecipes()) {
            bool isPossible = true;
            for (const Ingredient& ingredient : recipe.ingredients) isPossible = isPossible && known.contains(ingredient.item);
            if (isPossible) known.insert(recipe.result.item);
        }
        hasGrown = known.size() > before;
    }
    for (Item item : {Item::DIAMOND_PICKAXE, Item::DIAMOND_SWORD, Item::GOLD_INGOT, itemOf(Block::LAMP), itemOf(Block::GLASS), itemOf(Block::BOOKSHELF)}) CHECK(known.contains(item));

    return testResult();
}
