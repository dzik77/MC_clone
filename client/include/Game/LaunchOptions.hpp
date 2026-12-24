#pragma once
#include <CommandLine.hpp>
#include <cstdint>
#include <filesystem>
#include <string>

struct LaunchOptions {
    std::string host = "127.0.0.1";
    uint16_t port = 1234;

    // Test mode: a hidden window runs a scripted scenario and exits. Empty means normal play.
    std::string testScenario;
    std::filesystem::path outputDirectory = ".";
    int width = 800;
    int height = 600;

    bool isTest() const { return !testScenario.empty(); }

    static LaunchOptions parse(int argc, char** argv) {
        const CommandLine commandLine(argc, argv);
        LaunchOptions options;
        options.host = commandLine.getString("--host", options.host);
        options.port = static_cast<uint16_t>(commandLine.getInt("--port", options.port));
        options.testScenario = commandLine.getString("--test", "");
        options.outputDirectory = commandLine.getString("--out", ".");
        if (options.isTest()) {
            options.width = 1280;
            options.height = 720;
        }
        return options;
    }
};
