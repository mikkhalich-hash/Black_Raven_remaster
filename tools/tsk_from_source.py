"""Декодирование .tsk по точной таблице из WTASKTXT.CPP.

Таблица шрифта задана в исходнике инструмента:

    char code[] = "012345" "6789 _" "АБВГДЕ" ... "юяёNRS" ... "<>GJLU";

Номер символа в этой строке — и есть код в файле .tsk. Порядок букв не
алфавитный: например, после «Ш Щ» идут «Ь Ы Ъ», а заглавной «Ъ» нет вовсе.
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


SRC = _repo("br_src", "W3")
TASK_DIR = os.path.join(SRC, "TASK")
OUT = _repo("port", "assets", "data", "tasks")

LINE_LEN = 21
TERM = 0x7F


def load_table():
    """Читает code[] из WTASKTXT.CPP и возвращает список символов по индексам."""
    path = os.path.join(SRC, "CPP", "WTASKTXT.CPP")
    text = open(path, "rb").read().decode("cp866", "replace")
    start = text.index("code[]=") + len("code[]=")
    end = text.index(";", start)          # объявление без фигурных скобок
    body = text[start:end]
    chars = []
    for chunk in body.split('"')[1::2]:   # только содержимое строковых литералов
        chars.extend(chunk)
    return chars


def build_map(chars):
    """Код -> символ; 0x0A остаётся пробелом, 0x7F — терминатор."""
    table = {i: ch for i, ch in enumerate(chars)}
    table[0x7F] = None
    return table


def decode_line(data, table):
    out = []
    for b in data:
        if b == TERM:
            break
        out.append(table.get(b, "?"))
    return "".join(out).rstrip()


def main():
    chars = load_table()
    print(f"таблица шрифта: {len(chars)} символов")
    table = build_map(chars)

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
            lines.append(decode_line(chunk, table))
            for b in chunk:
                if b not in table and b != TERM:
                    unknown.setdefault(b, []).append(name)
        result.append({"id": name, "lines": lines,
                       "text": " ".join(x.strip() for x in lines)})
        print(f"{name}: {' / '.join(x.strip() for x in lines)}")

    with open(os.path.join(OUT, "tasks.json"), "w", encoding="utf-8") as fh:
        json.dump(result, fh, ensure_ascii=False, indent=1)
    with open(os.path.join(OUT, "font_table.json"), "w", encoding="utf-8") as fh:
        json.dump(chars, fh, ensure_ascii=False, indent=0)

    if unknown:
        print("\nнераскрытые коды:", {f"{b:02X}": len(v) for b, v in sorted(unknown.items())})
    else:
        print("\nвсе коды раскрыты")


if __name__ == "__main__":
    main()
