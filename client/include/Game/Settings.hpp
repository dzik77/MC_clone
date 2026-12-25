#pragma once
#include <filesystem>

// What the player can change in the settings screen. Kept in a small text file.
struct Settings {
    float fieldOfView = 90.0f;      // degrees, up and down
    float mouseSensitivity = 0.1f;  // degrees per pixel
    bool hasVsync = true;
    int fpsLimit = 0;               // 0 means none
    float uiScale = 1.0f;
    int creepiness = 1;             // what one meets in the quiet places. 0 nothing, 1 rarely, 2 now and then
    int map = 1;                    // 0 none, 1 small, 2 large
    float brightness = 0.3f;        // of the darkest places, 0 to 1

    void load(const std::filesystem::path& file);
    void save(const std::filesystem::path& file) const;
};
