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
            auto it = connectedClients.find(event.peer->address);
            if (it != connectedClients.end()) {
                Player& player = it->second;
                if (playerMovePacket->sequenceID > player.lastProcessedInputSequenceID){

                    player.previousChunkColumnPosition = {static_cast<int>(std::floor(player.position.x / WorldConfig::CHUNK_SIZE)),
                                                          static_cast<int>(std::floor(player.position.z / WorldConfig::CHUNK_SIZE))};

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
            world.updateBlock(placeBlockPacket->position, placeBlockPacket->block);

            BlockUpdatePacket blockUpdatePacket;
            blockUpdatePacket.position = placeBlockPacket->position;
            blockUpdatePacket.block = placeBlockPacket->block;

            ENetPacket* packet = enet_packet_create(&blockUpdatePacket, sizeof(BlockUpdatePacket), ENET_PACKET_FLAG_RELIABLE);
            for (int i = 0; i < server->peerCount; i++) {
                ENetPeer* peer = &server->peers[i];
                if (peer->state != ENET_PEER_STATE_CONNECTED || peer == event.peer) {
                    continue;
                }
                enet_peer_send(peer, 0, packet);
            }

            break;

        }
        case PacketType::DestroyBlock: {

            DestroyBlockPacket* destroyBlockPacket = reinterpret_cast<DestroyBlockPacket*>(event.packet->data);
            world.updateBlock(destroyBlockPacket->position, Block::AIR);

            BlockUpdatePacket blockUpdatePacket;
            blockUpdatePacket.position = destroyBlockPacket->position;
            blockUpdatePacket.block = Block::AIR;

            ENetPacket* packet = enet_packet_create(&blockUpdatePacket, sizeof(BlockUpdatePacket), ENET_PACKET_FLAG_RELIABLE);
            for (int i = 0; i < server->peerCount; i++) {
                ENetPeer* peer = &server->peers[i];
                if (peer->state != ENET_PEER_STATE_CONNECTED || peer == event.peer) {
                    continue;
                }
                enet_peer_send(peer, 0, packet);
            }

            break;

        }
        default:
        
            break;
    }

    enet_packet_destroy(event.packet);
}
