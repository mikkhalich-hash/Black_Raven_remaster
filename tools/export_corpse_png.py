#!/usr/bin/env python3
"""Генерирует цветной PNG-атлас трупов из wmisc.dat.

Формат (core/corpses.h, render/corpses.cpp):
  * спрайт трупа — 16×16 (width/height из corpses.json), кадр frame_bytes байт;
  * колонки по 8 пикселей, на строку 2 байта: маска и (маска ^ данные);
  * пиксель = (байт1 ^ байт2) ^ 0xFF, бит 0x80 — левый;
  * бит 1 — фон, бит 0 — тело.

Выход: assets/sprites/corpses/corpses.png — полоса всех видов, цвет тела
зависит от вида (свежий светлее, старый темнее).

Запуск: python tools/export_corpse_png.py [--check]
"""
from __future__ import annotations

import argparse
import json
import os
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "assets")
OUT = os.path.join(ASSETS, "sprites", "corpses", "corpses.png")


def load_json(*parts: str) -> object:
    with open(os.path.join(ASSETS, *parts), encoding="utf-8") as f:
        return json.load(f)


def view_color(view: int, total: int) -> tuple[int, int, int]:
    """Цвет тела по виду: от светлого (свежий) к тёмному (старый)."""
    if total <= 1:
        return (200, 184, 144)
    t = view / (total - 1)
    r = int(224 - 80 * t)
    g = int(208 - 80 * t)
    b = int(176 - 80 * t)
    return (r, g, b)


def main() -> int:
    if "--force" not in sys.argv:
        raise SystemExit(
            "УСТАРЕЛО: цветной атлас трупов собирает gen_wmisc_sprites.py; "
            "для принудительного запуска укажите --force")
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--force", action="store_true")
    args = ap.parse_args()

    table = load_json("data", "corpses.json")
    sp = table["sprite"]
    views = table["views"]
    w, h = sp["width"], sp["height"]
    fb = sp["frame_bytes"]
    off0 = sp["offset"]
    with open(os.path.join(ASSETS, "data", sp["file"]), "rb") as f:
        raw = f.read()

    img = Image.new("RGBA", (w * len(views), h), (0, 0, 0, 0))
    px = img.load()
    for v in range(len(views)):
        col = view_color(v, len(views))
        base = off0 + v * fb
        for y in range(h):
            for x in range(w):
                off = base + (x // 8) * h * 2 + y * 2
                if off + 1 >= len(raw):
                    continue
                val = (raw[off] ^ raw[off + 1]) ^ 0xFF
                if val & (0x80 >> (x % 8)):
                    continue  # фон
                px[v * w + x, y] = (col[0], col[1], col[2], 255)

    if args.check:
        if not os.path.exists(OUT):
            print("нет файла:", OUT)
            return 1
        old = Image.open(OUT).convert("RGBA")
        if old.size != img.size or old.tobytes() != img.tobytes():
            print("расхождение:", OUT)
            return 1
        print("расхождений: 0")
        return 0

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    img.save(OUT)
    print(f"сохранено: {OUT} ({img.width}x{img.height}, видов {len(views)})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
