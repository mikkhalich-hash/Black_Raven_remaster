#!/usr/bin/env python3
"""Быстрая проверка: инкрементальная сборка + ctest без медленных тестов.

По умолчанию запускает все тесты, кроме помеченных `slow` (сейчас это `core`
и `campaign_smoke`). Полный прогон — `python scripts/ci_check.py`.

Запуск:
    python scripts/quick_check.py [build] [-j N] [--no-build] [--all]
    python scripts/quick_check.py --label ai
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys


def find_tool(root: Path, name: str) -> str | None:
    exe = shutil.which(name)
    if exe:
        return exe
    for suffix in (".exe", ""):
        candidate = root / "toolchain" / "w64devkit" / "bin" / (name + suffix)
        if candidate.exists():
            return str(candidate)
    return None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("build_dir", nargs="?", default="build")
    parser.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 4)
    parser.add_argument("--no-build", action="store_true",
                        help="не собирать перед тестами")
    parser.add_argument("--all", action="store_true",
                        help="запустить и медленные тесты")
    parser.add_argument("--label", action="append", default=[],
                        help="запустить только тесты с меткой ctest (-L)")
    args = parser.parse_args()

    root = Path(__file__).resolve().parent.parent
    build_dir = Path(args.build_dir)
    if not build_dir.is_absolute():
        build_dir = (root / build_dir).resolve()

    if not args.no_build:
        cmake = find_tool(root, "cmake")
        if not cmake:
            print("FAIL: cmake не найден (PATH или toolchain/w64devkit/bin)",
                  file=sys.stderr)
            return 2
        print(f"== сборка (-j {args.jobs}) ==")
        subprocess.run([cmake, "--build", str(build_dir), "-j", str(args.jobs)],
                       check=True)

    ctest = find_tool(root, "ctest")
    if not ctest:
        print("FAIL: ctest не найден (PATH или toolchain/w64devkit/bin)",
              file=sys.stderr)
        return 2

    cmd = [ctest, "--test-dir", str(build_dir), "--output-on-failure",
           "-j", str(args.jobs)]
    for label in args.label:
        cmd += ["-L", label]
    if not args.all and not args.label:
        cmd += ["-LE", "slow"]
        print("== ctest без slow ==")
    else:
        print("== ctest ==")
    proc = subprocess.run(cmd, check=False)
    return proc.returncode


if __name__ == "__main__":
    sys.exit(main())
