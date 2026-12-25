#pragma once
#include <Direction.hpp>
#include <Textures.hpp>
#include <array>
#include <cstdint>

// Every kind of block. The numbers are sent over the network and written into saved worlds, so new
// blocks go to the end. What a block looks like and how it behaves is in the table below.
enum class Block : uint8_t {
    AIR, WATER, LAVA,
    STONE, DIRT, GRASS, SAND, GRAVEL, COBBLESTONE, BEDROCK, SANDSTONE, SNOW, SNOWY_GRASS, ICE, CLAY, PODZOL, MUD, SLATE,
    OAK_LOG, BIRCH_LOG, SPRUCE_LOG, DARK_OAK_LOG, ACACIA_LOG,
    OAK_LEAVES, BIRCH_LEAVES, SPRUCE_LEAVES, DARK_OAK_LEAVES, ACACIA_LEAVES,
    OAK_PLANKS, BIRCH_PLANKS, SPRUCE_PLANKS, DARK_OAK_PLANKS, ACACIA_PLANKS,
    COAL_ORE, COPPER_ORE, IRON_ORE, GOLD_ORE, REDSTONE_ORE, LAPIS_ORE, DIAMOND_ORE, EMERALD_ORE,
    GLASS, BRICKS, STONE_BRICKS, MOSSY_COBBLESTONE, CRAFTING_TABLE, BOOKSHELF, LAMP, TORCH, CACTUS,
    TALL_GRASS, FERN, DEAD_BUSH, POPPY, BUTTERCUP, BLUEBELL, DAISY, MUSHROOM, REEDS,
    IRON_BLOCK, GOLD_BLOCK, DIAMOND_BLOCK,
    // Of the quiet places, see Dimension.hpp
    STRANGE_STONE, DAYLIGHT_DOOR, COLD_DOOR, DOOR_FRAME, EXIT_SIGN,
    OFFICE_WALL, OFFICE_WALL_BASE, CARPET, STAINED_CARPET, CEILING_TILE, LIGHT_PANEL, DEAD_PANEL,
    POOL_TILE, POOL_TRIM, POOL_LIGHT,
    ASPHALT, PAVEMENT, SIDING, ROOF_TILES, LIT_WINDOW,
    // Water on its way, from the end of the flow to the place next to its source, see Water.hpp
    FLOWING_1, FLOWING_2, FLOWING_3, FLOWING_4, FLOWING_5, FLOWING_6, FLOWING_7,
    WHEAT_1, WHEAT_2, WHEAT_3, WHEAT_4, // from seeds to ripe
    BED, // of straw
    OAK_SAPLING, BIRCH_SAPLING, SPRUCE_SAPLING, DARK_OAK_SAPLING, ACACIA_SAPLING, // in the same order as the logs and leaves
    // A door is two blocks high. The number after DOOR has three bits: 1 open, 2 in a wall along z, 4 the upper half.
    DOOR, DOOR_LAST = DOOR + 7,
    COUNT
};

enum class BlockShape : uint8_t {
    NONE,   // nothing to draw
    CUBE,
    CROSS,  // two crossed pictures, for plants and torches
    PANEL,  // one flat picture at a side of the block, for doors
    LIQUID,
};

enum class ToolKind : uint8_t { NONE, PICKAXE, AXE, SHOVEL, SWORD };

struct BlockInfo {
    const char* name = "unknown";
    BlockShape shape = BlockShape::NONE;
    bool isSolid = false;       // stops players
    bool isOpaque = false;      // hides what is behind it and stops light
    bool isReplaceable = false; // a new block can be placed here
    uint8_t light = 0;          // 0 to 15
    float hardness = 0.0f;      // seconds to break it by hand, below zero means never
    ToolKind tool = ToolKind::NONE;
    uint8_t toolLevel = 0;      // the block drops nothing for a weaker tool: 1 wood, 2 stone, 3 iron, 4 diamond
    Texture side = Texture::none, top = Texture::none, bottom = Texture::none;
};

namespace BlockTable {

    constexpr BlockInfo cube(const char* name, float hardness, ToolKind tool, uint8_t toolLevel, Texture side, Texture top, Texture bottom) {
        return {name, BlockShape::CUBE, true, true, false, 0, hardness, tool, toolLevel, side, top, bottom};
    }
    constexpr BlockInfo cube(const char* name, float hardness, ToolKind tool, uint8_t toolLevel, Texture all) {
        return cube(name, hardness, tool, toolLevel, all, all, all);
    }
    constexpr BlockInfo plant(const char* name, Texture texture, bool isReplaceable = false) {
        return {name, BlockShape::CROSS, false, false, isReplaceable, 0, 0.0f, ToolKind::NONE, 0, texture, texture, texture};
    }
    constexpr BlockInfo liquid(const char* name, Texture texture, uint8_t light) {
        return {name, BlockShape::LIQUID, false, false, true, light, -1.0f, ToolKind::NONE, 0, texture, texture, texture};
    }
    constexpr BlockInfo seeThrough(BlockInfo info) { info.isOpaque = false; return info; }
    constexpr BlockInfo shining(BlockInfo info, uint8_t light) { info.light = light; return info; }

    constexpr std::array<BlockInfo, 256> create() {
        using enum Block;
        using enum ToolKind;
        using T = Texture;
        std::array<BlockInfo, 256> table{};
        auto set = [&](Block block, BlockInfo info) { table[static_cast<uint8_t>(block)] = info; };

        table[0] = {"Air", BlockShape::NONE, false, false, true};
        set(WATER, liquid("Water", T::water, 0));
        set(LAVA, liquid("Lava", T::lava, 15));
        for (int level = 0; level < 7; level++) set(static_cast<Block>(static_cast<int>(FLOWING_1) + level), liquid("Flowing water", T::water, 0));

        set(STONE, cube("Stone", 7.5f, PICKAXE, 1, T::stone));
        set(DIRT, cube("Dirt", 0.75f, SHOVEL, 0, T::dirt));
        set(GRASS, cube("Grass", 0.9f, SHOVEL, 0, T::grass_side, T::grass_top, T::dirt));
        set(SAND, cube("Sand", 0.75f, SHOVEL, 0, T::sand));
        set(GRAVEL, cube("Gravel", 0.9f, SHOVEL, 0, T::gravel));
        set(COBBLESTONE, cube("Cobblestone", 10.0f, PICKAXE, 1, T::cobblestone));
        set(BEDROCK, cube("Bedrock", -1.0f, NONE, 0, T::bedrock));
        set(SANDSTONE, cube("Sandstone", 4.0f, PICKAXE, 1, T::sandstone_side, T::sandstone_top, T::sandstone_top));
        set(SNOW, cube("Snow", 0.5f, SHOVEL, 0, T::snow));
        set(SNOWY_GRASS, cube("Snowy grass", 0.9f, SHOVEL, 0, T::snowy_grass_side, T::snow, T::dirt));
        set(ICE, cube("Ice", 0.75f, PICKAXE, 0, T::ice));
        set(CLAY, cube("Clay", 0.9f, SHOVEL, 0, T::clay));
        set(PODZOL, cube("Podzol", 0.75f, SHOVEL, 0, T::podzol_side, T::podzol_top, T::dirt));
        set(MUD, cube("Mud", 0.75f, SHOVEL, 0, T::mud));
        set(SLATE, cube("Slate", 12.0f, PICKAXE, 1, T::slate));

        const auto log = [](const char* name, T side, T top) { return cube(name, 3.0f, AXE, 0, side, top, top); };
        set(OAK_LOG, log("Oak log", T::oak_log, T::oak_log_top));
        set(BIRCH_LOG, log("Birch log", T::birch_log, T::birch_log_top));
        set(SPRUCE_LOG, log("Spruce log", T::spruce_log, T::spruce_log_top));
        set(DARK_OAK_LOG, log("Dark oak log", T::dark_oak_log, T::dark_oak_log_top));
        set(ACACIA_LOG, log("Acacia log", T::acacia_log, T::acacia_log_top));
        // Leaves count as opaque: the dark spots are painted. Real holes would mean several times as many faces.
        set(OAK_LEAVES, cube("Oak leaves", 0.3f, NONE, 0, T::oak_leaves));
        set(BIRCH_LEAVES, cube("Birch leaves", 0.3f, NONE, 0, T::birch_leaves));
        set(SPRUCE_LEAVES, cube("Spruce leaves", 0.3f, NONE, 0, T::spruce_leaves));
        set(DARK_OAK_LEAVES, cube("Dark oak leaves", 0.3f, NONE, 0, T::dark_oak_leaves));
        set(ACACIA_LEAVES, cube("Acacia leaves", 0.3f, NONE, 0, T::acacia_leaves));
        set(OAK_PLANKS, cube("Oak planks", 3.0f, AXE, 0, T::oak_planks));
        set(BIRCH_PLANKS, cube("Birch planks", 3.0f, AXE, 0, T::birch_planks));
        set(SPRUCE_PLANKS, cube("Spruce planks", 3.0f, AXE, 0, T::spruce_planks));
        set(DARK_OAK_PLANKS, cube("Dark oak planks", 3.0f, AXE, 0, T::dark_oak_planks));
        set(ACACIA_PLANKS, cube("Acacia planks", 3.0f, AXE, 0, T::acacia_planks));

        set(COAL_ORE, cube("Coal ore", 10.0f, PICKAXE, 1, T::coal_ore));
        set(COPPER_ORE, cube("Copper ore", 10.0f, PICKAXE, 2, T::copper_ore));
        set(IRON_ORE, cube("Iron ore", 10.0f, PICKAXE, 2, T::iron_ore));
        set(GOLD_ORE, cube("Gold ore", 10.0f, PICKAXE, 3, T::gold_ore));
        set(REDSTONE_ORE, cube("Redstone ore", 10.0f, PICKAXE, 3, T::redstone_ore));
        set(LAPIS_ORE, cube("Lapis ore", 10.0f, PICKAXE, 2, T::lapis_ore));
        set(DIAMOND_ORE, cube("Diamond ore", 10.0f, PICKAXE, 3, T::diamond_ore));
        set(EMERALD_ORE, cube("Emerald ore", 10.0f, PICKAXE, 3, T::emerald_ore));

        set(GLASS, seeThrough(cube("Glass", 0.45f, NONE, 0, T::glass)));
        set(BRICKS, cube("Bricks", 10.0f, PICKAXE, 1, T::bricks));
        set(STONE_BRICKS, cube("Stone bricks", 7.5f, PICKAXE, 1, T::stone_bricks));
        set(MOSSY_COBBLESTONE, cube("Mossy cobblestone", 10.0f, PICKAXE, 1, T::mossy_cobblestone));
        set(CRAFTING_TABLE, cube("Crafting table", 3.75f, AXE, 0, T::crafting_table_side, T::crafting_table_top, T::oak_planks));
        set(BOOKSHELF, cube("Bookshelf", 2.25f, AXE, 0, T::bookshelf, T::oak_planks, T::oak_planks));
        set(LAMP, shining(cube("Lamp", 0.45f, NONE, 0, T::lamp), 15));
        set(BED, cube("Bed", 0.6f, AXE, 0, T::bed_side, T::bed_top, T::oak_planks));
        set(TORCH, shining(plant("Torch", T::torch), 14));
        set(CACTUS, cube("Cactus", 0.6f, NONE, 0, T::cactus_side, T::cactus_top, T::cactus_top));

        set(TALL_GRASS, plant("Tall grass", T::tall_grass, true));
        set(FERN, plant("Fern", T::fern, true));
        set(WHEAT_1, plant("Wheat seeds", T::wheat_1));
        set(WHEAT_2, plant("Young wheat", T::wheat_2));
        set(WHEAT_3, plant("Green wheat", T::wheat_3));
        set(WHEAT_4, plant("Ripe wheat", T::wheat_4));
        set(OAK_SAPLING, plant("Oak sapling", T::oak_sapling));
        set(BIRCH_SAPLING, plant("Birch sapling", T::birch_sapling));
        set(SPRUCE_SAPLING, plant("Spruce sapling", T::spruce_sapling));
        set(DARK_OAK_SAPLING, plant("Dark oak sapling", T::dark_oak_sapling));
        set(ACACIA_SAPLING, plant("Acacia sapling", T::acacia_sapling));
        for (int form = 0; form < 8; form++) {
            const T picture = form & 4 ? T::door_upper : T::door_lower;
            set(static_cast<Block>(static_cast<int>(DOOR) + form), {"Door", BlockShape::PANEL, (form & 1) == 0, false, false, 0, 1.5f, AXE, 0, picture, picture, picture});
        }
        set(DEAD_BUSH, plant("Dead bush", T::dead_bush, true));
        set(POPPY, plant("Poppy", T::poppy));
        set(BUTTERCUP, plant("Buttercup", T::buttercup));
        set(BLUEBELL, plant("Bluebell", T::bluebell));
        set(DAISY, plant("Daisy", T::daisy));
        set(MUSHROOM, shining(plant("Mushroom", T::mushroom), 3));
        set(REEDS, plant("Reeds", T::reeds));
        set(IRON_BLOCK, cube("Block of iron", 12.0f, PICKAXE, 2, T::iron_block));
        set(GOLD_BLOCK, cube("Block of gold", 9.0f, PICKAXE, 3, T::gold_block));
        set(DIAMOND_BLOCK, cube("Block of diamond", 15.0f, PICKAXE, 3, T::diamond_block));

        // Nobody can break the quiet places. STRANGE_STONE looks nearly like stone, but it stops nobody.
        const auto fixed = [](const char* name, Texture all) { return cube(name, -1.0f, NONE, 0, all); };
        const auto open = [](BlockInfo info) { info.isSolid = false; return info; };
        set(STRANGE_STONE, open(seeThrough(fixed("Strange stone", T::strange_stone))));
        set(DAYLIGHT_DOOR, shining(open(seeThrough(fixed("Daylight", T::daylight))), 13));
        set(COLD_DOOR, shining(open(seeThrough(fixed("Cold light", T::cold_light))), 9));
        set(DOOR_FRAME, fixed("Door frame", T::door_frame));
        set(EXIT_SIGN, shining(fixed("Exit sign", T::exit_sign), 7));
        set(OFFICE_WALL, fixed("Wallpaper", T::office_wall));
        set(OFFICE_WALL_BASE, cube("Wallpaper with skirting", -1.0f, NONE, 0, T::office_wall_base, T::office_wall, T::office_wall));
        set(CARPET, fixed("Carpet", T::carpet));
        set(STAINED_CARPET, fixed("Stained carpet", T::stained_carpet));
        set(CEILING_TILE, fixed("Ceiling tile", T::ceiling_tile));
        set(LIGHT_PANEL, shining(fixed("Light panel", T::light_panel), 14));
        set(DEAD_PANEL, fixed("Dead light panel", T::dead_panel));
        set(POOL_TILE, fixed("White tiles", T::pool_tile));
        set(POOL_TRIM, fixed("Blue tiles", T::pool_trim));
        set(POOL_LIGHT, shining(fixed("Pool light", T::pool_light), 14));
        set(ASPHALT, fixed("Asphalt", T::asphalt));
        set(PAVEMENT, fixed("Pavement", T::pavement));
        set(SIDING, fixed("Siding", T::siding));
        set(ROOF_TILES, fixed("Roof tiles", T::roof_tiles));
        set(LIT_WINDOW, shining(fixed("Lit window", T::lit_window), 10));
        return table;
    }

    inline constexpr std::array<BlockInfo, 256> TABLE = create();

    // The questions asked for every block of a section get a small table of their own, so that the
    // answers stay in the processor's cache.
    enum Flag : uint8_t { SOLID = 1, OPAQUE = 2, REPLACEABLE = 4 };
    inline constexpr std::array<uint8_t, 256> FLAGS = [] {
        std::array<uint8_t, 256> flags{};
        for (int i = 0; i < 256; i++) flags[i] = TABLE[i].isSolid * SOLID | TABLE[i].isOpaque * OPAQUE | TABLE[i].isReplaceable * REPLACEABLE;
        return flags;
    }();

}

constexpr const BlockInfo& infoOf(Block block) { return BlockTable::TABLE[static_cast<uint8_t>(block)]; }

// False for numbers that are no block, for example in a packet from a broken or dishonest client.
constexpr bool isKnownBlock(Block block) { return block < Block::COUNT; }
constexpr bool isSolid(Block block) { return BlockTable::FLAGS[static_cast<uint8_t>(block)] & BlockTable::SOLID; }
constexpr bool isOpaque(Block block) { return BlockTable::FLAGS[static_cast<uint8_t>(block)] & BlockTable::OPAQUE; }
constexpr bool isReplaceable(Block block) { return BlockTable::FLAGS[static_cast<uint8_t>(block)] & BlockTable::REPLACEABLE; }
constexpr bool isWater(Block block) { return block == Block::WATER || (block >= Block::FLOWING_1 && block <= Block::FLOWING_7); }
constexpr bool isLiquid(Block block) { return block == Block::LAVA || isWater(block); }
constexpr int STILL_WATER = 8; // its level. Flowing water has 1 to 7, and everything else 0.
constexpr int waterLevel(Block block) { return block == Block::WATER ? STILL_WATER : isWater(block) ? static_cast<int>(block) - static_cast<int>(Block::FLOWING_1) + 1 : 0; }
constexpr Block flowingWater(int level) { return static_cast<Block>(static_cast<int>(Block::FLOWING_1) + level - 1); }
constexpr bool isLeaves(Block block) { return block >= Block::OAK_LEAVES && block <= Block::ACACIA_LEAVES; }
// Plants and torches fall when the block below them is gone.
constexpr bool needsGround(Block block) { return infoOf(block).shape == BlockShape::CROSS; }
constexpr bool isWheat(Block block) { return block >= Block::WHEAT_1 && block <= Block::WHEAT_4; }
constexpr bool isSapling(Block block) { return block >= Block::OAK_SAPLING && block <= Block::ACACIA_SAPLING; }
constexpr Block saplingOf(Block leaves) { return static_cast<Block>(static_cast<int>(Block::OAK_SAPLING) + static_cast<int>(leaves) - static_cast<int>(Block::OAK_LEAVES)); }
constexpr Block logOf(Block sapling) { return static_cast<Block>(static_cast<int>(Block::OAK_LOG) + static_cast<int>(sapling) - static_cast<int>(Block::OAK_SAPLING)); }
constexpr bool isDoor(Block block) { return block >= Block::DOOR && block <= Block::DOOR_LAST; }
namespace DoorForm {
    constexpr int OPEN = 1, ALONG_Z = 2, UPPER = 4;
}
constexpr int doorForm(Block door) { return static_cast<int>(door) - static_cast<int>(Block::DOOR); }
constexpr Block doorOf(int form) { return static_cast<Block>(static_cast<int>(Block::DOOR) + form); }
// What a player carries to place this block. A door turns to the player, the item does not.
constexpr Block carriedForm(Block block) { return isDoor(block) && (doorForm(block) & ~DoorForm::ALONG_Z) == 0 ? Block::DOOR : block; }
// Whether a plant or a torch can stand on this block. What grows is more particular than the others.
constexpr bool carries(Block ground, Block plant) {
    if (!isWheat(plant) && !isSapling(plant)) return isOpaque(ground);
    if (isSapling(plant) && ground == Block::SNOWY_GRASS) return true;
    return ground == Block::DIRT || ground == Block::GRASS || ground == Block::MUD || ground == Block::PODZOL;
}
// Something a player can aim at and break: plants too, but not water.
constexpr bool isTargetable(Block block) { return block != Block::AIR && !isLiquid(block); }

// Whoever steps into one of these is somewhere else.
constexpr bool isPortal(Block block) { return block == Block::STRANGE_STONE || block == Block::DAYLIGHT_DOOR || block == Block::COLD_DOOR; }

constexpr Texture textureOf(Block block, Direction direction) {
    const BlockInfo& info = infoOf(block);
    return direction == Direction::UP ? info.top : direction == Direction::DOWN ? info.bottom : info.side;
}
