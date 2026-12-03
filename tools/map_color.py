"""Цветной рендер карты: тайлы 16x16 из w?spr.dat + палитра по типу местности.

Формат тайла (по SQROUT, ветка ZX):
  байты 0..15  — левые 8 пикселей, строки 0..15
  байты 16..31 — правые 8 пикселей, строки 0..15
Номер тайла = байт карты без бита 7 (GSADR).

Цвета взяты с игрового экрана (screens/map.png): классическая палитра ZX.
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
OUT = _repo("port", "assets", "art", "maps_color")

# палитра Spectrum, снятая с игрового экрана
BLACK = (0, 0, 0)
WHITE = (205, 205, 205)
YELLOW = (205, 205, 0)
GREEN = (0, 205, 0)
BLUE = (0, 0, 205)
RED = (205, 0, 0)
MAGENTA = (205, 0, 205)
CYAN = (0, 205, 205)
BROWN = (140, 90, 40)
OLIVE = (120, 120, 40)

# здания: красный по светлому — как дома на игровом экране map.png
BUILDING = (RED, WHITE)

# тип местности (значение >> 3, 16 групп по 8) -> (чернила, бумага)
# подобрано по структуре карты: грунт, дороги, вода, лес, горы, кайма, здания
KIND_COLORS = {
    0: (BLACK, WHITE),      # равнина / дороги
    1: (BLACK, WHITE),
    2: (BLACK, GREEN),      # трава
    3: (BLACK, OLIVE),      # поле
    4: (MAGENTA, WHITE),    # тропы
    5: (BLACK, BROWN),      # горы, каменистый грунт
    6: (GREEN, BLACK),      # лес
    7: (OLIVE, BROWN),      # предгорья
    8: (BLUE, BLACK),       # вода
    9: (WHITE, WHITE),      # ровная поверхность
    10: (YELLOW, BLACK),    # кайма
    11: (RED, WHITE),       # здания
    12: (RED, WHITE),
    13: (CYAN, WHITE),      # строительство
    14: (YELLOW, BLACK),
    15: (YELLOW, BLACK),
}


def load_tiles(path):
    raw = open(path, "rb").read()
    tiles = []
    for n in range(len(raw) // 32):
        s = raw[n * 32:(n + 1) * 32]
        img = np.zeros((16, 16), dtype=bool)
        for y in range(16):
            left, right = s[y], s[16 + y]
            for bit in range(8):
                img[y, bit] = bool(left & (0x80 >> bit))
                img[y, 8 + bit] = bool(right & (0x80 >> bit))
        tiles.append(img)
    return tiles


def colors_for(value):
    v = value & 0x7F
    # здания: центр (78..107, 108..112) и края (120..127) — один цвет
    if 78 <= v <= 127:
        return BUILDING
    kind = v >> 3
    return KIND_COLORS.get(kind, (WHITE, BLACK))


# таблица GSAT из GSADR: смещение от клетки-края здания к его центру
GSAT = (1, 65, 64, 63, -1, -65, -64, -63)


def tile_index(raw, i):
    """Номер тайла для клетки карты с учётом зданий.

    По GSADR: клетки 120..127 — маркеры края здания; они находят центр по
    GSAT и берут тайл из диапазона 128+ (стены 3x3) или 368+ (2x2).

    Центр дома (78..107) рисуется обычным путём — тайлом с тем же номером:
    в этом диапазоне лежат готовые фасады зданий (крыша, окна, дверь),
    поэтому постройка складывается в целый дом.
    """
    v = raw[i] & 0x7F
    if 120 <= v <= 127:
        pos = v - 120
        j = i + GSAT[pos]
        if 0 <= j < len(raw):
            center = raw[j] & 0x7F
            if 78 <= center <= 107:
                return 128 + (center - 78) * 8 + pos
            if 108 <= center <= 112:
                return 368 + (center - 108) * 3 + pos
        return v
    return v


def main():
    maps = sys.argv[1:] or ["w101_s4.map"]
    tiles = load_tiles(os.path.join(GAME, "data", "w2spr.dat"))
    print(f"тайлов: {len(tiles)}")

    os.makedirs(OUT, exist_ok=True)
    for name in maps:
        raw = open(os.path.join(GAME, "map", name), "rb").read()
        if len(raw) != 64 * 64:
            print(f"  {name}: неверный размер")
            continue
        canvas = np.zeros((64 * 16, 64 * 16, 3), dtype=np.uint8)
        for cy in range(64):
            for cx in range(64):
                i = cy * 64 + cx
                idx = tile_index(raw, i)
                ink, paper = colors_for(raw[i])
                mask = tiles[idx] if idx < len(tiles) else np.zeros((16, 16), bool)
                block = np.where(mask[..., None], np.array(ink, np.uint8), np.array(paper, np.uint8))
                canvas[cy * 16:(cy + 1) * 16, cx * 16:(cx + 1) * 16] = block

        out = os.path.join(OUT, os.path.splitext(name)[0] + ".png")
        Image.fromarray(canvas).save(out)
        print(f"  {name} -> {out}")


if __name__ == "__main__":
    main()
