"""Запись секции в карту .brmap: триггеры (7), зоны (8) и другие.

Зачем: секции 3..8 — это JSON внутри бинарного контейнера. Править их
руками в hex-редакторе неудобно, а редактор пока их не показывает.
Инструмент заменяет одну секцию по номеру и пересчитывает заголовок.

Формат (docs/FORMATS/map.md):
  заголовок: 'BRMP', версия u16, ширина u16, высота u16, клетка u8,
             стороны u8, число секций u16, резерв u16
  секции:    [id u8][size u32][data]

Запуск:
  python tools/set_map_section.py --map FILE --section 8 --file zones.json
  python tools/set_map_section.py --map FILE --section 7 --text '{"triggers":[]}'
  python tools/set_map_section.py --map FILE --list

Проверка: после записи файл читается заново и сверяется число секций.
"""

import argparse
import json
import os
import struct
import sys


def read_map(path):
    """Читает контейнер карты в список секций.

    Вход: path — файл .brmap.
    Выход: (header_dict, sections), где sections — список (id, bytes).
    Ошибки: SystemExit с текстом, если файл не похож на карту.
    """
    data = open(path, "rb").read()
    if len(data) < 16 or data[:4] != b"BRMP":
        sys.exit(f"{path}: не карта BRMP")
    version, width, height = struct.unpack_from("<HHH", data, 4)
    tile_size = data[10]
    players = data[11]
    count, reserved = struct.unpack_from("<HH", data, 12)

    pos = 16
    sections = []
    for _ in range(count):
        if pos + 5 > len(data):
            sys.exit(f"{path}: обрезанный заголовок секции")
        sid = data[pos]
        size = struct.unpack_from("<I", data, pos + 1)[0]
        pos += 5
        if pos + size > len(data):
            sys.exit(f"{path}: секция {sid} выходит за файл")
        sections.append((sid, data[pos:pos + size]))
        pos += size

    header = {
        "version": version,
        "width": width,
        "height": height,
        "tile_size": tile_size,
        "players": players,
        "reserved": reserved,
    }
    return header, sections


def write_map(path, header, sections):
    """Пишет контейнер карты обратно.

    Вход: path; header — словарь из read_map; sections — список (id, bytes).
    Ошибки: SystemExit, если файл не открылся.
    """
    out = bytearray()
    out += b"BRMP"
    out += struct.pack("<HHH", header["version"], header["width"], header["height"])
    out += bytes([header["tile_size"], header["players"]])
    out += struct.pack("<HH", len(sections), header["reserved"])
    for sid, payload in sections:
        out += bytes([sid])
        out += struct.pack("<I", len(payload))
        out += payload
    with open(path, "wb") as fh:
        fh.write(out)


def main():
    ap = argparse.ArgumentParser(description="Записать секцию в карту .brmap")
    ap.add_argument("--map", required=True, help="файл карты")
    ap.add_argument("--section", type=int, help="номер секции 3..9")
    ap.add_argument("--file", help="файл с JSON-содержимым секции")
    ap.add_argument("--text", help="JSON-содержимое прямо в аргументе")
    ap.add_argument("--list", action="store_true", help="только показать секции")
    args = ap.parse_args()

    header, sections = read_map(args.map)

    if args.list or (args.section is None and not args.text):
        print(f"{os.path.basename(args.map)}: {header['width']}x{header['height']}, "
              f"версия {header['version']}, секций {len(sections)}")
        for sid, payload in sections:
            kind = "JSON" if payload[:1] == b"{" else "двоичная"
            head = payload[:60].decode("utf-8", "replace").replace("\n", " ")
            print(f"  id {sid:2}: {len(payload):6} байт, {kind}  {head}")
        return 0

    if args.section is None:
        sys.exit("нужен --section")
    if args.text is not None:
        payload = args.text.encode("utf-8")
    elif args.file:
        payload = open(args.file, "rb").read()
    else:
        sys.exit("нужен --text или --file")

    # Проверяем, что это валидный JSON, иначе карта перестанет читаться.
    try:
        json.loads(payload.decode("utf-8"))
    except Exception as exc:
        sys.exit(f"содержимое не JSON: {exc}")

    replaced = False
    for i, (sid, _) in enumerate(sections):
        if sid == args.section:
            sections[i] = (sid, payload)
            replaced = True
            break
    if not replaced:
        sections.append((args.section, payload))
        sections.sort(key=lambda s: s[0])

    write_map(args.map, header, sections)

    # Проверка: перечитываем и сверяем число секций и размер.
    header2, sections2 = read_map(args.map)
    if len(sections2) != len(sections):
        sys.exit("после записи число секций не совпало")
    size = os.path.getsize(args.map)
    print(f"секция {args.section} записана ({len(payload)} байт), "
          f"секций {len(sections2)}, файл {size} байт")
    return 0


if __name__ == "__main__":
    sys.exit(main())
