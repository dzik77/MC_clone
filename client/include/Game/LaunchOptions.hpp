#pragma once
#include <CommandLine.hpp>
#include <cstdint>
#include <filesystem>
#include <string>

struct LaunchOptions {
    std::string host = "127.0.0.1";
    uint16_t port = 1234;
    std::string playerName = "Player";
    bool hasVsync = true; // --vsync 0 switches it off
    int fpsLimit = 0;     // --fps-limit, 0 means none

    // Test mode: a hidden window runs a scripted scenario and exits. Empty means normal play.
    std::string testScenario;
    int testSpeed = 80;  // blocks per second, for the scenario "travel"
    int testCreature = 2; // the number of an EntityType, for the scenario "creature"
    int testHeight = 12; // of the camera above the ground, for the scenario "look"
    // Worlds and settings are kept here.
    std::filesystem::path dataDirectory = ".";
    bool connectsAtOnce = false; // a server was named, so the title screen is skipped
    std::filesystem::path outputDirectory = ".";
    int width = 800;
    int height = 600;

    bool isTest() const { return !testScenario.empty(); }

    static LaunchOptions parse(int argc, char** argv) {
        const CommandLine commandLine(argc, argv);
        LaunchOptions options;
        options.host = commandLine.getString("--host", options.host);
        options.port = static_cast<uint16_t>(commandLine.getInt("--port", options.port));
        options.playerName = commandLine.getString("--name", options.playerName);
        options.hasVsync = commandLine.getInt("--vsync", 1) != 0;
        options.fpsLimit = commandLine.getInt("--fps-limit", 0);
        options.testScenario = commandLine.getString("--test", "");
        options.testSpeed = commandLine.getInt("--speed", options.testSpeed);
        options.testCreature = commandLine.getInt("--creature", options.testCreature);
        options.testHeight = commandLine.getInt("--height", options.testHeight);
        options.dataDirectory = commandLine.getString("--data", ".");
        options.connectsAtOnce = commandLine.has("--host") || commandLine.has("--port");
        options.outputDirectory = commandLine.getString("--out", ".");
        if (options.isTest()) {
            options.width = 1280;
            options.height = 720;
        }
        return options;
    }
};
