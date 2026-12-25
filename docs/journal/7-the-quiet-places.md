# 7: the quiet places

![Offices, Lamplighter, Double, pools, street](images/phase7-quiet-places.jpg)

## What changed

- Three new places behind the normal world: endless **offices**, tiled **pools**, and one **street** at dusk.
- Ways in: a piece of cave wall that looks slightly wrong and stops nobody, and, far more rarely, a lit door alone in a
  forest. With seed 67 one stands at x 328, z 152.
- Ways out: a door with daylight and a green sign leads home, to where you left. A door with cold light leads deeper in.
- Three strangers: the **Watcher** moves only while nobody looks. The **Double** carries a player's name with one letter
  wrong and does what that player does. Around the **Lamplighter** the lights go out.
- Very rare things in the normal world: a lit house without a door, an exact square hole, and a night in which all
  animals stand still and look the same way.
- Settings: "Creepy events" off, rare (at the start) or normal. Off also stops the flickering lamps.

## Why

The mood should be unease and not gore. Nothing in these places hurts. The Lamplighter only moves you somewhere else.

## How it works

**A world per place.** The server has one `World` for each dimension, with its own generator, columns and folder in the
save. It is made when the first player enters. Everything that reads or changes blocks asks for the world of the player
or creature first. Players only hear about others in the same place.

**Going through a door.** The server looks at the block at each player's feet. If it is a door, it takes the player out of all
columns, and sends a teleport with the number of the new place. The client then forgets its world. Packets arrive in
order, so everything after the teleport belongs to the new place. A worker may still deliver a mesh of the old world later;
each mesh has a number, and those from before the change are thrown away.

**The maze.** Rooms lie on a grid, 8 × 8 of them form a region. Inside a region walls are opened in a random order until
all rooms are connected (Kruskal's algorithm), and each region has an opening to each neighbour. So everything can be
reached, although every region is worked out alone, from the seed and its position. Then more walls are opened at
random, because a perfect maze feels like a puzzle and not like a building.

**Exits.** Every area of 24 × 24 rooms has exactly one door home. That gives a limit for the longest way.

**Lamps.** Flickering and darkness happen in the shader: one brightness for each room, mixed smoothly between them. The
meshes stay as they are. A lamp needs about a second to go out, there are no flashes.

**The look.** The finished picture is drawn once more with grain, faded colours and dark corners, only in these places.

**Strangers** are creatures on the server. For the Watcher the server checks whether anyone could have it on the screen: the
angle first, then a ray to feet, chest and head. They appear in plain sight, but behind your back.

## Where to look

- `core/include/Dimension.hpp`: the places, how far one sees, where doors lead
- `server/src/QuietPlaces.cpp`, `server/include/QuietMaze.hpp`: rooms, pools, houses
- `Server::usePortal`, `Server::teleport` in `server/src/Server.cpp`
- `Creatures::thinkStranger`, `Creatures::spawnStrangers` in `server/src/Creatures.cpp`
- `TerrainGenerator::addStrangeThings`: doors, walls, house and hole in the normal world
- `lampsAt` in `client/Shaders/scene.glsl`, `client/Shaders/fragmentScreen.glsl`, `SceneData::setQuietPlace`

## How it was tested

- `quiet_test`: 37 million free places in 350 mazes with different seeds, all reachable. The longest way to a door home was 292 steps in the
  offices, 366 in the pools, 167 on the street. The same seed gives the same rooms.
- `network_test`: two players walk through one door at the same moment, land next to each other, see each other and an edit.
  After a restart they are still there, and come home to where they left. The edit exists only in the offices.
- New scenarios in `tools/check.sh`: through the forest door, a walk with pictures through each place, meeting all three
  strangers, and the night of the animals. In the four walks culling is compared with a picture without it.
- Found by these tests: strangers appeared behind walls where nobody would ever see them, and the ways in were far too rare.
- `tools/check.sh` now runs the three scenarios that measure smooth movement first and alone. With twenty games at once they
  failed because the computer was busy; alone they pass.

Speed: 0.73 ms per frame on the RTX 5060 (0.70 before), 5.63 ms on the integrated GPU (5.85 before).

## Findings of the review of phase 6

An independent reader checked phase 6 and found these. All were checked again and fixed:

- **From under water the surface looked like a dark ceiling.** The rule that closes water at flat angles also caught water
  above the eyes.
- **The world stopped loading after a fast flight.** The free camera flies through mountain tops and faster than the world is
  made. The server's copy of the player stopped at the first rock and stayed there. In creative mode it now jumps after
  the camera. New scenario: "a flight faster than the world is made".
- **Far tiles were sent twice over slow lines**, 631 of 1483 at 4 Mbit/s. Now none: the client waits as long as other tiles arrive.
- **Wrong colours on far land after a long journey were possible**, because the map of colours repeats every 4096 blocks. Tiles
  further away than 2000 blocks are now thrown away. (Found by reading, never seen.)
- A damaged tile with a huge position is refused, and the reason why a local world did not start can no longer get lost.

Not solved: joining over a line of 2 Mbit/s still fails, see "Parked" in the [journal](README.md). 4 Mbit/s works (52 seconds).
(Solved later, see [9.3](9.3-slow-lines.md).)

## Good to know

- Saves have a new format (version 5). Worlds from before are refused with a message.
- To try a place at once: `./server_app --dimension 1` (offices), `2` (pools) or `3` (street), for a new player.
  `--stranger-rate 50` makes strangers fifty times as common.

## How to undo it

`git switch --detach night-phase-6`, or revert the commit "7 The quiet places".
