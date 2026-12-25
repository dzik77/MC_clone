# 3. Terrain (`TerrainGenerator`)

[2. Server](2-server.md) · [Overview](README.md) · Next: [4. Client](4-client.md)

[`TerrainGenerator::generate`](../../server/src/TerrainGenerator.cpp#L58) gets a column position and returns its blocks. It uses only the seed and the
position, remembers nothing, and so gives the same land every time and may run on many threads at once.

## Step 1: noise

Noise is a random number between about -1 and 1 that changes smoothly from place to place. There are four maps, created in the
[`constructor`](../../server/src/TerrainGenerator.cpp#L5):

| Map | Size of its features | Meaning |
|---|---|---|
| `continentalness` | 1000 blocks | low: ocean, high: far inland |
| `erosionFractal` | 250 blocks, 5 layers of detail | high: worn flat |
| `peaksAndValleysFractal` | 500 blocks, 3 layers | low: valley, high: peak |
| `vegetation` | 1000 blocks | above 0.5 trees may grow |

## Step 2: noise becomes a height

A [`TerrainSpline`](../../server/include/TerrainSpline.hpp#L10) turns a noise value into a useful number: a curve through chosen points, with straight lines between them. Changing these points is the way
to change the landscape.

| Spline | Points (noise → result) |
|---|---|
| [`continentalnessSpline`](../../server/src/TerrainGenerator.cpp#L32) | -1 → 30, -0.5 → 62, 0.8 → 85, 1 → 90 (base height) |
| [`erosionSpline`](../../server/src/TerrainGenerator.cpp#L42) | -1 → 1.6, 0 → 0.5, 1 → 0 (a factor) |
| [`peaksAndValleysSpline`](../../server/src/TerrainGenerator.cpp#L51) | -1 → -12, 0 → 0, 0.6 → 40, 1 → 100 (blocks up or down) |

```
height = base height + factor * blocks up or down
```

Example: base 75, erosion noise 0 gives the factor 0.5, a peak noise of 0.6 gives 40. The height is 75 + 0.5 × 40 = **95**. With strong
erosion the factor goes to 0 and the same place becomes flat at 75.

The result is limited to 1 to 255. ([In the code](../../server/src/TerrainGenerator.cpp#L84))

## Step 3: height becomes blocks

[`getBlockFromHeight`](../../server/include/TerrainGenerator.hpp#L54), from bottom to top:

| Where | Block |
|---|---|
| up to 3 below the surface | stone |
| the next 2 | dirt |
| the surface | grass, or dirt when it is under water |
| above it, up to y = 62 | water |
| the rest | air |

There are no caves, ores or biomes in this version.

## Step 4: trees

A column is made without knowing its neighbours, but a tree may stand on the border. The trick: both columns work out the same tree
and each draws only its own part.

1. The world is divided into cells of 5 × 5 blocks (`treeMargin`), with at most one tree each.
2. [`hashCell`](../../server/include/TerrainGenerator.hpp#L45) mixes the cell and the seed into a number. It decides where in the cell the tree stands. No random generator, so every column gets the same answer.
3. The generator looks at all cells up to 8 blocks outside its column (`borderMargin`). For this, the noise is calculated for 32 × 32 blocks instead of 16 × 16.
4. The tree is drawn if `vegetation` is above 0.5 and the ground is above the water.
5. [`setBlockIfAir`](../../server/src/TerrainGenerator.cpp#L96) ignores everything outside the column.

A tree is a trunk of 5 logs, two wide layers of leaves, a small one, and a leaf on top.

> **Trees grow only far inland, probably not on purpose.** `vegetation` and `continentalness` are the same kind of noise, with the same size and
> the same seed, so they are the **same map**. I compared them over half a million points: the difference is 0. "Vegetation above 0.5" therefore always means
> "continentalness above 0.5", where the base height is about 80 or more. Coasts and lowlands never have forests. Another seed for one of them, such as `seed + 1`, would
> separate them.

A comment in the constructor says the ocean floor is at 20. The code says 30.
