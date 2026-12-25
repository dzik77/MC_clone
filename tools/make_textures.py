#!/usr/bin/env python3
"""Draws the game's own textures: tools/make_textures.py [--sheet <file>]

Everything is original pixel art, drawn by this script. Same script, same pictures: every texture has
its own random numbers, so changing one does not change the others. The list of names is in
core/include/Textures.hpp; the script complains when the two do not fit together.

Alpha has a meaning, see fragmentWorld.glsl:
  255  drawn, and coloured by the biome if the texture belongs to a tinted group
  191  drawn as it is, also in a tinted group (the soil below the grass)
    0  a hole
--sheet also saves all of them in one large picture, to look at."""
import pathlib
import re
import sys
import zlib

import numpy as np
from PIL import Image

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "client" / "textures"
TILES = {}


def tile(function):
    """Registers a function that draws one tile. It gets its own random generator."""
    name = function.__name__
    TILES[name] = lambda: function(np.random.default_rng(zlib.crc32(name.encode())))
    return function


def add(name, draw):
    draw.__name__ = name
    tile(draw)


# ------------------------------------------------------------------------------------------------
# Building blocks. A picture is a 16x16x4 array of floats, row 0 on top.
# ------------------------------------------------------------------------------------------------

def hexcolor(text):
    return np.array([int(text[i:i + 2], 16) for i in (0, 2, 4)], dtype=float)


def flat(color, alpha=255):
    image = np.zeros((16, 16, 4))
    image[..., :3] = hexcolor(color)
    image[..., 3] = alpha
    return image


def empty():
    return np.zeros((16, 16, 4))


def smooth_noise(rng, cells):
    """Soft blotches from 0 to 1 that continue across the edges, so that tiles fit together."""
    grid = rng.random((cells, cells))
    scale = 16 // cells
    big = np.repeat(np.repeat(grid, scale, 0), scale, 1)
    for _ in range(scale // 2):
        big = (big * 2 + np.roll(big, 1, 0) + np.roll(big, -1, 0) + np.roll(big, 1, 1) + np.roll(big, -1, 1)) / 6
    return (big - big.min()) / max(1e-9, big.max() - big.min())


def palette(values, colors):
    """Turns numbers from 0 to 1 into a few colours from dark to light, as pixel artists do."""
    colors = np.array([hexcolor(c) for c in colors])
    index = np.clip((values * len(colors)).astype(int), 0, len(colors) - 1)
    image = np.zeros((16, 16, 4))
    image[..., :3] = colors[index]
    image[..., 3] = 255
    return image


def speckled(rng, colors, soft=0.5, cells=4):
    """Natural ground: soft blotches mixed with single grains."""
    values = soft * smooth_noise(rng, cells) + (1 - soft) * rng.random((16, 16))
    order = values.ravel().argsort().argsort().reshape(16, 16) / 256
    return palette(order, colors)


def shade(image, mask, amount):
    image[..., :3] = np.where(mask[..., None], np.clip(image[..., :3] + amount, 0, 255), image[..., :3])


def sprite(rows, colors, top=0, left=0, image=None):
    """Draws rows of characters; every character is a colour, '.' is a hole."""
    image = empty() if image is None else image
    for y, row in enumerate(rows):
        for x, char in enumerate(row):
            if char != "." and 0 <= y + top < 16 and 0 <= x + left < 16:
                image[y + top, x + left, :3] = hexcolor(colors[char])
                image[y + top, x + left, 3] = 255
    return image


# ------------------------------------------------------------------------------------------------
# Ground
# ------------------------------------------------------------------------------------------------

DIRT = ["5d412c", "6f4e35", "80593c", "8d6545", "9a7150"]
STONE = ["686a6e", "74767a", "7c7e82", "85878b", "909296"]
GRASS = ["8f8f8f", "a3a3a3", "b4b4b4", "c4c4c4", "d6d6d6"]

add("dirt", lambda rng: speckled(rng, DIRT))
add("sand", lambda rng: speckled(rng, ["cdbd8a", "d6c795", "ddcf9f", "e4d8ab"], 0.35))
add("mud", lambda rng: speckled(rng, ["3a302a", "443830", "4e4138", "594b40"], 0.7))
add("clay", lambda rng: speckled(rng, ["9298a3", "9aa1ac", "a2a9b4", "a9b0ba"], 0.75))
add("snow", lambda rng: speckled(rng, ["e4ecf2", "ebf2f7", "f2f7fa", "f9fcfd"], 0.7))
add("grass_top", lambda rng: speckled(rng, GRASS, 0.4))
add("podzol_top", lambda rng: speckled(rng, ["4a3320", "5b4027", "6b4c2e", "7d5a36", "8c6a3f"], 0.4))


@tile
def stone(rng):
    image = speckled(rng, STONE, 0.85)
    # A few short cracks: a dark line with light below it
    for _ in range(5):
        x, y, length = rng.integers(16), rng.integers(16), rng.integers(3, 6)
        for i in range(length):
            image[y, (x + i) % 16, :3] = hexcolor("63656a")
            image[(y + 1) % 16, (x + i) % 16, :3] = hexcolor("989a9e")
    return image


@tile
def slate(rng):
    layers = np.repeat(rng.random((16, 1)), 16, 1) * 0.6 + 0.4 * smooth_noise(rng, 4)
    return palette(layers / layers.max(), ["35373f", "3d4048", "464952", "50535c"])


@tile
def gravel(rng):
    return pebbles(rng, 26, ["6c6664", "827b78", "989190", "a89f9a", "7a6a60"], "5d5856", 0.32)


@tile
def bedrock(rng):
    return speckled(rng, ["1f1f22", "35353a", "55555b", "77777d"], 0.6, 8)


@tile
def ice(rng):
    image = speckled(rng, ["8fb8e8", "9ac1ee", "a6cbf3", "b3d5f7"], 0.9)
    for i in range(16):
        for start in (3, 12):
            if (i + start) % 7 > 2:
                image[i, (start - i) % 16, :3] = hexcolor("cfe6fb")
    return image


def pebbles(rng, count, colors, gap, gap_width):
    """Round stones: every pixel belongs to the nearest of some random points, across the edges."""
    points = rng.random((count, 2)) * 16
    tones = rng.integers(len(colors), size=count)
    y, x = np.mgrid[0:16, 0:16] + 0.5
    distance = []
    for py, px in points:
        dy, dx = np.abs(y - py), np.abs(x - px)
        distance.append(np.hypot(np.minimum(dy, 16 - dy), np.minimum(dx, 16 - dx)))
    distance = np.array(distance)
    nearest = distance.argmin(0)
    ordered = np.sort(distance, 0)
    image = np.zeros((16, 16, 4))
    image[..., 3] = 255
    image[..., :3] = np.array([hexcolor(c) for c in colors])[tones[nearest]]
    # Lit from the upper left, dark between the stones
    light = (points[nearest, 0] - y + 8) % 16 - 8 + (points[nearest, 1] - x + 8) % 16 - 8
    image[..., :3] = np.clip(image[..., :3] + light[..., None] * 2.2 + rng.integers(-5, 6, (16, 16, 1)), 0, 255)
    image[ordered[1] - ordered[0] < gap_width, :3] = hexcolor(gap)
    return image


add("cobblestone", lambda rng: pebbles(rng, 13, ["7a7c80", "888a8e", "95979b", "808286"], "5c5e62", 0.62))


@tile
def mossy_cobblestone(rng):
    image = TILES["cobblestone"]()
    moss = smooth_noise(rng, 4) + 0.25 * rng.random((16, 16)) > 0.72
    green = speckled(rng, ["4c6b33", "587a3b", "668a45"])
    image[moss] = green[moss]
    return image


def soil_side(rng, cover, tinted):
    """Soil with something growing over its upper edge."""
    image = TILES["dirt"]()
    image[..., 3] = 191 if tinted else 255
    depth = 3 + (rng.random(16) * 2.6).astype(int)
    for x in range(16):
        image[:depth[x], x] = cover[:depth[x], x]
        image[depth[x], x, :3] *= 0.72
    return image


add("grass_side", lambda rng: soil_side(rng, TILES["grass_top"](), True))
add("snowy_grass_side", lambda rng: soil_side(rng, TILES["snow"](), False))
add("podzol_side", lambda rng: soil_side(rng, TILES["podzol_top"](), False))


@tile
def sandstone_side(rng):
    image = speckled(rng, ["cbb985", "d4c48f", "dbcc99"], 0.4)
    for y, amount in ((0, 14), (3, -22), (4, 8), (9, -14), (10, 8), (15, -26)):
        shade(image, np.arange(16)[:, None] * np.ones((1, 16)) == y, amount)
    return image


add("sandstone_top", lambda rng: speckled(rng, ["d4c48f", "dbcc99", "e2d5a5"], 0.6))


@tile
def water(rng):
    image = palette(smooth_noise(rng, 4) * 0.6 + smooth_noise(rng, 8) * 0.4, ["b0b0b0", "bcbcbc", "c8c8c8", "dadada"])
    image[..., 3] = 176
    return image


@tile
def lava(rng):
    return palette(smooth_noise(rng, 4) * 0.7 + smooth_noise(rng, 8) * 0.3, ["a8280a", "c83c0c", "e25a10", "f28420", "ffc04a"])


# ------------------------------------------------------------------------------------------------
# Wood and leaves
# ------------------------------------------------------------------------------------------------

WOODS = {  # bark from dark to light, wood from dark to light
    "oak": (["4a3720", "5b4528", "6b5231", "7b603b"], ["8f7044", "a17f4f", "b18e5b", "bd9b67"]),
    "birch": (["c9c8c0", "d6d5cd", "e0dfd8", "e9e8e2"], ["b7a474", "c6b382", "d1bf8f", "dccb9d"]),
    "spruce": (["2c2017", "38291d", "443324", "503d2c"], ["5f4527", "6e5130", "7c5d39", "886943"]),
    "dark_oak": (["241a10", "30230f", "3b2c17", "46351f"], ["38260f", "452f15", "51391c", "5d4323"]),
    "acacia": (["55504a", "625c55", "6e6861", "7b746c"], ["974c26", "a9572c", "b86335", "c57041"]),
}


def bark(rng, name, colors):
    stripes = np.repeat(rng.random((1, 16)), 16, 0) * 0.65 + 0.35 * np.repeat(rng.random((4, 16)), 4, 0)
    image = palette(stripes.ravel().argsort().argsort().reshape(16, 16) / 256, colors)
    if name == "birch":
        for _ in range(9):
            x, y, length = rng.integers(16), rng.integers(16), rng.integers(2, 5)
            for i in range(length):
                image[y, (x + i) % 16, :3] = hexcolor("3b3a36")
    return image


def log_top(rng, bark_colors, wood_colors):
    y, x = np.mgrid[0:16, 0:16] - 7.5
    ring = np.maximum(np.abs(x), np.abs(y))
    image = palette((ring.astype(int) % 2) * 0.45 + 0.25 + rng.random((16, 16)) * 0.2, wood_colors)
    edge = palette(rng.random((16, 16)), bark_colors)
    image[ring > 7] = edge[ring > 7]
    image[ring < 1, :3] *= 0.85
    return image


def planks(rng, colors):
    image = np.zeros((16, 16, 4))
    for board in range(4):
        grain = np.repeat(rng.random((4, 1)), 16, 1) * 0.5 + np.repeat(rng.random((4, 4)), 4, 1) * 0.5
        full = np.zeros((16, 16))
        full[board * 4:board * 4 + 4] = grain
        image[board * 4:board * 4 + 4] = palette(full, colors)[board * 4:board * 4 + 4]
        image[board * 4 + 3, :, :3] *= 0.68
        joint = (board * 7 + 3) % 16
        image[board * 4:board * 4 + 3, joint, :3] *= 0.74
    return image


def leaves(rng, dark):
    """Grey clumps with deep shadows between them. The colour comes from the biome."""
    values = 0.45 * smooth_noise(rng, 8) + 0.55 * rng.random((16, 16))
    order = values.ravel().argsort().argsort().reshape(16, 16) / 256
    image = palette(order, ["3c3c3c", "6a6a6a", "8a8a8a", "a4a4a4", "bebebe", "d4d4d4"])
    image[..., :3] *= dark
    return image


for wood, (bark_colors, wood_colors) in WOODS.items():
    add(f"{wood}_log", lambda rng, n=wood, b=bark_colors: bark(rng, n, b))
    add(f"{wood}_log_top", lambda rng, b=bark_colors, w=wood_colors: log_top(rng, b, w))
    add(f"{wood}_planks", lambda rng, w=wood_colors: planks(rng, w))
    add(f"{wood}_leaves", lambda rng, d={"spruce": 0.78, "dark_oak": 0.85, "birch": 1.12}.get(wood, 1.0): leaves(rng, d))


# ------------------------------------------------------------------------------------------------
# Ores: lumps in the stone, each with a dark lower edge and a bright spot
# ------------------------------------------------------------------------------------------------

def ore(rng, dark, middle, light, lumps=6):
    image = TILES["stone"]()
    centers = [(2, 3), (4, 11), (7, 6), (10, 13), (12, 3), (13, 9), (8, 1)]
    for y, x in centers[:lumps]:
        y, x = y + rng.integers(-1, 2), x + rng.integers(-1, 2)
        for dy, dx, color in ((0, 0, middle), (0, 1, middle), (1, 0, middle), (1, 1, dark), (1, 2, dark), (-1, 0, light), (-1, 1, middle), (0, -1, light)):
            if (dy, dx) in ((-1, 1), (1, 2), (0, -1)) and rng.random() < 0.35:
                continue
            image[(y + dy) % 16, (x + dx) % 16, :3] = hexcolor(color)
    return image


for name, colors in {
    "coal": ("16171a", "25272b", "3b3e44"), "copper": ("9c4f2c", "c96f43", "5fa98c"), "iron": ("a37c62", "cda287", "ecd0bb"),
    "gold": ("c08a1c", "f0c23a", "fff08a"), "redstone": ("7d0b0b", "c71515", "ff5a4a"), "lapis": ("15338c", "2650c4", "5d86ea"),
    "diamond": ("2aa7a5", "56dbd8", "c8fbf8"), "emerald": ("0c8a3e", "20c862", "9bf5b8"),
}.items():
    add(f"{name}_ore", lambda rng, c=colors: ore(rng, *c))


# ------------------------------------------------------------------------------------------------
# Things that are made
# ------------------------------------------------------------------------------------------------

def masonry(rng, colors, gap, height, width):
    image = palette(rng.random((16, 16)) * 0.5 + 0.5 * smooth_noise(rng, 8), colors)
    for y in range(16):
        course = y // height
        for x in range(16):
            along = (x + (width // 2) * (course % 2)) % width
            if y % height == height - 1 or along == width - 1:
                image[y, x, :3] = hexcolor(gap)
            elif y % height == 0 or along == 0:
                image[y, x, :3] = np.clip(image[y, x, :3] + 14, 0, 255)
    return image


add("bricks", lambda rng: masonry(rng, ["8e4433", "9b4d3a", "a85743"], "b3a698", 4, 8))
add("stone_bricks", lambda rng: masonry(rng, ["74767a", "7e8084", "888a8e"], "54565a", 8, 16))


@tile
def glass(rng):
    image = empty()
    image[[0, 15], :] = image[:, [0, 15]] = [*hexcolor("d5e9ee"), 255]
    for x, y in ((3, 5), (4, 4), (5, 3), (3, 6), (10, 12), (11, 11), (12, 10)):
        image[y, x] = [*hexcolor("f2fbfd"), 255]
    return image


@tile
def crafting_table_top(rng):
    image = planks(rng, WOODS["oak"][1])
    for line in (0, 15):
        image[line, :, :3] = image[:, line, :3] = hexcolor("5a4226")
    for line in (5, 10):
        image[1:15, line, :3] = image[line, 1:15, :3] = hexcolor("6e5230")
    return image


@tile
def crafting_table_side(rng):
    image = planks(rng, WOODS["oak"][1])
    image[0:3, :, :3] = hexcolor("6e5230")
    image[2, :, :3] = hexcolor("4d381f")
    sprite(["ss..", "sss.", ".hss", ".h.s", ".h..", ".h.."], {"s": "a9abb0", "h": "5a4226"}, 5, 2, image)
    sprite(["ssssss", "s.s.s.", "hh....", "hh...."], {"s": "c0c2c6", "h": "5a4226"}, 6, 8, image)
    return image


@tile
def bed_top(rng):
    # A pillow, and a red blanket that is folded back
    image = planks(rng, WOODS["oak"][1])
    image[1:15, 1:15, :3] = np.clip(hexcolor("a83a34") + rng.integers(-8, 9, (14, 14, 1)), 0, 255)
    image[1:6, 1:15, :3] = hexcolor("d9c27a")
    image[2:5, 3:13, :3] = hexcolor("ece8dc")
    image[4, 3:13, :3] = hexcolor("cbc5b4")
    image[6:8, 1:15, :3] = hexcolor("e6d9c4")
    for line in (10, 13):
        image[line, 1:15, :3] = hexcolor("8a2c28")
    return image


def door(isUpper):
    """A frame, with a window in the upper half and a handle on the edge between both."""
    def draw(rng):
        image = planks(rng, WOODS["oak"][1])
        image[:, (0, 1, 14, 15), :3] = hexcolor("6e5230")
        image[(0 if isUpper else 15), :, :3] = hexcolor("6e5230")
        for column in (5, 10):
            image[2:14, column, :3] = hexcolor("8a6a40")
        if isUpper:
            image[3:9, 4:12, :3] = hexcolor("5a4226")
            image[4:8, 5:11] = 0  # see-through
            image[4:8, 7:9] = [*hexcolor("5a4226"), 255]
        else:
            image[1:3, 12:14, :3] = hexcolor("c0c2c6")
        return image
    return draw


add("door_lower", door(False))
add("door_upper", door(True))


@tile
def bed_side(rng):
    image = planks(rng, WOODS["oak"][1])
    image[0:4, :, :3] = np.clip(hexcolor("a83a34") + rng.integers(-8, 9, (4, 16, 1)), 0, 255)
    image[4, :, :3] = hexcolor("8a2c28")
    # Straw looks out below the blanket.
    for x in range(16):
        length = 2 + rng.integers(0, 3)
        image[5:5 + length, x, :3] = hexcolor(["d9c27a", "c4a95c", "e6d28c"][rng.integers(3)])
    image[10, :, :3] = hexcolor("5a4226")
    return image


@tile
def bookshelf(rng):
    image = planks(rng, WOODS["oak"][1])
    for top in (1, 9):
        image[top:top + 6, 1:15, :3] = hexcolor("33261a")
        x = 1
        while x < 14:
            color = hexcolor(["8c2f2b", "2f5d8c", "3f7a45", "a8842c", "6a3f80", "a35a2c"][rng.integers(6)])
            height, width = rng.integers(4, 7), min(rng.integers(1, 3), 15 - x)
            image[top + 6 - height:top + 6, x:x + width, :3] = color
            image[top + 6 - height + 1, x:x + width, :3] = np.clip(color + 60, 0, 255)
            x += width + (rng.random() < 0.2)
    return image


@tile
def lamp(rng):
    y, x = np.mgrid[0:16, 0:16] - 7.5
    glow = 1 - np.hypot(x, y) / 11
    image = palette(glow * 0.85 + rng.random((16, 16)) * 0.12, ["b8762a", "dc9c3c", "f4c25a", "ffe08a", "fff6cc"])
    image[[0, 15], :, :3] = image[:, [0, 15], :3] = hexcolor("6b4a22")
    return image


def metal(rng, colors):
    image = palette(np.repeat(rng.random((16, 1)), 16, 1) * 0.5 + 0.3, colors)
    image[0, :, :3] = image[:, 0, :3] = hexcolor(colors[-1])
    image[15, :, :3] = image[:, 15, :3] = hexcolor(colors[0]) * 0.8
    return image


add("iron_block", lambda rng: metal(rng, ["b5b7ba", "cfd1d3", "dddfe0", "f0f1f1"]))
add("gold_block", lambda rng: metal(rng, ["d59a20", "f0c035", "f8d552", "fff09a"]))
add("diamond_block", lambda rng: metal(rng, ["38b2ae", "58d3cf", "7fe6e2", "c9fbf8"]))


# ------------------------------------------------------------------------------------------------
# Plants
# ------------------------------------------------------------------------------------------------

def blades(rng, count, height):
    """Leaves of grass: each a line that bends to one side, darker at the bottom."""
    image = empty()
    for _ in range(count):
        x, lean = rng.uniform(2, 14), rng.uniform(-0.28, 0.28)
        length = rng.integers(height // 2, height + 1)
        for i in range(length):
            column = int(np.clip(x + lean * i * (0.4 + i / length), 0, 15))
            image[15 - i, column, :3] = 105 + 110 * i / height + rng.integers(-10, 11)
            image[15 - i, column, 3] = 255
    return np.clip(image, 0, 255)


add("tall_grass", lambda rng: blades(rng, 15, 13))


@tile
def fern(rng):
    image = empty()
    for i in range(14):
        width = int((14 - i) * 0.55) if i > 2 else i
        for dx in range(-width, width + 1):
            if (i + abs(dx)) % 2 == 0 or dx == 0:
                row = 15 - i + abs(dx) // 3
                if row < 16:
                    image[row, 8 + dx] = [*(np.ones(3) * (120 + i * 6 + rng.integers(-12, 13))), 255]
    return image


@tile
def reeds(rng):
    image = empty()
    for x in (2, 6, 7, 11, 13):
        for y in range(rng.integers(0, 3), 16):
            image[y, x] = [*(np.ones(3) * (205 if (y + x) % 5 else 130)), 255]
            if (y + x) % 5 == 0 and x < 15:
                image[y, x + 1] = [*(np.ones(3) * 170), 255]
    return image


@tile
def dead_bush(rng):
    return sprite(["..b.........b...", "...b..b....b....", "b...b.b...b...b.", ".b...bb..b...b..", "..b...b.b...b...",
                   "...bb.bb...b....", ".....bbb.bb.....", "......bbb.......", ".......b........", ".......b........"],
                  {"b": "8a6a3c"}, 6)


def flower(petals, colors):
    stem = ["...s....", ".l.s....", "..ls.l..", "...sl...", "...s....", "...s...."]
    return lambda rng: sprite(petals + stem, {"s": "3f7a30", "l": "57993f", **colors}, 16 - len(petals) - 6, 4)


add("poppy", flower([".rrr...", "rRrRr..", "rrkrr..", ".rrr..."], {"r": "d02a24", "R": "ee5548", "k": "2a1512"}))
add("buttercup", flower(["..y....", ".yyy...", "yyoyy..", ".yyy..."], {"y": "f7d62e", "o": "dd9a14"}))
add("bluebell", flower(["..bb...", ".bBbb..", ".bbBb..", "b.b.b.."], {"b": "4a63d8", "B": "8398f2"}))
add("daisy", flower([".w.w...", "wwyww..", ".wyw...", "w.w.w.."], {"w": "f2f3ee", "y": "f0c22c"}))


@tile
def mushroom(rng):
    return sprite(["..rrrr..", ".rrwrrr.", "rwrrrwrr", "rrrrrrrr", "..tttt..", "...tt...", "...tt...", "..tttt.."],
                  {"r": "b8372c", "w": "f1e6da", "t": "d9cbb8"}, 8, 4)


@tile
def torch(rng):
    return sprite([".y.", "yoy", "oro", "hh", "hd", "hh", "hd", "hh", "hd", "hd"],
                  {"y": "fff2a0", "o": "ffc23c", "r": "f0801c", "h": "8a6a3e", "d": "6b5030"}, 6, 7)


@tile
def cactus_side(rng):
    image = palette(rng.random((16, 16)) * 0.4 + 0.3, ["2e6b2a", "387d32", "438d3b", "4f9c46"])
    for x in (1, 5, 9, 13):
        image[:, x, :3] = hexcolor("265c24")
        for y in range((x * 3) % 4, 16, 4):
            image[y, x, :3] = hexcolor("e8ecc8")
    return image


@tile
def cactus_top(rng):
    image = palette(rng.random((16, 16)) * 0.4 + 0.45, ["2e6b2a", "387d32", "438d3b", "5aa850"])
    image[[0, 15], :, :3] = image[:, [0, 15], :3] = hexcolor("265c24")
    image[6:10, 6:10, :3] = hexcolor("7cbb66")
    return image


# ------------------------------------------------------------------------------------------------
# Items
# ------------------------------------------------------------------------------------------------

HANDLE = {"h": "8a6a3e", "d": "5d4526"}
METALS = {  # dark, middle, light
    "wooden": ("6f5530", "9a7a48", "b99762"), "stone": ("595b5f", "85878b", "abadb1"),
    "iron": ("8d9094", "cfd2d5", "f5f6f7"), "diamond": ("1f8f8c", "4bd5d0", "bdf8f5"),
}
TOOLS = {
    "pickaxe": ["....kmmmmk......", "...kmlllllmk....", "....kkkkkllmk...", ".........hklmk..", "........hdhklmk.", ".......hdh.klmk.",
                "......hdh...klk.", ".....hdh....kmk.", "....hdh.....kmk.", "...hdh.......k..", "..hdh...........", ".hdh............", ".dh............."],
    "axe": ["........kkk.....", ".......kmmmk....", "......kmllmmk...", "......kmlllhd...", "......kmmlhdhk..", ".......kkhdhmmk.",
            "........hdhkmk..", ".......hdh.kk...", "......hdh.......", ".....hdh........", "....hdh.........", "...hdh..........", "...dh..........."],
    "shovel": ["..........kkkk..", ".........kmllmk.", "........kmlllmk.", "........kmllmmk.", "........hkmmmk..", ".......hdhkkk...", "......hdh.......",
               ".....hdh........", "....hdh.........", "...hdh..........", "..hdh...........", ".hdh............", ".dh............."],
    "sword": [".............kk.", "............kmlk", "...........kmlk.", "..........kmlk..", ".........kmlk...", "........kmlk....", ".......kmlk.....",
              "..kk..kmlk......", "..kmkkmlk.......", "...kmmlk........", "....kmk.........", "...hdkmk........", "..hdh.kk........", ".kdh............", ".kk............."],
}
for material, (dark, middle, light) in METALS.items():
    for kind, rows in TOOLS.items():
        add(f"{material}_{kind}", lambda rng, r=rows, c={"k": dark, "m": middle, "l": light, **HANDLE}: sprite(r, c, 1))

INGOT = ["......kkkkkk....", "....kkllllllk...", "..kkllllllllmk..", ".kllllllllmmmk..", ".kmmmmmmmmmmmk..", ".kmmmmmmmmmkk...", "..kkkkkkkkk....."]
LUMP = ["....kkkk....", "..kkmllmk...", ".kmmllmmmkk.", "kmlmmmmkmmmk", "kmmmkmmmllmk", ".kmmmmkmlmmk", ".kkmmmmmmkk.", "...kkkkkk..."]
GEM = ["....kkkk....", "..kkllmmkk..", ".kllllmmmmk.", "kmmllmmmkkmk", ".kmmlmmkkmk.", "..kmmmkkmk..", "...kmmkmk...", "....kmmk....", ".....kk....."]
for name, rows, colors in [
    ("coal", LUMP, ("101114", "2a2c31", "4a4d54")), ("raw_copper", LUMP, ("7d3f22", "c96f43", "69b596")),
    ("raw_iron", LUMP, ("86634d", "cda287", "efd8c6")), ("raw_gold", LUMP, ("a87415", "f0c23a", "fff08a")),
    ("copper_ingot", INGOT, ("7d3f22", "cf7748", "f0a67c")), ("iron_ingot", INGOT, ("77797d", "d0d2d5", "f7f8f8")),
    ("gold_ingot", INGOT, ("a87415", "f3c638", "fff3a0")), ("diamond", GEM, ("1f8f8c", "4bd5d0", "d4fcfa")),
    ("emerald", GEM, ("0a6b30", "20c862", "a6f7c1")), ("lapis", LUMP, ("10276d", "2650c4", "6f95f0")),
]:
    add(name, lambda rng, r=rows, c=dict(zip("kml", colors)): sprite(r, c, 4, (16 - len(r[0])) // 2))


@tile
def redstone(rng):
    image = empty()
    for _ in range(70):
        y, x = rng.normal(10.5, 1.7), rng.normal(8, 3)
        if 0 <= y < 16 and 0 <= x < 16:
            image[int(y), int(x)] = [*hexcolor(["7d0b0b", "c71515", "f03a2c"][rng.integers(3)]), 255]
    return image


@tile
def stick(rng):
    return sprite([".........hh", "........hdh", ".......hdh.", "......hdh..", ".....hdh...", "....hdh....", "...hdh.....", "..hdh......", ".hdh.......", ".dh........"],
                  HANDLE, 3, 2)


@tile
def apple(rng):
    return sprite(["......s....", ".....s.gg..", ".kkk.skkk..", "krrrkrrrrk.", "krwrrrrrrrk", "krwrrrrrrrk", "krrrrrrrrrk", "krrrrrrrrdk", ".krrrrrrdk.", "..krrrddk..", "...kk.kk..."],
                  {"k": "6d1010", "r": "d32a22", "d": "a81c18", "w": "ff9a8a", "s": "5a4020", "g": "4f9c3a"}, 3, 2)


def bucket(inside, light):
    return lambda rng: sprite(["..kkkkkkkk..", ".kaaaaaaaak.", "kbiiiiiiiibk", "kbiijjiiiibk", "kwbbbbbbbbdk", ".kwmmmmmmdk.", ".kwmmmmmmdk.", ".kwmmmmmmdk.", "..kwmmmmdk..", "..kwmmmmdk..", "..kwmmmmdk..", "...kkkkkk..."],
                              {"k": "3c3f45", "a": "9a9ea6", "b": "b9bdc4", "w": "f2f4f6", "m": "c8ccd2", "d": "84888f", "i": inside, "j": light}, 2, 2)


def sapling(leaf, bark, shape):
    """A thin stem with a small crown. Each row of the shape is the half width of the crown, from the top."""
    def draw(rng):
        image = empty()
        for row in range(7, 16):
            image[row, 7:9] = [*(hexcolor(bark) + rng.integers(-8, 9)), 255]
        for i, width in enumerate(shape):
            for x in range(8 - width, 8 + width):
                if rng.random() < 0.88 or abs(x - 7.5) < 1:
                    image[2 + i, x] = [*np.clip(hexcolor(leaf) * (0.8 + 0.35 * rng.random()), 0, 255), 255]
        return image
    return draw


for wood, green, brown, rows in (
        ("oak", "4f8a35", "6e5230", (2, 4, 5, 5, 4, 3, 2)), ("birch", "7fae52", "d8d4c4", (1, 3, 4, 4, 4, 3, 1)),
        ("spruce", "2f5f42", "4d381f", (1, 1, 2, 2, 3, 3, 4, 5, 3)), ("dark_oak", "3a6b2a", "3d2b18", (3, 5, 6, 6, 5, 3)),
        ("acacia", "7d9a35", "7a5a48", (3, 6, 6, 3))):
    add(f"{wood}_sapling", sapling(green, brown, rows))


def stalks(height, stem, ear):
    """Stalks side by side. The ripe ones end in an ear."""
    def draw(rng):
        image = empty()
        for x in range(1, 16, 2):
            top = height - int(rng.integers(0, 3 if height > 5 else 2))
            lean = int(rng.integers(-1, 2)) if height > 5 else 0
            for i in range(top):
                column = min(15, max(0, x + (lean if i > top * 0.6 else 0)))
                isEar = ear is not None and i >= top - 5
                color = np.array(ear if isEar else stem) * (0.72 + 0.28 * i / max(1, height)) + rng.integers(-10, 11)
                image[15 - i, column] = [*np.clip(color, 0, 255), 255]
                if isEar and (i + x) % 2 == 0 and column < 15:
                    image[15 - i, column + 1] = [*np.clip(color * 0.86, 0, 255), 255]
        return image
    return draw


add("wheat_1", stalks(4, (96, 168, 62), None))
add("wheat_2", stalks(8, (92, 160, 58), None))
add("wheat_3", stalks(12, (132, 166, 62), None))
add("wheat_4", stalks(15, (196, 160, 72), (232, 192, 92)))


@tile
def wheat(rng):
    return sprite(["....e..e...e", "...eEeeEe.eE", "....eEeEeeEe", "...eEeEeEeE.", "....eseEesE.", ".....sses...", ".....tttt...", "......sss...", ".....ssss...", "....ss.ss...", "...ss..s.s..", "...s...s...."],
                  {"e": "f0cf74", "E": "c99a3c", "s": "b98f45", "t": "7a4f2a"}, 2, 2)


@tile
def seeds(rng):
    return sprite([".....kk....", "....kswk...", ".kk..kdk...", "kswk..k.kk.", ".kdk...kswk", "..k.kk..kdk", "...kswk..k.", ".kk.kdk....", "kswk.k.kk..", ".kdk..kswk.", "..k....kdk.", "........k.."],
                  {"k": "4a5a1c", "s": "b9c45a", "w": "e6ec9c", "d": "8a9a38"}, 2, 2)


@tile
def bread(rng):
    return sprite(["....kkkkkk..", "..kkcccccckk", ".kccwccwccck", "kccwccwcccbk", "kcccccccccbk", "kbccccccbbk.", ".kbbbbbbkk..", "..kkkkkk...."],
                  {"k": "5f3515", "c": "d08a3e", "w": "f3c987", "b": "a5652a"}, 4, 2)


add("bucket", bucket("55585f", "62666d"))
add("water_bucket", bucket("2f68d8", "7fb0ff"))


def meat(outside, middle, light):
    return lambda rng: sprite(["......kkkk..", "....kkmmmmk.", "..kkmmlllmmk", ".kmmmllmmmmk", ".kmmmmmmmmmk", "kmmmmmmmmmk.", "kwwmmmmmkk..", ".kwwwkkk....", "..kkk......."],
                              {"k": outside, "m": middle, "l": light, "w": "f0dcc8"}, 4, 2)


add("raw_meat", meat("8c2f36", "d9606a", "f29aa0"))
add("cooked_meat", meat("4a2814", "8f5528", "b97c42"))


@tile
def bone(rng):
    return sprite([".........ww.", ".........wwg", "........wwww", ".......wwgww", "......wwg...", ".....wwg....", "....wwg.....", ".wwwwg......", ".wwwg.......", "..gww.......", "...wg......."],
                  {"w": "eeebdd", "g": "bdb8a4"}, 3, 2)


# ------------------------------------------------------------------------------------------------
# The quiet places
# ------------------------------------------------------------------------------------------------

@tile
def strange_stone(rng):
    """The stone of the caves, but mirrored and a little too smooth."""
    image = TILES["stone"]().astype(float)[:, ::-1]
    image[..., :3] = image[..., :3] * 0.8 + image[..., :3].mean((0, 1)) * 0.2 + np.array([4, -1, 5])
    return image


def glowing_door(rng, colors):
    x = np.abs(np.mgrid[0:16, 0:16][1] - 7.5) / 8
    return palette(np.clip(1.0 - x * 0.75 + rng.random((16, 16)) * 0.08, 0, 0.999), colors)


add("daylight", lambda rng: glowing_door(rng, ["f2cf8a", "f8dfa6", "fdeec6", "fff9e6"]))
add("cold_light", lambda rng: glowing_door(rng, ["7fa9b8", "9cc6d0", "c0e0e4", "e6f6f6"]))
add("door_frame", lambda rng: palette(np.repeat(rng.random((1, 16)), 16, 0) * 0.6 + rng.random((16, 16)) * 0.3, ["4c4338", "574d40", "62574a"]))


@tile
def exit_sign(rng):
    """A green sign with a running arrow, no letters."""
    image = flat("1f7a4a")
    image[[0, 15], :, :3] = image[:, [0, 15], :3] = hexcolor("d8e6da")
    image[7:9, 3:11, :3] = hexcolor("effff2")
    for i in range(4):
        image[4 + i, 8 + i, :3] = image[11 - i, 8 + i, :3] = hexcolor("effff2")
        image[4 + i, 9 + i, :3] = image[11 - i, 9 + i, :3] = hexcolor("effff2")
    return image


def wallpaper(rng):
    """Faded stripes with a small mark that repeats."""
    image = palette(rng.random((16, 16)) * 0.35 + 0.3 + 0.2 * smooth_noise(rng, 8), ["b8a24f", "c2ad59", "cbb765", "d2bf70"])
    image[:, 0::8, :3] -= 12
    image[:, 1::8, :3] -= 6
    for x, y in ((4, 3), (12, 11)):
        image[y, x - 1:x + 2, :3] -= 14
        image[y - 1:y + 2, x, :3] -= 14
    return image


add("office_wall", wallpaper)


@tile
def office_wall_base(rng):
    image = wallpaper(rng)
    image[12:, :, :3] = hexcolor("8a7442") + rng.integers(-4, 5, (4, 16, 1))
    image[12, :, :3] = hexcolor("a68e58")
    return image


def carpet_tile(rng, colors):
    return palette(rng.random((16, 16)) * 0.8 + 0.2 * smooth_noise(rng, 4), colors)


add("carpet", lambda rng: carpet_tile(rng, ["8f7d45", "98864c", "a08e53", "a8965a"]))
add("stained_carpet", lambda rng: carpet_tile(rng, ["6a5a34", "74633a", "7e6c40", "8a7846"]))


def ceiling(rng):
    image = palette(rng.random((16, 16)) * 0.5 + 0.4, ["c2ba98", "ccc4a2", "d4ccab"])
    for x, y in rng.integers(1, 15, (14, 2)):
        image[y, x, :3] = hexcolor("a49c7c")
    image[0, :, :3] = image[:, 0, :3] = hexcolor("948c70")
    return image


add("ceiling_tile", ceiling)


def panel(rng, colors, frame):
    y = np.mgrid[0:16, 0:16][0]
    tubes = 1 - np.minimum(np.abs(y - 4.5), np.abs(y - 10.5)) / 5
    image = palette(np.clip(tubes * 0.9 + rng.random((16, 16)) * 0.06, 0, 0.999), colors)
    image[[0, 15], :, :3] = image[:, [0, 15], :3] = hexcolor(frame)
    return image


add("light_panel", lambda rng: panel(rng, ["ece6c0", "f6f1d2", "fdfae6", "ffffff"], "a8a080"))
add("dead_panel", lambda rng: panel(rng, ["6e6a58", "7a7663", "86826e", "908c78"], "5a5646"))


def tiled(rng, colors, gap):
    """Small square tiles, 4x4 in one block."""
    image = palette(np.kron(rng.random((4, 4)), np.ones((4, 4))) * 0.8 + rng.random((16, 16)) * 0.15, colors)
    image[3::4, :, :3] = image[:, 3::4, :3] = hexcolor(gap)
    return image


add("pool_tile", lambda rng: tiled(rng, ["dfe8e6", "e6eeec", "edf3f1", "f3f8f6"], "bccbc9"))
add("pool_trim", lambda rng: tiled(rng, ["3f8fa0", "4a9cac", "56a9b7", "66b6c2"], "a9c4c6"))


@tile
def pool_light(rng):
    y, x = np.mgrid[0:16, 0:16] - 7.5
    image = palette(np.clip(1 - np.hypot(x, y) / 13 + rng.random((16, 16)) * 0.05, 0, 0.999), ["a6e4e0", "c4f0ec", "e2faf7", "ffffff"])
    image[[0, 15], :, :3] = image[:, [0, 15], :3] = hexcolor("b4c6c6")
    return image


add("asphalt", lambda rng: palette(rng.random((16, 16)), ["34353a", "3a3b40", "404147", "4b4c52"]))


@tile
def pavement(rng):
    image = palette(rng.random((16, 16)) * 0.6 + 0.3 * smooth_noise(rng, 8), ["84837f", "8e8d89", "979691"])
    image[15, :, :3] = image[:, 15, :3] = hexcolor("696864")
    return image


@tile
def siding(rng):
    """Boards that lie over each other, all painted in the same colour."""
    y = np.mgrid[0:16, 0:16][0]
    image = palette(rng.random((16, 16)) * 0.3 + 0.35, ["b9bdb4", "c2c6bd", "cbcfc6"])
    image[y % 4 == 3, :3] = hexcolor("8d9189")
    image[y % 4 == 0, :3] += 8
    return image


add("roof_tiles", lambda rng: masonry(rng, ["4a3c42", "54444a", "5e4d53"], "33292e", 4, 8))


@tile
def lit_window(rng):
    y, x = np.mgrid[0:16, 0:16]
    image = palette(np.clip(0.9 - y / 26 + rng.random((16, 16)) * 0.08, 0, 0.999), ["d89a48", "ecb45e", "f8cf7e", "ffe6a4"])
    image[(x < 3) | (x > 12), :3] *= 0.86          # curtains
    image[[0, 7, 15], :, :3] = image[:, [0, 7, 15], :3] = hexcolor("e6e4da")
    return image


# ------------------------------------------------------------------------------------------------
# The skin of the players
# ------------------------------------------------------------------------------------------------

def grain(rng, height, width, color, amount):
    noise = rng.integers(-amount, amount + 1, (height, width, 1))
    return np.clip(np.array(color) + noise, 0, 255)


def humanoid_skin(name, SKIN, HAIR, SHIRT, TROUSERS, SHOES, eyes, iris):
    """64x64: for each body part the six sides of its box unfolded, see EntityRenderer::addBox."""
    rng = np.random.default_rng(1)
    image = np.zeros((64, 64, 4), dtype=np.uint8)

    def paint(x, y, width, height, color, amount=5):
        image[y:y + height, x:x + width, :3] = grain(rng, height, width, color, amount)
        image[y:y + height, x:x + width, 3] = 255

    def box(u, v, width, height, depth, color):
        paint(u + depth, v, 2 * width, depth, color)                                 # top and bottom
        paint(u, v + depth, 2 * (width + depth), height, color)                      # the four sides

    box(0, 0, 8, 8, 8, SKIN)
    paint(8, 0, 8, 8, HAIR, 8)          # top of the head
    paint(0, 8, 32, 3, HAIR, 8)         # hair all around
    paint(24, 8, 8, 6, HAIR, 8)         # and further down at the back
    paint(0, 8, 3, 5, HAIR, 8)
    paint(21, 8, 3, 5, HAIR, 8)
    for x in (9, 13):                   # eyes: white, then the iris
        image[12, x:x + 2, :3] = eyes
    image[12, 10, :3] = image[12, 13, :3] = iris
    image[14, 11:13, :3] = np.array(SKIN) * 0.7

    box(16, 16, 8, 12, 4, SHIRT)
    paint(16, 30, 24, 2, (96, 70, 48), 4)  # belt
    paint(22, 20, 4, 2, SKIN)              # neckline
    for u, v in ((40, 16), (32, 48)):
        box(u, v, 4, 12, 4, SKIN)
        paint(u + 4, v, 4, 4, SHIRT)
        paint(u, v + 4, 16, 5, SHIRT)      # short sleeves
    for u, v in ((0, 16), (16, 48)):
        box(u, v, 4, 12, 4, TROUSERS)
        paint(u, v + 13, 16, 3, SHOES)
        paint(u + 8, v, 4, 4, SHOES)       # soles
    if name == "ghoul":                    # holes in the clothes, a wide dark mouth
        for x, y in rng.integers((0, 16), (56, 64), (70, 2)):
            if image[y, x, 3]:
                image[y, x, :3] = np.array(SKIN) * rng.uniform(0.6, 0.9)
        image[13:16, 10:14, :3] = (28, 20, 22)
    Image.fromarray(image).save(OUT / f"skin_{name}.png")


def grazer_skin():
    """A calm animal with a woolly cream coat, brown patches and a dark face."""
    rng = np.random.default_rng(3)
    image = np.zeros((64, 64, 4), dtype=np.uint8)

    def paint(x, y, width, height, color, amount=6):
        image[y:y + height, x:x + width, :3] = grain(rng, height, width, color, amount)
        image[y:y + height, x:x + width, 3] = 255

    paint(0, 0, 26, 13, (92, 70, 58))              # head, 6x6x7
    paint(7, 0, 12, 7, (226, 212, 186), 9)         # wool on top
    image[9, 7, :3] = image[9, 12, :3] = (240, 236, 226)
    image[9, 8, :3] = image[9, 11, :3] = (24, 18, 18)
    paint(8, 11, 4, 2, (198, 150, 138), 4)         # nose
    paint(0, 14, 52, 26, (226, 212, 186), 12)      # body, 10x10x16
    for _ in range(9):                             # patches
        x, y, w, h = rng.integers(0, 44), rng.integers(14, 34), rng.integers(3, 8), rng.integers(2, 6)
        paint(x, y, w, h, (150, 104, 72), 10)
    paint(28, 0, 12, 12, (92, 70, 58))             # legs, 3x9x3
    paint(28, 10, 12, 2, (44, 36, 36), 3)          # hooves
    Image.fromarray(image).save(OUT / "skin_grazer.png")


def animal_skins():
    """The boxes are those in EntityRenderer.cpp: place in the skin, width, height, depth."""
    def skin(name, seed, boxes, finish):
        rng = np.random.default_rng(seed)
        image = np.zeros((64, 64, 4), dtype=np.uint8)
        def paint(x, y, width, height, color, amount=6):
            image[y:y + height, x:x + width, :3] = grain(rng, height, width, color, amount)
            image[y:y + height, x:x + width, 3] = 255
        for u, v, width, height, depth, color, amount in boxes:
            paint(u, v, 2 * (width + depth), height + depth, color, amount)
        finish(image, paint, rng)
        Image.fromarray(image).save(OUT / f"skin_{name}.png")

    def clucker(image, paint, rng):
        # Eyes on the sides of the head
        image[5, 2, :3] = image[5, 9, :3] = (22, 20, 24)
        for x, y in rng.integers((0, 12), (28, 25), (40, 2)):
            image[y, x, :3] = np.array((176, 120, 74)) + rng.integers(-8, 9)
    skin("clucker", 5, [
        (0, 0, 4, 5, 4, (232, 222, 204), 7), (16, 0, 2, 1, 2, (228, 160, 60), 6), (26, 0, 1, 2, 3, (190, 52, 44), 8),
        (0, 12, 6, 5, 8, (214, 190, 156), 12), (36, 0, 4, 4, 2, (120, 74, 48), 10), (30, 12, 1, 4, 6, (168, 118, 78), 10),
        (50, 0, 1, 4, 1, (222, 158, 66), 6)], clucker)

    def bristler(image, paint, rng):
        for x, eye in ((7, 8), (11, 10)):   # white, then the pupil
            image[8, x, :3] = (226, 214, 190)
            image[8, eye, :3] = (20, 14, 14)
        image[5, 32, :3] = image[5, 33, :3] = (40, 24, 26)  # nostrils
        for x, y in rng.integers((0, 14), (46, 36), (120, 2)):
            image[y, x, :3] = np.array((62, 46, 38)) + rng.integers(-6, 7)
    skin("bristler", 6, [
        (0, 0, 7, 7, 6, (96, 72, 56), 9), (28, 0, 4, 3, 3, (158, 112, 100), 6), (44, 0, 1, 3, 1, (236, 228, 204), 5),
        (0, 14, 9, 8, 14, (104, 78, 60), 10), (0, 40, 2, 2, 12, (46, 34, 32), 8), (48, 0, 3, 6, 3, (66, 48, 42), 7)], bristler)

    def skitter(image, paint, rng):
        for x, y in ((6, 7), (9, 7), (5, 6), (10, 6)):      # four eyes
            image[y, x, :3] = (214, 60, 44)
        for x, y in ((12, 13), (13, 14), (12, 15), (14, 16), (13, 17)):   # marks on its back
            image[y, x, :3] = (150, 60, 44)
            image[y, 26 - x, :3] = (150, 60, 44)
    skin("skitter", 7, [
        (0, 0, 6, 5, 5, (58, 50, 56), 7), (24, 0, 5, 4, 6, (50, 44, 50), 7), (0, 12, 9, 7, 9, (44, 38, 46), 9),
        (0, 30, 11, 1, 1, (72, 60, 62), 8)], skitter)

    def fish(image, paint, rng):
        image[8:10, 0:20, :3] = np.clip(image[8:10, 0:20, :3].astype(int) + 12, 0, 255)
        image[11:12, 0:20, :3] = (222, 224, 214)            # a light belly
        image[9, 7, :3] = image[9, 10, :3] = (18, 18, 22)   # eyes
        image[8:12, 3, :3] = image[8:12, 14, :3] = (226, 122, 62)
    skin("fish", 8, [(0, 0, 2, 4, 8, (92, 142, 162), 10), (20, 0, 1, 2, 4, (226, 122, 62), 8), (20, 6, 1, 4, 3, (226, 122, 62), 8)], fish)


def main():
    animal_skins()
    humanoid_skin("player", (222, 172, 134), (92, 54, 38), (54, 118, 122), (62, 66, 92), (48, 42, 46), (240, 240, 236), (52, 78, 110))
    humanoid_skin("ghoul", (134, 146, 128), (58, 62, 58), (78, 66, 60), (52, 50, 58), (38, 34, 34), (212, 196, 120), (120, 24, 20))
    humanoid_skin("settler", (196, 150, 116), (146, 120, 86), (128, 72, 52), (86, 74, 56), (58, 44, 36), (240, 240, 236), (70, 92, 60))
    grazer_skin()
    # The Watcher has no face, the Lamplighter only two dull points where eyes would be.
    dark = (20, 19, 23)
    humanoid_skin("watcher", dark, dark, (24, 23, 28), dark, dark, dark, dark)
    humanoid_skin("lamplighter", (58, 54, 48), (30, 28, 28), (38, 35, 34), (32, 30, 31), (24, 22, 23), (58, 54, 48), (214, 178, 96))
    folder = OUT / "tiles"
    folder.mkdir(exist_ok=True)
    listed = set(re.findall(r"\bX\((\w+)\)", (ROOT / "core/include/Textures.hpp").read_text())) - {"name"}
    if listed != set(TILES):
        sys.exit(f"Textures.hpp and this script differ. Not drawn: {sorted(listed - set(TILES))}, not listed: {sorted(set(TILES) - listed)}")
    images = {}
    for name in sorted(TILES):
        images[name] = Image.fromarray(np.clip(TILES[name](), 0, 255).astype(np.uint8))
        images[name].save(folder / f"{name}.png", optimize=True)
    if "--sheet" in sys.argv:
        columns, size = 14, 88
        sheet = Image.new("RGB", (columns * size, (len(images) + columns - 1) // columns * size), (70, 78, 90))
        for i, name in enumerate(images):
            big = images[name].resize((80, 80), 0)
            sheet.paste(big.convert("RGB"), (i % columns * size + 4, i // columns * size + 4), big.getchannel("A").point(lambda a: 255 if a > 100 else 0))
        sheet.save(sys.argv[sys.argv.index("--sheet") + 1])
    print(len(images), "tiles written to", folder)


if __name__ == "__main__":
    main()
