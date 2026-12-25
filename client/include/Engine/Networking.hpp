#pragma once
#include <enet/enet.h>
#include <string>
#include <iostream>
#include <PacketType.hpp>
#include <queue>
#include <Section.hpp>
#include <glm/glm.hpp>
#include <deque>
#include <IWorldAccesor.hpp>

class Player;
class World;
#include <IWorldAccesor.hpp>

// A section as it came from the network, waiting to be put into its column.
struct ReceivedSection {
    int x, y, z; // column x, height, column z
    SectionPtr section;
};

// One move that the server has not confirmed yet, with everything needed to repeat it.
struct SavedClientState {
    uint32_t sequenceID;
    glm::vec3 predictedPosition;
    float yaw,pitch;
    uint8_t input;
    float xoffset,yoffset;
    float dt;
};

// The connection to the server.
//
// Moves are shown at once and sent afterwards. Each one is remembered until the server answers.
// If the server disagrees, the player goes back to the server's position and all newer moves are
// played again on top, so a correction does not swallow the keys pressed in the meantime.
class Networking {

    public:

        Networking();
        ~Networking();
        void initialize(std::queue<ReceivedSection> &receivedChunks, Player &player, World &worldAccessor);
        void sendPlayerMovePacket(SavedClientState state);
        void sendPlaceBlockPacket(glm::ivec3 position, Block block);
        void sendDestroyBlockPacket(glm::ivec3 position);
        bool connectToServer(std::string ip, uint16_t port);
        void disconnect();
        void pollEvents();
        void handleEvents(ENetEvent& event);

    private:

        ENetHost* client;
        ENetAddress address;
        ENetPeer* serverPeer;

        std::queue<ReceivedSection>* receivedChunks;

        Player* player;
        World* worldAccessor;
        int currentSequenceID = 1;
        std::deque<SavedClientState> clientStateHistory;
        // If a rejection ever needs to replay more than this many buffered inputs (e.g. after a
        // network stall backs up clientStateHistory), replaying them all synchronously would stall
        // the main thread, so we snap to the server position and drop the backlog instead.
        static constexpr size_t MAX_CLIENT_STATE_HISTORY = 60;

};
