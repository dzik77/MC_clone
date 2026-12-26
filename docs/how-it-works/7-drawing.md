# 7. Drawing

[6. Blocks to triangles](6-blocks-to-triangles.md) · [Overview](README.md) · Next: [8. Threads and known problems](8-threads-and-known-problems.md)

A view of 32 columns holds 3,209 columns, or 51,344 sections. One draw call per section would keep the processor busy with nothing else.
[`WorldRenderer`](../../client/include/WorldGeneration/WorldRenderer.hpp#L15) therefore puts everything into a few large buffers and draws with **two calls**: one for solid blocks, one for water.

## What is on the graphics card

Created in [`WorldRenderer::initialize`](../../client/src/WorldGeneration/WorldRenderer.cpp#L5):

| Buffer | Content | Size |
|---|---|---|
| vertex buffer | the corners of all sections, 4 bytes each | 560 MB |
| index buffer | which corners form triangles, 2 bytes each | 500 MB |
| `positionBuffer` | where each section is in the world | 2.4 MB |
| `indirectCommandBuffer` | the list of draw commands | 12 MB |
| texture array | all block textures, one layer each | small |

The two large ones are reserved in full at the start, no matter how much is used.

## Sharing the large buffers

[`VramAllocator`](../../client/include/Engine/VramAllocator.hpp#L42) hands out pieces of the vertex and index buffer, like `malloc` for the graphics card.

- [`allocate`](../../client/src/Engine/VramAllocator.cpp#L67) takes the smallest free piece that fits, plus room for 45 more blocks. When you place a block, the new mesh then usually fits into the same piece.
- [`free`](../../client/src/Engine/VramAllocator.cpp#L109) gives a piece back and joins it with free neighbours.

For this the free pieces are kept in two sorted sets: by size, to find one that fits, and by place, to find the neighbours.

[`uploadMesh`](../../client/src/WorldGeneration/WorldRenderer.cpp#L63) copies a finished mesh into its piece and takes a larger one only if needed.

## One call for everything

[`renderOpaque`](../../client/src/WorldGeneration/WorldRenderer.cpp#L127) writes one small [`command`](../../client/include/Engine/Engine.hpp#L5) per section:

| Field | Meaning |
|---|---|
| `count` | how many indices to draw |
| `firstIndex`, `baseVertex` | where the mesh starts in the large buffers |
| `baseInstance` | the number of the section in `positionBuffer` |

[`draw`](../../client/src/WorldGeneration/WorldRenderer.cpp#L104) copies the list to the graphics card and calls `glMultiDrawElementsIndirect` once. The card then works through the list by itself.

`baseInstance` is used for something it was not made for: it carries a number into the shader (`gl_BaseInstance`), with which the shader looks up the position of the section.

The command buffer has two halves, used in turns, so that the processor does not write into the list the card is still reading. Two halves alone are no guarantee, so [`waitForFence`](../../client/src/WorldGeneration/WorldRenderer.cpp#L118) waits, if necessary, until the card has finished the picture that used this half last.

## Solid blocks first, then water

Both passes go through the columns around you:

| | Order | Mixed with the background | Writes depth |
|---|---|---|---|
| [`renderOpaque`](../../client/src/WorldGeneration/WorldRenderer.cpp#L127) | near to far, so hidden pixels are skipped early | no | yes |
| [`renderTransparent`](../../client/src/WorldGeneration/WorldRenderer.cpp#L157) | far to near, so water behind water looks right | yes | no |

Everything in the circle is drawn, also what is behind you.

## Shaders

[`vertexWorld.glsl`](../../client/Shaders/vertexWorld.glsl#L26), once per corner: take the 32-bit number apart, add the position of the section, apply camera and perspective.

[`fragmentWorld.glsl`](../../client/Shaders/fragmentWorld.glsl#L10), once per pixel: read the texture and darken it by 20 % per step of corner shadow. There is no other light and no fog. The sky is the [clear colour](../../client/src/Game/Game.cpp#L195).

`vertexPlayer.glsl` and `fragmentPlayer.glsl` are for the player model, which is not drawn in this version.

## Textures

[`createTextureArray`](../../client/src/Engine/TextureManager.cpp#L4) loads the 16 × 16 images from `client/textures/` as layers of one texture. A layer number is all it takes to choose one, so nothing has to be switched while drawing.

To add a block: a number in `Block.hpp`, its texture in `getTextureID`, and the image at the matching place in `texturePaths`.

## Debug window

Remove the `#` before `target_compile_definitions(client_app PRIVATE DEBUG)` in `CMakeLists.txt`, and [`renderDebugWindow`](../../client/src/WorldGeneration/WorldDebugWindow.cpp#L7) shows a map of the columns: requested, waiting for a mesh, ready.
