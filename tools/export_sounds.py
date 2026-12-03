"""Извлечение и синтез звуковых эффектов боя.

Источник данных — модуль `WSOUND2.A80` (в релизе `wsound2.asm`), написанный
Copper Feet в сентябре 1997. В нём девять эффектов (`SOU0`..`SOU8`),
таблица приоритетов (`prvSND`), таблица «кто какой звук даёт при ударе»
(`typSND`) и проигрыватель (`pSOUND`), который вызывается из прерывания
50 Гц — значит одна нота длится один тик, 20 мс.

Формат ноты: `DEFW период` (12 бит), `DEFB громкость` (0..15),
`DEFB шум` (0..31, 0xFF — без шума). Конец — `DEFB #FF`.

Синтез: AY-3-8910, тактовая 1 773 400 Гц; тон — period = clock/(16*F),
шум — LFSR с периодом noise.

Запуск:
    python export_sounds.py
"""

import json
import math
import os
import re
import struct
import wave


import os as _os

_REPO = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))


def _repo(*parts):
    """Путь внутри репозитория — не зависит от того, куда склонирован проект."""
    return _os.path.join(_REPO, *parts)


SRC = [(_repo("br_src", "W3", "ASM80", "WSOUND2.A80")),
       (_repo("br_src", "W3", "ASM80", "WPAGE.A80"))]
OUT_WAV = _repo("port", "assets", "sounds", "fx")
OUT_JSON = _repo("port", "assets", "data", "sounds.json")

AY_CLOCK = 1773400
TICK_HZ = 50          # проигрыватель вызывается из прерывания
SAMPLE_RATE = 44100

# Логарифмическая шкала громкости AY (0..15), нормированная к 1.
AY_VOLUME = [0.0, 0.0056, 0.0084, 0.0120, 0.0170, 0.0240, 0.0338, 0.0480,
             0.0680, 0.0960, 0.1360, 0.1920, 0.2720, 0.3840, 0.5440, 0.7680]

# Названия эффектов из комментария к tSOUND.
EFFECT_NAMES = {
    0: "меч",
    1: "топор",
    2: "взрыв катапульты",
    3: "выстрел из лука",
    4: "выстрел из катапульты",
    5: "колдовство",
    6: "волшебники стреляют",
    7: "укус",
    8: "малый взрыв",
}


def _numbers(text):
    """Разбирает список через запятую: "12,#FF" -> [12, 255]."""
    out = []
    for token in text.split(","):
        token = token.strip()
        if not token:
            continue
        if token.upper().startswith("#"):
            out.append(int(token[1:], 16))
        else:
            out.append(int(token, 10))
    return out


def parse_effects(paths):
    """Читает блоки SOU0..SOU8 из листингов ассемблера.

    Логика:
      1. Идём по строкам всех файлов; метка вида SOUn открывает блок,
         а следующая метка закрывает предыдущий (у SOU2 нет явного конца).
      2. DEFW задаёт период, DEFB громкость,шум — параметры ноты.
      3. Одиночный DEFB #FF закрывает блок.

    Вход: paths — список файлов .A80 в CP866.
    Выход: словарь номер -> [(период, громкость, шум), ...].
    """
    effects = {}
    current = None
    pending_period = None

    for path in paths:
        lines = open(path, "rb").read().decode("cp866", "replace").splitlines()
        for raw in lines:
            line = raw.split(";")[0].strip()
            if not line:
                continue

            m = re.match(r"^SOU(\d)\b", line)
            if m:
                current = int(m.group(1))
                effects.setdefault(current, [])
                pending_period = None
                continue
            if current is None:
                continue

            if line.startswith("DEFW"):
                values = _numbers(line.split("DEFW", 1)[1])
                if values:
                    pending_period = values[0]
                continue

            if line.startswith("DEFB"):
                values = _numbers(line.split("DEFB", 1)[1])
                if len(values) == 1 and values[0] == 0xFF:
                    current = None       # конец эффекта
                    pending_period = None
                    continue
                if pending_period is not None and len(values) >= 2:
                    effects[current].append((pending_period, values[0], values[1]))
                    pending_period = None
    return effects


def parse_tables(path):
    """Читает prvSND (приоритеты) и typSND (звук удара по типу юнита)."""
    text = open(path, "rb").read().decode("cp866", "replace")
    lines = text.splitlines()

    def collect(label, rows):
        out = []
        seen = False
        for raw in lines:
            # Комментарий отрезаем: в нём тоже бывает "#FF", и он попадал
            # в числа, сдвигая всю таблицу на один тип.
            line = raw.split(";")[0]
            if re.match(rf"^\s*{label}\b", line):
                seen = True
                body = re.split(rf"^{label}\s*", line, maxsplit=1)[1]
                out += [int(v) for v in re.findall(r"#FF|\d+", body.replace("#FF", "255"))]
                continue
            if seen:
                line = line.split(";")[0].strip()
                if line.startswith("DEFB"):
                    out += [int(v) for v in re.findall(r"#FF|\d+",
                                                       line.split("DEFB", 1)[1].replace("#FF", "255"))]
                    if len(out) >= rows:
                        break
                elif line and not line.startswith(";"):
                    break
        return out

    priority = collect("prvSND", 9)
    impact = collect("typSND", 27)
    return priority, impact


# Что видно на экране, когда звучит эффект. Основание — код:
# WLIC.A80 (удар и выстрел лука), WLIH.A80 (кто создаёт снаряд),
# WLIK.A80 (что происходит при попадании).
SOUND_VISUAL = {
    0: ("атака юнита", "кадр удара 16+направление",
        "удар в ближнем бою"),
    1: ("атака юнита", "кадр удара 16+направление",
        "удар в ближнем бою"),
    7: ("атака юнита", "кадр удара 16+направление",
        "укус в ближнем бою"),
    3: ("arrow", "стрела летит", "выстрел лучника или лангольера"),
    4: ("stone", "камень катапульты летит", "выстрел катапульты"),
    2: ("cat_boom", "взрыв 24x48, три фазы",
        "камень катапульты попал в цель"),
    8: ("cat_boom", "взрыв 24x48, три фазы",
        "попадание огненного дождя, плевка стеногрыза или второй удар катапульты"),
    6: ("fire", "огонь 8x16 летит", "священник, некромант, волшебник или варлок применяет оружие"),
    5: ("web", "снаряд 8x16 летит", "плевок стеногрыза (несмотря на подпись колдовство)"),
}


def render(effect_notes, path):
    """Синтезирует эффект в WAV.

    Логика: каждая нота звучит один тик (1/50 с). Если шум не 0xFF —
    канал переключается на шум, иначе на тон. Громкость берётся из
    таблицы AY и делится вдвое, чтобы не было клиппинга при наложении.

    Вход: effect_notes — [(период, громкость, шум)]; path — куда писать.
    Выход: длительность в секундах.
    """
    samples = []
    for period, volume, noise in effect_notes:
        n = int(SAMPLE_RATE / TICK_HZ)
        amp = AY_VOLUME[min(max(volume, 0), 15)]
        if noise != 0xFF and noise > 0:
            # Шум: псевдослучайный сигнал, частота LFSR = clock/(16*noise).
            lfsr = 1
            step = max(1, int(AY_CLOCK / (16 * max(noise, 1)) / SAMPLE_RATE * 8))
            for i in range(n):
                for _ in range(step):
                    bit = ((lfsr >> 0) ^ (lfsr >> 3)) & 1
                    lfsr = (lfsr >> 1) | (bit << 16)
                samples.append(amp if (lfsr & 1) else -amp)
        else:
            freq = AY_CLOCK / (16.0 * max(period, 1))
            if freq > SAMPLE_RATE / 2:
                freq = SAMPLE_RATE / 2
            phase = 0.0
            for _ in range(n):
                phase += freq / SAMPLE_RATE
                samples.append(amp if (phase % 1.0) < 0.5 else -amp)

    if not samples:
        return 0.0

    with wave.open(path, "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(SAMPLE_RATE)
        frames = b"".join(struct.pack("<h", int(max(-1.0, min(1.0, s)) * 32000))
                          for s in samples)
        wav.writeframes(frames)
    return len(samples) / SAMPLE_RATE


def main():
    effects = parse_effects(SRC)
    priority, impact = parse_tables(SRC[0])

    os.makedirs(OUT_WAV, exist_ok=True)

    doc = {
        "version": 1,
        "source": "WSOUND2.A80 (Copper Feet, сентябрь 1997)",
        "format": "AY-3-8910: DEFW период (12 бит), DEFB громкость (0..15), "
                  "DEFB шум (0..31, 0xFF — без шума)",
        "tick_hz": TICK_HZ,
        "note": "одна нота — один тик прерывания (20 мс)",
        "volume_by_distance": {
            "radius": 12,
            "rule": "громкость уменьшается на расстояние от центра экрана; "
                    "ближе 6 клеток — максимум, дальше 12 — не слышно",
        },
        "effects": [],
        "unit_sounds_note": "звуки удара по типам юнитов — в units.json, поле sounds",
    }

    for idx in sorted(effects):
        notes = effects[idx]
        if not notes:
            continue
        name = EFFECT_NAMES.get(idx, f"эффект {idx}")
        fname = f"fx{idx}_{name.replace(' ', '_')}.wav"
        duration = render(notes, os.path.join(OUT_WAV, fname))
        sprite, picture, trigger = SOUND_VISUAL.get(idx, (None, None, None))
        doc["effects"].append({
            "id": idx,
            "name": name,
            "sprite": sprite,
            "picture": picture,
            "trigger": trigger,
            "priority": priority[idx] if idx < len(priority) else None,
            "notes": len(notes),
            "duration_ms": round(duration * 1000),
            "wav": f"assets/sounds/fx/{fname}",
            "phases": [{"period": p, "volume": v,
                        "noise": None if n == 0xFF else n} for p, v, n in notes],
        })
        print(f"  FX {idx} {name}: нот {len(notes)}, {round(duration*1000)} мс -> {fname}")

    # Карта «тип юнита -> звук удара» живёт в units.json (единый источник):
    # звук — часть описания юнита, а не отдельная таблица.

    with open(OUT_JSON, "w", encoding="utf-8") as fh:
        json.dump(doc, fh, ensure_ascii=False, indent=1)
    print(f"записано {OUT_JSON}: эффектов {len(doc['effects'])}")


if __name__ == "__main__":
    main()
