#!/usr/bin/env python3
"""Compares the screenshots of two test runs: tools/compare_images.py <before> <after>

Prints how many pixels changed noticeably. For steps that must not change the picture."""
import pathlib
import sys

import numpy as np
from PIL import Image

before, after = map(pathlib.Path, sys.argv[1:3])
worst = 0.0
for path in sorted(before.glob("*.png")):
    if not (after / path.name).exists():
        print(f"{path.name}: missing")
        worst = 100.0
        continue
    a, b = (np.asarray(Image.open(p).convert("RGB"), dtype=int) for p in (path, after / path.name))
    changed = 100.0 * (np.abs(a - b).max(axis=2) > 24).mean()
    worst = max(worst, changed)
    print(f"{path.name}: {changed:.2f}% of the pixels changed")
sys.exit(1 if worst > 1.0 else 0)
