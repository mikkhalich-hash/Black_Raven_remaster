"""Генерация terrain.json — типы местности: смысл, цвета и проходимость.

Единственный источник данных о местности для движка. В коде порта нет ни
таблицы цветов, ни правила проходимости: всё читается из этого файла.

Источники:
  * смысл и цвета диапазонов — tiles_semantics.json (из WLAND.CPP);
  * проходимость — WLIB1A.A80, процедура setMAP: go_Max = 52,
    тайл 0 — граница, тайлы меньше go_max проходимы, остальные нет.

Цвета подобраны по палитре Spectrum: точные атрибуты оригинала не
восстановлены (раздел 9.1 дорожной карты).

Запуск:
    python gen_terrain_json.py
"""

import json
import os


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


DATA = _repo("port", "assets", "data")

# kind -> (чернила, бумага) в виде "#RRGGBB"
COLORS = {
    "border":         ("#404040", "#CDCDCD"),
    "grass":          ("#005000", "#00CD00"),
    "stone":          ("#606060", "#B0B0A8"),
    "stump":          ("#503000", "#009A00"),
    "path_human":     ("#8B6A30", "#D8C084"),
    "path_kungi":     ("#604020", "#A08050"),
    "trail":          ("#705830", "#C8B078"),
    "ashes":          ("#303030", "#808078"),
    "shore_corner":   ("#000060", "#00CD00"),
    "bridge1":        ("#503010", "#A87840"),
    "bridge2":        ("#40280C", "#906434"),
    "unused":         ("#000000", "#00CD00"),
    "fence_bottom":   ("#403010", "#00CD00"),
    "shore_straight": ("#000060", "#00CD00"),
    "water":          ("#000060", "#0000CD"),
    "shore_block":    ("#000050", "#000090"),
    "forest":         ("#003000", "#007000"),
    "fence":          ("#503814", "#00CD00"),
    "fence_broken":   ("#503814", "#00CD00"),
    "mine":           ("#303030", "#808080"),
    "site3":          ("#CDCD00", "#605030"),
    "build_human":    ("#CDCD00", "#706040"),
    "building_human": ("#CD0000", "#CDCDCD"),
    "build_kungi":    ("#CDCD00", "#403020"),
    "building_kungi": ("#600000", "#C0A080"),
    "site2":          ("#CDCD00", "#605030"),
    "build_hut":      ("#CDCD00", "#605030"),
    "hut":            ("#602000", "#C09050"),
    "build_shack":    ("#CDCD00", "#605030"),
    "shack":          ("#402000", "#A07040"),
    "water_anim":     ("#000060", "#0000CD"),
    "ext3":           ("#CD0000", "#CDCDCD"),
    "ext2":           ("#CD0000", "#CDCDCD"),
    "invisible":      ("#101010", "#202020"),
}

# Правило проходимости из WLIB1A.A80, setMAP.
GO_MAX = 52


def main():
    sem = json.load(open(os.path.join(DATA, "tiles_semantics.json"), encoding="utf-8"))

    ranges = []
    for r in sem["ranges"]:
        kind = r["kind"]
        ink, paper = COLORS.get(kind, ("#000000", "#00CD00"))
        lo, hi = r["from"], r["to"]

        # Диапазон может попасть на границу go_max — тогда делим его.
        pieces = []
        if lo < GO_MAX:
            pieces.append((lo, min(hi, GO_MAX - 1), True))
        if hi >= GO_MAX:
            pieces.append((max(lo, GO_MAX), hi, False))

        for a, b, passable in pieces:
            # Тайл 0 — граница, отдельное правило: непроходим всегда.
            if a == 0:
                passable = False
            ranges.append({
                "from": a,
                "to": b,
                "kind": kind,
                "name": r["name"],
                "ink": ink,
                "paper": paper,
                "passable": passable,
            })

    doc = {
        "version": 1,
        "source": "tiles_semantics.json (WLAND.CPP), проходимость — "
                  "WLIB1A.A80 setMAP",
        "rule": f"go_Max = {GO_MAX}: тайлы меньше {GO_MAX} проходимы, "
                "кроме тайла 0 (граница)",
        "go_max": GO_MAX,
        "default_passable": False,
        "note": "цвета приближены по палитре Spectrum; точные атрибуты "
                "оригинала не восстановлены",
        "cost": {
            "uniform": True,
            "note": "стоимость пути по типам в оригинале не найдена",
        },
        "ranges": ranges,
    }

    out = os.path.join(DATA, "terrain.json")
    with open(out, "w", encoding="utf-8") as fh:
        json.dump(doc, fh, ensure_ascii=False, indent=1)
    print(f"записано {out}: {len(ranges)} диапазонов")


if __name__ == "__main__":
    main()
