#!/usr/bin/env python3
"""Конвертирует wfont.fnt в PNG-атлас шрифта для игры.

Формат PNG (см. docs/architecture/RESOURCES.md §5.1):
    сетка 16 глифов в ряд, глиф 8×8 логических пикселей, увеличенных в 4×
    (32×32 в файле) и окружённых бордюром 4 px (ячейка 40×40) — чтобы
    LINEAR-сэмплы у края не залезали в соседний глиф при нецелом масштабе
    интерфейса. Файл хранит ИНВЕРТИРОВАННЫЙ растр: чёрные непрозрачные
    чернила (0,0,0,255) на белом непрозрачном фоне (255,255,255,255);
    номер глифа = индекс в `kChars[]` (src/render/font.cpp). Загрузчик игры
    строит по яркости маску и рисует текст в физических пикселях.
    Высота = 40 * ceil(N / 16), ширина = 640.

Исходный .fnt хранится в архиве `tmp/_ARCHIVE_2026-12-13/assets/data/`;
после миграции игра читает только PNG.

Запуск:
    python tools/gen_font_png.py            # архивный wfont.fnt → wfont.png
    python tools/gen_font_png.py --check    # только сверить PNG с .fnt
"""
from __future__ import annotations

import argparse
import os
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_IN = os.path.join(ROOT, "tmp", "_ARCHIVE_2026-12-13", "assets", "data",
                          "wfont.fnt")
DEFAULT_OUT = os.path.join(ROOT, "assets", "data", "wfont.png")

GLYPH = 8
COLS = 16
# Кратность атласа: 4× даёт достаточно сэмплов для гладкого текста при
# нецелом масштабе интерфейса (125/150 %) после отключения logical
# presentation и рисования в физических пикселях.
SCALE = 4
# Бордюр вокруг глифа: LINEAR-сэмплы у края ячейки не должны брать пиксели
# соседнего глифа.
PAD = 4


def build_atlas(raw: bytes) -> tuple[Image.Image, int]:
    """Собирает инвертированный RGBA-атлас 4× из сырых байт .fnt (0 = чернила)."""
    if not raw:
        raise SystemExit("wfont.fnt пуст")
    if len(raw) % GLYPH != 0:
        raise SystemExit(f"wfont.fnt: размер {len(raw)} не кратен {GLYPH}")
    count = len(raw) // GLYPH
    rows = (count + COLS - 1) // COLS
    cell = GLYPH * SCALE + 2 * PAD
    img = Image.new("RGBA", (COLS * cell, rows * cell), (255, 255, 255, 255))
    px = img.load()
    for g in range(count):
        gx = (g % COLS) * cell + PAD
        gy = (g // COLS) * cell + PAD
        for y in range(GLYPH):
            bits = raw[g * GLYPH + y]
            for x in range(GLYPH):
                # В .fnt нарисованное — нулевые биты; в файле PNG — чёрная
                # точка на белом фоне, размноженная в блок SCALE×SCALE.
                if (bits & (0x80 >> x)) == 0:
                    for dy in range(SCALE):
                        for dx in range(SCALE):
                            px[gx + x * SCALE + dx,
                               gy + y * SCALE + dy] = (0, 0, 0, 255)
    return img, count


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--in", dest="src", default=DEFAULT_IN,
                    help="исходный .fnt (по умолчанию assets/data/wfont.fnt)")
    ap.add_argument("--out", dest="dst", default=DEFAULT_OUT,
                    help="куда писать PNG (по умолчанию assets/data/wfont.png)")
    ap.add_argument("--check", action="store_true",
                    help="не писать, а сверить существующий PNG с .fnt")
    args = ap.parse_args()

    with open(args.src, "rb") as f:
        img, count = build_atlas(f.read())

    if args.check:
        if not os.path.exists(args.dst):
            print(f"нет {args.dst}")
            return 1
        cur = Image.open(args.dst).convert("RGBA")
        if cur.size != img.size or cur.tobytes() != img.tobytes():
            print(f"{args.dst} отличается от {args.src}")
            return 1
        print(f"ок: {count} глифов, {img.width}x{img.height}")
        return 0

    img.save(args.dst)
    print(f"{os.path.relpath(args.dst, ROOT)}: {count} глифов, "
          f"{img.width}x{img.height}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
