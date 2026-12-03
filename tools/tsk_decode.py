"""Декодирование файлов заданий .tsk.

Формат (w~level.asm:52 — «задание: 3 строки по 20+1 символов = 63»):
  три строки по 21 байту, последний байт каждой — 0x7F (терминатор),
  0x0A — пробел.

Кодировка — последовательный алфавит шрифта игры:
  0x0C.. = заглавные А, Б, В, …
  0x30.. = строчные а, б, в, …
Пунктуация подобрана по текстам: 0x2B ':', 0x2E ',', 0x2F '!', 0x5B '-'.

Запуск:
    python tsk_decode.py            # все задания
    python tsk_decode.py w101       # одно
"""

import glob
import json
import os
import sys


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


GAME = _repo("br_port", "src", "release", "nedogame")
TASK_DIR = os.path.join(GAME, "task")
OUT = _repo("port", "assets", "data", "tasks")

LINE_LEN = 21
TERM = 0x7F
SPACE = 0x0A

UPPER = "АБВГДЕЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ"
LOWER = "абвгдежзийклмнопрстуфхцчшщъыьэюя"

PUNCT = {
    0x2B: ":",
    0x2D: ".",
    0x2E: ",",
    0x2F: "!",
    0x5B: "-",
}

# поправки к алфавиту: в шрифте игры «ь» стоит сразу после «щ»,
# а «ё» вынесена отдельно
FIXES = {
    0x4A: "ь",
    0x50: "ё",
}


def build_table():
    table = {SPACE: " ", TERM: None}
    for i, ch in enumerate(UPPER):
        table[0x0C + i] = ch
    for i, ch in enumerate(LOWER):
        table[0x30 + i] = ch
    table.update(FIXES)
    table.update(PUNCT)
    return table


def decode_line(data, table):
    out = []
    for b in data:
        if b == TERM:
            break
        out.append(table.get(b, "?"))
    return "".join(out).rstrip()


def main():
    table = build_table()
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    files = sorted(glob.glob(os.path.join(TASK_DIR, "*.tsk")))
    if args:
        files = [f for f in files if os.path.basename(f).startswith(args[0])]

    os.makedirs(OUT, exist_ok=True)
    result = []
    unknown = {}
    for p in files:
        raw = open(p, "rb").read()
        name = os.path.splitext(os.path.basename(p))[0]
        lines = []
        for i in range(3):
            chunk = raw[i * LINE_LEN:(i + 1) * LINE_LEN]
            text = decode_line(chunk, table)
            lines.append(text)
            for b in chunk:
                if b not in table:
                    unknown.setdefault(b, []).append((name, i))
        entry = {"id": name, "lines": lines,
                 "text": " ".join(x.strip() for x in lines)}
        result.append(entry)
        print(f"{name}: {' / '.join(x.strip() for x in lines)}")

    with open(os.path.join(OUT, "tasks.json"), "w", encoding="utf-8") as fh:
        json.dump(result, fh, ensure_ascii=False, indent=1)

    if unknown:
        print("\nнераскрытые коды:",
              {f"{b:02X}": len(v) for b, v in sorted(unknown.items())})
    else:
        print("\nвсе коды раскрыты")
    print(f"заданий: {len(result)} -> {OUT}")


if __name__ == "__main__":
    main()
