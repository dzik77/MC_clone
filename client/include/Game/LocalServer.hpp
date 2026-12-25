#pragma once
#include <cstdint>
#include <filesystem>
#include <string>

// The server for playing alone: the normal server program, started in the background and stopped
// again when the player leaves the world. Playing alone is the same as playing together, just with
// nobody else there.
class LocalServer {
    public:

        ~LocalServer() { stop(); }
        // Empty if it worked, otherwise what went wrong. Only on Linux and macOS so far.
        std::string start(const std::filesystem::path& world, const std::string& seed, bool isCreative);
        // Asks the server to save and waits until it has ended.
        void stop();
        // Why it ended on its own, for example because the world is from another version. Empty while it runs.
        std::string findProblem();
        bool isRunning() const { return process > 0; }
        uint16_t getPort() const { return port; }

    private:

        long process = 0;
        std::filesystem::path log;
        uint16_t port = 0;
};
