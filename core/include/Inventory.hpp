#pragma once
#include <Item.hpp>
#include <array>
#include <string>
#include <vector>

enum class GameMode : uint8_t { SURVIVAL, CREATIVE };

// What a player carries. The server owns it; the client shows the last state it was sent. Slots 0 to 8
// are the hotbar.
struct Inventory {
    static constexpr int HOTBAR = 9, SLOTS = 36;
    std::array<ItemStack, SLOTS> slots{};

    int countOf(Item item) const;
    // Fills matching stacks first, then empty slots. Returns how many did not fit.
    int add(Item item, int count);
    // Takes from any slots. False, and nothing changes, if there are not enough.
    bool remove(Item item, int count);
    // Moves some of a stack to another slot. Different items change places, if the whole stack is moved.
    bool move(int from, int to, int count);
};

struct Ingredient { Item item; int count; };
struct Recipe {
    std::vector<Ingredient> ingredients;
    Ingredient result;
    bool needsTable; // a crafting table has to be close
};
// The place in this list is the number sent over the network.
const std::vector<Recipe>& getRecipes();
bool canCraft(const Inventory& inventory, const Recipe& recipe);
// False, and nothing changes, if something is missing or the result has no room.
bool craft(Inventory& inventory, const Recipe& recipe);
