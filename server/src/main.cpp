#include <Server.hpp>
#include <CommandLine.hpp>
#include <csignal>
#include <cstdlib>
#include <limits>

namespace {
    Server* runningServer = nullptr;
    void handleStopSignal(int) {
        if (runningServer) runningServer->stop();
    }
}

int main(int argc, char** argv){

    try {
        const CommandLine commandLine(argc, argv);
        ServerOptions options;
        options.port = static_cast<uint16_t>(commandLine.getInt("--port", options.port));
        options.seed = commandLine.getInt("--seed", options.seed);
        options.worldFolder = commandLine.getString("--world", "world");
        options.defaultMode = commandLine.getString("--mode", "survival") == "creative" ? GameMode::CREATIVE : GameMode::SURVIVAL;
        options.canChangeMode = commandLine.getInt("--change-mode", 1) != 0;
        options.hasCreatures = commandLine.getInt("--creatures", 1) != 0;
        options.onlyCreature = commandLine.getInt("--only-creature", 0);
        options.hasStrangers = commandLine.getInt("--strangers", 1) != 0;
        options.strangerRate = commandLine.getInt("--stranger-rate", 1);
        options.startDimension = static_cast<DimensionId>(std::clamp(commandLine.getInt("--dimension", 0), 0, Dimension::COUNT - 1));
        options.growthSpeed = std::max(1, commandLine.getInt("--growth", 1));
        options.fixedTime = commandLine.getInt("--time", -1);
        options.fixedRain = std::min(100, commandLine.getInt("--weather", -1));
        options.bindAddress = commandLine.getString("--bind", "");
        const int nowhere = std::numeric_limits<int>::min();
        const glm::ivec2 spawn(commandLine.getInt("--spawn-x", nowhere), commandLine.getInt("--spawn-z", nowhere));
        if (spawn.x != nowhere && spawn.y != nowhere) options.spawn = spawn;
        options.metricsFile = commandLine.getString("--metrics", "");
        options.stopsWithConsole = commandLine.getInt("--stop-with-console", 0) != 0;

        Server server(options);
        // Ctrl+C and "kill" end the current tick and shut down cleanly.
        runningServer = &server;
        std::signal(SIGINT, handleStopSignal);
        std::signal(SIGTERM, handleStopSignal);
#ifdef SIGHUP
        std::signal(SIGHUP, handleStopSignal); // the terminal window was closed
#endif
        server.run();
        // Skips static destructors: the console thread may still be blocked reading stdin.
        std::cout.flush();
        std::_Exit(0);
    }
    catch (const std::exception& e){
        std::cerr << "Fatal Error during startup: " << e.what() << std::endl;
        return EXIT_FAILURE;
    }

    return 0;
}
