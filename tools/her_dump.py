"""Разбор файлов .her — стартовые юниты карты.

Формат (по результатам анализа 34 карт, 1542 записи):

    запись = 5 байт
      [0] владелец   0 / 1 / 2
      [1] тип юнита  0..25
      [2] X          0..63
      [3] Y          0..63
      [4] параметр   знаковый байт: 0..7 и −8..−1

Данные идут с начала файла, хвост залит 0xFF.

Запуск:
    python her_dump.py               # сводка по всем картам
    python her_dump.py w101_s4       # подробно по одной
"""

import glob
import json
import os
import sys
from collections import Counter


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


GAME = _repo("br_port", "src", "release", "nedogame")
OUT = _repo("port", "assets", "data")
REC = 5


def parse(path):
    raw = open(path, "rb").read()
    end = len(raw)
    while end > 0 and raw[end - 1] == 0xFF:
        end -= 1
    data = raw[:end]
    n = len(data) // REC
    recs = []
    for i in range(n):
        r = data[i * REC:(i + 1) * REC]
        recs.append({
            "owner": r[0],
            "kind": r[1],
            "x": r[2],
            "y": r[3],
            "param": r[4] - 256 if r[4] > 127 else r[4],
        })
    tail = data[n * REC:]
    return recs, tail


def main():
    target = sys.argv[1] if len(sys.argv) > 1 else None
    paths = sorted(glob.glob(os.path.join(GAME, "map", "*.her")))
    if target:
        paths = [p for p in paths if os.path.basename(p).startswith(target + ".")]

    summary = []
    for p in paths:
        name = os.path.splitext(os.path.basename(p))[0]
        recs, tail = parse(p)
        owners = Counter(r["owner"] for r in recs)
        kinds = Counter(r["kind"] for r in recs)
        entry = {
            "map": name,
            "count": len(recs),
            "owners": dict(sorted(owners.items())),
            "kinds": dict(sorted(kinds.items())),
            "tail": list(tail),
            "units": recs,
        }
        summary.append(entry)
        if target:
            print(f"=== {name}: {len(recs)} записей, хвост {len(tail)} байт ===")
            for i, r in enumerate(recs):
                print(f"  {i:3}: владелец {r['owner']}  тип {r['kind']:2}  "
                      f"({r['x']:2},{r['y']:2})  параметр {r['param']:+d}")
        else:
            print(f"{name:12} {len(recs):3} записей  владельцы {dict(owners)}")

    os.makedirs(OUT, exist_ok=True)
    out = os.path.join(OUT, "units_" + (target or "all") + ".json")
    with open(out, "w", encoding="utf-8") as fh:
        json.dump(summary, fh, ensure_ascii=False, indent=1)
    print(f"\nсохранено: {out}")


if __name__ == "__main__":
    main()
