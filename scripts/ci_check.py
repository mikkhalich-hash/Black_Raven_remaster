#!/usr/bin/env python3
"""ci-check: UTF-8 исходников, чистая пересборка, T8 реально выполнился.

Кроссплатформенная замена scripts/ci-check.sh для Windows без bash.
Требования: Python 3.8+, git, cmake, ctest.

Использование:
    python scripts/ci_check.py [build-dir]   # по умолчанию build

Примечание: в голом cmd.exe с кодовой страницей cp866 русский текст
всё равно будет нечитаем — терминал не понимает UTF-8. Запускайте из
Windows Terminal / VS Code / PowerShell 7 или предварительно `chcp 65001`.
"""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

# Windows-консоль (cp866 / cp1251) не понимает UTF-8: русские сообщения
# превращаются в кракозябры. reconfigure доступен в Python 3.7+.
# errors="replace" — чтобы на экзотических кодовых страницах скрипт
# не падал с UnicodeEncodeError, а печатал «?».
if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

SOURCE_EXTS = (".cpp", ".h", ".hpp", ".cxx", ".cc")
T8_MARKER = "roles.forest"
# Маркеры ключевых проверок: если тест не выполнился (устаревшая сборка,
# удалённая регистрация), ctest -V не содержит его вывода.
KEY_MARKERS = (
    "паритет primitives пройден",
    "golden-проверки пройдены",
    "паритет loadContent пройден",
)


def script_root() -> Path:
    return Path(__file__).resolve().parent.parent


def check_utf8(root: Path) -> bool:
    print("== UTF-8 в исходниках ==")
    proc = subprocess.run(
        ["git", "ls-files", *[f"*{ext}" for ext in SOURCE_EXTS]],
        capture_output=True, check=True,
    )
    files = proc.stdout.decode("utf-8", errors="replace").splitlines()
    bad = 0
    for rel in files:
        try:
            (root / rel).read_bytes().decode("utf-8")
        except UnicodeDecodeError as e:
            print(f"  НЕ UTF-8: {rel} ({e})")
            bad += 1
    if bad:
        print(f"FAIL: {bad} файл(ов) не в UTF-8")
        return False
    print(f"  ок ({len(files)} файлов)")
    return True


def check_build(build_dir: Path) -> bool:
    print("== чистая пересборка ==")
    subprocess.run(
        ["cmake", "--build", str(build_dir), "--clean-first"],
        check=True,
    )
    return True


def check_t8(build_dir: Path) -> bool:
    print(f"== T8 ({T8_MARKER}) в ctest -V ==")
    # ctest -V может упасть на другом тесте — нам важен только факт
    # присутствия маркера в выводе. check=False.
    proc = subprocess.run(
        ["ctest", "--test-dir", str(build_dir), "-V"],
        capture_output=True, check=False,
    )
    output = (proc.stdout + proc.stderr).decode("utf-8", errors="replace")
    if T8_MARKER not in output:
        print(f"FAIL: тест с маркером «{T8_MARKER}» не выполнился "
              f"(сборка устарела?)")
        tail = output.splitlines()[-40:]
        if tail:
            print("--- последние 40 строк ctest -V ---")
            for line in tail:
                print(f"  {line}")
        return False
    for marker in KEY_MARKERS:
        if marker not in output:
            print(f"FAIL: вывод «{marker}» не найден в ctest -V")
            return False
    print("  ок")
    return True


def check_ctest(build_dir: Path) -> bool:
    print("== ctest ==")
    # Финальный прогон: не capture — пусть ctest пишет в консоль.
    proc = subprocess.run(
        ["ctest", "--test-dir", str(build_dir), "--output-on-failure"],
        check=False,
    )
    return proc.returncode == 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("build_dir", nargs="?", default="build",
                        help="каталог сборки (по умолчанию build)")
    args = parser.parse_args()

    root = script_root()
    build_dir = (root / args.build_dir).resolve()

    if not (root / ".git").exists():
        print(f"FAIL: {root} не похож на корень git-репозитория",
              file=sys.stderr)
        return 2

    checks = [
        ("UTF-8", lambda: check_utf8(root)),
        ("сборка", lambda: check_build(build_dir)),
        ("T8", lambda: check_t8(build_dir)),
        ("ctest", lambda: check_ctest(build_dir)),
    ]
    for name, fn in checks:
        try:
            if not fn():
                print(f"FAIL: {name}", file=sys.stderr)
                return 1
        except subprocess.CalledProcessError as e:
            print(f"FAIL: {name}: {e}", file=sys.stderr)
            return 1
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
