"""Сравнивает два потока записей AY: наше ядро против эталонного."""

import json
import sys


def load(path):
    data = json.load(open(path))
    frames = {}
    for f, r, v in data:
        frames.setdefault(f, []).append((r, v))
    return frames


def main():
    ours = load(sys.argv[1])
    ref = load(sys.argv[2])
    upto = min(max(ours, default=0), max(ref, default=0))

    first_bad = None
    for f in range(upto + 1):
        a = ours.get(f, [])
        b = ref.get(f, [])
        if a != b:
            first_bad = f
            break

    if first_bad is None:
        print(f"потоки совпадают на всех {upto + 1} кадрах")
        return

    print(f"первое расхождение: кадр {first_bad}")
    a = ours.get(first_bad, [])
    b = ref.get(first_bad, [])
    print(f"  наше ядро   ({len(a)} записей): " + ", ".join(f"R{r}={v:02X}" for r, v in a))
    print(f"  эталон      ({len(b)} записей): " + ", ".join(f"R{r}={v:02X}" for r, v in b))

    # сколько кадров совпало до этого
    print(f"  совпало кадров до расхождения: {first_bad}")

    # расхождения по частоте
    diff_frames = [f for f in range(upto + 1) if ours.get(f, []) != ref.get(f, [])]
    print(f"  всего расходящихся кадров: {len(diff_frames)} из {upto + 1}")
    if diff_frames:
        print(f"  первый: {diff_frames[0]}, последний: {diff_frames[-1]}")


if __name__ == "__main__":
    main()
