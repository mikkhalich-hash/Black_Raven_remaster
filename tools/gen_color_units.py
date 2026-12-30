#!/usr/bin/env python3
"""Карта цветных спрайтов юнитов: цветные листы BMP -> кадры игры.

Зачем: в игре спрайты юнитов берутся из однобитных листов .dat и тонируются
цветом стороны. Цветные исходники лежат отдельно: PNG-копии листов
WHUM1/WHUM2/WORC1/WORC2/WCREAT1/WCREAT2 (port/assets/art/sprites),
снятые с цветных BMP NedoOS-версии. Скрипт описывает, где в этих листах
лежит каждый кадр каждого типа, проверяет соответствие по пикселям и умеет
собрать готовые полосы кадров assets/sprites/units/<id>.png.

Геометрия взята из конвертера автора WHERO.CPP:
  * spr2x2      — 16 кадров 16x16 в полосе 16 строк;
  * spr2x2ext   — 16 кадров + 8 кадров (удар) в двух полосах;
  * spr3x3ext   — 24 кадра 24x24 в четырёх полосах (8+8+4+4);
  * spr2x3ext_compr — 15 кадров 16x24 (10 + 5) для высоких существ.
Порядок кадров в .dat: кадр = направление*2 + шаг, удар = 16 + направление.

Формат .dat (core/sprites.cpp): колонки по 8 пикселей, на строку колонки
два байта (маска, маска^данные), пиксель = (b1^b2)^0xFF, бит 0x80 — левый.

Цветные листы: 256x192, палитра EGA, фон — пурпурный (228, 0, 255).
Тело в цветном листе залито цветом (в .dat внутри тела дырки), поэтому
проверка «каждый пиксель тела .dat непрозрачен в цветном листе» даёт
0 расхождений на всех кадрах, кроме известных 1-3 пикселей.

Запуск:
    python tools/gen_color_units.py                 # проверка и сводка
    python tools/gen_color_units.py --verify        # только проверка
    python tools/gen_color_units.py --map-json ... --map-csv ...
    python tools/gen_color_units.py --strips DIR    # полосы кадров PNG
    python tools/gen_color_units.py --strips assets/sprites/units --apply
"""
from __future__ import annotations

import argparse
import csv
import json
import os
import sys
from dataclasses import dataclass

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "assets")
ART = os.path.join(ASSETS, "art", "sprites")
DATA = os.path.join(ASSETS, "data")

# Пурпурный фон цветных листов (BMP, палитра EGA). Не «маджента» 255,0,255:
# в файлах именно 228,0,255 — сравниваем точно, чтобы не съесть цвета.
BG = (228, 0, 255)

# Единственный синий пиксель (0,0,170) в WCREAT2.png (88,3) — артефакт:
# в .dat на этом месте фон. Считаем его прозрачным, как и фон.
ARTIFACTS = {(0, 0, 170)}

# Цветные листы: имя -> файл, размер.
SHEETS = {
    "WHUM1": "WHUM1.png",
    "WHUM2": "WHUM2.png",
    "WORC1": "WORC1.png",
    "WORC2": "WORC2.png",
    "WCREAT1": "WCREAT1.png",
    "WCREAT2": "WCREAT2.png",
}

# Раскладка кадров по типам: id -> (лист, вид, база Y, ширина, высота, кадров)
#   plain  — 16 кадров 16x16 подряд (spr2x2)
#   ext16  — 16 кадров + 8 кадров удара (spr2x2ext), 16x16
#   ext24  — 24 кадра 24x24 в полосах 8+8+4+4 (spr3x3ext)
#   compr  — 15 кадров 16x24: 10 + 5 (spr2x3ext_compr)
LAYOUT: dict[int, tuple[str, str, int, int, int, int]] = {
    0: ("WHUM1", "ext16", 0, 16, 16, 24),
    1: ("WHUM1", "plain", 32, 16, 16, 16),
    2: ("WHUM1", "plain", 48, 16, 16, 16),
    3: ("WHUM1", "plain", 64, 16, 16, 16),
    4: ("WHUM1", "ext16", 80, 16, 16, 24),
    5: ("WHUM1", "ext16", 112, 16, 16, 24),
    6: ("WHUM1", "ext16", 144, 16, 16, 24),
    7: ("WHUM2", "ext24", 0, 24, 24, 24),
    8: ("WHUM2", "ext24", 96, 24, 24, 24),
    9: ("WORC1", "ext16", 0, 16, 16, 24),
    10: ("WORC1", "plain", 32, 16, 16, 16),
    11: ("WORC1", "plain", 48, 16, 16, 16),
    12: ("WORC1", "plain", 64, 16, 16, 16),
    13: ("WORC1", "ext16", 80, 16, 16, 24),
    14: ("WORC1", "ext16", 112, 16, 16, 24),
    15: ("WORC1", "ext16", 144, 16, 16, 24),
    16: ("WORC2", "ext24", 0, 24, 24, 24),
    17: ("WORC2", "ext24", 96, 24, 24, 24),
    18: ("WCREAT1", "ext16", 0, 16, 16, 24),
    19: ("WCREAT1", "ext16", 32, 16, 16, 24),
    20: ("WCREAT1", "ext16", 64, 16, 16, 24),
    21: ("WCREAT1", "ext16", 96, 16, 16, 24),
    22: ("WCREAT1", "plain", 128, 16, 16, 16),
    23: ("WCREAT1", "plain", 144, 16, 16, 16),
    24: ("WCREAT2", "compr", 0, 16, 24, 15),
    25: ("WCREAT2", "compr", 48, 16, 24, 15),
    26: ("WCREAT2", "compr", 96, 16, 24, 15),
}

# Где лежат те же кадры в .dat (для сверки). Для типов 23-26 — исправленная
# раскладка, а не та, что сейчас в units_sprites.json (см. docs/mechanics/SPRITES_COLOR.md).
# id -> (лист, смещение, ширина, высота, кадров)
HUM_SHIFT = [0, 1536, 2560, 3584, 4608, 6144, 7680, 9216, 12672]
DAT: dict[int, tuple[str, int, int, int, int]] = {
    # люди 0..8
    0: ("hum", HUM_SHIFT[0], 16, 16, 24),
    1: ("hum", HUM_SHIFT[1], 16, 16, 16),
    2: ("hum", HUM_SHIFT[2], 16, 16, 16),
    3: ("hum", HUM_SHIFT[3], 16, 16, 16),
    4: ("hum", HUM_SHIFT[4], 16, 16, 24),
    5: ("hum", HUM_SHIFT[5], 16, 16, 24),
    6: ("hum", HUM_SHIFT[6], 16, 16, 24),
    7: ("hum", HUM_SHIFT[7], 24, 24, 24),
    8: ("hum", HUM_SHIFT[8], 24, 24, 24),
    # кунги 9..17 — те же смещения
    9: ("orc", HUM_SHIFT[0], 16, 16, 24),
    10: ("orc", HUM_SHIFT[1], 16, 16, 16),
    11: ("orc", HUM_SHIFT[2], 16, 16, 16),
    12: ("orc", HUM_SHIFT[3], 16, 16, 16),
    13: ("orc", HUM_SHIFT[4], 16, 16, 24),
    14: ("orc", HUM_SHIFT[5], 16, 16, 24),
    15: ("orc", HUM_SHIFT[6], 16, 16, 24),
    16: ("orc", HUM_SHIFT[7], 24, 24, 24),
    17: ("orc", HUM_SHIFT[8], 24, 24, 24),
    # создания
    18: ("creat1", 0, 16, 16, 24),
    19: ("creat1", 1536, 16, 16, 24),
    20: ("creat1", 3072, 16, 16, 24),
    21: ("creat1", 4608, 16, 16, 24),
    22: ("creat1", 6144, 16, 16, 16),
    23: ("grizold", 0, 16, 16, 16),
    24: ("creat1", 7168, 16, 24, 15),
    25: ("creat2", 0, 16, 24, 15),
    26: ("creat2", 1440, 16, 24, 15),
}

# Пояснения к типам, у которых есть особенность.
NOTES = {
    23: "16x16, 16 кадров: блок WCREAT1 (строки 144..159), файл wgrizold.dat. "
        "В текущем units_sprites.json тип 23 ошибочно указывает на высокий блок "
        "16x24 из wscreat1.dat (строки 0..47 WCREAT2) — это костолом.",
    24: "16x24, 15 кадров: блок WCREAT2 строки 0..47 (костолом). "
        "В текущем units_sprites.json стоит wscreat2.dat offset 0 — это демон.",
    25: "16x24, 15 кадров: блок WCREAT2 строки 48..95 (демон). "
        "В текущем units_sprites.json стоит wscreat2.dat offset 1440 — это стеногрыз.",
    26: "16x24, 15 кадров: блок WCREAT2 строки 96..143 (стеногрыз). "
        "Раньше рисовался спрайтом демона; теперь источник найден.",
}

# В блоке высоких существ 24 спрайта: 15 используемых (10 ходьбы по 5
# направлениям x 2 шага + 5 удара) и 9 дополнительных, которых нет в .dat.
EXTRA_TALL = "В блоке 16x24 цветного листа 24 спрайта: 15 используемых "\
             "(10 ходьбы по 5 направлениям x 2 + 5 удара) и 9 дополнительных."


def frame_rects(kind: str, base: int, w: int, h: int) -> list[tuple[int, int, int, int]]:
    """Прямоугольники кадров в цветном листе, в порядке кадров .dat."""
    if kind == "plain":
        return [(i * w, base, w, h) for i in range(16)]
    if kind == "ext16":
        return ([(i * 16, base, 16, 16) for i in range(16)]
                + [(i * 32, base + 16, 16, 16) for i in range(8)])
    if kind == "ext24":
        return ([(i * 24, base, 24, 24) for i in range(8)]
                + [(i * 24, base + 48, 24, 24) for i in range(8)]
                + [(i * 48, base + 24, 24, 24) for i in range(4)]
                + [(i * 48, base + 72, 24, 24) for i in range(4)])
    if kind == "compr":
        return ([(i * 16, base, 16, 24) for i in range(10)]
                + [(i * 32, base + 24, 16, 24) for i in range(5)])
    raise ValueError(f"неизвестная раскладка: {kind}")


def load_catalog() -> dict:
    with open(os.path.join(DATA, "units_sprites.json"), encoding="utf-8") as fh:
        return json.load(fh)


def load_dat_bytes(name: str) -> bytes | None:
    """Читает лист .dat по имени. Для grizold — из br_src, если он есть."""
    files = {
        "hum": "wshum.dat",
        "orc": "wsorc.dat",
        "creat1": "wscreat1.dat",
        "creat2": "wscreat2.dat",
    }
    if name == "grizold":
        candidates = [
            os.path.join(DATA, "wgrizold.dat"),
            os.path.join(ROOT, "..", "br_src", "W3", "DATA", "WGRIZOLD.DAT"),
        ]
    else:
        candidates = [os.path.join(DATA, files[name])]
    for path in candidates:
        if os.path.exists(path):
            with open(path, "rb") as fh:
                return fh.read()
    return None


def dat_body(sheet: bytes, offset: int, w: int, h: int,
             frame: int) -> list[list[bool]]:
    """Тело кадра .dat: True там, где рисуются чернила (core/sprites.cpp)."""
    rows = h
    frame_bytes = w // 8 * rows * 2
    base = offset + frame * frame_bytes
    out = [[False] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            col, bit = divmod(x, 8)
            off = base + col * (rows * 2) + y * 2
            v = (sheet[off] ^ sheet[off + 1]) ^ 0xFF
            out[y][x] = not bool(v & (0x80 >> bit))
    return out


def color_mask(img: Image.Image, rect: tuple[int, int, int, int]) -> list[list[bool]]:
    x0, y0, w, h = rect
    px = img.load()
    return [[px[x0 + x, y0 + y] != BG for x in range(w)] for y in range(h)]


def src_image(name: str) -> Image.Image:
    return Image.open(os.path.join(ART, SHEETS[name])).convert("RGB")


def build_strip(t: int, images: dict[str, Image.Image],
                mirror_fill: bool = False) -> Image.Image:
    """Полоса кадров типа: width*frames, height, RGBA с прозрачным фоном."""
    src, kind, base, w, h, frames = LAYOUT[t]
    rects = frame_rects(kind, base, w, h)[:frames]
    img = images[src]
    dat_name, offset, dw, dh, _ = DAT[t]
    sheet = load_dat_bytes(dat_name)
    bodies = []
    for i in range(frames):
        body = (dat_body(sheet, offset, dw, dh, i)
                if sheet is not None and (dw, dh) == (w, h) else None)
        bodies.append(crop_rgba(img, rects[i], body))

    if mirror_fill and t in (24, 25, 26):
        # Оригинальный XPUT для раскладки 3x2 (WLIB2X3.A80): только 5
        # направлений (0..4), направления 5..7 — их зеркала (8-dir).
        # Из 15 кадров .dat первые 10 — ходьба (5 dir x 2 шага), 10..14 —
        # удары. Собираем привычную движку раскладку: 16 кадров ходьбы
        # (8 направлений x 2) + 8 кадров удара (по направлению).
        strip = Image.new("RGBA", (w * 24, h), (0, 0, 0, 0))
        for direction in range(8):
            canonical = direction if direction < 5 else 8 - direction
            mirrored = direction >= 5
            for step in range(2):
                piece = bodies[canonical * 2 + step]
                if mirrored:
                    piece = piece.transpose(Image.FLIP_LEFT_RIGHT)
                strip.paste(piece, ((direction * 2 + step) * w, 0))
            attack = bodies[10 + canonical]
            if mirrored:
                attack = attack.transpose(Image.FLIP_LEFT_RIGHT)
            strip.paste(attack, ((16 + direction) * w, 0))
        return strip
    strip = Image.new("RGBA", (w * frames, h), (0, 0, 0, 0))
    for i, piece in enumerate(bodies):
        strip.paste(piece, (i * w, 0))
    return strip


def crop_rgba(img: Image.Image, rect: tuple[int, int, int, int],
              body: list[list[bool]] | None = None) -> Image.Image:
    """Вырезает кадр и делает пурпурный фон прозрачным.

    Если передан body (тело из .dat), недостающие пиксели тела чинятся цветом
    ближайшего соседа: в цветных листах на месте тела изредка остаётся фон
    (5 пикселей на все 26 типов). Так силуэт совпадает с оригиналом.
    """
    x0, y0, w, h = rect
    piece = img.crop((x0, y0, x0 + w, y0 + h)).convert("RGBA")
    px = piece.load()
    for y in range(piece.height):
        for x in range(piece.width):
            r, g, b, _ = px[x, y]
            if (r, g, b) == BG or (r, g, b) in ARTIFACTS:
                px[x, y] = (0, 0, 0, 0)
    if body:
        for y in range(piece.height):
            for x in range(piece.width):
                if body[y][x] and px[x, y][3] == 0:
                    found = None
                    for radius in range(1, 5):
                        for dy in range(-radius, radius + 1):
                            for dx in range(-radius, radius + 1):
                                nx, ny = x + dx, y + dy
                                if (0 <= nx < piece.width and 0 <= ny < piece.height
                                        and px[nx, ny][3] > 0):
                                    found = px[nx, ny]
                                    break
                            if found:
                                break
                        if found:
                            break
                    px[x, y] = found if found else (0, 0, 0, 255)
    return piece


def verify(catalog: dict, images: dict[str, Image.Image]) -> int:
    """Сверяет каждый кадр .dat с цветным листом.

    Возвращает число типов с существенными расхождениями. Единичные пиксели
    (на все листы их 5) считаются нормой: цветной художник оставил там фон,
    генератор чинит их по телу из .dat.
    """
    problems = 0
    total_missing = 0
    print("тип лист      размер  кадров  тело-дыр  заливка")
    for t in sorted(LAYOUT):
        src, kind, base, w, h, frames = LAYOUT[t]
        dat_name, offset, dw, dh, dframes = DAT[t]
        sheet = load_dat_bytes(dat_name)
        if sheet is None:
            print(f"{t:3d} {src:8s} {w}x{h:<3d} {frames:2d}      "
                  f"нет .dat ({dat_name}) — сверка пропущена")
            continue
        rects = frame_rects(kind, base, w, h)[:frames]
        img = images[src]
        missing = extra = 0
        for f, rect in enumerate(rects):
            body = dat_body(sheet, offset, dw, dh, f)
            mask = color_mask(img, rect)
            for yy in range(h):
                for xx in range(w):
                    if body[yy][xx] and not mask[yy][xx]:
                        missing += 1
                    elif mask[yy][xx] and not body[yy][xx]:
                        extra += 1
        status = "" if missing <= 4 else "  <-- ПРОВЕРИТЬ"
        if missing > 4:
            problems += 1
        total_missing += missing
        print(f"{t:3d} {src:8s} {w}x{h:<3d} {frames:2d}      "
              f"{missing:6d}  {extra:7d}{status}")
    print(f"\nвсего пикселей тела без цвета: {total_missing} "
          f"(чинятся при сборке полос)")
    return problems


def extra_cells(kind: str, base: int) -> list[tuple[int, int, int, int]]:
    """Спрайты блока, которых нет в .dat (у высоких существ — кадры атаки)."""
    if kind != "compr":
        return []
    return ([(160 + 16 * i, base, 16, 24) for i in range(6)]
            + [(160 + 32 * i, base + 24, 16, 24) for i in range(3)])


def write_map_json(path: str, catalog: dict) -> None:
    types = []
    for t in sorted(LAYOUT):
        src, kind, base, w, h, frames = LAYOUT[t]
        dat_name, offset, dw, dh, dframes = DAT[t]
        unit = catalog["units"][t]
        rects = frame_rects(kind, base, w, h)
        extra = extra_cells(kind, base)
        entry = {
            "id": t,
            "name": unit.get("name", ""),
            "role": unit.get("role", ""),
            "source": {
                "png": src,
                "file": SHEETS[src],
                "layout": kind,
                "block_y": base,
                "dat_sheet": dat_name,
                "dat_offset": offset,
            },
            "size": [w, h],
            "frames_color": len(rects) + len(extra),
            "frames_dat": dframes,
            "frames": [
                {"frame": i, "x": x, "y": y, "w": rw, "h": rh}
                for i, (x, y, rw, rh) in enumerate(rects)
            ],
        }
        if extra:
            entry["extra_cells"] = [
                {"x": x, "y": y, "w": ew, "h": eh} for x, y, ew, eh in extra
            ]
            entry["extra_note"] = EXTRA_TALL
        if t in NOTES:
            entry["note"] = NOTES[t]
        types.append(entry)
    doc = {
        "version": 1,
        "source": "WHERO.CPP (раскладка листов), цветные BMP NedoOS "
                  "(port/assets/art/sprites), сверка с .dat",
        "background": list(BG),
        "frame_rule": "кадр = направление*2 + шаг; удар = 16 + направление",
        "sheets": {k: {"file": v, "size": [256, 192]} for k, v in SHEETS.items()},
        "types": types,
    }
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "w", encoding="utf-8") as fh:
        json.dump(doc, fh, ensure_ascii=False, indent=1)
    print(f"карта: {path}")


def write_map_csv(path: str, catalog: dict) -> None:
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "w", encoding="utf-8-sig", newline="") as fh:
        wr = csv.writer(fh, delimiter=";")
        wr.writerow(["type", "name", "color_sheet", "layout", "frame",
                     "x", "y", "w", "h", "dat_sheet", "dat_offset"])
        for t in sorted(LAYOUT):
            src, kind, base, w, h, frames = LAYOUT[t]
            dat_name, offset, dw, dh, dframes = DAT[t]
            unit = catalog["units"][t]
            for i, (x, y, rw, rh) in enumerate(frame_rects(kind, base, w, h)):
                wr.writerow([t, unit.get("name", ""), src, kind, i,
                             x, y, rw, rh, dat_name, offset])
    print(f"таблица: {path}")


def write_strips(out_dir: str, catalog: dict, images: dict[str, Image.Image],
                 mirror_fill: bool) -> None:
    os.makedirs(out_dir, exist_ok=True)
    for t in sorted(LAYOUT):
        strip = build_strip(t, images, mirror_fill)
        path = os.path.join(out_dir, f"{t}.png")
        strip.save(path)
        print(f"  {t:2d}.png {strip.width}x{strip.height} кадров "
              f"{strip.width // LAYOUT[t][3]}")
    print(f"полосы: {out_dir}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--verify", action="store_true", help="только сверка с .dat")
    ap.add_argument("--map-json", help="записать карту кадров в JSON")
    ap.add_argument("--map-csv", help="записать плоскую таблицу кадров в CSV")
    ap.add_argument("--strips", help="каталог для полос кадров PNG")
    ap.add_argument("--apply", action="store_true",
                    help="разрешить запись в assets/sprites/units")
    ap.add_argument("--mirror-fill", action="store_true",
                    help="собрать для типов 24..26 8 направлений (зеркала) и 8 ударов")
    args = ap.parse_args()

    catalog = load_catalog()
    images = {name: src_image(name) for name in SHEETS}

    problems = verify(catalog, images)
    if args.map_json:
        write_map_json(args.map_json, catalog)
    if args.map_csv:
        write_map_csv(args.map_csv, catalog)
    if args.strips:
        target = os.path.abspath(args.strips)
        units_dir = os.path.abspath(os.path.join(ASSETS, "sprites", "units"))
        if target == units_dir and not args.apply:
            print("отказ: запись в assets/sprites/units без --apply", file=sys.stderr)
            return 2
        write_strips(args.strips, catalog, images, args.mirror_fill)
    return 1 if problems else 0


if __name__ == "__main__":
    raise SystemExit(main())
