#!/usr/bin/env python3
"""Сборка с gcov (--coverage), прогон ctest и сводка покрытия строк.

Скрипт использует отдельный каталог сборки (по умолчанию build_coverage),
поэтому не трогает рабочий build/. В отчёт попадает только код в src/;
тестовые файлы (*_tests.cpp, cli_tests*, all_tests*) исключены.
"""

from __future__ import annotations

import argparse
import gzip
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

from toolchain import find_sdl3_config, find_tool, repository_root


def run(cmd: list[str], *, cwd: Path | None = None, env: dict | None = None,
        check: bool = True) -> int:
    print("+", " ".join(str(c) for c in cmd), flush=True)
    rc = subprocess.run(cmd, cwd=str(cwd) if cwd else None, env=env,
                        check=False).returncode
    if check and rc != 0:
        raise SystemExit(f"FAIL: команда вернула {rc}: {cmd[0]}")
    return rc


def configure(root: Path, build_dir: Path) -> None:
    cmake = find_tool(root, "cmake", prefer_toolchain=True)
    make = find_tool(root, "make", prefer_toolchain=True)
    sdl = find_sdl3_config(root)
    gpp = find_tool(root, "g++", prefer_toolchain=True)
    if not cmake or not make or not gpp or not sdl:
        raise SystemExit("FAIL: не найдены cmake/make/g++/SDL3 в toolchain")
    cmd = [cmake, "-S", str(root), "-B", str(build_dir),
           "-G", "MinGW Makefiles", f"-DCMAKE_MAKE_PROGRAM={make}",
           f"-DCMAKE_CXX_COMPILER={gpp}", "-DCMAKE_BUILD_TYPE=Release",
           f"-DSDL3_DIR={sdl}", "-DBR_COVERAGE=ON", "-DBR_USE_CCACHE=OFF"]
    run(cmd)


def collect(gcov: str, gcov_root: Path, root: Path) -> dict:
    files: dict[Path, dict[int, bool]] = {}
    for i, gcno in enumerate(sorted(gcov_root.parent.rglob("*.gcno"))):
        out = gcov_root / "json" / str(i)
        out.mkdir(parents=True, exist_ok=True)
        subprocess.run([gcov, "-j", "-o", str(gcno.parent), gcno.name],
                       cwd=str(out), stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, check=False)
        for gz in out.glob("*.gcov.json.gz"):
            try:
                data = json.load(gzip.open(gz, "rt", encoding="utf-8"))
            except Exception as exc:  # noqa: BLE001
                print(f"  предупреждение: не разобран {gz}: {exc}",
                      file=sys.stderr)
                continue
            for entry in data.get("files", []):
                src = Path(entry.get("file", "")).resolve()
                if not src.is_file():
                    continue
                try:
                    rel = src.relative_to(root / "src").as_posix()
                except ValueError:
                    continue
                name = src.name
                if (name.endswith("_tests.cpp") or name.startswith("cli_tests")
                        or name == "all_tests.cpp" or name == "campaign_smoke.cpp"):
                    continue
                lines = files.setdefault(src, {})
                for ln in entry.get("lines", []):
                    num = int(ln.get("line_number", 0))
                    if num <= 0:
                        continue
                    count = int(ln.get("count", 0) or 0)
                    lines[num] = lines.get(num, False) or count > 0

    by_dir: dict[str, list[int]] = {}
    for src, lines in files.items():
        rel = src.relative_to(root / "src")
        top = rel.parts[0] if len(rel.parts) > 1 else "."
        vals = by_dir.setdefault(top, [0, 0])
        vals[0] += len(lines)
        vals[1] += sum(1 for v in lines.values() if v)
    total = sum(v[0] for v in by_dir.values())
    covered = sum(v[1] for v in by_dir.values())
    return {"files": len(files), "lines": total, "covered": covered,
            "by_dir": {k: {"lines": v[0], "covered": v[1]}
                       for k, v in sorted(by_dir.items())}}


def pct(covered: int, total: int) -> str:
    return f"{100.0 * covered / total:.2f}%" if total else "n/a"


def main() -> int:
    root = repository_root()
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--build-dir", default="build_coverage")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    parser.add_argument("--test-jobs", type=int, default=1,
                        help="параллельность ctest (1 — точные счётчики gcov)")
    parser.add_argument("--out", default=None,
                        help="куда писать Markdown-сводку (по умолчанию "
                             "в каталог сборки)")
    args = parser.parse_args()

    build_dir = (root / args.build_dir).resolve()
    gcov = find_tool(root, "gcov", prefer_toolchain=True)
    cmake = find_tool(root, "cmake", prefer_toolchain=True)
    ctest = find_tool(root, "ctest", prefer_toolchain=True)
    if not gcov or not cmake or not ctest:
        raise SystemExit("FAIL: не найдены gcov/cmake/ctest")

    if not (build_dir / "CMakeCache.txt").exists():
        configure(root, build_dir)
    run([cmake, "--build", str(build_dir), "-j", str(args.jobs)])
    env = dict(os.environ)
    env["SDL_VIDEODRIVER"] = "dummy"
    env["SDL_AUDIODRIVER"] = "dummy"
    run([ctest, "--test-dir", str(build_dir), "--output-on-failure",
         "-j", str(args.test_jobs)], env=env)

    gcov_root = build_dir / "gcov"
    if gcov_root.exists():
        shutil.rmtree(gcov_root)
    gcov_root.mkdir(parents=True)
    stats = collect(gcov, gcov_root, root)
    if not stats["files"]:
        print("FAIL: gcov не нашёл покрытых исходников src/", file=sys.stderr)
        return 2

    lines = ["# Покрытие строк (gcov)", "",
             f"Исходников: {stats['files']}; строк: {stats['lines']}; "
             f"покрыто: {stats['covered']} ({pct(stats['covered'], stats['lines'])})",
             "", "| Каталог src/ | Строк | Покрыто | Доля |",
             "|---|---:|---:|---:|"]
    for name, s in stats["by_dir"].items():
        lines.append(f"| {name} | {s['lines']} | {s['covered']} | "
                     f"{pct(s['covered'], s['lines'])} |")
    lines.append(f"| **Всего** | **{stats['lines']}** | **{stats['covered']}** | "
                 f"**{pct(stats['covered'], stats['lines'])}** |")
    lines += ["", "Метрика — строки с ненулевым счётчиком выполнения; тестовые "
              "исходники (`*_tests.cpp`, `cli_tests*`, `all_tests.cpp`, "
              "`campaign_smoke.cpp`) исключены. ctest запускался с `-j 1`, "
              "чтобы не терять счётчики gcov."]
    out = Path(args.out) if args.out else (build_dir / "coverage_summary.md")
    if not out.is_absolute():
        out = (root / out).resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    (build_dir / "coverage_summary.json").write_text(
        json.dumps(stats, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8", newline="\n")
    print("\n".join(lines))
    print(f"\nсводка: {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
