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

Useful for the review: many of the later changes exist because of one of these. "Fixed in" is the step on the branch `overnight`.

**You can notice it while playing**

| Problem | Where | Fixed in |
|---|---|---|
| What you built is gone once everybody has walked away | [`unloadChunkColumns`](../../server/src/World.cpp#L44) | 3.7 |
| Other players are invisible | nothing sends their positions | 3.5 |
| `F2` and `P` switch in every picture while held | [`processInput`](../../client/src/Game/Game.cpp#L371) | 2.5 |
| After a correction, mouse movement counts twice | [`handleEvents`](../../client/src/Engine/Networking.cpp#L180) | 2.5 |
| Corner shadows are wrong at the corners of columns: diagonal neighbours count as air | [`getBlockSafe`](../../client/src/WorldGeneration/ChunkMesher.cpp#L50) | 2.1 |

**It costs speed or memory**

| Problem | Where | Fixed in |
|---|---|---|
| Everything around you is drawn, also behind you | [`renderOpaque`](../../client/src/WorldGeneration/WorldRenderer.cpp#L112) | 2.4 |
| 1,060 MB on the graphics card are reserved at the start | [`initialize`](../../client/src/WorldGeneration/WorldRenderer.cpp#L8) | 2.3 |
| A leftover `\|\| 1` checks all 3,209 columns for every player in every tick | [`Server::run`](../../server/src/Server.cpp#L107) | 2.2 |
| Chunks are compressed on the main thread, while the generator threads wait for the lock | [`Server::run`](../../server/src/Server.cpp#L147) | 2.2 |
| A new column also rebuilds its four neighbours, so up to 80 meshes instead of 16 | [`generateMesh`](../../client/src/WorldGeneration/World.cpp#L164) | 2.2 |
| New jobs wake only one mesh thread per picture | [`wakeOne`](../../client/src/WorldGeneration/World.cpp#L179) | 2.2 |
| One move is sent per picture instead of a fixed number per second | [`Game::run`](../../client/src/Game/Game.cpp#L229) | 2.5 |

**It can go wrong**

| Problem | Where | Fixed in |
|---|---|---|
| The server trusts every packet: length, position, block type, distance, speed | [`handlePacket`](../../server/src/ServerPackets.cpp#L12) | 3.2 |
| The main thread changes blocks while mesh threads read them | [`updateBlock`](../../client/src/WorldGeneration/World.cpp#L41) | 2.1 |
| Two players wanting the same new column create it twice. The second copy overwrites blocks changed in between | [`sentAndLoadChunkColumn`](../../server/src/World.cpp#L5) | 2.2 |
| A block change leaks its packet when nobody else is connected | [`handlePacket`](../../server/src/ServerPackets.cpp#L71) | 2.2 |
| Draw commands may be overwritten while the graphics card still reads them, two halves are not a guarantee | [`draw`](../../client/src/WorldGeneration/WorldRenderer.cpp#L103) | 2.4 |
| The piece at the very start of the large buffers is not given back when its mesh grows, because place 0 is taken for "none" | [`uploadMesh`](../../client/src/WorldGeneration/WorldRenderer.cpp#L66) | 2.3 |

**Found while writing this documentation**

| Problem | Where | On `overnight` |
|---|---|---|
| Trees only grow far inland, because two noise maps are the same, see [3. Terrain](3-terrain.md) | [`constructor`](../../server/src/TerrainGenerator.cpp#L26) | the generator was rewritten, this map no longer exists |
| A block change that arrives in the same picture as its column is overwritten: the change is applied at once, the older column data only afterwards in `loadTerrain`. Found by reading, not seen in play | [`handleEvents`](../../client/src/Engine/Networking.cpp#L144) | the queue between the two no longer exists |
| Columns stay missing after a very fast flight with turns. The client throws away data for a column it has not created itself, and the server never sends it again. Tested: 811 of 3209 columns missing after turns at 400 blocks/s, none when the column is created as its data arrives | [`loadTerrain`](../../client/src/WorldGeneration/World.cpp#L99) | the column is created when its data arrives |
| `chunkBlocks` has the size `CHUNK_SIZE * CHUNK_COLUMN_HEIGHT * CHUNK_SIZE`. That is only right because both are 16. A higher world would need `CHUNK_SIZE` three times | [`ChunkPacket`](../../core/include/PacketType.hpp#L30) | this struct no longer exists |
