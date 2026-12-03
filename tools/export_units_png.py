"""Экспорт спрайтов юнитов в PNG для просмотра.

Файл .dat остаётся источником правды; PNG — только для глаз: посмотреть
все кадры, показать художнику, сравнить с оригиналом.

Раскладка: строка на тип юнита, в строке все кадры подряд.
Цвета берутся из палитры стороны (человеческие — людям, кунгам — красные).

Запуск:
    python export_units_png.py            # все типы
    python export_units_png.py 25 26      # только указанные
"""

import json
import os
import sys

from PIL import Image


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


DATA = _repo("port", "assets", "data")
OUT = _repo("port", "assets", "art", "units_sheet.png")
SCALE = 2


def load_sheets():
    names = {"hum": "wshum.dat", "orc": "wsorc.dat",
             "creat1": "wscreat1.dat", "creat2": "wscreat2.dat"}
    return {k: open(os.path.join(DATA, v), "rb").read() for k, v in names.items()}


def pixel(sheet, u, frame, x, y):
    """Пиксель кадра: True — тело (в листах это нулевые биты)."""
    cols, rows = u["cols"], u["rows"]
    fb = cols * rows * 2
    base = u["offset"] + frame * fb
    col = x // 8
    bit = x % 8
    off = base + col * rows * 2 + y * 2
    if off + 1 >= len(sheet):
        return False
    v = (sheet[off] ^ sheet[off + 1]) ^ 0xFF
    return (v & (0x80 >> bit)) == 0


def frame_image(sheet, u, frame, mirror_map, ink, paper):
    """Собирает кадр; недостающие кадры зеркалит по таблице."""
    cols, rows = u["cols"], u["rows"]
    width = cols * 8
    mirrored = frame >= u["frames"]
    source = frame
    if mirrored:
        steps = u["steps"]
        d = (frame // steps) % u["directions"]
        st = frame % steps
        source = mirror_map[d] * steps + st
        if source >= u["frames"]:
            source %= u["frames"]

    img = Image.new("RGB", (width, rows), paper)
    for y in range(rows):
        for x in range(width):
            sx = (width - 1 - x) if mirrored else x
            if pixel(sheet, u, source, sx, y):
                img.putpixel((x, y), ink)
    return img


def main():
    doc = json.load(open(os.path.join(DATA, "units_sprites.json"), encoding="utf-8"))
    sheets = load_sheets()
    pal = doc["palettes"]["humans"]
    ink = tuple(int(pal["ink"][i:i + 2], 16) for i in (1, 3, 5))
    paper = tuple(int(pal["paper"][i:i + 2], 16) for i in (1, 3, 5))

    wanted = {int(a) for a in sys.argv[1:] if a.isdigit()}
    units = [u for u in doc["units"] if not wanted or u["id"] in wanted]

    rows = []
    for u in units:
        total = u.get("full_frames", u["frames"]) if u.get("mirror_fill") else u["frames"]
        mirror_map = u.get("mirror_map") or [(8 - d) % 8 for d in range(8)]
        cells = [frame_image(sheets[u["sheet"]], u, f, mirror_map, ink, paper)
                 for f in range(total)]
        row = Image.new("RGB", (sum(c.width for c in cells) + 2 * len(cells), 24),
                        (0, 0, 0))
        x = 0
        for c in cells:
            row.paste(c, (x, 0))
            x += c.width + 2
        rows.append((u, row))

    width = max(r.width for _, r in rows)
    height = 26 * len(rows)
    sheet = Image.new("RGB", (width, height), (20, 20, 28))
    for i, (u, row) in enumerate(rows):
        sheet.paste(row, (0, i * 26))

    sheet = sheet.resize((width * SCALE, height * SCALE), Image.NEAREST)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    sheet.save(OUT)
    print(f"записано {OUT}: {len(rows)} типов, {sheet.width}x{sheet.height}")
    for u, row in rows:
        total = u.get("full_frames", u["frames"]) if u.get("mirror_fill") else u["frames"]
        print(f"  {u['id']:2} {u['name'][:20]:20} кадров {total}")


if __name__ == "__main__":
    main()
