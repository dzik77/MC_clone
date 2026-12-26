# Bugs: what is fixed and what is still wrong

State of `main` on 26 December 2026. Line numbers in the links belong to the version this file was committed with.

- **Tested** means: seen in a running game or measured. **Read** means: clear from the code, but nobody has seen it happen.
- Every open bug below is already solved on the branch `overnight`, in its own way. Fixing one here is worth it if you want
  to play or learn on `main`. For everything else, merging `overnight` is less work, and a fix here may conflict with it.

## Fixed

| Bug | Cause | Fix | Checked |
|---|---|---|---|
| Columns stayed missing after fast flight | The client created columns around its own position and threw away data for all others. The server never sent it again | [`loadTerrain`](../client/src/WorldGeneration/World.cpp#L70) creates the column when its data arrives. The server alone decides | Tested: 811 of 3,209 missing at 400 blocks/s before, 0 now |
| New data could be deleted together with an old column | An unloaded column waited in the world until no mesh thread used it. Data arriving meanwhile went into it | [`unloadChunkColumn`](../client/src/WorldGeneration/World.cpp#L106) takes it out at once, [`freeUnloadedColumns`](../client/src/WorldGeneration/World.cpp#L116) frees it later | Read |
| A player could get columns they had already left | The server only asked whether *any* player still wanted the column | It [checks the receiver](../server/src/Server.cpp#L164) before sending | Tested with two players: up to 13 columns too many before, 0 now |
| The server compared 3,209 columns per player in every tick | A leftover `\|\| 1` in the condition | The `\|\| 1` is gone, and the server [remembers the last column](../server/src/Server.cpp#L109) after checking it. Before, every move overwrote it, and a change could be missed | Tested: 128 to 317 columns missing with only the `\|\| 1` removed, 0 now |
| Crash "Not enough position slots" when flying through mountains | Probably the first bug as well: columns the client had made up were never unloaded | The same fix | Tested: seen once before, not in 2 flights since |

All in commit `d987f2d`. The clean-up before it also fixed three smaller ones:

| Bug | Cause | Commit |
|---|---|---|
| The client crashed every time it was closed | `~Player` used OpenGL after the window was gone | `78937b5` |
| Typing `exit` in the server did nothing, and `Ctrl+C` did not shut it down cleanly | The console thread was never started | `78937b5` |
| On exit the client released buffers it had never mapped | Found by the memory checks | `e97f632` |

Fixed after that:

| Bug | Cause | Fix | Checked |
|---|---|---|---|
| Water flickered while you moved: large pieces turned darker blue for a moment (was number 20) | The draw commands alternate between two halves of a buffer, and nothing checked that the graphics card had finished the older one. It then read a mix of two lists and drew some columns twice. Water is see-through, so twice looks darker | [`waitForFence`](../client/src/WorldGeneration/WorldRenderer.cpp#L118) waits until the card has finished with a half before the game writes to it again | Tested on NVIDIA: 75 of 1,980 pictures flashed in a flight over water before, 0 now, and not slower. It never happened on the graphics of the AMD processor |
| Gaps in far hills and water for a moment, while new land loaded (was number 22) | The mesh thread changed the number of triangles while the graphics card still had the old mesh, so too few or too many were drawn | Those four lines are gone. Only [`uploadMesh`](../client/src/WorldGeneration/WorldRenderer.cpp#L63) changes the numbers, together with the triangles | Tested: up to 6 % of the picture wrong at 100 blocks/s before, 0 now |

## Still wrong: you notice it while playing

| # | Bug | Cause | How to fix it | Checked |
|---|---|---|---|---|
| 1 | One click breaks several blocks | [`processInput`](../client/src/Game/Game.cpp#L356) asks "is the button down?" in every picture. There is no pause between two blocks. Placing has the same problem | Remember the time of the last block and wait about 0.25 s | Tested: a click of 0.1 s broke 4 blocks |
| 2 | You can dig through the bottom and fall for ever | Below y = 0 everything is air, and nothing brings you back | An unbreakable lowest layer, or put the player back to the start below y = -20 | Tested: y = -1167 after 17 s |
| 3 | What you build disappears when everybody walks away | [`unloadChunkColumns`](../server/src/World.cpp#L44) deletes the column, and the seed makes it new. Nothing is saved | Keep changed columns, and write them to disk | Tested: flew 600 blocks away and back, the block was gone |
| 4 | When the server stops, the game goes on as if nothing happened | On a lost connection [`pollEvents`](../client/src/Engine/Networking.cpp#L117) only prints a line to the console. Every further move is stored and never removed | Show a message and leave the world | Tested: 45,000 stored moves after 40 s, and memory grows |
| 5 | Without a server, the window hangs and cannot be closed | [`Game::run`](../client/src/Game/Game.cpp#L151) tries for ever, 5 s each time, and never lets the window react | Call `glfwPollEvents` between short attempts, and stop when the window is closed | Read |
| 6 | `F2` and `P` flicker on and off while held | They [switch](../client/src/Game/Game.cpp#L370) in every picture. `F5` does it right, with `wasF5Pressed` | The same trick for both keys | Read |
| 7 | Other players are invisible | The server never sends their positions. The code for [drawing a player](../client/src/Game/Game.cpp#L208) is commented out, so `F5` shows no body either | A new packet with all positions, then draw them | Read |
| 8 | Breaking and placing in the same picture can leave a block that only exists for others | There is room for one change per picture. If [placing](../client/src/Engine/Player.cpp#L156) finds no place, it also deletes the message about the broken block | A list of changes instead of one | Tested: block gone on the client, server never told |
| 9 | Two players change the same block at the same moment, and then see different things | The server tells [everybody but the author](../server/src/ServerPackets.cpp#L71), so each keeps the block of the other | Tell the author too. The last change then wins for all | Read |
| 10 | Trees grow only far inland | [`vegetation`](../server/src/TerrainGenerator.cpp#L26) is the same noise as `continentalness`: same type, scale and seed | Give it another seed | Tested: the two maps are identical |
| 11 | Wrong shadows at the corners of columns | Diagonal neighbours [count as air](../client/src/WorldGeneration/ChunkMesher.cpp#L50) | Give the mesher all eight neighbours | Read |
| 12 | After F1, the click back into the game also breaks a block | The click is read as input before the [mouse is caught](../client/src/Game/Game.cpp#L369) | Ignore the mouse buttons while `focus` is false | Read |
| 13 | A tiny jump of the view after a correction | The [replay](../client/src/Engine/Networking.cpp#L180) adds the last mouse movement again, at a tenth of its size. The stored angle already contains it | Remove that line | Read |

## Still wrong: it can go badly

| # | Bug | Cause | How to fix it | Checked |
|---|---|---|---|---|
| 14 | Anybody can freeze the server, or cheat | [`handlePacket`](../server/src/ServerPackets.cpp#L12) believes every packet: length, position, distance, speed and block type. A single move to a place a billion blocks away makes the collision check walk through all blocks on the way. The server also listens on all network interfaces, without a login | Check the length first, then every value. Until then, only play with people you trust | Read |
| 15 | Blocks change while mesh threads read them | [`updateBlock`](../client/src/WorldGeneration/World.cpp#L42) writes without a lock | Give each mesh job its own copy of the blocks | Read |
| 16 | A new block can be overwritten by an older copy of its column | If two requests for a new column come before it is finished, [`sentAndLoadChunkColumn`](../server/src/World.cpp#L5) makes it twice. The second replaces the first, with everything built in it. This needs two players, or one who leaves and comes back quickly | Remember which columns are being made | Read |
| 17 | The same on the client | A block change is applied at once, but column data [waits in a queue](../client/src/Engine/Networking.cpp#L144) until the end of the picture | Empty the queue first, as `unloadChunkColumn` does now | Read |
| 18 | Memory is lost with every block you change while alone | The server [creates a packet](../server/src/ServerPackets.cpp#L68) and sends it to nobody, so nobody deletes it. Very little each time | `if (packet->referenceCount == 0) enet_packet_destroy(packet);` after the loop | Read, also in the code of ENet |
| 19 | Movement gets jerky after many hours | The time is stored as [`float`](../client/src/Game/Game.cpp#L161). After 9 hours it only moves in steps of 4 ms | `double` | Calculated |
| 21 | One piece of graphics memory can get lost when its mesh grows | [`uploadMesh`](../client/src/WorldGeneration/WorldRenderer.cpp#L70) takes place 0 for "none", but it is also a real place | Ask for `vertexCount > 0` | Read |

## Slower than it needs to be

Not bugs, but the reason for much of phase 2 on `overnight`.

- Everything around you is [drawn](../client/src/WorldGeneration/WorldRenderer.cpp#L127), also what is behind you.
- About 1 GB of graphics memory is [reserved at the start](../client/src/WorldGeneration/WorldRenderer.cpp#L5).
- The server [compresses](../server/src/Server.cpp#L169) columns on its main thread, and the generator threads wait meanwhile.
- A new column also [builds its four neighbours again](../client/src/WorldGeneration/World.cpp#L154): up to 80 meshes instead of 16.
- New columns [wake at most one](../client/src/WorldGeneration/World.cpp#L169) mesh thread per picture, however much work there is.
- The client [sends a move](../client/src/Game/Game.cpp#L229) for every picture, so 1,000 per second at 1,000 FPS.

## Where to start

If you want to fix some of these on `main` yourself, this order gives the most for the least work:

1. **Small and easy:** 1 (clicks), 6 (keys), 12 (click after F1), 13 (view), 19 (time). A few lines each, all on the client.
2. **Small, on the server:** 9 (tell the author), 18 (packet), 10 (trees, but it changes the map).
3. **A bit more:** 2 (falling), 4 and 5 (connection), 8 (list of changes).
4. **Leave to `overnight`:** 3, 7, 11, 14, 15, 16 and 20 need new parts, and those already exist there.

Before the game is played with strangers, number 14 has to be solved.
