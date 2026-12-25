#pragma once
#include <Block.hpp>
#include <cstdint>

// What can lie in an inventory. Numbers below 256 are the block with the same number, the rest is
// listed here. Also saved and sent, so new items go to the end.
enum class Item : uint16_t {
    NONE = 0,
    STICK = 256, COAL, RAW_COPPER, RAW_IRON, RAW_GOLD, COPPER_INGOT, IRON_INGOT, GOLD_INGOT, REDSTONE, LAPIS, DIAMOND, EMERALD,
    APPLE, RAW_MEAT, COOKED_MEAT, BONE,
    WOODEN_PICKAXE, STONE_PICKAXE, IRON_PICKAXE, DIAMOND_PICKAXE,
    WOODEN_AXE, STONE_AXE, IRON_AXE, DIAMOND_AXE,
    WOODEN_SHOVEL, STONE_SHOVEL, IRON_SHOVEL, DIAMOND_SHOVEL,
    WOODEN_SWORD, STONE_SWORD, IRON_SWORD, DIAMOND_SWORD,
    BUCKET, WATER_BUCKET, WHEAT, BREAD,
    END
};

struct ItemInfo {
    const char* name = "unknown";
    Texture texture = Texture::none;
    uint8_t maxCount = 64;
    ToolKind tool = ToolKind::NONE;
    uint8_t toolLevel = 0;  // 1 wood, 2 stone, 3 iron, 4 diamond
    uint8_t food = 0;       // health it gives back
    uint8_t damage = 1;     // to animals and monsters
};

constexpr Item itemOf(Block block) { return static_cast<Item>(block); }
constexpr bool isBlockItem(Item item) { return item != Item::NONE && static_cast<uint16_t>(item) < 256; }
constexpr Block blockOf(Item item) { return isBlockItem(item) ? static_cast<Block>(item) : Block::AIR; }

const ItemInfo& infoOf(Item item);
// False for numbers that are neither a block nor an item. Air and liquids cannot be carried either.
bool isKnownItem(Item item);

// How long it takes to break a block with this item in the hand, in seconds. Negative means never.
float secondsToBreak(Block block, Item tool);
// What a broken block leaves behind, NONE if the tool was too weak or there is nothing.
Item dropOf(Block block, Item tool);

struct ItemStack {
    Item item = Item::NONE;
    uint8_t count = 0;
    uint8_t unused = 0; // stacks are sent and saved byte for byte
    bool isEmpty() const { return count == 0; }
    bool operator==(const ItemStack&) const = default;
};
