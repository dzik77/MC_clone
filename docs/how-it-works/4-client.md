# 4. Client (`client/`)

[3. Terrain](3-terrain.md) · [Overview](README.md) · Next: [5. Network](5-network.md)

| Class | Job |
|---|---|
| [`Game`](../../client/include/Game/Game.hpp#L32) | window, keys, the main loop. Owns everything below |
| [`Player`](../../client/include/Engine/Player.hpp#L17) | your movement, breaking and placing, your camera |
| [`Camera`](../../client/include/Engine/Camera.hpp#L6), [`FreeCamera`](../../client/include/Engine/FreeCamera.hpp#L7) | view through the eyes, and free flight |
| [`Networking`](../../client/include/Engine/Networking.hpp#L30) | the connection, see [5. Network](5-network.md) |
| [`World`](../../client/include/WorldGeneration/World.hpp#L23) | blocks around you, see [6. Blocks to triangles](6-blocks-to-triangles.md) |
| [`Shader`](../../client/include/Engine/Shaders.hpp#L10), [`TextureArray`](../../client/include/Engine/TextureManager.hpp#L12) | load shaders and textures, see [7. Drawing](7-drawing.md) |
| [`TestRunner`](../../client/include/Game/TestRunner.hpp#L20) | plays scripted tests in a hidden window (new, phase 0). Not used in normal play |

The [constructor of Game](../../client/src/Game/Game.cpp#L3) opens the window and prepares OpenGL, network, shaders, textures and world.
[`Game::run`](../../client/src/Game/Game.cpp#L148) then tries to connect, again and again until the server answers, and starts the mesh threads.

## One picture

Every round of the loop does this, in this order:

1. [Measure the time](../../client/src/Game/Game.cpp#L172) since the last picture, at most 0.1 s.
2. [`processInput`](../../client/src/Game/Game.cpp#L187): keys set your speed, mouse buttons change blocks.
3. World: [`freeUnloadedColumns`](../../client/src/Game/Game.cpp#L202), `generateMesh`, `uploadChunksToGPU`.
4. Draw: [`renderOpaque`](../../client/src/Game/Game.cpp#L205), then [`renderTransparent`](../../client/src/Game/Game.cpp#L223) (water).
5. [`updatePhysics`](../../client/src/Game/Game.cpp#L226): gravity and collision, now you really move.
6. [Send](../../client/src/Game/Game.cpp#L229) your position and a changed block, if there is one.
7. [`pollEvents`](../../client/src/Game/Game.cpp#L239): read what the server sent.
8. [`loadTerrain`](../../client/src/Game/Game.cpp#L241): copy received blocks into the world.
9. [Show the picture](../../client/src/Game/Game.cpp#L262).

Two consequences: the picture shows where you were **before** this round's physics, and everything, physics and packets too, runs as often as pictures are
drawn. At 500 pictures per second the client sends 500 moves per second.

## Keys and mouse

[`processInput`](../../client/src/Game/Game.cpp#L327) puts the held keys into one byte, one bit per key (`PlayerInput`), and gives it to
[`applyMovementInput`](../../client/src/Game/Game.cpp#L317): to the player, or to the free camera. The byte is also what gets saved and replayed after a correction.

| Key | Effect | Note |
|---|---|---|
| `W` `A` `S` `D`, `Space` | walk, jump | |
| left, right mouse button | break, place stone | works in **every picture** while held, there is no pause between blocks |
| `F1` | release the mouse | a left click catches it again |
| `F2` | free camera | switches in every picture while held, so tap it |
| `P` | physics | same. Without physics you do not fly, you freeze |
| `F5` | view | the only key that counts once per press (`wasF5Pressed`) |
| `Esc` | quit | |

The mouse arrives separately in [`mouse_callback`](../../client/src/Game/Game.cpp#L392), which turns the player or the free camera.

## Movement

[`Player::handleInput`](../../client/src/Engine/Player.cpp#L121) only sets the velocity: 4.317 blocks/s in the direction of the keys, and 8.4 upwards for a jump if you stand on
the ground (that is about 1.1 blocks high). Looking up or down does not change your walking speed.

[`Player::updatePhysics`](../../client/src/Engine/Player.cpp#L199) then does the moving with the shared physics: `applyGravity`, `updateEntity`, `checkOnGround`. Afterwards it moves
the camera and writes the result into `currentState`, which is what gets sent.

## Breaking and placing

Also in [`handleInput`](../../client/src/Engine/Player.cpp#L144). A ray of 5 blocks from the eyes finds the block:

- **Break**: the hit block becomes air.
- **Place**: the free block in front becomes stone, always stone, unless your own body is there.

The client's world changes **at once**. The change is remembered in `blockUpdate` and sent later in the same picture. Only one fits in there: with both buttons held, the second replaces the first, and the server never hears of it.

## Views

[`Game::getActiveView`](../../client/src/Game/Game.cpp#L285) gives the matrix for the current view:

- **First person**: the player's `Camera`, 1.62 blocks above the feet.
- **Outside, behind or in front** (`F5`): 4 blocks away. A ray checks for walls and moves the camera closer.
- **Free camera** (`F2`): 200 blocks/s, no collision. The player is [carried along](../../client/src/Game/Game.cpp#L322) each picture, so the server keeps sending the land around you.
  The server still checks these moves against walls, so when you fly through a mountain its version of you stays behind.

## The player model is not visible

[`buildHumanoid`](../../client/src/Engine/Player.cpp#L95) builds a body from six boxes and it is uploaded to the graphics card, but the [drawing code](../../client/src/Game/Game.cpp#L207) is commented out. So in the
outside views you see no body. Other players are not visible either: the server never tells the client about them.
