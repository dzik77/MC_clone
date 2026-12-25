#include <Item.hpp>
#include <algorithm>
#include <array>

namespace {

    constexpr int FIRST = static_cast<int>(Item::STICK);
    constexpr int COUNT = static_cast<int>(Item::END) - FIRST;

    const std::array<ItemInfo, COUNT> ITEMS = [] {
        std::array<ItemInfo, COUNT> items{};
        auto set = [&](Item item, ItemInfo info) { items[static_cast<int>(item) - FIRST] = info; };
        using T = Texture;
        set(Item::STICK, {"Stick", T::stick});
        set(Item::COAL, {"Coal", T::coal});
        set(Item::RAW_COPPER, {"Raw copper", T::raw_copper});
        set(Item::RAW_IRON, {"Raw iron", T::raw_iron});
        set(Item::RAW_GOLD, {"Raw gold", T::raw_gold});
        set(Item::COPPER_INGOT, {"Copper ingot", T::copper_ingot});
        set(Item::IRON_INGOT, {"Iron ingot", T::iron_ingot});
        set(Item::GOLD_INGOT, {"Gold ingot", T::gold_ingot});
        set(Item::REDSTONE, {"Redstone", T::redstone});
        set(Item::LAPIS, {"Lapis", T::lapis});
        set(Item::DIAMOND, {"Diamond", T::diamond});
        set(Item::EMERALD, {"Emerald", T::emerald});
        set(Item::APPLE, {"Apple", T::apple, 64, ToolKind::NONE, 0, 4});
        set(Item::RAW_MEAT, {"Raw meat", T::raw_meat, 64, ToolKind::NONE, 0, 2});
        set(Item::COOKED_MEAT, {"Cooked meat", T::cooked_meat, 64, ToolKind::NONE, 0, 8});
        set(Item::BONE, {"Bone", T::bone});
        set(Item::WHEAT, {"Wheat", T::wheat});
        set(Item::BREAD, {"Bread", T::bread, 64, ToolKind::NONE, 0, 6});
        set(Item::BUCKET, {"Bucket", T::bucket, 1});
        set(Item::WATER_BUCKET, {"Bucket of water", T::water_bucket, 1});

        // The four levels of each tool follow each other in Item and in Textures.hpp.
        constexpr const char* NAMES[4][4] = {
            {"Wooden pickaxe", "Stone pickaxe", "Iron pickaxe", "Diamond pickaxe"},
            {"Wooden axe", "Stone axe", "Iron axe", "Diamond axe"},
            {"Wooden shovel", "Stone shovel", "Iron shovel", "Diamond shovel"},
            {"Wooden sword", "Stone sword", "Iron sword", "Diamond sword"}};
        constexpr ToolKind KINDS[4] = {ToolKind::PICKAXE, ToolKind::AXE, ToolKind::SHOVEL, ToolKind::SWORD};
        constexpr int DAMAGE[4] = {2, 4, 2, 4};
        for (int kind = 0; kind < 4; kind++) {
            for (int level = 0; level < 4; level++) {
                const int offset = kind * 4 + level;
                set(static_cast<Item>(static_cast<int>(Item::WOODEN_PICKAXE) + offset),
                    {NAMES[kind][level], static_cast<T>(static_cast<int>(T::wooden_pickaxe) + offset), 1, KINDS[kind],
                     static_cast<uint8_t>(level + 1), 0, static_cast<uint8_t>(DAMAGE[kind] + level)});
            }
        }
        return items;
    }();

    const std::array<ItemInfo, 256> BLOCK_ITEMS = [] {
        std::array<ItemInfo, 256> items{};
        for (int i = 0; i < 256; i++) {
            const BlockInfo& block = infoOf(static_cast<Block>(i));
            items[i] = {block.name, block.side};
        }
        items[static_cast<int>(Block::WHEAT_1)].texture = Texture::seeds; // in the hand they are not a plant yet
        return items;
    }();

}

const ItemInfo& infoOf(Item item) {
    static const ItemInfo nothing;
    const int number = static_cast<int>(item);
    if (number < 256) return BLOCK_ITEMS[number];
    return number < static_cast<int>(Item::END) ? ITEMS[number - FIRST] : nothing;
}

bool isKnownItem(Item item) {
    if (isBlockItem(item)) return isKnownBlock(blockOf(item)) && isTargetable(blockOf(item)) && !isPortal(blockOf(item)) && (!isWheat(blockOf(item)) || blockOf(item) == Block::WHEAT_1) && (!isDoor(blockOf(item)) || blockOf(item) == Block::DOOR);
    return item >= Item::STICK && item < Item::END;
}

float secondsToBreak(Block block, Item tool) {
    const BlockInfo& info = infoOf(block);
    if (info.hardness <= 0.0f) return info.hardness;
    const ItemInfo& held = infoOf(tool);
    constexpr std::array<float, 5> SPEED = {1.0f, 2.0f, 4.0f, 6.0f, 8.0f};
    const bool isRightTool = info.tool != ToolKind::NONE && held.tool == info.tool;
    float seconds = info.hardness / (isRightTool ? SPEED[held.toolLevel] : 1.0f);
    // A block that needs a tool is much easier with one that is good enough.
    if (info.toolLevel > 0 && isRightTool && held.toolLevel >= info.toolLevel) seconds *= 0.3f;
    return std::max(seconds, 0.05f);
}

Item dropOf(Block block, Item tool) {
    if (isDoor(block)) return itemOf(Block::DOOR);
    const BlockInfo& info = infoOf(block);
    const ItemInfo& held = infoOf(tool);
    if (info.toolLevel > 0 && (held.tool != info.tool || held.toolLevel < info.toolLevel)) return Item::NONE;
    if (isPortal(block)) return Item::NONE;
    if (isLiquid(block)) return Item::NONE;
    switch (block) {
        case Block::STONE: return itemOf(Block::COBBLESTONE);
        case Block::GRASS:
        case Block::SNOWY_GRASS:
        case Block::PODZOL: return itemOf(Block::DIRT);
        case Block::COAL_ORE: return Item::COAL;
        case Block::COPPER_ORE: return Item::RAW_COPPER;
        case Block::IRON_ORE: return Item::RAW_IRON;
        case Block::GOLD_ORE: return Item::RAW_GOLD;
        case Block::REDSTONE_ORE: return Item::REDSTONE;
        case Block::LAPIS_ORE: return Item::LAPIS;
        case Block::DIAMOND_ORE: return Item::DIAMOND;
        case Block::EMERALD_ORE: return Item::EMERALD;
        case Block::DEAD_BUSH: return Item::STICK;
        case Block::WHEAT_1:
        case Block::WHEAT_2:
        case Block::WHEAT_3: return itemOf(Block::WHEAT_1);
        case Block::WHEAT_4: return Item::WHEAT; // and the server adds seeds
        case Block::GLASS:
        case Block::ICE:
        case Block::TALL_GRASS:
        case Block::FERN:
        case Block::AIR: return Item::NONE;
        case Block::BIRCH_LEAVES:
        case Block::SPRUCE_LEAVES:
        case Block::DARK_OAK_LEAVES:
        case Block::ACACIA_LEAVES:
        case Block::OAK_LEAVES: return Item::NONE; // the server sometimes adds an apple or a stick
        default: return itemOf(block);
    }
}
