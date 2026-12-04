#!/usr/bin/env python3
"""Генерирует по PNG на каждый снаряд/эффект из wmisc.dat.

УСТАРЕЛО: цветные PNG теперь собираются из WMISC скриптом
tools/gen_wmisc_sprites.py. Этот скрипт заливает тело одним цветом и
перезапишет цветные спрайты — не запускать без нужды.

Раньше все спрайты лежали в одном атласе effects.png. Теперь у каждого
своего файла: assets/sprites/projectiles/<id>.png — «по принадлежности к
юниту» (стрелы людей и кунгов, огонь священника, камень катапульты и т.д.).

Формат .dat (как у трупов): колонки по 8 пикселей, на строку 2 байта
(маска и маска^данные); пиксель = (b1^b2)^0xFF, бит 1 — фон, 0 — тело.

Выход: полоса кадров шириной width*frames и высотой height.

Запуск: python tools/export_effect_png.py [--check]
"""
from __future__ import annotations

import argparse
import json
import os
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "assets")
OUT = os.path.join(ASSETS, "sprites", "projectiles")

# Цвет тела по id спрайта.
COLORS = {
    "arrow_hum": (214, 196, 150),
    "arrow_kung": (200, 120, 90),
    "fire_priest": (240, 140, 40),
    "fire_boom_wizard": (255, 170, 60),
    "stone_catapult": (150, 150, 150),
    "web_stenogr": (220, 220, 220),
    "rain": (120, 180, 255),
    "stars": (255, 230, 90),
    "cat_boom": (230, 90, 40),
}


def load_json(*parts: str) -> object:
    with open(os.path.join(ASSETS, *parts), encoding="utf-8") as f:
        return json.load(f)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--force", action="store_true")
    args = ap.parse_args()

    if not args.check and not args.force:
        print("УСТАРЕЛО: актуальные PNG эффектов собирает tools/gen_wmisc_sprites.py. "
              "Для принудительного запуска укажите --force")
        return 1

    data = load_json("data", "effects.json")
    os.makedirs(OUT, exist_ok=True)
    made = 0
    for s in data["sprites"]:
        w, h, frames = s["width"], s["height"], s["frames"]
        with open(os.path.join(ASSETS, "data", s["file"]), "rb") as f:
            raw = f.read()
        col = COLORS.get(s["id"], (220, 220, 220))
        img = Image.new("RGBA", (w * frames, h), (0, 0, 0, 0))
        px = img.load()
        for frame in range(frames):
            base = s["offset"] + frame * s["frame_bytes"]
            fx = frame * w
            for y in range(h):
                for x in range(w):
                    off = base + (x // 8) * h * 2 + y * 2
                    if off + 1 >= len(raw):
                        continue
                    v = (raw[off] ^ raw[off + 1]) ^ 0xFF
                    if v & (0x80 >> (x % 8)):
                        continue
                    px[fx + x, y] = (col[0], col[1], col[2], 255)
        dst = os.path.join(OUT, f"{s['id']}.png")
        if args.check:
            if not os.path.exists(dst):
                print(f"нет файла: {dst}")
                return 1
            old = Image.open(dst).convert("RGBA")
            if old.size != img.size or old.tobytes() != img.tobytes():
                print(f"расхождение: {dst}")
                return 1
        else:
            img.save(dst)
            made += 1
    if args.check:
        print("расхождений: 0")
    else:
        print(f"сохранено: {made} PNG в {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
