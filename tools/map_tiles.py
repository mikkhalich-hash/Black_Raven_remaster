"""Отрисовка карты настоящими тайлами по таблице MPsign из wmap.asm.

MPsign — таблица перевода байта карты в номер тайла (DEFB/DEFS).
Тайлсет — images/W?LAND.TIF, сетка 16x16.
"""

import os
import re
import sys

import numpy as np
from PIL import Image


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


GAME = _repo("br_port", "src", "release", "nedogame")
OUT = _repo("port", "assets", "art", "maps_tiles")
TILE = 16
SHEET_COLS = 16


def parse_mpign(path):
    """Собирает таблицу из директив DEFB/DEFS между MPsign и MP_LEN."""
    lines = open(path, "rb").read().decode("cp866", "replace").splitlines()
    start = next(i for i, l in enumerate(lines) if l.startswith("MPsign"))
    end = next(i for i, l in enumerate(lines) if l.startswith("MP_LEN"))
    table = []
    for line in lines[start + 1:end]:
        s = line.split(";")[0].strip()
        if not s:
            continue
        m = re.match(r"(?i)DEFB\s+(.+)", s)
        if m:
            for tok in m.group(1).split(","):
                tok = tok.strip()
                if not tok:
                    continue
                try:
                    table.append(int(tok, 0) & 0xFF)
                except ValueError:
                    pass
            continue
        m = re.match(r"(?i)DEFS\s+(\d+)\s*,\s*(\S+)", s)
        if m:
            count = int(m.group(1))
            val = int(m.group(2), 0) & 0xFF
            table.extend([val] * count)
    return table


def load_tileset(path, tile, cols):
    im = Image.open(path).convert("L")
    arr = np.array(im)
    h, w = arr.shape
    rows = h // tile
    tiles = []
    for ty in range(rows):
        for tx in range(cols):
            tiles.append(arr[ty * tile:(ty + 1) * tile, tx * tile:(tx + 1) * tile])
    return tiles


def main():
    table = parse_mpign(os.path.join(GAME, "wmap.asm"))
    print(f"MPsign: {len(table)} записей")
    print(f"  значения: {sorted(set(table))}")

    os.makedirs(OUT, exist_ok=True)
    maps = sorted(f for f in os.listdir(os.path.join(GAME, "map")) if f.endswith(".map"))
    tilesets = {i: load_tileset(os.path.join(GAME, "images", f"W{i}LAND.TIF"), TILE, SHEET_COLS)
                for i in (1, 2, 3, 4) if os.path.exists(os.path.join(GAME, "images", f"W{i}LAND.TIF"))}

    rendered = 0
    for name in maps:
        raw = open(os.path.join(GAME, "map", name), "rb").read()
        if len(raw) != 64 * 64:
            continue
        # тема уровня: судя по имени wNNN_sX, номер здесь не всегда совпадает — берём W1
        tiles = tilesets.get(1)
        if not tiles:
            continue
        img = Image.new("L", (64 * TILE, 64 * TILE), 40)
        for cy in range(64):
            for cx in range(64):
                v = raw[cy * 64 + cx]
                idx = table[v] if v < len(table) else 0
                if idx >= len(tiles):
                    continue
                tile = tiles[idx]
                img.paste(Image.fromarray(tile), (cx * TILE, cy * TILE))
        out = os.path.join(OUT, os.path.splitext(name)[0] + ".png")
        img.save(out)
        rendered += 1
        if rendered == 1:
            print(f"первый уровень: {name}")
    print(f"отрисовано карт: {rendered} -> {OUT}")


if __name__ == "__main__":
    main()
