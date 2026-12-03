"""Сопоставление тайлов листа W*LAND.png с индексами из w?spr.dat по маске.

Порядок тайлов в листе не совпадает с порядком в спрайтовых данных, поэтому
номер определяется не позицией, а совпадением битового рисунка: для каждой
клетки листа берём маску (пиксели, отличные от фона) и ищем ближайший тайл.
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
TILE = 16
GSAT = (1, 65, 64, 63, -1, -65, -64, -63)


def load_tiles(path):
    raw = open(path, "rb").read()
    out = []
    for n in range(len(raw) // 32):
        s = raw[n * 32:(n + 1) * 32]
        img = np.zeros((16, 16), dtype=bool)
        for y in range(16):
            for bit in range(8):
                img[y, bit] = bool(s[y] & (0x80 >> bit))
                img[y, 8 + bit] = bool(s[16 + y] & (0x80 >> bit))
        out.append(img)
    return np.array(out)


def sheet_masks(sheet):
    arr = np.array(sheet.convert("RGB"))
    h, w, _ = arr.shape
    cols_all = arr.reshape(-1, 3)
    vals, counts = np.unique(cols_all, axis=0, return_counts=True)
    bg = vals[np.argmax(counts)]          # единый фон листа (трава)
    masks = {}
    for gy in range(h // TILE):
        for gx in range(w // TILE):
            blk = arr[gy * TILE:(gy + 1) * TILE, gx * TILE:(gx + 1) * TILE]
            masks[(gx, gy)] = np.any(blk != bg, axis=2)
    return masks


def build_mapping(tiles, masks, limit=60):
    """sheet (x,y) -> sprite index, по минимальному расхождению масок."""
    mapping = {}
    for key, mask in masks.items():
        area = int(mask.sum())
        if area < 24 or area > 240:      # почти пустые и почти сплошные пропускаем
            continue
        diff = np.sum(tiles != mask[None, :, :], axis=(1, 2))
        idx = int(np.argmin(diff))
        if diff[idx] <= limit:
            mapping[key] = (idx, int(diff[idx]))
    return mapping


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
    theme = sys.argv[1] if len(sys.argv) > 1 else "1"
    maps = sys.argv[2:] or ["w101_s4.map"]
    sheet = Image.open(os.path.join(SHEETS, f"W{theme}LAND.png")).convert("RGB")
    tiles = load_tiles(os.path.join(GAME, "data", "w2spr.dat"))
    masks = sheet_masks(sheet)
    mapping = build_mapping(tiles, masks)

    # обратное соответствие: индекс спрайта -> клетка листа (лучшее совпадение)
    best = {}
    for (x, y), (idx, diff) in mapping.items():
        if idx not in best or diff < best[idx][2]:
            best[idx] = (x, y, diff)
    print(f"тем {theme}: клеток листа сопоставлено {len(mapping)}, "
          f"уникальных тайлов {len(best)}")
    missing = [t for t in range(0, 130) if t not in best]
    print(f"  без соответствия среди 0..129: {missing[:20]}")

    os.makedirs(OUT, exist_ok=True)
    arr = np.array(sheet)
    # цвет «плоских» клеток: самый частый цвет листа (трава)
    flat_cols = [arr[y * TILE:(y + 1) * TILE, x * TILE:(x + 1) * TILE].reshape(-1, 3)
                 for (x, y), m in masks.items() if int(m.sum()) < 24]
    if flat_cols:
        allc = np.concatenate(flat_cols, axis=0)
        vals, counts = np.unique(allc, axis=0, return_counts=True)
        FLAT = vals[np.argmax(counts)]
    else:
        FLAT = np.array([0, 160, 0], dtype=np.uint8)

    for name in maps:
        raw = open(os.path.join(GAME, "map", name), "rb").read()
        canvas = np.zeros((64 * TILE, 64 * TILE, 3), dtype=np.uint8)
        canvas[:, :] = FLAT
        used = set()
        for cy in range(64):
            for cx in range(64):
                i = cy * 64 + cx
                idx = tile_index(raw, i)
                used.add(idx)
                if idx in best:
                    x, y, _ = best[idx]
                    block = arr[y * TILE:(y + 1) * TILE, x * TILE:(x + 1) * TILE]
                    canvas[cy * TILE:(cy + 1) * TILE, cx * TILE:(cx + 1) * TILE] = block
        out = os.path.join(OUT, "sheet_" + os.path.splitext(name)[0] + ".png")
        Image.fromarray(canvas).save(out)
        miss = sorted(t for t in used if t not in best)
        print(f"  {name}: использовано {len(used)} тайлов, залито фоном {len(miss)}: {miss[:10]}")


if __name__ == "__main__":
    main()
