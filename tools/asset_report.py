"""Считает, сколько раз каждый ассет грузится и где.

Нужно, чтобы честно ответить на вопрос «нужна ли система ассетов»:
если один и тот же файл грузится в нескольких местах одинаковым кодом,
то система нужна; если по одному разу — это преждевременная сложность.
"""

import os
import re


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


ROOT = _repo("port", "src")
LOADERS = re.compile(
    r"(loadTerrain|loadUnitCatalog|loadUnitSheets|loadRules|loadResources|"
    r"loadTileset|parseFile|loadMap|loadFont|loadPassRules|MusicPlayer|"
    r"SDL_LoadPNG|loadEffects)")


def main():
    total = 0
    per_file = {}
    for dirpath, _dirs, files in os.walk(ROOT):
        for name in sorted(files):
            if not name.endswith((".cpp", ".h")):
                continue
            path = os.path.join(dirpath, name)
            lines = open(path, encoding="utf-8").read().splitlines()
            hits = [(i + 1, l.strip()) for i, l in enumerate(lines)
                    if LOADERS.search(l)]
            if hits:
                per_file[os.path.relpath(path, ROOT)] = hits
                total += len(hits)

    print(f"вызовов загрузки всего: {total}\n")
    for name, hits in per_file.items():
        print(f"--- {name}: {len(hits)}")
        for line, text in hits:
            print(f"   {line:4} {text[:88]}")
        print()

    # Какие ассеты грузятся из двух и более мест.
    assets = {}
    pattern = re.compile(r'"(assets/[\w./_-]+)"')
    for dirpath, _dirs, files in os.walk(ROOT):
        for name in files:
            if not name.endswith((".cpp", ".h")):
                continue
            path = os.path.join(dirpath, name)
            for line in open(path, encoding="utf-8"):
                for a in pattern.findall(line):
                    key = os.path.basename(a) or a
                    assets.setdefault(key, set()).add(
                        os.path.relpath(path, ROOT))

    print("ассеты, упомянутые в двух и более файлах:")
    for a, where in sorted(assets.items()):
        if len(where) > 1:
            print(f"   {a:24} {sorted(where)}")


if __name__ == "__main__":
    main()
