#!/usr/bin/env python3
"""Каталог тайлов карты: координаты, имена и описания отдельно от атласа.

Атлас `assets/sprites/tiles/<set>.png` остаётся упакованным (одна текстура
для игры), а этот JSON описывает каждый тайл человекочитаемо:

  * id, имя, тип/описание;
  * прямоугольник в атласе;
  * координаты исходной ячейки в W?LAND.bmp;
  * сколько раз тайл встречается на картах;
  * для зданий — центр/край и название здания.

Запуск:
    python tools/gen_tile_catalog.py
    python tools/gen_tile_catalog.py --check
"""
from __future__ import annotations

import argparse
import glob
import json
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "assets")
SRC = os.path.join(os.path.dirname(ROOT), "br_port", "src", "release",
                   "nedogame", "images")
OUT = os.path.join(ASSETS, "data", "tiles_catalog.json")
TILE = 16
COLS = 16
TILES = 384
NAMES = ("W1", "W2", "W3", "W4")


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


def source_map(rows: list[list[int]]) -> dict[int, tuple[int, int]]:
    inv: dict[int, tuple[int, int]] = {}
    for i, row in enumerate(rows):
        y = i if i < 10 else i - 1
        for x, n in enumerate(row):
            if n >= 0:
                inv.setdefault(n, (x, y))
    return inv


def terrain_ranges() -> list[dict]:
    data = json.load(open(os.path.join(ASSETS, "data", "terrain.json"),
                          encoding="utf-8"))
    return data["ranges"]


def building_names() -> dict[int, str]:
    data = json.load(open(os.path.join(ASSETS, "data", "buildings.json"),
                          encoding="utf-8"))
    out: dict[int, str] = {}
    for b in data.get("buildings", []):
        tile = b.get("tile")
        name = b.get("name")
        if isinstance(tile, int) and name:
            out[tile] = name
    return out


def map_usage() -> dict[int, int]:
    use: dict[int, int] = {}
    for path in glob.glob(os.path.join(ASSETS, "data", "maps", "*.brmap")):
        raw = open(path, "rb").read()
        if len(raw) < 16:
            continue
        magic, ver, w, h, ts, pl, count, res = struct.unpack_from(
            "<4sHHHBBHH", raw, 0)
        off = 16
        sec: dict[int, bytes] = {}
        for _ in range(count):
            sid = raw[off]
            size = struct.unpack_from("<I", raw, off + 1)[0]
            sec[sid] = raw[off + 5:off + 5 + size]
            off += 5 + size
        tiles = sec.get(1)
        if tiles and len(tiles) == w * h:
            for t in tiles:
                use[t] = use.get(t, 0) + 1
    return use


def frame_parts(frames: dict) -> dict[int, tuple[int, str, int]]:
    """tile -> (center, name, position)."""
    out: dict[int, tuple[int, str, int, int]] = {}
    for center_s, fr in frames.items():
        center = int(center_s)
        size = int(fr.get("size", 3))
        names = fr.get("tiles", [])
        for row, cells in enumerate(names):
            for col, tile in enumerate(cells):
                if tile >= 0:
                    out[tile] = (center, fr.get("name", ""),
                                 row * size + col, size)
    return out


def describe(tile: int, ranges: list[dict], buildings: dict[int, str],
             frame: dict[int, tuple[int, str, int, int]]
             ) -> tuple[str, str, str]:
    kind = ""
    name = ""
    for r in ranges:
        if r["from"] <= tile <= r["to"]:
            kind = r.get("kind", "")
            name = r.get("name", "")
            break
    description = name or f"тайл {tile}"
    if tile in frame:
        center, bname, pos, _size = frame[tile]
        bname = buildings.get(center, bname or f"здание {center}")
        if tile == center:
            description = f"{bname}, центр"
            kind = "building"
        else:
            description = f"{bname}, край {pos + 1}"
            kind = "building_edge"
    elif tile in buildings:
        description = buildings[tile]
        kind = "building"
    elif 128 <= tile <= 367:
        center = 78 + (tile - 128) // 8
        bname = buildings.get(center, f"здание {center}")
        description = f"{bname}, край {(tile - 128) % 8 + 1}"
        kind = "building_edge"
    elif 368 <= tile <= 382:
        center = 108 + (tile - 368) // 3
        bname = buildings.get(center, f"здание {center}")
        description = f"{bname}, край 2x2 {(tile - 368) % 3 + 1}"
        kind = "building_edge"
    return kind, name, description


def build_set(name: str, ranges: list[dict], buildings: dict[int, str],
              usage: dict[int, int]) -> dict:
    rows = load_map(os.path.join(SRC, name + "LAND.dat"))
    src = source_map(rows)
    frames_path = os.path.join(ASSETS, "data", "building_frames.json")
    frames_all = json.load(open(frames_path, encoding="utf-8"))["sets"]
    frames = frames_all.get(name.lower() + "land", {}).get("frames", {})
    parts = frame_parts(frames)

    rects_path = os.path.join(ASSETS, "data", "tile_rects.json")
    rects = []
    if os.path.exists(rects_path):
        rects = json.load(open(rects_path, encoding="utf-8"))["sets"].get(
            name.lower() + "land", {}).get("rects", [])

    tiles = []
    for i in range(TILES):
        kind, _name, desc = describe(i, ranges, buildings, parts)
        if i < len(rects) and rects[i]:
            x, y, w, h = rects[i]
        else:
            x = (i % COLS) * TILE
            y = (i // COLS) * TILE
            w = h = TILE
        source = list(src[i]) if i in src else None
        if source and i in parts:
            source[1] += 1   # блоки зданий на листе на 16 px ниже
        item = {
            "id": i,
            "name": kind or "unused",
            "kind": kind or "unused",
            "comment": desc,
            "rect": [x, y, w, h],
            "source": source,
            "used_in_maps": usage.get(i, 0),
        }
        tiles.append(item)
    return {
        "atlas": "sprites/tiles/" + name.lower() + "land.png",
        "source": name + "LAND.bmp",
        "tiles": tiles,
    }


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    ranges = terrain_ranges()
    buildings = building_names()
    usage = map_usage()
    out = {
        "version": 1,
        "tile_size": TILE,
        "columns": COLS,
        "note": "координаты rect — в атласе; source — ячейка W?LAND.bmp",
        "tilesets": {},
    }
    for name in NAMES:
        out["tilesets"][name.lower() + "land"] = build_set(
            name, ranges, buildings, usage)
    if args.check:
        print(f"наборов {len(out['tilesets'])}, "
              f"тайлов {sum(len(s['tiles']) for s in out['tilesets'].values())}")
        return 0
    with open(OUT, "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, indent=1)
    print(f"{os.path.relpath(OUT, ROOT)}: "
          f"{sum(len(s['tiles']) for s in out['tilesets'].values())} тайлов")
    return 0


if __name__ == "__main__":
    sys.exit(main())
