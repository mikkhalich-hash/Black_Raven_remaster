"""Генерация corpses.json — трупы и фазы гниения.

Источники:
  * KilNxt (WLIH.A80) — тип юнита -> вид трупа;
  * NxtTro (WLIH.A80) — следующая фаза вида, 0xFF = труп исчезает;
  * TimTro (WLIH.A80) — сколько тиков длится фаза;
  * WYTr (WLIB2.A80) — спрайт трупа: WMISC2 + вид*64, кадр 16x16 (64 байта: 2 колонки по 8 пикселей, 16 строк, 2 байта на строку).

Цепочки гниения:
  3 -> 2 -> 1 -> 0 -> исчез (пехота людей)
  7 -> 6 -> 5 -> 4 -> исчез (пехота кунгов)
  10 -> 8 -> исчез, 11 -> 12 -> исчез, 13/14/15 -> 12 -> исчез
  9 -> 9 (в оригинале не завершается), 16/17 -> исчез сразу
"""

import json
import os
import sys


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


DATA = _repo("port", "assets", "data")

# Тип юнита -> вид трупа (KilNxt, 27 значений).
TYPE_TO_VIEW = [
    3, 3, 3, 3, 3, 3, 3, 17, 3,        # люди 0..8
    7, 7, 7, 7, 7, 7, 7, 17, 7,        # кунги 9..17
    13, 15, 14, 11, 3, 7, 10, 10, 10,  # создания 18..26
]

# Следующая фаза (NxtTro), 0xFF = конец.
NEXT = [0xFF, 0, 1, 2, 0xFF, 4, 5, 6, 0xFF, 9, 8, 12, 0xFF, 12, 12, 12, 0xFF, 0xFF]

# Время фазы в тиках (TimTro).
TICKS = [50, 60, 60, 70, 50, 60, 60, 70, 1, 1, 1, 50, 40, 50, 50, 50, 1, 80]


def main():
    if "--force" not in sys.argv:
        raise SystemExit(
            "УСТАРЕЛО: количество кадров трупов не совпадает с текущим "
            "атласом; используйте gen_wmisc_sprites.py; запуск без "
            "--force запрещён")
    views = []
    for i in range(18):
        nxt = NEXT[i]
        views.append({
            "id": i,
            "ticks": TICKS[i],
            "next": None if nxt == 0xFF else nxt,
        })

    doc = {
        "version": 1,
        "source": "WLIH.A80 (KilNxt, NxtTro, TimTro), WLIB2.A80 (WYTr)",
        "note": "труп рисуется спрайтом вида из wmisc.dat; фазы сменяются "
                "по таймеру, последняя исчезает",
        "sprite": {
            "file": "wmisc.dat",
            "offset": 0,
            "width": 16,
            "height": 16,
            "frame_bytes": 64,
            "count": 18,
        },
        "views": views,
        "type_to_view": TYPE_TO_VIEW,
        "special": {
            "17": "катапульта: спрайт из MEM6, не из wmisc.dat",
        },
    }

    out = os.path.join(DATA, "corpses.json")
    with open(out, "w", encoding="utf-8") as fh:
        json.dump(doc, fh, ensure_ascii=False, indent=1)
    print(f"записано {out}: видов {len(views)}, типов {len(TYPE_TO_VIEW)}")

    chains = {}
    for t, v in enumerate(TYPE_TO_VIEW):
        chain = [v]
        cur = v
        while views[cur]["next"] is not None and len(chain) < 6:
            cur = views[cur]["next"]
            chain.append(cur)
        chains.setdefault(tuple(chain), []).append(t)
    print("цепочки гниения:")
    for chain, types in chains.items():
        print(f"  {chain} — типы {types}")


if __name__ == "__main__":
    main()
