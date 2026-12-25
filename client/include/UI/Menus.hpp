#pragma once
#include <Item.hpp>
#include <PacketType.hpp>
#include <imgui.h>
#include <string>
#include <vector>

class Game;

enum class Screen { NONE, TITLE, WORLDS, MULTIPLAYER, SETTINGS, CONNECTING, PAUSE, INVENTORY, CHAT, DEAD };

// All screens and everything drawn over the picture, made with Dear ImGui. Draws between
// ImGui::NewFrame and ImGui::Render. What a button does is a function of Game.
class Menus {
    public:

        explicit Menus(Game& game) : game(game) {}

        void applyStyle(); // colours and sizes
        void followWindowSize() { if (scale() != appliedScale) applyStyle(); }
        void draw();       // the open screen
        void drawHud();    // crosshair, hotbar, hearts
        void drawDebugInfo(double fps); // F3

        Screen screen = Screen::NONE;
        void open(Screen next);
        void openChat(const char* start); // what is already written there
        std::string message; // shown on the title screen, for example why the connection ended
        bool showsDebugInfo = false;

    private:

        friend class TestRunner;

        struct WorldEntry { std::string name; };

        float scale() const; // of everything, follows the height of the window
        float appliedScale = 0.0f; // the one the style was made for
        bool beginPanel(const char* title, float width);
        void endPanel();
        bool button(const char* text);
        void drawBackground() const;
        void drawTitle();
        void drawWorlds();
        void drawMultiplayer();
        void drawSettings();
        void drawPause();
        void drawDead();
        void drawInventory();
        void drawChatInput();
        void drawChatLines();
        void drawRecipes(float size);
        void drawAllItems(float size);
        void drawSlot(int slot, ImVec2 corner, float size);
        void clickSlot(int slot, bool isRight, bool isShift);
        void drawHeart(ImDrawList* drawList, ImVec2 corner, float pixel, int halves) const;

        Game& game;
        Screen screenBeforeSettings = Screen::TITLE;
        std::vector<WorldEntry> worlds;
        void findWorlds();
        char newName[32] = "New world";
        char newSeed[32] = "";
        bool isNewCreative = false;
        char hostName[128] = "127.0.0.1";
        int portNumber = 1234;

        // The stack at the mouse pointer still belongs to its slot until it is put down.
        int carriedSlot = -1, carriedCount = 0;

        char chatInput[MAX_CHAT_LENGTH + 1] = "";
        bool wasChatOpened = false; // in this frame: the text field has to be selected

        int lastSelectedSlot = -1;
        double selectionTime = -10.0;
};
