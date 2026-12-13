#!/usr/bin/env python3
"""ci-check: UTF-8 исходников, чистая пересборка, T8 реально выполнился."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import subprocess
import sys

if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

SOURCE_EXTS = (".cpp", ".h", ".hpp", ".cxx", ".cc")
T8_MARKER = "roles.forest"
KEY_MARKERS = (
    "паритет primitives пройден",
    "golden-проверки пройдены",
    "паритет loadContent пройден",
    "сейвы работают",
    # Регрессия осцилляции рабочих у склада (level_human_02.json).
    # Если тест выпал из списка (забыли add_test, устаревшая сборка) —
    # ci_check.py должен падать, а не молча говорить «ок».
    "narrow-harvest",
    # Критичные регрессии ИИ: техпрофиль из k*-блока, сохранение отхода магов,
    # сброс «грузового» типа стартовых рабочих, таблица заклинаний, кулдаун
    # повтора приказа, мелкие правки и балансировка агрессивности.
    "ai_limits",
    "ai_mage_retreat",
    "ai_start_workers",
    "ai_mage_spell",
    "ai_target_retry",
    "ai_small_fixes",
    "ai_aggression",
    # Рестарт миссии должен перезагружать content с диска.
    "restart_map_reset",
    # Автопоиск рудника ограничен радиусом 20 и разведанностью.
    "mine_depleted_radius",
    # Четыре регрессии по миссии 2.
    "drop_blocked_loop",
    "building_overlap_tiles",
    "ai_guard_mine_watch",
    "combat_chokepoint_queue",
    # Волны ИИ только при наличии здания с непустым produces.
    "ai_waves_require_producer",
    # Атака здания вплотную: выравнивание без ухода вдоль стены.
    "attack_building_align",
    # UI/брифинг/путевая точка/ремонт.
    "ui_building_repair_fixes",
    # Клик по руднику: стабильный вход, без дёрганья.
    "mine_click_jitter",
    # Реакция охраны ИИ на проходящего рабочего.
    "guard_reaction",
    # Три режима поведения магов (A/B/C).
    "mage_behavior",
    # Прогон всех миссий кампании (--campaign-smoke): битый уровень или
    # нарушение инвариантов на любой карте должен валить CI, а не только
    # всплывать при ручном запуске.
    "кампания-смоук",
    # PNG-ассеты: шрифт и тайлы читаются только из PNG, старые .fnt/.dat
    # не должны вернуться в assets/ (отдельный ctest png_assets).
    "PNG-ассеты в порядке",
)


def script_root() -> Path:
    return Path(__file__).resolve().parent.parent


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


def check_build(build_dir: Path, clean: bool, jobs: int) -> bool:
    mode = "чистая пересборка" if clean else "инкрементальная сборка"
    print(f"== {mode} (-j {jobs}) ==")
    cmd = ["cmake", "--build", str(build_dir), "-j", str(jobs)]
    if clean:
        cmd.append("--clean-first")
    subprocess.run(cmd, check=True)
    return True


def check_tests_and_t8(build_dir: Path, jobs: int) -> bool:
    # Сохраняем формат заголовка для совместимости с Select-String -Pattern 'T8'
    print(f"== T8 ({T8_MARKER}) и ctest -V (-j {jobs}) ==")
    proc = subprocess.run(
        ["ctest", "--test-dir", str(build_dir), "-V", "-j", str(jobs)],
        capture_output=True,
        check=False,
    )
    output = (proc.stdout + proc.stderr).decode("utf-8", errors="replace")

    if T8_MARKER not in output:
        print(f"FAIL: тест с маркером «{T8_MARKER}» не выполнился (сборка устарела?)")
        _print_tail(output)
        return False

    for marker in KEY_MARKERS:
        if marker not in output:
            print(f"FAIL: вывод «{marker}» не найден в ctest -V")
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

    checks = [
        ("UTF-8", lambda: check_utf8(root)),
        ("сборка", lambda: check_build(build_dir, clean=not args.no_clean, jobs=args.jobs)),
        ("T8 и ctest", lambda: check_tests_and_t8(build_dir, jobs=args.jobs)),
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
