#include <Inventory.hpp>
#include <algorithm>
#include <utility>

int Inventory::countOf(Item item) const {
    int count = 0;
    for (const ItemStack& slot : slots) if (slot.item == item) count += slot.count;
    return count;
}

int Inventory::add(Item item, int count) {
    if (item == Item::NONE) return count;
    const int maxCount = infoOf(item).maxCount;
    for (const bool fillsEmpty : {false, true}) {
        for (ItemStack& slot : slots) {
            if (count == 0) return 0;
            if (fillsEmpty ? !slot.isEmpty() : slot.item != item || slot.isEmpty()) continue;
            const int moved = std::min(count, maxCount - slot.count);
            if (moved <= 0) continue;
            slot.item = item;
            slot.count = static_cast<uint8_t>(slot.count + moved);
            count -= moved;
        }
    }
    return count;
}

bool Inventory::remove(Item item, int count) {
    if (countOf(item) < count) return false;
    for (ItemStack& slot : slots) {
        if (slot.item != item) continue;
        const int taken = std::min<int>(count, slot.count);
        slot.count = static_cast<uint8_t>(slot.count - taken);
        if (slot.isEmpty()) slot = {};
        count -= taken;
    }
    return true;
}

bool Inventory::move(int from, int to, int count) {
    if (from < 0 || from >= SLOTS || to < 0 || to >= SLOTS || from == to || count <= 0) return false;
    ItemStack& source = slots[from];
    ItemStack& target = slots[to];
    if (count > source.count) return false;
    if (!target.isEmpty() && target.item != source.item) {
        if (count != source.count) return false;
        std::swap(source, target);
        return true;
    }
    const int moved = std::min(count, infoOf(source.item).maxCount - (target.isEmpty() ? 0 : target.count));
    if (moved <= 0) return false;
    target.item = source.item;
    target.count = static_cast<uint8_t>(target.count + moved);
    source.count = static_cast<uint8_t>(source.count - moved);
    if (source.isEmpty()) source = {};
    return true;
}

const std::vector<Recipe>& getRecipes() {
    static const std::vector<Recipe> recipes = [] {
        std::vector<Recipe> list;
        auto add = [&](std::vector<Ingredient> ingredients, Item result, int count, bool needsTable) {
            list.push_back({std::move(ingredients), {result, count}, needsTable});
        };
        constexpr std::pair<Block, Block> WOODS[] = {{Block::OAK_LOG, Block::OAK_PLANKS}, {Block::BIRCH_LOG, Block::BIRCH_PLANKS},
            {Block::SPRUCE_LOG, Block::SPRUCE_PLANKS}, {Block::DARK_OAK_LOG, Block::DARK_OAK_PLANKS}, {Block::ACACIA_LOG, Block::ACACIA_PLANKS}};
        for (const auto& [log, planks] : WOODS) add({{itemOf(log), 1}}, itemOf(planks), 4, false);
        for (const auto& [log, planks] : WOODS) {
            add({{itemOf(planks), 2}}, Item::STICK, 4, false);
            add({{itemOf(planks), 4}}, itemOf(Block::CRAFTING_TABLE), 1, false);
        }
        add({{Item::STICK, 1}, {Item::COAL, 1}}, itemOf(Block::TORCH), 4, false);

        // Tools: material, how much of it for pickaxe, axe, shovel and sword, and sticks
        constexpr int HEAD[4] = {3, 3, 1, 2}, STICKS[4] = {2, 2, 2, 1};
        auto addTools = [&](Item material, int level) {
            for (int kind = 0; kind < 4; kind++) {
                const Item tool = static_cast<Item>(static_cast<int>(Item::WOODEN_PICKAXE) + kind * 4 + level);
                add({{material, HEAD[kind]}, {Item::STICK, STICKS[kind]}}, tool, 1, true);
            }
        };
        for (const auto& [log, planks] : WOODS) addTools(itemOf(planks), 0);
        addTools(itemOf(Block::COBBLESTONE), 1);
        addTools(Item::IRON_INGOT, 2);
        addTools(Item::DIAMOND, 3);

        // There is no furnace: coal at the crafting table does its work.
        add({{Item::RAW_COPPER, 4}, {Item::COAL, 1}}, Item::COPPER_INGOT, 4, true);
        add({{Item::RAW_IRON, 4}, {Item::COAL, 1}}, Item::IRON_INGOT, 4, true);
        add({{Item::RAW_GOLD, 4}, {Item::COAL, 1}}, Item::GOLD_INGOT, 4, true);
        add({{Item::RAW_MEAT, 4}, {Item::COAL, 1}}, Item::COOKED_MEAT, 4, true);
        add({{itemOf(Block::SAND), 4}, {Item::COAL, 1}}, itemOf(Block::GLASS), 4, true);
        add({{itemOf(Block::CLAY), 4}, {Item::COAL, 1}}, itemOf(Block::BRICKS), 4, true);
        add({{itemOf(Block::COBBLESTONE), 4}, {Item::COAL, 1}}, itemOf(Block::STONE), 4, true);
        add({{itemOf(Block::STONE), 4}}, itemOf(Block::STONE_BRICKS), 4, true);
        add({{itemOf(Block::SAND), 4}}, itemOf(Block::SANDSTONE), 1, true);
        add({{itemOf(Block::GLASS), 4}, {Item::REDSTONE, 2}, {Item::GOLD_INGOT, 1}}, itemOf(Block::LAMP), 2, true);
        add({{Item::WHEAT, 3}}, Item::BREAD, 1, false);
        for (const auto& [log, planks] : WOODS) add({{itemOf(planks), 3}, {Item::WHEAT, 3}}, itemOf(Block::BED), 1, true); // the mattress is straw
        for (const auto& [log, planks] : WOODS) add({{itemOf(planks), 6}}, itemOf(Block::DOOR), 2, true);
        add({{Item::IRON_INGOT, 3}}, Item::BUCKET, 1, true);
        add({{Item::IRON_INGOT, 9}}, itemOf(Block::IRON_BLOCK), 1, true);
        add({{Item::GOLD_INGOT, 9}}, itemOf(Block::GOLD_BLOCK), 1, true);
        add({{Item::DIAMOND, 9}}, itemOf(Block::DIAMOND_BLOCK), 1, true);
        add({{itemOf(Block::OAK_PLANKS), 6}, {Item::LAPIS, 1}}, itemOf(Block::BOOKSHELF), 1, true);
        return list;
    }();
    return recipes;
}

bool canCraft(const Inventory& inventory, const Recipe& recipe) {
    return std::all_of(recipe.ingredients.begin(), recipe.ingredients.end(),
                       [&](const Ingredient& ingredient) { return inventory.countOf(ingredient.item) >= ingredient.count; });
}

bool craft(Inventory& inventory, const Recipe& recipe) {
    if (!canCraft(inventory, recipe)) return false;
    Inventory changed = inventory;
    for (const Ingredient& ingredient : recipe.ingredients) changed.remove(ingredient.item, ingredient.count);
    if (changed.add(recipe.result.item, recipe.result.count) > 0) return false;
    inventory = changed;
    return true;
}
