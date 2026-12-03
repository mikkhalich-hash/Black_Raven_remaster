"""
Нарезка листов спрайтов из BMP в атлас.

Исходные BMP (images/*.bmp) — это цветные листы 256 px шириной, на которых
юниты и постройки разложены по сетке. Упакованные .dat — их 1-битная версия
для Spectrum; для ремастера нужен именно цветной исходник.

Прозрачным считается пурпурный фон (255, 0, 255) и его оттенки.

Запуск:
    python port/tools/spr_from_bmp.py --src ...\\nedogame --out port/assets/art/units2 --cell 16
"""

from __future__ import annotations

import argparse
import json
import math
import os

from PIL import Image


def load_sheet(path: str) -> Image.Image:
    im = Image.open(path).convert("RGBA")
    px = im.load()
    w, h = im.size
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            # пурпурный фон и близкие к нему оттенки -> прозрачность
            if r > 200 and b > 200 and g < 90:
                px[x, y] = (0, 0, 0, 0)
    return im


def is_empty(cell: Image.Image) -> bool:
    alpha = cell.getchannel("A")
    return alpha.getextrema()[1] == 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--cell", type=int, default=16)
    ap.add_argument("--min-pixels", type=int, default=3,
                    help="минимум непрозрачных пикселей, чтобы считать клетку занятой")
    args = ap.parse_args()

    images = os.path.join(os.path.abspath(args.src), "images")
    os.makedirs(args.out, exist_ok=True)
    index = {}
    total = 0

    for name in sorted(os.listdir(images)):
        if not name.lower().endswith(".bmp"):
            continue
        stem = os.path.splitext(name)[0]
        sheet = load_sheet(os.path.join(images, name))
        cw = ch = args.cell
        cols, rows = sheet.width // cw, sheet.height // ch
        sprites = []
        for ry in range(rows):
            for rx in range(cols):
                cell = sheet.crop((rx * cw, ry * ch, (rx + 1) * cw, (ry + 1) * ch))
                solid = sum(1 for a in cell.getchannel("A").getdata() if a > 0)
                if solid < args.min_pixels:
                    continue
                bbox = cell.getbbox()
                if bbox:
                    cell = cell.crop(bbox)
                sprites.append((f"{stem.lower()}_{rx:02d}{ry:02d}", cell))
        if not sprites:
            print(f"  {stem:12} пусто при сетке {cw}x{ch}")
            continue

        # укладка в атлас
        pad = 1
        cell_w = max(s.width for _, s in sprites) + pad
        cell_h = max(s.height for _, s in sprites) + pad
        ncols = min(32, max(1, int(math.ceil(math.sqrt(len(sprites))))))
        nrows = int(math.ceil(len(sprites) / ncols))
        atlas = Image.new("RGBA", (ncols * cell_w, nrows * cell_h), (28, 30, 36, 255))
        regions = {}
        for i, (sname, s) in enumerate(sprites):
            x = (i % ncols) * cell_w
            y = (i // ncols) * cell_h
            atlas.paste(s, (x, y), s)
            regions[sname] = {"x": x, "y": y, "w": s.width, "h": s.height}

        atlas_path = os.path.join(args.out, stem.lower() + "_atlas.png")
        atlas.save(atlas_path)
        with open(os.path.join(args.out, stem.lower() + "_atlas.json"), "w", encoding="utf-8") as fh:
            json.dump({"source": name, "cell": [cw, ch], "regions": regions},
                      fh, ensure_ascii=False, indent=1)
        print(f"  {stem:12} сетка {cols}x{rows} при {cw}x{ch}  спрайтов {len(sprites):4}")
        index[stem] = len(sprites)
        total += len(sprites)

    with open(os.path.join(args.out, "index.json"), "w", encoding="utf-8") as fh:
        json.dump(index, fh, ensure_ascii=False, indent=1)
    print(f"\nвсего спрайтов: {total}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
