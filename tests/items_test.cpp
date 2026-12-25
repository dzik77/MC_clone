// The tables of blocks and items have to be complete, or something ends up invisible or unbreakable.
#include "check.hpp"
#include <Item.hpp>
#include <iostream>
#include <set>
#include <string>

int main() {

    std::set<std::string> names;
    for (int i = 0; i < static_cast<int>(Block::COUNT); i++) {
        const Block block = static_cast<Block>(i);
        const BlockInfo& info = infoOf(block);
        if (info.name == std::string("unknown")) std::cout << "block " << i << " is not in the table" << std::endl;
        CHECK(info.name != std::string("unknown"));
        CHECK(names.insert(info.name).second || waterLevel(block) > 1 || (isDoor(block) && block != Block::DOOR)); // the levels of flowing water and the forms of a door share theirs
        if (block == Block::AIR) continue;
        CHECK(info.shape != BlockShape::NONE);
        CHECK(info.side != Texture::none && info.top != Texture::none && info.bottom != Texture::none);
        CHECK(!info.isOpaque || info.isSolid);
        // Every drop is something that can be carried.
        const Item drop = dropOf(block, Item::DIAMOND_PICKAXE);
        CHECK(drop == Item::NONE || isKnownItem(drop));
        CHECK(isKnownItem(itemOf(block)) == (!isLiquid(block) && !isPortal(block) && (!isWheat(block) || block == Block::WHEAT_1) && (!isDoor(block) || block == Block::DOOR)));
    }
    CHECK(!isKnownBlock(Block::COUNT) && !isKnownItem(Item::NONE) && !isKnownItem(Item::END) && !isKnownItem(static_cast<Item>(200)));
    for (int i = static_cast<int>(Item::STICK); i < static_cast<int>(Item::END); i++) {
        const ItemInfo& info = infoOf(static_cast<Item>(i));
        CHECK(info.texture != Texture::none && info.maxCount > 0);
        CHECK(names.insert(info.name).second);
    }
    CHECK(infoOf(Item::DIAMOND_SWORD).texture == Texture::diamond_sword && infoOf(Item::IRON_AXE).texture == Texture::iron_axe);

    // Tools: the right one is faster, a weak one gets nothing, and some blocks never break.
    CHECK(secondsToBreak(Block::STONE, Item::WOODEN_PICKAXE) < secondsToBreak(Block::STONE, Item::NONE) / 3);
    CHECK(secondsToBreak(Block::STONE, Item::DIAMOND_PICKAXE) < secondsToBreak(Block::STONE, Item::WOODEN_PICKAXE));
    CHECK(secondsToBreak(Block::STONE, Item::DIAMOND_AXE) == secondsToBreak(Block::STONE, Item::NONE));
    CHECK(secondsToBreak(Block::BEDROCK, Item::DIAMOND_PICKAXE) < 0.0f);
    CHECK(secondsToBreak(Block::POPPY, Item::NONE) == 0.0f);
    CHECK(dropOf(Block::STONE, Item::NONE) == Item::NONE);
    CHECK(dropOf(Block::STONE, Item::WOODEN_PICKAXE) == itemOf(Block::COBBLESTONE));
    CHECK(dropOf(Block::DIAMOND_ORE, Item::STONE_PICKAXE) == Item::NONE);
    CHECK(dropOf(Block::DIAMOND_ORE, Item::IRON_PICKAXE) == Item::DIAMOND);
    CHECK(dropOf(Block::GRASS, Item::NONE) == itemOf(Block::DIRT));
    return testResult();

}
