# Benchmarks

Written by `tools/benchmark.py`. Same seed, same camera positions, 1280x720, no frame cap, nothing else running.
Times are in milliseconds, lower is better.

- **horizon, turning, above, ground**: average frame time looking along the ground, while turning around, from
  high up, and straight down. **1% low** is the slowest frame out of every hundred, over the horizon view.
- **load**: seconds from the first frame until the whole view is on the GPU.
- **RAM / GPU**: MiB used by the client at the end, and MiB of buffers it reserved on the GPU.
- **server tick**: median / p99 with one player (client rows) or 16 bots (server rows).

| Step | Runs on | horizon | 1% low | turning | above | ground | load s | RAM | GPU | server tick | server peak RAM | bytes per column |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 0.6 baseline | RTX 5060 | 0.89 | 0.90 | 0.88 | 0.89 | 0.85 | 2.5 | 718 | 1025 | 0.12 / 1.04 | 222 | 4006 |
| 0.6 baseline | integrated GPU | 6.89 | 6.96 | 6.88 | 6.78 | 6.99 | 3.3 | 702 | 1025 | 0.11 / 0.99 | 224 | 4006 |
| 0.6 baseline | server, 16 bots | | | | | | | | | 2.08 / 2.76 | 3336 | 4006 |
| phase 1 clean-up | RTX 5060 | 0.88 | 0.89 | 0.87 | 0.88 | 0.86 | 2.6 | 683 | 1025 | 0.12 / 1.04 | 220 | 4006 |
| phase 1 clean-up | server, 16 bots | | | | | | | | | 2.10 / 2.71 | 3333 | 4006 |
| 2.1 compact storage | RTX 5060 | 0.88 | 0.89 | 0.87 | 0.88 | 0.86 | 2.7 | 185 | 1025 | 0.12 / 0.75 | 33 | 4006 |
| 2.1 compact storage | server, 16 bots | | | | | | | | | 1.95 / 2.53 | 284 | 4005 |
| 2.2 worker pool | RTX 5060 | 0.81 | 0.83 | 0.80 | 0.81 | 0.78 | 1.2 | 126 | 1025 | 0.00 / 0.38 | 41 | 3829 |
| 2.2 worker pool | integrated GPU | 6.23 | 6.30 | 6.23 | 6.13 | 6.33 | 1.2 | 123 | 1025 | 0.00 / 0.46 | 41 | 3829 |
| 2.2 worker pool | server, 16 bots | | | | | | | | | 0.03 / 0.67 | 57 | 3806 |
| 2.3 8 bytes per face | RTX 5060 | 0.85 | 0.86 | 0.84 | 0.84 | 0.81 | 1.2 | 151 | 46 | 0.00 / 0.40 | 41 | 3829 |
| 2.3 8 bytes per face | integrated GPU | 6.12 | 6.18 | 6.11 | 6.08 | 6.19 | 1.2 | 118 | 46 | 0.00 / 0.49 | 41 | 3829 |
| 2.3 8 bytes per face | server, 16 bots | | | | | | | | | 0.03 / 0.63 | 57 | 3807 |
| 2.4 culling | RTX 5060 | 0.35 | 0.37 | 0.33 | 0.40 | 0.18 | 1.2 | 144 | 35 | 0.01 / 0.38 | 41 | 3829 |
| 2.4 culling | integrated GPU | 1.28 | 1.29 | 1.20 | 1.51 | 0.21 | 1.2 | 120 | 35 | 0.00 / 0.28 | 41 | 3829 |
| 2.4 culling | server, 16 bots | | | | | | | | | 0.03 / 0.69 | 58 | 3808 |
| 2.5 fixed tick | RTX 5060 | 0.35 | 0.37 | 0.33 | 0.40 | 0.18 | 1.2 | 143 | 35 | 0.00 / 0.35 | 41 | 3829 |
| 2.5 fixed tick | integrated GPU | 1.28 | 1.29 | 1.20 | 1.51 | 0.21 | 1.2 | 120 | 35 | 0.00 / 0.48 | 41 | 3829 |
| 2.5 fixed tick | server, 16 bots | | | | | | | | | 0.03 / 0.67 | 59 | 3806 |
| 3.8 players, login, saving | RTX 5060 | 0.35 | 0.38 | 0.33 | 0.40 | 0.18 | 1.2 | 145 | 35 | 0.00 / 0.39 | 41 | 3829 |
| 3.8 players, login, saving | integrated GPU | 1.28 | 1.31 | 1.20 | 1.51 | 0.21 | 1.2 | 122 | 35 | 0.00 / 0.39 | 41 | 3829 |
| 3.8 players, login, saving | server, 16 bots | | | | | | | | | 0.04 / 0.72 | 59 | 3805 |
| 4.7 Menus, inventory, creatures | RTX 5060 | 0.35 | 0.38 | 0.33 | 0.40 | 0.18 | 1.2 | 147 | 35 | 0.00 / 0.37 | 41 | 3832 |
| 4.7 Menus, inventory, creatures | integrated GPU | 1.34 | 1.38 | 1.27 | 1.60 | 0.25 | 1.2 | 123 | 35 | 0.00 / 0.41 | 41 | 3832 |
| 4.7 Menus, inventory, creatures | server, 16 bots | | | | | | | | | 0.11 / 0.77 | 48 | 3809 |
| 5.8 New world, light, weather | RTX 5060 | 0.62 | 0.65 | 0.59 | 0.77 | 0.26 | 1.2 | 340 | 133 | 0.00 / 1.33 | 144 | 5446 |
| 5.8 New world, light, weather | integrated GPU | 4.73 | 4.85 | 4.58 | 7.55 | 1.51 | 1.2 | 218 | 133 | 0.00 / 0.59 | 143 | 5446 |
| 5.8 New world, light, weather | server, 16 bots | | | | | | | | | 0.14 / 0.79 | 159 | 5435 |
| 6.1 Land to the horizon | RTX 5060 | 0.70 | 0.74 | 0.68 | 0.88 | 0.29 | 1.2 | 358 | 150 | 0.00 / 0.50 | 146 | 5446 |
| 6.1 Land to the horizon | integrated GPU | 5.85 | 5.95 | 5.52 | 8.62 | 1.66 | 1.2 | 226 | 150 | 0.00 / 0.45 | 145 | 5446 |
| 6.1 Land to the horizon | server, 16 bots | | | | | | | | | 0.14 / 0.81 | 159 | 5435 |
| 7 The quiet places | RTX 5060 | 0.73 | 0.76 | 0.71 | 0.91 | 0.30 | 1.2 | 419 | 150 | 0.00 / 1.42 | 146 | 5449 |
| 7 The quiet places | integrated GPU | 5.63 | 5.75 | 5.30 | 7.92 | 1.67 | 1.2 | 226 | 150 | 0.00 / 0.58 | 146 | 5449 |
| 7 The quiet places | server, 16 bots | | | | | | | | | 0.14 / 0.80 | 159 | 5438 |
| 8.1 Particles | RTX 5060 | 0.73 | 0.77 | 0.71 | 0.91 | 0.30 | 1.2 | 359 | 150 | 0.00 / 0.73 | 147 | 5449 |
| 8.1 Particles | server, 16 bots | | | | | | | | | 0.14 / 0.88 | 158 | 5438 |
| 8.2 More creatures | RTX 5060 | 0.73 | 0.77 | 0.71 | 0.91 | 0.30 | 1.2 | 359 | 150 | 0.00 / 0.80 | 147 | 5449 |
| 8.2 More creatures | server, 16 bots | | | | | | | | | 0.15 / 0.98 | 159 | 5438 |
| 8.3 Ruins and villages | RTX 5060 | 0.73 | 0.77 | 0.71 | 0.91 | 0.30 | 1.2 | 359 | 150 | 0.00 / 0.99 | 147 | 5457 |
| 8.3 Ruins and villages | server, 16 bots | | | | | | | | | 0.14 / 0.81 | 161 | 5446 |
| 8.4 flowing water | RTX 5060 | 0.74 | 0.78 | 0.72 | 0.91 | 0.30 | 1.2 | 358 | 150 | 0.00 / 0.91 | 147 | 5457 |
| 8.4 flowing water | server, 16 bots | | | | | | | | | 0.15 / 0.84 | 158 | 5446 |
| 8.5 chat | RTX 5060 | 0.74 | 0.78 | 0.71 | 0.91 | 0.30 | 1.2 | 359 | 150 | 0.00 / 0.57 | 147 | 5457 |
| 8.5 chat | server, 16 bots | | | | | | | | | 0.14 / 0.83 | 160 | 5446 |
| 8.6 a map | RTX 5060 | 0.74 | 0.80 | 0.72 | 0.92 | 0.30 | 1.2 | 359 | 150 | 0.00 / 0.59 | 146 | 5457 |
| 8.6 a map | integrated GPU | 6.20 | 6.36 | 5.83 | 8.88 | 1.69 | 1.2 | 226 | 150 | 0.00 / 0.67 | 147 | 5457 |
| 8.6 a map | server, 16 bots | | | | | | | | | 0.14 / 0.83 | 159 | 5446 |
| phase 7, measured again at the same time | integrated GPU | 5.75 | 5.89 | 5.52 | 8.85 | 1.67 | 1.2 | 219 | 150 | 0.00 / 0.60 | 145 | 5449 |
| phase 8 after the review | RTX 5060 | 0.74 | 0.80 | 0.72 | 0.92 | 0.30 | 1.2 | 357 | 150 | 0.00 / 0.65 | 147 | 5457 |
| phase 8 after the review | server, 16 bots | | | | | | | | | 0.15 / 0.85 | 160 | 5446 |
| 9.1 farming | RTX 5060 | 0.74 | 0.80 | 0.72 | 0.92 | 0.30 | 1.2 | 359 | 150 | 0.00 / 0.68 | 147 | 5457 |
| 9.1 farming | server, 16 bots | | | | | | | | | 0.17 / 0.88 | 160 | 5446 |
| 9.2 beds | RTX 5060 | 0.74 | 0.80 | 0.72 | 0.92 | 0.30 | 1.2 | 359 | 150 | 0.00 / 1.48 | 147 | 5457 |
| 9.2 beds | server, 16 bots | | | | | | | | | 0.17 / 0.86 | 160 | 5446 |
| 9.3 slow lines | RTX 5060 | 0.74 | 0.87 | 0.72 | 0.92 | 0.30 | 1.2 | 359 | 150 | 0.00 / 0.90 | 147 | 5457 |
| 9.3 slow lines | server, 16 bots | | | | | | | | | 0.17 / 0.87 | 160 | 5446 |
| 9.4 saplings | RTX 5060 | 0.74 | 0.80 | 0.72 | 0.92 | 0.30 | 1.2 | 359 | 150 | 0.00 / 1.42 | 147 | 5457 |
| 9.4 saplings | server, 16 bots | | | | | | | | | 0.17 / 1.18 | 160 | 5446 |
| 9.5 doors | RTX 5060 | 0.73 | 0.79 | 0.71 | 0.91 | 0.30 | 1.2 | 359 | 150 | 0.00 / 1.15 | 147 | 5457 |
| 9.5 doors | integrated GPU | 5.44 | 5.59 | 5.27 | 7.76 | 1.71 | 1.2 | 220 | 150 | 0.00 / 1.42 | 147 | 5457 |
| 9.5 doors | server, 16 bots | | | | | | | | | 0.17 / 0.93 | 159 | 5447 |
| 9.5 after the review | RTX 5060 | 0.73 | 0.79 | 0.71 | 0.91 | 0.30 | 1.2 | 359 | 150 | 0.00 / 1.03 | 146 | 5457 |
| 9.5 after the review | server, 16 bots | | | | | | | | | 0.17 / 0.85 | 160 | 5446 |
