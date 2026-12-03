"""
Экспорт оригинальной графики Black Raven в PNG.

Что делает:
  * .scr  — экран ZX Spectrum (6144 байта битмап + 768 атрибутов) -> PNG 256x192
  * .bmp  — индексированные исходники из images/ -> PNG (своя палитра)
  * .TIF  — 1-битные тайлы -> PNG (чёрное/белое, как есть)

Запуск:
    python port/tools/art_export.py --src br_port/src/release/nedogame --out port/assets/art

Каталог назначения раскладывается по типам: screens/, sprites/, tiles/.
"""

from __future__ import annotations

import argparse
import os
import sys

try:
    from PIL import Image
except ImportError:
    sys.exit("нужен Pillow: python -m pip install pillow")


# Палитра ZX Spectrum: 8 обычных + 8 ярких цветов.
SPECTRUM_PALETTE = [
    (0, 0, 0), (0, 0, 205), (205, 0, 0), (205, 0, 205),
    (0, 205, 0), (0, 205, 205), (205, 205, 0), (205, 205, 205),
    (0, 0, 0), (0, 0, 255), (255, 0, 0), (255, 0, 255),
    (0, 255, 0), (0, 255, 255), (255, 255, 0), (255, 255, 255),
]

SCREEN_W, SCREEN_H = 256, 192
BITMAP_SIZE = 6144
ATTR_SIZE = 768


def scr_to_rgb(data: bytes) -> Image.Image:
    """Разворачивает .scr в RGB с учётом нелинейной раскладки экрана Spectrum."""
    if len(data) != BITMAP_SIZE + ATTR_SIZE:
        raise ValueError(f"ожидался .scr размером 6912 байт, получено {len(data)}")

    img = Image.new("RGB", (SCREEN_W, SCREEN_H))
    px = img.load()

    for y in range(SCREEN_H):
        # Классическая формула адреса: трети экрана, знакоместа, строки в знакоместе
        line_addr = ((y & 0xC0) << 5) | ((y & 0x07) << 8) | ((y & 0x38) << 2)
        attr_row = (y >> 3) * 32
        for xb in range(32):
            bits = data[line_addr + xb]
            if bits == 0:
                continue
            attr = data[BITMAP_SIZE + attr_row + xb]
            ink = (attr & 0x07) | (0x08 if attr & 0x40 else 0)
            paper = ((attr >> 3) & 0x07) | (0x08 if attr & 0x40 else 0)
            fg = SPECTRUM_PALETTE[ink]
            bg = SPECTRUM_PALETTE[paper]
            for bit in range(8):
                px[xb * 8 + bit, y] = fg if bits & (0x80 >> bit) else bg
    return img


def convert_bmp(path: str) -> Image.Image:
    return Image.open(path).convert("RGB")


def convert_tif(path: str) -> Image.Image:
    im = Image.open(path)
    return im.convert("1").convert("L")


def export_scr(src: str, out: str) -> int:
    folder = os.path.join(src, "barkov")
    if not os.path.isdir(folder):
        return 0
    os.makedirs(out, exist_ok=True)
    n = 0
    for name in sorted(os.listdir(folder)):
        if not name.lower().endswith(".scr"):
            continue
        raw = open(os.path.join(folder, name), "rb").read()
        if len(raw) != BITMAP_SIZE + ATTR_SIZE:
            print(f"  пропуск {name}: {len(raw)} байт")
            continue
        img = scr_to_rgb(raw)
        img.save(os.path.join(out, os.path.splitext(name)[0] + ".png"))
        n += 1
    return n


def export_bmp(src: str, out: str) -> int:
    folder = os.path.join(src, "images")
    if not os.path.isdir(folder):
        return 0
    os.makedirs(out, exist_ok=True)
    n = 0
    for name in sorted(os.listdir(folder)):
        if not name.lower().endswith(".bmp"):
            continue
        convert_bmp(os.path.join(folder, name)).save(
            os.path.join(out, os.path.splitext(name)[0] + ".png"))
        n += 1
    return n


def export_tif(src: str, out: str, limit: int | None = None) -> int:
    folder = os.path.join(src, "images")
    if not os.path.isdir(folder):
        return 0
    os.makedirs(out, exist_ok=True)
    n = 0
    for name in sorted(os.listdir(folder)):
        if not name.lower().endswith(".tif"):
            continue
        convert_tif(os.path.join(folder, name)).save(
            os.path.join(out, os.path.splitext(name)[0] + ".png"))
        n += 1
        if limit and n >= limit:
            break
    return n


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", required=True, help="каталог исходников игры")
    ap.add_argument("--out", required=True, help="куда сложить PNG")
    ap.add_argument("--tif-limit", type=int, default=None,
                    help="ограничить число TIF (для быстрой проверки)")
    args = ap.parse_args()

    if not os.path.isdir(args.src):
        print(f"нет каталога: {args.src}")
        return 1

    n_scr = export_scr(args.src, os.path.join(args.out, "screens"))
    n_bmp = export_bmp(args.src, os.path.join(args.out, "sprites"))
    n_tif = export_tif(args.src, os.path.join(args.out, "tiles"), args.tif_limit)

    print(f"экраны .scr : {n_scr} -> {os.path.join(args.out, 'screens')}")
    print(f"спрайты .bmp: {n_bmp} -> {os.path.join(args.out, 'sprites')}")
    print(f"тайлы .tif  : {n_tif} -> {os.path.join(args.out, 'tiles')}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
