#!/usr/bin/env python3
"""Готовит наборы спрайтов пленных из обычных PNG юнитов.

Зачем: вместо перекраски палитрой игра берёт для пленных отдельные PNG из
assets/sprites/units/prisoners/<id>.png (их ищет render/units.cpp). Здесь
обычные цветные спрайты обесцвечиваются и темнеют.

Кого перекрашивать: людей (лист hum) и кунгов (лист orc) — по набору на
каждого. Прочие типы (существа) остаются как есть, для них файлы не пишутся.

Запуск: python tools/export_prisoner_png.py [--check]
"""
from __future__ import annotations

import argparse
import json
import os
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "assets")
SRC = os.path.join(ASSETS, "sprites", "units")
OUT = os.path.join(SRC, "prisoners")

# Множители: обесцвечивание и затемнение.
DESAT = 0.35      # доля исходного цвета
DARK = 0.75       # общая яркость


def prisoner_color(r: int, g: int, b: int) -> tuple[int, int, int]:
    gray = int(0.299 * r + 0.587 * g + 0.114 * b)
    # Смешиваем с серым и притемняем.
    r2 = int((gray * (1.0 - DESAT) + r * DESAT) * DARK)
    g2 = int((gray * (1.0 - DESAT) + g * DESAT) * DARK)
    b2 = int((gray * (1.0 - DESAT) + b * DESAT) * DARK)
    return (max(0, min(255, r2)), max(0, min(255, g2)), max(0, min(255, b2)))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()

    with open(os.path.join(ASSETS, "data", "units_sprites.json"),
              encoding="utf-8") as f:
        units = json.load(f)["units"]

    os.makedirs(OUT, exist_ok=True)
    made = 0
    for u in units:
        if u.get("sheet") not in ("hum", "orc"):
            continue
        src = os.path.join(SRC, f"{u['id']}.png")
        if not os.path.exists(src):
            continue
        img = Image.open(src).convert("RGBA")
        px = img.load()
        for y in range(img.height):
            for x in range(img.width):
                r, g, b, a = px[x, y]
                if a == 0:
                    continue
                pr, pg, pb = prisoner_color(r, g, b)
                px[x, y] = (pr, pg, pb, a)
        dst = os.path.join(OUT, f"{u['id']}.png")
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
