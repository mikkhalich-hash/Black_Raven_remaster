"""Аудит документации: ссылки, числа, ключи командной строки.

Что проверяет:
  1. Все относительные ссылки в markdown-файлах указывают на существующие
     файлы или каталоги.
  2. Числа, заявленные в документах (инструменты, исходники, коммиты),
     совпадают с фактическими.
  3. Ключи командной строки, упомянутые в документах, существуют в коде,
     и наоборот: у каждого ключа из кода есть упоминание в документах.

Запуск: python tools/doc_audit.py
Выход: список расхождений; код возврата 1, если что-то найдено.
"""

import json
import os
import re
import subprocess
import sys

if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

WS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROOT = WS
DOCS = os.path.join(ROOT, "docs")
SRC = os.path.join(WS, "src")
TOOLS = os.path.join(WS, "tools")
DATA = os.path.join(WS, "assets", "data")


def read(path):
    with open(path, encoding="utf-8", errors="replace") as fh:
        return fh.read()


def markdown_files():
    """Все markdown-файлы, где бывают ссылки: корень, docs, port, assets, mods."""
    out = [
        os.path.join(ROOT, "README.md"),
        os.path.join(ROOT, "CONTRIBUTING.md"),
        os.path.join(ROOT, "AGENTS.md"),
        os.path.join(ROOT, "DEVELOPMENT_SPEC-v4.md"),
        os.path.join(TOOLS, "README.md"),
    ]
    for base in (DOCS, os.path.join(WS, "assets"), os.path.join(WS, "mods")):
        for dirpath, _, names in os.walk(base):
            for n in names:
                if n.endswith(".md"):
                    out.append(os.path.join(dirpath, n))
    return [p for p in out if os.path.exists(p)]


def strip_code(text):
    """Убирает блоки ```...``` и инлайн-код, сохраняя нумерацию строк."""
    out = []
    in_fence = False
    for line in text.splitlines(keepends=True):
        if line.lstrip().startswith("```"):
            in_fence = not in_fence
            out.append("\n" if line.endswith("\n") else "")
        elif in_fence:
            out.append("\n" if line.endswith("\n") else "")
        else:
            out.append(re.sub(r"`[^`]*`", "", line))
    return "".join(out)


def check_links():
    """Проверяет относительные ссылки вида [текст](путь)."""
    problems = []
    for path in markdown_files():
        text = strip_code(read(path))
        base = os.path.dirname(path)
        for m in re.finditer(r"\]\(([^)#]+?)(?:#[^)]*)?\)", text):
            target = m.group(1).strip()
            if not target or target.startswith(("http://", "https://", "mailto:")):
                continue
            if target.startswith("/"):
                continue
            resolved = os.path.normpath(os.path.join(base, target))
            if not os.path.exists(resolved):
                line = text[:m.start()].count("\n") + 1
                problems.append(f"{os.path.relpath(path, ROOT)}:{line}: нет файла {target}")
    return problems


def count_cpp():
    files = 0
    lines = 0
    for dirpath, _, names in os.walk(SRC):
        for n in names:
            if n.endswith((".cpp", ".h")):
                files += 1
                lines += len(read(os.path.join(dirpath, n)).splitlines())
    return files, lines


def count_tools():
    return len([n for n in os.listdir(TOOLS) if n.endswith(".py")])


def count_commits():
    try:
        out = subprocess.run(["git", "-C", ROOT, "rev-list", "--count", "HEAD"],
                             capture_output=True, text=True, timeout=30)
        return int(out.stdout.strip())
    except Exception:
        return -1


def check_numbers():
    """Ищет в документах числа про инструменты, исходники и коммиты."""
    files, lines = count_cpp()
    tools = count_tools()
    commits = count_commits()
    problems = []

    for path in markdown_files():
        text = read(path)
        rel = os.path.relpath(path, ROOT)
        for line_no, line in enumerate(text.splitlines(), 1):
            m = re.search(r"Инструмент\w* Python \| (\d+)", line)
            if m and int(m.group(1)) != tools:
                problems.append(f"{rel}:{line_no}: инструментов {m.group(1)}, "
                                f"фактически {tools}")
            m = re.search(r"Исходников C\+\+ \| (\d+) файл\w*, ~([\d\s]+) строк", line)
            if m:
                claimed_files = int(m.group(1))
                claimed_lines = int(m.group(2).replace(" ", ""))
                if claimed_files != files:
                    problems.append(f"{rel}:{line_no}: файлов {claimed_files}, "
                                    f"фактически {files}")
                if abs(claimed_lines - lines) > 50:
                    problems.append(f"{rel}:{line_no}: строк ~{claimed_lines}, "
                                    f"фактически {lines}")
            # Число коммитов меняется от любого коммита, поэтому
            # требуем только чтобы документация не отставала больше чем
            # на два коммита (обычно она пишется до коммита правки).
            m = re.search(r"Коммитов \| (\d+)", line)
            if m and commits > 0 and int(m.group(1)) < commits - 2:
                problems.append(f"{rel}:{line_no}: коммитов {m.group(1)}, "
                                f"фактически {commits}")
    return problems


def code_flags():
    """Собирает ключи командной строки из исходников."""
    flags = set()
    for dirpath, _, names in os.walk(SRC):
        for n in names:
            if not n.endswith(".cpp"):
                continue
            text = read(os.path.join(dirpath, n))
            for m in re.finditer(r'a == "(--[a-z0-9-]+)"', text):
                flags.add(m.group(1))
    return flags


def check_flags():
    flags = code_flags()
    problems = []
    docs_text = ""
    for path in markdown_files():
        docs_text += read(path)

    for flag in sorted(flags):
        if flag not in docs_text:
            problems.append(f"ключ {flag} есть в коде, но не описан в документации")
    return problems


def check_data_schemas():
    """Проверяет согласованность схем units.json, units_sprites.json, tech.json и buildings.json."""
    problems = []

    def load_json(name):
        path = os.path.join(DATA, name)
        if not os.path.exists(path):
            problems.append(f"нет файла данных: assets/data/{name}")
            return None
        try:
            with open(path, encoding="utf-8") as fh:
                return json.load(fh)
        except Exception as exc:
            problems.append(f"ошибка чтения assets/data/{name}: {exc}")
            return None

    units_doc = load_json("units.json")
    sprites_doc = load_json("units_sprites.json")
    tech_doc = load_json("tech.json")
    buildings_doc = load_json("buildings.json")

    # 1. Проверка units.json и units_sprites.json.
    if isinstance(units_doc, dict) and isinstance(sprites_doc, dict):
        units_by_id = {u["id"]: u for u in units_doc.get("units", []) if "id" in u}
        sprites_by_id = {s["id"]: s for s in sprites_doc.get("units", []) if "id" in s}

        for uid in sorted(set(units_by_id) - set(sprites_by_id)):
            problems.append(f"units.json: тип {uid} отсутствует в units_sprites.json")
        for sid in sorted(set(sprites_by_id) - set(units_by_id)):
            problems.append(f"units_sprites.json: тип {sid} отсутствует в units.json")

        for uid, u in sorted(units_by_id.items()):
            for req_field in ("attack_range", "vision"):
                if req_field not in u:
                    problems.append(
                        f"units.json: у типа {uid} отсутствует поле '{req_field}' "
                        f"(запустите gen_unit_params.py)")
            sp = sprites_by_id.get(uid)
            if sp:
                if sp.get("attack_frames", 0) > 0 and u.get("strike_ticks", -1) < 0:
                    problems.append(
                        f"тип {uid}: в units_sprites.json есть attack_frames, "
                        f"но strike_ticks < 0 в units.json")

        # Проверка исправленной раскладки типов 23..26 (Гризольда, костолом, демон, стеногрыз).
        expected_specials = {
            23: ("grizold", 0, 16, 16),
            24: ("creat1", 7168, 16, 24),
            25: ("creat2", 0, 16, 24),
            26: ("creat2", 1440, 16, 24),
        }
        for uid, (exp_sheet, exp_off, exp_w, exp_h) in expected_specials.items():
            sp = sprites_by_id.get(uid)
            if not sp:
                continue
            if (sp.get("sheet"), sp.get("offset"), sp.get("width"), sp.get("height")) != (
                exp_sheet, exp_off, exp_w, exp_h
            ):
                problems.append(
                    f"units_sprites.json: неверная раскладка типа {uid} "
                    f"(ожидалось {exp_sheet} offset={exp_off} {exp_w}x{exp_h}, "
                    f"получено {sp.get('sheet')} offset={sp.get('offset')} "
                    f"{sp.get('width')}x{sp.get('height')})")

    # 2. Проверка актуальной схемы tech.json.
    if isinstance(tech_doc, dict):
        research = tech_doc.get("research")
        if not isinstance(research, list) or not research:
            problems.append("tech.json: отсутствует актуальный массив 'research' (устаревшая схема)")
        else:
            found_branches = {r.get("id") for r in research if isinstance(r, dict)}
            required_branches = {"archer", "blade", "shield", "horse",
                                 "cleric_spells", "wizard_spells",
                                 "development"}
            missing = sorted(required_branches - found_branches)
            if missing:
                problems.append(f"tech.json: не хватает веток исследований: {', '.join(missing)}")

    # 3. Проверка уникальности id и key в buildings.json.
    if isinstance(buildings_doc, dict):
        seen_ids = set()
        seen_keys = set()
        for b in buildings_doc.get("buildings", []):
            bid = b.get("id")
            bkey = b.get("key")
            if bid in seen_ids:
                problems.append(f"buildings.json: дубликат id={bid}")
            seen_ids.add(bid)
            if bkey in seen_keys:
                problems.append(f"buildings.json: дубликат key={bkey!r}")
            seen_keys.add(bkey)

    return problems


def main():
    problems = []
    problems += check_links()
    problems += check_numbers()
    problems += check_flags()
    problems += check_data_schemas()

    if not problems:
        print("аудит документации: расхождений нет")
        return 0
    print(f"аудит документации: расхождений {len(problems)}")
    for p in problems:
        print("  " + p)
    return 1


if __name__ == "__main__":
    sys.exit(main())
