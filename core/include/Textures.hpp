#pragma once
#include <cstdint>

// All 16x16 textures, for blocks and items. Each name is a file client/textures/tiles/<name>.png, drawn
// by tools/make_textures.py, and its place in this list is its layer on the graphics card.
//
// The first ones are grey and get their colour from the place where they stand, see
// fragmentWorld.glsl. That is how one grass texture can be fresh green or dry yellow.
#define GRASS_TINTED_TEXTURES(X) X(grass_top) X(grass_side) X(tall_grass) X(fern) X(reeds)
#define FOLIAGE_TINTED_TEXTURES(X) X(oak_leaves) X(birch_leaves) X(spruce_leaves) X(dark_oak_leaves) X(acacia_leaves)
#define WATER_TINTED_TEXTURES(X) X(water)
#define PLAIN_TEXTURES(X) \
    X(lava) X(stone) X(dirt) X(sand) X(gravel) X(cobblestone) X(bedrock) X(sandstone_side) X(sandstone_top) X(snow) \
    X(snowy_grass_side) X(ice) X(clay) X(podzol_top) X(podzol_side) X(mud) X(slate) \
    X(oak_log) X(oak_log_top) X(birch_log) X(birch_log_top) X(spruce_log) X(spruce_log_top) \
    X(dark_oak_log) X(dark_oak_log_top) X(acacia_log) X(acacia_log_top) \
    X(oak_planks) X(birch_planks) X(spruce_planks) X(dark_oak_planks) X(acacia_planks) \
    X(coal_ore) X(copper_ore) X(iron_ore) X(gold_ore) X(redstone_ore) X(lapis_ore) X(diamond_ore) X(emerald_ore) \
    X(glass) X(bricks) X(stone_bricks) X(mossy_cobblestone) X(crafting_table_top) X(crafting_table_side) X(bookshelf) \
    X(lamp) X(torch) X(cactus_side) X(cactus_top) X(dead_bush) X(poppy) X(buttercup) X(bluebell) X(daisy) X(mushroom) \
    X(iron_block) X(gold_block) X(diamond_block) \
    X(stick) X(coal) X(raw_copper) X(raw_iron) X(raw_gold) X(copper_ingot) X(iron_ingot) X(gold_ingot) X(redstone) X(lapis) \
    X(diamond) X(emerald) X(apple) X(raw_meat) X(cooked_meat) X(bone) \
    X(wooden_pickaxe) X(stone_pickaxe) X(iron_pickaxe) X(diamond_pickaxe) \
    X(wooden_axe) X(stone_axe) X(iron_axe) X(diamond_axe) \
    X(wooden_shovel) X(stone_shovel) X(iron_shovel) X(diamond_shovel) \
    X(wooden_sword) X(stone_sword) X(iron_sword) X(diamond_sword) \
    X(strange_stone) X(daylight) X(cold_light) X(door_frame) X(exit_sign) \
    X(office_wall) X(office_wall_base) X(carpet) X(stained_carpet) X(ceiling_tile) X(light_panel) X(dead_panel) \
    X(pool_tile) X(pool_trim) X(pool_light) X(asphalt) X(pavement) X(siding) X(roof_tiles) X(lit_window) \
    X(bucket) X(water_bucket) X(wheat_1) X(wheat_2) X(wheat_3) X(wheat_4) X(wheat) X(bread) X(seeds) X(bed_side) X(bed_top) \
    X(oak_sapling) X(birch_sapling) X(spruce_sapling) X(dark_oak_sapling) X(acacia_sapling) X(door_lower) X(door_upper)

#define ALL_TEXTURES(X) GRASS_TINTED_TEXTURES(X) FOLIAGE_TINTED_TEXTURES(X) WATER_TINTED_TEXTURES(X) PLAIN_TEXTURES(X)

// The number counts from 1, 0 means no texture.
enum class Texture : uint8_t {
    none,
#define X(name) name,
    ALL_TEXTURES(X)
#undef X
    COUNT
};

constexpr const char* TEXTURE_NAMES[] = {
#define X(name) #name,
    ALL_TEXTURES(X)
#undef X
};

// The last texture of each tinted group
constexpr Texture LAST_GRASS_TINTED = Texture::reeds;
constexpr Texture LAST_FOLIAGE_TINTED = Texture::acacia_leaves;
constexpr Texture LAST_WATER_TINTED = Texture::water;
