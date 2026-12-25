// What the server does with each packet from a client. Everything here runs on the main thread.
#include <Server.hpp>

void Server::sendUnloadChunkColumnPacket(ENetPeer* peer, glm::ivec2 chunkColumnPos) {
    UnloadChunkColumnPacket packet;
    packet.chunkColumnX = chunkColumnPos.x;
    packet.chunkColumnZ = chunkColumnPos.y;
    ENetPacket* enetPacket = enet_packet_create(&packet, sizeof(UnloadChunkColumnPacket), ENET_PACKET_FLAG_RELIABLE);
    enet_peer_send(peer, 0, enetPacket);
}

void Server::handlePacket(ENetEvent& event) {
    
    PacketType packetType = static_cast<PacketType>(event.packet->data[0]);
    switch(packetType) {
        case PacketType::PlayerMove: {

            PlayerMovePacket* playerMovePacket = reinterpret_cast<PlayerMovePacket*>(event.packet->data);
            auto it = players.find(idOf(event.peer));
            if (it != players.end()) {
                Player& player = it->second;
                if (playerMovePacket->sequenceID > player.lastProcessedInputSequenceID){

                    Entity entity;
                    entity.position = player.position;
                    entity.velocity = playerMovePacket->position - player.position;
                    setBoundingBoxForPlayer(entity);

                    glm::vec3 deltaMovmemnt = updateEntity(entity, 1.0f, world);
                    player.position += deltaMovmemnt;
                    
                    ServerAuthoritativeStatePacket serverAuthoritativeStatePacket;
                    serverAuthoritativeStatePacket.lastProcessedInputSequenceID = playerMovePacket->sequenceID;
                    serverAuthoritativeStatePacket.truePosition = player.position;

                    // send server authoritative state packet
                    player.lastProcessedInputSequenceID = playerMovePacket->sequenceID;
                    if (abs(player.position.x - playerMovePacket->position.x) > 0.001f || 
                        abs(player.position.y - playerMovePacket->position.y) > 0.001f || 
                        abs(player.position.z - playerMovePacket->position.z) > 0.001f) {
                        serverAuthoritativeStatePacket.wasRejected = true;
                        
                        // IMPORTANT: Use ENET_PACKET_FLAG_RELIABLE to ensure the packet is delivered reliably
                        ENetPacket* packet = enet_packet_create(&serverAuthoritativeStatePacket, sizeof(ServerAuthoritativeStatePacket), ENET_PACKET_FLAG_RELIABLE);
                        enet_peer_send(event.peer, 0, packet);
                    } else {
                        serverAuthoritativeStatePacket.wasRejected = false;

                        // not IMPORTANT: send on channel 1 without ENET_PACKET_FLAG_RELIABLE since it's not critical to be delivered
                        ENetPacket* packet = enet_packet_create(&serverAuthoritativeStatePacket, sizeof(ServerAuthoritativeStatePacket), 0);
                        enet_peer_send(event.peer, 1, packet);
                    }

                }
            }
            break;

        }
        case PacketType::PlaceBlock: {
            PlaceBlockPacket* placeBlockPacket = reinterpret_cast<PlaceBlockPacket*>(event.packet->data);
            editBlock(placeBlockPacket->position, placeBlockPacket->block);
            break;
        }
        case PacketType::DestroyBlock: {
            DestroyBlockPacket* destroyBlockPacket = reinterpret_cast<DestroyBlockPacket*>(event.packet->data);
            editBlock(destroyBlockPacket->position, Block::AIR);
            break;
        }
        default:
        
            break;
    }
}

void Server::editBlock(glm::ivec3 position, Block block) {
    world.updateBlock(position, block);

    BlockUpdatePacket packet;
    packet.position = position;
    packet.block = block;
    // Everybody who can see the column, the author too. When two players edit the same block at the same
    // time, all of them then end up with what the server decided last.
    for (PlayerId id : world.getSubscribers(ChunkMath::columnOf(position))) {
        ENetPeer* peer = players.at(id).peer;
        ENetPacket* enetPacket = enet_packet_create(&packet, sizeof(packet), ENET_PACKET_FLAG_RELIABLE);
        // Fails when the player is just disconnecting.
        if (enet_peer_send(peer, 0, enetPacket) < 0) enet_packet_destroy(enetPacket);
    }
}
