"""Контактный лист спрайтов юнитов: обычные и перевёрнутые по вертикали.

Нужен, чтобы глазами определить ориентацию кадра: в листах .dat фигура
образуется нулевыми битами, а единицы — фон. Скрипт печатает таблицу
«тип × (обычный / перевёрнутый)» в PNG для сравнения.

Запуск:
    python unit_orientation.py
"""

import os

from PIL import Image


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


DATA = _repo("port", "assets", "data")
OUT = _repo("port", "build", "units_orientation.png")

# Таблицы из WMAPPER2.CPP (hshift, htyp)
HSHIFT = [0, 1536, 2560, 3584, 4608, 6144, 7680, 9216, 12672,
          0, 1536, 2560, 3584, 4608, 6144, 7680, 9216, 12672,
          0, 1536, 3072, 4608, 6144, 7168, 8192, 0, 1440]
HTYP = [1, 1, 1, 1, 1, 1, 1, 3, 3,
        1, 1, 1, 1, 1, 1, 1, 3, 3,
        1, 1, 1, 1, 1, 1, 2,
        2, 2]

SCALE = 8


def sheet_for(t, sheets):
    if t <= 8:
        return sheets["hum"]
    if t <= 17:
        return sheets["orc"]
    if t <= 24:
        return sheets["creat1"]
    return sheets["creat2"]


def pix(sheet, t, frame, x, y):
    """Пиксель фигуры: True — рисовать."""
    nxt = 16 if HTYP[t] > 1 else 0
    base = HSHIFT[t] + frame * (80 if HTYP[t] > 1 else 64)
    off = base + (0 if x < 8 else 32 + nxt) + y * 2
    if off + 1 >= len(sheet):
        return False
    v = (sheet[off] ^ sheet[off + 1]) ^ 0xFF
    b = x if x < 8 else x - 8
    return not bool(v & (0x80 >> b))   # инверсия: фигура = нули


def main():
    sheets = {
        "hum": open(os.path.join(DATA, "wshum.dat"), "rb").read(),
        "orc": open(os.path.join(DATA, "wsorc.dat"), "rb").read(),
        "creat1": open(os.path.join(DATA, "wscreat1.dat"), "rb").read(),
        "creat2": open(os.path.join(DATA, "wscreat2.dat"), "rb").read(),
    }
    types = list(range(27))
    cell = 16 * SCALE
    pad = 4
    w = len(types) * (cell + pad) + pad
    h = 2 * (cell + pad) + pad

    img = Image.new("RGB", (w, h), (20, 20, 28))
    for row, flipped in ((0, False), (1, True)):
        for col, t in enumerate(types):
            sheet = sheet_for(t, sheets)
            for y in range(16):
                sy = 15 - y if flipped else y
                for x in range(16):
                    if pix(sheet, t, 0, x, sy):
                        x0 = pad + col * (cell + pad) + x * SCALE
                        y0 = pad + row * (cell + pad) + y * SCALE
                        for dy in range(SCALE):
                            for dx in range(SCALE):
                                img.putpixel((x0 + dx, y0 + dy), (255, 255, 255))
    img.save(OUT)
    print(f"записано {OUT}: {w}x{h}, рядов 2 (обычный / перевёрнутый), типов {len(types)}")


if __name__ == "__main__":
    main()
