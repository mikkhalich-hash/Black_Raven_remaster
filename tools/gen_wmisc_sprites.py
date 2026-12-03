#!/usr/bin/env python3
"""Цветные спрайты трупов и эффектов из листа WMISC.

Генерирует:
  * assets/sprites/corpses/corpses.png — 16 трупов 16x16;
  * assets/sprites/corpses/catapult.png — труп катапульты 24x24;
  * assets/sprites/projectiles/<id>.png — снаряды и эффекты.

Стрелы делаются светлее оригинала: в WMISC они чёрные и теряются на
тёмной земле. Форма берётся из листа, цвет — свой.

Запуск:
    python tools/gen_wmisc_sprites.py
    python tools/gen_wmisc_sprites.py --check   # только проверить размеры
"""
from __future__ import annotations

import argparse
import os
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "assets")
WM = os.path.join(ASSETS, "art", "sprites", "WMISC.png")
CORPSES = os.path.join(ASSETS, "sprites", "corpses")
PROJ = os.path.join(ASSETS, "sprites", "projectiles")

BG = (228, 0, 255)

# Секции листа: y, размер кадра.
ROWS = {
    "corpses": (0, 16, 16),
    "fire": (16, 16, 16),
    "big": (32, 32, 32),
    "small": (64, 8, 8),
    "magic": (80, 24, 24),
}


def crop(sheet: Image.Image, row: str, index: int) -> Image.Image:
    y, w, h = ROWS[row]
    im = sheet.crop((index * w, y, index * w + w, y + h)).convert("RGBA")
    px = im.load()
    for yy in range(h):
        for xx in range(w):
            if px[xx, yy][:3] == BG:
                px[xx, yy] = (0, 0, 0, 0)
    return im


def strip(sheet: Image.Image, row: str, indexes: list[int],
          color: tuple[int, int, int] | None = None) -> Image.Image:
    frames = [crop(sheet, row, i) for i in indexes]
    w, h = frames[0].size
    out = Image.new("RGBA", (w * len(frames), h), (0, 0, 0, 0))
    for n, frame in enumerate(frames):
        if color:
            px = frame.load()
            for y in range(h):
                for x in range(w):
                    if px[x, y][3] > 0:
                        px[x, y] = (*color, px[x, y][3])
        out.paste(frame, (n * w, 0))
    return out


def save(img: Image.Image, path: str, check: bool) -> None:
    if check:
        if not os.path.exists(path):
            print("нет файла:", path)
            return
        old = Image.open(path)
        if old.size != img.size:
            print(f"размер не совпал: {path} {old.size} != {img.size}")
        return
    os.makedirs(os.path.dirname(path), exist_ok=True)
    img.save(path)
    print(f"{os.path.relpath(path, ROOT)}: {img.width}x{img.height}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    sheet = Image.open(WM).convert("RGBA")

    save(strip(sheet, "corpses", list(range(16))),
         os.path.join(CORPSES, "corpses.png"), args.check)
    save(crop(sheet, "magic", 0), os.path.join(CORPSES, "catapult.png"),
         args.check)

    # Стрелы: светлые, чтобы были видны на тёмной земле.
    save(strip(sheet, "small", [0, 1, 2, 3], (255, 246, 214)),
         os.path.join(PROJ, "arrow_hum.png"), args.check)
    save(strip(sheet, "small", [0, 1, 2, 3], (255, 205, 160)),
         os.path.join(PROJ, "arrow_kung.png"), args.check)

    save(strip(sheet, "small", [4, 5]), os.path.join(PROJ, "fire_priest.png"),
         args.check)
    save(strip(sheet, "small", [6, 7]),
         os.path.join(PROJ, "fire_boom_wizard.png"), args.check)
    save(strip(sheet, "small", list(range(8, 16))),
         os.path.join(PROJ, "stone_catapult.png"), args.check)
    save(crop(sheet, "small", 16), os.path.join(PROJ, "web_stenogr.png"),
         args.check)
    save(crop(sheet, "small", 17), os.path.join(PROJ, "rain.png"), args.check)

    save(strip(sheet, "fire", [9, 10, 11]), os.path.join(PROJ, "stars.png"),
         args.check)
    save(strip(sheet, "magic", [5, 6, 7]), os.path.join(PROJ, "cat_boom.png"),
         args.check)
    save(strip(sheet, "big", [3, 4, 5]),
         os.path.join(PROJ, "building_boom.png"), args.check)
    save(strip(sheet, "big", [0, 1, 2]),
         os.path.join(PROJ, "kung_magic.png"), args.check)
    save(crop(sheet, "magic", 1), os.path.join(PROJ, "priest_magic.png"),
         args.check)
    save(strip(sheet, "magic", [2, 3, 4]),
         os.path.join(PROJ, "shield_magic.png"), args.check)

    # Неиспользуемые, но полезные эффекты.
    save(strip(sheet, "fire", [0, 1, 2]), os.path.join(PROJ, "smoke.png"),
         args.check)
    save(strip(sheet, "fire", [3, 4, 5]), os.path.join(PROJ, "fire_weak.png"),
         args.check)
    save(strip(sheet, "fire", [6, 7, 8]),
         os.path.join(PROJ, "fire_strong.png"), args.check)
    return 0


if __name__ == "__main__":
    sys.exit(main())
