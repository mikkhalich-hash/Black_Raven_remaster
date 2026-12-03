"""
Разбор спрайтов Black Raven через nedores.

nedores превращает пару BMP+DAT в ассемблерный источник, где спрайты идут
подряд. Формат записи (проверяется на реальных данных):

    <метка>
    db <ширина в пикселях>
    db <высота в строках>
    построчно: db <маска>, <данные>   (по ceil(w/8) байт каждого вида)

Маска — это AND-маска прозрачности (1 = прозрачно), данные — OR-слой.

Скрипт:
  1) прогоняет nedores для всех пар images/*.bmp + images/*.dat;
  2) разбирает .ast на записи и проверяет, что размеры сходятся;
  3) рендерит каждый спрайт в RGBA (белый по прозрачному фону);
  4) собирает атлас и JSON с прямоугольниками.

Запуск:
    python port/tools/spr_extract.py --src br_port/src/release/nedogame --out port/assets/art/units
"""

from __future__ import annotations

import argparse
import json
import math
import os
import shutil
import subprocess
import tempfile

from PIL import Image, ImageDraw


def parse_ast(path: str) -> list[dict]:
    """Возвращает список записей: метка, ширина, высота, список строк (маска, данные)."""
    records: list[dict] = []
    cur: dict | None = None
    pending: list[int] = []

    def flush_bytes(rec: dict, values: list[int]) -> None:
        """
        Раскладывает поток байт записи на заголовок и строки.

        Встречаются два вида записей:
          * 34 байта — заголовок (ширина, высота) + h строк по (маска, данные);
          * 32 байта — те же строки, но без заголовка: размер 8x16 задан
            контекстом (таблица указателей перед блоком).
        """
        n = len(values)
        if n >= 2:
            w, h = values[0], values[1]
            wb = max(1, (w + 7) // 8)
            if 0 < w <= 256 and 0 < h <= 256 and n == 2 + h * wb * 2:
                rec["w"], rec["h"] = w, h
                body = values[2:]
                # Планарно: сначала блок масок (h строк по wb байт), затем блок данных
                mask_block = body[:h * wb]
                data_block = body[h * wb:]
                rows = []
                for y in range(h):
                    rows.append((mask_block[y * wb:(y + 1) * wb],
                                 data_block[y * wb:(y + 1) * wb]))
                rec["kind"] = "sprite"
                rec["rows"] = rows
                return

        # без заголовка: 8 пикселей в ширину, высота = половина байтов
        if n >= 8 and n % 2 == 0:
            h = n // 2
            if 4 <= h <= 64:
                rec["w"], rec["h"] = 8, h
                mask_block = values[:h]
                data_block = values[h:]
                rows = [(mask_block[y:y + 1], data_block[y:y + 1]) for y in range(h)]
                rec["kind"] = "sprite"
                rec["rows"] = rows
                return

        rec["kind"] = "raw"
        rec["bytes"] = n
        rec["body"] = values

    with open(path, "rb") as fh:
        text = fh.read().decode("cp866", errors="replace")

    for raw_line in text.splitlines():
        line = raw_line.strip()
        if not line:
            continue
        low = line.lower()
        if low.startswith("db"):
            payload = line[2:].strip()
            for token in payload.split(","):
                token = token.strip()
                if not token:
                    continue
                try:
                    pending.append(int(token, 0) & 0xFF)
                except ValueError:
                    break
            continue
        # новая метка: закрываем предыдущую запись
        if cur is not None:
            flush_bytes(cur, pending)
            records.append(cur)
        cur = {"label": line, "bytes": 0}
        pending = []

    if cur is not None:
        flush_bytes(cur, pending)
        records.append(cur)
    return records


def sprite_to_image(rec: dict, ink=(255, 255, 255, 255)) -> Image.Image:
    """
    Рисует спрайт по правилам AND/OR-блица.

    Пиксель считается «чернильным», только когда маска = 0 И данные = 1.
    Маска = 1 означает «стереть под спрайтом» (там бумага), маска = 0 при
    данных = 0 — прозрачность. Для превью прозрачно всё, кроме чернил.

    Картинка растягивается по горизонтали вдвое: экран игры использует
    «двойные» пиксели (96x192), то есть 8 пикселей спрайта = 16 на экране.
    """
    w, h = rec["w"], rec["h"]
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    px = img.load()
    for y, (mask_row, data_row) in enumerate(rec["rows"]):
        for xb, (m, d) in enumerate(zip(mask_row, data_row)):
            for bit in range(8):
                x = xb * 8 + bit
                if x >= w:
                    break
                bitmask = 0x80 >> bit
                if not (m & bitmask) and (d & bitmask):
                    px[x, y] = ink
    if w <= 128:
        img = img.resize((w * 2, h), Image.NEAREST)
    return img


def build_atlas(sprites: list[tuple[str, Image.Image]], pad=2) -> tuple[Image.Image, dict]:
    """Раскладывает спрайты по сетке, возвращает атлас и карту регионов."""
    if not sprites:
        return Image.new("RGBA", (1, 1)), {}
    cell_w = max(im.width for _, im in sprites) + pad
    cell_h = max(im.height for _, im in sprites) + pad
    cols = min(32, max(1, int(math.ceil(math.sqrt(len(sprites))))))
    rows = int(math.ceil(len(sprites) / cols))
    # Тёмный непрозрачный фон: спрайты белые, на прозрачном их не видно
    atlas = Image.new("RGBA", (cols * cell_w, rows * cell_h), (28, 30, 36, 255))
    regions = {}
    for i, (name, im) in enumerate(sprites):
        cx = (i % cols) * cell_w
        cy = (i // cols) * cell_h
        atlas.paste(im, (cx, cy), im)
        regions[name] = {"x": cx, "y": cy, "w": im.width, "h": im.height}
    return atlas, regions


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--nedores", default=None)
    ap.add_argument("--limit", type=int, default=0, help="только первые N файлов")
    args = ap.parse_args()

    src = os.path.abspath(args.src)
    images = os.path.join(src, "images")
    nedores = args.nedores or os.path.join(
        os.path.dirname(os.path.dirname(src)), "_sdk", "nedores.exe")
    if not os.path.exists(nedores):
        print(f"не найден nedores: {nedores}")
        return 1

    os.makedirs(args.out, exist_ok=True)
    pairs = []
    for name in sorted(os.listdir(images)):
        if not name.lower().endswith(".bmp"):
            continue
        stem = os.path.splitext(name)[0]
        dat = os.path.join(images, stem + ".dat")
        if not os.path.exists(dat):
            dat = os.path.join(src, "data", stem.lower() + ".dat")
        if os.path.exists(dat):
            pairs.append((stem, os.path.join(images, name), dat))
    if args.limit:
        pairs = pairs[:args.limit]

    # Временный каталог — внутри рабочей папки: системный %TEMP% в песочнице
    # недоступен для записи, и nedores молча не создаёт там файл.
    tmp = os.path.join(args.out, "_ast_tmp")
    os.makedirs(tmp, exist_ok=True)
    total_sprites = 0
    total_raw = 0
    manifest = {}

    try:
        for stem, bmp, dat in pairs:
            ast = os.path.join(tmp, stem + ".ast")
            proc = subprocess.run([nedores, bmp, dat, ast],
                                  capture_output=True)
            if proc.returncode != 0 or not os.path.exists(ast):
                print(f"  {stem}: nedores не сработал")
                continue
            records = parse_ast(ast)
            sprites = []
            raw = 0
            for idx, rec in enumerate(records):
                if rec.get("kind") != "sprite":
                    raw += 1
                    continue
                name = f"{stem.lower()}_{idx:03d}"
                sprites.append((name, sprite_to_image(rec)))
            if not sprites:
                print(f"  {stem}: {len(records)} записей, спрайтов 0 (формат другой)")
                total_raw += raw
                continue
            atlas, regions = build_atlas(sprites)
            atlas_path = os.path.join(args.out, stem.lower() + "_atlas.png")
            atlas.save(atlas_path)
            json_path = os.path.join(args.out, stem.lower() + "_atlas.json")
            with open(json_path, "w", encoding="utf-8") as fh:
                json.dump({"source": stem, "regions": regions}, fh, ensure_ascii=False, indent=1)
            sizes = {(s["w"], s["h"]) for s in
                     (parse_ast(ast)[i] for i in range(len(records))) if s.get("kind") == "sprite"}
            print(f"  {stem:12} записей {len(records):4}  спрайтов {len(sprites):4}  "
                  f"сырых {raw:3}  размеры {sorted(sizes)[:3]}")
            manifest[stem] = {"atlas": atlas_path, "count": len(sprites)}
            total_sprites += len(sprites)
            total_raw += raw
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    with open(os.path.join(args.out, "index.json"), "w", encoding="utf-8") as fh:
        json.dump(manifest, fh, ensure_ascii=False, indent=1)
    print(f"\nвсего спрайтов: {total_sprites}, нераспознанных записей: {total_raw}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
