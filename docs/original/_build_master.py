#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Сборка единого мастер-документа из глав docs/original.

    python docs/original/_build_master.py

Читает главы 02–14, 16 и 17 (в фиксированном порядке), добавляет титул,
оглавление и собирает `docs/original/BlackRaven_Master_Bible.md`. Идемпотентен.
"""
import datetime
import pathlib
import re

HERE = pathlib.Path(__file__).resolve().parent
OUT = HERE / "BlackRaven_Master_Bible.md"

PARTS = [
    "02_ЯДРО_И_FSM.md",
    "03_УРОВНИ_И_МИССИИ.md",
    "04_ЭКОНОМИКА.md",
    "05_БОЙ.md",
    "06_ДВИЖЕНИЕ_И_ТУМАН.md",
    "07_МАГИЯ.md",
    "08_ИИ.md",
    "09_ИНТЕРФЕЙС_И_PC.md",
    "10_АССЕТЫ.md",
    "11_ЗВУК_И_МУЗЫКА.md",
    "12_СОХРАНЕНИЕ.md",
    "13_БАГИ_И_ЧЕКЛИСТ.md",
    "14_РОЛИКИ.md",
    "16_ЗВУК_УДАРА_МЕЧА.md",
    "17_ИИ_И_ДАННЫЕ_КАРТ.md",
]

TITLE = "# Чёрный Ворон (Black Raven, 1997) — мастер-документ ремастера"


def strip_title(text: str) -> tuple[str, str]:
    """Возвращает (заголовок первой строки, остальное)."""
    lines = text.splitlines()
    if lines and lines[0].startswith("# "):
        return lines[0][2:].strip(), "\n".join(lines[1:]).lstrip("\n")
    return "", text


def main() -> int:
    toc = []
    bodies = []
    for name in PARTS:
        p = HERE / name
        text = p.read_text(encoding="utf-8")
        title, body = strip_title(text)
        if not title:
            title = name[:-3]
        # заголовки глав уже начинаются с номера («02. …») — не дублируем нумерацию
        toc.append(title if re.match(r"^\d\d\.", title) else f"{len(toc) + 1}. {title}")
        bodies.append(f"<!-- part: {name} -->\n\n{body.strip()}\n")

    head = [
        TITLE,
        "",
        "> **Версия:** 1.3 (собрано из глав `docs/original/02..14`, `16` и `17`; глава",
        "> `docs/original/15_ПРИНЦИПЫ_ИИ.md` — отдельный документ и в эту сборку не входит).",
        f"> **Дата сборки:** {datetime.date.today().isoformat()}.",
        "> **Основание:** аудит документации по архивe `src_BR` — см. `01_АУДИТ.md`.",
        "> **Назначение:** самодостаточная спецификация для программиста ремастера и для AI-IDE",
        "> (Cursor/Windsurf): модели данных, формулы, FSM, ИИ, интерфейс, ассеты, звук, сейвы.",
        ">",
        "> **Данные рядом:** `out/` (JSON/WAV/PNG), `tools/` (генераторы), `src_BR/` (исходники) —",
        "> в корне репозитория, на уровне этой папки (см. `00_README.md` §2, «Где лежат данные»).",
        ">",
        "> Обозначения: `[Ф]` — факт из кода оригинала, `[И]` — решение ремастера,",
        "> `[БАГ]` — дефект оригинала, `[ОРИГ]`/`[НОВОЕ]` — в интерфейсе.",
        "",
        "## Оглавление",
        "",
        *toc,
        "",
        "---",
        "",
    ]
    OUT.write_text("\n".join(head) + "\n\n" + "\n\n---\n\n".join(bodies), encoding="utf-8")
    size = OUT.stat().st_size
    print(f"OK: {OUT.name}: {size} байт, глав: {len(bodies)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
