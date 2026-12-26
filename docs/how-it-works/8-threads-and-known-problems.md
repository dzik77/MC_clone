# 8. Threads and known problems

[7. Drawing](7-drawing.md) · [Overview](README.md)

## What runs at the same time

| Program | Thread | Does |
|---|---|---|
| Client | main | keys, physics, network, everything with OpenGL |
| Client | 4 mesh threads | blocks to triangles |
| Server | main | network, players, changes to the world |
| Server | 4 generator threads | new columns |
| Server | console | waits for typed text and passes it on |

The rule on both sides: **the main thread owns the world**. The others get a job through a queue and give the result back through another queue.

| Lock | Protects |
|---|---|
| client [`jobsMutex`](../../client/include/WorldGeneration/MeshWorkers.hpp#L52) | sections waiting for a mesh |
| client [`finishedMutex`](../../client/include/WorldGeneration/MeshWorkers.hpp#L58) | sections waiting to be copied to the graphics card |
| client [`meshMutex`](../../client/include/WorldGeneration/Chunk.hpp#L43) | the new triangles of one section. The main thread only tries this lock and never waits, so the picture does not stop |
| server [`chunksToGenerateMutex`](../../server/include/World.hpp#L100) | columns waiting to be generated |
| server [`chunksToSendMutex`](../../server/include/World.hpp#L64) | finished columns waiting to be sent |
| server [`commandMutex`](../../server/include/Server.hpp#L73) | typed commands |

## Known problems in this version

The up-to-date list for `main`, with causes and how to fix them, is in [bugs.md](../bugs.md).

Useful for the review: many of the later changes exist because of one of these. "Fixed in" is the step on the branch `overnight`.

**You can notice it while playing**

| Problem | Where | Fixed in |
|---|---|---|
| What you built is gone once everybody has walked away | [`unloadChunkColumns`](../../server/src/World.cpp#L44) | 3.7 |
| Other players are invisible | nothing sends their positions | 3.5 |
| `F2` and `P` switch in every picture while held | [`processInput`](../../client/src/Game/Game.cpp#L371) | 2.5 |
| After a correction the view jumps a little: a tenth of the last mouse movement is added again | [`handleEvents`](../../client/src/Engine/Networking.cpp#L180) | 2.5 |
| Corner shadows are wrong at the corners of columns: diagonal neighbours count as air | [`getBlockSafe`](../../client/src/WorldGeneration/ChunkMesher.cpp#L50) | 2.1 |

**It costs speed or memory**

| Problem | Where | Fixed in |
|---|---|---|
| Everything around you is drawn, also behind you | [`renderOpaque`](../../client/src/WorldGeneration/WorldRenderer.cpp#L127) | 2.4 |
| 1,060 MB on the graphics card are reserved at the start | [`initialize`](../../client/src/WorldGeneration/WorldRenderer.cpp#L8) | 2.3 |
| Chunks are compressed on the main thread, while the generator threads wait for the lock | [`Server::run`](../../server/src/Server.cpp#L149) | 2.2 |
| A new column also rebuilds its four neighbours, so up to 80 meshes instead of 16 | [`generateMesh`](../../client/src/WorldGeneration/World.cpp#L154) | 2.2 |
| New jobs wake only one mesh thread per picture | [`wakeOne`](../../client/src/WorldGeneration/World.cpp#L169) | 2.2 |
| One move is sent per picture instead of a fixed number per second | [`Game::run`](../../client/src/Game/Game.cpp#L229) | 2.5 |

**It can go wrong**

| Problem | Where | Fixed in |
|---|---|---|
| The server trusts every packet: length, position, block type, distance, speed | [`handlePacket`](../../server/src/ServerPackets.cpp#L12) | 3.2 |
| The main thread changes blocks while mesh threads read them | [`updateBlock`](../../client/src/WorldGeneration/World.cpp#L42) | 2.1 |
| Two players wanting the same new column create it twice. The second copy overwrites blocks changed in between | [`sentAndLoadChunkColumn`](../../server/src/World.cpp#L5) | 2.2 |
| A block change leaks its packet when nobody else is connected | [`handlePacket`](../../server/src/ServerPackets.cpp#L68) | 2.2 |
| The piece at the very start of the large buffers is not given back when its mesh grows, because place 0 is taken for "none" | [`uploadMesh`](../../client/src/WorldGeneration/WorldRenderer.cpp#L70) | 2.3 |

**Found while writing this documentation**

| Problem | Where | On `overnight` |
|---|---|---|
| Trees only grow far inland, because two noise maps are the same, see [3. Terrain](3-terrain.md) | [`constructor`](../../server/src/TerrainGenerator.cpp#L26) | the generator was rewritten, this map no longer exists |
| A block change that arrives in the same picture as its column is overwritten: the change is applied at once, the older column data only afterwards in `loadTerrain`. Found by reading, not seen in play | [`handleEvents`](../../client/src/Engine/Networking.cpp#L144) | the queue between the two no longer exists |
| `chunkBlocks` has the size `CHUNK_SIZE * CHUNK_COLUMN_HEIGHT * CHUNK_SIZE`. That is only right because both are 16. A higher world would need `CHUNK_SIZE` three times | [`ChunkPacket`](../../core/include/PacketType.hpp#L30) | this struct no longer exists |

**Fixed on this branch**

| Problem | How it works now |
|---|---|
| Columns stayed missing after a very fast flight. The client created columns around its own position and threw away data for all others, and the server never sent it again | the server alone decides: [`loadTerrain`](../../client/src/WorldGeneration/World.cpp#L70) creates a column when its data arrives |
| Coming back quickly, new data could go into the old column that was waiting to be deleted (found by reading) | [`unloadChunkColumn`](../../client/src/WorldGeneration/World.cpp#L106) removes the column at once |
| With two players, a column finished late was still sent to a player who had left it | the server [checks the receiver](../../server/src/Server.cpp#L164) before sending |
| A leftover `\|\| 1` checked all 3,209 columns for every player in every tick | the server [remembers the last column](../../server/src/Server.cpp#L109) and only looks when it changes |
| Water flickered while moving, because draw commands were overwritten while the graphics card still read them | [`waitForFence`](../../client/src/WorldGeneration/WorldRenderer.cpp#L118) waits until the card has finished with that half |
| Gaps in far hills for a moment, because the mesh thread changed the number of triangles before the new mesh was on the graphics card | only [`uploadMesh`](../../client/src/WorldGeneration/WorldRenderer.cpp#L63) changes the numbers, together with the triangles |
