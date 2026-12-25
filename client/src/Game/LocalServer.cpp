#include <Game/LocalServer.hpp>
#include <chrono>
#include <fstream>
#include <functional>
#include <thread>
#include <vector>

namespace {
    // A word as seed becomes a number.
    [[maybe_unused]] int numberOf(const std::string& seed) {
        try {
            size_t used = 0;
            const int value = std::stoi(seed, &used);
            if (used == seed.size()) return value;
        } catch (const std::exception&) {}
        return static_cast<int>(std::hash<std::string>{}(seed) & 0x7FFFFFFF);
    }
    // The last thing the server wrote is the reason why it ended.
    [[maybe_unused]] std::string lastLineOf(const std::filesystem::path& log) {
        std::ifstream file(log);
        std::string line, last = "The server of this world has stopped.";
        while (std::getline(file, line)) if (!line.empty()) last = line;
        return last;
    }
}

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

    std::vector<std::string> arguments = {"./server_app", "--port", std::to_string(port), "--bind", "127.0.0.1", "--world", world.string(), "--seed", std::to_string(numberOf(seed)),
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
    return lastLineOf(log);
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

#elif defined(_WIN32)

#include <WindowsHeaders.hpp>

namespace {
    // The system picks a free port when asked for port 0.
    uint16_t findFreePort() {
        WSADATA data;
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return 0;
        const SOCKET descriptor = socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int length = sizeof(address);
        uint16_t port = 0;
        if (bind(descriptor, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0
            && getsockname(descriptor, reinterpret_cast<sockaddr*>(&address), &length) == 0) port = ntohs(address.sin_port);
        closesocket(descriptor);
        WSACleanup();
        return port;
    }
    // Windows passes one long line to a program. Quotes keep names with spaces together, and backslashes in front of a
    // quote count double.
    std::wstring quote(const std::wstring& argument) {
        std::wstring line = L"\"";
        size_t backslashes = 0;
        for (wchar_t letter : argument) {
            if (letter == L'"') line.append(backslashes + 1, L'\\');
            backslashes = letter == L'\\' ? backslashes + 1 : 0;
            line += letter;
        }
        return line.append(backslashes, L'\\') + L"\" ";
    }
    std::filesystem::path serverProgram() {
        wchar_t file[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, file, MAX_PATH);
        return std::filesystem::path(file).parent_path() / "server_app.exe";
    }
}

std::string LocalServer::start(const std::filesystem::path& world, const std::string& seed, bool isCreative) {

    stop();
    const std::filesystem::path program = serverProgram();
    if (!std::filesystem::exists(program)) return "server_app.exe is missing. It belongs next to the game.";
    port = findFreePort();
    if (port == 0) return "There is no free network port.";
    std::error_code error;
    std::filesystem::create_directories(world, error);
    if (error) return "Cannot create " + world.string();
    log = world / "server.log";

    std::wstring line;
    for (const std::wstring& argument : {program.wstring(), std::wstring(L"--port"), std::to_wstring(port), std::wstring(L"--bind"), std::wstring(L"127.0.0.1"),
                                         std::wstring(L"--world"), world.wstring(), std::wstring(L"--seed"), std::to_wstring(numberOf(seed)),
                                         std::wstring(L"--mode"), std::wstring(isCreative ? L"creative" : L"survival"), std::wstring(L"--stop-with-console"), std::wstring(L"1")}) line += quote(argument);

    // The server reads from a pipe that only the game can write to. Windows closes it when the game ends, also after a crash,
    // and then the server saves and stops.
    SECURITY_ATTRIBUTES inherited{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE readEnd = nullptr, writeEnd = nullptr;
    if (!CreatePipe(&readEnd, &writeEnd, &inherited, 0)) return "The server could not be started.";
    SetHandleInformation(writeEnd, HANDLE_FLAG_INHERIT, 0);
    const HANDLE output = CreateFileW(log.wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherited, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = readEnd;
    startup.hStdOutput = output;
    startup.hStdError = output;
    PROCESS_INFORMATION started{};
    const BOOL isStarted = CreateProcessW(program.wstring().c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &started);
    CloseHandle(readEnd);
    if (output != INVALID_HANDLE_VALUE) CloseHandle(output);
    if (!isStarted) {
        CloseHandle(writeEnd);
        return "The server could not be started.";
    }
    CloseHandle(started.hThread);
    process = reinterpret_cast<intptr_t>(started.hProcess);
    input = writeEnd;
    return "";

}

std::string LocalServer::findProblem() {
    if (process == 0 || WaitForSingleObject(reinterpret_cast<HANDLE>(process), 0) != WAIT_OBJECT_0) return "";
    CloseHandle(reinterpret_cast<HANDLE>(process));
    CloseHandle(input);
    process = 0;
    input = nullptr;
    return lastLineOf(log);
}

void LocalServer::stop() {
    if (process == 0) return;
    CloseHandle(input);
    input = nullptr;
    WaitForSingleObject(reinterpret_cast<HANDLE>(process), 5000); // if it still saves then, it will end on its own
    CloseHandle(reinterpret_cast<HANDLE>(process));
    process = 0;
}

#else

std::string LocalServer::start(const std::filesystem::path&, const std::string&, bool) {
    return "On this system, start server_app yourself and join 127.0.0.1.";
}
std::string LocalServer::findProblem() { return ""; }
void LocalServer::stop() {}

#endif
