#!/usr/bin/env python3
"""ci-check: UTF-8, документация, сборка, тесты, числа в документах, T8."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import subprocess
import sys

from configure import configure_build
from toolchain import find_tool

if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

SOURCE_EXTS = (".cpp", ".h", ".hpp", ".cxx", ".cc")
T8_MARKER = "roles.forest"
OUTPUT_MARKERS = (
    "паритет primitives пройден",
    "golden-проверки пройдены",
    "паритет loadContent пройден",
    "сейвы работают",
    "кампания-смоук",
    "PNG-ассеты в порядке",
)


def script_root() -> Path:
    return Path(__file__).resolve().parent.parent


def cmake_test_names(root: Path) -> list[str]:
    """Имена тестов из CMakeLists: единый источник вместо ручных списков."""
    text = (root / "CMakeLists.txt").read_text(encoding="utf-8")
    block = re.search(r"set\(BR_HEADLESS_FLAGS\s+(.*?)\)", text, re.S)
    if not block:
        raise RuntimeError("в CMakeLists.txt не найден BR_HEADLESS_FLAGS")
    names: list[str] = []
    for flag in re.findall(r"--[A-Za-z0-9-]+", block.group(1)):
        name = flag[2:]
        if name.endswith("-test"):
            name = name[:-5]
        names.append(name)
    for match in re.finditer(r"add_test\(\s*NAME\s+([^\s)]+)", text):
        name = match.group(1)
        if "${" not in name:
            names.append(name)
    return names


def _validate_file_utf8(path: Path) -> tuple[Path, UnicodeDecodeError | None]:
    try:
        path.read_bytes().decode("utf-8")
        return path, None
    except UnicodeDecodeError as e:
        return path, e


def check_utf8(root: Path) -> bool:
    print("== UTF-8 в исходниках ==")
    proc = subprocess.run(
        ["git", "-C", str(root), "ls-files", *[f"*{ext}" for ext in SOURCE_EXTS]],
        capture_output=True,
        check=True,
    )
    files = [root / rel for rel in proc.stdout.decode("utf-8", errors="replace").splitlines()]

    bad = 0
    with ThreadPoolExecutor() as pool:
        for path, err in pool.map(_validate_file_utf8, files):
            if err is not None:
                print(f"  НЕ UTF-8: {path.relative_to(root)} ({err})")
                bad += 1

    if bad:
        print(f"FAIL: {bad} файл(ов) не в UTF-8")
        return False
    print(f"  ок ({len(files)} файлов)")
    return True


def check_configure(root: Path, build_dir: Path) -> bool:
    if (build_dir / "CMakeCache.txt").exists():
        return True
    print("== конфигурация (CMakeCache.txt отсутствует) ==")
    return configure_build(root, build_dir) == 0


def check_build(build_dir: Path, clean: bool, jobs: int, cmake: str) -> bool:
    mode = "чистая пересборка" if clean else "инкрементальная сборка"
    print(f"== {mode} (-j {jobs}) ==")
    cmd = [cmake, "--build", str(build_dir), "-j", str(jobs)]
    if clean:
        cmd.append("--clean-first")
    subprocess.run(cmd, check=True)
    return True


def check_docs(root: Path) -> bool:
    print("== документация (tools/doc_audit.py) ==")
    proc = subprocess.run(
        [sys.executable, str(root / "tools" / "doc_audit.py")],
        capture_output=True,
        check=False,
    )
    output = (proc.stdout + proc.stderr).decode("utf-8", errors="replace")
    if output.strip():
        print(output.rstrip())
    if proc.returncode != 0:
        print("FAIL: doc_audit.py")
        return False
    print("  ок")
    return True


def check_test_counts(root: Path, build_dir: Path) -> bool:
    print("== числа тестов в документах ==")
    proc = subprocess.run(
        [sys.executable, str(root / "scripts" / "check_test_counts.py"),
         str(build_dir)],
        capture_output=True,
        check=False,
    )
    output = (proc.stdout + proc.stderr).decode("utf-8", errors="replace")
    if output.strip():
        print(output.rstrip())
    if proc.returncode != 0:
        print("FAIL: check_test_counts.py")
        return False
    return True


def check_tests_and_t8(root: Path, build_dir: Path, jobs: int,
                       ctest: str) -> bool:
    # Сохраняем формат заголовка для совместимости с Select-String -Pattern 'T8'
    print(f"== T8 ({T8_MARKER}) и ctest -V (-j {jobs}) ==")
    proc = subprocess.run(
        [ctest, "--test-dir", str(build_dir), "-V", "-j", str(jobs)],
        capture_output=True,
        check=False,
    )
    output = (proc.stdout + proc.stderr).decode("utf-8", errors="replace")

    if T8_MARKER not in output:
        print(f"FAIL: тест с маркером «{T8_MARKER}» не выполнился (сборка устарела?)")
        _print_tail(output)
        return False

    for marker in OUTPUT_MARKERS:
        if marker not in output:
            print(f"FAIL: вывод «{marker}» не найден в ctest -V")
            _print_tail(output)
            return False

    expected = cmake_test_names(root)
    started = re.findall(r"(?m)^\s*Start\s+\d+:\s+(\S+)\s*$", output)
    missing = sorted(set(expected) - set(started))
    extra = sorted(set(started) - set(expected))
    if len(expected) != len(set(expected)):
        print("FAIL: в CMakeLists.txt дублируются имена тестов")
        return False
    if missing:
        print("FAIL: тесты не стартовали: " + ", ".join(missing))
        _print_tail(output)
        return False
    if extra:
        print("FAIL: лишние тесты в сборке: " + ", ".join(extra))
        _print_tail(output)
        return False

    # Печатаем итоговую строку ctest (содержит 'tests passed' или 'tests failed')
    for line in output.splitlines():
        if "tests passed" in line or "tests failed" in line:
            print(f"  {line.strip()}")

    if proc.returncode != 0:
        print(f"FAIL: ctest завершился с кодом {proc.returncode}")
        _print_tail(output, lines=60)
        return False

    print("  ок")
    return True


def _print_tail(output: str, lines: int = 40) -> None:
    tail = output.splitlines()[-lines:]
    if tail:
        print(f"--- последние {len(tail)} строк ctest -V ---")
        for line in tail:
            print(f"  {line}")


def main() -> int:
    cpu_count = os.cpu_count() or 4
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("build_dir", nargs="?", default="build",
                        help="каталог сборки (по умолчанию build)")
    parser.add_argument("--no-clean", action="store_true",
                        help="не очищать сборку перед компиляцией")
    parser.add_argument("-j", "--jobs", type=int, default=cpu_count,
                        help=f"количество потоков (по умолчанию {cpu_count})")
    args = parser.parse_args()

    root = script_root()
    build_dir = (root / args.build_dir).resolve()

    if not (root / ".git").exists():
        print(f"FAIL: {root} не похож на корень git-репозитория", file=sys.stderr)
        return 2

    cmake = find_tool(root, "cmake")
    ctest = find_tool(root, "ctest")
    if not cmake or not ctest:
        print("FAIL: cmake/ctest не найдены (PATH или toolchain/w64devkit/bin)",
              file=sys.stderr)
        return 2

    checks = [
        ("UTF-8", lambda: check_utf8(root)),
        ("документация", lambda: check_docs(root)),
        ("конфигурация", lambda: check_configure(root, build_dir)),
        ("сборка", lambda: check_build(build_dir, clean=not args.no_clean,
                                        jobs=args.jobs, cmake=cmake)),
        ("числа тестов", lambda: check_test_counts(root, build_dir)),
        ("T8 и ctest", lambda: check_tests_and_t8(root, build_dir,
                                                   jobs=args.jobs, ctest=ctest)),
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
