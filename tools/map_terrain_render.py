"""Цветной рендер карты по настоящей таблице типов тайлов.

Источник смысла тайлов — tiles_semantics.json (из WLAND.CPP).
Битмап тайла — data/w?spr.dat (32 байта, колоночная раскладка, инверсия ^255).
"""

import json
import os
import sys

import numpy as np
from PIL import Image


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


GAME = _repo("br_port", "src", "release", "nedogame")
DATA = _repo("port", "assets", "data")
OUT = _repo("port", "assets", "art", "maps_terrain")
TILE = 16
GSAT = (1, 65, 64, 63, -1, -65, -64, -63)

# цвета: (чернила, бумага) по типу местности
COLORS = {
    "border":        ((0x40, 0x40, 0x40), (0xCD, 0xCD, 0xCD)),
    "grass":         ((0x00, 0x50, 0x00), (0x00, 0xCD, 0x00)),
    "stone":         ((0x60, 0x60, 0x60), (0xB0, 0xB0, 0xA8)),
    "stump":         ((0x50, 0x30, 0x00), (0x00, 0x9A, 0x00)),
    "path_human":    ((0x8B, 0x6A, 0x30), (0xD8, 0xC0, 0x84)),
    "path_kungi":    ((0x60, 0x40, 0x20), (0xA0, 0x80, 0x50)),
    "trail":         ((0x70, 0x58, 0x30), (0xC8, 0xB0, 0x78)),
    "ashes":         ((0x30, 0x30, 0x30), (0x80, 0x80, 0x78)),
    "shore_corner":  ((0x00, 0x00, 0x60), (0x00, 0xCD, 0x00)),
    "bridge1":       ((0x50, 0x30, 0x10), (0xA8, 0x78, 0x40)),
    "bridge2":       ((0x40, 0x28, 0x0C), (0x90, 0x64, 0x34)),
    "unused":        ((0x00, 0x00, 0x00), (0x00, 0xCD, 0x00)),
    "fence_bottom":  ((0x40, 0x30, 0x10), (0x00, 0xCD, 0x00)),
    "shore_straight":((0x00, 0x00, 0x60), (0x00, 0xCD, 0x00)),
    "water":         ((0x00, 0x00, 0x60), (0x00, 0x00, 0xCD)),
    "shore_block":   ((0x00, 0x00, 0x50), (0x00, 0x00, 0x90)),
    "forest":        ((0x00, 0x30, 0x00), (0x00, 0x70, 0x00)),
    "fence":         ((0x50, 0x38, 0x14), (0x00, 0xCD, 0x00)),
    "fence_broken":  ((0x50, 0x38, 0x14), (0x00, 0xCD, 0x00)),
    "mine":          ((0x80, 0x80, 0x80), (0x30, 0x30, 0x30)),
    "site3":         ((0xCD, 0xCD, 0x00), (0x60, 0x50, 0x30)),
    "build_human":   ((0xCD, 0xCD, 0x00), (0x70, 0x60, 0x40)),
    "building_human":((0xCD, 0x00, 0x00), (0xCD, 0xCD, 0xCD)),
    "build_kungi":   ((0xCD, 0xCD, 0x00), (0x40, 0x30, 0x20)),
    "building_kungi":((0x60, 0x00, 0x00), (0xC0, 0xA0, 0x80)),
    "site2":         ((0xCD, 0xCD, 0x00), (0x60, 0x50, 0x30)),
    "build_hut":     ((0xCD, 0xCD, 0x00), (0x60, 0x50, 0x30)),
    "hut":           ((0x60, 0x20, 0x00), (0xC0, 0x90, 0x50)),
    "build_shack":   ((0xCD, 0xCD, 0x00), (0x60, 0x50, 0x30)),
    "shack":         ((0x40, 0x20, 0x00), (0xA0, 0x70, 0x40)),
    "water_anim":    ((0x00, 0x00, 0x60), (0x00, 0x00, 0xCD)),
    "ext3":          ((0xCD, 0x00, 0x00), (0xCD, 0xCD, 0xCD)),
    "ext2":          ((0xCD, 0x00, 0x00), (0xCD, 0xCD, 0xCD)),
    "invisible":     ((0x10, 0x10, 0x10), (0x20, 0x20, 0x20)),
}


def load_semantics():
    path = os.path.join(DATA, "tiles_semantics.json")
    data = json.load(open(path, encoding="utf-8"))
    kind = {}
    for r in data["ranges"]:
        for v in range(r["from"], r["to"] + 1):
            kind[v] = r["kind"]
    return kind


def load_tiles(path):
    raw = open(path, "rb").read()
    tiles = []
    for n in range(len(raw) // 32):
        s = raw[n * 32:(n + 1) * 32]
        img = np.zeros((16, 16), dtype=bool)
        for y in range(16):
            for bit in range(8):
                img[y, bit] = bool(s[y] & (0x80 >> bit))
                img[y, 8 + bit] = bool(s[16 + y] & (0x80 >> bit))
        tiles.append(img)
    return tiles


def tile_index(raw, i):
    v = raw[i] & 0x7F
    if 120 <= v <= 127:
        pos = v - 120
        j = i + GSAT[pos]
        if 0 <= j < len(raw):
            c = raw[j] & 0x7F
            if 78 <= c <= 107:
                return 128 + (c - 78) * 8 + pos
            if 108 <= c <= 112:
                return 368 + (c - 108) * 3 + pos
    return v


def main():
    kind = load_semantics()
    tiles = load_tiles(os.path.join(GAME, "data", "w2spr.dat"))
    os.makedirs(OUT, exist_ok=True)

    maps = sys.argv[1:] or ["w101_s4.map"]
    for name in maps:
        raw = open(os.path.join(GAME, "map", name), "rb").read()
        size = int(len(raw) ** 0.5)
        canvas = np.zeros((size * TILE, size * TILE, 3), dtype=np.uint8)
        stats = {}
        for cy in range(size):
            for cx in range(size):
                i = cy * size + cx
                v = raw[i] & 0x7F
                idx = tile_index(raw, i)
                k = kind.get(idx, "grass")
                ink, paper = COLORS.get(k, COLORS["grass"])
                stats[k] = stats.get(k, 0) + 1
                mask = tiles[idx] if idx < len(tiles) else np.zeros((16, 16), bool)
                block = np.where(mask[..., None], np.array(ink, np.uint8),
                                 np.array(paper, np.uint8))
                canvas[cy * TILE:(cy + 1) * TILE, cx * TILE:(cx + 1) * TILE] = block
        out = os.path.join(OUT, os.path.splitext(name)[0] + ".png")
        Image.fromarray(canvas).save(out)
        top = sorted(stats.items(), key=lambda t: -t[1])[:6]
        print(f"{name}: {out}")
        print("   " + ", ".join(f"{k}:{n}" for k, n in top))


if __name__ == "__main__":
    main()
