#include <UI/Menus.hpp>
#include <Game/Game.hpp>
#include <Engine/Clock.hpp>
#include <algorithm>
#include <PlayerName.hpp>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <random>

namespace {
    constexpr ImU32 WHITE = IM_COL32(255, 255, 255, 255), SHADOW = IM_COL32(0, 0, 0, 190);

    void textWithShadow(ImDrawList* drawList, ImVec2 position, float size, const std::string& text, ImU32 color = WHITE) {
        drawList->AddText(ImGui::GetFont(), size, ImVec2(position.x + size / 12, position.y + size / 12), SHADOW, text.c_str());
        drawList->AddText(ImGui::GetFont(), size, position, color, text.c_str());
    }
    float widthOf(const std::string& text, float size) { return ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x; }
}

float Menus::scale() const {
    return std::clamp(ImGui::GetIO().DisplaySize.y / 720.0f, 0.6f, 3.0f) * game.settings.uiScale;
}

void Menus::applyStyle() {
    ImGuiStyle style;
    ImGui::StyleColorsDark(&style);
    style.WindowRounding = style.FrameRounding = style.GrabRounding = style.ChildRounding = style.PopupRounding = 3.0f;
    style.WindowPadding = ImVec2(18, 16);
    style.FramePadding = ImVec2(10, 7);
    style.ItemSpacing = ImVec2(8, 8);
    style.WindowBorderSize = 0.0f;
    style.FontSizeBase = 17.0f;
    auto set = [&](ImGuiCol index, float r, float g, float b, float a) { style.Colors[index] = ImVec4(r, g, b, a); };
    set(ImGuiCol_WindowBg, 0.07f, 0.09f, 0.10f, 0.88f);
    set(ImGuiCol_ChildBg, 0.0f, 0.0f, 0.0f, 0.22f);
    set(ImGuiCol_Button, 0.20f, 0.33f, 0.32f, 1.0f);
    set(ImGuiCol_ButtonHovered, 0.27f, 0.47f, 0.45f, 1.0f);
    set(ImGuiCol_ButtonActive, 0.33f, 0.56f, 0.53f, 1.0f);
    set(ImGuiCol_FrameBg, 0.15f, 0.19f, 0.20f, 1.0f);
    set(ImGuiCol_FrameBgHovered, 0.20f, 0.27f, 0.28f, 1.0f);
    set(ImGuiCol_FrameBgActive, 0.23f, 0.33f, 0.34f, 1.0f);
    set(ImGuiCol_SliderGrab, 0.42f, 0.70f, 0.66f, 1.0f);
    set(ImGuiCol_SliderGrabActive, 0.52f, 0.82f, 0.77f, 1.0f);
    set(ImGuiCol_CheckMark, 0.52f, 0.82f, 0.77f, 1.0f);
    style.ScaleAllSizes(scale());
    style.FontScaleMain = scale();
    ImGui::GetStyle() = style;
    appliedScale = scale();
}

void Menus::open(Screen next) {
    if (next == Screen::SETTINGS) screenBeforeSettings = screen;
    if (next == Screen::WORLDS) findWorlds();
    carriedSlot = -1;
    screen = next;
    game.updateCursor();
}

void Menus::openChat(const char* start) {
    open(Screen::CHAT);
    snprintf(chatInput, sizeof(chatInput), "%s", start);
    wasChatOpened = true;
}

void Menus::draw() {
    if (!game.isInWorld || screen == Screen::CONNECTING) drawBackground();
    switch (screen) {
        case Screen::NONE: break;
        case Screen::TITLE: drawTitle(); break;
        case Screen::WORLDS: drawWorlds(); break;
        case Screen::MULTIPLAYER: drawMultiplayer(); break;
        case Screen::SETTINGS: drawSettings(); break;
        case Screen::PAUSE: drawPause(); break;
        case Screen::INVENTORY: drawInventory(); break;
        case Screen::CHAT: drawChatInput(); break;
        case Screen::DEAD: drawDead(); break;
        case Screen::CONNECTING:
            if (beginPanel("Loading the world", 360)) {
                const std::string dots(static_cast<size_t>(ImGui::GetTime() * 2.5) % 4, '.');
                ImGui::TextUnformatted(("Please wait" + dots).c_str());
            }
            endPanel();
            break;
    }
}

// ---------------------------------------------------------------------------------------------
// Building blocks
// ---------------------------------------------------------------------------------------------

bool Menus::beginPanel(const char* title, float width) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    if (game.isInWorld) ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), display, IM_COL32(0, 0, 0, 110));
    ImGui::SetNextWindowPos(ImVec2(display.x / 2, display.y / 2), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width * scale(), 0), ImVec2(width * scale(), display.y * 0.92f));
    const bool isOpen = ImGui::Begin(title, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PushFont(nullptr, 25.0f);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 4 * scale()));
    return isOpen;
}

void Menus::endPanel() { ImGui::End(); }

bool Menus::button(const char* text) { return ImGui::Button(text, ImVec2(-FLT_MIN, 0)); }

// A quiet evening landscape out of large pixels. Three rows of hills move at different speeds.
void Menus::drawBackground() const {
    ImDrawList* drawList = ImGui::GetBackgroundDrawList();
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    drawList->AddRectFilledMultiColor(ImVec2(0, 0), display, IM_COL32(24, 36, 66, 255), IM_COL32(24, 36, 66, 255), IM_COL32(238, 158, 110, 255), IM_COL32(238, 158, 110, 255));
    const float pixel = std::floor(display.y / 90.0f), time = static_cast<float>(ImGui::GetTime());
    drawList->AddRectFilled(ImVec2(display.x * 0.7f, display.y * 0.55f), ImVec2(display.x * 0.7f + pixel * 9, display.y * 0.55f + pixel * 9), IM_COL32(255, 222, 160, 255));
    constexpr ImU32 COLORS[3] = {IM_COL32(120, 92, 104, 255), IM_COL32(66, 70, 86, 255), IM_COL32(30, 44, 48, 255)};
    for (int row = 0; row < 3; row++) {
        const float shift = time * (0.6f + row * 0.9f);
        const int first = static_cast<int>(std::floor(shift));
        for (int i = 0; i * pixel < display.x + pixel; i++) {
            const float x = static_cast<float>(first + i) * (0.05f + row * 0.016f) + row * 40.0f;
            const float height = std::floor(26.0f - row * 7.0f + 7.0f * std::sin(x) + 4.0f * std::sin(x * 2.3f + 1.0f) + 1.5f * std::sin(x * 7.1f));
            const float left = (i - (shift - first)) * pixel;
            drawList->AddRectFilled(ImVec2(left, display.y - height * pixel), ImVec2(left + pixel + 1, display.y), COLORS[row]);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Before the game
// ---------------------------------------------------------------------------------------------

void Menus::drawTitle() {
    ImDrawList* drawList = ImGui::GetBackgroundDrawList();
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const std::string name = "INTRODUCTION GAME";
    const float size = 58.0f * scale();
    textWithShadow(drawList, ImVec2((display.x - widthOf(name, size)) / 2, display.y * 0.13f), size, name);

    if (beginPanel("Welcome", 360)) {
        if (!message.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.75f, 0.55f, 1.0f));
            ImGui::TextWrapped("%s", message.c_str());
            ImGui::PopStyleColor();
        }
        char playerName[17];
        snprintf(playerName, sizeof(playerName), "%s", game.options.playerName.c_str());
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputTextWithHint("##name", "Your name", playerName, sizeof(playerName))) game.options.playerName = playerName;
        if (!isValidPlayerName(game.options.playerName)) ImGui::TextDisabled("Letters, digits and _ only");
        ImGui::BeginDisabled(!isValidPlayerName(game.options.playerName));
        if (button("Singleplayer")) open(Screen::WORLDS);
        if (button("Multiplayer")) open(Screen::MULTIPLAYER);
        ImGui::EndDisabled();
        if (button("Settings")) open(Screen::SETTINGS);
        if (button("Quit")) glfwSetWindowShouldClose(game.window, true);
    }
    endPanel();
}

void Menus::findWorlds() {
    worlds.clear();
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(game.options.dataDirectory / "worlds", error)) {
        if (std::filesystem::exists(entry.path() / "world.txt")) worlds.push_back({entry.path().filename().string()});
    }
    std::sort(worlds.begin(), worlds.end(), [](const WorldEntry& a, const WorldEntry& b) { return a.name < b.name; });
}

void Menus::drawWorlds() {
    if (beginPanel("Singleplayer", 440)) {
        if (!worlds.empty()) {
            ImGui::BeginChild("worlds", ImVec2(0, std::min<float>(worlds.size() * 44.0f, 220.0f) * scale()));
            for (const WorldEntry& world : worlds) if (button(world.name.c_str())) return ImGui::EndChild(), endPanel(), game.playWorld(world.name, "", false);
            ImGui::EndChild();
            ImGui::Separator();
        }
        ImGui::TextUnformatted("New world");
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##newname", "Name", newName, sizeof(newName));
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##seed", "Seed (empty: random)", newSeed, sizeof(newSeed));
        if (ImGui::RadioButton("Survival", !isNewCreative)) isNewCreative = false;
        ImGui::SameLine();
        if (ImGui::RadioButton("Creative", isNewCreative)) isNewCreative = true;
        // The name becomes a folder, so only harmless characters stay.
        std::string folder;
        for (char c : std::string(newName)) if (std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '_' || c == '-') folder += c;
        while (!folder.empty() && folder.back() == ' ') folder.pop_back();
        while (!folder.empty() && folder.front() == ' ') folder.erase(0, 1);
        const bool exists = std::any_of(worlds.begin(), worlds.end(), [&](const WorldEntry& world) { return world.name == folder; });
        if (exists) ImGui::TextDisabled("There is already a world with this name");
        ImGui::BeginDisabled(folder.empty() || exists);
        if (button("Create and play")) {
            const std::string seed = newSeed[0] ? newSeed : std::to_string(static_cast<int>(std::random_device{}() & 0x7FFFFFFF));
            ImGui::EndDisabled();
            endPanel();
            return game.playWorld(folder, seed, isNewCreative);
        }
        ImGui::EndDisabled();
        if (button("Back")) open(Screen::TITLE);
    }
    endPanel();
}

void Menus::drawMultiplayer() {
    if (beginPanel("Multiplayer", 400)) {
        ImGui::TextUnformatted("Address of the server");
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputText("##host", hostName, sizeof(hostName));
        ImGui::TextUnformatted("Port");
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputInt("##port", &portNumber, 0);
        portNumber = std::clamp(portNumber, 1, 65535);
        if (button("Join")) game.startConnecting(hostName, static_cast<uint16_t>(portNumber));
        if (button("Back")) open(Screen::TITLE);
    }
    endPanel();
}

void Menus::drawSettings() {
    if (beginPanel("Settings", 460)) {
        Settings& settings = game.settings;
        ImGui::PushItemWidth(230 * scale());
        bool hasChanged = ImGui::SliderFloat("Field of view", &settings.fieldOfView, 50.0f, 110.0f, "%.0f");
        hasChanged |= ImGui::SliderFloat("Mouse speed", &settings.mouseSensitivity, 0.02f, 0.5f, "%.2f");
        ImGui::SliderFloat("Brightness", &settings.brightness, 0.0f, 1.0f, "%.2f");
        hasChanged |= ImGui::SliderInt("Most FPS", &settings.fpsLimit, 0, 500, settings.fpsLimit == 0 ? "no limit" : "%d");
        hasChanged |= ImGui::Checkbox("Vertical sync", &settings.hasVsync);
        hasChanged |= ImGui::Combo("Creepy events", &settings.creepiness, "off\0rare\0normal\0");
        ImGui::Combo("Map", &settings.map, "none\0small\0large\0");
        ImGui::SliderFloat("Size of menus", &settings.uiScale, 0.7f, 2.0f, "%.1f");
        hasChanged |= ImGui::IsItemDeactivatedAfterEdit(); // not while dragging, the slider would run away
        ImGui::PopItemWidth();
        if (hasChanged) game.applySettings();
        if (button("Done")) {
            settings.save(game.options.dataDirectory / "settings.txt");
            open(screenBeforeSettings);
        }
    }
    endPanel();
}

// ---------------------------------------------------------------------------------------------
// In the game
// ---------------------------------------------------------------------------------------------

void Menus::drawPause() {
    if (beginPanel("Pause", 360)) {
        if (button("Back to the game")) open(Screen::NONE);
        const bool isCreative = game.playerState.mode == GameMode::CREATIVE;
        if (button(isCreative ? "Switch to survival" : "Switch to creative")) game.networking.sendSetGameMode(isCreative ? GameMode::SURVIVAL : GameMode::CREATIVE);
        if (button("Settings")) open(Screen::SETTINGS);
        if (button("Save and leave")) game.leaveWorld("");
    }
    endPanel();
}

void Menus::drawDead() {
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), ImGui::GetIO().DisplaySize, IM_COL32(110, 0, 0, 110));
    if (beginPanel("You died", 360)) {
        ImGui::TextWrapped("Your things are still with you.");
        if (button("Wake up at the start")) game.networking.sendRespawn();
        if (button("Save and leave")) game.leaveWorld("");
    }
    endPanel();
}

void Menus::drawHeart(ImDrawList* drawList, ImVec2 corner, float pixel, int halves) const {
    constexpr const char* SHAPE[7] = {".kk.kk.", "krrkrrk", "krrrrrk", "krrrrrk", ".krrrk.", "..krk..", "...k..."};
    for (int y = 0; y < 7; y++) {
        for (int x = 0; x < 7; x++) {
            if (SHAPE[y][x] == '.') continue;
            const bool isFilled = SHAPE[y][x] == 'r' && (halves >= 2 || (halves == 1 && x < 4));
            const ImU32 color = SHAPE[y][x] == 'k' ? IM_COL32(20, 8, 8, 230) : isFilled ? (y == 1 && x == 1 ? IM_COL32(255, 170, 160, 255) : IM_COL32(214, 38, 38, 255)) : IM_COL32(60, 30, 30, 170);
            drawList->AddRectFilled(ImVec2(corner.x + x * pixel, corner.y + y * pixel), ImVec2(corner.x + (x + 1) * pixel, corner.y + (y + 1) * pixel), color);
        }
    }
}

void Menus::drawHud() {
    drawChatLines();
    game.minimap.draw(ImGui::GetBackgroundDrawList(), static_cast<Minimap::Size>(game.settings.map), scale(), game.player.getPosition(),
                      game.freeCameraMode ? game.freeCamera.getYaw() : game.player.getYaw(), game.entities.getPoses());
    ImDrawList* drawList = ImGui::GetBackgroundDrawList();
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const PlayerState& state = game.playerState;
    const float s = std::round(scale() * 2.0f) / 2.0f;

    if (game.viewMode == Game::ViewMode::FirstPerson && screen == Screen::NONE) {
        const ImVec2 middle(std::floor(display.x / 2), std::floor(display.y / 2));
        for (const auto& [color, grow] : {std::pair(IM_COL32(0, 0, 0, 130), s), std::pair(IM_COL32(255, 255, 255, 220), 0.0f)}) {
            drawList->AddRectFilled(ImVec2(middle.x - 9 * s - grow, middle.y - s - grow), ImVec2(middle.x + 9 * s + grow, middle.y + s + grow), color);
            drawList->AddRectFilled(ImVec2(middle.x - s - grow, middle.y - 9 * s - grow), ImVec2(middle.x + s + grow, middle.y + 9 * s + grow), color);
        }
    }

    const float slot = 46.0f * s, left = std::floor((display.x - slot * Inventory::HOTBAR) / 2), top = std::floor(display.y - slot - 10 * s);
    for (int i = 0; i < Inventory::HOTBAR; i++) {
        const ImVec2 a(left + i * slot, top), b(a.x + slot, a.y + slot);
        drawList->AddRectFilled(ImVec2(a.x + s, a.y + s), ImVec2(b.x - s, b.y - s), IM_COL32(12, 16, 18, 150), 3 * s);
        game.icons.drawStack(drawList, state.inventory.slots[i], ImVec2(a.x + 7 * s, a.y + 7 * s), slot - 14 * s);
        if (i == state.selectedSlot) drawList->AddRect(a, b, IM_COL32(240, 240, 235, 255), 4 * s, 0, 3 * s);
    }

    if (state.mode == GameMode::SURVIVAL) {
        const float pixel = 2.5f * s;
        for (int i = 0; i < 10; i++) drawHeart(drawList, ImVec2(left + i * pixel * 8, top - pixel * 9), pixel, std::clamp(state.health - i * 2, 0, 2));
    }

    // The name of the item, for a moment after choosing it
    if (state.selectedSlot != lastSelectedSlot) {
        lastSelectedSlot = state.selectedSlot;
        selectionTime = ImGui::GetTime();
    }
    const float age = static_cast<float>(ImGui::GetTime() - selectionTime);
    if (state.heldItem() != Item::NONE && age < 1.6f) {
        const std::string name = infoOf(state.heldItem()).name;
        const float size = 19.0f * s, opacity = std::clamp((1.6f - age) * 2.5f, 0.0f, 1.0f);
        const ImVec2 position((display.x - widthOf(name, size)) / 2, top - 50 * s);
        drawList->AddText(ImGui::GetFont(), size, ImVec2(position.x + 2, position.y + 2), IM_COL32(0, 0, 0, static_cast<int>(180 * opacity)), name.c_str());
        drawList->AddText(ImGui::GetFont(), size, position, IM_COL32(255, 255, 255, static_cast<int>(255 * opacity)), name.c_str());
    }
}

// New lines stay for a few seconds. While somebody is writing, the older ones are there too.
void Menus::drawChatLines() {
    const bool isOpen = screen == Screen::CHAT;
    const float s = scale(), size = 17.0f * s, width = 460.0f * s, left = 12.0f * s;
    float bottom = ImGui::GetIO().DisplaySize.y - 118.0f * s;
    ImDrawList* drawList = ImGui::GetBackgroundDrawList();
    int count = 0;
    for (auto line = game.playerState.chat.rbegin(); line != game.playerState.chat.rend() && count < (isOpen ? 16 : 8); ++line, ++count) {
        const float opacity = isOpen ? 1.0f : std::clamp(9.0f - static_cast<float>(secondsSinceStart() - line->time), 0.0f, 1.0f);
        if (opacity <= 0.0f) break; // the others are even older
        const bool isServer = line->sender.empty();
        const std::string text = isServer ? line->text : line->sender + ": " + line->text;
        const float height = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, width, text.c_str()).y;
        bottom -= height + 5 * s;
        if (bottom < 0.0f) break;
        const int alpha = static_cast<int>(opacity * 255);
        drawList->AddRectFilled(ImVec2(left - 5 * s, bottom - 2 * s), ImVec2(left + width + 5 * s, bottom + height + 3 * s), IM_COL32(0, 0, 0, alpha * 2 / 5));
        drawList->AddText(ImGui::GetFont(), size, ImVec2(left, bottom), isServer ? IM_COL32(255, 222, 130, alpha) : IM_COL32(255, 255, 255, alpha), text.c_str(), nullptr, width);
    }
}

void Menus::drawChatInput() {
    const float s = scale();
    ImGui::SetNextWindowPos(ImVec2(7 * s, ImGui::GetIO().DisplaySize.y - 112 * s));
    ImGui::SetNextWindowSize(ImVec2(470 * s, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("Chat", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar();
    ImGui::SetNextItemWidth(-FLT_MIN);
    // Selecting a field also marks its text, and the first letter would replace the /. So the cursor goes to the end.
    const auto toEnd = [](ImGuiInputTextCallbackData* data) {
        bool& isNew = *static_cast<bool*>(data->UserData);
        if (isNew) data->CursorPos = data->SelectionStart = data->SelectionEnd = data->BufTextLen;
        isNew = false;
        return 0;
    };
    if (wasChatOpened && !ImGui::IsAnyItemActive()) ImGui::SetKeyboardFocusHere();
    const bool isSent = ImGui::InputTextWithHint("##chat", "Enter sends, Esc closes, /help shows the commands", chatInput, sizeof(chatInput),
                                                 ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackAlways, toEnd, &wasChatOpened);
    ImGui::End();
    if (!isSent) return;
    if (chatInput[0] != 0) game.networking.sendChat(chatInput);
    open(Screen::NONE);
}

void Menus::drawDebugInfo(double fps) {
    if (!showsDebugInfo) return;
    const glm::vec3 position = game.player.getPosition();
    const glm::ivec3 block = glm::floor(position);
    const double hour = std::fmod(DayTime::partOfDay(game.playerState.worldTime) * 24.0 + 6.0, 24.0);
    char lines[8][128];
    snprintf(lines[0], 128, "%.0f FPS, %.2f ms", fps, fps > 0 ? 1000.0 / fps : 0.0);
    snprintf(lines[1], 128, "Position %.2f / %.2f / %.2f", position.x, position.y, position.z);
    snprintf(lines[2], 128, "Block %d %d %d in column %d %d", block.x, block.y, block.z, ChunkMath::columnOf(block).x, ChunkMath::columnOf(block).y);
    snprintf(lines[3], 128, "Looking %.1f / %.1f", std::remainder(game.player.getYaw(), 360.0f), game.player.getPitch());
    snprintf(lines[4], 128, "Faces drawn %llu, columns %zu", static_cast<unsigned long long>(game.world.getFacesDrawn()), game.world.getColumnCount());
    snprintf(lines[5], 128, "Time %02d:%02d, creatures and players near %zu", static_cast<int>(hour), static_cast<int>(hour * 60) % 60, game.entities.getPoses().size());
    const World::LocalClimate climate = game.world.getClimateAt(position);
    const uint8_t light = game.world.getLightAt(game.player.getEyePosition());
    snprintf(lines[7], 128, "%s, light %d from the sky, %d from lamps, rain %.0f%%", BIOME_NAMES[static_cast<int>(climate.biome)], light >> 4, light & 15, game.playerState.rain * 100.0f);
    snprintf(lines[6], 128, "Corrections %d", game.networking.getCorrectionCount());
    ImDrawList* drawList = ImGui::GetBackgroundDrawList();
    const float size = 15.0f * scale();
    float y = 8 * scale();
    for (const char* line : lines) {
        drawList->AddRectFilled(ImVec2(6 * scale(), y - 1), ImVec2(12 * scale() + widthOf(line, size), y + size + 2), IM_COL32(0, 0, 0, 120));
        drawList->AddText(ImGui::GetFont(), size, ImVec2(9 * scale(), y), WHITE, line);
        y += size + 4;
    }
}

// ---------------------------------------------------------------------------------------------
// Inventory
// ---------------------------------------------------------------------------------------------

void Menus::clickSlot(int slot, bool isRight, bool isShift) {
    const Inventory& inventory = game.playerState.inventory;
    if (carriedSlot < 0) {
        const ItemStack& stack = inventory.slots[slot];
        if (stack.isEmpty()) return;
        if (isShift) {
            // To the other half: first onto a matching stack, then into an empty slot
            const int first = slot < Inventory::HOTBAR ? Inventory::HOTBAR : 0, last = slot < Inventory::HOTBAR ? Inventory::SLOTS : Inventory::HOTBAR;
            for (const bool wantsEmpty : {false, true}) {
                for (int target = first; target < last; target++) {
                    const ItemStack& other = inventory.slots[target];
                    if (wantsEmpty ? !other.isEmpty() : other.item != stack.item || other.count >= infoOf(stack.item).maxCount) continue;
                    return game.networking.sendMoveItems(slot, target, stack.count);
                }
            }
            return;
        }
        carriedSlot = slot;
        carriedCount = isRight ? (stack.count + 1) / 2 : stack.count;
        return;
    }
    if (slot == carriedSlot) {
        carriedSlot = -1;
        return;
    }
    const int count = isRight ? 1 : carriedCount;
    game.networking.sendMoveItems(carriedSlot, slot, count);
    carriedCount -= count;
    if (carriedCount <= 0) carriedSlot = -1;
}

void Menus::drawSlot(int slot, ImVec2 corner, float size) {
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImGui::SetCursorScreenPos(corner);
    ImGui::PushID(slot);
    ImGui::InvisibleButton("slot", ImVec2(size, size));
    ImGui::PopID();
    const bool isHovered = ImGui::IsItemHovered();
    const float gap = size * 0.03f, inset = size * 0.13f;
    drawList->AddRectFilled(ImVec2(corner.x + gap, corner.y + gap), ImVec2(corner.x + size - gap, corner.y + size - gap), isHovered ? IM_COL32(90, 110, 112, 200) : IM_COL32(44, 54, 57, 220), 3.0f);
    if (slot == game.playerState.selectedSlot) drawList->AddRect(ImVec2(corner.x + gap, corner.y + gap), ImVec2(corner.x + size - gap, corner.y + size - gap), IM_COL32(220, 220, 215, 200), 3.0f, 0, 2.0f);

    ItemStack stack = game.playerState.inventory.slots[slot];
    if (slot == carriedSlot) stack.count = static_cast<uint8_t>(std::max(0, stack.count - carriedCount));
    game.icons.drawStack(drawList, stack, ImVec2(corner.x + inset, corner.y + inset), size - 2 * inset);
    if (!isHovered) return;
    if (!stack.isEmpty() && carriedSlot < 0) ImGui::SetTooltip("%s", infoOf(stack.item).name);
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) clickSlot(slot, false, ImGui::GetIO().KeyShift);
    else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) clickSlot(slot, true, false);
}

void Menus::drawInventory() {
    const float size = 46.0f * scale();
    const bool isCreative = game.playerState.mode == GameMode::CREATIVE;
    const bool isOpen = beginPanel(isCreative ? "Inventory (creative)" : "Inventory", 800);
    if (isOpen) {
        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float gridWidth = size * Inventory::HOTBAR;
        for (int slot = Inventory::HOTBAR; slot < Inventory::SLOTS; slot++) {
            drawSlot(slot, ImVec2(start.x + slot % 9 * size, start.y + (slot / 9 - 1) * size), size);
        }
        for (int slot = 0; slot < Inventory::HOTBAR; slot++) drawSlot(slot, ImVec2(start.x + slot * size, start.y + 3.3f * size), size);
        ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + 4.6f * size));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + gridWidth);
        ImGui::TextDisabled("Click to take and put down, right click for half or one, Shift+click to move over. Click outside to drop.");
        ImGui::PopTextWrapPos();

        ImGui::SetCursorScreenPos(ImVec2(start.x + gridWidth + 16 * scale(), start.y));
        ImGui::BeginChild("side", ImVec2(0, 6.4f * size), ImGuiChildFlags_AlwaysUseWindowPadding);
        if (isCreative) drawAllItems(size * 0.86f);
        else drawRecipes(size * 0.7f);
        ImGui::EndChild();
    }
    const bool isOutside = !ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    endPanel();

    if (carriedSlot < 0) return;
    const ItemStack& source = game.playerState.inventory.slots[carriedSlot];
    if (source.count < carriedCount) { // changed by the server in the meantime
        carriedSlot = -1;
        return;
    }
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    game.icons.drawStack(ImGui::GetForegroundDrawList(), {source.item, static_cast<uint8_t>(carriedCount)}, ImVec2(mouse.x - size * 0.37f, mouse.y - size * 0.37f), size * 0.74f);
    if (isOutside && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        game.networking.sendDropItem(carriedSlot, carriedCount);
        carriedSlot = -1;
    }
}

void Menus::drawRecipes(float size) {
    const auto& recipes = getRecipes();
    const Inventory& inventory = game.playerState.inventory;
    const bool isNearTable = game.isNearCraftingTable();
    ImGui::TextUnformatted("Crafting");
    int shown = 0;
    // What can be made now comes first, then what is only missing the crafting table.
    for (const bool wantsReady : {true, false}) {
        for (size_t i = 0; i < recipes.size(); i++) {
            const Recipe& recipe = recipes[i];
            if (!canCraft(inventory, recipe)) continue;
            const bool isReady = !recipe.needsTable || isNearTable;
            if (isReady != wantsReady) continue;
            shown++;
            ImGui::PushID(static_cast<int>(i));
            const ImVec2 corner = ImGui::GetCursorScreenPos();
            ImGui::BeginDisabled(!isReady);
            if (ImGui::Button("##craft", ImVec2(-FLT_MIN, size * 1.2f))) game.networking.sendCraft(static_cast<int>(i));
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                std::string text = infoOf(recipe.result.item).name;
                for (const Ingredient& ingredient : recipe.ingredients) text += "\n" + std::to_string(ingredient.count) + " x " + infoOf(ingredient.item).name;
                if (!isReady) text += "\nNeeds a crafting table close by";
                ImGui::SetTooltip("%s", text.c_str());
            }
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            float x = corner.x + size * 0.15f;
            for (const Ingredient& ingredient : recipe.ingredients) {
                game.icons.drawStack(drawList, {ingredient.item, static_cast<uint8_t>(ingredient.count)}, ImVec2(x, corner.y + size * 0.1f), size);
                x += size * 1.25f;
            }
            drawList->AddTriangleFilled(ImVec2(x + size * 0.1f, corner.y + size * 0.35f), ImVec2(x + size * 0.45f, corner.y + size * 0.6f), ImVec2(x + size * 0.1f, corner.y + size * 0.85f), isReady ? WHITE : IM_COL32(150, 150, 150, 255));
            game.icons.drawStack(drawList, {recipe.result.item, static_cast<uint8_t>(recipe.result.count)}, ImVec2(x + size * 0.7f, corner.y + size * 0.1f), size);
            ImGui::PopID();
        }
    }
    if (shown == 0) ImGui::TextWrapped("Nothing yet. Break a tree to get wood, then come back here.");
}

void Menus::drawAllItems(float size) {
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const int columns = std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x / size));
    const ImVec2 start = ImGui::GetCursorScreenPos();
    int index = 0;
    auto show = [&](Item item) {
        if (!isKnownItem(item)) return;
        const ImVec2 corner(start.x + index % columns * size, start.y + index / columns * size);
        index++;
        ImGui::SetCursorScreenPos(corner);
        ImGui::PushID(static_cast<int>(item));
        const bool isClicked = ImGui::InvisibleButton("item", ImVec2(size, size));
        ImGui::PopID();
        if (ImGui::IsItemHovered()) {
            drawList->AddRectFilled(corner, ImVec2(corner.x + size, corner.y + size), IM_COL32(90, 110, 112, 200), 3.0f);
            ImGui::SetTooltip("%s", infoOf(item).name);
        }
        game.icons.draw(drawList, item, ImVec2(corner.x + size * 0.1f, corner.y + size * 0.1f), size * 0.8f);
        if (!isClicked) return;
        // Into the first empty slot of the hotbar, or else into the hand
        int slot = game.playerState.selectedSlot;
        for (int i = Inventory::HOTBAR - 1; i >= 0; i--) if (game.playerState.inventory.slots[i].isEmpty()) slot = i;
        game.networking.sendTakeCreative(slot, item);
    };
    for (int i = 1; i < static_cast<int>(Block::COUNT); i++) show(static_cast<Item>(i));
    for (int i = static_cast<int>(Item::STICK); i < static_cast<int>(Item::END); i++) show(static_cast<Item>(i));
    ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + (index + columns - 1) / columns * size));
    ImGui::Dummy(ImVec2(1, 1));
}
