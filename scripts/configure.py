#!/usr/bin/env python3
"""Первичная конфигурация CMake с тулчейном и SDL3 из toolchain/."""

from __future__ import annotations

import argparse
from pathlib import Path
import subprocess
import sys

from toolchain import find_sdl3_config, find_tool, repository_root


def configure_build(root: Path, build_dir: Path,
                    generator: str = "MinGW Makefiles") -> int:
    cmake = find_tool(root, "cmake", prefer_toolchain=True)
    if not cmake:
        print("FAIL: cmake не найден (PATH или toolchain/w64devkit/bin)",
              file=sys.stderr)
        return 2

    cmd = [cmake, "-S", str(root), "-B", str(build_dir), "-G", generator]
    if generator.lower() == "mingw makefiles":
        make = find_tool(root, "make", prefer_toolchain=True)
        if make:
            cmd.append(f"-DCMAKE_MAKE_PROGRAM={make}")
    for name, cache_var in (("g++", "CMAKE_CXX_COMPILER"),):
        tool = find_tool(root, name, prefer_toolchain=True)
        if tool:
            cmd.append(f"-D{cache_var}={tool}")
    cmd.append("-DCMAKE_BUILD_TYPE=Release")
    sdl3 = find_sdl3_config(root)
    if sdl3:
        cmd.append(f"-DSDL3_DIR={sdl3}")
    print("==", " ".join(cmd), flush=True)
    return subprocess.run(cmd, check=False).returncode


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("build_dir", nargs="?", default="build")
    parser.add_argument("-G", "--generator", default="MinGW Makefiles")
    args = parser.parse_args()

    root = repository_root()
    build_dir = Path(args.build_dir)
    if not build_dir.is_absolute():
        build_dir = (root / build_dir).resolve()
    return configure_build(root, build_dir, generator=args.generator)


if __name__ == "__main__":
    sys.exit(main())
