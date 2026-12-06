#!/usr/bin/env python3
"""Проверка меню юнитов и зданий: слоты, иконки, ключи, уровни."""
from __future__ import annotations

import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA = os.path.join(ROOT, "assets", "data")
ICON_MAX = 79

KINDS = {"move", "attack", "stop", "shield", "hold", "spell", "harvest",
         "harvest_menu", "repair", "build_menu", "build", "research",
         "hire", "page", "back", "cancel", "info", "path", "wall",
         "deliver", "drop_cargo"}


def load(name):
    with open(os.path.join(DATA, name), encoding="utf-8") as f:
        return json.load(f)


def main() -> int:
    units = load("unit_menu.json")["types"]
    buildings = load("building_menu.json")["buildings"]
    rules = load("buildings.json")["buildings"]
    tech = load("tech.json")["research"]
    unit_ids = {u["id"] for u in load("units.json")["units"]}
    keys = {b["key"] for b in rules}
    branches = {r["id"]: len(r.get("levels", [])) for r in tech}
    errors: list[str] = []

    def check_actions(where, actions, pages=()):
        if len(actions) > 6:
            errors.append(f"{where}: {len(actions)} кнопок (максимум 6)")
        for pos, a in enumerate(actions, 1):
            if not a:
                continue
            kind = a.get("kind", "")
            if kind not in KINDS:
                errors.append(f"{where}.{pos}: неизвестный kind {kind!r}")
            icon = a.get("icon", -1)
            if icon < -1 or icon > ICON_MAX:
                errors.append(f"{where}.{pos}: icon {icon} вне 0..{ICON_MAX}")
            base = a.get("icon_base", -1)
            if base >= 0:
                if base > ICON_MAX:
                    errors.append(f"{where}.{pos}: icon_base {base} > {ICON_MAX}")
                if a.get("branch") not in branches:
                    errors.append(f"{where}.{pos}: иконка без ветки {a.get('branch')!r}")
                elif base + branches[a["branch"]] > ICON_MAX:
                    errors.append(f"{where}.{pos}: icon_base {base} + уровни выходит за лист")
            if a.get("min_level", 0) and a.get("branch") not in branches:
                errors.append(f"{where}.{pos}: min_level без ветки")
            if kind == "hire" and a.get("arg") not in unit_ids:
                errors.append(f"{where}.{pos}: нет юнита {a.get('arg')}")
            if kind == "build" and a.get("key") not in keys:
                errors.append(f"{where}.{pos}: нет здания {a.get('key')!r}")
            if a.get("requires") and a["requires"] not in keys:
                errors.append(f"{where}.{pos}: requires {a['requires']!r}")
            if kind == "research":
                key = a.get("key", "")
                if key not in branches:
                    errors.append(f"{where}.{pos}: нет ветки {key!r}")
                elif a.get("level", 0) > branches[key]:
                    errors.append(f"{where}.{pos}: уровень {a.get('level')} > {branches[key]}")
            if kind == "page" and a.get("arg") not in pages:
                errors.append(f"{where}.{pos}: нет страницы {a.get('arg')}")

    for type_key, entry in units.items():
        if not type_key.isdigit() or int(type_key) not in unit_ids:
            errors.append(f"unit_menu: нет типа {type_key}")
        if isinstance(entry, list):
            check_actions(f"unit {type_key}", entry)
        else:
            pages = {int(p) for p in entry.get("pages", {})}
            check_actions(f"unit {type_key}", entry.get("main", []), pages)
            for page, actions in entry.get("pages", {}).items():
                check_actions(f"unit {type_key} page {page}", actions, pages)

    for key, actions in buildings.items():
        if key not in keys:
            errors.append(f"building_menu: нет здания {key!r}")
        check_actions(f"building {key}", actions)

    for err in errors:
        print("ошибка:", err)
    print(f"меню: ошибок {len(errors)}")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
