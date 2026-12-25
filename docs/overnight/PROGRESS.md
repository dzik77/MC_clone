# Overnight run: progress

Read this after PLAN.md. The first step without a tick is the next one to do.

## Wakeups (checked 05:20 on 2026-12-25)

All four exist: 02:15 and 04:45 have fired, 07:20 and 07:45 are on. At 00:43 only the first one was there; the others were added later.

## State at the end of the night

Everything in PLAN.md is done, plus five ideas of my own (9.1 to 9.5). Nothing is parked. No new feature was started after 07:45, because there
was no time left to test and review one. `overnight` is pushed. Merging it into `main` is left to the owner.

## Steps

- [x] 0.1 Save everything (`main` pushed, tag `before-overnight`, branch `overnight`)
- [x] 0.2 Check the wakeups
- [x] 0.3 Test mode in the client
- [x] 0.4 Bot client
- [x] 0.5 Unit tests
- [x] 0.6 Baseline
- [x] 1.1 Remove clutter
- [x] 1.2 Split the big files
- [x] 1.3 The guide
- [x] 1.4 Comments
- [x] 1.5 README
- [x] 2.1 Compact chunk storage
- [x] 2.2 One worker pool (also completes 3.1: B2, B5, B6, B7, B8)
- [x] 2.3 Smaller geometry (one shared index buffer instead of 6 vertices per face)
- [x] 2.4 Culling, fences, diagonal neighbours
- [x] 2.5 Fixed 60 Hz client tick
- [x] 2.6 Greedy meshing: decided against, see the recap of 2.4
- [x] 2.7 Before/after table, guide update
- [x] 3.1 Server pipeline (done with 2.2)
- [x] 3.2 Every packet is checked, protocol version
- [x] 3.3 Login with a name
- [x] 3.4 Entities at 20 Hz
- [x] 3.5 Visible players
- [x] 3.6 Names
- [x] 3.7 World saving
- [x] 3.8 Load test
- [x] 4.1 One table for blocks and items
- [x] 4.2 Own textures
- [x] 4.3 Title screen, settings, pause, local server
- [x] 4.4 HUD
- [x] 4.5 Inventory
- [x] 4.6 Tools, digging time, drops, recipes
- [x] 4.7 First creatures (phase 4 reviewed, tag `night-phase-4`)
- [x] 5.1 Height 512
- [x] 5.2 Biomes
- [x] 5.3 Mountains
- [x] 5.5 Caves
- [x] 5.6 Ores
- [x] 5.9 Plants
- [x] 5.10 Maps and slices (`world_map`)
- [x] 5.7 Light
- [x] 5.4 Water: animated, under water, swimming (rivers, lakes and oceans are done)
- [x] 5.8 Day, night, fog, weather
- [x] Review of phase 5, findings fixed (in the same commit as 6.1, so `night-phase-5` already contains 6.1)
- [x] 6.1 Distant terrain
- [x] 6.2 No gaps, reversed depth
- [x] 6.3 Benchmark: 0.70 ms at radius 96, baseline 0.89 ms at radius 32
- [x] 7.1 Dimensions, 7.2 offices, 7.3 ways in and out, 7.4 strangers, 7.5 pools, 7.6 street, 7.7 small things, 7.8 look
- [x] Benchmark of phase 7: 0.73 ms
- [x] Findings of the review of phase 6 fixed
- [x] Review of phase 7, all six findings fixed (see 8.2)
- [x] 8.1 Particles
- [x] 8.2 More creatures
- [x] 8.3 Ruins and villages
- [x] 8.4 Flowing water
- [x] 8.5 Chat
- [x] 8.6 A map in the corner
- [x] Review of phase 8, all five findings fixed (see 8.4), guide, tag

## After the plan: my own ideas

The owner asked for this before midnight: when the plan is finished, go on until 08:00 with things I choose.

- [x] 9.1 Farming: the villages have fields already, water can irrigate them, and food only came from animals and apples
- [x] 9.2 Beds: a night could only be waited out, and dying always sent you back to the start of the world
- [x] 9.3 Slow lines: the one thing that was parked. Somebody with a slow connection could not join at all
- [x] 9.4 Saplings: a felled tree never came back, and wood is the start of everything
- [x] 9.5 Doors: houses only had holes, so a night in bed was not safe from monsters
- [x] Review of 9.1 to 9.4, all six findings fixed (see "After the review" in the recaps).
- [x] Review of 9.5: an open door was invisible in a wall, and a closing door could freeze somebody. Fixed. The tag `night-phase-9` is from before these fixes.

## Parked

Nothing. Joining over 2 Mbit/s was here until 9.3.

## How to work on this

- Gate for every step: `tools/check.sh --asan` (100 s). Add `--compare <folder>` with an earlier copy of
  `test-output/smoke-nvidia` when the picture must not change.
- Speed: `tools/benchmark.py "<step>"` (50 s, run it alone). `--skip-integrated` except once per phase.
- Commit with `git add -A . ':!deps/FastNoise2'`: the edit in that submodule belongs to the owner.
- The smoke test is exactly repeatable since 2.5: any changed pixel comes from the code.
- ThreadSanitizer: build with `-DSANITIZE=thread` and use the integrated GPU. Do not use `called_from_lib` in a
  suppression file: it hides our own locks too and makes the sanitizer hang.

## Design for phase 2 (decided, not built yet)

- **2.1** `core/include/Section.hpp`: immutable section, palette plus 0, 4 or 8 bits per block, held through
  `std::shared_ptr<const Section>`. One shared section per block type for uniform ones. An edit builds a new
  section and swaps the pointer, so mesh jobs keep reading the old one (B9). Client and server columns both
  become an array of 16 such pointers.
- **2.2** `core/include/WorkerPool.hpp`: priority queue ordered by distance to the player, threads from
  `hardware_concurrency`. Jobs hold section pointers instead of columns. A column is meshed once, when its
  8 neighbours are there.
- **2.3** One 8-byte record per face in a storage buffer, `glMultiDrawArraysIndirect` with 6 vertices per face,
  the shader picks the corner from `gl_VertexID`. Buffer grows by copying into one twice as large.
- **2.4** Frustum test per column, then per section. Three frames in flight, each with its own fence.

## Notes

- GitHub says the repository moved to `dzik77/MC_clone`. The old address still works, so the remote was left alone.
- There is an old `git stash` entry from the owner (`28f05b4`). It was not touched.
- An older `server_app` of the owner (started 23:09 on 2026-12-24 from a terminal, port 1234) is still running. It was
  left alone. It speaks the old network format, so the morning page has to mention it.
