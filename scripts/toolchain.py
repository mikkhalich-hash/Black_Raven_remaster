#!/usr/bin/env python3
"""Поиск инструментов сборки в PATH или в локальном toolchain/w64devkit."""

from __future__ import annotations

from pathlib import Path
import shutil


def repository_root() -> Path:
    return Path(__file__).resolve().parent.parent


def find_tool(root: Path, name: str, *, prefer_toolchain: bool = False) -> str | None:
    """Возвращает путь к инструменту: сначала в PATH, затем в toolchain."""
    if prefer_toolchain:
        for suffix in (".exe", ""):
            candidate = root / "toolchain" / "w64devkit" / "bin" / (name + suffix)
            if candidate.exists():
                return str(candidate)
    exe = shutil.which(name)
    if exe:
        return exe
    for suffix in (".exe", ""):
        candidate = root / "toolchain" / "w64devkit" / "bin" / (name + suffix)
        if candidate.exists():
            return str(candidate)
    return None


def find_sdl3_config(root: Path) -> Path | None:
    """Ищет каталог CMake-конфигурации SDL3 в toolchain/SDL3-*."""
    configs = sorted(
        root.glob("toolchain/SDL3-*/*/lib/cmake/SDL3"),
        key=lambda p: p.as_posix().lower(),
        reverse=True,
    )
    for config in configs:
        if config.is_dir():
            return config
    return None
