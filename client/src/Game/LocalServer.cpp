#include <Game/LocalServer.hpp>
#include <chrono>
#include <fstream>
#include <functional>
#include <thread>
#include <vector>

#ifdef __unix__
#include <arpa/inet.h>
#include <csignal>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

namespace {
    // The system picks a free port when asked for port 0.
    uint16_t findFreePort() {
        const int descriptor = socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t length = sizeof(address);
        uint16_t port = 0;
        if (bind(descriptor, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0
            && getsockname(descriptor, reinterpret_cast<sockaddr*>(&address), &length) == 0) port = ntohs(address.sin_port);
        close(descriptor);
        return port;
    }
}

std::string LocalServer::start(const std::filesystem::path& world, const std::string& seed, bool isCreative) {

    stop();
    if (access("./server_app", X_OK) != 0) return "server_app is missing. Build the whole project first.";
    port = findFreePort();
    if (port == 0) return "There is no free network port.";

    // A word as seed becomes a number.
    int number = static_cast<int>(std::hash<std::string>{}(seed) & 0x7FFFFFFF);
    try {
        size_t used = 0;
        const int value = std::stoi(seed, &used);
        if (used == seed.size()) number = value;
    } catch (const std::exception&) {}

    std::vector<std::string> arguments = {"./server_app", "--port", std::to_string(port), "--bind", "127.0.0.1", "--world", world.string(), "--seed", std::to_string(number),
                                          "--mode", isCreative ? "creative" : "survival"};
    std::vector<char*> pointers;
    for (std::string& argument : arguments) pointers.push_back(argument.data());
    pointers.push_back(nullptr);
    log = world / "server.log";
    std::error_code error;
    std::filesystem::create_directories(world, error);
    if (error) return "Cannot create " + world.string();

    process = fork();
    if (process == 0) {
        // The copy of this program becomes the server. It gets a signal when the game ends, also after a
        // crash, and then saves and stops.
#ifdef __linux__
        prctl(PR_SET_PDEATHSIG, SIGTERM);
#endif
        const int nothing = open("/dev/null", O_RDONLY), output = open(log.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
        dup2(nothing, STDIN_FILENO);
        dup2(output, STDOUT_FILENO);
        dup2(output, STDERR_FILENO);
        execv(pointers[0], pointers.data());
        _exit(127);
    }
    if (process < 0) {
        process = 0;
        return "The server could not be started.";
    }
    return "";

}

std::string LocalServer::findProblem() {
    if (process <= 0 || waitpid(static_cast<pid_t>(process), nullptr, WNOHANG) != process) return "";
    process = 0;
    // The last thing it wrote is the reason.
    std::ifstream file(log);
    std::string line, last = "The server of this world has stopped.";
    while (std::getline(file, line)) if (!line.empty()) last = line;
    return last;
}

void LocalServer::stop() {
    if (process <= 0) return;
    kill(static_cast<pid_t>(process), SIGTERM);
    for (int wait = 0; wait < 500; wait++) {
        if (waitpid(static_cast<pid_t>(process), nullptr, WNOHANG) != 0) {
            process = 0;
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    process = 0; // it is still saving; it will end on its own
}

#else

std::string LocalServer::start(const std::filesystem::path&, const std::string&, bool) {
    return "On this system, start server_app yourself and join 127.0.0.1.";
}
std::string LocalServer::findProblem() { return ""; }
void LocalServer::stop() {}

#endif
