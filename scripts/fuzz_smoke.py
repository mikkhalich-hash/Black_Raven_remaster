#!/usr/bin/env python3
"""Детерминированный fuzz-smoke загрузчиков: сохранение, JSON-уровень, .brmap.

Для каждого мутированного файла запускается blackraven.exe в отдельном
процессе с dummy SDL. Штатная ошибка загрузки (код 1) допустима; падение
(иной код, access violation) или таймаут — дефект. Скрипт не заменяет
санитайзеры и не претендует на полноту фаззинга.
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import random
import shutil
import subprocess
import sys

from toolchain import repository_root


def mutate(data: bytes, rng: random.Random) -> bytes:
    b = bytearray(data)
    if not b:
        return b"x"
    kind = rng.randrange(6)
    if kind == 0:
        return bytes(b[:rng.randrange(1, len(b) + 1)])
    if kind == 1:
        for _ in range(rng.randrange(1, 8)):
            b[rng.randrange(len(b))] = rng.randrange(256)
        return bytes(b)
    if kind == 2:
        start = rng.randrange(len(b))
        length = rng.randrange(1, min(64, len(b) - start) + 1)
        del b[start:start + length]
        return bytes(b)
    if kind == 3:
        at = rng.randrange(len(b) + 1)
        b[at:at] = rng.randbytes(rng.randrange(1, 32))
        return bytes(b)
    if kind == 4:
        return rng.randbytes(rng.randrange(1, 256))
    # Испортить один диапазон, сохранив общий JSON/бинарный каркас.
    at = rng.randrange(len(b))
    b[at:at + 8] = b"\xff\x00\xfe\x01\x80\x7f\x00\xff"
    return bytes(b)


def main() -> int:
    root = repository_root()
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--exe", default="build/blackraven.exe")
    parser.add_argument("--cases", type=int, default=30)
    parser.add_argument("--seed", type=int, default=20261220)
    parser.add_argument("--out", default="build/fuzz_smoke_report.md")
    parser.add_argument("--timeout", type=float, default=10.0)
    args = parser.parse_args()

    exe = Path(args.exe)
    if not exe.is_absolute():
        exe = (root / exe).resolve()
    if not exe.is_file():
        print(f"FAIL: нет {exe}", file=sys.stderr)
        return 2
    work = root / "tmp" / "fuzz_smoke"
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    env = dict(os.environ)
    env["SDL_VIDEODRIVER"] = "dummy"
    env["SDL_AUDIODRIVER"] = "dummy"
    shot = work / "shot.bmp"

    base_save = work / "base_save.json"
    rc = subprocess.run(
        [str(exe), "--level", "assets/levels/level_human_01.json",
         "--headless", "5", "--save", str(base_save)],
        cwd=str(root), env=env, stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL, timeout=30).returncode
    if rc != 0 or not base_save.is_file():
        print(f"FAIL: не удалось подготовить базовый сейв (exit {rc})",
              file=sys.stderr)
        return 2

    seeds = {
        "save": (base_save.read_bytes(),
                 ["--load", "{file}", "--shot", str(shot)]),
        "level": ((root / "assets/levels/level_human_01.json").read_bytes(),
                  ["--level", "{file}", "--shot", str(shot)]),
        "map": ((root / "assets/data/maps/w101_s4.brmap").read_bytes(),
                ["--map", "{file}", "--shot", str(shot)]),
    }
    rng = random.Random(args.seed)
    kinds = ["save", "level", "map"]
    crashes = []
    timeouts = []
    ok_errors = 0
    ok_loaded = 0
    for i in range(args.cases):
        kind = kinds[i % len(kinds)]
        raw, template = seeds[kind]
        data = mutate(raw, rng)
        path = work / f"case_{i:04d}_{kind}.bin"
        path.write_bytes(data)
        cmd = [str(exe)] + [p.format(file=str(path)) for p in template]
        try:
            rc = subprocess.run(cmd, cwd=str(root), env=env,
                                stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL,
                                timeout=args.timeout).returncode
        except subprocess.TimeoutExpired:
            timeouts.append((i, kind, len(data)))
            continue
        if rc == 0:
            ok_loaded += 1
        elif rc == 1:
            ok_errors += 1
        else:
            crashes.append((i, kind, len(data), rc))
            print(f"CRASH case={i} kind={kind} size={len(data)} rc={rc}",
                  flush=True)

    lines = [
        "# Fuzz-smoke загрузчиков", "",
        f"- seed: {args.seed}; случаев: {args.cases}; таймаут: {args.timeout} с",
        f"- штатно отвергнуто (exit 1): {ok_errors}",
        f"- загружено без падения (exit 0): {ok_loaded}",
        f"- падений: {len(crashes)}; таймаутов: {len(timeouts)}", "",
        "Мутации: обрезка, случайные байты, удаление/вставка фрагмента, "
        "мусорный файл, порча диапазона. Падение = код выхода не 0/1.",
    ]
    if crashes:
        lines += ["", "## Падения"] + [
            f"- case {i}, {k}, {n} Б: exit {rc}" for i, k, n, rc in crashes]
    if timeouts:
        lines += ["", "## Таймауты"] + [
            f"- case {i}, {k}, {n} Б" for i, k, n in timeouts]
    out = Path(args.out)
    if not out.is_absolute():
        out = (root / out).resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print("\n".join(lines))
    print(f"отчёт: {out}")
    return 0 if not crashes and not timeouts else 1


if __name__ == "__main__":
    sys.exit(main())
