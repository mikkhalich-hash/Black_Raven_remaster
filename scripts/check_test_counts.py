#!/usr/bin/env python3
"""Сверяет число тестов ctest в актуальных документах с фактическим.

Читает `ctest --test-dir <build> -N`, берёт `Total Tests: N` и проверяет
упоминания вида `81/81`, `81 тест`, `81 сценариев ctest` в строках, где есть
`ctest` или `passed`. С `--fix` обновляет найденные числа.

Запуск: python scripts/check_test_counts.py [build] [--fix]
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

FILES = (
    "README.md",
    "docs/BETA_STATUS.md",
    "docs/AI_FIX_PLAN_STATUS.md",
    "docs/ARCHITECTURE.md",
    "docs/ENVIRONMENT.md",
    "docs/PROGRESS.md",
    "docs/SPEC_COMPLIANCE.md",
)
FRACTION_RE = re.compile(r"(?<![\d/])(\d+)/(\d+)(?![\d/])")
WORD_RE = re.compile(
    r"(?P<open>\*\*|__|\*|_)?\b(?P<num>\d+)\b(?P<close>\*\*|__|\*|_)?"
    r"(?P<tail>\s+(?:тест(?:ов|а)?|сценари(?:ев|я|й)))",
    re.IGNORECASE,
)


def find_ctest(root: Path) -> list[str] | None:
    exe = shutil.which("ctest")
    if exe:
        return [exe]
    for name in ("ctest.exe", "ctest"):
        candidate = root / "toolchain" / "w64devkit" / "bin" / name
        if candidate.exists():
            return [str(candidate)]
    return None


def total_tests(root: Path, build_dir: Path) -> int:
    ctest = find_ctest(root)
    if not ctest:
        raise RuntimeError("ctest не найден: добавьте toolchain/w64devkit/bin в PATH")
    env = os.environ.copy()
    env["LC_ALL"] = "C"
    proc = subprocess.run(
        ctest + ["--test-dir", str(build_dir), "-N"],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        env=env,
        cwd=root,
        check=False,
    )
    match = re.search(r"Total Tests:\s*(\d+)", proc.stdout + proc.stderr)
    if not match:
        raise RuntimeError("не удалось определить число тестов из вывода ctest -N")
    return int(match.group(1))


def check_line(line: str, total: int) -> tuple[str, list[str]]:
    problems: list[str] = []
    if "ctest" not in line.lower() and "passed" not in line.lower():
        return line, problems

    def fix_fraction(match: re.Match[str]) -> str:
        a, b = int(match.group(1)), int(match.group(2))
        if a == b and a >= 10 and a != total:
            problems.append(f"указано {match.group(0)}, фактически {total}/{total}")
            return f"{total}/{total}"
        return match.group(0)

    def fix_word(match: re.Match[str]) -> str:
        value = int(match.group("num"))
        if value != total:
            tail = match.group("tail")
            problems.append(f"указано {match.group(0).strip()}, фактически {total}{tail}")
            return (f"{match.group('open') or ''}{total}"
                    f"{match.group('close') or ''}{tail}")
        return match.group(0)

    line = FRACTION_RE.sub(fix_fraction, line)
    line = WORD_RE.sub(fix_word, line)
    return line, problems


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("build_dir", nargs="?", default="build",
                        help="каталог сборки (по умолчанию build)")
    parser.add_argument("--fix", action="store_true",
                        help="исправить числа в документах")
    args = parser.parse_args()

    root = Path(__file__).resolve().parent.parent
    build_dir = Path(args.build_dir)
    if not build_dir.is_absolute():
        build_dir = (root / build_dir).resolve()
    try:
        total = total_tests(root, build_dir)
    except RuntimeError as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 2

    total_problems = 0
    fixed_files = 0
    for rel in FILES:
        path = root / rel
        if not path.exists():
            print(f"FAIL: нет файла {rel}", file=sys.stderr)
            return 2
        with open(path, encoding="utf-8", newline="") as fh:
            lines = fh.readlines()
        changed = False
        for idx, line in enumerate(lines, 1):
            new_line, problems = check_line(line, total)
            for problem in problems:
                print(f"{rel}:{idx}: {problem}")
                total_problems += 1
            if new_line != line:
                lines[idx - 1] = new_line
                changed = True
        if changed and args.fix:
            with open(path, "w", encoding="utf-8", newline="") as fh:
                fh.writelines(lines)
            fixed_files += 1

    if args.fix and fixed_files:
        print(f"обновлено файлов: {fixed_files}, тест-число: {total}")
        return 0
    if total_problems:
        print(f"FAIL: расхождений {total_problems}; число тестов — {total}")
        return 1
    print(f"числа тестов в документах актуальны: {total}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
