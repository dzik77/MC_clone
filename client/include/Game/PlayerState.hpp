#pragma once
#include <Inventory.hpp>
#include <DayTime.hpp>
#include <Dimension.hpp>
#include <deque>
#include <string>

// One line of the chat. Without a sender it comes from the server itself.
struct ChatLine {
    std::string sender, text;
    double time; // when it arrived
};

// What the server has told us about our own player and the world. Changes shown before the server has
// confirmed them (a block taken out of the hand) are overwritten by its next message.
struct PlayerState {
    Inventory inventory;
    int selectedSlot = 0;
    GameMode mode = GameMode::SURVIVAL;
    int health = 20;
    double worldTime = DayTime::DAY_LENGTH / 4.0; // runs on by itself between the messages
    float rain = 0.0f;                            // 0 to 1, as the server says
    float shownRain = -1.0f;                      // follows slowly; negative before the first message
    DimensionId dimension = Dimension::NORMAL;    // where we are, see Dimension.hpp
    bool wasTeleported = false;                   // since the last frame
    bool hasInventory = false;                    // the first message also chooses the slot

    std::deque<ChatLine> chat;                    // the newest at the end

    Item heldItem() const { return inventory.slots[selectedSlot].item; }
    bool isAlive() const { return health > 0; }
};
