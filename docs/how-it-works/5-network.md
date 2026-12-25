# 5. Network

[4. Client](4-client.md) · [Overview](README.md) · Next: [6. Blocks to triangles](6-blocks-to-triangles.md)

Files: `core/include/PacketType.hpp` (the messages), `client/src/Engine/Networking.cpp`, `server/src/ServerPackets.cpp`.

The library ENet sends packets over UDP. It offers two ways, on two channels:

- **Channel 0, reliable**: arrives for sure and in order. For chunks, block changes and corrections.
- **Channel 1, unreliable**: may get lost. For moves and their confirmation, because the next one makes up for it.

## The messages

A message is a C++ struct, sent byte for byte. The first byte is always the type.

| Message | Direction | Content | Bytes |
|---|---|---|---|
| [`PlayerMove`](../../core/include/PacketType.hpp#L39) | client → server | number of the move, wanted position | 17 |
| [`ServerAuthoritativeState`](../../core/include/PacketType.hpp#L44) | server → client | number of the move, true position, `wasRejected` | 18 |
| [`PlaceBlock`](../../core/include/PacketType.hpp#L50) | client → server | position, block | 14 |
| [`DestroyBlock`](../../core/include/PacketType.hpp#L55) | client → server | position | 13 |
| [`BlockUpdate`](../../core/include/PacketType.hpp#L59) | server → other clients | position, block | 14 |
| [`Chunk`](../../core/include/PacketType.hpp#L35) | server → client | position of the section, then its compressed blocks | 15 to 4,126 |
| [`UnloadChunkColumn`](../../core/include/PacketType.hpp#L68) | server → client | column position | 9 |

`RequestChunk` and `PlayerInitialPosition` are left over from an older design. Nobody sends or reads them.

## Moving: predict, check, correct

If the client waited for the server before moving you, every key would feel late. So it moves you first and asks afterwards.

**1. The client predicts.** [`updatePhysics`](../../client/src/Engine/Player.cpp#L199) moves you. [`sendPlayerMovePacket`](../../client/src/Engine/Networking.cpp#L25) sends the new position with a growing number
and keeps a copy in `clientStateHistory`: keys, view, time step ([`SavedClientState`](../../client/include/Engine/Networking.hpp#L16)).

**2. The server checks.** In [`handlePacket`](../../server/src/ServerPackets.cpp#L16) it ignores moves older than the last one. Otherwise it takes *its own* position of you, tries to go from there to the wanted one with the same
`updateEntity`, and stops at walls. Where it ends up is the truth.

**3. The server answers.** If its position and yours differ by more than 0.001 on any axis, [`wasRejected`](../../server/src/ServerPackets.cpp#L44) is true and the answer is sent reliably. Otherwise it is only a
confirmation.

**4. The client tidies up or corrects.** [`handleEvents`](../../client/src/Engine/Networking.cpp#L147) first forgets all moves up to the confirmed number. If the move was rejected, it goes to the server's position and
[plays all newer moves again](../../client/src/Engine/Networking.cpp#L177) from the history. Example:

```
moves sent            101   102   103   104
server rejects 101                              "you are at A, not at B"
client                go to A, replay 102, 103, 104  ->  no key is lost
```

With more than 60 unconfirmed moves it only jumps to the server's position, because replaying them would freeze the picture.

The server checks walls, **not speed**. A client could move very far in one packet through free air. The free camera depends on this.

## Changing a block

1. The client changes its own world at once and sends `PlaceBlock` or `DestroyBlock`.
2. The [`server`](../../server/src/ServerPackets.cpp#L62) changes its world and sends `BlockUpdate` to **all other** players, wherever they are.
3. Their client calls [`updateBlock`](../../client/src/Engine/Networking.cpp#L190), which also rebuilds the mesh.

The server does not check anything here: not the distance, not whether the block exists. The sender gets no answer.

## Compressed chunks

[`encodeChunk`](../../core/include/ChunkCompression.hpp#L29) uses the fact that most of the world is boring:

```
whole section one kind of block?   ->  1, block                  (2 bytes, for example only air)
otherwise, for each of 16 layers:
    layer one kind of block?       ->  1, block                  (2 bytes)
    otherwise                      ->  0, all 256 blocks         (257 bytes)
```

[`decodeChunk`](../../core/include/ChunkCompression.hpp#L88) does the reverse on the client. Both have to be changed together. `ChunkPacket` is the unpacked form and never travels over the network, in spite of its name.

## Connecting

[`connectToServer`](../../client/src/Engine/Networking.cpp#L72) waits up to 5 seconds per try, and the window does not react during that time. When the connection is lost later, the client prints "Disconnected from server."
and plays on without a server.
