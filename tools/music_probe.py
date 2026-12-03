"""Разведка форматов музыки Black Raven: сигнатуры, размеры, структура."""

import glob
import os
import re

ROOT = os.environ.get("GAMEDIR", ".")

PATS = [
    "jam/*.mus", "jam/*.$m", "jam/*.$f", "jam/*.$b",
    "bobov/*.mus", "bobov/*.$m", "bobov/*.lpz",
    "intro/*.mus", "intro/*.$f", "intro/*.lpz",
]


def ascii_of(data, limit=40):
    return "".join(chr(b) if 32 <= b < 127 else "." for b in data[:limit])


def strings_in(data, minlen=4, limit=8):
    found = re.findall(rb"[ -~]{%d,}" % minlen, data)
    return [s.decode("ascii") for s in found[:limit]]


seen = set()
for pat in PATS:
    for path in sorted(glob.glob(os.path.join(ROOT, pat)))[:2]:
        if path in seen:
            continue
        seen.add(path)
        raw = open(path, "rb").read()
        name = os.path.basename(path)
        print(f"\n{name:18} {len(raw):6} B")
        print(f"  hex  {raw[:24].hex(' ')}")
        print(f"  ascii|{ascii_of(raw, 24)}|")
        # сигнатуры известных форматов
        low = raw[:64].lower()
        sig = "?"
        for tag, mark in (
            (b"protracker", "ProTracker"),
            (b"pt3", "PT3"),
            (b"asc", "ASC Sound Master"),
            (b"stc", "STC"),
            (b"ftc", "FTC"),
            (b"ay", "AY"),
            (b"nedo", "NedoOS"),
        ):
            if mark.lower().encode() in low:
                sig = mark
                break
        print(f"  похоже на: {sig}")
        strs = strings_in(raw)
        if strs:
            print(f"  строки: {strs}")
        print(f"  энтропия первых 4 КБ: {len(set(raw[:4096]))/256:.2f} уникальных байт")
