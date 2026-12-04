#!/usr/bin/env python3
"""Генерирует цветные PNG всех юнитов из исходных .dat (батч).

Зачем: игра берёт спрайт типа из assets/sprites/units/<id>.png, если он есть
(см. render/units.cpp). Этот скрипт собирает такие PNG для всех типов сразу из
оригинальных листов wshum/wsorc/wscreat1/wscreat2.dat, раскрашивая тело по
таблице assets/data/unit_colors.json.

Формат .dat (подтверждён core/sprites.cpp):
  * спрайт набирается колонками по 8 пикселей;
  * на каждую строку колонки — 2 байта: маска и (маска ^ данные);
  * пиксель = (байт1 ^ байт2) ^ 0xFF, бит 0x80 — левый пиксель;
  * бит 1 — фон (маска), бит 0 — тело (чернила).

Выход: assets/sprites/units/<id>.png — горизонтальная полоса кадров
шириной width * frames и высотой height; тело окрашено, фон прозрачен.

Запуск: python tools/export_unit_colors.py [--check]
  --check — не писать файлы, а сравнить с уже лежащими PNG.
"""
from __future__ import annotations

import argparse
import json
import os
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "assets")
OUT_DIR = os.path.join(ASSETS, "sprites", "units")


def load_json(*parts: str) -> object:
    with open(os.path.join(ASSETS, *parts), encoding="utf-8") as f:
        return json.load(f)


def read_sheet(name: str) -> bytes:
    """Читает лист спрайтов по имени из units_sprites.json."""
    sheets = load_json("data", "units_sprites.json")["sheets"]
    info = sheets[name]
    with open(os.path.join(ASSETS, "data", info["file"]), "rb") as f:
        return f.read()


def pixel(sheet: bytes, u: dict, frame: int, x: int, y: int) -> bool:
    """Бит «тело» (True — чернила, False — фон). Как core/sprites.cpp."""
    off = (u["offset"] + frame * u["frame_bytes"]
           + (x // 8) * (u["rows"] * 2) + y * 2)
    if off + 1 >= len(sheet):
        return False
    v = (sheet[off] ^ sheet[off + 1]) ^ 0xFF
    return (v & (0x80 >> (x % 8))) == 0


def build_unit(u: dict, sheets: dict[str, bytes], color: tuple[int, int, int]
               ) -> Image.Image:
    """Собирает горизонтальную полосу кадров одного типа."""
    w, h, frames = u["width"], u["height"], u["frames"]
    sheet = sheets[u["sheet"]]
    strip = Image.new("RGBA", (w * frames, h), (0, 0, 0, 0))
    px = strip.load()
    for f in range(frames):
        for y in range(h):
            for x in range(w):
                if pixel(sheet, u, f, x, y):
                    px[f * w + x, y] = (color[0], color[1], color[2], 255)
    return strip


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true",
                    help="сравнить с существующими PNG, не перезаписывая")
    args = ap.parse_args()

    units = load_json("data", "units_sprites.json")["units"]
    colors = load_json("data", "unit_colors.json")["colors"]
    sheets: dict[str, bytes] = {}

    os.makedirs(OUT_DIR, exist_ok=True)
    mismatches = 0
    saved = 0
    for u in units:
        name = u["sheet"]
        if not name:
            # Внешний спрайт (своё поле png) — не из .dat, пропускаем.
            continue
        if name not in sheets:
            sheets[name] = read_sheet(name)
        col = tuple(colors.get(str(u["id"]), [200, 200, 200]))
        img = build_unit(u, sheets, col)
        path = os.path.join(OUT_DIR, f"{u['id']}.png")
        if args.check:
            if not os.path.exists(path):
                print(f"нет файла: {path}")
                mismatches += 1
                continue
            old = Image.open(path).convert("RGBA")
            if old.size != img.size:
                print(f"размер не совпал: {path} {old.size} != {img.size}")
                mismatches += 1
            elif old.tobytes() != img.tobytes():
                print(f"пиксели не совпали: {path}")
                mismatches += 1
        else:
            img.save(path)
            saved += 1
    if args.check:
        print(f"расхождений: {mismatches}")
        return 1 if mismatches else 0
    print(f"сохранено: {saved} PNG в {OUT_DIR}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
