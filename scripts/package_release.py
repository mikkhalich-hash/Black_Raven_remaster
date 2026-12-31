#!/usr/bin/env python3
"""Собирает каталог поставки BlackRaven из build/, assets/, docs/ и лицензий.

Исторический dist/BlackRaven — замороженный архив; скрипт намеренно
отказывается писать в dist/. Актуальная поставка по умолчанию собирается
в каталог с датой и временем упаковки: release/BlackRaven-release-YYYY-MM-DD-HHMM.
"""

from __future__ import annotations

import argparse
import hashlib
import shutil
import sys
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
REQUIRED = (
    "blackraven.exe",
    "braeditor.exe",
    "braresedit.exe",
    "SDL3.dll",
)
INCLUDED = (
    ("settings.example.json", "settings.example.json"),
    ("docs/HOWTO_PLAY.md", "docs/HOWTO_PLAY.md"),
    ("LICENSE", "LICENSE"),
    ("NOTICE.md", "NOTICE.md"),
    ("third_party/licenses/SDL3.txt", "licenses/SDL3.txt"),
    ("third_party/imgui/LICENSE.txt", "licenses/DearImGui.txt"),
)


def build_stamp() -> str:
    """Локальные дата и время сборки (YYYY-MM-DD-HHMM)."""
    return datetime.now().strftime("%Y-%m-%d-%H%M")


def default_release_dir() -> str:
    """Каталог поставки по умолчанию с датой и временем сборки."""
    return f"release/BlackRaven-release-{build_stamp()}"


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def build_release(out: Path) -> int:
    root = ROOT
    if out == root or root not in out.parents:
        print(f"FAIL: каталог поставки должен быть внутри {root}", file=sys.stderr)
        return 2
    frozen_dist = (root / "dist").resolve()
    if out == frozen_dist or frozen_dist in out.parents:
        print("FAIL: dist/ — замороженный архив; укажите новый каталог поставки",
              file=sys.stderr)
        return 2

    build = root / "build"
    missing = [str(build / name) for name in REQUIRED
               if not (build / name).is_file()]
    missing += [str(root / src_rel) for src_rel, _ in INCLUDED
                if not (root / src_rel).is_file()]
    if not (root / "assets" / "manifest.json").is_file():
        missing.append(str(root / "assets" / "manifest.json"))
    if missing:
        print("FAIL: не найдены обязательные файлы сборки:", file=sys.stderr)
        for m in missing:
            print("  " + m, file=sys.stderr)
        return 2

    out.parent.mkdir(parents=True, exist_ok=True)
    staging = out.parent / (out.name + ".staging")
    if staging.exists():
        shutil.rmtree(staging)
    staging.mkdir(parents=True)

    try:
        for name in REQUIRED:
            shutil.copy2(build / name, staging / name)
        for src_rel, dst_rel in INCLUDED:
            dst = staging / dst_rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(root / src_rel, dst)
        shutil.copytree(root / "assets", staging / "assets")

        files = sorted(p for p in staging.rglob("*") if p.is_file())
        total = sum(p.stat().st_size for p in files)
        sums = staging / "SHA256SUMS.txt"
        lines = []
        for p in files:
            rel = p.relative_to(staging).as_posix()
            lines.append(f"{sha256(p)}  {rel}")
        sums.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
        sums_size = sums.stat().st_size

        if out.exists():
            shutil.rmtree(out)
        staging.rename(out)
        print(f"поставка: {out}")
        print(f"файлов: {len(files) + 1}, байт: {total + sums_size}")
        for name in REQUIRED:
            p = out / name
            print(f"  {name}: {p.stat().st_size} Б  sha256={sha256(p)}")
        return 0
    except Exception as exc:  # noqa: BLE001 - CLI должен вернуть понятную ошибку
        print(f"FAIL: не удалось собрать поставку: {exc}", file=sys.stderr)
        if staging.exists():
            shutil.rmtree(staging, ignore_errors=True)
        return 1


def main() -> int:
    default_out = default_release_dir()
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("out", nargs="?", default=default_out,
                        help=f"каталог поставки (по умолчанию {default_out})")
    parser.add_argument("--force", action="store_true",
                        help="заменить существующий каталог поставки")
    args = parser.parse_args()
    out = Path(args.out)
    if not out.is_absolute():
        out = (ROOT / out).resolve()
    if out.exists() and not args.force:
        print(f"FAIL: {out} уже существует; укажите другой каталог или --force",
              file=sys.stderr)
        return 2
    return build_release(out)


if __name__ == "__main__":
    sys.exit(main())
