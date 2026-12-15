"""Генерация файлов правил: tech.json, buildings.json, units.json.

Источники (все — ассемблер оригинала, ASM80):
  * W~VAR.A80 — FORCE, DEFENC, sRANGE, sSCAN, ksSCAN (по 27 значений на тип);
  * WLIE.A80  — HEALTH: начальное здоровье и магия по типам;
  * WLIB1A.A80 — bHEALT: здоровье зданий, bHmine — здоровье шахты;
  * WMISC_6.A80 — HvFrc (клинок), HvThor (конь), tARChu/tARCkg (лук);
  * WLIG.A80  — vpTAB1/vpTAB2: цены построек.

Что неизвестно и помечено в файлах как null:
  * цена найма юнита по типам (в коде это кнопки меню, а не таблица по типам);
  * точное соответствие «доп. постройка 1..4» конкретным типам;
  * время постройки и производства.

Запуск:
    python gen_rules_json.py
"""

import json
import os
import sys

from gen_unit_params import apply_unit_params


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


DATA = _repo("port", "assets", "data")

# --- сила удара по типам (W~VAR.A80, FORCE) ---
# Три группы по 9: люди 0..8, кунги 9..17, создания 18..26.
FORCE = [
    0, 0, 0, 0, 3, 0, 0, 0, 8,
    0, 0, 0, 0, 3, 0, 0, 0, 8,
    1, 2, 1, 3, 0, 0, 10, 15, 0,
]

# --- защита 0..4 (W~VAR.A80, DEFENC); доля x/4 — шанс снизить урон вдвое ---
DEFENC = [
    0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 1, 0, 2, 0, 0, 1, 1, 1,
]

# --- дальность видимости +2 (W~VAR.A80, sRANGE) ---
SRANGE = [
    0, 0, 0, 1, 0, 0, 2, 3, 1,
    0, 0, 0, 0, 0, 0, 2, 3, 1,
    0, 0, 0, 0, 0, 0, 2, 2, 2,
]

# --- радиус сканирования (W~VAR.A80, sSCAN) ---
SSCAN = [
    0, 0, 0, 3, 1, 2, 4, 8, 1,
    0, 0, 0, 2, 1, 2, 4, 8, 1,
    1, 1, 1, 1, 0, 0, 1, 2, 3,
]

# --- сканирование охраной (W~VAR.A80, ksSCAN) ---
KSSCAN = [
    5, 4, 4, 6, 5, 5, 7, 10, 5,
    5, 4, 4, 6, 5, 5, 7, 10, 5,
    4, 4, 4, 4, 4, 4, 4, 6, 6,
]

# --- начальное здоровье и магия (WLIE.A80, HEALTH): слово = магия<<8 | HP ---
HEALTH_WORDS = [
    50, 50, 50, 60, 70, 0x403C, 0x4032, 200, 120,
    50, 50, 50, 60, 70, 0x403C, 0x4032, 200, 120,
    0xE032, 0xD026, 0xE032, 88, 50, 50, 150, 0xE4C8, 0xE4B4,
]

# --- сила удара по уровню клинка (WMISC_6.A80, HvFrc): воин, конник ---
BLADE_LEVELS = [(3, 4), (4, 6), (5, 8)]

# --- лук: дальность и сила по уровню (WMISC_6.A80, tARChu / tARCkg) ---
ARC_HUMANS = [(2, 3), (2, 4), (2, 5)]
ARC_KUNGI = [(1, 4), (1, 6), (2, 6)]

# --- скорость коня по уровню (WMISC_6.A80, HvThor) ---
HORSE_LEVELS = [(2, 2), (3, 2), (3, 3), (4, 4)]

# --- здоровье зданий (WLIB1A.A80, bHEALT); индекс = тип здания ---
BUILDING_HEALTH = {
    0: 200, 1: 160, 2: 132, 3: 130, 4: 150, 5: 140, 6: 160, 7: 250, 8: 80,
    10: 200, 11: 160, 12: 132, 13: 130, 14: 150, 15: 140, 16: 160, 17: 250,
    18: 80, 255: 255,
}

# --- цены построек (WLIG.A80, vpTAB1 / vpTAB2) ---
BUILDING_COSTS = {
    # vpTAB1: три стандартные постройки
    "hut":     {"money": 0x500, "wood": 0x300},
    "fort":    {"money": 0x700, "wood": 0x500},
    "sawmill": {"money": 0x600, "wood": 0x400},
    # vpTAB2: четыре дополнительные; соответствие типам не подтверждено
    "extra1":  {"money": 0x800, "wood": 0x500},
    "extra2":  {"money": 0x900, "wood": 0x400},
    "extra3":  {"money": 0x1000, "wood": 0x400},
    "extra4":  {"money": 0x1400, "wood": 0x300},
}

# --- как атакует каждый тип ---
# Основание (WLIC.A80): TimIMP — задержка фазы удара, -1 означает, что фазы
# удара нет (лучник бьёт снарядом). TimDEL — задержка после удара:
# у лучников 6 (люди) / 9 (кунги), у катапульты 31.
# Сила удара вблизи — FORCE; у кого 0 и нет снаряда, тот не воюет.
# Снаряды — BFORCE (W~VAR.A80): стрелы, огонь, камень катапульты, снаряд
# стеногрыза, огненный дождь, смерчь, огненное кольцо.
ATTACK = {
    0:  ("none",   None, None),   # крестьянин
    1:  ("none",   None, None),
    2:  ("none",   None, None),
    3:  ("bow",    1,    6),      # лучник: стрелы людей
    4:  ("melee",  None, None),   # мечник
    5:  ("spell",  3,    None),   # священник: огонь святого
    6:  ("spell",  5,    None),   # волшебник: огонь волшебника
    7:  ("siege",  6,    31),     # катапульта: камень, долгая перезарядка
    8:  ("melee",  None, None),   # всадник
    9:  ("none",   None, None),   # пеон
    10: ("none",   None, None),
    11: ("none",   None, None),
    12: ("bow",    2,    9),      # лангольер: стрелы орков
    13: ("melee",  None, None),   # кунг
    14: ("spell",  None, None),   # некромант
    15: ("spell",  None, None),   # варлок
    16: ("siege",  6,    31),     # катапульта на гусеницах
    17: ("melee",  None, None),   # грюнвер
    18: ("melee",  None, None),   # паук
    19: ("melee",  None, None),   # скелет
    20: ("melee",  None, None),   # скорпион
    21: ("melee",  None, None),   # звезда
    22: ("none",   None, None),   # князь: цель, не воин
    23: ("none",   None, None),   # гризольда
    24: ("melee",  None, None),   # костолом
    25: ("melee",  None, None),   # демон
    26: ("siege",  7,    None),   # стеногрыз: снаряд
}


# --- тайминги атаки (WLIC.A80, TimIMP и TimDEL) ---
# TimIMP — задержка фазы удара в тиках; -1 значит «фазы удара нет»
# (лучник сразу переходит к перезарядке и играет звук лука).
# TimDEL — задержка после удара: перезарядка или восстановление.
STRIKE_TICKS = [1, 1, 1, -1, 1, 1, 1, 27, 1,
                1, 1, 1, -1, 1, 1, 1, 27, 1,
                1, 1, 1, 1, 1, 1, 2, 2, 3]
AFTER_STRIKE_TICKS = [1, 1, 1, 6, 1, 1, 1, 31, 2,
                      1, 1, 1, 9, 1, 1, 1, 31, 2,
                      1, 1, 1, 1, 1, 1, 2, 3, 8]

# --- сила снаряда (BFORCE, W~VAR.A80) ---
# Номер снаряда -> урон при попадании. Катапульта в эпицентре бьёт втрое.
SHOT_FORCE = {1: 3, 2: 4, 3: 1, 5: 2, 6: 73, 7: 20, 8: 5}

# --- звуки по типам ---
# Таблица typSND из WSOUND2.A80: кто какой звук даёт при ударе вблизи
# (255 — звука нет). Номера эффектов: 0 меч, 1 топор, 7 укус.
IMPACT_SOUND = [1, 255, 255, 3, 0, 255, 255, 255, 0,
                1, 255, 255, 3, 0, 255, 255, 255, 0,
                7, 1, 7, 1, 255, 255, 1, 0, 255]

# Звук выстрела и попадания по способу боя. Основание — WLIH.A80 и WLIK.A80:
# лучник → 3, катапульта → 4, стеногрыз → 5, магия → 6;
# попадание катапульты даёт 2 и 8, стеногрыза и огненного дождя — 8.
SHOT_SOUND = {"bow": 3, "spell": 6}
IMPACT_SHOTS = {7: [2, 8], 16: [2, 8], 26: [8]}

# --- типы зданий (main.asm:2063) ---
BUILDINGS = [
    # (id, имя, ключ, что производит, тайл центра, размер, владелец)
    # Владелец: 0 — люди, 1 — кунги, 2 — нейтральный.
    (0, "главная", "main", None, 86, 3, 0),
    (1, "крепость", "fort", "fort", 87, 3, 0),
    (2, "лесопилка", "sawmill", "sawmill", 88, 3, 0),
    (3, "церковь", "church", None, 89, 3, 0),
    (4, "кузня", "smith", None, 90, 3, 0),
    (5, "конюшня", "stable", None, 91, 3, 0),
    (6, "башня", "tower", None, 92, 3, 0),
    (7, "дворец", "palace", None, 93, 3, 0),
    (8, "изба", "hut", "hut", 110, 2, 0),
    (10, "главная кунгов", "main_kungi", None, 100, 3, 1),
    (11, "крепость кунгов", "fort_kungi", None, 101, 3, 1),
    (12, "лесопилка кунгов", "sawmill_kungi", None, 102, 3, 1),
    (13, "капище", "shrine", None, 103, 3, 1),
    (14, "кузня кунгов", "smith_kungi", None, 104, 3, 1),
    (15, "загон", "pen", None, 105, 3, 1),
    (16, "башня кунгов", "tower_kungi", None, 106, 3, 1),
    (17, "дворец кунгов", "palace_kungi", None, 107, 3, 1),
    (18, "хибара", "shack", None, 112, 2, 1),
    (255, "шахта", "mine", None, 78, 3, 2),
]

# --- названия типов юнитов (wlib2.asm, theropg) ---
NAMES = [
    "крестьянин", "крестьянин с дровами", "крестьянин с мешком",
    "лучник", "мечник", "священник", "волшебник", "катапульта", "всадник",
    "пеон", "пеон с дровами", "пеон с мешком",
    "лангольер", "кунг", "некромант", "варлок",
    "катапульта на гусеницах", "грюнвер",
    "паук", "скелет", "скорпион", "звезда",
    "князь", "гризольда", "костолом", "демон", "стеногрыз",
]

ROLES = [
    "worker", "worker", "worker", "archer", "warrior", "priest", "wizard",
    "siege", "cavalry",
    "worker", "worker", "worker", "archer", "warrior", "wizard", "wizard",
    "siege", "cavalry",
    "creature", "creature", "creature", "creature",
    "hero", "hero", "creature", "creature", "creature",
]


# Свои юниты (id >= 27) заводятся вручную и не выводятся из таблиц
# оригинала. При перегенерации их надо сохранить, иначе они пропадут.
CUSTOM_KEEP = 27


def load_custom_units(path):
    """Читает уже существующие свои юниты из units.json."""
    if not os.path.exists(path):
        return []
    try:
        doc = json.load(open(path, encoding="utf-8"))
    except Exception:
        return []
    return [u for u in doc.get("units", []) if u.get("id", 0) >= CUSTOM_KEEP]


def load_existing_units_by_id(path):
    """Читает существующие записи units.json для сохранения ручных полей баланса."""
    if not os.path.exists(path):
        return {}
    try:
        doc = json.load(open(path, encoding="utf-8"))
        return {int(u["id"]): u for u in doc.get("units", []) if "id" in u}
    except Exception:
        return {}


def main():
    # --- tech.json ---
    tech = {
        "version": 1,
        "source": "W~VAR.A80, WMISC_6.A80",
        "note": "Технологии превращаются в параметры юнитов; уровни 0..2 для "
                "клинка и щита, 0..3 для коня и лука",
        "blade": {
            "levels": [{"level": i, "warrior": w, "cavalry": c}
                       for i, (w, c) in enumerate(BLADE_LEVELS)],
            "applies_to": [4, 8],
            "comment": "HvFrc: сила удара мечника и всадника по уровню клинка",
        },
        "shield": {
            "levels": [0, 1, 2],
            "applies_to": [3, 4, 8],
            "comment": "cSHILD: защита лучника, мечника и всадника = уровню щита",
        },
        "archer": {
            "humans": [{"level": i, "range": r, "power": p}
                       for i, (r, p) in enumerate(ARC_HUMANS)],
            "kungi": [{"level": i, "range": r, "power": p}
                      for i, (r, p) in enumerate(ARC_KUNGI)],
            "comment": "tARChu / tARCkg: дальность и сила лука по уровню",
        },
        "horse": {
            "levels": [{"level": i, "speed": h, "diag": d}
                       for i, (h, d) in enumerate(HORSE_LEVELS)],
            "applies_to": [8, 17],
            "comment": "HvThor: скорость коня и грюнвера по уровню",
        },
        "base": {
            "force": FORCE,
            "defense": DEFENC,
            "sight": SRANGE,
            "scan": SSCAN,
            "guard_scan": KSSCAN,
            "comment": "таблицы по 27 значений: люди 0..8, кунги 9..17, создания 18..26",
        },
        "unclear": [
            "точная формула боя (как FORCE и DEFENC складываются с уровнем) "
            "восстанавливается в M7",
        ],
    }
    if "--write-legacy-tech" in sys.argv:
        with open(os.path.join(DATA, "tech.json"), "w", encoding="utf-8") as fh:
            json.dump(tech, fh, ensure_ascii=False, indent=1)
    else:
        print("tech.json: пропущен (используется актуальная схема research[]; "
              "для старой схемы укажите --write-legacy-tech)")

    # --- buildings.json ---
    blds = []
    for bid, name, key, cost_key, tile, size, owner in BUILDINGS:
        item = {
            "id": bid,
            "name": name,
            "key": key,
            "health": BUILDING_HEALTH.get(bid),
            "tile": tile,
            "size": size,
            "owner": owner,
            "cost": BUILDING_COSTS.get(cost_key) if cost_key else None,
            "produces": None,
            "build_ticks": None,
            "note": None,
        }
        if bid == 255:
            item["note"] = "шахта: золото, здоровье 255, нейтральная"
            item["cost"] = None
        elif item["note"] is None:
            item["note"] = ("тайл центра и владелец выведены из диапазонов "
                            "тайлов; порядок типов внутри диапазона — допущение")
        if item["cost"] is None and bid not in (255,):
            item["note"] = "цена в оригинале задаётся таблицей кнопок, " \
                           "точное соответствие типу не подтверждено"
        blds.append(item)

    buildings = {
        "version": 1,
        "source": "main.asm:2063 (типы), WLIB1A.A80 (bHEALT), WLIG.A80 (vpTAB)",
        "note": "цены в шестнадцатеричном виде как в оригинале; unknown — "
                "не восстановлено",
        "cost_comment": "vpTAB1: изба, крепость, лесопилка; vpTAB2: доп. постройки",
        "buildings": blds,
    }
    with open(os.path.join(DATA, "buildings.json"), "w", encoding="utf-8") as fh:
        json.dump(buildings, fh, ensure_ascii=False, indent=1)

    # --- units.json ---
    out_path = os.path.join(DATA, "units.json")
    existing = load_existing_units_by_id(out_path)
    units = []
    for t in range(27):
        word = HEALTH_WORDS[t]
        hp = word & 0xFF
        mana = (word >> 8) & 0xFF
        prev = existing.get(t, {})
        # У рабочих сила удара и тип атаки — ручная правка баланса
        # (в оригинале FORCE=0, но по явному приказу они должны бить).
        worker = ROLES[t] == "worker"
        units.append({
            "id": t,
            "name": NAMES[t],
            "role": ROLES[t],
            "health": hp,
            "mana": mana,
            "attack": prev.get("attack", FORCE[t]) if worker else FORCE[t],
            "defense": DEFENC[t],
            "sight": SRANGE[t],
            "scan": SSCAN[t],
            "guard_scan": KSSCAN[t],
            "strike_ticks": STRIKE_TICKS[t],
            "after_strike_ticks": AFTER_STRIKE_TICKS[t],
            "attack_ticks": (STRIKE_TICKS[t] if STRIKE_TICKS[t] > 0 else 0)
                            + AFTER_STRIKE_TICKS[t],
            "sounds": {
                "attack": None if IMPACT_SOUND[t] == 255 else IMPACT_SOUND[t],
                "shot": SHOT_SOUND.get(ATTACK[t][0],
                                        5 if t == 26 else
                                        (4 if ATTACK[t][0] == "siege" else None)),
                "impact": IMPACT_SHOTS.get(t),
            },
            "attack_type": (prev.get("attack_type", ATTACK[t][0])
                            if worker else ATTACK[t][0]),
            "attack_projectile": ATTACK[t][1],
            "shot_damage": SHOT_FORCE.get(ATTACK[t][1]),
            "attack_reload": ATTACK[t][2],
            "cost": prev.get("cost"),
            "hire_ticks": prev.get("hire_ticks"),
            "requires": prev.get("requires", []),
            "note": "цена найма в оригинале задаётся кнопками меню, "
                    "не таблицей по типам",
        })
        for extra_key in ("hire_cost", "hire_wood", "hire_cost_source",
                          "carry_wood", "carry_money", "raise_dead"):
            if extra_key in prev:
                units[-1][extra_key] = prev[extra_key]

    apply_unit_params(units)
    units_doc = {
        "version": 1,
        "source": "WLIE.A80 (HEALTH), W~VAR.A80 (FORCE, DEFENC, sRANGE, sSCAN, ksSCAN)",
        "note": "attack — сила удара вблизи (FORCE), defense 0..4 — защита "
                "(DEFENC), sight и scan — радиусы видимости и сканирования; "
                "attack_type — как воюет: none, melee, bow, siege, spell",
        "units": units,
    }

    # Свои юниты (id >= 27) заводятся вручную и не выводятся из таблиц
    # оригинала. Без этого они пропадали при каждой перегенерации.
    if os.path.exists(out_path):
        try:
            old = json.load(open(out_path, encoding="utf-8"))
            custom = [u for u in old.get("units", []) if u.get("id", 0) >= 27]
        except Exception:
            custom = []
        if custom:
            units_doc["units"].extend(custom)
            print(f"  сохранены свои юниты: {len(custom)}")

    with open(out_path, "w", encoding="utf-8") as fh:
        json.dump(units_doc, fh, ensure_ascii=False, indent=1)

    print(f"tech.json: {len(FORCE)} значений FORCE, уровней клинка {len(BLADE_LEVELS)}")
    print(f"buildings.json: {len(blds)} типов")
    print(f"units.json: {len(units)} типов")


if __name__ == "__main__":
    main()
