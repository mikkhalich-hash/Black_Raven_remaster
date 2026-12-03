#!/usr/bin/env python3
"""Объектный каталог по исходным W?LAND.bmp — без перепаковки и подписей.

Идеальный образец — сами листы W1LAND.bmp … W4LAND.bmp: на них дома,
мосты и деревья already лежат целиком. Поэтому мы не собираем свой лист,
а просто конвертируем BMP в PNG и описываем прямоугольники в JSON.

Русские названия — только в поле "comment" JSON. В именах файлов и в
самом PNG остаются латинские id/координаты.

Запуск:
    python tools/gen_objects_atlas.py
    python tools/gen_objects_atlas.py --check
"""
from __future__ import annotations

import argparse
import json
import os
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(os.path.dirname(ROOT), "br_port", "src", "release",
                   "nedogame", "images")
OUT = os.path.join(ROOT, "assets", "art", "objects")
OUT_JSON = os.path.join(ROOT, "assets", "data", "objects_catalog.json")
TILE = 16

# id, русский комментарий, категория, x, y, w, h, сдвиг_здания
OBJECTS = [
    ("bridge_horizontal", "Горизонтальный мост", "landscape", 0, 0, 4, 3, False),
    ("bridge_vertical", "Вертикальный мост", "landscape", 4, 0, 3, 3, False),
    ("pine_tree", "Хвойное дерево", "landscape", 7, 0, 1, 3, False),
    ("ground_details", "Элементы рельефа", "landscape", 8, 0, 2, 3, False),
    ("shore_rocks", "Берег и скалы", "landscape", 10, 0, 3, 3, False),
    ("whirlpool", "Водоворот", "landscape", 13, 0, 3, 3, False),
    ("bush", "Куст", "landscape", 0, 3, 3, 3, False),
    ("palisade_v1", "Частокол 1", "landscape", 3, 3, 4, 3, False),
    ("palisade_v2", "Частокол 2", "landscape", 7, 3, 4, 2, False),
    ("water_rapids", "Пороги", "landscape", 11, 3, 2, 2, False),
    ("water_ripples", "Рябь", "landscape", 0, 10, 3, 1, False),
    ("water_flow1", "Течение 1", "landscape", 3, 9, 2, 2, False),
    ("water_flow2", "Течение 2", "landscape", 5, 9, 2, 2, False),
    ("water_flow3", "Течение 3", "landscape", 7, 9, 2, 2, False),

    ("farm_house", "Ферма, дом с красной крышей", "building", 0, 11, 3, 3, True),
    ("storehouse", "Склад, жёлтая крыша и бочки", "building", 3, 11, 3, 3, True),
    ("barracks", "Казарма, зелёная крыша", "building", 6, 11, 3, 3, True),
    ("castle", "Замок с четырьмя башнями", "building", 9, 11, 3, 3, True),
    ("small_house", "Маленький домик", "building", 12, 11, 2, 2, True),
    ("round_hut", "Круглая хижина-купол", "building", 14, 11, 2, 2, True),
    ("watchtower", "Круглая каменная башня", "building", 0, 14, 3, 3, True),
    ("blacksmith", "Кузня с трубой", "building", 3, 14, 3, 3, True),
    ("church", "Белый храм", "building", 6, 14, 3, 3, True),
    ("magic_tree", "Жёлтое дерево-купол", "building", 9, 14, 3, 3, True),
    ("raven_shrine", "Святилище ворона", "building", 12, 14, 3, 3, True),
    ("skull_lair", "Логово-череп", "building", 0, 17, 3, 3, True),
    ("red_tower", "Красная башня", "building", 3, 17, 3, 3, True),
    ("citadel", "Каменная цитадель", "building", 6, 17, 3, 3, True),
    ("brown_dome", "Коричневый купол", "building", 9, 17, 3, 3, True),
    ("cone_towers", "Конусные башни", "building", 12, 17, 3, 3, True),
    ("granaries", "Амбары", "building", 0, 20, 3, 3, True),
    ("smelters", "Плавильни", "building", 3, 20, 3, 3, True),
    ("sun_temple", "Храм солнца", "building", 6, 20, 3, 3, True),

    ("build_farm", "Стройка фермы", "construction", 0, 23, 3, 3, True),
    ("build_storehouse", "Стройка склада", "construction", 3, 23, 3, 3, True),
    ("build_barracks", "Стройка казармы", "construction", 6, 23, 3, 3, True),
    ("build_castle", "Стройка замка", "construction", 9, 23, 3, 3, True),
    ("build_small_house", "Стройка домика", "construction", 12, 23, 2, 2, True),
    ("build_round_hut", "Стройка хижины", "construction", 14, 23, 2, 2, True),
    ("build_watchtower", "Стройка башни", "construction", 0, 26, 3, 3, True),
    ("build_blacksmith", "Стройка кузни", "construction", 3, 26, 3, 3, True),
    ("build_church", "Стройка церкви", "construction", 6, 26, 3, 3, True),
    ("build_magic_tree", "Стройка дерева", "construction", 9, 26, 3, 3, True),
    ("build_raven_shrine", "Стройка святилища", "construction", 12, 26, 3, 3, True),
    ("build_skull_lair", "Стройка логова", "construction", 0, 29, 3, 3, True),
    ("build_red_tower", "Стройка башни", "construction", 3, 29, 3, 3, True),
    ("build_citadel", "Стройка цитадели", "construction", 6, 29, 3, 3, True),
    ("build_brown_dome", "Стройка купола", "construction", 9, 29, 3, 3, True),
    ("build_cone_towers", "Стройка башен", "construction", 12, 29, 3, 3, True),
    ("build_granaries", "Стройка амбаров", "construction", 0, 32, 3, 3, True),
    ("build_smelters", "Стройка плавилен", "construction", 3, 32, 3, 3, True),
    ("build_sun_temple", "Стройка храма", "construction", 6, 32, 3, 3, True),
    ("build_materials_v1", "Стройматериалы, брёвна", "construction", 9, 32, 2, 2, True),
    ("build_materials_v2", "Стройматериалы, колышки", "construction", 11, 32, 2, 2, True),
]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    catalog = {
        "version": 1,
        "tile": TILE,
        "note": "rect — координаты в PNG; русский текст только в comment",
        "sets": {},
    }
    for name in ("W1", "W2", "W3", "W4"):
        png = os.path.join(OUT, name.lower() + "land.png")
        if args.check:
            print(name, len([o for o in OBJECTS if not (name == "W3" and o[7])]))
            continue
        img = Image.open(os.path.join(SRC, name + "LAND.bmp")).convert("RGBA")
        img.save(png)
        items = []
        for slug, comment, cat, x, y, w, h, shift in OBJECTS:
            if name == "W3" and shift:
                continue
            sy = y + (1 if shift else 0)
            items.append({
                "id": slug,
                "category": cat,
                "comment": comment,
                "rect": [x * TILE, sy * TILE, w * TILE, h * TILE],
                "size_tiles": [w, h],
            })
        catalog["sets"][name.lower() + "land"] = {
            "atlas": "art/objects/" + name.lower() + "land.png",
            "source": name + "LAND.bmp",
            "objects": items,
        }
        print(f"{os.path.relpath(png, ROOT)}: {img.width}x{img.height}, "
              f"{len(items)} объектов")
    if not args.check:
        with open(OUT_JSON, "w", encoding="utf-8") as f:
            json.dump(catalog, f, ensure_ascii=False, indent=1)
        print(os.path.relpath(OUT_JSON, ROOT))
    return 0


if __name__ == "__main__":
    sys.exit(main())
