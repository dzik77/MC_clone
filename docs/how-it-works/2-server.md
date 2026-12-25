# 2. Server (`server/`)

[1. Shared code](1-shared-code.md) · [Overview](README.md) · Next: [3. Terrain](3-terrain.md)

| Class | Job |
|---|---|
| [`Server`](../../server/include/Server.hpp#L31) | network, players, the tick |
| [`World`](../../server/include/World.hpp#L33) | the loaded columns and the generator threads |
| [`TerrainGenerator`](../../server/include/TerrainGenerator.hpp#L11) | makes one column, see [3. Terrain](3-terrain.md) |
| [`Player`](../../server/include/Player.hpp#L7) | connection, true position, and the columns this player already has |

`main` reads the options `--port` (1234) and `--seed` (67), creates a `Server` and calls `run()`.

## One tick

[`Server::run`](../../server/src/Server.cpp#L34) repeats this until it is stopped:

1. **[Read the network](../../server/src/Server.cpp#L55).** Connect, disconnect, or a packet. Packets go to [`handlePacket`](../../server/src/ServerPackets.cpp#L12), see [5. Network](5-network.md).
2. **[Decide who needs which columns](../../server/src/Server.cpp#L96).** For each player who is new or has entered another column, compare the circle of 3,209 columns around them with `loadedChunkColumns`. Missing ones are requested, those outside the circle are taken away.
3. **[Unload](../../server/src/Server.cpp#L143).** Delete columns nobody has any more.
4. **[Send](../../server/src/Server.cpp#L149).** At most 50 finished columns per tick, for all players together. More would make the tick too long.
5. **[Console](../../server/src/Server.cpp#L196).** The only command is `exit`.
6. **[Sleep](../../server/src/Server.cpp#L216)** until 16 ms are over. If the tick took longer, print a warning.

16 ms are 62.5 ticks per second, not quite the 60 in `TARGET_TPS`, because 1000 / 60 is rounded to whole milliseconds.

## A player joins

There is no login. On a connection the server [creates a Player](../../server/src/Server.cpp#L62) at (0, 80, 0) and sends nothing about it. The client
simply starts with the same numbers, in the constructor of its own [`Player`](../../client/include/Engine/Player.hpp#L25). Both have to be
changed together. In the next step of the tick the new player has no columns yet, so all 3,209 are requested, nearest first.

Players are told apart by their network address and port.

## The life of a column

```
player comes near
   |
   v
World::sentAndLoadChunkColumn
   |-- already in chunkColumns ------------------------------.
   |                                                         |
   '-- missing -> chunksToGenerate -> generator thread -> chunksToSend -> Server sends 16 packets
                                                             |
                                     (new ones are also stored in chunkColumns)
player goes away
   |
   v
count - 1.  At 0 the column is deleted.
```

- [`sentAndLoadChunkColumn`](../../server/src/World.cpp#L5) puts the wish into the right queue.
- [`terrainGenerationWorkerThread`](../../server/src/World.cpp#L58) runs on 4 threads. Each takes up to 10 wishes, calls the generator and puts the results into `chunksToSend`.
- [`chunkColumnToPacket`](../../server/src/World.cpp#L27) compresses the 16 sections.
- [`unloadChunkColumns`](../../server/src/World.cpp#L44) uses `chunkColumnPlayersLoadedCount`: how many players have this column? At 0 it is erased.

**Nothing is saved.** A deleted column is made again from the seed when somebody comes back, so everything built there is gone.

A loaded column takes 64 KiB, one player alone keeps about 200 MiB of them loaded.

## Changing blocks

[`getBlockAt`](../../server/src/World.cpp#L97) and [`updateBlock`](../../server/src/World.cpp#L105) find the column, then the place in it. A column that is not loaded counts as air,
and changing a block there does nothing.
