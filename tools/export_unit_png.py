"""Экспорт спрайтов одного типа юнита в PNG для правки.

Пишет полосу кадров: слева направо все кадры типа, размер кадра равен
спрайту (16×16, 24×24 или 16×24). Такой файл можно положить в
`port/assets/sprites/units/<id>.png` — движок возьмёт его вместо .dat,
с любыми цветами и прозрачностью.

Запуск:
    python export_unit_png.py 0                  # в assets/art/units/0.png
    python export_unit_png.py 0 --to override     # сразу в каталог подмены
    python export_unit_png.py 25 --palette kungi
"""

import argparse
import json
import os

from PIL import Image


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


DATA = _repo("port", "assets", "data")
ART = _repo("port", "assets", "art", "units")
OVERRIDE = _repo("port", "assets", "sprites", "units")


def hex_rgb(text):
    return tuple(int(text[i:i + 2], 16) for i in (1, 3, 5))


def load_sheet(name):
    files = {"hum": "wshum.dat", "orc": "wsorc.dat",
             "creat1": "wscreat1.dat", "creat2": "wscreat2.dat"}
    return open(os.path.join(DATA, files[name]), "rb").read()


def pixel(sheet, u, frame, x, y):
    cols, rows = u["cols"], u["rows"]
    base = u["offset"] + frame * cols * rows * 2
    col = x // 8
    bit = x % 8
    off = base + col * rows * 2 + y * 2
    if off + 1 >= len(sheet):
        return False
    v = (sheet[off] ^ sheet[off + 1]) ^ 0xFF
    return (v & (0x80 >> bit)) == 0


def render_frame(sheet, u, frame, ink, paper, mirror_map):
    width, rows = u["cols"] * 8, u["rows"]
    steps = u["steps"]
    mirrored = frame >= u["frames"]
    source = frame
    if mirrored:
        d = (frame // steps) % u["directions"]
        source = mirror_map[d] * steps + (frame % steps)
        if source >= u["frames"]:
            source %= u["frames"]

    img = Image.new("RGBA", (width, rows), paper)
    for y in range(rows):
        for x in range(width):
            sx = (width - 1 - x) if mirrored else x
            if pixel(sheet, u, source, sx, y):
                img.putpixel((x, y), ink)
    return img


def main():
    ap = argparse.ArgumentParser(description="Экспорт спрайтов типа юнита в PNG")
    ap.add_argument("id", type=int, help="номер типа 0..26")
    ap.add_argument("--to", choices=["art", "override"], default="art",
                    help="куда писать: art (просмотр) или override (подмена)")
    ap.add_argument("--palette", choices=["humans", "kungi", "prisoners"],
                    default="humans")
    ap.add_argument("--transparent", action="store_true",
                    help="фон прозрачный вместо цвета бумаги")
    args = ap.parse_args()

    doc = json.load(open(os.path.join(DATA, "units_sprites.json"), encoding="utf-8"))
    u = next((x for x in doc["units"] if x["id"] == args.id), None)
    if not u:
        raise SystemExit(f"нет типа {args.id}")

    pal = doc["palettes"][args.palette]
    ink = hex_rgb(pal["ink"]) + (255,)
    paper = (0, 0, 0, 0) if args.transparent else hex_rgb(pal["paper"]) + (255,)
    mirror_map = u.get("mirror_map") or [(8 - d) % 8 for d in range(8)]

    total = u.get("full_frames", u["frames"]) if u.get("mirror_fill") else u["frames"]
    sheet = load_sheet(u["sheet"])
    frames = [render_frame(sheet, u, f, ink, paper, mirror_map) for f in range(total)]

    width = sum(f.width for f in frames)
    strip = Image.new("RGBA", (width, frames[0].height), paper)
    x = 0
    for f in frames:
        strip.paste(f, (x, 0))
        x += f.width

    out_dir = OVERRIDE if args.to == "override" else ART
    os.makedirs(out_dir, exist_ok=True)
    out = os.path.join(out_dir, f"{args.id}.png")
    strip.save(out)
    print(f"записано {out}: кадров {total}, кадр {frames[0].width}x{frames[0].height}")


if __name__ == "__main__":
    main()
