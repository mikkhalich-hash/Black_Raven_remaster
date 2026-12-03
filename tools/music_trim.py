"""Определяет настоящую длину трека и обрезает поток регистров.

Логика:
  * если записи в AY прекратились — трек закончился сам, берём последний кадр;
  * если идут до конца — ищем период повторения по сигнатурам кадров
    (музыка AY почти всегда зациклена);
  * обрезаем поток по найденной границе и пишем укороченный JSON.
"""

import json
import sys

import numpy as np


def frame_hashes(writes, limit):
    """Хэш содержимого каждого кадра: одинаковые кадры -> одинаковый хэш."""
    buckets = {}
    for f, r, v in writes:
        buckets.setdefault(f, []).append((r, v))
    arr = np.zeros(limit, dtype=np.int64)
    for f, items in buckets.items():
        if f >= limit:
            continue
        h = 1469598103934665603
        for r, v in items:
            h ^= (r << 8) | v
            h = (h * 1099511628211) & 0x7FFFFFFFFFFFFFFF   # держим в диапазоне int64
        arr[f] = h
    return arr, buckets


def main():
    src = sys.argv[1]
    out = sys.argv[2]
    requested = int(sys.argv[3]) if len(sys.argv) > 3 else 15000

    writes = json.load(open(src))
    if not writes:
        print("пустой поток")
        return

    hashes, buckets = frame_hashes(writes, requested)
    last = max(buckets)
    quiet = [f for f in range(last + 1) if f not in buckets]

    if last < requested - 20:
        end = last + 1
        reason = "трек закончился сам"
        print(f"  последняя запись на кадре {last} ({last/50:.1f} с), тишина после")
        print(f"  -> длина {end} кадров = {end/50:.1f} с ({reason})")
    else:
        end = None
        reason = None
        window = 300
        for period in range(300, max(301, requested - window - 10)):
            n = min(window, requested - period - 1)
            if n < 200:
                break
            # проверяем несколько смещений, чтобы не поймать случайное совпадение
            ok = True
            for start in (0, 100, 200):
                a = hashes[start:start + n]
                b = hashes[start + period:start + period + n]
                if not np.array_equal(a, b):
                    ok = False
                    break
            if ok:
                end = period
                reason = f"найден цикл {period} кадров"
                break
        if end is None:
            end = last + 1
            reason = "цикл не найден, берём весь рендер"

    trimmed = [[f, r, v] for f, r, v in writes if f < end]
    json.dump(trimmed, open(out, "w"))
    print(f"  записано {len(trimmed)} событий, длина {end/50:.1f} с ({reason})")
    print(f"  пропусков кадров внутри: {len(quiet)}")


if __name__ == "__main__":
    main()
