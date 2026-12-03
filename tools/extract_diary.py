"""Извлечение дневника разработки автора в читаемый текст.

Источник: doc/epopea.thk из исходников игры (кодировка CP866, ширина 40
символов, переносы строк через дефис). Скрипт убирает переносы внутри
абзацев, чтобы текст было удобно читать и искать.

Английская версия — doc/epopee.eng, тот же формат.

Запуск:
    python extract_diary.py
"""

import os
import re


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


GAME_DOC = _repo("br_port", "src", "release", "nedogame", "doc")
OUT_DIR = _repo("docs", "sources")


def unwrap(lines):
    """Склеивает перенесённые строки в абзацы.

    Логика: пустая строка — конец абзаца; строка, начинающаяся с заголовка
    (дата, подчёркивание), остаётся отдельной. Дефис в конце строки убирается
    вместе с переносом.
    """
    out = []
    buf = ""

    def flush():
        nonlocal buf
        if buf.strip():
            out.append(buf.strip())
        buf = ""

    for raw in lines:
        line = raw.rstrip()
        if not line.strip():
            flush()
            out.append("")
            continue
        # Заголовки: дата вида "12 Jul 96" или линия подчёркивания.
        if re.match(r"^\s*\d{1,2}\s+\w{3}\s+\d{2}\s*$", line) or \
           re.match(r"^\s*-{4,}\s*$", line):
            flush()
            out.append(line.strip())
            continue
        text = line.strip()
        if buf:
            if buf.endswith("-"):
                buf = buf[:-1] + text
            else:
                buf = buf + " " + text
        else:
            buf = text
    flush()
    return out


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    for src, dst in (("epopea.thk", "epopea_diary.txt"),
                     ("epopee.eng", "epopee_diary_en.txt")):
        path = os.path.join(GAME_DOC, src)
        if not os.path.exists(path):
            print("нет файла:", path)
            continue
        raw = open(path, "rb").read().decode("cp866", "replace")
        lines = unwrap(raw.splitlines())
        text = "\n".join(lines)

        # Двойные пустые строки подчищаем.
        text = re.sub(r"\n{3,}", "\n\n", text)

        header = (f"# Дневник разработки «Чёрного Ворона»\n"
                  f"# Источник: {src} (doc/ в исходниках игры)\n"
                  f"# Кодировка источника: CP866\n\n")
        with open(os.path.join(OUT_DIR, dst), "w", encoding="utf-8") as fh:
            fh.write(header + text)
        print(f"записано {dst}: {len(text)} символов, строк {text.count(chr(10)) + 1}")


if __name__ == "__main__":
    main()
