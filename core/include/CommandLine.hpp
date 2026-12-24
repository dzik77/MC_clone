#pragma once
#include <stdexcept>
#include <string>

// Minimal "--name value" reader shared by the client, the server and the bots, so all three
// spell their options the same way.
class CommandLine {
    public:

        CommandLine(int argc, char** argv) : argc(argc), argv(argv) {}

        std::string getString(const std::string& name, const std::string& fallback) const {
            for (int i = 1; i < argc; i++) {
                if (name != argv[i]) continue;
                if (i + 1 >= argc) throw std::runtime_error("Missing value after " + name);
                return argv[i + 1];
            }
            return fallback;
        }
        int getInt(const std::string& name, int fallback) const {
            const std::string text = getString(name, "");
            if (text.empty()) return fallback;
            try {
                return std::stoi(text);
            } catch (const std::exception&) {
                throw std::runtime_error("Expected a number after " + name + ", got: " + text);
            }
        }
        bool has(const std::string& name) const {
            for (int i = 1; i < argc; i++) {
                if (name == argv[i]) return true;
            }
            return false;
        }

    private:

        int argc;
        char** argv;
};
