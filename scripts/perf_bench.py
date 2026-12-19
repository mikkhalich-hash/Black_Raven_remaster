#!/usr/bin/env python3
"""Повторяемые замеры времени ключевых сценариев blackraven.exe.

Замеряется wall-clock одного процесса (включая запуск и загрузку данных).
Это ориентир для регрессий, а не микробенчмарк симуляции. Результаты
зависят от машины; рядом с числами печатается среда и дата запуска.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import os
from pathlib import Path
import platform
import statistics
import subprocess
import sys
import time

from toolchain import repository_root


def main() -> int:
    root = repository_root()
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--exe", default="build/blackraven.exe")
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--out", default="build/perf_report.md")
    parser.add_argument("--json", default="build/perf_report.json")
    parser.add_argument("--timeout", type=float, default=120.0)
    args = parser.parse_args()

    exe = Path(args.exe)
    if not exe.is_absolute():
        exe = (root / exe).resolve()
    if not exe.is_file():
        print(f"FAIL: нет {exe}", file=sys.stderr)
        return 2
    env = dict(os.environ)
    env["SDL_VIDEODRIVER"] = "dummy"
    env["SDL_AUDIODRIVER"] = "dummy"
    cases = [
        ("validate_data", ["--validate-data"]),
        ("headless_200", ["--level", "assets/levels/level_human_01.json",
                          "--headless", "200"]),
        ("headless_1000", ["--level", "assets/levels/level_human_01.json",
                           "--headless", "1000"]),
        ("save_test", ["--save-test"]),
        ("campaign_smoke", ["--campaign-smoke"]),
        ("core_test_shard0", ["--core-test", "--core-test-shard", "0"]),
    ]
    results = []
    for name, extra in cases:
        seconds = []
        failed = False
        for _ in range(args.repeats):
            t0 = time.perf_counter()
            try:
                rc = subprocess.run(
                    [str(exe)] + extra, cwd=str(root), env=env,
                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                    timeout=args.timeout).returncode
            except subprocess.TimeoutExpired:
                rc = -999
            seconds.append(time.perf_counter() - t0)
            if rc != 0:
                failed = True
                print(f"FAIL: {name} exit {rc}", file=sys.stderr)
                break
        row = {"name": name, "args": extra, "repeats": len(seconds),
               "ok": not failed,
               "min_ms": round(min(seconds) * 1000, 1),
               "median_ms": round(statistics.median(seconds) * 1000, 1),
               "max_ms": round(max(seconds) * 1000, 1)}
        results.append(row)
        print(f"{name:22s} median={row['median_ms']:8.1f} ms  "
              f"min={row['min_ms']:.1f} max={row['max_ms']:.1f}", flush=True)
        if failed:
            break

    now = dt.datetime.now().astimezone()
    header = [
        "# Замеры производительности blackraven.exe", "",
        f"- дата: {now.isoformat(timespec='seconds')}",
        f"- ОС: {platform.platform()}",
        f"- CPU: {platform.processor() or 'n/a'}; логических ядер: {os.cpu_count()}",
        f"- Python: {platform.python_version()}; повторов: {args.repeats}",
        f"- exe: {exe}",
        "- wall-clock процесса (запуск + загрузка + работа); dummy SDL; "
        "числа зависят от машины и не являются нормативом", "",
        "| Сценарий | Повторов | median, мс | min, мс | max, мс |",
        "|---|---:|---:|---:|---:|",
    ]
    for r in results:
        header.append(f"| {r['name']} | {r['repeats']} | {r['median_ms']} | "
                      f"{r['min_ms']} | {r['max_ms']} |")
    header += ["", "Сценарии: `validate_data` — проверка данных; "
               "`headless_200/1000` — симуляция миссии 1 без окна; "
               "`save_test` — набор проверок сохранений; "
               "`campaign_smoke` — загрузка всех 32 миссий; "
               "`core_test_shard0` — базовый ctest `core`."]
    out = Path(args.out)
    if not out.is_absolute():
        out = (root / out).resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("\n".join(header) + "\n", encoding="utf-8", newline="\n")
    pj = Path(args.json)
    if not pj.is_absolute():
        pj = (root / pj).resolve()
    pj.parent.mkdir(parents=True, exist_ok=True)
    pj.write_text(json.dumps({"date": now.isoformat(timespec="seconds"),
                              "os": platform.platform(),
                              "cpu": platform.processor(),
                              "logical_cpus": os.cpu_count(),
                              "repeats": args.repeats,
                              "cases": results}, ensure_ascii=False,
                             indent=2) + "\n",
                 encoding="utf-8", newline="\n")
    print(f"отчёт: {out}\njson: {pj}")
    return 0 if all(r["ok"] for r in results) else 1


if __name__ == "__main__":
    sys.exit(main())
