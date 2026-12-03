#!/usr/bin/env python3
"""Экспорт отдельных спрайтов в PNG без фона (альфа-канал).

Зачем: для отчётов и сравнений нужны спрайты «как есть», без карты и панели.
Скриншот игры для этого неудобен: фон мешает. Скрипт берёт исходные данные
и пишет PNG с прозрачным фоном.

Что умеет:
  --unit N        спрайт юнита (тип N) — кадр 0 или --frame K;
  --icon SIDE N   иконка кнопки (SIDE = hum или orc, N = номер);
  --tile N        тайл из набора (w1..w4) — 16x16, тело непрозрачное;
  --building N    здание целиком: 3x3 или 2x2 из тайлов 120..127 и центра;
  --corpse N      труп (вид N) из атласа;
  --effect ID     спрайт снаряда/эффекта из assets/sprites/projectiles.

Примеры:
  python tools/export_sprite.py --unit 4 --out build/sprite.png
  python tools/export_sprite.py --building 86 --out build/main.png
  python tools/export_sprite.py --tile 61 --color 40,120,40 --out build/tree.png

Зависимости: Pillow. Запуск из каталога port/.
"""
from __future__ import annotations

import argparse
import json
import os
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "assets")

TILE = 16


def load_json(*parts: str):
    with open(os.path.join(ASSETS, *parts), encoding="utf-8") as f:
        return json.load(f)


def decode_tile(data: bytes, n: int, ink: tuple[int, int, int]) -> Image.Image:
    """Тайл 16x16: 32 байта, колонки по 8 пикселей (левая и правая половины)."""
    im = Image.new("RGBA", (TILE, TILE), (0, 0, 0, 0))
    px = im.load()
    for y in range(TILE):
        left = data[n * 32 + y]
        right = data[n * 32 + 16 + y]
        for x in range(8):
            if (0x80 >> x) & left:
                px[x, y] = (*ink, 255)
            if (0x80 >> x) & right:
                px[8 + x, y] = (*ink, 255)
    return im


def tile_sheet(name: str) -> bytes:
    with open(os.path.join(ASSETS, "data", f"{name}.dat"), "rb") as f:
        return f.read()


def export_unit(type_id: int, frame: int, out: str) -> None:
    path = os.path.join(ASSETS, "sprites", "units", f"{type_id}.png")
    if not os.path.exists(path):
        raise SystemExit(f"нет файла: {path}")
    im = Image.open(path).convert("RGBA")
    cell = im.height
    x = frame * cell
    if x + cell > im.width:
        raise SystemExit(f"у типа {type_id} нет кадра {frame}")
    im.crop((x, 0, x + cell, cell)).save(out)


def export_icon(side: str, n: int, out: str) -> None:
    """Иконка кнопки: фон-«бумага» (цвет угла) становится прозрачным."""
    path = os.path.join(ASSETS, "sprites", "ui", "buttons", side, f"{n:02d}.png")
    if not os.path.exists(path):
        raise SystemExit(f"нет файла: {path}")
    im = Image.open(path).convert("RGBA")
    bg = im.getpixel((0, 0))
    px = im.load()
    for y in range(im.height):
        for x in range(im.width):
            if px[x, y] == bg:
                px[x, y] = (0, 0, 0, 0)
    im.save(out)


def export_tile(n: int, color: tuple[int, int, int], out: str,
                sheet: str = "w1spr") -> None:
    data = tile_sheet(sheet)
    if n * 32 + 32 > len(data):
        raise SystemExit(f"в {sheet}.dat нет тайла {n}")
    decode_tile(data, n, color).save(out)


def export_building(buildings: dict, n: int, color: tuple[int, int, int],
                    out: str, sheet: str = "w1spr") -> None:
    data = tile_sheet(sheet)
    size = 3 if n < 100 or n in (100, 101, 102, 103, 104, 105, 106, 107) else 2
    if n == 110 or n == 112:
        size = 2
    if size >= 3:
        grid = [[121, 122, 123], [120, n, 124], [127, 126, 125]]
    else:
        grid = [[121, 122], [120, n]]
    im = Image.new("RGBA", (size * TILE, size * TILE), (0, 0, 0, 0))
    for gy, row in enumerate(grid):
        for gx, t in enumerate(row):
            im.paste(decode_tile(data, t, color), (gx * TILE, gy * TILE))
    im.save(out)


def export_corpse(n: int, out: str) -> None:
    path = os.path.join(ASSETS, "sprites", "corpses", "corpses.png")
    if not os.path.exists(path):
        raise SystemExit(f"нет файла: {path}")
    im = Image.open(path).convert("RGBA")
    w = im.width // 18
    x = n * w
    if x + w > im.width:
        raise SystemExit(f"нет трупа {n}")
    im.crop((x, 0, x + w, im.height)).save(out)


def export_effect(effect_id: str, out: str) -> None:
    path = os.path.join(ASSETS, "sprites", "projectiles", f"{effect_id}.png")
    if not os.path.exists(path):
        raise SystemExit(f"нет файла: {path}")
    Image.open(path).convert("RGBA").save(out)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--unit", type=int, help="тип юнита")
    ap.add_argument("--frame", type=int, default=0, help="кадр юнита")
    ap.add_argument("--icon", nargs=2, metavar=("SIDE", "N"),
                    help="иконка: hum|orc и номер")
    ap.add_argument("--tile", type=int, help="номер тайла 16x16")
    ap.add_argument("--building", type=int, help="центральный тайл здания")
    ap.add_argument("--corpse", type=int, help="вид трупа")
    ap.add_argument("--effect", help="id спрайта снаряда/эффекта")
    ap.add_argument("--sheet", default="w1spr", help="набор тайлов: w1spr..w4spr")
    ap.add_argument("--color", default="255,255,170",
                    help="цвет тела тайла: R,G,B")
    ap.add_argument("--out", required=True, help="куда сохранить PNG")
    args = ap.parse_args()

    ink = tuple(int(v) for v in args.color.split(","))  # type: ignore[assignment]
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)

    if args.unit is not None:
        export_unit(args.unit, args.frame, args.out)
    elif args.icon:
        export_icon(args.icon[0], int(args.icon[1]), args.out)
    elif args.tile is not None:
        export_tile(args.tile, ink, args.out, args.sheet)
    elif args.building is not None:
        export_building({}, args.building, ink, args.out, args.sheet)
    elif args.corpse is not None:
        export_corpse(args.corpse, args.out)
    elif args.effect:
        export_effect(args.effect, args.out)
    else:
        ap.print_help()
        return 2
    print(f"сохранено: {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
