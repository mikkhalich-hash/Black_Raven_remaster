#!/usr/bin/env python3
"""Проверка доступности ASan/UBSan и прогон ctest в отдельной сборке.

В текущем Windows-тулчейне w64devkit библиотек libasan/libubsan нет:
скрипт честно печатает SKIP (код 0), а с --require завершается ошибкой.
На GCC/Clang, где рантаймы установлены, собирает build_sanitize с
-DBR_SANITIZE=ON и запускает ctest.
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import subprocess
import sys

from toolchain import find_sdl3_config, find_tool, repository_root


def run(cmd: list[str], env: dict | None = None) -> int:
    print("+", " ".join(str(c) for c in cmd), flush=True)
    return subprocess.run(cmd, env=env, check=False).returncode


def main() -> int:
    root = repository_root()
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--build-dir", default="build_sanitize")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    parser.add_argument("--test-jobs", type=int, default=1)
    parser.add_argument("--require", action="store_true",
                        help="считать недоступность санитайзеров ошибкой")
    args = parser.parse_args()

    gpp = find_tool(root, "g++", prefer_toolchain=True)
    if not gpp:
        print("SKIP: g++ не найден")
        return 2 if args.require else 0
    probe_dir = root / "tmp" / "sanitize_probe"
    probe_dir.mkdir(parents=True, exist_ok=True)
    src = probe_dir / "probe.cpp"
    src.write_text(
        "#include <cstdio>\nint main(){int a=1; std::printf(\"%d\\n\", a); return 0;}\n",
        encoding="utf-8")
    exe = probe_dir / "probe.exe"
    flags = ["-std=c++20", "-fsanitize=address,undefined", "-g", "-O1"]
    rc = subprocess.run([gpp, *flags, str(src), "-o", str(exe)],
                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                        check=False)
    if rc.returncode != 0:
        out = rc.stdout.decode("utf-8", "replace").strip().splitlines()
        tail = out[-1] if out else ""
        msg = ("SKIP: тулчейн не поддерживает ASan/UBSan "
               f"({tail}); отдельная сборка не запускалась")
        print(msg)
        skip_note = root / "tmp" / "sanitize_skipped.txt"
        skip_note.parent.mkdir(parents=True, exist_ok=True)
        skip_note.write_text(msg + "\n", encoding="utf-8")
        return 2 if args.require else 0
    if subprocess.run([str(exe)], stdout=subprocess.DEVNULL,
                      stderr=subprocess.DEVNULL, check=False).returncode != 0:
        msg = "SKIP: ASan/UBSan-проба не запустилась (нет рантайм-DLL)"
        print(msg)
        return 2 if args.require else 0

    cmake = find_tool(root, "cmake", prefer_toolchain=True)
    make = find_tool(root, "make", prefer_toolchain=True)
    ctest = find_tool(root, "ctest", prefer_toolchain=True)
    sdl = find_sdl3_config(root)
    if not cmake or not make or not ctest or not sdl:
        print("FAIL: не найдены cmake/make/ctest/SDL3", file=sys.stderr)
        return 2
    build_dir = (root / args.build_dir).resolve()
    if not (build_dir / "CMakeCache.txt").exists():
        run([cmake, "-S", str(root), "-B", str(build_dir),
             "-G", "MinGW Makefiles", f"-DCMAKE_MAKE_PROGRAM={make}",
             f"-DCMAKE_CXX_COMPILER={gpp}", "-DCMAKE_BUILD_TYPE=Release",
             f"-DSDL3_DIR={sdl}", "-DBR_SANITIZE=ON",
             "-DBR_USE_CCACHE=OFF"])
    if run([cmake, "--build", str(build_dir), "-j", str(args.jobs)]) != 0:
        return 1
    env = dict(os.environ)
    env["SDL_VIDEODRIVER"] = "dummy"
    env["SDL_AUDIODRIVER"] = "dummy"
    return run([ctest, "--test-dir", str(build_dir), "--output-on-failure",
                "-j", str(args.test_jobs)], env=env)


if __name__ == "__main__":
    sys.exit(main())
