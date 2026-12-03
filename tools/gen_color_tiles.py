#!/usr/bin/env python3
"""Копирует исходные W?LAND-листы в игровые sprites/tiles без перепаковки.

Раньше здесь собирался атлас 16×24. Теперь формат — как в
assets/art/objects: 256×576, объекты/здания целиком. Файлы копируются
байт в байт; координаты тайлов лежат в tile_rects.json.

Порядок:
    python tools/gen_objects_atlas.py   # art/objects/*.png
    python tools/gen_color_tiles.py     # копия в sprites/tiles
    python tools/gen_tile_rects.py      # tile_rects.json
    python tools/gen_tile_catalog.py    # каталог с rect
"""
from __future__ import annotations

import argparse
import os
import shutil
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "assets", "art", "objects")
OUT = os.path.join(ROOT, "assets", "sprites", "tiles")
NAMES = ("w1land", "w2land", "w3land", "w4land")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    for name in NAMES:
        src = os.path.join(SRC, name + ".png")
        dst = os.path.join(OUT, name + ".png")
        if not os.path.exists(src):
            print(f"нет {src}")
            return 1
        if args.check:
            if not os.path.exists(dst):
                print(f"нет {dst}")
                return 1
            if open(src, "rb").read() != open(dst, "rb").read():
                print(f"{dst} отличается от {src}")
                return 1
            continue
        shutil.copyfile(src, dst)
        print(f"{os.path.relpath(dst, ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
