"""Экспорт карт в формат порта .brmap и проверка кругового обхода.

Формат версии 2 (docs/FORMATS/map.md): заголовок 16 байт, затем секции
[id u8][size u32][data]. Неизвестные секции при чтении пропускаются.

Запуск:
    python map_export.py                # все карты
    python map_export.py w101_s4        # одна
    python map_export.py --check        # только проверка обхода
"""

import glob
import json
import os
import re
import struct
import sys


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


GAME = _repo("br_port", "src", "release", "nedogame")
OUT = _repo("port", "assets", "data", "maps")

MAGIC = b"BRMP"
VERSION = 3
TILE = 16
REC = 5

SEC_TILES = 1
SEC_UNITS = 2
SEC_MISSION = 3
SEC_MUSIC = 4
SEC_TILESET = 5
SEC_LEVEL = 6

# характеристики сторон и параметры ИИ из блока LEVDAT
LEVEL_KEYS = ("hTOWER", "hARC", "hHORSE", "hSHILD", "hBLADE", "hmaxC", "hmaxW",
              "hmaxB1", "hmaxB2", "hWALL",
              "kTOWER", "kARC", "kHORSE", "kSHILD", "kBLADE", "kmaxC", "kmaxW",
              "levMAX", "levDEL", "lev1ST", "levTYP", "COLOR", "LEVEL",
              "isPLAT", "szPLAT", "waPLAT", "onPAUS", "levSND")
RALLY_KEYS = ("pntX", "pntY", "pntDEL")
END_KEYS = ("END_1", "END_2")

# темы наборов тайлов: суффикс имени карты _s1.._s4 -> набор
THEMES = {
    "w1land": "Лес",
    "w2land": "Равнины",
    "w3land": "Пустыня",
    "w4land": "Зима",
}


def read_her(path):
    """Записи .her: [чей][тип][X][Y][не используется], до владельца 255."""
    if not os.path.exists(path):
        return [], b""
    raw = open(path, "rb").read()
    units = []
    i = 0
    while i + REC <= len(raw) and raw[i] != 0xFF:
        units.append(tuple(raw[i:i + REC]))
        i += REC
    tail = raw[i + REC:] if i + REC <= len(raw) else b""
    while tail and tail[-1] == 0xFF:
        tail = tail[:-1]
    return units, tail


def side_of(owner):
    return {0: "humans", 1: "kungi"}.get(owner, "neutral")


def pack_section(sid, payload):
    return struct.pack("<BI", sid, len(payload)) + payload


UPPER = "АБВГДЕЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ"
LOWER = "абвгдежзийклмнопрстуфхцчшщъыьэюя"
PUNCT = {0x2B: ":", 0x2D: ".", 0x2E: ",", 0x2F: "!", 0x5B: "-"}


_FONT = None


def font_char(b):
    """Символ по точной таблице шрифта из font_table.json (WTASKTXT.CPP)."""
    global _FONT
    if _FONT is None:
        path = os.path.join(os.path.dirname(OUT), "tasks", "font_table.json")
        try:
            _FONT = json.load(open(path, encoding="utf-8"))
        except Exception:
            _FONT = []
    if _FONT and b < len(_FONT):
        return _FONT[b]
    if b == 0x0A:
        return " "
    return "?"


def tsk_char(b):
    return font_char(b)


def read_briefing(name):
    """Текст задания из task/<уровень>.tsk: три строки по 20 символов."""
    level = name.split("_s")[0] if "_s" in name else name
    path = os.path.join(GAME, "task", level + ".tsk")
    if not os.path.exists(path):
        # w0 -> w000: номер задания дополняется нулями
        padded = level[0] + level[1:].zfill(3)
        alt = os.path.join(GAME, "task", padded + ".tsk")
        if os.path.exists(alt):
            path = alt
        else:
            return []
    raw = open(path, "rb").read()
    lines = []
    for i in range(3):
        chunk = raw[i * 21:(i + 1) * 21]
        chars = []
        for b in chunk:
            if b == 0x7F:
                break
            chars.append(tsk_char(b))
        lines.append("".join(chars).strip())
    return lines


def read_level_params(name):
    """Параметры уровня из levels/w~NNN.a80 (блок LEVDAT, #79C0)."""
    level = name.split("_s")[0]
    path = os.path.join(GAME, "levels", "w~" + level[1:] + ".a80")
    if not os.path.exists(path):
        return {}
    text = open(path, "rb").read().decode("cp866", "replace")
    out = {}
    for key in LEVEL_KEYS + RALLY_KEYS + END_KEYS + ("MASTER", "fsLAND", "fsMUS"):
        m = re.search(rf"^{key}\s+DEFB\s+([0-9#]+)", text, re.M)
        if m:
            raw = m.group(1)
            out[key] = int(raw[1:], 16) if raw.startswith("#") else int(raw, 10)
    for key in ("MONEY", "WOOD"):
        m = re.search(rf"^{key}\s+DEFB\s+([0-9,\s]+)", text, re.M)
        if m:
            out[key] = [int(x) for x in m.group(1).replace(" ", "").split(",") if x]
    # процедура окончания уровня: от строки _cLOOP до первого RET
    m = re.search(r"^_cLOOP(.*?)^\s*RET\s*$", text, re.M | re.S)
    if m:
        out["_cLOOP"] = m.group(0).strip()
    return out


def build(map_path, her_path, size=None):
    tiles = open(map_path, "rb").read()
    # размер: либо задан явно, либо выводим из длины (квадратная карта)
    if size:
        width, height = size
        if width * height != len(tiles):
            raise ValueError(f"размер {width}x{height} не совпал с {len(tiles)} байт")
    else:
        side = int(len(tiles) ** 0.5)
        if side * side != len(tiles):
            raise ValueError(f"карта не квадратная ({len(tiles)} байт), укажите --size WxH")
        width = height = side
    if not (8 <= width <= 256 and 8 <= height <= 256):
        raise ValueError(f"недопустимый размер {width}x{height}")
    units, tail = read_her(her_path)
    # в порте пятый байт — уровень, шестой — направление; из оригинала нули
    units = [(u[0], u[1], u[2], u[3], 0, 0) for u in units]

    owners = sorted({u[0] for u in units}) or [0, 1]
    level = read_level_params(os.path.splitext(os.path.basename(map_path))[0])

    def control_of(owner):
        return {0: "human", 1: "ai"}.get(owner, "neutral")

    # MASTER: 0 — играем за людей, 1 — за кунгов
    human = level.get("MASTER", 0)
    mission = {
        "name": os.path.splitext(os.path.basename(map_path))[0],
        "source": os.path.basename(map_path),
        "human": human,
        "players": [{"id": o, "side": side_of(o),
                     "control": "human" if o == human else ("ai" if o in (0, 1) else "neutral")}
                    for o in owners],
        "victory": [],
        "briefing": read_briefing(os.path.splitext(os.path.basename(map_path))[0]),
        "start": {"money": level.get("MONEY", []), "wood": level.get("WOOD", [])},
        "her_tail": tail.hex(" "),
        "notes": "",
    }
    body = json.dumps(mission, ensure_ascii=False, separators=(",", ":")).encode("utf-8")

    music = {"mode": "auto", "index": level.get("fsMUS"), "calm": None,
             "battle": None, "win": None, "lose": None, "volume": 100}

    # набор тайлов: сначала из параметров уровня (fsLAND), иначе из суффикса _sN
    stem = os.path.splitext(os.path.basename(map_path))[0]
    land = level.get("fsLAND")
    if land and 1 <= land <= 4:
        theme_id = f"w{land}land"
    elif "_s" in stem:
        tail = stem.rsplit("_s", 1)[1]
        theme_id = f"w{tail}land" if tail.isdigit() and 1 <= int(tail) <= 4 else "w1land"
    else:
        theme_id = "w1land"
    tileset = {"id": theme_id, "name": THEMES.get(theme_id),
               "file": f"sprites/tiles/{theme_id}.png", "tile_size": TILE,
               "tiles": 384, "variant": None}

    music_body = json.dumps(music, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    tileset_body = json.dumps(tileset, ensure_ascii=False, separators=(",", ":")).encode("utf-8")

    # параметры уровня: ограничения сторон, ИИ, точка сбора, площадка, концовка
    level_body_obj = {
        "sides": {k: level[k] for k in LEVEL_KEYS if k in level},
        "rally": {k: level[k] for k in RALLY_KEYS if k in level},
        "end": {k: level[k] for k in END_KEYS if k in level},
        "ending_source": level.get("_cLOOP", ""),
    }
    level_body = json.dumps(level_body_obj, ensure_ascii=False,
                            separators=(",", ":")).encode("utf-8")

    sections = [pack_section(SEC_TILES, tiles)]
    if units:
        # пятый байт записи в оригинале не используется — в порте это уровень
        # запись 6 байт: владелец, тип, X, Y, уровень, направление
        payload = struct.pack("<H", len(units)) + b"".join(
            bytes((u[0], u[1], u[2], u[3], 0, 0)) for u in units)
        sections.append(pack_section(SEC_UNITS, payload))
    sections.append(pack_section(SEC_MISSION, body))
    sections.append(pack_section(SEC_MUSIC, music_body))
    sections.append(pack_section(SEC_TILESET, tileset_body))
    sections.append(pack_section(SEC_LEVEL, level_body))

    header = MAGIC + struct.pack("<HHHBBHH", VERSION, width, height, TILE,
                                 len(owners), len(sections), 0)
    return (header + b"".join(sections), mission, units, tiles, music, tileset,
            level_body_obj)


def parse(data):
    """Чтение .brmap обратно — для проверки кругового обхода."""
    if len(data) < 16 or data[:4] != MAGIC:
        raise ValueError("не тот файл")
    ver, w, h, tile, players, count, _ = struct.unpack("<HHHBBHH", data[4:16])
    if ver != VERSION:
        raise ValueError(f"версия {ver} не поддерживается")
    pos = 16
    tiles = None
    units = []
    mission = None
    music = None
    tileset = None
    level = None
    for _ in range(count):
        sid, size = struct.unpack("<BI", data[pos:pos + 5])
        pos += 5
        payload = data[pos:pos + size]
        pos += size
        if sid == SEC_TILES:
            tiles = payload
        elif sid == SEC_UNITS:
            (n,) = struct.unpack("<H", payload[:2])
            # В .brmap запись юнита 6 байт (с версии 3): владелец, тип,
            # X, Y, уровень, направление. REC=5 относится к исходным .her.
            rec = 6
            units = [tuple(payload[2 + i * rec:2 + (i + 1) * rec])
                     for i in range(n)]
        elif sid == SEC_MISSION:
            mission = json.loads(payload.decode("utf-8"))
        elif sid == SEC_MUSIC:
            music = json.loads(payload.decode("utf-8"))
        elif sid == SEC_TILESET:
            tileset = json.loads(payload.decode("utf-8"))
        elif sid == SEC_LEVEL:
            level = json.loads(payload.decode("utf-8"))
        # неизвестные секции просто пропущены
    if tiles is None:
        raise ValueError("нет секции TILES")
    return {"version": ver, "width": w, "height": h, "tile": tile,
            "players": players, "tiles": tiles, "units": units,
            "mission": mission, "music": music, "tileset": tileset,
            "level": level}


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    check_only = "--check" in sys.argv
    size = None
    for i, a in enumerate(sys.argv):
        if a == "--size" and i + 1 < len(sys.argv):
            w, h = sys.argv[i + 1].lower().split("x")
            size = (int(w), int(h))

    os.makedirs(OUT, exist_ok=True)
    maps = sorted(glob.glob(os.path.join(GAME, "map", "*.map")))
    if args:
        maps = [p for p in maps if os.path.basename(p).startswith(args[0])]

    ok = fail = 0
    for mp in maps:
        name = os.path.splitext(os.path.basename(mp))[0]
        her = os.path.join(GAME, "map", name + ".her")
        try:
            blob, mission, units, tiles, music, tileset, level = build(mp, her, size)
        except Exception as e:
            print(f"  {name}: ошибка сборки — {e}")
            fail += 1
            continue

        if not check_only:
            open(os.path.join(OUT, name + ".brmap"), "wb").write(blob)

        back = parse(blob)
        good = (back["tiles"] == tiles
                and [tuple(u) for u in back["units"]] == [tuple(u) for u in units]
                and back["mission"] == mission
                and back["music"] == music
                and back["tileset"] == tileset
                and back["level"] == level)
        if good:
            ok += 1
            if args:
                print(f"  {name}: {len(blob)} байт, юнитов {len(units)}, "
                      f"набор {tileset['id']}, обход сошёлся")
        else:
            fail += 1
            print(f"  {name}: КРУГОВОЙ ОБХОД НЕ СОШЁЛСЯ")

    print(f"\nкарт: {len(maps)}, сошлось {ok}, ошибок {fail}")
    if not check_only:
        print(f"формат порта: {OUT}")


if __name__ == "__main__":
    main()
