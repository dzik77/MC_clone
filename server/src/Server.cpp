#include <Server.hpp>
#include <ProcessStats.hpp>

Server::Server(const ServerOptions& options) : options(options), world(options.seed) {
    if (enet_initialize() != 0) {
        throw std::runtime_error("Failed to initialize ENet");
    }

    address.host = ENET_HOST_ANY; // Bind to all available interfaces
    address.port = options.port;

    server = enet_host_create(&address, 32, 2, 0, 0);
    if (server == nullptr) {
        throw std::runtime_error("Failed to create ENet server host");
    }

    std::cout << "Server initialized and listening on port " << address.port << std::endl;
}

Server::~Server() {
    enet_host_destroy(server);
    enet_deinitialize();
}

void Server::run() {

    if (options.readsConsole) consoleThread = std::thread(&Server::consoleInput, this);

    using Clock = std::chrono::steady_clock;
    Clock::time_point nextTick = Clock::now();

    while (running) {

        const Clock::time_point tickStart = Clock::now();

        for (auto& [id, player] : players) updateStreaming(id, player);
        sendColumns();
        runConsoleCommands();
        // Hands everything that was queued during the tick to the network now, not at the next tick.
        enet_host_flush(server);

        const Clock::time_point tickEnd = Clock::now();

        // Ticks follow a fixed timetable, so a late one does not delay all the following ones. After a
        // long pause the timetable starts again instead of rushing through everything missed.
        nextTick += TICK_DURATION;
        if (tickEnd > nextTick + 10 * TICK_DURATION) {
            std::cout << "Warning: the server is running behind, last tick took "
                      << std::chrono::duration_cast<std::chrono::milliseconds>(tickEnd - tickStart).count() << "ms" << std::endl;
            nextTick = tickEnd;
        }
        const Clock::duration receiveTime = receivePacketsUntil(nextTick);

        if (!options.metricsFile.empty()) {
            tickMilliseconds.push_back(std::chrono::duration<double, std::milli>(tickEnd - tickStart + receiveTime).count());
        }

    }

    // getline cannot be interrupted, so the thread is left behind and ends with the process.
    if (consoleThread.joinable()) consoleThread.detach();
    if (!options.metricsFile.empty()) writeMetrics();

}

// Fills the time until the next tick with listening, instead of sleeping through it. ENet has at most
// 64 KB on the way to a player until they are confirmed. Confirmations read only once per tick would
// limit a player to 4 MB per second, however fast the connection is.
// Returns the time spent on packets, without the waiting.
std::chrono::steady_clock::duration Server::receivePacketsUntil(std::chrono::steady_clock::time_point end) {
    using Clock = std::chrono::steady_clock;
    Clock::duration busy{0};
    while (true) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now());
        ENetEvent event;
        // Always looks at least once, so that a server that is running late still hears its players.
        const bool hasEvent = enet_host_service(server, &event, static_cast<uint32_t>(std::max<int64_t>(0, remaining.count()))) > 0;
        const Clock::time_point start = Clock::now();
        if (hasEvent) {
            handleEvent(event);
            busy += Clock::now() - start;
        } else if (remaining.count() <= 0) {
            break;
        }
        // A flood of packets must not hold up the tick forever. The rest waits in the socket.
        if (start > end + TICK_DURATION) break;
    }
    std::this_thread::sleep_until(end); // the last fraction of a millisecond
    return busy;
}

void Server::handleEvent(ENetEvent& event) {
    switch (event.type) {
        case ENET_EVENT_TYPE_CONNECT:
            addPlayer(event.peer);
            break;
        case ENET_EVENT_TYPE_RECEIVE:
            handlePacket(event);
            enet_packet_destroy(event.packet);
            break;
        case ENET_EVENT_TYPE_DISCONNECT:
            removePlayer(event.peer);
            break;
        case ENET_EVENT_TYPE_NONE:
            break;
    }
}

void Server::addPlayer(ENetPeer* peer) {
    const PlayerId id = nextPlayerId++;
    peer->data = reinterpret_cast<void*>(static_cast<uintptr_t>(id));
    players[id].peer = peer;
    std::cout << "Player " << id << " connected" << std::endl;
}

void Server::removePlayer(ENetPeer* peer) {
    const PlayerId id = idOf(peer);
    peer->data = nullptr;
    auto it = players.find(id);
    if (it == players.end()) return;
    for (const glm::ivec2& position : it->second.loadedChunkColumns) world.unsubscribe(position, id);
    players.erase(it);
    std::cout << "Player " << id << " disconnected" << std::endl;
}

void Server::updateStreaming(PlayerId id, Player& player) {

    const glm::ivec2 center = ChunkMath::columnOf(player.position);
    if (center != player.streamCenter || !player.isStreaming) {
        player.streamCenter = center;
        player.nextStreamOffset = 0;
        player.isStreaming = true;

        std::vector<glm::ivec2> outOfReach;
        for (const glm::ivec2& position : player.loadedChunkColumns) {
            const glm::ivec2 distance = position - center;
            constexpr int RADIUS = WorldConfig::STREAM_RADIUS;
            if (distance.x * distance.x + distance.y * distance.y > RADIUS * RADIUS) outOfReach.push_back(position);
        }
        for (const glm::ivec2& position : outOfReach) {
            player.loadedChunkColumns.erase(position);
            world.unsubscribe(position, id);
            sendUnloadChunkColumnPacket(player.peer, position);
        }
    }

    for (int requested = 0; requested < MAX_COLUMNS_REQUESTED_PER_TICK && player.nextStreamOffset < streamOffsets.size(); player.nextStreamOffset++) {
        const glm::ivec2 position = center + streamOffsets[player.nextStreamOffset];
        if (!player.loadedChunkColumns.insert(position).second) continue;
        world.subscribe(position, id);
        requested++;
    }

}

void Server::sendColumns() {
    std::vector<glm::ivec2> playerColumns;
    for (const auto& [id, player] : players) playerColumns.push_back(player.streamCenter);
    world.setPlayerColumns(std::move(playerColumns));

    world.deliverFinished([this](PlayerId id, ENetPacket* packet) {
        enet_peer_send(players.at(id).peer, 0, packet);
        columnsSent++;
        columnBytesSent += packet->dataLength;
    });
}

void Server::runConsoleCommands() {
    std::queue<std::string> commands;
    {
        std::lock_guard<std::mutex> lock(commandMutex);
        commands.swap(commandQueue);
    }
    for (; !commands.empty(); commands.pop()) {
        if (commands.front() == "exit") {
            std::cout << "Shutting down server..." << std::endl;
            running = false;
        } else {
            std::cout << "Unknown command: " << commands.front() << std::endl;
        }
    }
}

void Server::writeMetrics() const {
    std::ofstream file(options.metricsFile);
    file << "{\n"
         << "  \"ticks\": " << tickMilliseconds.size() << ",\n"
         << "  \"tick_ms_median\": " << ProcessStats::percentile(tickMilliseconds, 0.5) << ",\n"
         << "  \"tick_ms_p99\": " << ProcessStats::percentile(tickMilliseconds, 0.99) << ",\n"
         << "  \"tick_ms_max\": " << ProcessStats::percentile(tickMilliseconds, 1.0) << ",\n"
         << "  \"columns_sent\": " << columnsSent << ",\n"
         << "  \"bytes_per_column\": " << (columnsSent ? columnBytesSent / columnsSent : 0) << ",\n"
         << "  \"rss_mib\": " << ProcessStats::residentMiB() << ",\n"
         << "  \"rss_peak_mib\": " << ProcessStats::peakResidentMiB() << "\n"
         << "}\n";
}

void Server::consoleInput() {

    std::string line;
    while (running && std::getline(std::cin, line)) {
        if (!line.empty()) {
            std::lock_guard<std::mutex> lock(commandMutex);
            commandQueue.push(line);
        }
    }

}
