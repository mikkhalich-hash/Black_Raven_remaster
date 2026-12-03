"""Сравнивает трассы PC с учётом того, что эталонное ядро логирует каждый M-цикл."""

import json
import sys

LOAD = 0xEC77
PREFIXES = {0xDD, 0xFD, 0xCB, 0xED}


def main():
    ours = json.load(open(sys.argv[1]))
    ref = json.load(open(sys.argv[2]))
    mus = open(sys.argv[3], "rb").read() if len(sys.argv) > 3 else None

    if mus is not None:
        filtered = [ref[0]] if ref else []
        for i in range(1, len(ref)):
            prev = ref[i - 1]
            cur = ref[i]
            off = prev - LOAD
            is_prefix = 0 <= off < len(mus) and mus[off] in PREFIXES
            # префиксный M-цикл: следующая запись — ровно prev+1 при префиксном байте
            if is_prefix and cur == prev + 1:
                continue
            filtered.append(cur)
        print(f"эталон: {len(ref)} записей, после фильтра префиксов {len(filtered)}")
        ref = filtered

    print(f"инструкций: наше {len(ours)}, эталон {len(ref)}")
    n = min(len(ours), len(ref))
    bad = None
    for i in range(n):
        if ours[i] != ref[i]:
            bad = i
            break

    if bad is None:
        print(f"общий префикс совпадает: {n} инструкций")
        return

    print(f"первое расхождение на инструкции {bad}")
    lo = max(0, bad - 6)
    hi = min(n, bad + 6)
    print(f"{'i':>6}  {'наше':>6}  {'эталон':>6}   опкод")
    for i in range(lo, hi):
        mark = "  <-- расхождение" if i == bad else ""
        off = ours[i] - LOAD
        op = mus[off] if mus and 0 <= off < len(mus) else 0
        print(f"{i:6}  0x{ours[i]:04X}  0x{ref[i]:04X}   {op:02X}{mark}")


if __name__ == "__main__":
    main()
