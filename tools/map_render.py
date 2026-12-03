"""Отрисовка карт Black Raven (map/*.map, 64x64 байт) в PNG."""

import glob
import os
import sys

from PIL import Image


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


GAME = _repo("br_port", "src", "release", "nedogame")
OUT = _repo("port", "assets", "art", "maps")
SIZE = 64
SCALE = 8


def color_for(v):
    if v == 0:
        return (10, 10, 14)          # пустота
    if v == 1:
        return (34, 60, 34)          # трава
    if v == 2:
        return (20, 40, 70)          # вода
    # остальные — по кругу, различимые оттенки
    palette = [
        (120, 100, 60), (150, 130, 80), (90, 80, 50), (60, 60, 66),
        (170, 170, 180), (110, 60, 40), (200, 160, 90), (80, 110, 70),
        (140, 40, 40), (60, 90, 140), (190, 190, 120), (100, 100, 100),
    ]
    return palette[v % len(palette)]


def render(path, out_path):
    raw = open(path, "rb").read()
    if len(raw) != SIZE * SIZE:
        return None
    img = Image.new("RGB", (SIZE * SCALE, SIZE * SCALE), (0, 0, 0))
    px = img.load()
    for y in range(SIZE):
        for x in range(SIZE):
            c = color_for(raw[y * SIZE + x])
            for dy in range(SCALE):
                for dx in range(SCALE):
                    px[x * SCALE + dx, y * SCALE + dy] = c
    img.save(out_path)
    return len(raw)


def main():
    os.makedirs(OUT, exist_ok=True)
    maps = sorted(glob.glob(os.path.join(GAME, "map", "*.map")))
    n = 0
    for m in maps:
        name = os.path.splitext(os.path.basename(m))[0]
        out = os.path.join(OUT, name + ".png")
        if render(m, out):
            n += 1
    print(f"отрисовано карт: {n} -> {OUT}")


if __name__ == "__main__":
    main()
