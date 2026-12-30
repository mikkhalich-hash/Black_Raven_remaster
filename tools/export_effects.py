"""Разбор спрайтов снарядов и эффектов «Чёрного Ворона».

УСТАРЕЛО: геометрия 8x8 исправлена, effects.json собран заново с PNG из
WMISC (см. docs/mechanics/SPRITES_WMISC.md). Запуск перезапишет данные старыми
8x16-размерами — не использовать без правки.

Источник — `data/wmisc.dat` и `data/wscreat1.dat`. Разметка взята из кода
вывода снарядов: `WLIK.A80`, процедура `WYbull` (таблица `WYbT`).

Где что лежит:

| Смещение | Что | Размер кадра | Байт на кадр |
|---|---|---:|---:|
| `wmisc.dat` + 3328 | стрелы, огонь, камень, снаряды | 8×16 | 16 |
| `wmisc.dat` + 0 (25*64) | волшебные звёздочки, 4 кадра | 16×32 | 64 |
| `wscreat1.dat` + 8608 | взрыв снаряда катапульты | 24×48 | 144 |

Индексы спрайтов в области 3328 (по 16 байт):
0..3 — стрелы по направлениям, 4..5 — огонь священника и волшебника,
6..7 — взрыв огня, 8..11 — камень катапульты по направлениям,
16 — снаряд стеногрыза, 17 — снаряд огненного дождя.

Запуск:
    python export_effects.py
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
ART = _repo("port", "assets", "art")

WMISC1 = 3328          # начало области 1x1 спрайтов в wmisc.dat
STARS_OFFSET = 25 * 64  # волшебные звёздочки в wmisc.dat
BOOM_OFFSET = 8608     # взрыв катапульты в wscreat1.dat

# Описание спрайтов: имя, файл, смещение, ширина, высота, кадров.
SPRITES = [
    ("arrow",     "wmisc.dat",    WMISC1 + 0 * 16, 8, 16, 4, "стрелы по направлениям"),
    ("fire",      "wmisc.dat",    WMISC1 + 4 * 16, 8, 16, 2, "огонь священника и волшебника"),
    ("fire_boom", "wmisc.dat",    WMISC1 + 6 * 16, 8, 16, 2, "взрыв огня"),
    ("stone",     "wmisc.dat",    WMISC1 + 8 * 16, 8, 16, 4, "камень катапульты по направлениям"),
    ("web",       "wmisc.dat",    WMISC1 + 16 * 16, 8, 16, 1, "снаряд стеногрыза"),
    ("rain",      "wmisc.dat",    WMISC1 + 17 * 16, 8, 16, 1, "снаряд огненного дождя"),
    ("stars",     "wmisc.dat",    STARS_OFFSET, 16, 32, 4, "волшебные звёздочки"),
    ("cat_boom",  "wscreat1.dat", BOOM_OFFSET, 24, 48, 3, "взрыв снаряда катапульты"),
]

# Типы снарядов из WMAIN.A80 (iy+4) и WYbT.
PROJECTILES = [
    (1,  "стрелы людей",            "arrow"),
    (2,  "стрелы кунгов",           "arrow"),
    (3,  "огонь священника",        "fire"),
    (4,  "взрыв огня волшебника",   "fire_boom"),
    (6,  "камень катапульты",       "stone"),
    (7,  "снаряд стеногрыза",       "web"),
    (8,  "огненный дождь",          "rain"),
    (9,  "волшебные звёздочки",     "stars"),
    (10, "взрыв камня катапульты",  "cat_boom"),
    (11, "взрыв здания",            "cat_boom"),
]


def sprite(raw, offset, w, h):
    """Кадр w×h: колонки по 8 пикселей, 2 байта на строку (маска, маска^данные)."""
    img = Image.new("L", (w, h))
    for y in range(h):
        for x in range(w):
            off = offset + (x // 8) * h * 2 + y * 2
            if off + 1 >= len(raw):
                continue
            v = (raw[off] ^ raw[off + 1]) ^ 0xFF
            img.putpixel((x, y), 0 if (v & (0x80 >> (x % 8))) else 255)
    return img


def main():
    if "--force" not in sys.argv:
        raise SystemExit(
            "УСТАРЕЛО: актуальный effects.json и цветные PNG собирает "
            "tools/gen_wmisc_sprites.py. Для принудительного запуска "
            "укажите --force")
    files = {
        "wmisc.dat": open(os.path.join(DATA, "wmisc.dat"), "rb").read(),
        "wscreat1.dat": open(os.path.join(DATA, "wscreat1.dat"), "rb").read(),
    }

    doc = {
        "version": 1,
        "source": "wmisc.dat, wscreat1.dat; разметка из WLIK.A80 (WYbull, WYbT)",
        "frame_rule": "колонки по 8 пикселей, 2 байта на строку: маска, маска^данные",
        "note": "1 — тело (в листах нулевые биты), как у юнитов",
        "sprites": [],
        "projectiles": [],
    }

    cells = []
    for name, fname, offset, w, h, count, note in SPRITES:
        raw = files[fname]
        doc["sprites"].append({
            "id": name,
            "file": fname,
            "offset": offset,
            "width": w,
            "height": h,
            "frames": count,
            "frame_bytes": (w // 8) * h * 2,
            "note": note,
        })
        for f in range(count):
            cells.append(sprite(raw, offset + f * (w // 8) * h * 2, w, h))

    for pid, pname, sprite_id in PROJECTILES:
        doc["projectiles"].append({"type": pid, "name": pname, "sprite": sprite_id})

    out_json = os.path.join(DATA, "effects.json")
    with open(out_json, "w", encoding="utf-8") as fh:
        json.dump(doc, fh, ensure_ascii=False, indent=1)
    print(f"записано {out_json}: спрайтов {len(SPRITES)}, типов снарядов {len(PROJECTILES)}")

    # Контактный лист для просмотра.
    S = 4
    width = sum(c.width * S + 6 for c in cells) + 6
    height = max(c.height for c in cells) * S + 12
    sheet = Image.new("L", (width, height), 70)
    x = 6
    for c in cells:
        sheet.paste(c.resize((c.width * S, c.height * S), Image.NEAREST), (x, 6))
        x += c.width * S + 6

    os.makedirs(ART, exist_ok=True)
    out_png = os.path.join(ART, "effects_sheet.png")
    sheet.save(out_png)
    print(f"записано {out_png}: {sheet.width}x{sheet.height}")


if __name__ == "__main__":
    main()
