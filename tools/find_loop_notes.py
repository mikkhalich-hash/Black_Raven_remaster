"""Поиск цикла трека по последовательности нот, а не по байтам регистров.

Вибрато и орнаменты меняют период каждый кадр, поэтому точное сравнение
регистров не работает. Но если округлить высоту до полутона, мелодия
повторяется ровно — по ней и ищем период.

Запуск:
    python find_loop_notes.py writes.json [--frames 9000]
"""

import json
import math
import sys

import numpy as np

CLOCK = 1773400.0


def period_to_note(period):
    if period <= 0:
        return 0
    f = CLOCK / (16.0 * period)
    if f < 20 or f > 12000:
        return 0
    n = round(69 + 12 * math.log2(f / 440.0))
    return max(1, min(127, n))


def build_notes(writes, frames):
    regs = {}
    notes = np.zeros((frames, 3), dtype=np.int16)
    for f, r, v in writes:
        if f >= frames:
            continue
        if r <= 5:
            regs.setdefault(f, {})[r] = v
    for f in range(frames):
        st = regs.get(f)
        if not st:
            continue
        for ch in range(3):
            lo = st.get(ch * 2)
            hi = st.get(ch * 2 + 1)
            if lo is None and hi is None:
                continue
            # берём накопленное состояние: если в кадре нет записи, оно не менялось
            notes[f, ch] = 0
    # накапливаем состояние регистров по кадрам
    cur = [0, 0, 0, 0, 0, 0]
    for f in range(frames):
        st = regs.get(f, {})
        for r, v in st.items():
            cur[r] = v
        for ch in range(3):
            period = cur[ch * 2] | ((cur[ch * 2 + 1] & 0x0F) << 8)
            notes[f, ch] = period_to_note(period)
    return notes


def main():
    path = sys.argv[1]
    writes = json.load(open(path))
    frames = max(f for f, r, v in writes) + 1
    notes = build_notes(writes, frames)
    print(f"кадров {frames} ({frames/50:.1f} с), ноты построены")

    # ненулевые кадры (где хоть один канал звучит)
    active = (notes.sum(axis=1) > 0).sum()
    print(f"кадров со звучащими нотами: {active} ({100*active/frames:.0f}%)")

    best = None
    window = 400
    for period in range(300, frames - window - 1):
        a = notes[0:window]
        b = notes[period:period + window]
        agree = float(np.mean(np.mean(a == b, axis=1)))  # частичное совпадение по каналам
        if best is None or agree > best[1]:
            best = (period, agree)
        if agree > 0.97:
            break

    if not best:
        print("период не найден")
        return
    period, agree = best
    print(f"\nлучший период: {period} кадров = {period/50:.2f} с, совпадение {agree*100:.1f}%")

    # уточняем начало: ищем смещение с максимальным совпадением
    best_start, best_agree = 0, 0.0
    for start in range(0, min(frames - 2 * period - window, 1200), 10):
        a = notes[start:start + window]
        b = notes[start + period:start + period + window]
        ag = float(np.mean(np.mean(a == b, axis=1)))
        if ag > best_agree:
            best_agree, best_start = ag, start

    print(f"начало цикла: {best_start/50:.2f} с, точность {best_agree*100:.1f}%")
    print(f"конец цикла:  {(best_start+period)/50:.2f} с")
    print(f"\nдля склейки: зациклить участок {best_start/50:.2f} .. {(best_start+period)/50:.2f} с")


if __name__ == "__main__":
    main()
