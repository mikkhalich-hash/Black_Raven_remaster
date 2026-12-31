#!/usr/bin/env python3
"""Упаковывает готовую поставку BlackRaven из release/ в ZIP для раздачи.

Исходников и пользовательских файлов в архиве нет: состав поставки задаёт
scripts/package_release.py (blackraven.exe, braeditor.exe, braresedit.exe,
SDL3.dll, assets/, HOWTO, пример настроек, LICENSE, NOTICE, licenses/ и
SHA256SUMS.txt). Внутри ZIP одна верхняя папка BlackRaven/.

Имена каталога поставки и ZIP по умолчанию содержат дату упаковки:
release/BlackRaven-release-YYYY-MM-DD-HHMM и
release/BlackRaven-release-YYYY-MM-DD-HHMM.zip.
"""

from __future__ import annotations

import argparse
import hashlib
import sys
import zipfile
from pathlib import Path, PurePosixPath

from package_release import ROOT, build_release, build_stamp

if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

ARCHIVE_ROOT = "BlackRaven"
SOURCE_SUFFIXES = {
    ".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx",
    ".cs", ".java", ".js", ".ts", ".py", ".pyc", ".pyo",
    ".ps1", ".bat", ".cmd", ".sh", ".o", ".obj", ".a", ".lib",
}
FORBIDDEN_PARTS = {
    ".git", "src", "scripts", "tests", "tools", "third_party",
    "toolchain", "tmp", "dist", "saves", "build", "build_coverage",
    "build_verify", "build_sanitize",
}
FORBIDDEN_TOP = {"progress.json", "settings.json", "CMakeLists.txt",
                 "AGENTS.md", "DEVELOPMENT_SPEC-v4.md"}


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def resolve_inside_root(value: str) -> Path:
    path = Path(value)
    if not path.is_absolute():
        path = ROOT / path
    return path.resolve()


def check_archive_path(archive: Path) -> str | None:
    if archive.suffix.lower() != ".zip":
        return "архив должен иметь расширение .zip"
    if archive == ROOT or ROOT not in archive.parents:
        return f"архив должен находиться внутри {ROOT}"
    frozen = (ROOT / "dist").resolve()
    if archive == frozen or frozen in archive.parents:
        return "dist/ — замороженный архив; укажите другой путь для ZIP"
    return None


def release_files(release_dir: Path) -> list[Path]:
    """Файлы поставки без сортировки выпуска; заодно проверяет запрещённое."""
    files: list[Path] = []
    for path in sorted(release_dir.rglob("*")):
        if not path.is_file():
            continue
        rel = PurePosixPath(path.relative_to(release_dir).as_posix())
        if rel.parts and rel.parts[0] in FORBIDDEN_PARTS:
            raise ValueError(f"в поставку попал запрещённый каталог: {rel}")
        if any(part in FORBIDDEN_PARTS for part in rel.parts[:-1]):
            raise ValueError(f"в поставку попал запрещённый каталог: {rel}")
        if str(rel) in FORBIDDEN_TOP:
            raise ValueError(f"в поставку попал пользовательский/исходный файл: {rel}")
        if path.suffix.lower() in SOURCE_SUFFIXES:
            raise ValueError(f"в поставку попал исходный/служебный файл: {rel}")
        files.append(path)
    return files


def make_zip(release_dir: Path, archive: Path) -> tuple[int, int]:
    files = release_files(release_dir)
    if not files:
        raise ValueError(f"поставка пуста: {release_dir}")
    if not (release_dir / "SHA256SUMS.txt").is_file():
        raise ValueError("в поставке нет SHA256SUMS.txt")
    archive.parent.mkdir(parents=True, exist_ok=True)
    tmp = archive.with_name(archive.name + ".tmp")
    try:
        with zipfile.ZipFile(tmp, "w", compression=zipfile.ZIP_DEFLATED,
                             compresslevel=9) as zf:
            for path in files:
                rel = path.relative_to(release_dir).as_posix()
                zf.write(path, f"{ARCHIVE_ROOT}/{rel}")
        # Самопроверка: в архив попали только ожидаемые префиксы и файлы.
        with zipfile.ZipFile(tmp, "r") as zf:
            names = zf.namelist()
            bad = zf.testzip()
            if bad is not None:
                raise ValueError(f"повреждённый член архива: {bad}")
            if len(names) != len(files):
                raise ValueError("число файлов в ZIP не совпало с поставкой")
            for name in names:
                pure = PurePosixPath(name)
                if pure.parts[0] != ARCHIVE_ROOT or ".." in pure.parts:
                    raise ValueError(f"недопустимый путь в ZIP: {name}")
        tmp.replace(archive)
    except Exception:
        if tmp.exists():
            tmp.unlink()
        raise
    return len(files), archive.stat().st_size


def main() -> int:
    stamp = build_stamp()
    default_archive = f"release/BlackRaven-release-{stamp}.zip"
    default_release_dir = f"release/BlackRaven-release-{stamp}"
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("archive", nargs="?", default=default_archive,
                        help=f"ZIP-архив (по умолчанию {default_archive})")
    parser.add_argument("--dir", dest="release_dir",
                        default=default_release_dir,
                        help=f"каталог поставки (по умолчанию {default_release_dir})")
    parser.add_argument("--force", action="store_true",
                        help="пересобрать каталог поставки и заменить ZIP")
    args = parser.parse_args()

    archive = resolve_inside_root(args.archive)
    release_dir = resolve_inside_root(args.release_dir)
    error = check_archive_path(archive)
    if error:
        print(f"FAIL: {error}", file=sys.stderr)
        return 2
    if archive.exists() and not args.force:
        print(f"FAIL: {archive} уже существует; укажите другой путь или --force",
              file=sys.stderr)
        return 2
    if release_dir.exists() and not args.force:
        print(f"FAIL: {release_dir} уже существует; укажите другой --dir или --force",
              file=sys.stderr)
        return 2
    try:
        rc = build_release(release_dir)
        if rc != 0:
            return rc
        count, size = make_zip(release_dir, archive)
    except Exception as exc:  # noqa: BLE001 - CLI должен вернуть понятную ошибку
        print(f"FAIL: не удалось собрать ZIP: {exc}", file=sys.stderr)
        return 1
    print(f"ZIP: {archive}")
    print(f"файлов: {count}, байт ZIP: {size}")
    print(f"SHA-256: {sha256(archive)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
