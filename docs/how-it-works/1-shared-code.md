# 1. Shared code (`core/`)

[Overview](README.md) · Next: [2. Server](2-server.md)

Everything that client and server must agree on. If the two were built from different versions of this folder, they would
misread each other.

## Block, section, column

| Word | Size | Used for |
|---|---|---|
| Block | 1 × 1 × 1 | one byte, see [`Block`](../../core/include/Block.hpp#L8) |
| Section (class `Chunk` on the client) | 16 × 16 × 16 | one network packet, one mesh, one draw command |
| Column (class `ChunkColumn`) | 16 × 256 × 16, so 16 sections | created, sent and unloaded as a whole |

The numbers are in [`WorldConfig`](../../core/include/WorldConfig.hpp#L4). The world has no edge in x and z.
In y it goes from 0 to 255.

A column position is written `ivec2(x, z)`. So **`.y` of a column position is z**, not height. This is the easiest thing to
trip over in the whole code.

Blocks are stored as `blocks[x][y][z]`, with y through the whole column.

## Which blocks exist

Air 0, dirt 1, grass 2, stone 3, log 4, leaves 5, water 255. The number decides how a block behaves:

- [`isSolid`](../../core/include/Block.hpp#L18): 1 to 254. Stops players and rays, hides faces behind it.
- [`isTransparent`](../../core/include/Block.hpp#L21): 255 and up, so only water. You fall through it, there is no swimming.

Leaves count as solid, so you cannot see through them.

[`getTextureID`](../../core/include/Block.hpp#L26) gives the texture for a block and a side. The number is the
place in the list [`texturePaths`](../../client/include/Game/Game.hpp#L58), **counted from 1**; the shader subtracts the 1 again.

## Chunk maths

[`ChunkMath`](../../core/include/ChunkMath.hpp#L9) converts between block and column positions.

- [`floorDiv`](../../core/include/ChunkMath.hpp#L12) rounds down, also below zero. In C++ `-1 / 16` is 0, but block -1 belongs to column **-1**.
- [`columnOf`](../../core/include/ChunkMath.hpp#L16): which column is this block in?
- [`localPosition`](../../core/include/ChunkMath.hpp#L24): where in that column? x and z become 0 to 15.
- [`columnsInRadius`](../../core/include/ChunkMath.hpp#L33): all columns in a circle, nearest first. With the radius of 32 that is 3,209 columns. The server sends by this list, the client draws by it.

## Physics

`PhysicsEngine` runs **on both sides**. That is the reason why the client may move first and ask later: the server usually
calculates the same result. To work with both worlds, it only knows the small interface
[`IWorldAccessor`](../../core/include/IWorldAccesor.hpp#L7) with `getBlockAt` and `updateBlock`. Both `World` classes implement it.

An [`Entity`](../../core/include/PhysicsEngine.hpp#L15) has a position (at the feet), a velocity and a box. A player's box is 0.6 × 1.8 × 0.6 blocks
([`setBoundingBoxForPlayer`](../../core/include/PhysicsEngine.hpp#L22)).

**[`updateEntity`](../../core/src/PhysicsEngine.cpp#L6)** moves an entity, one axis after the other: y, then x, then z. For each axis:

1. Stretch the box by the wanted distance.
2. Look at every block the stretched box touches.
3. If a solid one is in the way, shorten the distance to end exactly at it, and set the speed on this axis to 0.
4. Move.

Because the axes are separate, you slide along a wall: x is blocked, z still works. Because the whole path is searched, a fast
move cannot jump through a wall.

**[`checkOnGround`](../../core/src/PhysicsEngine.cpp#L202)** looks 0.001 blocks below the feet. Only then may you jump.

**[`applyGravity`](../../core/src/PhysicsEngine.cpp#L302)** adds -32 blocks/s² while in the air, down to a falling speed of 78.4 at most.

**[`raycast`](../../core/src/PhysicsEngine.cpp#L238)** answers "which block do I look at?". It walks along the ray from block border to
block border, always across the nearest one, so it skips none. It returns the solid block it hit (`hitVoxel`, to break) and the free one before it
(`placementVoxel`, to build in). It is used for breaking, placing, and to keep the outside camera out of walls.

## Small helpers

| File | What |
|---|---|
| `PlayerInput.hpp` | one bit per key: forward, back, left, right, jump, down, place, break |
| `PacketType.hpp`, `ChunkCompression.hpp` | the network messages, see [5. Network](5-network.md) |
| `Direction.hpp` | the six sides of a block |
| `hash.hpp` | lets an `ivec2` be the key of a hash map |
| `CommandLine.hpp`, `ProcessStats.hpp` | options like `--port`, and memory numbers for the measurements (new, phase 0) |
| `ankerl/` | a fast hash map, somebody else's library |
