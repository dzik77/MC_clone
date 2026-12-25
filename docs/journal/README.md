# The overnight run

Work on the branch `overnight`, started on 25 December 2026. `main` holds the state from before.

## Where to start

- **Play**: `./play.sh`, then Singleplayer. Your name can be typed into the title screen.
- **Understand the code**: open [the guide](../guide/index.html) in a browser
- **What each step did**: the list below, one page per step
- **Go back**: `git switch main`, or to the end of a phase with `git switch --detach night-phase-9` (that tag is from just before the last fixes to the doors, which are on `overnight`). Worlds of a later version do not open in an older one

![The village by the coast, with the map](images/phase8-map.jpg)

![A door, closed and open in a wall](images/phase9-doors.jpg)

## What works now

- **The world**: 13 biomes up to 512 blocks high, rivers, caves with ores, villages, ruins with cellars, day and night, rain and snow. Real
  blocks for 512 blocks around you, and coarse land up to 1536.
- **The game**: title screen, single player, multiplayer, settings. Survival and creative mode, inventory, tools, crafting, food.
  Water flows and fits into buckets. Wheat, bread, saplings, doors, and beds to sleep through the night. Grazers, cluckers, bristlers and fish by day,
  ghouls and skitters by night, and settlers in the villages.
- **Together**: up to 32 players with names, chat and a map. The server checks everything, and saves the world every ten seconds.
- **The quiet places**: somewhere in a forest there is a door that belongs to no house. How much happens there is the setting
  "Creepy events".
- **Tests**: `tools/check.sh` builds everything, runs 17 unit test programs and plays 35 short games in a hidden window. About three minutes.

### Try these first

- `./play.sh`, a new world with the seed `67`. The village is at x 345, z 64: type `/help` in the chat (`T`), and follow the map (`M`).
- Three iron ingots make a bucket. Pour it out on top of a hill, and watch the water find its way down.
- Seeds from tall grass, wheat, and then a bed from planks and wheat. Put a door in front of it and stay for the night.
- `/time midnight`, with a sword in your hand.
- The door in the forest: x 328, z 152.

## Faster, and much more to see

| | Before | Now |
|---|---|---|
| One picture, RTX 5060 | 0.89 ms | 0.74 ms, with land three times as far, light, shadows in corners, weather |
| One picture, integrated graphics | 6.9 ms | 5.4 to 6.3 ms |
| Until the world is there | 2.5 s | 1.2 s |
| Memory of the game | 718 MB | 359 MB |
| Memory on the graphics card | 1025 MB | 150 MB |
| Server with 16 players, one tick | 2.08 ms | 0.17 ms |
| Memory of that server | 3336 MB | 159 MB |
| Joining over 2 Mbit/s | not measured, broke off until 9.3 | works, whole world after 102 s |

Every step was measured, see [benchmarks.md](benchmarks.md).

## Before you play

- A `server_app` that you started on 24 December at 23:09 was still running on port 1234. I left it alone. It speaks the old
  network format, so stop it before you start a server by hand. Singleplayer takes a free port by itself.
- Client and server have to come from the same build.
- The old texture files directly in `client/textures/` are not used any more. They look like Minecraft's, and this repository
  is public: you may want to delete them (they also stay in the git history).

## Steps

| Phase | Steps |
|---|---|
| 0 Tests | [0.3 Test mode](0.3-test-mode.md) · [0.4 Bots](0.4-bots.md) · [0.5 Unit tests](0.5-unit-tests.md) · [0.6 Baseline](0.6-baseline.md) |
| 1 Clean-up | [1.1 Clutter](1.1-remove-clutter.md) · [1.2 Big files split](1.2-split-the-big-files.md) · [1.3 Guide](1.3-guide.md) · [1.4 and 1.5 Comments and README](1.4-1.5-comments-and-readme.md) |
| 2 Speed and memory | [2.1 Compact storage](2.1-compact-storage.md) · [2.2 Worker pool](2.2-worker-pool.md) · [2.3 Eight bytes per face](2.3-eight-bytes-per-face.md) · [2.4 Culling](2.4-culling.md) · [2.5 Fixed tick](2.5-fixed-tick.md) · [2.7 Summary](2.7-phase-2-summary.md) |
| 3 Multiplayer | [3.2 and 3.3 Checked packets, login](3.2-3.3-checked-packets-and-login.md) · [3.4 to 3.6 Other players](3.4-3.6-other-players.md) · [3.7 and 3.8 Saving, load test](3.7-3.8-saving-and-load-test.md) |
| 4 The game | [4.1 and 4.2 Blocks and textures](4.1-4.2-block-table-and-textures.md) · [4.3 to 4.7 Menus, inventory, creatures](4.3-4.7-menus-inventory-mobs.md) |
| 5 A new world | [5.1 to 5.6 Land, biomes, caves](5.1-5.6-new-world.md) · [5.4 to 5.8 Light, water, sky, weather](5.4-5.8-light-water-weather.md) |
| 6 Distance | [6.1 and 6.2 Land up to the horizon](6.1-6.2-land-to-the-horizon.md) |
| 7 The quiet places | [Offices, pools, street, strangers](7-the-quiet-places.md) |
| 8 Extras | [8.1 Particles](8.1-particles.md) · [8.2 More creatures](8.2-more-creatures.md) · [8.3 Ruins and villages](8.3-ruins-and-villages.md) · [8.4 Flowing water](8.4-flowing-water.md) · [8.5 Chat](8.5-chat.md) · [8.6 A map](8.6-map.md) |
| 9 My own ideas | [9.1 Farming](9.1-farming.md) · [9.2 Beds](9.2-beds.md) · [9.3 Slow lines](9.3-slow-lines.md) · [9.4 Saplings](9.4-saplings.md) · [9.5 Doors](9.5-doors.md) |

All measurements: [benchmarks.md](benchmarks.md)

## What I would do next

- **Sound.** There is none at all, and it would change more than any new block: steps, water, rain, the hum of the lamps in the offices. It
  needs one more library (miniaudio is a single file) and your decision, because the plan allowed no new ones.
- Merge `overnight` into `main` when you are happy with it. I left that to you.
- Then: a furnace, a boat, doors in the villages.

## Parked

Nothing at the moment. The slow line that was parked here works since [9.3](9.3-slow-lines.md).

## Good to know

- At 03:22 I ran a build in your folder `build/` by mistake (mine is `build-release/`). It set the folder up again and rebuilt a few
  object files. No program in it was replaced, and your next build there would have done the same.

- GitHub says the repository moved to `dzik77/MC_clone`. The old address still works, so I did not change it.
