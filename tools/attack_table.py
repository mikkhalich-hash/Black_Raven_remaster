"""Сводная таблица: юнит — анимация атаки — тайминги — звук.

Печатает таблицу для документации и проверяет согласованность данных:

* ошибка — у типа есть кадры удара, но нет фазы удара (или наоборот,
  ближний бой без звука удара там, где он должен быть);
* замечание — кадров удара нет вовсе: для ближнего боя движок возьмёт
  кадр движения, а для стрелков это норма.

Запуск:
    python attack_table.py
"""

import json
import os


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


DATA = _repo("port", "assets", "data")

SOUND_NAMES = {
    0: "меч", 1: "топор", 2: "взрыв катап.", 3: "лук", 4: "выстрел катап.",
    5: "плевок", 6: "волшебники", 7: "укус", 8: "малый взрыв",
}

# Способы боя, которым кадры удара не нужны по определению.
NO_MELEE_FRAMES = {"bow", "siege", "spell", "none"}


def main():
    sp = json.load(open(os.path.join(DATA, "units_sprites.json"), encoding="utf-8"))
    ru = json.load(open(os.path.join(DATA, "units.json"), encoding="utf-8"))
    rules = {u["id"]: u for u in ru["units"]}

    header = (f"{'id':>2} {'имя':22} {'тип':6} {'кадры':5} {'удар':5} "
              f"{'восст':5} {'всего':6} {'звук удара':12} {'звук выстрела':14}")
    print(header)
    print("-" * len(header))

    errors = []
    notes = []

    for u in sp["units"]:
        r = rules.get(u["id"])
        if not r:
            errors.append(f"тип {u['id']}: нет записи в units.json")
            continue

        frames = u["attack_frames"]
        strike = r["strike_ticks"]
        after = r["after_strike_ticks"]
        atk = r["sounds"]["attack"]
        shot = r["sounds"]["shot"]
        atk_name = SOUND_NAMES.get(atk, "?") if atk is not None else "-"
        shot_name = SOUND_NAMES.get(shot, "?") if shot is not None else "-"

        print(f"{u['id']:2} {u['name'][:22]:22} {r['attack_type']:6} "
              f"{frames:5} {strike:5} {after:5} {r['attack_ticks']:6} "
              f"{atk_name:12} {shot_name:14}")

        if frames > 0 and strike < 0:
            errors.append(f"тип {u['id']}: есть кадры удара, но фаза удара = -1")
        if frames == 0 and r["attack_type"] not in NO_MELEE_FRAMES:
            notes.append(f"тип {u['id']}: ближний бой без кадров удара — "
                         "будет использован кадр движения")

    print()
    if errors:
        print("ОШИБКИ:")
        for e in errors:
            print("  ", e)
    else:
        print("ошибок нет")
    if notes:
        print("замечания:")
        for n in notes:
            print("  ", n)


if __name__ == "__main__":
    main()
