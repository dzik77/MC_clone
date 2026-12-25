# How the game works (the project before the new features)

This describes the code on the branch `old-project-docs`: your original project after the clean-up (tag `night-phase-1`),
plus one fix to how columns are loaded, see the end of [page 8](8-threads-and-known-problems.md). Line numbers in the links
are correct for this branch only. To have the matching code in front of you:

```bash
git switch old-project-docs
```

## The idea in one minute

There are two programs. **The server owns the truth**: it makes the world, checks every move and tells everybody what
changed. **The client shows it**: it keeps a copy of the world around you, turns it into triangles and draws them. They
only talk through network packets, even when both run on your computer.

```
   SERVER (server_app)                                CLIENT (client_app)

   Server::run, one tick every 16 ms                  Game::run, one round per picture

   noise -> blocks          Chunk packets             blocks -> triangles -> graphics card -> screen
   TerrainGenerator  ------------------------------>  World, ChunkMesher, WorldRenderer

   check the move           "I want to be here"       keys -> movement, shown at once
   ServerPackets     <------------------------------  Player, Networking
                     ------------------------------>
                            "you are here"            correct the position if they disagree

   change the block         place / destroy           mouse button -> ray -> block
   World             <------------------------------  Player
                     ------------------------------>
                            BlockUpdate, to the other players

              both use core/: blocks, packets, physics, chunk maths
```

## Read in this order

| Page | Answers |
|---|---|
| [1. Shared code](1-shared-code.md) | What is a block, a section, a column? How do collision and ray casts work? |
| [2. Server](2-server.md) | What happens in one tick? Who gets which part of the world? |
| [3. Terrain](3-terrain.md) | How does a seed become mountains, water and trees? |
| [4. Client](4-client.md) | What happens in one picture? How do keys, movement and cameras work? |
| [5. Network](5-network.md) | Which packets exist? What are prediction and correction? |
| [6. Blocks to triangles](6-blocks-to-triangles.md) | The way of a column from the network to the graphics card |
| [7. Drawing](7-drawing.md) | How are 50,000 sections drawn with two calls? |
| [8. Threads and known problems](8-threads-and-known-problems.md) | What runs at the same time, and what was wrong in this version? |

Short of time? Read 2, 4 and 5. They hold the logic of the game; the rest is about making it fast.

## Folders

| Folder | Becomes | Contains |
|---|---|---|
| `core/` | a library both programs use | blocks, packets, physics, chunk maths |
| `server/` | `server_app` | tick loop, players, world, terrain |
| `client/` | `client_app` | window, input, network, meshing, drawing, shaders, textures |
| `bot/` | `bot_app` | players without a picture, for load tests (new, phase 0) |
| `tests/`, `tools/` | test programs and scripts | (new, phase 0) |
| `deps/FastNoise2` | a library | the noise for the terrain |

`CMakeLists.txt` finds the `.cpp` files of `core`, `server` and `client` by itself, so a new file needs no entry there.

> **Same name, different class.** `World`, `Player` and `ChunkColumn` exist twice: once in `server/`, once in `client/`.
> They are never in the same program and share no code. Always look at the folder first.

## Where is ...?

| I want to find | Look at |
|---|---|
| the start of the client | [`main`](../../client/src/Game/main.cpp#L3), then [`Game::Game`](../../client/src/Game/Game.cpp#L3) and [`Game::run`](../../client/src/Game/Game.cpp#L148) |
| the start of the server | [`main`](../../server/src/main.cpp#L13), then [`Server::run`](../../server/src/Server.cpp#L34) |
| the list of blocks | [`Block`](../../core/include/Block.hpp#L8) |
| which texture a block has | [`getTextureID`](../../core/include/Block.hpp#L26) and [`texturePaths`](../../client/include/Game/Game.hpp#L58) |
| the size of the world | [`WorldConfig`](../../core/include/WorldConfig.hpp#L4) |
| keys | [`Game::processInput`](../../client/src/Game/Game.cpp#L327) |
| walking, jumping | [`Player::handleInput`](../../client/src/Engine/Player.cpp#L121), speeds in [`Player.hpp`](../../client/include/Engine/Player.hpp#L123) |
| breaking and placing blocks | [`Player::handleInput`](../../client/src/Engine/Player.cpp#L144) on the client, [`Server::handlePacket`](../../server/src/ServerPackets.cpp#L59) on the server |
| collision | [`updateEntity`](../../core/src/PhysicsEngine.cpp#L6) |
| what the crosshair would point at | [`raycast`](../../core/src/PhysicsEngine.cpp#L238) |
| free flight and outside views | [`FreeCamera`](../../client/src/Engine/FreeCamera.cpp#L3), [`Game::getActiveView`](../../client/src/Game/Game.cpp#L285) |
| all network messages | [`PacketType`](../../core/include/PacketType.hpp#L7) |
| the check of a move | [`Server::handlePacket`](../../server/src/ServerPackets.cpp#L16) |
| the shape of the land | [`TerrainGenerator`](../../server/src/TerrainGenerator.cpp#L5) |
| trees | [`TerrainGenerator::generate`](../../server/src/TerrainGenerator.cpp#L93) |
| blocks becoming triangles | [`generateMeshForChunkThreadSafe`](../../client/src/WorldGeneration/ChunkMesher.cpp#L3) |
| the draw call | [`WorldRenderer::draw`](../../client/src/WorldGeneration/WorldRenderer.cpp#L100) |
| colours and shadows in corners | [`fragmentWorld.glsl`](../../client/Shaders/fragmentWorld.glsl#L12) |

## You remember it differently?

The clean-up moved code out of the big files. The logic is the same.

| It used to be in | Now in |
|---|---|
| client `World.cpp`: mesh threads | `MeshWorkers.cpp` |
| client `World.cpp`: buffers and draw calls | `WorldRenderer.cpp` |
| client `World.cpp`: debug map of the columns | `WorldDebugWindow.cpp` |
| client `Chunk.cpp`: building the mesh | `ChunkMesher.cpp` |
| server `World.cpp`: noise, height, trees | `TerrainGenerator.cpp` |
| server `Server.cpp`: `handlePacket` | `ServerPackets.cpp` |
| block-to-column calculations, once per side | `core/include/ChunkMath.hpp` |
| key bits such as `0b10000` | names in `core/include/PlayerInput.hpp` |

Gone, because nothing used them: `src/` (the old single-player version), a second mesher `Chunk::generateMesh`, the
server's `Physics.hpp`, `Physics.cpp` and `Player.cpp`, `DBG.hpp`, and the copy of GLM inside the repository.
