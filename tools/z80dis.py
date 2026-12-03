"""
Дизассемблер Z80 для разбора плееров и таблиц Black Raven.

Запуск:
    python port/tools/z80dis.py --file path.bin --load EC12 [--from 0] [--count 40]
    python port/tools/z80dis.py --file ... --addr EED0 --load EC12 --count 30

Покрывает документированный набор: основной блок, CB, ED, DD/FD.
Недокументированные формы печатаются с пометкой, но не разбираются детально.
"""

from __future__ import annotations

import argparse

R8 = ["b", "c", "d", "e", "h", "l", "(hl)", "a"]
RP = ["bc", "de", "hl", "sp"]
CC = ["nz", "z", "nc", "c", "po", "pe", "p", "m"]
ALU = ["add", "adc", "sub", "sbc", "and", "xor", "or", "cp"]
ROT = ["rlc", "rrc", "rl", "rr", "sla", "sra", "sll", "srl"]
RP2 = ["bc", "de", "hl", "af"]


class Reader:
    def __init__(self, data: bytes, load: int):
        self.data = data
        self.load = load

    def at(self, addr: int) -> int | None:
        off = addr - self.load
        if 0 <= off < len(self.data):
            return self.data[off]
        return None


def byte(r: Reader, addr: int) -> int:
    b = r.at(addr)
    return 0 if b is None else b


def word(r: Reader, addr: int) -> int:
    return byte(r, addr) | (byte(r, addr + 1) << 8)


def disasm_one(r: Reader, addr: int) -> tuple[str, int]:
    """Возвращает (текст, длина в байтах)."""
    op = byte(r, addr)
    b1 = byte(r, addr + 1)
    b2 = byte(r, addr + 2)

    if op in (0xDD, 0xFD):
        prefix = "ix" if op == 0xDD else "iy"
        return disasm_indexed(r, addr, prefix)

    if op == 0xCB:
        return disasm_cb(addr, b1)

    if op == 0xED:
        return disasm_ed(r, addr, b1)

    # 8-битные загрузки и ALU по шаблону
    if 0x40 <= op <= 0x7F:
        if op == 0x76:
            return "halt", 1
        d, s = (op >> 3) & 7, op & 7
        return f"ld {R8[d]},{R8[s]}", 1
    if 0x80 <= op <= 0xBF:
        kind, src = (op >> 3) & 7, op & 7
        return f"{ALU[kind]} a,{R8[src]}", 1
    if op == 0x76:
        return "halt", 1

    # LD r,n
    if (op & 0xC7) == 0x06:
        return f"ld {R8[(op >> 3) & 7]},0x{b1:02X}", 2

    # INC/DEC r
    if (op & 0xC7) == 0x04:
        return f"inc {R8[(op >> 3) & 7]}", 1
    if (op & 0xC7) == 0x05:
        return f"dec {R8[(op >> 3) & 7]}", 1

    # LD rp,nn
    if (op & 0xCF) == 0x01:
        return f"ld {RP[(op >> 4) & 3]},0x{word(r, addr + 1):04X}", 3

    # INC/DEC rp
    if (op & 0xCF) == 0x03:
        return f"inc {RP[(op >> 4) & 3]}", 1
    if (op & 0xCF) == 0x0B:
        return f"dec {RP[(op >> 4) & 3]}", 1

    # ADD HL,rp
    if (op & 0xCF) == 0x09:
        return f"add hl,{RP[(op >> 4) & 3]}", 1

    # ALU A,n
    if (op & 0xC7) == 0xC6:
        return f"{ALU[(op >> 3) & 7]} a,0x{b1:02X}", 2

    # PUSH/POP
    if (op & 0xCF) == 0xC5:
        return f"push {RP2[(op >> 4) & 3]}", 1
    if (op & 0xCF) == 0xC1:
        return f"pop {RP2[(op >> 4) & 3]}", 1

    # RET cc / JP cc / CALL cc
    c = (op >> 3) & 7
    if (op & 0xC7) == 0xC0:
        return f"ret {CC[c]}", 1
    if (op & 0xC7) == 0xC2:
        return f"jp {CC[c]},0x{word(r, addr + 1):04X}", 3
    if (op & 0xC7) == 0xC4:
        return f"call {CC[c]},0x{word(r, addr + 1):04X}", 3

    # JR / DJNZ
    if op == 0x18:
        return f"jr 0x{addr + 2 + signed(b1):04X}", 2
    if op in (0x20, 0x28, 0x30, 0x38):
        names = {0x20: "nz", 0x28: "z", 0x30: "nc", 0x38: "c"}
        return f"jr {names[op]},0x{addr + 2 + signed(b1):04X}", 2
    if op == 0x10:
        return f"djnz 0x{addr + 2 + signed(b1):04X}", 2

    singles = {
        0x00: "nop", 0x02: "ld (bc),a", 0x0A: "ld a,(bc)",
        0x12: "ld (de),a", 0x1A: "ld a,(de)", 0x22: f"ld (0x{word(r, addr + 1):04X}),hl",
        0x2A: f"ld hl,(0x{word(r, addr + 1):04X})", 0x32: f"ld (0x{word(r, addr + 1):04X}),a",
        0x3A: f"ld a,(0x{word(r, addr + 1):04X})", 0x36: f"ld (hl),0x{b1:02X}",
        0x07: "rlca", 0x0F: "rrca", 0x17: "rla", 0x1F: "rra",
        0x08: "ex af,af'", 0xD9: "exx", 0xEB: "ex de,hl",
        0xF3: "di", 0xFB: "ei", 0x27: "daa", 0x2F: "cpl", 0x37: "scf", 0x3F: "ccf",
        0xC3: f"jp 0x{word(r, addr + 1):04X}",
        0xC9: "ret", 0xCD: f"call 0x{word(r, addr + 1):04X}",
        0xE9: "jp (hl)", 0xF9: "ld sp,hl",
        0xC6: f"add a,0x{b1:02X}", 0xCE: f"adc a,0x{b1:02X}",
        0xD6: f"sub 0x{b1:02X}", 0xDE: f"sbc a,0x{b1:02X}",
        0xE6: f"and 0x{b1:02X}", 0xEE: f"xor 0x{b1:02X}",
        0xF6: f"or 0x{b1:02X}", 0xFE: f"cp 0x{b1:02X}",
        0xD3: f"out (0x{b1:02X}),a", 0xDB: f"in a,(0x{b1:02X})",
    }
    if op in singles:
        text = singles[op]
        length = 3 if "0x" in text and (op in (0x22, 0x2A, 0x32, 0x3A, 0xC3, 0xCD)) else (
            2 if "0x" in text else 1)
        return text, length

    # RST
    if op in (0xC7, 0xCF, 0xD7, 0xDF, 0xE7, 0xEF, 0xF7, 0xFF):
        return f"rst 0x{op & 0x38:02X}", 1

    return f"db 0x{op:02X}", 1


def signed(v: int) -> int:
    return v - 256 if v >= 128 else v


def disasm_cb(addr: int, op: int) -> tuple[str, int]:
    x, y, z = op >> 6, (op >> 3) & 7, op & 7
    if x == 0:
        return f"{ROT[y]} {R8[z]}", 2
    if x == 1:
        return f"bit {y},{R8[z]}", 2
    if x == 2:
        return f"res {y},{R8[z]}", 2
    return f"set {y},{R8[z]}", 2


def disasm_ed(r: Reader, addr: int, op: int) -> tuple[str, int]:
    table = {
        0x40: "in b,(c)", 0x41: "out (c),b", 0x42: "sbc hl,bc", 0x43: f"ld (0x{word(r, addr + 2):04X}),bc",
        0x44: "neg", 0x45: "retn", 0x46: "im 0", 0x47: "ld i,a",
        0x48: "in c,(c)", 0x49: "out (c),c", 0x4A: "adc hl,bc", 0x4B: f"ld bc,(0x{word(r, addr + 2):04X})",
        0x4D: "reti", 0x4F: "ld r,a",
        0x50: "in d,(c)", 0x51: "out (c),d", 0x52: "sbc hl,de", 0x53: f"ld (0x{word(r, addr + 2):04X}),de",
        0x57: "ld a,i", 0x58: "in e,(c)", 0x59: "out (c),e", 0x5A: "adc hl,de",
        0x5B: f"ld de,(0x{word(r, addr + 2):04X})", 0x5F: "ld a,r",
        0x60: "in h,(c)", 0x61: "out (c),h", 0x62: "sbc hl,hl", 0x63: f"ld (0x{word(r, addr + 2):04X}),hl",
        0x67: "rrd", 0x68: "in l,(c)", 0x69: "out (c),l", 0x6A: "adc hl,hl",
        0x6B: f"ld hl,(0x{word(r, addr + 2):04X})", 0x6F: "rld",
        0x70: "in (c)", 0x71: "out (c),0", 0x72: "sbc hl,sp", 0x73: f"ld (0x{word(r, addr + 2):04X}),sp",
        0x78: "in a,(c)", 0x79: "out (c),a", 0x7A: "adc hl,sp", 0x7B: f"ld sp,(0x{word(r, addr + 2):04X})",
        0xA0: "ldi", 0xA1: "cpi", 0xA2: "ini", 0xA3: "outi",
        0xA8: "ldd", 0xA9: "cpd", 0xAA: "ind", 0xAB: "outd",
        0xB0: "ldir", 0xB1: "cpir", 0xB2: "inir", 0xB3: "otir",
        0xB8: "lddr", 0xB9: "cpdr", 0xBA: "indr", 0xBB: "otdr",
    }
    if op in table:
        text = table[op]
        length = 4 if ("0x" in text and ("ld " in text and "(0x" in text)) else 2
        return text, length
    return f"db 0xED,0x{op:02X}", 2


def disasm_indexed(r: Reader, addr: int, idx: str) -> tuple[str, int]:
    """DD/FD префикс: подмена hl -> ix/iy и (hl) -> (ix+d)."""
    op = byte(r, addr + 1)
    if op == 0xCB:
        d = signed(byte(r, addr + 2))
        op2 = byte(r, addr + 3)
        x, y, z = op2 >> 6, (op2 >> 3) & 7, op2 & 7
        names = {0: ROT, 1: ["bit"] * 8, 2: ["res"] * 8, 3: ["set"] * 8}[x]
        if z == 6:
            return f"{names[y]} {y if x else ''}({idx}{d:+d})".replace("  ", " "), 4
        return f"{names[y]} ({idx}{d:+d})", 4

    def sub(text: str) -> str:
        return text.replace("hl", idx).replace("(hl)", f"({idx}+d)")

    base = disasm_one(r, addr + 1)
    text, length = base
    text = text.replace("(hl)", f"({idx}+{signed(byte(r, addr + 2)):+d})").replace("hl", idx)
    if "(ix+" in text or "(iy+" in text:
        return text, length + 2
    return text, length + 1


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--file", required=True)
    ap.add_argument("--load", required=True, help="адрес загрузки, hex")
    ap.add_argument("--from", dest="start", default=None, help="смещение в файле, hex")
    ap.add_argument("--addr", default=None, help="адрес в памяти, hex")
    ap.add_argument("--count", type=int, default=32)
    ap.add_argument("--bytes-width", type=int, default=9)
    args = ap.parse_args()

    data = open(args.file, "rb").read()
    load = int(args.load, 16)
    r = Reader(data, load)

    if args.addr:
        addr = int(args.addr, 16)
        off = addr - load
    else:
        off = int(args.start, 16) if args.start else 0
        addr = load + off

    print(f"файл {args.file}, {len(data)} байт, загрузка 0x{load:04X}")
    print(f"{'адрес':>6}  {'байты':<{args.bytes_width}}  инструкция")
    print("-" * 52)
    pos = off
    for _ in range(args.count):
        if pos >= len(data):
            break
        a = load + pos
        text, length = disasm_one(r, a)
        raw = data[pos:pos + length]
        hexs = " ".join(f"{b:02X}" for b in raw)
        mark = ""
        if pos + length > len(data):
            mark = "  ; выход за файл"
        print(f"0x{a:04X}  {hexs:<{args.bytes_width}}  {text}{mark}")
        pos += max(1, length)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
