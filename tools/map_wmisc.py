#!/usr/bin/env python3
"""Карта цветного листа WMISC: трупы, огонь, магия, снаряды.

Источники:
  * assets/art/sprites/WMISC.png — цветная копия WMISC.bmp (256x192);
  * assets/data/wmisc.dat — 28 кадров 16x16, 6 кадров 32x32, 18 кадров 8x8;
  * assets/data/wscreat1.dat + 8608 — 8 кадров 24x24 (хвост листа созданий).

Раскладка WMISC (подтверждена по пикселям, см. docs/mechanics/SPRITES_WMISC.md):
  строка 1: y=0,  16 кадров 16x16 — трупы;
  строка 2: y=16, 12 кадров 16x16 — дым, огонь, лечение;
  строка 3: y=32,  6 кадров 32x32 — магия кунгов, взрыв здания;
  строка 4: y=64, 18 кадров 8x8   — стрелы, огонь, камень, снаряды;
  строка 5: y=80,  8 кадров 24x24 — труп катапульты, магия, взрыв.

Запуск:
    python tools/map_wmisc.py --verify
    python tools/map_wmisc.py --json assets/art/units_bmp/wmisc_map.json
"""
from __future__ import annotations

import argparse
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "assets")
WM_PNG = os.path.join(ASSETS, "art", "sprites", "WMISC.png")

# Секции: id, y, ширина, высота, количество, файл .dat, смещение.
SECTIONS = [
    {"id": "corpses", "title": "Трупы", "y": 0, "w": 16, "h": 16, "count": 16,
     "file": "wmisc.dat", "offset": 0},
    {"id": "fire", "title": "Дым, огонь, лечение", "y": 16, "w": 16, "h": 16,
     "count": 12, "file": "wmisc.dat", "offset": 16 * 64},
    {"id": "big", "title": "Магия и взрыв здания 32x32", "y": 32, "w": 32, "h": 32,
     "count": 6, "file": "wmisc.dat", "offset": 28 * 64},
    {"id": "small", "title": "Снаряды 8x8", "y": 64, "w": 8, "h": 8, "count": 18,
     "file": "wmisc.dat", "offset": 28 * 64 + 6 * 256},
    {"id": "magic", "title": "Труп катапульты, магия, взрыв 24x24", "y": 80,
     "w": 24, "h": 24, "count": 8, "file": "wscreat1.dat", "offset": 8608},
]

# Названия по разметке пользователя + сверка с WLIK.A80 / WYbT.
NAMES = {
    "corpses": [
        "человек, почти истлел", "человек, кости", "человек, кости и плоть",
        "человек, свежий",
        "кунг, почти истлел", "кунг, кости", "кунг, кости и плоть",
        "кунг, свежий",
        "стеногрыз, почти истлел", "стеногрыз, средняя фаза",
        "стеногрыз, свежий",
        "звезда, полуразложилась", "лужа (общая)",
        "паук, полуразложился", "скорпион", "скелет",
    ],
    "fire": [
        "дым, фаза 1", "дым, фаза 2", "дым, фаза 3",
        "слабое пламя, фаза 1", "слабое пламя, фаза 2", "слабое пламя, фаза 3",
        "сильное пламя, фаза 1", "сильное пламя, фаза 2", "сильное пламя, фаза 3",
        "магия лечения, фаза 1", "магия лечения, фаза 2", "магия лечения, фаза 3",
    ],
    "big": [
        "магия волшебника кунгов, фаза 1", "магия волшебника кунгов, фаза 2",
        "магия волшебника кунгов, фаза 3",
        "взрыв здания, фаза 1", "взрыв здания, фаза 2", "взрыв здания, фаза 3",
    ],
    "small": [
        "стрела: вверх/вниз", "стрела: диагональ 10:30",
        "стрела: влево/вправо", "стрела: диагональ 16:30",
        "огонь священника, фаза 1", "огонь священника, фаза 2",
        "взрыв огня волшебника, фаза 1", "взрыв огня волшебника, фаза 2",
        "камень катапульты: юг", "камень катапульты: юго-восток",
        "камень катапульты: восток", "камень катапульты: северо-восток",
        "камень катапульты: север", "камень катапульты: северо-запад",
        "камень катапульты: запад", "камень катапульты: юго-запад",
        "снаряд стеногрыза (паутина)", "огненный дождь",
    ],
    "magic": [
        "труп катапульты", "магия священника", "магия щита, фаза 1",
        "магия щита, фаза 2", "магия щита, фаза 3",
        "взрыв катапульты, фаза 1", "взрыв катапульты, фаза 2",
        "взрыв катапульты, фаза 3",
    ],
}

# Где спрайт используется в игре (по WLIK.A80, WYbT).
USAGE = {
    "corpses": {i: f"труп, вид {i}" for i in range(16)},
    "fire": {},
    "big": {
        0: "снаряд 12: магия кунгов",
        1: "снаряд 12: магия кунгов",
        2: "снаряд 12: магия кунгов",
        3: "снаряд 11: взрыв здания",
        4: "снаряд 11: взрыв здания",
        5: "снаряд 11: взрыв здания",
    },
    "small": {
        0: "снаряд 1/2: стрелы",
        1: "снаряд 1/2: стрелы",
        2: "снаряд 1/2: стрелы",
        3: "снаряд 1/2: стрелы",
        4: "снаряд 3/5: огонь",
        5: "снаряд 3/5: огонь",
        6: "снаряд 4: взрыв огня",
        7: "снаряд 4: взрыв огня",
        16: "снаряд 7: паутина стеногрыза",
        17: "снаряд 8: огненный дождь",
    },
    "magic": {
        1: "снаряд 13: магия священника",
        2: "снаряд 14: магия щита",
        3: "снаряд 14: магия щита",
        4: "снаряд 14: магия щита",
        5: "снаряд 10: взрыв камня катапульты",
        6: "снаряд 10: взрыв камня катапульты",
        7: "снаряд 10: взрыв камня катапульты",
    },
}
for i in range(8, 16):
    USAGE["small"][i] = f"снаряд 6: камень катапульты, направление {i - 8}"
USAGE["fire"][9] = "снаряд 9: волшебные звёздочки"


def build_sprites() -> list[dict]:
    out = []
    for sec in SECTIONS:
        names = NAMES[sec["id"]]
        usage = USAGE.get(sec["id"], {})
        for i in range(sec["count"]):
            out.append({
                "section": sec["id"],
                "index": i,
                "x": i * sec["w"],
                "y": sec["y"],
                "w": sec["w"],
                "h": sec["h"],
                "name": names[i] if i < len(names) else "",
                "game": usage.get(i, ""),
            })
    return out


def dat_bytes(name: str) -> bytes:
    with open(os.path.join(ASSETS, "data", name), "rb") as fh:
        return fh.read()


def dat_body(raw: bytes, offset: int, w: int, h: int) -> list[list[bool]]:
    out = [[False] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            off = offset + (x // 8) * h * 2 + y * 2
            v = (raw[off] ^ raw[off + 1]) ^ 0xFF
            out[y][x] = not bool(v & (0x80 >> (x % 8)))
    return out


def verify(sprites: list[dict]) -> int:
    from PIL import Image
    img = Image.open(WM_PNG).convert("RGB")
    px = img.load()
    BG = (228, 0, 255)
    files = {name: dat_bytes(name) for name in ("wmisc.dat", "wscreat1.dat")}
    bad = 0
    for sp in sprites:
        sec = next(s for s in SECTIONS if s["id"] == sp["section"])
        raw = files[sec["file"]]
        fb = (sp["w"] // 8) * sp["h"] * 2
        body = dat_body(raw, sec["offset"] + sp["index"] * fb, sp["w"], sp["h"])
        miss = 0
        for y in range(sp["h"]):
            for x in range(sp["w"]):
                col = px[sp["x"] + x, sp["y"] + y] != BG
                if body[y][x] and not col:
                    miss += 1
        if miss:
            bad += 1
            print(f"{sp['section']}[{sp['index']}] дыр {miss}")
    print(f"проверено {len(sprites)} спрайтов, проблемных {bad}")
    return bad


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--verify", action="store_true")
    ap.add_argument("--json")
    args = ap.parse_args()
    sprites = build_sprites()
    if args.verify:
        return 1 if verify(sprites) else 0
    if args.json:
        doc = {
            "version": 1,
            "source": "WMISC.bmp / WMISC.png, wmisc.dat, wscreat1.dat",
            "background": [228, 0, 255],
            "sections": SECTIONS,
            "sprites": sprites,
        }
        os.makedirs(os.path.dirname(os.path.abspath(args.json)), exist_ok=True)
        with open(args.json, "w", encoding="utf-8") as fh:
            json.dump(doc, fh, ensure_ascii=False, indent=1)
        print("записано", args.json)
        return 0
    ap.print_help()
    return 0


if __name__ == "__main__":
    sys.exit(main())
