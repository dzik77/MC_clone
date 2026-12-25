# 6. Blocks to triangles

[5. Network](5-network.md) · [Overview](README.md) · Next: [7. Drawing](7-drawing.md)

The way of a column on the client, from the network to the graphics card. Folder: `client/src/WorldGeneration/`.

| Class | Job | Thread |
|---|---|---|
| [`World`](../../client/include/WorldGeneration/World.hpp#L20) | holds the columns and decides what needs a new mesh | main |
| [`ChunkColumn`](../../client/include/WorldGeneration/Chunk.hpp#L77) | the blocks of a column and its 16 sections | |
| [`Chunk`](../../client/include/WorldGeneration/Chunk.hpp#L20) | one section: its new mesh, and where the old one lies on the graphics card | |
| [`MeshWorkers`](../../client/include/WorldGeneration/MeshWorkers.hpp#L26) | 4 threads, the queue of jobs, the queue of finished sections | |
| [`generateMeshForChunkThreadSafe`](../../client/src/WorldGeneration/ChunkMesher.cpp#L3) | blocks in, triangles out | mesh threads |
| [`WorldRenderer`](../../client/include/WorldGeneration/WorldRenderer.hpp#L15) | copies to the graphics card and draws, see [7. Drawing](7-drawing.md) | main |

## Step by step

1. **Make room.** When you enter another column, [`loadChunks`](../../client/src/WorldGeneration/World.cpp#L69) creates an empty `ChunkColumn` for each position in view. The client asks for nothing: the server knows by itself what to send.
2. **Receive.** The network code unpacks sections into the queue `receivedChunks`. [`loadTerrain`](../../client/src/WorldGeneration/World.cpp#L92) copies them into their columns. When all 16 sections of a column are there, it is ready to be meshed.
3. **Hand out jobs.** [`generateMesh`](../../client/src/WorldGeneration/World.cpp#L164) creates 16 jobs per column, one per section. The four neighbours are meshed again in the next picture: without this column they had drawn a wall towards it.
4. **Build.** A [mesh thread](../../client/src/WorldGeneration/MeshWorkers.cpp#L50) takes up to 10 jobs and stores the triangles in the section.
5. **Copy to the graphics card.** [`uploadChunksToGPU`](../../client/src/WorldGeneration/World.cpp#L183) takes at most 100 finished sections per picture. Only the main thread may use OpenGL, so the mesh threads cannot do this.
6. **Leave.** On `UnloadChunkColumn` the column is put on a list. [`processPendingUnloads`](../../client/src/WorldGeneration/World.cpp#L123) removes it once no mesh job uses it any more (`use_count()` of the shared pointer).

## Building the mesh

The mesher goes through the 4,096 blocks of a section and looks at the six neighbours of each. [`shouldAddFace`](../../client/src/WorldGeneration/ChunkMesher.cpp#L73) decides:

| Block | Neighbour | Draw this side? |
|---|---|---|
| solid | air or water | yes |
| solid | solid | no, nobody can see it |
| water | air | yes |
| water | water or solid | no |

Each visible side becomes 4 corners and 2 triangles. Solid blocks and water go into separate lists, because water is drawn later. A neighbour column that is not loaded counts as air.

**Shadows in corners** (ambient occlusion): for each corner of a side, [`vertexAO`](../../client/src/WorldGeneration/ChunkMesher.cpp#L64) counts the solid blocks touching it, 0 to 3. The more, the darker. The two triangles are split along the diagonal that makes the shadow look even.

**One corner is one number.** [`create_vertex`](../../client/include/WorldGeneration/Chunk.hpp#L57) packs everything into 32 bits, so that the mesh of the whole view fits into memory:

| Bits | 0–4 | 5–9 | 10–14 | 15–22 | 23–25 | 26–27 | 28–29 |
|---|---|---|---|---|---|---|---|
| | x | y | z | texture | side | corner of the texture | shadow |

x, y and z go from 0 to 16 inside the section. Where the section is in the world is stored elsewhere, see [7. Drawing](7-drawing.md). The vertex shader takes the number apart again. If you change the layout, change both.

## When a block changes

[`World::updateBlock`](../../client/src/WorldGeneration/World.cpp#L31) changes the block and calls [`regenerateMeshForChunk`](../../client/src/WorldGeneration/World.cpp#L156) for its section. If the block is at the edge of the section, the neighbour gets a new mesh too, because one of its sides may
have become visible. These jobs jump to the front of both queues (`priority`), so you see the change at once even while land is loading.

**Old against new.** Two threads could work on the same section, and the older job could finish last. Each job therefore has a growing number. A worker [skips a job](../../client/src/WorldGeneration/MeshWorkers.cpp#L70) when the section already has a newer mesh.
