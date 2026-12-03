"""Цветная карта из оригинального листа W*LAND.png.

Лист — каталог: сверху тайлы местности (строки 0..7), затем подписи,
дальше здания блоками 3x3. Индекс тайла совпадает с позицией только для
местности, поэтому здания берём из каталога: центр блока 3x3 совпадает
с тайлом-фасадом (78..112), по нему и находим нужный блок.
"""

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
SHEETS = _repo("port", "assets", "art", "sprites")
OUT = _repo("port", "assets", "art", "maps_color")

GSAT = (1, 65, 64, 63, -1, -65, -64, -63)
TILE = 16


def load_tile_bits(path):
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


def find_catalog_blocks(sheet, tiles):
    """Ищем блоки 3x3 в каталоге и сопоставляем их центры с типами зданий."""
    arr = np.array(sheet.convert("RGB"))
    h, w, _ = arr.shape
    mapping = {}
    for by in range(12 * TILE, h - 2 * TILE, 3 * TILE):
        for bx in range(0, w - 2 * TILE, 3 * TILE):
            block = arr[by:by + 3 * TILE, bx:bx + 3 * TILE]
            center = block[TILE:2 * TILE, TILE:2 * TILE]
            cols = center.reshape(-1, 3)
            vals, counts = np.unique(cols, axis=0, return_counts=True)
            bg = vals[np.argmax(counts)]
            mask_c = np.any(center != bg, axis=2)
            if mask_c.sum() < 20:
                continue
            best, score = None, 10 ** 9
            for t in range(78, 113):
                diff = np.sum(tiles[t] != mask_c)
                if diff < score:
                    best, score = t, diff
            if score <= 40 and best not in mapping:
                mapping[best] = (bx, by)
    return mapping


def render(map_path, sheet, mapping, tiles):
    raw = open(map_path, "rb").read()
    img = sheet.copy().convert("RGB")
    canvas = Image.new("RGB", (64 * TILE, 64 * TILE), (0, 0, 0))
    for cy in range(64):
        for cx in range(64):
            i = cy * 64 + cx
            v = raw[i] & 0x7F
            if 78 <= v <= 112 and v in mapping:
                continue  # здание нарисуем блоком целиком
            idx = tile_index(raw, i)
            sx, sy = (idx % 16) * TILE, (idx // 16) * TILE
            if sy + TILE <= img.height:
                canvas.paste(img.crop((sx, sy, sx + TILE, sy + TILE)), (cx * TILE, cy * TILE))
    # здания поверх
    for cy in range(64):
        for cx in range(64):
            i = cy * 64 + cx
            v = raw[i] & 0x7F
            if 78 <= v <= 112 and v in mapping:
                sx, sy = mapping[v]
                canvas.paste(img.crop((sx, sy, sx + 3 * TILE, sy + 3 * TILE)),
                             ((cx - 1) * TILE, (cy - 1) * TILE))
    return canvas


def main():
    theme = sys.argv[1] if len(sys.argv) > 1 else "1"
    maps = sys.argv[2:] or ["w101_s4.map"]
    sheet = Image.open(os.path.join(SHEETS, f"W{theme}LAND.png"))
    tiles = load_tile_bits(os.path.join(GAME, "data", "w2spr.dat"))
    mapping = find_catalog_blocks(sheet, tiles)
    print(f"тем {theme}: сопоставлено зданий {len(mapping)}: "
          f"{sorted(mapping)[:12]}{'...' if len(mapping) > 12 else ''}")
    os.makedirs(OUT, exist_ok=True)
    for name in maps:
        canvas = render(os.path.join(GAME, "map", name), sheet, mapping, tiles)
        out = os.path.join(OUT, "full_" + os.path.splitext(name)[0] + ".png")
        canvas.save(out)
        print(f"  {name} -> {out}")


if __name__ == "__main__":
    main()
