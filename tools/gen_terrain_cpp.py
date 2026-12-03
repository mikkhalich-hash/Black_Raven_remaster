"""Генерация таблицы типов местности для ядра на C++.

Читает port/assets/data/tiles_semantics.json и пишет
port/src/core/terrain_data.cpp — статическую таблицу диапазонов
с цветами чернил и бумаги.

Цвета подобраны по палитре Spectrum и смыслу местности; точные атрибуты
оригинала не восстановлены (см. раздел 9.1 дорожной карты).

Запуск:
    python gen_terrain_cpp.py
"""

import json
import os


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


DATA = _repo("port", "assets", "data")
OUT = _repo("port", "src", "core", "terrain_data.cpp")

# kind -> (чернила, бумага) в 0xRRGGBB
COLORS = {
    "border":         (0x404040, 0xCDCDCD),
    "grass":          (0x005000, 0x00CD00),
    "stone":          (0x606060, 0xB0B0A8),
    "stump":          (0x503000, 0x009A00),
    "path_human":     (0x8B6A30, 0xD8C084),
    "path_kungi":     (0x604020, 0xA08050),
    "trail":          (0x705830, 0xC8B078),
    "ashes":          (0x303030, 0x808078),
    "shore_corner":   (0x000060, 0x00CD00),
    "bridge1":        (0x503010, 0xA87840),
    "bridge2":        (0x40280C, 0x906434),
    "unused":         (0x000000, 0x00CD00),
    "fence_bottom":   (0x403010, 0x00CD00),
    "shore_straight": (0x000060, 0x00CD00),
    "water":          (0x000060, 0x0000CD),
    "shore_block":    (0x000050, 0x000090),
    "forest":         (0x003000, 0x007000),
    "fence":          (0x503814, 0x00CD00),
    "fence_broken":   (0x503814, 0x00CD00),
    "mine":           (0x808080, 0x303030),
    "site3":          (0xCDCD00, 0x605030),
    "build_human":    (0xCDCD00, 0x706040),
    "building_human": (0xCD0000, 0xCDCDCD),
    "build_kungi":    (0xCDCD00, 0x403020),
    "building_kungi": (0x600000, 0xC0A080),
    "site2":          (0xCDCD00, 0x605030),
    "build_hut":      (0xCDCD00, 0x605030),
    "hut":            (0x602000, 0xC09050),
    "build_shack":    (0xCDCD00, 0x605030),
    "shack":          (0x402000, 0xA07040),
    "water_anim":     (0x000060, 0x0000CD),
    "ext3":           (0xCD0000, 0xCDCDCD),
    "ext2":           (0xCD0000, 0xCDCDCD),
    "invisible":      (0x101010, 0x202020),
}


def main():
    data = json.load(open(os.path.join(DATA, "tiles_semantics.json"), encoding="utf-8"))
    lines = [
        "// core/terrain_data — сгенерированная таблица типов местности.",
        "//",
        "// Источник: port/assets/data/tiles_semantics.json (из WLAND.CPP).",
        "// Генератор: port/tools/gen_terrain_cpp.py — править его, а не этот файл.",
        "//",
        "// Цвета — приближение по палитре Spectrum; точные атрибуты оригинала",
        "// не восстановлены (раздел 9.1 дорожной карты).",
        "#include \"core/terrain.h\"",
        "",
        "namespace br {",
        "",
        "const TerrainRange kTerrainRanges[] = {",
    ]
    for r in data["ranges"]:
        kind = r["kind"]
        ink, paper = COLORS.get(kind, (0x000000, 0x00CD00))
        name = r["name"].replace("\\", "\\\\").replace('"', '\\"')
        lines.append(
            f'    {{{r["from"]:3d}, {r["to"]:3d}, 0x{ink:06X}u, 0x{paper:06X}u}},'
            f'  // {kind} — {name}')
    lines += [
        "};",
        "",
        "const int kTerrainRangeCount =",
        "    int(sizeof(kTerrainRanges) / sizeof(kTerrainRanges[0]));",
        "",
        "}  // namespace br",
        "",
    ]
    open(OUT, "w", encoding="utf-8").write("\n".join(lines))
    print(f"записано {OUT}: {len(data['ranges'])} диапазонов")

    # --- terrain.json: проходимость ---
    # Правило из WLIB1A.A80, setMAP: тайл 0 — граница, тайлы меньше
    # go_Max (52) — свободны, остальные непроходимы.
    GO_MAX = 52
    passable_ranges = []
    for r in data["ranges"]:
        lo, hi = r["from"], r["to"]
        if lo == 0:
            passable_ranges.append({"from": 0, "to": 0, "passable": False,
                                    "kind": r["kind"]})
            if hi == 0:
                continue
            lo = 1
        if lo < GO_MAX:
            passable_ranges.append({"from": lo, "to": min(hi, GO_MAX - 1),
                                    "passable": True, "kind": r["kind"]})
        if hi >= GO_MAX:
            passable_ranges.append({"from": max(lo, GO_MAX), "to": hi,
                                    "passable": False, "kind": r["kind"]})

    terrain = {
        "version": 1,
        "source": "WLIB1A.A80, setMAP; go_Max = 52",
        "rule": "тайл 0 — граница; тайлы 1..51 проходимы; 52 и выше — нет",
        "go_max": GO_MAX,
        "cost": {"uniform": True,
                 "note": "стоимость пути по типам в оригинале не найдена — все клетки равны"},
        "ranges": passable_ranges,
    }
    with open(os.path.join(DATA, "terrain.json"), "w", encoding="utf-8") as fh:
        json.dump(terrain, fh, ensure_ascii=False, indent=1)
    print(f"записано terrain.json: {len(passable_ranges)} диапазонов проходимости")


if __name__ == "__main__":
    main()
