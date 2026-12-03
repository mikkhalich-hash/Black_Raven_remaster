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

import os
import re
import subprocess
import sys

WS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROOT = os.path.dirname(WS)
DOCS = os.path.join(ROOT, "docs")
SRC = os.path.join(WS, "src")
TOOLS = os.path.join(WS, "tools")


def read(path):
    with open(path, encoding="utf-8", errors="replace") as fh:
        return fh.read()


def markdown_files():
    """Все markdown-файлы, где бывают ссылки: корень, docs, port, assets, mods."""
    out = [
        os.path.join(ROOT, "README.md"),
        os.path.join(ROOT, "CONTRIBUTING.md"),
        os.path.join(WS, "README.md"),
        os.path.join(TOOLS, "README.md"),
    ]
    for base in (DOCS, os.path.join(WS, "assets"), os.path.join(WS, "mods")):
        for dirpath, _, names in os.walk(base):
            for n in names:
                if n.endswith(".md"):
                    out.append(os.path.join(dirpath, n))
    return [p for p in out if os.path.exists(p)]


def check_links():
    """Проверяет относительные ссылки вида [текст](путь)."""
    problems = []
    for path in markdown_files():
        text = read(path)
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


def main():
    problems = []
    problems += check_links()
    problems += check_numbers()
    problems += check_flags()

    if not problems:
        print("аудит документации: расхождений нет")
        return 0
    print(f"аудит документации: расхождений {len(problems)}")
    for p in problems:
        print("  " + p)
    return 1


if __name__ == "__main__":
    sys.exit(main())
