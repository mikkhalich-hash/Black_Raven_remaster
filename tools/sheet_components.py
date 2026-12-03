"""Анализ листов спрайтов связными компонентами: реальные размеры спрайтов."""

import collections
import glob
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


def components(mask):
    """Простая разметка связных областей (4-связность)."""
    h, w = mask.shape
    label = np.zeros((h, w), dtype=np.int32)
    cur = 0
    boxes = []
    for y in range(h):
        for x in range(w):
            if not mask[y, x] or label[y, x]:
                continue
            cur += 1
            stack = [(y, x)]
            label[y, x] = cur
            minx = maxx = x
            miny = maxy = y
            count = 0
            while stack:
                cy, cx = stack.pop()
                count += 1
                if cx < minx: minx = cx
                if cx > maxx: maxx = cx
                if cy < miny: miny = cy
                if cy > maxy: maxy = cy
                for ny, nx in ((cy - 1, cx), (cy + 1, cx), (cy, cx - 1), (cy, cx + 1)):
                    if 0 <= ny < h and 0 <= nx < w and mask[ny, nx] and not label[ny, nx]:
                        label[ny, nx] = cur
                        stack.append((ny, nx))
            boxes.append((maxx - minx + 1, maxy - miny + 1, count))
    return boxes


def main():
    for path in sorted(glob.glob(os.path.join(GAME, "images", "*.bmp"))):
        name = os.path.splitext(os.path.basename(path))[0]
        im = Image.open(path).convert("RGB")
        a = np.array(im)
        r, g, b = a[..., 0].astype(int), a[..., 1].astype(int), a[..., 2].astype(int)
        mask = ~((r > 200) & (b > 200) & (g < 90))
        boxes = components(mask)
        if not boxes:
            print(f"{name:12} пусто")
            continue
        sizes = collections.Counter((w, h) for w, h, _ in boxes)
        top = sizes.most_common(4)
        print(f"{name:12} {len(boxes):4} компонент, частые размеры: "
              + ", ".join(f"{w}x{h}×{c}" for (w, h), c in top))


if __name__ == "__main__":
    main()
