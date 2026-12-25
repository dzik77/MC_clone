# Overnight run: plan

This file is the full brief for a long, unattended coding session on this repo.
It was written on 2026-12-25 after reading nearly all of the game's own code, building it, and testing
that hidden-window rendering works on this machine.

Claude: read this file, then `docs/overnight/PROGRESS.md` if it exists, then carry on from the
first unfinished step. The owner is asleep. Do not wait for answers: take the default written
here, note it in PROGRESS.md, and keep going.

---

## 1. Rules of the run

**Time and usage: use the limits to the max, final stop at 08:25**

- Work without holding back until the 5-hour limit cuts the session off or it is 08:25. Do not slow
  down or wind down early. Work is committed after every step, so a cut-off loses one step at most.
- The 5-hour limit resets at 02:10, and again about five hours after the next session starts.
  These wakeups have to exist before a limit is full, because none can be created after that.
  Step 0.2 checks which ones do:

| Wakeup | Purpose |
|---|---|
| 02:15 | Continue after the first reset |
| 04:45 | Safety net, in case the session stopped for another reason |
| 07:20 | Continue after the second reset |
| 07:45 | Safety net, in case the reset came later than expected |

- If a session is still working when a wakeup fires, the new one stops by itself (see "One runner").
- After 02:10, read the next reset time with `get_usage`. If it is not close to 07:15, move the 07:20
  wakeup to five minutes after the reset and the 07:45 one to thirty minutes after it.
- Plan limits only, never paid usage credits. They were off when this was written. Check `get_usage`
  at every phase boundary; if credits are on, stop at 95% of the 5-hour limit. If the weekly limit
  runs out, stop.
- At 08:00 stop building and do the last step of the night. At 08:25 stop completely and schedule
  nothing more.
- Work in the session itself. Subagents drain the same limit, so use them only for reading web pages
  and for one independent review per phase.
- *Added by the owner before midnight:* substantial steps may also use subagents ("ultracode"). Agents that edit at the same time never touch
  the same files, and the one runner checks, tests and commits their work. Benchmarks still run alone.

**One runner.** Two sessions must never edit at the same time.

- On start, look at the other sessions in this folder. If one of the night's sessions is working and
  was active in the last 45 minutes, stop. If it has been silent for longer, stop that session and
  take over. Leave every other session alone.
- Then write your session id into `.git/overnight-runner`. Before each step, check that it still
  holds your id. If it does not, another session took over: stop.

**Internet: use it.** Look up how modern voxel engines solve a problem before designing your own
answer, and look for creative ideas. Start with the reading list in section 6. Take ideas and
algorithms, not other people's code, textures or text. Name the sources in the recap. Never put
the owner's name, email or project details into a search.

**Hardware: use all of it.** Ubuntu desktop, Ryzen 9 9900X (24 threads), 29 GB RAM, RTX 5060 (8 GB).

- Build with all 24 threads. Run unit tests, sanitizer builds and bots in parallel.
- Run the client on the RTX 5060 for tests and benchmarks, with the two variables from section 2.
  Check the integrated GPU once per phase, so the game still works there.
- Run benchmarks alone, with nothing else busy, or the numbers mean nothing.
- The game itself should also use the machine: worker threads scale with the CPU, and `play.sh`
  (step 0.3) starts server and client on the RTX 5060.
- Keep about 4 GB of RAM free, and stop every server, client and bot you started after each test.
- No `sudo` and no system packages: a password prompt would stall the night.

**Git: how the owner gets back to a good state**

- Everything as it is now goes to `main`, tagged `before-overnight`, and is pushed (step 0.1).
- All night work happens on the branch `overnight`. `main` is not touched again.
- One commit per step, pushed straight away. One tag per finished phase: `night-phase-1`, ...
- Never force-push, rewrite history, or commit a state that does not build and pass its tests.

**Every step ends with the same gate.** No step starts while the previous one is red.

1. Release build passes with no new warnings.
2. `ctest` passes.
3. The smoke test passes: server + hidden client + bot, no crash, no OpenGL errors. Every new feature
   gets its own scenario, and all older scenarios still pass.
4. The screenshots were opened and looked at, not just generated.
5. The benchmark is not more than 10% worse than the last step, or the recap says why it is worth it.
6. Recap written, PROGRESS.md updated, committed, pushed.

If a step still fails after three honest attempts, go back to the last good commit, list it under
"Parked" in PROGRESS.md with what was tried, and move on. Report parked steps plainly.

**The recap** is one short Markdown file per step in `docs/journal/`, for example
`2.3-worker-pool.md`. The owner should be able to read it in two minutes:

> **What changed** · **Why** · **How it works** (design and data flow, not line by line) ·
> **Where to look** (files) · **How it was tested** (numbers before and after, screenshot) ·
> **How to undo it**

**Code style**: keep the existing naming style. Comments say why something is done and how it
connects to the rest, not what each line does. Do not add libraries beyond the ones already used
(GLFW, GLAD, GLM, ENet, FastNoise2, Dear ImGui, stb, unordered_dense).

---

## 2. What the code looks like today

An authoritative server generates terrain and streams 16×256×16 columns over ENet. The client
meshes them on 4 threads and draws them with `glMultiDrawElementsIndirect`. The base is good. It is
about 5,200 lines of the owner's own code, in `core/`, `server/` and `client/`.

**Checked tonight**

- The current code builds. A clean clone also builds *without* the local edit in `deps/FastNoise2`.
- A hidden window can render and read back pixels at OpenGL 4.6 on both GPUs, so the game can be
  tested with screenshots without opening windows on the desktop.
- **By default OpenGL here picks the integrated AMD graphics, not the RTX 5060.** To use the RTX:
  `__NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia ./client_app`
- At render distance 32 a player loads 3,209 columns. That is 200 MiB of raw blocks on the client,
  and the same again on the server.
- The client reserves 1,060 MB of GPU memory at startup (`World.cpp:17`). The integrated GPU has
  512 MB of its own.

**Bugs found by reading.** Confirm each one before fixing it, and add a test where possible.

| # | Problem | Where |
|---|---|---|
| B1 | Block edits are lost when everyone walks away: the column is deleted and later regenerated | `server/src/World.cpp:263` |
| B2 | Two players requesting the same column generate it twice, and the second copy overwrites edits made in between | `server/src/World.cpp:103`, `server/include/World.hpp:48` |
| B3 | Typing `exit` on the server does nothing: the console thread is never started. If the loop did end, `detach()` on it would throw | `server/src/Server.cpp:237` |
| B4 | Packet lengths, block positions, block types and reach are not checked, so a bad packet reads out of bounds | `server/src/Server.cpp:278`, `:324`, `:345` |
| B5 | A leftover `\|\| 1` makes the server rescan all 3,209 columns for every player on every tick | `server/src/Server.cpp:133` |
| B6 | Each block edit leaks a packet when only one player is online | `server/src/Server.cpp:331`, `:352` |
| B7 | Chunk compression runs on the main server thread while holding the lock that the generator threads need | `server/src/Server.cpp:176` |
| B8 | A tick is a whole 16 ms, so the server runs at 62.5 ticks per second, not 60 | `server/include/Server.hpp:34` |
| B9 | Data race: the main thread writes blocks while mesh threads read them | `client/src/WorldGeneration/World.cpp:163`, `:264` |
| B10 | Mesh threads are under-used: new terrain wakes at most one per frame, and newly arrived columns wake none | `client/src/WorldGeneration/World.cpp:378` |
| B11 | A new column also remeshes up to 4 neighbours, so up to 80 sections are meshed instead of 16 | `client/src/WorldGeneration/World.cpp:283` |
| B12 | Nothing is culled: every loaded section is submitted every frame, including behind the camera | `client/src/WorldGeneration/World.cpp`, `renderOpaque` |
| B13 | Draw commands are written into GPU-visible memory with no fence, so a frame still being drawn can be overwritten | `client/src/WorldGeneration/World.cpp:607`, `:657` |
| B14 | GPU memory at offset 0 is never freed | `client/src/WorldGeneration/World.cpp:530`, `:544` |
| B15 | One move packet is sent per rendered frame, and physics runs at frame rate | `client/src/Game/Game.cpp:216` |
| B16 | `P` and `F2` flip on every frame while held | `client/src/Game/Game.cpp:343`, `:345` |
| B17 | After a server correction, mouse movement is applied twice during replay | `client/src/Engine/Networking.cpp:172` |
| B18 | Ambient occlusion ignores diagonal neighbour columns, so seams show at column corners | `client/src/WorldGeneration/Chunk.cpp:422` |

**Clutter**: the mesher exists twice (`Chunk.cpp:69` and `:364`), `src/` is an old version that is
not built, about 400 GLM files are committed although CMake downloads GLM, and build output sits in
the repo root and inside the submodule.

---

## 3. The work, in order

Phases 0 to 3 matter most, because everything later stands on them. If usage runs short, drop work
from the end, never the testing or the recaps. One exception: the owner is a big fan of phase 7. If
it has not started by the 07:20 wakeup, finish the current step and go to 7.1, even if phase 6 is
not done.

This order differs from the original request in two ways. Memory and server work come earlier,
because taller worlds, mobs and LOD would otherwise be built on storage and networking that then
get replaced. Other players and mobs share one entity system, so players come first and mobs reuse it.

### Phase 0: safety net and test tools

- **0.1 Save everything.** Add `build-*/` to `.gitignore`. Commit the three modified files and
  `docs/overnight/` to `main`, tag `before-overnight`, push both, create `overnight`.
  Leave the submodule edit and the `block/` folder out of the commit.
- **0.2 Check the wakeups.** List the scheduled tasks and write in PROGRESS.md which of the four
  exist and are on. If any are missing, say so there and in the morning summary, and carry on.
- **0.3 Test mode in the client.** `client_app --test <scenario> --out <dir>`: hidden window, fixed
  seed, scripted camera and input, screenshots to PNG, metrics to JSON, non-zero exit on any
  OpenGL error. Normal play is unchanged. Never open a visible window or grab the mouse overnight.
  Also add `play.sh`, which starts the server and the client on the RTX 5060, for the owner.
- **0.4 Bot client.** `bot_app --count N`: headless ENet players that walk, place and break blocks.
- **0.5 Unit tests with CTest**: chunk codec round trip, GPU allocator, physics, and terrain that is
  the same for the same seed and matches across column borders.
- **0.6 Baseline.** On both GPUs record average and 1%-low frame time, time until the view is
  loaded, RAM, GPU memory, server tick time (median and p99), and bytes per column. Save to
  `docs/journal/benchmarks.md`. Every later step adds a row.

### Phase 1: clean up and document

- **1.1 Remove clutter**: `src/`, the committed GLM copy, the unused mesher, dead commented-out
  code, unused headers. Clean the build output out of the repo root and the submodule after listing
  it. Pin ENet (`5a9c537`) and ImGui (`33d9ed0`) to the versions that build today.
- **1.2 Split the big files** by job: networking, streaming, meshing and rendering are all inside
  `World` today. Behaviour must stay identical; compare screenshots before and after.
- **1.3 The guide**: `docs/guide/index.html`, one self-contained page that opens offline.
  - A clickable map of the code: click a part to see what it does, its files, and what it talks to.
  - "Follow a block": step by step from noise, to column, to network, to mesh, to pixel.
  - "Follow a key press": from the keyboard to the server and back, including prediction.
  - Which thread does what, and what each lock protects.
  - The story so far: a timeline of the 44 commits from May to October 2026, saying what was built
    at each stage and what problem it solved.
  - A glossary (AO, SSBO, indirect drawing, reconciliation, ...) and where to change common things.
- **1.4 Comments** in the code that stays, aimed at someone returning after two months.
- **1.5 README**: keep it in Polish, correct it, link the guide and the journal.

The guide is updated at the end of every phase.

### Phase 2: engine speed and memory

- **2.1 Compact chunk storage in `core/`**, shared by client and server. Each 16³ section stores a
  small palette plus 0, 4 or 8 bits per block; a section of one block type stores just that block.
  Sections are immutable once shared: an edit makes a new copy. That also fixes B9 without locks.
- **2.2 One worker pool** used by both sides, sized to the CPU, nearest work first, able to drop work
  for columns already left behind. Mesh a column once, when its neighbours are present (B10, B11).
- **2.3 Smaller geometry.** A face costs 28 bytes today (4 vertices + 6 indices). Move to one 8-byte
  record per face, expanded in the vertex shader. No index buffer. Reserve light bits now so the
  format changes only once. GPU memory grows on demand instead of 1,060 MB up front (B14).
- **2.4 Culling**: skip columns, then sections, outside the camera view (B12). Fences around the
  shared buffers (B13). Diagonal neighbours for AO (B18).
- **2.5 Fixed 60 Hz client tick** with smooth interpolation, and vsync / frame cap options
  (B15, B16, B17).
- **2.6 Optional, only if measured to help**: merge neighbouring equal faces (greedy meshing).
- **2.7** Before/after table in the recap and the guide.

### Phase 3: server and multiplayer

- **3.1 Server pipeline**: compress on worker threads, one packet per column, rescan only when a
  player changes column, no duplicate generation, exact tick timing, working console
  (B2, B3, B5, B6, B7, B8).
- **3.2 Check every incoming packet** (B4) and add a protocol version.
- **3.3 Login with a name**, plus `--host`, `--port` and `--name` options.
- **3.4 Entity system**: the server sends nearby entities 20 times per second; clients interpolate.
  Reserve a dimension number in the messages.
- **3.5 Other players visible**: textured body with walking arms and legs, head follows the view.
  Reuse the humanoid mesh already in `Player.cpp`. Also used for the F5 views.
- **3.6 Names above players**, fading with distance and hidden behind walls.
- **3.7 Save the world to disk**: seed, edited sections, player position and inventory (B1).
- **3.8 Load test** with 16 bots. Median tick under 4 ms, p99 under 16 ms.

### Phase 4: the game

- **4.1 One table for blocks and items**: solid, see-through, liquid, light, hardness, best tool,
  textures. Replaces the "255 means transparent" rule and the texture `switch`.
- **4.2 Textures** made by a script in `tools/`: original 16×16 pixel art, committed.
- **4.3 Title screen, connect, settings, pause**, built with Dear ImGui (already a dependency).
  "Singleplayer" starts a local server by itself.
- **4.4 HUD**: crosshair, hotbar, health, block outline, F3 debug overlay.
- **4.5 Inventory**: 36 slots, checked by the server, creative and survival modes.
- **4.6 Tools and more blocks**: pickaxe, axe, shovel, sword; breaking takes time; blocks drop
  items; a small set of recipes. Around 25 new blocks.
- **4.7 First mobs**: one peaceful, one hostile, simulated on the server using 3.4.

### Phase 5: the world

- **5.1 Height 512**, sea level 128. Height stays one constant, so 1024 can be tried later.
- **5.2 Biomes** from temperature, humidity and distance from the sea, blended at borders: plains,
  forest, birch forest, dark forest, taiga, snow, desert, savanna, swamp, beach, ocean, mountains.
  Each has its own surface blocks, plants, grass tint and fog.
- **5.3 Extreme mountains** with overhangs and cliffs up to about 480, using 3D noise.
- **5.4 Water**: rivers that reach the sea, lakes, deep oceans with sand and gravel floors, and
  underground lakes. Animated surface (`water_still.png` already holds 256 frames, only one is
  used), a tint per biome, underwater fog, and swimming, because players sink through water today.
- **5.5 Caves**: large caverns, long tunnels and thin cracks, with lava deep down.
- **5.6 Ores**: coal, copper, iron, gold, redstone, lapis, diamond, emerald. Each has its own depth
  range and vein size; emerald only in mountains. A test counts ores per depth over many columns.
- **5.7 Light**: sunlight and torches, so caves are dark. Then skip sections hidden behind rock.
- **5.8 Day and night, fog, and rain or snow by biome**, synchronised by the server.
- **5.9 Plants**: trees per biome, grass, flowers, cactus.
- **5.10 Check the world from above and from the side**: save a top-down biome map and a vertical slice
  through caves, ores and water for several seeds. Look for seams, floating water and missing biomes.

### Phase 6: seeing far

- **6.1 Distant terrain (LOD)**: beyond the normal radius the server sends only surface height and
  top block at 1/2, 1/4 and 1/8 detail. Target a visible radius of 96 columns, up from 32.
- **6.2 No gaps or popping** between levels; fog hides the edge. Raise the 1000-block far plane and
  use a reversed depth buffer.
- **6.3 Benchmark**: at radius 96, no slower on the RTX 5060 than tonight's baseline at radius 32.

### Phase 7: the quiet places (liminal dimension)

The mood is unease, not gore: places that should have people in them and do not. Empty, too regular,
slightly wrong. Dread comes from space, light and distance. Use original names, layouts and
creatures, inspired by backrooms and poolrooms rather than copied from them.

- **7.1 Dimensions**: the generator, sky, fog, light and rules are chosen per dimension. Entering and
  leaving works in multiplayer, and each dimension is saved separately.
- **7.2 Level one, the offices**: an endless maze of yellowed rooms with stained carpet, ceiling
  tiles and humming light panels, some dead or slowly flickering. No sky, short fog. Same seed, same
  maze, and every area can be reached. Now and then something is off: a huge empty hall, a corridor
  that narrows, a door in the middle of a room, a staircase into the ceiling.
- **7.3 Ways in and out**: rarely, a wall deep in a cave looks slightly wrong, and you can walk
  through it. Far more rarely, a lit door stands alone in a forest. Exits are hard to find but
  always exist within a set distance.
- **7.4 Entities**, simulated on the server with the mob system from 4.7:
  - **The Watcher** stands at the edge of the fog. It moves only when nobody is looking, and it is
    gone when you get close.
  - **The Double** looks like another player and carries a real player's name with one letter wrong.
    It copies how they walk, from a distance.
  - **The Lamplighter**: the lights go out room by room as it comes nearer.
- **7.5 Level two, the pools**: endless white-tiled halls with still, shallow, glowing water, pillars
  and stairs that lead under the surface. Almost no threat.
- **7.6 Level three, the street**: one row of identical houses at permanent dusk, windows lit, every
  door open, nobody home.
- **7.7 Small things in the normal world**, very rare: a house with the lights on and no door, a
  perfectly square hole, a night when the animals all face the same way.
- **7.8 Look**: slight film grain, faded colours and a dark vignette in these places only. A setting
  for creepy events: off, rare, normal. Lights flicker slowly, never fast full-screen flashes.

Test each level with a screenshot walk, a reachability check on the maze for many seeds, and two
bots entering and leaving at the same time.

### Phase 8: extras, if there is usage left

In this order: particles, more mobs, ruins and villages, flowing water, chat, a minimap.

*Added by the owner before midnight:* when everything here is finished before 08:00, go on with ideas of your own until then, each
under the normal rules (gate, recap, one commit, push). Note in PROGRESS.md what you chose and why.

### Last step of the night (from 08:00)

Keep `docs/journal/README.md` up to date after every step, so it is right even after a sudden
cut-off. At 08:00 finish it. It is the page to read first in the morning: what works now, what is
parked and why, the benchmark table, screenshots, how to play it, how to go back. Update the guide
and push. Leave merging `overnight` into `main` to the owner.

---

## 4. Defaults chosen for the owner

| Topic | Default |
|---|---|
| Documentation format | HTML for the guide (interactive), Markdown for recaps (readable on GitHub and a phone) |
| Language | English for docs and comments, README stays Polish |
| Textures | Original ones only. The GitHub repo is **public** and `block/` appears to hold Minecraft's textures, so those stay out of git |
| Old `src/` folder | Deleted. It stays in git history |
| Breaking changes | Fine: there are no saved worlds to protect yet |
| Sound | Skipped: it needs a new library. It would add a lot to phase 7, so suggest it in the morning |

---

## 5. Prompt for every session of the night

```
Work on the game in /home/dzik77/Dev/IntroductionGame. I am asleep, so do not wait for answers.

Read docs/overnight/PLAN.md fully and follow its rules. Then read docs/overnight/PROGRESS.md if it
exists and continue from the first unfinished step; otherwise start at step 0.1.

If it is already past 08:25 on 2026-12-25, stop. Follow the "One runner" rule before touching
anything. If step 0.1 is not done yet, the uncommitted changes are mine: commit them as step 0.1
says, never stash or drop them. If step 0.1 is done, unfinished changes come from an interrupted
session: build and test them, keep them if they pass, otherwise git stash them and redo the step.

I approve these without asking: committing, creating and pushing the `overnight` branch and the
tags, the one push to `main` in step 0.1, moving the existing wakeups to match the limit reset,
stopping a night session that has been silent for over 45 minutes, and deleting the files listed
in step 1.1.

You are on my Ubuntu desktop and may use its hardware to the max: all 24 CPU threads, the RAM and
the RTX 5060. Do not use sudo.

Use my plan limits to the max, but never paid credits. Use the internet for research and ideas.
Test every step before building on it, write its recap, commit and push, then go straight on to the
next. When the plan is finished, add things of your own choice until 08:00. Keep going until the limit
cuts you off or it is 08:25.
```

---

## 6. Reading list

Found by search on 2026-12-25 and not read in full. Check each before relying on it.

| Topic | Where | For step |
|---|---|---|
| Fast meshing with bit masks, packed quads, one draw call | https://github.com/cgerikj/binary-greedy-meshing | 2.3, 2.6 |
| Skipping hidden caves, part 1: which section faces see each other | https://tomcc.github.io/2014/08/31/visibility-1.html | 5.7 |
| Skipping hidden caves, part 2: walking the graph | https://tomcc.github.io/2014/08/31/visibility-2.html | 5.7 |
| LOD hierarchy with GPU culling (Voxy, machine-written notes) | https://deepwiki.com/MCRcortex/voxy | 6.1 |
| LOD beyond the normal view distance (Distant Horizons) | https://modrinth.com/mod/distanthorizons | 6.1 |
| How Minecraft layers terrain, biomes, caves and underground water | https://minecraft.wiki/w/Terrain | 5.2 to 5.6 |
| Maze generation without prefabs, with feedback on what feels right | https://devforum.roblox.com/t/procedural-backrooms-generation/1637691 | 7.2 |
| Why these places feel wrong | https://store.epicgames.com/news/welcome-to-the-terrifying-liminal-spaces-of-the-backrooms | 7.2 |
