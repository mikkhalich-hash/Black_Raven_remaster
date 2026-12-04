"""Генерация units_sprites.json — описания спрайтов юнитов.

Источники:
  * WHERO.CPP      — конвертер листов: spr2x2 (16×16) и spr3xN (24 строки);
  * WMAPPER2.CPP   — таблицы hshift и названия типов в theropg (wlib2.asm);
  * wlib2.asm      — формула кадра: направление*2 + шаг, удар: направление+16.

Скрипт сам считает, сколько кадров помещается в блоке типа (по разнице
смещений и размеру файла), и сообщает о несоответствиях.

Запуск:
    python gen_units_json.py
"""

import json
import os


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


DATA = _repo("port", "assets", "data")
OUT = os.path.join(DATA, "units_sprites.json")

# Смещения блоков в листах (WMAPPER2.CPP, hshift)
# Для типов 23..26 приведено в соответствие с gen_color_units.py (DAT):
#   23 (гризольда) -> wgrizold.dat, offset 0, 16x16
#   24 (костолом)  -> wscreat1.dat, offset 7168, 16x24
#   25 (демон)     -> wscreat2.dat, offset 0, 16x24
#   26 (стеногрыз) -> wscreat2.dat, offset 1440, 16x24
HSHIFT = [
    0, 1536, 2560, 3584, 4608, 6144, 7680, 9216, 12672,      # люди
    0, 1536, 2560, 3584, 4608, 6144, 7680, 9216, 12672,      # кунги
    0, 1536, 3072, 4608, 6144, 0, 7168,                      # создания + гризольда + костолом
    0, 1440                                                  # создания 2 (демон, стеногрыз)
]

# Типы, у которых правая половина спрайтов не хранится, а получается
# зеркальным отражением левой (дневник автора, 21 Jun 97: демон, стеногрыз,
# костолом — «правостороннее изображение получается зеркальным отображением
# левых спрайтов»). Для них атлас достраивает недостающие кадры.
MIRROR_TYPES = {24, 25, 26}

# Рабочие: в кого превращается юнит с грузом (WLiH.ASM: ZZ23 — INC (IX+4)
# дважды для золота, один раз для леса).
CARRY = {0: (1, 2), 9: (10, 11)}

# Порядок направлений: кадры идут слева направо, вращение ПО ЧАСОВОЙ стрелке
# (уточнение по игре). Значит зеркало по вертикальной оси переводит
# направление d в (8 - d) mod 8, если нулевое направление смотрит по оси
# отражения (вверх или вниз). Какое именно — из кода не следует, поэтому
# таблица вынесена в данные: правится без пересборки.
MIRROR_MAP = [(8 - d) % 8 for d in range(8)]

# Названия направлений. Первый спрайт слева смотрит ВНИЗ (юг), дальше
# поворот ПРОТИВ часовой стрелки (как в оригинале, WMAIN.A80 GO_Ntb):
# юг, юго-восток, восток, северо-восток, север, северо-запад, запад,
# юго-запад.
# Палитры сторон: чернила (тело) и бумага (фон клетки юнита).
# Палитра подогнана под инвертированную карту: тайлы рисуются чёрным по
# белому (render/atlas, colorize=false), поэтому юниты тоже чёрные на
# белой бумаге — иначе они выглядели бы белыми и красными квадратами.
PALETTES = {
    "humans":    {"ink": "#000000", "paper": "#FFFFFF"},
    "kungi":     {"ink": "#000000", "paper": "#FFFFFF"},
    "prisoners": {"ink": "#606060", "paper": "#FFFFFF"},
}

DIRECTION_NAMES = ["юг", "юго-восток", "восток", "северо-восток",
                   "север", "северо-запад", "запад", "юго-запад"]

# Названия типов (wlib2.asm, таблица theropg)
NAMES = [
    "крестьянин", "крестьянин с дровами", "крестьянин с мешком",
    "лучник", "мечник", "священник", "волшебник", "катапульта", "всадник",
    "пеон", "пеон с дровами", "пеон с мешком",
    "лангольер", "кунг", "некромант", "варлок",
    "катапульта на гусеницах", "грюнвер",
    "паук", "скелет", "скорпион", "звезда",
    "князь", "гризольда", "костолом", "демон", "стеногрыз",
]

# Роль юнита — пригодится правилам и ИИ
ROLES = [
    "worker", "worker", "worker", "archer", "warrior", "priest", "wizard",
    "siege", "cavalry",
    "worker", "worker", "worker", "warrior", "warrior", "wizard", "wizard",
    "siege", "warrior",
    "creature", "creature", "creature", "creature",
    "hero", "hero", "creature", "creature", "creature",
]

# Скорость перемещения по типам (W~VAR.A80, HvTHs и HvTDs).
# Значение 1..4; задержка между шагами = 16 / скорость тактов (WLIC.A80, go_IX3).
MOVE_H = [2,2,2,2,2,2,2,1,2,  2,2,2,2,2,2,2,1,3,  3,2,3,1,2,2,2,3,3]
MOVE_D = [2,2,2,2,2,2,2,1,2,  2,2,2,2,2,2,2,1,2,  2,2,2,1,2,2,2,2,2]

# Скорость конницы по уровню технологии HORSE (WMISC_6.A80, HvThor):
# пары «горизонтальная, диагональная». Переопределяет типы 8 и 17.
HORSE_SPEED = [(2, 2), (3, 2), (3, 3), (4, 4)]

SHEETS = {
    "hum": {"file": "wshum.dat", "size": 16128},
    "orc": {"file": "wsorc.dat", "size": 16128},
    "creat1": {"file": "wscreat1.dat", "size": 9760},
    "creat2": {"file": "wscreat2.dat", "size": 2880},
    "grizold": {"file": "wgrizold.dat", "size": 1024},
}

# Размеры спрайта по типам: колонки байт и строки
LAYOUT = [
    (2, 16), (2, 16), (2, 16), (2, 16), (2, 16), (2, 16), (2, 16), (3, 24), (3, 24),
    (2, 16), (2, 16), (2, 16), (2, 16), (2, 16), (2, 16), (2, 16), (3, 24), (3, 24),
    (2, 16), (2, 16), (2, 16), (2, 16), (2, 16), (2, 16),
    (2, 24), (2, 24), (2, 24),
]

# Сколько направлений и шагов у типа (по формуле кадра)
DIRECTIONS = 8
STEPS = 2
ATTACK_FRAMES = 8


def sheet_of(t):
    if t <= 8:
        return "hum"
    if t <= 17:
        return "orc"
    if t == 23:
        return "grizold"
    if t <= 24:
        return "creat1"
    return "creat2"


def main():
    units = []
    problems = []
    for t in range(27):
        cols, rows = LAYOUT[t]
        frame_bytes = cols * rows * 2
        sheet = sheet_of(t)

        # Конец блока — следующее большее смещение в том же листе, иначе файл.
        offset = HSHIFT[t]
        end = SHEETS[sheet]["size"]
        # В wscreat1.dat после 8608 лежат 8 кадров взрыва катапульты 24x24 (1152 байт).
        if sheet == "creat1" and end > 8608:
            end = 8608
        for other in range(27):
            if other == t or sheet_of(other) != sheet:
                continue
            s = HSHIFT[other]
            if s > offset and s < end:
                end = s

        block = end - offset
        frames = block // frame_bytes
        rest = block % frame_bytes
        if rest:
            problems.append(
                f"тип {t}: блок {block} байт, кадр {frame_bytes} — остаток {rest} байт")

        # Кадры удара есть только там, где кадров больше 16.
        attack = ATTACK_FRAMES if frames > DIRECTIONS * STEPS else 0

        speed = MOVE_H[t]
        diag = MOVE_D[t]

        unit = {
            "id": t,
            "name": NAMES[t],
            "role": ROLES[t],
            "sheet": sheet,
            "png": None,          # путь к своему PNG для новых типов
            "offset": offset,
            "cols": cols,
            "rows": rows,
            "width": cols * 8,
            "height": rows,
            "frame_bytes": frame_bytes,
            "frames": frames,
            "directions": DIRECTIONS,
            "steps": STEPS,
            "attack_frames": attack,
            "step_ticks": 6,                 # шаг анимации, тиков по 50 Гц
            "attack_ticks": 10,              # длительность кадра удара
            "anim_fps": round(50 / 6, 2),    # кадров анимации в секунду
            "move_speed": speed,             # 1..4, таблица HvTHs
            "move_diag": diag,               # 1..4, таблица HvTDs
            "move_ticks_per_px": 16 // speed,     # тактов на пиксель пути
            "move_px_per_sec": round(speed * 50 / 16, 2),
            "big": rows > 16,
        }
        # Достройка зеркальных кадров: сколько всего кадров должно быть
        # и нужно ли добирать недостающие отражением.
        if t in MIRROR_TYPES:
            full = DIRECTIONS * STEPS + attack
            unit["mirror_fill"] = True
            unit["full_frames"] = max(full, frames)
            unit["mirror_map"] = MIRROR_MAP
            unit["mirror_note"] = ("правая половина кадров не хранится, "
                                    "получается отражением левой; "
                                    "mirror_map[d] — направление-источник")
        # Конница и грюнвер: скорость зависит от уровня технологии HORSE.
        if t in (8, 17):
            unit["speed_by_tech"] = [
                {"level": i, "speed": h, "diag": d}
                for i, (h, d) in enumerate(HORSE_SPEED)
            ]
        units.append(unit)

    # Сохраняем добавленные вручную типы (id >= 27), если файл уже существовал.
    if os.path.exists(OUT):
        try:
            old_doc = json.load(open(OUT, encoding="utf-8"))
            custom = [u for u in old_doc.get("units", []) if u.get("id", 0) >= 27]
            if custom:
                units.extend(custom)
                print(f"  сохранены свои типы спрайтов: {len(custom)}")
        except Exception:
            pass

    doc = {
        "version": 1,
        "source": "WHERO.CPP (сборка листов), wlib2.asm (формула кадра)",
        "tick_hz": 50,
        "frame_rule": "кадр = направление*2 + шаг; удар = направление + 16",
        "direction_order": "0 — юг (вниз), далее по часовой стрелке",
        "direction_names": DIRECTION_NAMES,
        "palettes": PALETTES,
        "palette_note": "цвета сторон подобраны по экрану игры; точные " \
                         "атрибуты оригинала не восстановлены (раздел 9.1)",
        "sheets": SHEETS,
        "units": units,
    }
    with open(OUT, "w", encoding="utf-8") as fh:
        json.dump(doc, fh, ensure_ascii=False, indent=1)

    print(f"записано {OUT}: типов {len(units)}")
    total = sum(u["frames"] for u in units)
    print(f"кадров всего: {total}")
    for p in problems:
        print("  !", p)


if __name__ == "__main__":
    main()
