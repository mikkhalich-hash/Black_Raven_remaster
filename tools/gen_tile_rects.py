#!/usr/bin/env python3
"""Координаты тайлов в исходном листе W?LAND (256x576).

Раньше sprites/tiles/w?land.png был перепакован в 16x24, и номер тайла
совпадал с позицией в сетке. Теперь там лежит исходный лист 16x36, как в
art/objects. Поэтому номер тайла -> прямоугольник берётся из W?LAND.dat и
рамок зданий.

Результат: assets/data/tile_rects.json
"""
from __future__ import annotations

import argparse
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "assets")
SRC = os.path.join(os.path.dirname(ROOT), "br_port", "src", "release",
                   "nedogame", "images")
OUT = os.path.join(ASSETS, "data", "tile_rects.json")
TILE = 16
TILES = 384


def load_map(path: str) -> list[list[int]]:
    rows: list[list[int]] = []
    for line in open(path, encoding="utf-8", errors="replace"):
        line = line.strip()
        if not line or line.startswith(";") or line.startswith("land="):
            continue
        rows.append([int(x) for x in re.findall(r"-?\d+", line)])
    if len(rows) != 36:
        raise ValueError(f"{path}: ждали 36 строк")
    return rows


def build(name: str) -> list:
    rows = load_map(os.path.join(SRC, name + "LAND.dat"))
    rects: list = [None] * TILES
    for i, row in enumerate(rows):
        y = i if i < 10 else i - 1
        for x, n in enumerate(row):
            # 2x2-здания на листе на один тайл ниже 3x3.
            yy = i if (i >= 10 and x >= 12 and i in (12, 13, 24, 25)) else y
            if 0 <= n < TILES:
                rects[n] = [x * TILE, yy * TILE, TILE, TILE]

    # Вода: кадры 113..127 на исходном листе лежат на 16 px ниже, чем
    # получается из W?LAND.dat (строки 10/11 — это уже кадры анимации).
    # Без сдвига вместо воды рисовались сплошные зелёные/белые квадраты.
    for n in range(113, 128):
        if rects[n]:
            rects[n] = [rects[n][0], rects[n][1] + TILE, TILE, TILE]

    # Рамки зданий: они важнее «сырой» карты .dat.
    frames_path = os.path.join(ASSETS, "data", "building_frames.json")
    if os.path.exists(frames_path):
        frames = json.load(open(frames_path, encoding="utf-8"))["sets"].get(
            name.lower() + "land", {}).get("frames", {})
        for fr in frames.values():
            x, y, size = int(fr["x"]), int(fr["y"]) + 1, int(fr["size"])
            for row, cells in enumerate(fr["tiles"]):
                for col, n in enumerate(cells):
                    if 0 <= n < TILES:
                        rects[n] = [(x + col) * TILE, (y + row) * TILE,
                                    TILE, TILE]
    if name == "W3":
        # W3LAND.dat в донорском архиве использует поверхностную раскладку
        # строк/воды. Оригинал (W3SPR.DAT -> W3LAND.TIF, таблица L2S1)
        # строится без сдвига строк и без водного сдвига +16. Без этой
        # поправки 88..112 указывали на подписи/дома, а 113..127 — на
        # соседние строки (см. tile_sources_W3.json в разборе).
        if rects[5]:
            rects[5] = [rects[5][0], rects[5][1] + TILE, TILE, TILE]
        for n in range(88, 113):
            if rects[n]:
                rects[n] = [rects[n][0], rects[n][1] + TILE, TILE, TILE]
        for n in range(113, 128):
            if rects[n]:
                rects[n] = [rects[n][0], rects[n][1] - TILE, TILE, TILE]
        rects[62] = None
        rects[383] = [0, TILE, TILE, TILE]
        rects[384] = None
    return rects


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    out = {"version": 1, "tile": TILE,
           "note": "rect = [x,y,w,h] в sprites/tiles/<set>.png; null — нет",
           "sets": {}}
    for name in ("W1", "W2", "W3", "W4"):
        rects = build(name)
        out["sets"][name.lower() + "land"] = {
            "atlas": "sprites/tiles/" + name.lower() + "land.png",
            "rects": rects,
        }
        print(name, "нет координат:", sum(1 for r in rects if not r))
    if args.check:
        return 0
    with open(OUT, "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, indent=1)
    print(os.path.relpath(OUT, ROOT))
    return 0


if __name__ == "__main__":
    sys.exit(main())
