"""Сравнивает два 64K-образа памяти и печатает различающиеся участки."""

import sys

LOAD = 0xEC77


def main():
    a = open(sys.argv[1], "rb").read()
    b = open(sys.argv[2], "rb").read()
    print(f"размеры: {len(a)} и {len(b)}")
    n = min(len(a), len(b))
    diffs = [i for i in range(n) if a[i] != b[i]]
    print(f"различий: {len(diffs)} байт")
    if not diffs:
        print("память полностью совпадает")
        return

    runs = []
    start = prev = diffs[0]
    for d in diffs[1:]:
        if d - prev > 1:
            runs.append((start, prev))
            start = d
        prev = d
    runs.append((start, prev))

    print(f"участков: {len(runs)}")
    for s, e in runs[:12]:
        inside = "в образе" if LOAD <= s < LOAD + 5000 else "вне образа"
        print(f"  0x{s:04X}-0x{e:04X} ({e - s + 1} байт, {inside})")
        for addr in range(s, min(e + 1, s + 6)):
            print(f"      0x{addr:04X}: наше {a[addr]:02X}, эталон {b[addr]:02X}")


if __name__ == "__main__":
    main()
