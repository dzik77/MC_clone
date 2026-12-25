#include "Server.hpp"
#include <ProcessStats.hpp>
#include <fstream>

Server::Server(const ServerOptions& options) : options(options), world(options.seed) {
    if (enet_initialize() != 0) {
        throw std::runtime_error("Failed to initialize ENet");
    }

    address.host = ENET_HOST_ANY; // Bind to all available interfaces
    address.port = options.port; // Set the port number

    server = enet_host_create(&address, 32, 2, 0, 0); // Create the server host
    if (server == nullptr) {
        throw std::runtime_error("Failed to create ENet server host");
    }

    setRenderDistance(renderDistance); // Initialize chunksToLoadOffset based on the render distance

    std::cout << "Server initialized and listening on port " << address.port << std::endl;

}

void Server::setRenderDistance(int distance) {
    renderDistance = distance;
    chunksToLoadOffset = ChunkMath::columnsInRadius(distance);
}

Server::~Server() {
    enet_host_destroy(server);
    enet_deinitialize();    
}

void Server::run() {
    
    consoleThread = std::thread(&Server::consoleInput, this);
    world.startTerrainGenerationThreads();

    while(running) {

        auto tickStartTime = std::chrono::high_resolution_clock::now();

#ifdef PERFORMANCE_DEBUG
        auto stepStartTime = tickStartTime;
        auto logStep = [&stepStartTime](const char* stepName) {
            auto now = std::chrono::high_resolution_clock::now();
            std::cout << "[PERF] " << stepName << ": "
                      << std::chrono::duration_cast<std::chrono::microseconds>(now - stepStartTime).count()
                      << "us" << std::endl;
            stepStartTime = now;
        };
#endif

        ENetEvent event;
        while (enet_host_service(server, &event, 0) > 0) {
            switch (event.type) {
                case ENET_EVENT_TYPE_CONNECT: {

                    std::cout << "A new client connected from "
                                << event.peer->address.host << ":" << event.peer->address.port
                                << std::endl;
                    glm::vec3 initialPosition(0.0f, 80.0f, 0.0f);
                    connectedClients[event.peer->address] = {event.peer, initialPosition, glm::ivec2(0, 0), {}, 0};
                    newlyConnectedClients.insert(event.peer->address); // Mark the client as newly connected
                    event.peer->data = (void*)"Player 1";

                    //sent PlayerInitialPositionPacket to the client

                    break;
                }
                case ENET_EVENT_TYPE_RECEIVE:
                    handlePacket(event);
                    break;
                case ENET_EVENT_TYPE_DISCONNECT: {
                    std::cout << (char *)event.peer->data << " disconnected." << std::endl;
                    event.peer->data = nullptr;
                    // Unload all chunk columns for this player
                    std::vector<glm::ivec2> chunkColumnsToUnload;
                    auto &player = connectedClients[event.peer->address];
                    for (const auto& chunkColumnPos : player.loadedChunkColumns) {
                        chunkColumnsToUnload.push_back(chunkColumnPos);
                    }
                    world.unloadChunkColumns(chunkColumnsToUnload);
                    connectedClients.erase(event.peer->address);
                    break;
                }
                case ENET_EVENT_TYPE_NONE:
                    break;
            }
        }

#ifdef PERFORMANCE_DEBUG
        logStep("Event handling");
#endif

        // update chunks for players
        std::vector<glm::ivec2> chunkColumnsToUnload;
        for (auto& [address, player] : connectedClients) {
            glm::ivec2 currentChunkColumnPos = {static_cast<int>(std::floor(player.position.x / WorldConfig::CHUNK_SIZE)),
                                      static_cast<int>(std::floor(player.position.z / WorldConfig::CHUNK_SIZE))};
            
            // check if player has moved to a new chunk column
            bool isNewlyConnected = newlyConnectedClients.find(address) != newlyConnectedClients.end();
            if (isNewlyConnected) {
                newlyConnectedClients.erase(address); // Remove from newly connected set
            }
            if (currentChunkColumnPos != player.previousChunkColumnPosition || isNewlyConnected) {
                // Only remembered here: several moves can arrive in one tick, and none of them may hide a change.
                player.previousChunkColumnPosition = currentChunkColumnPos;

                // loading chunks based on render distance
                for (auto& offset : chunksToLoadOffset) {
                    glm::ivec2 chunkColumnToLoad = currentChunkColumnPos + offset;
                    if (player.loadedChunkColumns.find(chunkColumnToLoad) == player.loadedChunkColumns.end()) {
                        player.loadedChunkColumns.insert(chunkColumnToLoad);
                        world.playerLoadedChunkColumn(chunkColumnToLoad);
                        world.sentAndLoadChunkColumn(chunkColumnToLoad, player.peer);
                    }
                }

                // unloading chunks based on render distance
                // iterate back-to-front and erase by iterator: unordered_dense erases via swap-and-pop,
                // which invalidates end() and can skip elements under forward iteration + erase
                for (auto idx = player.loadedChunkColumns.size(); idx > 0;) {
                    --idx;
                    auto it = player.loadedChunkColumns.begin() + static_cast<std::ptrdiff_t>(idx);
                    glm::ivec2 chunkColumnPos = *it;
                    if ((currentChunkColumnPos.x - chunkColumnPos.x) * (currentChunkColumnPos.x - chunkColumnPos.x) +
                        (currentChunkColumnPos.y - chunkColumnPos.y) * (currentChunkColumnPos.y - chunkColumnPos.y) > renderDistance * renderDistance) {
                        chunkColumnsToUnload.push_back(chunkColumnPos);
                        player.loadedChunkColumns.erase(it);
                        sendUnloadChunkColumnPacket(player.peer, chunkColumnPos);
                    }
                }

            }
        }

#ifdef PERFORMANCE_DEBUG
        logStep("Chunk load/unload bookkeeping");
#endif

        world.unloadChunkColumns(chunkColumnsToUnload);

#ifdef PERFORMANCE_DEBUG
        logStep("Chunk column unloading");
#endif

        // Chunk sending
        {
            std::lock_guard<std::mutex> lock(world.chunksToSendMutex);
            int chunksSentThisTick = 0;
            while (!world.chunksToSend.empty() && chunksSentThisTick < maxChunkColumnsSentPerTick) {
                ChunkToSend& chunkToSend = world.chunksToSend.front();
                if (world.playersLoadedChunkColumn(chunkToSend.chunkPacket->position) <= 0) {
                    world.chunksToSend.pop(); // Remove the chunk from the queue
                    continue; // Skip sending this chunk if no players have it loaded
                }
                if (chunkToSend.upload) {
                    world.uploadChunk(chunkToSend.chunkPacket);
                }
                // The player may have moved on or left while the column was generated. The client keeps
                // everything it gets until we tell it to unload, so it must not get this one any more.
                auto receiver = connectedClients.find(chunkToSend.peer->address);
                if (receiver == connectedClients.end() || !receiver->second.loadedChunkColumns.contains(chunkToSend.chunkPacket->position)) {
                    world.chunksToSend.pop();
                    continue;
                }
                ChunkSendBuffer* chunkColumnBuffers = world.chunkColumnToPacket(*chunkToSend.chunkPacket);
                for (int y = 0; y < WorldConfig::CHUNK_COLUMN_HEIGHT; y++) {
                    ENetPacket* packet = enet_packet_create(chunkColumnBuffers[y].data, chunkColumnBuffers[y].length, ENET_PACKET_FLAG_RELIABLE);
                    enet_peer_send(chunkToSend.peer, 0, packet);
                    columnBytesSent += chunkColumnBuffers[y].length;
                }
                columnsSent++;
                delete[] chunkColumnBuffers;
                world.chunksToSend.pop();
                chunksSentThisTick++;
            }
        }

#ifdef PERFORMANCE_DEBUG
        logStep("Chunk sending");
#endif

        // input handling
        std::string command = "";
        {
            std::lock_guard<std::mutex> lock(commandMutex);
            if (!commandQueue.empty()) {
                command = commandQueue.front();
                commandQueue.pop();
            }
        }

        // command processing
        if (!command.empty()) {
            if (command == "exit") {
                std::cout << "Shutting down server..." << std::endl;
                running = false;
            } else {
                std::cout << "Unknown command: " << command << std::endl;
            }
        }

#ifdef PERFORMANCE_DEBUG
        logStep("Command handling");
#endif

        auto tickEndTime = std::chrono::high_resolution_clock::now();
        if (!options.metricsFile.empty()) {
            tickMilliseconds.push_back(std::chrono::duration<double, std::milli>(tickEndTime - tickStartTime).count());
        }
        auto tickDuration = std::chrono::duration_cast<std::chrono::milliseconds>(tickEndTime - tickStartTime);
        if (tickDuration < TICK_DURATION) {
            std::this_thread::sleep_for(TICK_DURATION - tickDuration);
        } else {
            std::cout << "Warning: Server tick took longer than expected: " << tickDuration.count() << "ms" << std::endl;
        }

    }

    // getline cannot be interrupted, so the thread is left behind and ends with the process.
    consoleThread.detach();
    world.stopTerrainGenerationThreads();
    if (!options.metricsFile.empty()) writeMetrics();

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
