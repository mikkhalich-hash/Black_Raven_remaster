"""Нарезка листов с автодетектом сетки.

Жёсткие 16×16 режут часть спрайтов по краю. Здесь шаг сетки определяется
по самому листу: считаем автокорреляцию «есть ли содержимое в столбце/строке»
и берём период, на котором она максимальна. Затем каждый тайл обрезается
по фактическому содержимому.
"""

import glob
import json
import math
import os
import sys

import numpy as np
from PIL import Image


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


GAME = _repo("br_port", "src", "release", "nedogame")
OUT = _repo("port", "assets", "art", "units_auto")


def load_sheet(path):
    im = Image.open(path).convert("RGBA")
    arr = np.array(im)
    # пурпурный фон -> прозрачность
    r, g, b, a = arr[..., 0], arr[..., 1], arr[..., 2], arr[..., 3]
    magenta = (r > 200) & (b > 200) & (g < 90)
    arr[..., 3] = np.where(magenta, 0, a)
    return Image.fromarray(arr)


def detect_period(presence, lo=8, hi=64):
    """Период сетки по автокорреляции признака «есть содержимое»."""
    x = presence.astype(np.float64)
    x = x - x.mean()
    n = len(x)
    if n < 2 * lo or np.allclose(x, 0):
        return None, 0.0
    size = 1 << int(np.ceil(np.log2(2 * n)))
    f = np.fft.rfft(x, size)
    ac = np.fft.irfft(f * np.conj(f), size)[:n]
    if ac[0] <= 0:
        return None, 0.0
    ac /= ac[0]
    best, best_val = None, -2.0
    for lag in range(lo, min(hi, n - 1)):
        if ac[lag] > best_val:
            best, best_val = lag, ac[lag]
    return best, float(best_val)


def main():
    os.makedirs(OUT, exist_ok=True)
    sheets = sorted(glob.glob(os.path.join(GAME, "images", "*.bmp")))
    index = {}
    for path in sheets:
        name = os.path.splitext(os.path.basename(path))[0]
        sheet = load_sheet(path)
        alpha = np.array(sheet)[..., 3] > 0
        if not alpha.any():
            print(f"  {name:12} пусто")
            continue

        col_has = alpha.any(axis=0)
        row_has = alpha.any(axis=1)
        cw, cw_score = detect_period(col_has)
        ch, ch_score = detect_period(row_has)
        if not cw or not ch:
            cw = ch = 16
            cw_score = ch_score = 0.0

        cols = sheet.width // cw
        rows = sheet.height // ch
        sprites = []
        for ry in range(rows):
            for rx in range(cols):
                cell = sheet.crop((rx * cw, ry * ch, (rx + 1) * cw, (ry + 1) * ch))
                bbox = cell.getbbox()
                if bbox is None:
                    continue
                sprites.append((f"{name.lower()}_{rx:02d}{ry:02d}", cell.crop(bbox)))

        if not sprites:
            print(f"  {name:12} нет спрайтов при {cw}x{ch}")
            continue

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

        atlas.save(os.path.join(OUT, name.lower() + "_atlas.png"))
        with open(os.path.join(OUT, name.lower() + "_atlas.json"), "w", encoding="utf-8") as fh:
            json.dump({"source": os.path.basename(path), "cell": [cw, ch], "regions": regions},
                      fh, ensure_ascii=False, indent=1)
        index[name] = {"cell": [cw, ch], "score": round(max(cw_score, ch_score), 2),
                       "count": len(sprites)}
        print(f"  {name:12} сетка {cw}x{ch} (сходство {max(cw_score, ch_score):.2f}), "
              f"спрайтов {len(sprites):4}")

    with open(os.path.join(OUT, "index.json"), "w", encoding="utf-8") as fh:
        json.dump(index, fh, ensure_ascii=False, indent=1)
    print(f"\nготово -> {OUT}")


if __name__ == "__main__":
    main()
