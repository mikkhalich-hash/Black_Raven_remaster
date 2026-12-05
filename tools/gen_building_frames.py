#!/usr/bin/env python3
"""Рамки зданий: центр -> 9 (или 4) цветных тайлов из W?LAND.bmp.

Здание на карте хранится как центр 78..112 и общие края 120..127.
Цветной лист содержит отдельный рисунок для каждого здания; его края
лежат в тайлах 128..367 (3x3) и 368..382 (2x2). Скрипт берёт блоки
зданий с листа W?LAND.bmp по координатам и записывает для каждого
центрального тайла номера его цветных тайлов.

Источник координат — black_raven_full_atlas.md (разделы 2 и 3).

Результат: assets/data/building_frames.json
"""
from __future__ import annotations

import argparse
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(os.path.dirname(ROOT), "br_port", "src", "release",
                   "nedogame", "images")
OUT = os.path.join(ROOT, "assets", "data", "building_frames.json")
TILE = 16

# (имя, x, y, размер) — координаты в тайлах 16x16 на W?LAND.bmp.
BLOCKS = [
    # готовые здания
    ("farm_house", 0, 11, 3), ("storehouse", 3, 11, 3),
    ("barracks", 6, 11, 3), ("castle", 9, 11, 3),
    ("small_house", 12, 11, 2), ("round_hut", 14, 11, 2),
    ("watchtower", 0, 14, 3), ("blacksmith", 3, 14, 3),
    ("church", 6, 14, 3), ("magic_tree", 9, 14, 3),
    ("raven_shrine", 12, 14, 3),
    ("skull_lair", 0, 17, 3), ("red_tower", 3, 17, 3),
    ("citadel", 6, 17, 3), ("brown_dome", 9, 17, 3),
    ("cone_towers", 12, 17, 3),
    ("granaries", 0, 20, 3), ("smelters", 3, 20, 3),
    ("sun_temple", 6, 20, 3),
    # строительство
    ("build_farm", 0, 23, 3), ("build_storehouse", 3, 23, 3),
    ("build_barracks", 6, 23, 3), ("build_castle", 9, 23, 3),
    ("build_small_house", 12, 23, 2), ("build_round_hut", 14, 23, 2),
    ("build_watchtower", 0, 26, 3), ("build_blacksmith", 3, 26, 3),
    ("build_church", 6, 26, 3), ("build_magic_tree", 9, 26, 3),
    ("build_raven_shrine", 12, 26, 3),
    ("build_skull_lair", 0, 29, 3), ("build_red_tower", 3, 29, 3),
    ("build_citadel", 6, 29, 3), ("build_brown_dome", 9, 29, 3),
    ("build_cone_towers", 12, 29, 3),
    ("build_granaries", 0, 32, 3), ("build_smelters", 3, 32, 3),
    ("build_sun_temple", 6, 32, 3),
    ("build_stakes_3x3", 9, 33, 3),
    ("build_stakes_2x2", 12, 33, 2),
]


def load_map(path: str) -> list[list[int]]:
    rows: list[list[int]] = []
    for line in open(path, encoding="utf-8", errors="replace"):
        line = line.strip()
        if not line or line.startswith(";") or line.startswith("land="):
            continue
        rows.append([int(x) for x in re.findall(r"-?\d+", line)])
    if len(rows) != 36 or any(len(r) != 16 for r in rows):
        raise ValueError(f"{path}: ждали 36 строк по 16 чисел")
    return rows


def build(name: str) -> dict:
    rows = load_map(os.path.join(SRC, name + "LAND.dat"))

    def val(x: int, y: int) -> int:
        return rows[y if y < 10 else y + 1][x]

    frames: dict[str, dict] = {}
    for slug, x, y, size in BLOCKS:
        tiles = [[val(x + dx, y + dy) for dx in range(size)]
                 for dy in range(size)]
        cx = x + 1
        cy = y + 1
        center = val(cx, cy)
        if center < 0:
            print(f"{name}: пропуск {slug}: центр {cx},{cy} пуст")
            continue
        key = str(center)
        if key in frames and frames[key]["name"] != slug:
            raise ValueError(f"{name}: центр {center} у {slug} и "
                             f"{frames[key]['name']}")
        frames[key] = {"name": slug, "x": x, "y": y, "size": size, "tiles": tiles}
    return {"tileset": name.lower() + "land", "frames": frames}


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    result = {"version": 1, "tile": TILE,
              "source": "W?LAND.bmp + W?LAND.dat + black_raven_full_atlas.md",
              "sets": {}}
    for name in ("W1", "W2", "W3", "W4"):
        result["sets"][name.lower() + "land"] = build(name)
    if args.check:
        for key, val in result["sets"].items():
            print(key, len(val["frames"]))
        return 0
    with open(OUT, "w", encoding="utf-8") as f:
        json.dump(result, f, ensure_ascii=False, indent=1)
    print(f"{os.path.relpath(OUT, ROOT)}: "
          f"{sum(len(s['frames']) for s in result['sets'].values())} рамок")
    return 0


if __name__ == "__main__":
    sys.exit(main())
