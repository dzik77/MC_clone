#!/usr/bin/env python3
"""Draws the game's own textures: tools/make_textures.py

Everything is original pixel art, drawn by this script. Same script, same pictures."""
import pathlib

import numpy as np
from PIL import Image

OUT = pathlib.Path(__file__).resolve().parent.parent / "client" / "textures"


def grain(rng, height, width, color, amount):
    """A flat colour with a little noise."""
    noise = rng.integers(-amount, amount + 1, (height, width, 1))
    return np.clip(np.array(color) + noise, 0, 255)


def player_skin():
    """64x64: for each body part the six sides of its box unfolded, see EntityRenderer::addBox."""
    rng = np.random.default_rng(1)
    image = np.zeros((64, 64, 4), dtype=np.uint8)
    SKIN, HAIR, SHIRT, TROUSERS, SHOES = (222, 172, 134), (92, 54, 38), (54, 118, 122), (62, 66, 92), (48, 42, 46)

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
        image[12, x:x + 2, :3] = (240, 240, 236)
    image[12, 10, :3] = image[12, 13, :3] = (52, 78, 110)
    image[14, 11:13, :3] = (168, 112, 88)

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
    Image.fromarray(image).save(OUT / "skin_player.png")


if __name__ == "__main__":
    player_skin()
    print("textures written to", OUT)
