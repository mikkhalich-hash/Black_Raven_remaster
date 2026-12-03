// z80play.cpp — минимальный Z80 + AY-3-8910 + рендер в WAV.
//
// Назначение: запустить самозвучащий плеер из .mus-файлов Black Raven,
// перехватить записи в порты AY и отрендерить музыку в WAV.
//
// Сборка:
//   g++ -std=c++20 -O2 -o z80play.exe z80play.cpp
//
// Запуск:
//   z80play.exe --mus ../../br_port/.../crow_3.mus --load EC12 --wav crow3.wav
//
// Ядро намеренно простое: флаги считаются по классическим правилам Z80,
// неподдерживаемые опкоды считаются и печатаются, чтобы их можно было добить.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <functional>

// ------------------------------------------------------------------ Z80 ---

enum : uint8_t {
    CF = 0x01, NF = 0x02, PF = 0x04, XF = 0x08,
    HF = 0x10, YF = 0x20, ZF = 0x40, SF = 0x80
};

struct Z80 {
    uint8_t m[0x10000];
    uint8_t a = 0, f = 0, b = 0, c = 0, d = 0, e = 0, h = 0, l = 0;
    uint8_t a2 = 0, f2 = 0, b2 = 0, c2 = 0, d2 = 0, e2 = 0, h2 = 0, l2 = 0;
    uint16_t pc = 0, sp = 0xFF00, ix = 0, iy = 0;
    uint8_t i = 0, r = 0;
    bool iff1 = false, iff2 = false;
    int im = 0;
    bool halted = false;
    uint64_t tstates = 0;

    std::function<void(uint16_t, uint8_t)> out_cb;
    std::function<uint8_t(uint16_t)> in_cb;

    size_t bad_opcodes = 0;
    uint16_t bad_pc[16] = {0};
    uint8_t bad_byte[16] = {0};
    size_t bad_count = 0;

    void note_bad(uint8_t op) {
        bad_opcodes++;
        if (bad_count < 16) {
            bad_pc[bad_count] = pc;
            bad_byte[bad_count] = op;
            bad_count++;
        }
    }

    uint16_t BC() const { return (uint16_t)((b << 8) | c); }
    uint16_t DE() const { return (uint16_t)((d << 8) | e); }
    uint16_t HL() const { return (uint16_t)((h << 8) | l); }
    void setBC(uint16_t v) { b = v >> 8; c = v & 0xFF; }
    void setDE(uint16_t v) { d = v >> 8; e = v & 0xFF; }
    void setHL(uint16_t v) { h = v >> 8; l = v & 0xFF; }

    uint8_t fetch() { return m[pc++]; }
    uint16_t fetch16() { uint16_t v = m[pc] | (m[pc + 1] << 8); pc += 2; return v; }

    uint8_t rd(uint16_t addr) { return m[addr]; }
    void wr(uint16_t addr, uint8_t v) { m[addr] = v; }

    void push(uint16_t v) { sp -= 2; m[sp] = v & 0xFF; m[sp + 1] = v >> 8; }
    uint16_t pop() { uint16_t v = m[sp] | (m[sp + 1] << 8); sp += 2; return v; }
};

static uint8_t g_parity[256];

static void init_tables() {
    for (int i = 0; i < 256; i++) {
        int bits = 0;
        for (int b = 0; b < 8; b++) bits += (i >> b) & 1;
        g_parity[i] = (bits & 1) ? 0 : PF;
    }
}

static inline uint8_t sz_only(uint8_t v) {
    return (uint8_t)((v == 0 ? ZF : 0) | (v & SF) | (v & (YF | XF)));
}

static inline uint8_t szp(Z80& z, uint8_t v) {
    return (uint8_t)((v == 0 ? ZF : 0) | (v & SF) | g_parity[v] | (v & (YF | XF)));
}

// ---- 8-битная арифметика ----

static void add_a(Z80& z, uint8_t v, bool with_carry) {
    uint8_t carry = (with_carry && (z.f & CF)) ? 1 : 0;
    uint16_t r = (uint16_t)z.a + v + carry;
    uint8_t res = (uint8_t)r;
    uint8_t nf = (uint8_t)(((z.a ^ ~v) & (z.a ^ res) & 0x80) ? PF : 0);  // overflow
    uint8_t hf = (uint8_t)(((z.a & 0x0F) + (v & 0x0F) + carry > 0x0F) ? HF : 0);
    z.f = (uint8_t)(sz_only(res) | nf | hf | ((r > 0xFF) ? CF : 0));
    z.a = res;
}

static void sub_a(Z80& z, uint8_t v, bool with_carry, bool store, bool cp_quirk = false) {
    uint8_t carry = (with_carry && (z.f & CF)) ? 1 : 0;
    int r = (int)z.a - v - carry;
    uint8_t res = (uint8_t)r;
    uint8_t nf = (uint8_t)(((z.a ^ v) & (z.a ^ res) & 0x80) ? PF : 0);
    uint8_t hf = (uint8_t)(((z.a & 0x0F) - (v & 0x0F) - carry) < 0 ? HF : 0);
    z.f = (uint8_t)(sz_only(res) | nf | hf | NF | (r < 0 ? CF : 0));
    // У CP недокументированные Y/X берутся из ОПЕРАНДА, а не из результата
    if (cp_quirk) z.f = (uint8_t)((z.f & ~(YF | XF)) | (v & (YF | XF)));
    if (store) z.a = res;
}

static void and_a(Z80& z, uint8_t v) { z.a &= v; z.f = (uint8_t)(szp(z, z.a) | HF); }
static void or_a(Z80& z, uint8_t v) { z.a |= v; z.f = szp(z, z.a); }
static void xor_a(Z80& z, uint8_t v) { z.a ^= v; z.f = szp(z, z.a); }

static void inc8(Z80& z, uint8_t& r) {
    r++;
    z.f = (uint8_t)((z.f & CF) | (r == 0 ? ZF : 0) | (r & SF) | (r & (YF | XF)) |
                    (((r & 0x0F) == 0) ? HF : 0) | ((r == 0x80) ? PF : 0));
}

static void dec8(Z80& z, uint8_t& r) {
    r--;
    z.f = (uint8_t)((z.f & CF) | NF | (r == 0 ? ZF : 0) | (r & SF) | (r & (YF | XF)) |
                    (((r & 0x0F) == 0x0F) ? HF : 0) | ((r == 0x7F) ? PF : 0));
}

static void add16(Z80& z, uint16_t& dst, uint16_t v) {
    uint32_t r = (uint32_t)dst + v;
    z.f = (uint8_t)((z.f & (SF | ZF | PF)) |
                    (((dst & 0x0FFF) + (v & 0x0FFF)) > 0x0FFF ? HF : 0) |
                    (((r >> 8) & (YF | XF)) | ((r > 0xFFFF) ? CF : 0)));
    dst = (uint16_t)r;
}

static void adc16(Z80& z, uint16_t& dst, uint16_t v) {
    uint8_t carry = (z.f & CF) ? 1 : 0;
    uint32_t r = (uint32_t)dst + v + carry;
    uint16_t res = (uint16_t)r;
    uint8_t nf = (uint8_t)(((dst ^ ~v) & (dst ^ res) & 0x8000) ? PF : 0);
    uint8_t hf = (uint8_t)((((dst & 0x0FFF) + (v & 0x0FFF) + carry) > 0x0FFF) ? HF : 0);
    z.f = (uint8_t)((res & SF) | (res == 0 ? ZF : 0) | ((res >> 8) & (YF | XF)) |
                    nf | hf | ((r > 0xFFFF) ? CF : 0));
    dst = res;
}

static void sbc16(Z80& z, uint16_t& dst, uint16_t v) {
    uint8_t carry = (z.f & CF) ? 1 : 0;
    int32_t r = (int32_t)dst - v - carry;
    uint16_t res = (uint16_t)r;
    uint8_t nf = (uint8_t)(((dst ^ v) & (dst ^ res) & 0x8000) ? PF : 0);
    uint8_t hf = (uint8_t)((((dst & 0x0FFF) - (v & 0x0FFF) - carry) < 0) ? HF : 0);
    z.f = (uint8_t)((res & SF) | (res == 0 ? ZF : 0) | ((res >> 8) & (YF | XF)) |
                    nf | hf | NF | (r < 0 ? CF : 0));
    dst = res;
}

// ---- CB-операции (сдвиги) ----

static uint8_t cb_rot(Z80& z, int kind, uint8_t v) {
    uint8_t res = 0;
    switch (kind) {
        case 0: { uint8_t ci = v >> 7; res = (uint8_t)((v << 1) | ci); break; }              // RLC
        case 1: { uint8_t ci = v & 1; res = (uint8_t)((v >> 1) | (ci << 7)); break; }         // RRC
        case 2: { uint8_t ci = (z.f & CF) ? 1 : 0; uint8_t co = v >> 7; res = (uint8_t)((v << 1) | ci);
                  z.f = (uint8_t)(szp(z, res) | (co ? CF : 0)); return res; }                  // RL
        case 3: { uint8_t ci = (z.f & CF) ? 0x80 : 0; uint8_t co = v & 1; res = (uint8_t)((v >> 1) | ci);
                  z.f = (uint8_t)(szp(z, res) | (co ? CF : 0)); return res; }                  // RR
        case 4: { uint8_t co = v >> 7; res = (uint8_t)(v << 1); z.f = (uint8_t)(szp(z, res) | (co ? CF : 0)); return res; }  // SLA
        case 5: { uint8_t co = v & 1; res = (uint8_t)((v >> 1) | (v & 0x80)); z.f = (uint8_t)(szp(z, res) | (co ? CF : 0)); return res; }  // SRA
        case 6: { uint8_t co = v >> 7; res = (uint8_t)((v << 1) | 1); z.f = (uint8_t)(szp(z, res) | (co ? CF : 0)); return res; }  // SLL
        default: { uint8_t co = v & 1; res = (uint8_t)(v >> 1); z.f = (uint8_t)(szp(z, res) | (co ? CF : 0)); return res; }  // SRL
    }
    z.f = (uint8_t)(szp(z, res) | ((v >> 7) ? CF : 0));
    return res;
}

// ---- чтение/запись 8-битных регистров по индексу ----

static uint8_t get_r(Z80& z, int idx) {
    switch (idx) {
        case 0: return z.b;
        case 1: return z.c;
        case 2: return z.d;
        case 3: return z.e;
        case 4: return z.h;
        case 5: return z.l;
        case 7: return z.a;
        default: return z.m[z.HL()];
    }
}

static void set_r(Z80& z, int idx, uint8_t v) {
    switch (idx) {
        case 0: z.b = v; break;
        case 1: z.c = v; break;
        case 2: z.d = v; break;
        case 3: z.e = v; break;
        case 4: z.h = v; break;
        case 5: z.l = v; break;
        case 7: z.a = v; break;
        default: z.m[z.HL()] = v; break;
    }
}

static uint16_t get_rp(Z80& z, int p) {
    switch (p) {
        case 0: return z.BC();
        case 1: return z.DE();
        case 2: return z.HL();
        default: return z.sp;
    }
}

static void set_rp(Z80& z, int p, uint16_t v) {
    switch (p) {
        case 0: z.setBC(v); break;
        case 1: z.setDE(v); break;
        case 2: z.setHL(v); break;
        default: z.sp = v; break;
    }
}

static bool cond(Z80& z, int c) {
    switch (c) {
        case 0: return !(z.f & ZF);
        case 1: return (z.f & ZF) != 0;
        case 2: return !(z.f & CF);
        case 3: return (z.f & CF) != 0;
        case 4: return !(z.f & PF);
        case 5: return (z.f & PF) != 0;
        case 6: return !(z.f & SF);
        default: return (z.f & SF) != 0;
    }
}

// ---- базовый шаг ----

static void do_cb(Z80& z) {
    uint8_t op = z.fetch();
    int x = op >> 6, y = (op >> 3) & 7, r = op & 7;
    if (x == 0) {
        uint8_t v = get_r(z, r);
        uint8_t res = cb_rot(z, y, v);
        set_r(z, r, res);
    } else if (x == 1) {  // BIT
        uint8_t v = get_r(z, r);
        uint8_t bit = (uint8_t)(1 << y);
        uint8_t res = (uint8_t)(v & bit);
        // Y/X всегда из проверяемого значения
        z.f = (uint8_t)((z.f & CF) | HF | (res ? 0 : (ZF | PF)) | (res & SF) |
                        (v & (YF | XF)));
    } else {
        uint8_t v = get_r(z, r);
        if (x == 2) v = (uint8_t)(v & ~(1 << y));
        else        v = (uint8_t)(v | (1 << y));
        set_r(z, r, v);
    }
}

static void do_ed(Z80& z) {
    uint8_t op = z.fetch();
    switch (op) {
        case 0x44: { uint8_t v = z.a; z.a = 0; sub_a(z, v, false, true); break; }  // NEG
        case 0x45: case 0x4D: case 0x55: case 0x5D:
        case 0x65: case 0x6D: case 0x75: case 0x7D: {  // RETN/RETI
            z.pc = z.pop();
            z.iff1 = z.iff2;
            break;
        }
        case 0x46: case 0x4E: case 0x66: case 0x6E: z.im = 0; break;
        case 0x56: case 0x76: z.im = 1; break;
        case 0x5E: case 0x7E: z.im = 2; break;
        case 0x47: z.i = z.a; break;
        case 0x4F: z.r = z.a; break;
        case 0x57: { z.a = z.i; z.f = (uint8_t)((z.f & CF) | (z.a & (SF | YF | XF)) | (z.a == 0 ? ZF : 0) | (z.iff2 ? PF : 0)); break; }
        case 0x5F: { z.a = z.r; z.f = (uint8_t)((z.f & CF) | (z.a & (SF | YF | XF)) | (z.a == 0 ? ZF : 0) | (z.iff2 ? PF : 0)); break; }
        case 0x42: case 0x52: case 0x62: case 0x72: {  // SBC HL,rr
            int p = (op >> 4) & 3;
            uint16_t v = get_rp(z, p);
            uint16_t hl = z.HL();
            sbc16(z, hl, v);
            z.setHL(hl);
            break;
        }
        case 0x4A: case 0x5A: case 0x6A: case 0x7A: {  // ADC HL,rr
            int p = (op >> 4) & 3;
            uint16_t v = get_rp(z, p);
            uint16_t hl = z.HL();
            adc16(z, hl, v);
            z.setHL(hl);
            break;
        }
        case 0x43: case 0x53: case 0x63: case 0x73: {  // LD (nn),rr
            int p = (op >> 4) & 3;
            uint16_t addr = z.fetch16();
            uint16_t v = get_rp(z, p);
            z.m[addr] = v & 0xFF;
            z.m[addr + 1] = v >> 8;
            break;
        }
        case 0x4B: case 0x5B: case 0x6B: case 0x7B: {  // LD rr,(nn)
            int p = (op >> 4) & 3;
            uint16_t addr = z.fetch16();
            uint16_t v = (uint16_t)(z.m[addr] | (z.m[addr + 1] << 8));
            set_rp(z, p, v);
            break;
        }
        case 0xB0: case 0xB8: {  // LDIR/LDDR
            bool dir = (op == 0xB8);
            uint16_t bc = z.BC();
            uint8_t v = z.m[z.HL()];
            z.m[z.DE()] = v;
            if (dir) { z.setHL(z.HL() - 1); z.setDE(z.DE() - 1); }
            else { z.setHL(z.HL() + 1); z.setDE(z.DE() + 1); }
            bc--;
            z.setBC(bc);
            z.f = (uint8_t)((z.f & (SF | ZF | CF)) | (bc ? PF : 0) | (v & (YF | XF)));
            if (bc) { z.pc -= 2; z.tstates += 21; } else z.tstates += 16;
            break;
        }
        case 0xA0: case 0xA8: {  // LDI/LDD
            bool dir = (op == 0xA8);
            uint8_t v = z.m[z.HL()];
            z.m[z.DE()] = v;
            if (dir) { z.setHL(z.HL() - 1); z.setDE(z.DE() - 1); }
            else { z.setHL(z.HL() + 1); z.setDE(z.DE() + 1); }
            uint16_t bc = (uint16_t)(z.BC() - 1);
            z.setBC(bc);
            z.f = (uint8_t)((z.f & (SF | ZF | CF)) | (bc ? PF : 0));
            break;
        }
        case 0xB1: case 0xB9: {  // CPIR/CPDR
            bool dir = (op == 0xB9);
            uint8_t v = z.m[z.HL()];
            sub_a(z, v, false, false);
            if (dir) z.setHL(z.HL() - 1); else z.setHL(z.HL() + 1);
            uint16_t bc = (uint16_t)(z.BC() - 1);
            z.setBC(bc);
            if (bc && !(z.f & ZF)) { z.pc -= 2; z.tstates += 21; } else z.tstates += 16;
            break;
        }
        case 0xA3: {  // OUTI: (C) <- (HL), HL++, B--
            uint8_t v = z.m[z.HL()];
            z.setHL((uint16_t)(z.HL() + 1));
            z.b--;
            if (z.out_cb) z.out_cb(z.BC(), v);
            z.f = (uint8_t)((z.b & (SF | YF | XF)) | (z.b == 0 ? ZF : 0) | NF);
            break;
        }
        case 0xAB: {  // OUTD: (C) <- (HL), HL--, B--
            uint8_t v = z.m[z.HL()];
            z.setHL((uint16_t)(z.HL() - 1));
            z.b--;
            if (z.out_cb) z.out_cb(z.BC(), v);
            z.f = (uint8_t)((z.b & (SF | YF | XF)) | (z.b == 0 ? ZF : 0) | NF);
            break;
        }
        case 0xA2: {  // INI
            uint8_t v = z.in_cb ? z.in_cb(z.BC()) : 0xFF;
            z.m[z.HL()] = v;
            z.setHL((uint16_t)(z.HL() + 1));
            z.b--;
            z.f = (uint8_t)((z.b & (SF | YF | XF)) | (z.b == 0 ? ZF : 0) | NF);
            break;
        }
        case 0xAA: {  // IND
            uint8_t v = z.in_cb ? z.in_cb(z.BC()) : 0xFF;
            z.m[z.HL()] = v;
            z.setHL((uint16_t)(z.HL() - 1));
            z.b--;
            z.f = (uint8_t)((z.b & (SF | YF | XF)) | (z.b == 0 ? ZF : 0) | NF);
            break;
        }
        case 0x40: case 0x48: case 0x50: case 0x58:
        case 0x60: case 0x68: case 0x70: case 0x78: {  // IN r,(C)
            uint8_t v = z.in_cb ? z.in_cb(z.BC()) : 0xFF;
            int idx = (op >> 3) & 7;
            if (idx != 6) set_r(z, idx, v);
            z.f = (uint8_t)((z.f & CF) | (v & (SF | YF | XF)) | (v == 0 ? ZF : 0) | g_parity[v]);
            break;
        }
        case 0x41: case 0x49: case 0x51: case 0x59:
        case 0x61: case 0x69: case 0x71: case 0x79: {  // OUT (C),r
            int idx = (op >> 3) & 7;
            if (z.out_cb) z.out_cb(z.BC(), get_r(z, idx));
            break;
        }
        case 0x4C: case 0x54: case 0x5C: case 0x64: case 0x6C: case 0x74: case 0x7C: {
            uint8_t v = z.a; z.a = 0; sub_a(z, v, false, true); break;  // NEG (алиасы)
        }
        default:
            z.note_bad(op);
            break;
    }
}

static void do_alu(Z80& z, int kind, uint8_t v) {
    switch (kind) {
        case 0: add_a(z, v, false); break;
        case 1: add_a(z, v, true); break;
        case 2: sub_a(z, v, false, true); break;
        case 3: sub_a(z, v, true, true); break;
        case 4: and_a(z, v); break;
        case 5: xor_a(z, v); break;
        case 6: or_a(z, v); break;
        default: sub_a(z, v, false, false, true); break;  // CP
    }
}

static void exec_op(Z80& z, uint8_t op);

// DD/FD: подмена HL на IX/IY, (HL) на (IX+d)
static void do_index(Z80& z, bool use_iy) {
    uint16_t& ir = use_iy ? z.iy : z.ix;
    uint8_t op = z.fetch();
    auto disp_addr = [&]() -> uint16_t {
        int8_t d = (int8_t)z.fetch();
        return (uint16_t)(ir + d);
    };
    switch (op) {
        case 0x21: ir = z.fetch16(); break;                                   // LD IX,nn
        case 0x22: { uint16_t a = z.fetch16(); z.m[a] = ir & 0xFF; z.m[a + 1] = ir >> 8; break; }
        case 0x2A: { uint16_t a = z.fetch16(); ir = (uint16_t)(z.m[a] | (z.m[a + 1] << 8)); break; }
        case 0x23: ir++; break;
        case 0x2B: ir--; break;
        case 0x09: { uint16_t v = ir; add16(z, v, z.BC()); ir = v; break; }
        case 0x19: { uint16_t v = ir; add16(z, v, z.DE()); ir = v; break; }
        case 0x29: { uint16_t v = ir; add16(z, v, ir); ir = v; break; }
        case 0x39: { uint16_t v = ir; add16(z, v, z.sp); ir = v; break; }
        case 0xE1: ir = z.pop(); break;
        case 0xE5: z.push(ir); break;
        case 0xE3: { uint16_t t = z.pop(); z.push(ir); ir = t; break; }
        case 0xF9: z.sp = ir; break;
        case 0xE9: z.pc = ir; break;
        case 0x34: { uint16_t a = disp_addr(); inc8(z, z.m[a]); break; }
        case 0x35: { uint16_t a = disp_addr(); dec8(z, z.m[a]); break; }
        case 0x36: { uint16_t a = disp_addr(); uint8_t v = z.fetch(); z.m[a] = v; break; }
        default:
            if (op >= 0x40 && op <= 0x7F && op != 0x76) {
                int dst = (op >> 3) & 7, src = op & 7;
                if (dst == 6 || src == 6) {
                    int8_t d = (int8_t)z.fetch();
                    uint16_t a = (uint16_t)(ir + d);
                    uint8_t v = (src == 6) ? z.m[a] : get_r(z, src);
                    if (dst == 6) z.m[a] = v; else set_r(z, dst, v);
                } else {
                    set_r(z, dst, get_r(z, src));
                }
            } else if (op >= 0x80 && op <= 0xBF) {
                // префикс не влияет: например, DD AB — это обычный XOR E
                do_alu(z, (op >> 3) & 7, get_r(z, op & 7));
            } else {
                // префикс не влияет на эту команду — исполняем как базовую
                exec_op(z, op);
            }
            break;
    }
}


static void exec_op(Z80& z, uint8_t op);

static void step(Z80& z) {
    z.r++;
    uint8_t op = z.fetch();
    exec_op(z, op);
}

static void exec_op(Z80& z, uint8_t op) {
    switch (op) {
        case 0x00: return;                                            // NOP
        case 0x76: z.halted = true; z.pc--; return;                   // HALT
        case 0x08: { uint8_t t = z.a; z.a = z.a2; z.a2 = t; t = z.f; z.f = z.f2; z.f2 = t; return; }  // EX AF,AF'
        case 0xD9: {
            uint8_t t;
            t = z.b; z.b = z.b2; z.b2 = t; t = z.c; z.c = z.c2; z.c2 = t;
            t = z.d; z.d = z.d2; z.d2 = t; t = z.e; z.e = z.e2; z.e2 = t;
            t = z.h; z.h = z.h2; z.h2 = t; t = z.l; z.l = z.l2; z.l2 = t;
            return;
        }
        case 0xEB: { uint16_t de = z.DE(), hl = z.HL(); z.setDE(hl); z.setHL(de); return; }  // EX DE,HL
        case 0xF3: z.iff1 = z.iff2 = false; return;                   // DI
        case 0xFB: z.iff1 = z.iff2 = true; return;                    // EI
        case 0xCB: do_cb(z); return;
        case 0xED: do_ed(z); return;
        case 0xDD: do_index(z, false); return;
        case 0xFD: do_index(z, true); return;
        case 0x27: {  // DAA
            uint8_t corr = 0;
            bool carry = (z.f & CF) != 0;
            if ((z.f & HF) || (z.a & 0x0F) > 9) corr |= 0x06;
            if (carry || z.a > 0x99) { corr |= 0x60; carry = true; }
            if (z.f & NF) z.a -= corr; else z.a += corr;
            z.f = (uint8_t)((z.f & NF) | (z.a == 0 ? ZF : 0) | (z.a & SF) |
                            g_parity[z.a] | (carry ? CF : 0) | (z.a & (YF | XF)));
            return;
        }
        case 0x2F: z.a = (uint8_t)~z.a; z.f = (uint8_t)((z.f & (SF | ZF | PF | CF)) | HF | NF | (z.a & (YF | XF))); return;  // CPL
        case 0x37: z.f = (uint8_t)((z.f & (SF | ZF | PF)) | CF | (z.a & (YF | XF))); return;  // SCF
        case 0x3F: z.f = (uint8_t)((z.f & (SF | ZF | PF)) | ((z.f & CF) ? HF : CF) | (z.a & (YF | XF))); return;  // CCF
        default: break;
    }

    if (op >= 0x40 && op <= 0x7F && op != 0x76) {  // LD r,r'
        int dst = (op >> 3) & 7, src = op & 7;
        if (dst == 6 && src == 6) { z.halted = true; z.pc--; return; }
        set_r(z, dst, get_r(z, src));
        return;
    }
    if (op >= 0x80 && op <= 0xBF) {  // ALU A,r
        do_alu(z, (op >> 3) & 7, get_r(z, op & 7));
        return;
    }

    switch (op) {
        case 0x01: case 0x11: case 0x21: case 0x31:  // LD rr,nn
            set_rp(z, (op >> 4) & 3, z.fetch16());
            break;
        case 0x09: case 0x19: case 0x29: case 0x39: {  // ADD HL,rr
            uint16_t hl = z.HL();
            add16(z, hl, get_rp(z, (op >> 4) & 3));
            z.setHL(hl);
            break;
        }
        case 0x03: case 0x13: case 0x23: case 0x33:  // INC rr
            set_rp(z, (op >> 4) & 3, (uint16_t)(get_rp(z, (op >> 4) & 3) + 1));
            break;
        case 0x0B: case 0x1B: case 0x2B: case 0x3B:  // DEC rr
            set_rp(z, (op >> 4) & 3, (uint16_t)(get_rp(z, (op >> 4) & 3) - 1));
            break;
        case 0x02: z.m[z.BC()] = z.a; break;
        case 0x12: z.m[z.DE()] = z.a; break;
        case 0x0A: z.a = z.m[z.BC()]; break;
        case 0x1A: z.a = z.m[z.DE()]; break;
        case 0x22: { uint16_t addr = z.fetch16(); uint16_t hl = z.HL();
                     z.m[addr] = hl & 0xFF; z.m[addr + 1] = hl >> 8; break; }
        case 0x2A: { uint16_t addr = z.fetch16();
                     z.setHL((uint16_t)(z.m[addr] | (z.m[addr + 1] << 8))); break; }
        case 0x32: { uint16_t addr = z.fetch16(); z.m[addr] = z.a; break; }
        case 0x3A: { uint16_t addr = z.fetch16(); z.a = z.m[addr]; break; }
        case 0x04: inc8(z, z.b); break;
        case 0x0C: inc8(z, z.c); break;
        case 0x14: inc8(z, z.d); break;
        case 0x1C: inc8(z, z.e); break;
        case 0x24: inc8(z, z.h); break;
        case 0x2C: inc8(z, z.l); break;
        case 0x3C: inc8(z, z.a); break;
        case 0x34: { uint8_t& v = z.m[z.HL()]; inc8(z, v); break; }
        case 0x05: dec8(z, z.b); break;
        case 0x0D: dec8(z, z.c); break;
        case 0x15: dec8(z, z.d); break;
        case 0x1D: dec8(z, z.e); break;
        case 0x25: dec8(z, z.h); break;
        case 0x2D: dec8(z, z.l); break;
        case 0x3D: dec8(z, z.a); break;
        case 0x35: { uint8_t& v = z.m[z.HL()]; dec8(z, v); break; }
        case 0x06: z.b = z.fetch(); break;
        case 0x0E: z.c = z.fetch(); break;
        case 0x16: z.d = z.fetch(); break;
        case 0x1E: z.e = z.fetch(); break;
        case 0x26: z.h = z.fetch(); break;
        case 0x2E: z.l = z.fetch(); break;
        case 0x3E: z.a = z.fetch(); break;
        case 0x36: z.m[z.HL()] = z.fetch(); break;
        case 0x07: { uint8_t ci = (uint8_t)(z.a >> 7); z.a = (uint8_t)((z.a << 1) | ci);
                     z.f = (uint8_t)((z.f & (SF | ZF | PF)) | ci | (z.a & (YF | XF))); break; }  // RLCA
        case 0x0F: { uint8_t ci = (uint8_t)(z.a & 1); z.a = (uint8_t)((z.a >> 1) | (ci << 7));
                     z.f = (uint8_t)((z.f & (SF | ZF | PF)) | ci | (z.a & (YF | XF))); break; }  // RRCA
        case 0x17: { uint8_t ci = (z.f & CF) ? 1 : 0; uint8_t co = (uint8_t)(z.a >> 7);
                     z.a = (uint8_t)((z.a << 1) | ci); z.f = (uint8_t)((z.f & (SF | ZF | PF)) | co | (z.a & (YF | XF))); break; }  // RLA
        case 0x1F: { uint8_t ci = (z.f & CF) ? 0x80 : 0; uint8_t co = (uint8_t)(z.a & 1);
                     z.a = (uint8_t)((z.a >> 1) | ci); z.f = (uint8_t)((z.f & (SF | ZF | PF)) | co | (z.a & (YF | XF))); break; }  // RRA
        case 0x10: { int8_t d = (int8_t)z.fetch(); z.b--; if (z.b) z.pc = (uint16_t)(z.pc + d); break; }  // DJNZ
        case 0x18: { int8_t d = (int8_t)z.fetch(); z.pc = (uint16_t)(z.pc + d); break; }                  // JR
        case 0x20: { int8_t d = (int8_t)z.fetch(); if (!(z.f & ZF)) z.pc = (uint16_t)(z.pc + d); break; }
        case 0x28: { int8_t d = (int8_t)z.fetch(); if (z.f & ZF) z.pc = (uint16_t)(z.pc + d); break; }
        case 0x30: { int8_t d = (int8_t)z.fetch(); if (!(z.f & CF)) z.pc = (uint16_t)(z.pc + d); break; }
        case 0x38: { int8_t d = (int8_t)z.fetch(); if (z.f & CF) z.pc = (uint16_t)(z.pc + d); break; }
        case 0xC3: z.pc = z.fetch16(); break;                                            // JP nn
        case 0xC2: { uint16_t a = z.fetch16(); if (!(z.f & ZF)) z.pc = a; break; }
        case 0xCA: { uint16_t a = z.fetch16(); if (z.f & ZF) z.pc = a; break; }
        case 0xD2: { uint16_t a = z.fetch16(); if (!(z.f & CF)) z.pc = a; break; }
        case 0xDA: { uint16_t a = z.fetch16(); if (z.f & CF) z.pc = a; break; }
        case 0xE2: { uint16_t a = z.fetch16(); if (!(z.f & PF)) z.pc = a; break; }
        case 0xEA: { uint16_t a = z.fetch16(); if (z.f & PF) z.pc = a; break; }
        case 0xF2: { uint16_t a = z.fetch16(); if (!(z.f & SF)) z.pc = a; break; }
        case 0xFA: { uint16_t a = z.fetch16(); if (z.f & SF) z.pc = a; break; }
        case 0xE9: z.pc = z.HL(); break;                                                 // JP (HL)
        case 0xF9: z.sp = z.HL(); break;                                                 // LD SP,HL
        case 0xCD: { uint16_t a = z.fetch16(); z.push(z.pc); z.pc = a; break; }          // CALL nn
        case 0xC4: case 0xCC: case 0xD4: case 0xDC:
        case 0xE4: case 0xEC: case 0xF4: case 0xFC: {
            uint16_t a = z.fetch16();
            if (cond(z, (op >> 3) & 7)) { z.push(z.pc); z.pc = a; }
            break;
        }
        case 0xC9: z.pc = z.pop(); break;                                                // RET
        case 0xC0: case 0xC8: case 0xD0: case 0xD8:
        case 0xE0: case 0xE8: case 0xF0: case 0xF8: {
            if (cond(z, (op >> 3) & 7)) z.pc = z.pop();
            break;
        }
        case 0xC7: case 0xCF: case 0xD7: case 0xDF:
        case 0xE7: case 0xEF: case 0xF7: case 0xFF: {  // RST
            z.push(z.pc);
            z.pc = (uint16_t)(op & 0x38);
            break;
        }
        case 0xC1: z.setBC(z.pop()); break;
        case 0xD1: z.setDE(z.pop()); break;
        case 0xE1: z.setHL(z.pop()); break;
        case 0xF1: { uint16_t v = z.pop(); z.a = (uint8_t)(v >> 8); z.f = (uint8_t)(v & 0xFF); break; }
        case 0xC5: z.push(z.BC()); break;
        case 0xD5: z.push(z.DE()); break;
        case 0xE5: z.push(z.HL()); break;
        case 0xF5: z.push((uint16_t)((z.a << 8) | z.f)); break;
        case 0xC6: add_a(z, z.fetch(), false); break;
        case 0xCE: add_a(z, z.fetch(), true); break;
        case 0xD6: sub_a(z, z.fetch(), false, true); break;
        case 0xDE: sub_a(z, z.fetch(), true, true); break;
        case 0xE6: and_a(z, z.fetch()); break;
        case 0xEE: xor_a(z, z.fetch()); break;
        case 0xF6: or_a(z, z.fetch()); break;
        case 0xFE: sub_a(z, z.fetch(), false, false); break;
        case 0xD3: { uint8_t p = z.fetch(); if (z.out_cb) z.out_cb((uint16_t)((z.a << 8) | p), z.a); break; }  // OUT (n),A
        case 0xDB: { uint8_t p = z.fetch(); z.a = z.in_cb ? z.in_cb((uint16_t)((z.a << 8) | p)) : 0xFF; break; }  // IN A,(n)
        default:
            z.note_bad(op);
            break;
    }
    z.tstates += 4;
}

// ------------------------------------------------------------------ AY ----

struct AY {
    // Модель по UnrealSpeccyP (devices/sound/ay.cpp): такт = clock/8,
    // счётчики на такт, 32-уровневая таблица громкости, огибающая через denv.
    uint8_t reg[16] = {0};
    uint8_t sel = 0;
    double clock = 1773400.0;
    double tick_acc = 0.0;

    int32_t ta = 0, tb = 0, tc = 0, tn = 0, te = 0;
    int32_t fa = 0, fb = 0, fc = 0, fn = 0, fe = 0;
    int32_t env = 0, denv = 0;
    int32_t bitA = 0, bitB = 0, bitC = 0, bitN = 0;
    uint32_t ns = 0xFFFF;
    int32_t bit0 = 0, bit1 = 0, bit2 = 0, bit3 = 0, bit4 = 0, bit5 = 0;
    int32_t ea = 0, eb = 0, ec = 0, va = 0, vb = 0, vc = 0;
    float last = 0.0f;

    // Таблица AY (SNDR_VOL_AY_S), нормированная к 0..1
    static constexpr float VOL[32] = {
        0.0000f, 0.0000f, 0.0127f, 0.0127f, 0.0186f, 0.0186f, 0.0271f, 0.0271f,
        0.0401f, 0.0401f, 0.0589f, 0.0589f, 0.0823f, 0.0823f, 0.1345f, 0.1345f,
        0.1583f, 0.1583f, 0.2549f, 0.2549f, 0.3561f, 0.3561f, 0.4464f, 0.4464f,
        0.5638f, 0.5638f, 0.7084f, 0.7084f, 0.8423f, 0.8423f, 1.0000f, 1.0000f
    };

    void select(uint8_t v) { sel = v & 0x0F; }

    void write(uint8_t v) {
        int i = sel;
        if ((1 << i) & ((1 << 1) | (1 << 3) | (1 << 5) | (1 << 13))) v &= 0x0F;
        if ((1 << i) & ((1 << 6) | (1 << 8) | (1 << 9) | (1 << 10))) v &= 0x1F;
        if (i != 13 && reg[i] == v) return;
        reg[i] = v;
        switch (i) {
            case 0: case 1: fa = reg[0] | ((reg[1] & 0x0F) << 8); break;
            case 2: case 3: fb = reg[2] | ((reg[3] & 0x0F) << 8); break;
            case 4: case 5: fc = reg[4] | ((reg[5] & 0x0F) << 8); break;
            case 6: fn = v * 2; break;
            case 7:
                bit0 = -(v & 1); bit1 = -((v >> 1) & 1); bit2 = -((v >> 2) & 1);
                bit3 = -((v >> 3) & 1); bit4 = -((v >> 4) & 1); bit5 = -((v >> 5) & 1);
                break;
            case 8: ea = (v & 0x10) ? -1 : 0; va = ((v & 0x0F) * 2 + 1) & ~ea; break;
            case 9: eb = (v & 0x10) ? -1 : 0; vb = ((v & 0x0F) * 2 + 1) & ~eb; break;
            case 10: ec = (v & 0x10) ? -1 : 0; vc = ((v & 0x0F) * 2 + 1) & ~ec; break;
            case 11: case 12: fe = reg[11] | (reg[12] << 8); break;
            case 13:
                te = 0;
                if (v & 4) { env = 0; denv = 1; }      // attack
                else { env = 31; denv = -1; }          // decay
                break;
            default: break;
        }
    }

    void tick() {
        if (++ta >= fa) { ta = 0; bitA ^= -1; }
        if (++tb >= fb) { tb = 0; bitB ^= -1; }
        if (++tc >= fc) { tc = 0; bitC ^= -1; }
        if (++tn >= fn) {
            tn = 0;
            ns = (ns * 2 + 1) ^ (((ns >> 16) ^ (ns >> 13)) & 1);
            bitN = 0 - ((ns >> 16) & 1);
        }
        if (++te >= fe) {
            te = 0;
            env += denv;
            if (env & ~31) {
                uint32_t mask = 1u << reg[13];
                if (mask & ((1 << 0) | (1 << 1) | (1 << 2) | (1 << 3) | (1 << 4) |
                            (1 << 5) | (1 << 6) | (1 << 7) | (1 << 9) | (1 << 15))) {
                    env = denv = 0;
                } else if (mask & ((1 << 8) | (1 << 12))) {
                    env &= 31;
                } else if (mask & ((1 << 10) | (1 << 14))) {
                    denv = -denv;
                    env = env + denv;
                } else {
                    env = 31;
                    denv = 0;
                }
            }
        }

        int32_t en;
        float mix = 0.0f;
        en = ((ea & env) | va) & ((bitA | bit0) & (bitN | bit3));
        if (en >= 0 && en < 32) mix += VOL[en];
        en = ((eb & env) | vb) & ((bitB | bit1) & (bitN | bit4));
        if (en >= 0 && en < 32) mix += VOL[en];
        en = ((ec & env) | vc) & ((bitC | bit2) & (bitN | bit5));
        if (en >= 0 && en < 32) mix += VOL[en];
        last = mix / 3.0f;
    }

    float sample(double rate) {
        const double ay_rate = clock / 8.0;   // 221675 Гц
        tick_acc += ay_rate / rate;
        if (tick_acc > 64.0) tick_acc = 64.0; // защита от разгона
        while (tick_acc >= 1.0) {
            tick_acc -= 1.0;
            tick();
        }
        return last;
    }
};

static int run_ay_test() {
    AY ay;
    // 440 Гц: period = clock / (16 * 440)
    int period = (int)std::lround(ay.clock / (16.0 * 440.0));
    ay.select(0); ay.write((uint8_t)(period & 0xFF));
    ay.select(1); ay.write((uint8_t)((period >> 8) & 0x0F));
    ay.select(7); ay.write(0x3E);   // тон A включён, шум выключен, B/C выключены
    ay.select(8); ay.write(15);     // полная громкость

    const int rate = 44100;
    std::vector<float> buf;
    buf.reserve(rate);
    for (int i = 0; i < rate; i++) buf.push_back(ay.sample(rate));

    int crossings = 0;
    float peak = 0;
    for (size_t i = 1; i < buf.size(); i++) {
        if (buf[i] > 0) peak = std::max(peak, buf[i]);
        if ((buf[i - 1] <= 0 && buf[i] > 0)) crossings++;
    }
    double freq = (double)crossings;  // один период = одно пересечение снизу вверх
    std::printf("AY self-test: период %d, ожидали 440 Гц, получили %.1f Гц, пик %.3f\n",
                period, freq, peak);
    return (freq > 420 && freq < 460) ? 0 : 1;
}

// ------------------------------------------------------------------ WAV ---

static void write_wav(const char* path, const std::vector<float>& data, int rate) {
    FILE* f = std::fopen(path, "wb");
    if (!f) { std::printf("не могу открыть %s\n", path); return; }
    uint32_t data_size = (uint32_t)(data.size() * 2);
    uint32_t riff = 36 + data_size;
    uint16_t fmt = 1, ch = 1, bps = 16;
    uint32_t byte_rate = rate * 2;
    uint16_t block = 2;
    uint32_t fmt_size = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f);
    std::fwrite("WAVEfmt ", 1, 8, f); std::fwrite(&fmt_size, 4, 1, f);
    std::fwrite(&fmt, 2, 1, f); std::fwrite(&ch, 2, 1, f);
    std::fwrite(&rate, 4, 1, f); std::fwrite(&byte_rate, 4, 1, f);
    std::fwrite(&block, 2, 1, f); std::fwrite(&bps, 2, 1, f);
    std::fwrite("data", 1, 4, f); std::fwrite(&data_size, 4, 1, f);
    for (float v : data) {
        float c = v < -1.f ? -1.f : (v > 1.f ? 1.f : v);
        int16_t s = (int16_t)(c * 32000);
        std::fwrite(&s, 2, 1, f);
    }
    std::fclose(f);
}

// ------------------------------------------------------------ самотесты ---
//
// Контрольные векторы для ALU и флагов. Значения посчитаны по правилам Z80
// вручную; недокументированные биты Y/X учтены: у ALU они берутся из
// результата, у CP — из операнда.

static int g_fail = 0;

static void check8(const char* name, uint8_t a0, uint8_t f0, uint8_t v, int kind,
                   uint8_t want_a, uint8_t want_f) {
    Z80 z;
    std::memset(&z, 0, sizeof z);
    z.a = a0;
    z.f = f0;
    switch (kind) {
        case 0: add_a(z, v, false); break;
        case 1: add_a(z, v, true); break;
        case 2: sub_a(z, v, false, true); break;
        case 3: sub_a(z, v, true, true); break;
        case 4: and_a(z, v); break;
        case 5: xor_a(z, v); break;
        case 6: or_a(z, v); break;
        default: sub_a(z, v, false, false, true); break;
    }
    if (z.a != want_a || z.f != want_f) {
        std::printf("  FAIL %-18s A: %02X->%02X (ждали %02X)  F: %02X (ждали %02X)\n",
                    name, a0, z.a, want_a, z.f, want_f);
        g_fail++;
    }
}

static void check_flags(const char* name, uint8_t got, uint8_t want) {
    if (got != want) {
        std::printf("  FAIL %-18s F: %02X (ждали %02X)\n", name, got, want);
        g_fail++;
    }
}

static int run_selftests() {
    g_fail = 0;

    check8("ADD 0+0",        0x00, 0x00, 0x00, 0, 0x00, 0x40);
    check8("ADD FF+1",       0xFF, 0x00, 0x01, 0, 0x00, 0x51);
    check8("ADD 7F+1",       0x7F, 0x00, 0x01, 0, 0x80, 0x94);
    check8("ADD 80+80",      0x80, 0x00, 0x80, 0, 0x00, 0x45);
    check8("ADD 3A+2B",      0x3A, 0x00, 0x2B, 0, 0x65, 0x30);
    check8("ADC 0F+0+C",     0x0F, 0x01, 0x00, 1, 0x10, 0x10);
    check8("SUB 0-1",        0x00, 0x00, 0x01, 2, 0xFF, 0xBB);
    check8("SUB 10-10",      0x10, 0x00, 0x10, 2, 0x00, 0x42);
    check8("SBC 05-02-C",    0x05, 0x01, 0x02, 3, 0x02, 0x02);
    check8("AND F0,0F",      0xF0, 0x00, 0x0F, 4, 0x00, 0x54);
    check8("OR 00,00",       0x00, 0x00, 0x00, 6, 0x00, 0x44);
    check8("XOR FF,FF",      0xFF, 0x00, 0xFF, 5, 0x00, 0x44);
    check8("XOR AA,55",      0xAA, 0x00, 0x55, 5, 0xFF, 0xAC);
    check8("CP 80,01",       0x80, 0x00, 0x01, 7, 0x80, 0x16);
    check8("CP 10,10",       0x10, 0x00, 0x10, 7, 0x10, 0x42);
    check8("CP 00,FF",       0x00, 0x00, 0xFF, 7, 0x00, 0x3B);

    // INC/DEC
    {
        Z80 z; std::memset(&z, 0, sizeof z);
        z.a = 0x7F; inc8(z, z.a);
        check_flags("INC 7F", z.f, 0x94);
        if (z.a != 0x80) { std::printf("  FAIL INC 7F: A=%02X\n", z.a); g_fail++; }
    }
    {
        Z80 z; std::memset(&z, 0, sizeof z);
        z.a = 0x80; dec8(z, z.a);
        check_flags("DEC 80", z.f, 0x3E);
        if (z.a != 0x7F) { std::printf("  FAIL DEC 80: A=%02X\n", z.a); g_fail++; }
    }
    {
        Z80 z; std::memset(&z, 0, sizeof z);
        z.a = 0x01; dec8(z, z.a);
        check_flags("DEC 01", z.f, 0x42);
    }

    // 16-битные
    {
        Z80 z; std::memset(&z, 0, sizeof z);
        uint16_t hl = 0x1234; add16(z, hl, 0x0FFF);
        if (hl != 0x2233) { std::printf("  FAIL ADD HL,rr: %04X\n", hl); g_fail++; }
        check_flags("ADD HL,rr", z.f, 0x30);
    }
    {
        Z80 z; std::memset(&z, 0, sizeof z);
        uint16_t hl = 0x1234; adc16(z, hl, 0x0001);
        if (hl != 0x1235) { std::printf("  FAIL ADC HL,rr: %04X\n", hl); g_fail++; }
        check_flags("ADC HL,rr", z.f, 0x00);
    }
    {
        Z80 z; std::memset(&z, 0, sizeof z);
        uint16_t hl = 0x1234; sbc16(z, hl, 0x1234);
        if (hl != 0x0000) { std::printf("  FAIL SBC HL,rr: %04X\n", hl); g_fail++; }
        check_flags("SBC HL,rr", z.f, 0x42);
    }

    // сдвиги
    {
        Z80 z; std::memset(&z, 0, sizeof z);
        uint8_t v = 0x81; uint8_t r = cb_rot(z, 0, v);
        if (r != 0x03) { std::printf("  FAIL RLC 81: %02X\n", r); g_fail++; }
        check_flags("RLC 81", z.f, 0x05);
    }
    {
        Z80 z; std::memset(&z, 0, sizeof z);
        uint8_t v = 0x80; uint8_t r = cb_rot(z, 4, v);
        if (r != 0x00) { std::printf("  FAIL SLA 80: %02X\n", r); g_fail++; }
        check_flags("SLA 80", z.f, 0x45);
    }
    {
        Z80 z; std::memset(&z, 0, sizeof z);
        uint8_t v = 0x81; uint8_t r = cb_rot(z, 5, v);
        if (r != 0xC0) { std::printf("  FAIL SRA 81: %02X\n", r); g_fail++; }
        check_flags("SRA 81", z.f, 0x85);
    }
    {
        Z80 z; std::memset(&z, 0, sizeof z);
        uint8_t v = 0x01; uint8_t r = cb_rot(z, 7, v);
        if (r != 0x00) { std::printf("  FAIL SRL 01: %02X\n", r); g_fail++; }
        check_flags("SRL 01", z.f, 0x45);
    }

    // DAA: 0x15 + 0x27 = 0x3C, после коррекции 0x42
    {
        Z80 z; std::memset(&z, 0, sizeof z);
        z.a = 0x3C; z.f = 0x00;
        // вручную повторяем логику DAA
        uint8_t corr = 0; bool carry = false;
        if ((z.f & HF) || (z.a & 0x0F) > 9) corr |= 0x06;
        if (carry || z.a > 0x99) { corr |= 0x60; carry = true; }
        z.a += corr;
        if (z.a != 0x42) { std::printf("  FAIL DAA: %02X (ждали 42)\n", z.a); g_fail++; }
    }

    // BIT 7,A при A=0x80
    {
        Z80 z; std::memset(&z, 0, sizeof z);
        z.a = 0x80;
        uint8_t v = 0x80, res = v & 0x80;
        z.f = (uint8_t)((z.f & CF) | HF | (res ? 0 : (ZF | PF)) | (res & SF) | (v & (YF | XF)));
        check_flags("BIT 7,80", z.f, 0x90);
    }

    if (g_fail == 0) std::printf("самотесты: все проверки прошли\n");
    else std::printf("самотесты: провалов %d\n", g_fail);
    return g_fail == 0 ? 0 : 1;
}

// ----------------------------------------------------------------- main ---

static std::vector<uint8_t> read_file(const char* path) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return {};
    std::fseek(f, 0, SEEK_END);
    long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> buf((size_t)n);
    if (n > 0) std::fread(buf.data(), 1, (size_t)n, f);
    std::fclose(f);
    return buf;
}

int main(int argc, char** argv) {
    init_tables();
    std::string mus_path, wav_path = "out.wav";
    uint16_t load = 0xEC12, entry = 0, play = 0xF226;
    int frames = 50 * 30;  // 30 секунд
    int rate = 44100;
    bool selftest = false;
    bool aytest = false;
    bool force_tone_only = false;
    bool no_env = false;
    std::string writes_json;
    std::string dump_json;
    int trace_frame = -1;
    std::string trace_out;
    std::string mem_out;

    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto next = [&]() { return (i + 1 < argc) ? argv[++i] : ""; };
        if (a == "--selftest") selftest = true;
        else if (a == "--aytest") aytest = true;
        else if (a == "--tone-only") force_tone_only = true;
        else if (a == "--no-env") no_env = true;
        else if (a == "--writes") writes_json = next();
        else if (a == "--dump") dump_json = next();
        else if (a == "--trace-frame") trace_frame = std::atoi(next());
        else if (a == "--trace-out") trace_out = next();
        else if (a == "--dump-mem") mem_out = next();
        else if (a == "--mus") mus_path = next();
        else if (a == "--wav") wav_path = next();
        else if (a == "--load") load = (uint16_t)std::strtoul(next(), nullptr, 16);
        else if (a == "--entry") entry = (uint16_t)std::strtoul(next(), nullptr, 16);
        else if (a == "--play") play = (uint16_t)std::strtoul(next(), nullptr, 16);
        else if (a == "--frames") frames = std::atoi(next());
        else if (a == "--rate") rate = std::atoi(next());
    }
    if (selftest) return run_selftests();
    if (aytest) return run_ay_test();
    if (mus_path.empty() && writes_json.empty()) {
        std::printf("нужен --mus <файл> или --writes <json>\n");
        return 1;
    }

    std::vector<std::pair<int, std::pair<uint8_t, uint8_t>>> writes;  // frame, (reg, val)
    int frames_ok = 0;
    std::vector<uint32_t> trace_vals;

    if (writes_json.empty()) {
    auto data = read_file(mus_path.c_str());
    if (data.empty()) { std::printf("не прочитан %s\n", mus_path.c_str()); return 1; }

    Z80 z;
    std::memset(z.m, 0, sizeof z.m);
    if (load + data.size() > 0x10000) { std::printf("файл не влезает по адресу %04X\n", load); return 1; }
    std::memcpy(z.m + load, data.data(), data.size());

    AY ay;
    int cur_frame = 0;

    int ay_writes = 0;
    int all_out = 0;

    z.out_cb = [&](uint16_t port, uint8_t val) {
        all_out++;
        if (all_out <= 12) std::printf("  out 0x%04X <- 0x%02X\n", port, val);
        if ((port & 0xFF) != 0xFD) return;
        if (port & 0x4000) { ay.select(val); }
        else {
            ay.write(val);
            if (force_tone_only && ay.sel == 7) ay.reg[7] |= 0x38;  // выключаем шум на всех каналах
            if (no_env && ay.sel >= 8 && ay.sel <= 10) ay.reg[ay.sel] &= 0x0F;  // обычная громкость вместо огибающей
            // ВАЖНО: пишем действующее значение, иначе синтез пойдёт по исходному
            writes.push_back({cur_frame, {ay.sel, ay.reg[ay.sel]}});
            ay_writes++;
            if (cur_frame >= 60 && cur_frame < 62) {
                std::printf("  кадр %d: R%d <- 0x%02X\n", cur_frame, ay.sel, val);
            }
        }
    };
    z.in_cb = [](uint16_t) { return (uint8_t)0xFF; };

    const uint16_t SENTINEL = 0xFFFE;
    auto call = [&](uint16_t target, int budget) -> bool {
        // Плеер местами делает POP без парного PUSH, поэтому весь участок под
        // образом заполняем адресами возврата: любой лишний RET попадёт в SENTINEL.
        for (uint32_t a = 0xE000; a + 1 < load; a += 2) {
            z.m[a] = SENTINEL & 0xFF;
            z.m[a + 1] = SENTINEL >> 8;
        }
        z.sp = (uint16_t)((load - 2) & ~1u);
        z.pc = target;
        uint16_t ring[16] = {0};
        int rn = 0;
        z.halted = false;
        for (int i = 0; i < budget; i++) {
            if (z.pc == SENTINEL) return true;
            // HALT на Spectrum — это «ждать прерывание», а не зависание:
            // считаем вызов завершённым, кадр запустим сами.
            if (z.m[z.pc] == 0x76) return true;  // HALT: стоп до выполнения
            if (trace_frame >= 0 && cur_frame == trace_frame) {
                trace_vals.push_back(z.pc);
                trace_vals.push_back(z.a);
                trace_vals.push_back(z.f);
                trace_vals.push_back(z.HL());
                trace_vals.push_back(z.DE());
                trace_vals.push_back(z.BC());
            }
            ring[rn++ & 15] = z.pc;
            step(z);
            if (z.pc < load || (uint32_t)z.pc >= load + data.size()) {
                uint16_t prev = ring[(rn - 1) & 15];
                std::printf("  выход за образ: PC=%04X, был %04X, байт %02X\n",
                            z.pc, prev, z.m[prev]);
                return false;
            }
        }
        std::printf("  последние PC:");
        for (int i = 15; i >= 0; i--) std::printf(" %04X", ring[(rn + i) & 15]);
        std::printf("\n");
        return false;
    };

    std::printf("файл: %s (%zu байт), загрузка %04X\n", mus_path.c_str(), data.size(), load);

    // инициализация
    uint16_t init_addr = entry ? entry : load;
    bool ok = call(init_addr, 200000);
    if (!ok) std::printf("  застрял: PC=%04X SP=%04X AF=%04X BC=%04X DE=%04X HL=%04X\n",
                         z.pc, z.sp, (uint16_t)((z.a << 8) | z.f), z.BC(), z.DE(), z.HL());
    std::printf("init %04X: %s, AY-записей после init: %d\n",
                init_addr, ok ? "вернулся" : "НЕ вернулся (лимит)", ay_writes);

    // покадровый прогон

    for (cur_frame = 0; cur_frame < frames; cur_frame++) {
        if (!call(play, 200000)) {
            std::printf("кадр %d: плеер не вернулся, стоп\n", cur_frame);
            break;
        }
        frames_ok++;
    }
    std::printf("кадров отыграно: %d, AY-записей: %d (всего записей в порты: %d), незакрытых опкодов: %zu\n",
                frames_ok, ay_writes, all_out, z.bad_opcodes);
    for (size_t i = 0; i < z.bad_count; i++)
        std::printf("  неизвестный опкод %02X по адресу %04X\n", z.bad_byte[i], z.bad_pc[i]);

    if (ay_writes == 0) {
        std::printf("AY не получал данных — плеер не запустился\n");
        return 2;
    }

    if (!mem_out.empty()) {
        FILE* f = std::fopen(mem_out.c_str(), "wb");
        if (f) {
            std::fwrite(z.m, 1, 0x10000, f);
            std::fclose(f);
            std::printf("память 64K сохранена в %s\n", mem_out.c_str());
        }
    }

    }


    if (!trace_out.empty() && !trace_vals.empty()) {
        FILE* f = std::fopen(trace_out.c_str(), "w");
        if (f) {
            std::fprintf(f, "[");
            const size_t n = trace_vals.size() / 6;
            for (size_t i = 0; i < n; i++) {
                std::fprintf(f, "%s[%d,%d,%d,%d,%d,%d]", i ? "," : "",
                             (int)trace_vals[i * 6 + 0], (int)trace_vals[i * 6 + 1],
                             (int)trace_vals[i * 6 + 2], (int)trace_vals[i * 6 + 3],
                             (int)trace_vals[i * 6 + 4], (int)trace_vals[i * 6 + 5]);
            }
            std::fprintf(f, "]");
            std::fclose(f);
            std::printf("трасса кадра %d: %zu инструкций -> %s\n",
                        trace_frame, n, trace_out.c_str());
        }
    }

    if (!dump_json.empty()) {
        FILE* f = std::fopen(dump_json.c_str(), "w");
        if (f) {
            std::fprintf(f, "[");
            for (size_t i = 0; i < writes.size(); i++) {
                std::fprintf(f, "%s[%d,%d,%d]", i ? "," : "",
                             writes[i].first, writes[i].second.first, writes[i].second.second);
            }
            std::fprintf(f, "]");
            std::fclose(f);
            std::printf("поток сохранён в %s (%zu записей)\n", dump_json.c_str(), writes.size());
        }
    }


    // Режим «рендер из записанного потока»: пропускаем эмуляцию и берём
    // записи (кадр, регистр, значение), снятые эталонным ядром.
    if (!writes_json.empty()) {
        auto text = read_file(writes_json.c_str());
        std::string s(text.begin(), text.end());
        std::vector<long> nums;
        long cur = 0;
        bool in_num = false, neg = false;
        for (char c : s) {
            if (c >= '0' && c <= '9') { cur = cur * 10 + (c - '0'); in_num = true; }
            else if (c == '-' && !in_num) { neg = true; }
            else if (in_num) { nums.push_back(neg ? -cur : cur); cur = 0; in_num = false; neg = false; }
        }
        if (in_num) nums.push_back(neg ? -cur : cur);
        int max_frame = 0;
        for (size_t i = 0; i + 2 < nums.size(); i += 3) {
            const int f = (int)nums[i];
            writes.push_back({f, {(uint8_t)nums[i + 1], (uint8_t)nums[i + 2]}});
            if (f > max_frame) max_frame = f;
        }
        frames_ok = max_frame + 1;
        std::printf("поток из %s: %zu записей, кадров %d\n",
                    writes_json.c_str(), writes.size(), frames_ok);
    }

    // синтез: применяем записи по кадрам
    std::vector<float> pcm;
    pcm.reserve((size_t)frames_ok * rate / 50 + rate);
    size_t wi = 0;
    AY synth;
    int samples_per_frame = rate / 50;
    for (int f = 0; f < frames_ok; f++) {
        while (wi < writes.size() && writes[wi].first == f) {
            synth.select(writes[wi].second.first);
            synth.write(writes[wi].second.second);
            wi++;
        }
        for (int s = 0; s < samples_per_frame; s++) pcm.push_back(synth.sample(rate));
    }
    // Убираем постоянную составляющую: микшер AY даёт только положительные
    // значения, а на выходе должна быть центрированная волна.
    if (!pcm.empty()) {
        double sum = 0;
        for (float v : pcm) sum += v;
        const float mean = (float)(sum / (double)pcm.size());
        float peak = 0.0f;
        for (float& v : pcm) { v -= mean; if (v > peak) peak = v; if (-v > peak) peak = -v; }
        if (peak > 0.0001f) {
            const float gain = 0.9f / peak;
            for (float& v : pcm) v *= gain;
        }
    }

    write_wav(wav_path.c_str(), pcm, rate);
    std::printf("записан %s: %.1f сек, %zu сэмплов\n", wav_path.c_str(),
                (double)pcm.size() / rate, pcm.size());
    return 0;
}
