"""Сравнивает трассы с значениями регистров и находит первую разошедшуюся инструкцию."""

import json
import sys

LOAD = 0xEC77
PREFIXES = {0xDD, 0xFD, 0xCB, 0xED}
NAMES = ["PC", "A", "F", "HL", "DE", "BC"]


def main():
    ours = json.load(open(sys.argv[1]))
    ref = json.load(open(sys.argv[2]))
    mus = open(sys.argv[3], "rb").read()

    # эталон логирует каждый M-цикл: выбрасываем префиксные записи
    filtered = [ref[0]] if ref else []
    for i in range(1, len(ref)):
        prev, cur = ref[i - 1], ref[i]
        off = prev[0] - LOAD
        is_prefix = 0 <= off < len(mus) and mus[off] in PREFIXES
        if is_prefix and cur[0] == prev[0] + 1:
            continue
        filtered.append(cur)
    print(f"эталон: {len(ref)} -> {len(filtered)} после фильтра префиксов")
    print(f"наше: {len(ours)}")

    n = min(len(ours), len(filtered))
    for i in range(n):
        a, b = ours[i], filtered[i]
        if a == b:
            continue
        diffs = [NAMES[k] for k in range(6) if a[k] != b[k]]
        print(f"\nпервое расхождение: инструкция {i}, PC 0x{a[0]:04X}")
        print(f"  поля: {', '.join(diffs)}")
        print(f"  {'поле':<4} {'наше':>6} {'эталон':>6}")
        for k in range(6):
            mark = "  <--" if a[k] != b[k] else ""
            print(f"  {NAMES[k]:<4} {a[k]:6} {b[k]:6}{mark}")
        lo = max(0, i - 6)
        print("\n  контекст:")
        for j in range(lo, min(n, i + 3)):
            off = ours[j][0] - LOAD
            op = mus[off] if 0 <= off < len(mus) else 0
            tag = "  <-- здесь" if j == i else ""
            print(f"   {j:4}  0x{ours[j][0]:04X} op={op:02X} A={ours[j][1]:02X} F={ours[j][2]:02X} "
                  f"HL={ours[j][3]:04X} DE={ours[j][4]:04X} BC={ours[j][5]:04X}{tag}")
        return

    print(f"первые {n} инструкций полностью совпадают")


if __name__ == "__main__":
    main()
