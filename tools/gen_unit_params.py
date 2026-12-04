"""Добавление в units.json параметров из оригинальных таблиц.

Источники (ASM80):
  * sRANGE (W~VAR.A80) — радиус видимости; в коде прибавляется 2,
    поэтому vision = sRANGE + 2;
  * sSCAN (W~VAR.A80) — дальность сканирования (0 — не замечает);
  * FORCE/BFORCE — сила удара и снаряда (уже есть);
  * tARChu/tARCkg (WMISC_6.A80) — дальность стрельбы лучников по уровням
    апгрейда: люди 2/2/2 (+2 → 4), кунги 1/1/2 (+2 → 3/3/4);
  * KATrng (W~VAR.A80) — катапульта: CP 9 (до 8 клеток) у своих,
    CP 7 (до 6) у врага на высокой сложности;
  * KilNxt/NxtTro/TimTro (WLIH.A80) — вид трупа и время гниения.

Итоговые поля юнита:
  attack_range   — дальность атаки в клетках;
  vision         — радиус видимости в клетках;
  scan           — радиус обнаружения (0 — не обнаруживает);
  leaves_corpse  — оставляет ли труп;
  corpse_rot_ticks — сколько тиков труп разлагается всего.
"""

import json
import os


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


DATA = _repo("port", "assets", "data", "units.json")

# sRANGE по типам (0..26), затем +2.
SRANGE = [
    0, 0, 0, 1, 0, 0, 2, 3, 1,
    0, 0, 0, 0, 0, 0, 2, 3, 1,
    0, 0, 0, 0, 0, 0, 2, 2, 2,
]

# sSCAN по типам.
SSCAN = [
    0, 0, 0, 3, 1, 2, 4, 8, 1,
    0, 0, 0, 2, 1, 2, 4, 8, 1,
    1, 1, 1, 1, 0, 0, 1, 2, 3,
]

# Вид трупа (KilNxt) и цепочки гниения (NxtTro), время фаз (TimTro).
KILNXT = [3, 3, 3, 3, 3, 3, 3, 17, 3,
          7, 7, 7, 7, 7, 7, 7, 17, 7,
          13, 15, 14, 11, 3, 7, 10, 10, 10]
NEXT = [0xFF, 0, 1, 2, 0xFF, 4, 5, 6, 0xFF, 9, 8, 12, 0xFF, 12, 12, 12, 0xFF, 0xFF]
TICKS = [50, 60, 60, 70, 50, 60, 60, 70, 1, 1, 1, 50, 40, 50, 50, 50, 1, 80]

# Дальность атаки по типу: ближний бой 1, лук 4, осадные 8, магия 5.
ATTACK_RANGE = {
    3: 4, 12: 4,                      # лучник, лангольер
    7: 8, 16: 8,                      # катапульты
    5: 5, 6: 5, 14: 5, 15: 5,         # священник, волшебник, некромант, варлок
}
DEFAULT_ATTACK_RANGE = 1


def rot_ticks(view):
    total = 0
    cur = view
    while True:
        total += TICKS[cur]
        nxt = NEXT[cur]
        if nxt == 0xFF:
            return total
        cur = nxt


def apply_unit_params(units):
    """Заполняет в списке юнитов дальность атаки, обзор, скан и параметры трупа."""
    for item in units:
        uid = int(item["id"])
        item["attack_range"] = ATTACK_RANGE.get(uid, DEFAULT_ATTACK_RANGE)
        # Свои (добавленные) типы с id >= 27 берут значения по умолчанию:
        # в оригинальных таблицах их нет.
        srange = SRANGE[uid] if uid < len(SRANGE) else 0
        sscan = SSCAN[uid] if uid < len(SSCAN) else 1
        view = KILNXT[uid] if uid < len(KILNXT) else 3
        item["vision"] = srange + 2
        item["scan"] = sscan
        item["corpse_view"] = view
        # Труп оставляют все: у катапульты свой спрайт, у созданий — тоже.
        item["leaves_corpse"] = True
        item["corpse_rot_ticks"] = rot_ticks(view)


def main():
    doc = json.load(open(DATA, encoding="utf-8"))
    units = doc["units"] if isinstance(doc, dict) else doc

    apply_unit_params(units)

    with open(DATA, "w", encoding="utf-8") as fh:
        json.dump(doc, fh, ensure_ascii=False, indent=1)

    print("units.json обновлён")
    print("тип  название           атака  обзор  скан  труп  гниение")
    for item in units:
        print(f"{item['id']:3}  {item['name'][:18]:18} {item['attack_range']:5} "
              f"{item['vision']:6} {item['scan']:5} "
              f"{item['corpse_rot_ticks']:5} тиков")


if __name__ == "__main__":
    main()
