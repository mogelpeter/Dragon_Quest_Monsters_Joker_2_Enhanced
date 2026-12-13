/* One instruction at a time, for code that has no lifted block: code the game builds or changes while running, and anything the lifter did
   not find. Built twice like the lifted code (with -DCPU7 for the ARM7). Same rules as tools/armlift/src/lift.rs: Thumb instructions run
   through their ARM equivalent; LDR / LDM / POP to pc change the state on the ARM9 only, data processing never. GPL-3.0-or-later. */
#include "arm_rt.h"

#ifdef CPU7
#define rt_interp a7_interp
#define V4 1
#else
#define V4 0
#endif

typedef struct { Cpu *c; uint32_t addr, next; int thumb; } St;

static uint32_t reg(const St *s, uint32_t r) { return r == 15 ? s->addr + (s->thumb ? 4 : 8) : s->c->r[r]; }
static uint32_t stay(const St *s, uint32_t v) { return s->thumb ? v | 1u : v & ~3u; }
static uint32_t loaded(const St *s, uint32_t v) { return V4 ? stay(s, v) : v; }
static uint32_t spsr_state(Cpu *c, uint32_t v) { return (c->cpsr_ctl & 0x20u) ? v | 1u : v & ~3u; }

static int cond_ok(const Cpu *c, uint32_t cc) {
    switch (cc) {
    case 0: return c->z; case 1: return !c->z; case 2: return c->cf; case 3: return !c->cf;
    case 4: return c->n; case 5: return !c->n; case 6: return c->vf; case 7: return !c->vf;
    case 8: return c->cf && !c->z; case 9: return !c->cf || c->z;
    case 10: return c->n == c->vf; case 11: return c->n != c->vf;
    case 12: return !c->z && c->n == c->vf; case 13: return c->z || c->n != c->vf;
    default: return 1;
    }
}
static void nz(Cpu *c, uint32_t r) { c->n = r >> 31; c->z = r == 0; }

static uint32_t undefined(St *s, uint32_t w) { return rt_undefined(s->c, s->addr, w); }

static uint32_t data_proc(St *s, uint32_t w) {
    Cpu *c = s->c;
    uint32_t op = (w >> 21) & 15, rn = (w >> 16) & 15, rd = (w >> 12) & 15, b, sc = c->cf;
    int S = (w >> 20) & 1, imm = (w >> 25) & 1, byreg = !imm && (w & 0x10);
    uint32_t a = byreg && rn == 15 ? s->addr + 12 : reg(s, rn);
    if (imm) {
        uint32_t rot = ((w >> 8) & 15) * 2, v = w & 0xFF;
        b = rot ? (v >> rot) | (v << (32 - rot)) : v;
        if (rot) sc = b >> 31;
    } else {
        uint32_t m = w & 15, v = byreg && m == 15 ? s->addr + 12 : reg(s, m), ty = (w >> 5) & 3;
        if (byreg) {
            uint32_t n = c->r[(w >> 8) & 15] & 0xFF;
            b = rt_shv((int)ty, v, n, c->cf); sc = rt_shc((int)ty, v, n, c->cf);
        } else {
            uint32_t n = (w >> 7) & 31;
            if (n == 0 && ty == 3) { b = ((uint32_t)c->cf << 31) | (v >> 1); sc = v & 1; }      /* RRX */
            else {
                if (n == 0 && ty) n = 32;                                                       /* LSR / ASR #32 */
                b = rt_shv((int)ty, v, n, c->cf); sc = rt_shc((int)ty, v, n, c->cf);
            }
        }
    }
    uint32_t r = 0, cin = c->cf;
    switch (op) {
    case 0: case 8: r = a & b; if (S) { nz(c, r); c->cf = (uint8_t)sc; } break;
    case 1: case 9: r = a ^ b; if (S) { nz(c, r); c->cf = (uint8_t)sc; } break;
    case 2: case 10: if (S) SUB_F(r, a, b, 1u); else r = a - b; break;
    case 3: if (S) SUB_F(r, b, a, 1u); else r = b - a; break;
    case 4: case 11: if (S) ADD_F(r, a, b, 0u); else r = a + b; break;
    case 5: if (S) ADD_F(r, a, b, cin); else r = a + b + cin; break;
    case 6: if (S) SUB_F(r, a, b, cin); else r = a - b - 1u + cin; break;
    case 7: if (S) SUB_F(r, b, a, cin); else r = b - a - 1u + cin; break;
    case 12: r = a | b; if (S) { nz(c, r); c->cf = (uint8_t)sc; } break;
    case 13: r = b; if (S) { nz(c, r); c->cf = (uint8_t)sc; } break;
    case 14: r = a & ~b; if (S) { nz(c, r); c->cf = (uint8_t)sc; } break;
    default: r = ~b; if (S) { nz(c, r); c->cf = (uint8_t)sc; } break;
    }
    if (op >= 8 && op <= 11) return s->next;
    if (rd == 15) {
        if (S) { rt_cpsr_from_spsr(c); return spsr_state(c, r); }
        return stay(s, r);
    }
    c->r[rd] = r;
    return s->next;
}

static uint32_t misc(St *s, uint32_t w) {
    Cpu *c = s->c;
    uint32_t rd = (w >> 12) & 15, rm = w & 15;
    if ((w & 0x0FFFFFF0) == 0x012FFF10) return reg(s, rm);                                       /* BX */
    if (!V4 && (w & 0x0FFFFFF0) == 0x012FFF30) { uint32_t t = reg(s, rm); c->r[14] = s->next; return t; }      /* BLX */
    if (!V4 && (w & 0x0FFF0FF0) == 0x016F0F10) { c->r[rd] = rt_clz(reg(s, rm)); return s->next; }
    if (!V4 && (w & 0x0F900FF0) == 0x01000050) {                                                  /* QADD ... */
        uint32_t m = reg(s, rm), n = reg(s, (w >> 16) & 15);
        switch ((w >> 21) & 3) { case 0: c->r[rd] = rt_qadd(c, m, n); break; case 1: c->r[rd] = rt_qsub(c, m, n); break; case 2: c->r[rd] = rt_qdadd(c, m, n); break; default: c->r[rd] = rt_qdsub(c, m, n); }
        return s->next;
    }
    if (!V4 && (w & 0x0F900090) == 0x01000080) {                                                  /* DSP multiplies */
        uint32_t op = (w >> 21) & 3, hi = (w >> 16) & 15, lo = (w >> 12) & 15, x = (w >> 5) & 1, y = (w >> 6) & 1;
        uint32_t m = reg(s, rm), n = reg(s, (w >> 8) & 15);
        int32_t hm = x ? (int32_t)m >> 16 : (int16_t)m, hn = y ? (int32_t)n >> 16 : (int16_t)n;
        if (op == 0) c->r[hi] = rt_add_q(c, (uint32_t)(hm * hn), reg(s, lo));
        else if (op == 1) { uint32_t p = (uint32_t)(((int64_t)(int32_t)m * hn) >> 16); c->r[hi] = x ? p : rt_add_q(c, p, reg(s, lo)); }
        else if (op == 2) { uint64_t a = ((uint64_t)c->r[hi] << 32) | c->r[lo]; a += (uint64_t)((int64_t)hm * hn); c->r[lo] = (uint32_t)a; c->r[hi] = (uint32_t)(a >> 32); }
        else c->r[hi] = (uint32_t)(hm * hn);
        return s->next;
    }
    if ((w & 0x0FBF0FFF) == 0x010F0000) { c->r[rd] = (w & (1u << 22)) ? rt_spsr_get(c) : rt_cpsr_get(c); return s->next; }
    if ((w & 0x0FB0FFF0) == 0x0120F000) { if (w & (1u << 22)) rt_spsr_set(c, reg(s, rm), (w >> 16) & 15); else rt_cpsr_set(c, reg(s, rm), (w >> 16) & 15); return s->next; }
    return undefined(s, w);
}

static uint32_t multiply(St *s, uint32_t w) {
    Cpu *c = s->c;
    uint32_t hi = (w >> 16) & 15, lo = (w >> 12) & 15, rs = (w >> 8) & 15, rm = w & 15;
    int S = (w >> 20) & 1;
    if ((w & 0x0FC000F0) == 0x00000090) {
        uint32_t r = reg(s, rm) * reg(s, rs) + ((w & (1u << 21)) ? reg(s, lo) : 0);
        c->r[hi] = r; if (S) nz(c, r);
    } else if ((w & 0x0F8000F0) == 0x00800090) {
        uint32_t m = reg(s, rm), n = reg(s, rs);
        uint64_t p = (w & (1u << 22)) ? (uint64_t)((int64_t)(int32_t)m * (int64_t)(int32_t)n) : (uint64_t)m * n;
        if (w & (1u << 21)) p += ((uint64_t)c->r[hi] << 32) | c->r[lo];
        c->r[lo] = (uint32_t)p; c->r[hi] = (uint32_t)(p >> 32);
        if (S) { c->n = c->r[hi] >> 31; c->z = (c->r[hi] | c->r[lo]) == 0; }
    } else if ((w & 0x0FB00FF0) == 0x01000090) {                                                  /* SWP / SWPB */
        uint32_t a = reg(s, hi), v = reg(s, rm), t;
        if (w & (1u << 22)) { t = RD8(a); WR8(a, (uint8_t)v); } else { t = rt_rd32_rot(c, a); WR32(a & ~3u, v); }
        c->r[lo] = t;
    } else return undefined(s, w);
    return s->next;
}

static uint32_t single_transfer(St *s, uint32_t w) {
    Cpu *c = s->c;
    int P = (w >> 24) & 1, U = (w >> 23) & 1, B = (w >> 22) & 1, W = (w >> 21) & 1, L = (w >> 20) & 1;
    uint32_t rn = (w >> 16) & 15, rd = (w >> 12) & 15, off = w & 0xFFF;
    if (w & (1u << 25)) {
        uint32_t v = reg(s, w & 15), ty = (w >> 5) & 3, n = (w >> 7) & 31;
        if (n == 0 && ty == 3) off = ((uint32_t)c->cf << 31) | (v >> 1);
        else { if (n == 0 && ty) n = 32; off = rt_shv((int)ty, v, n, c->cf); }
    }
    uint32_t base = reg(s, rn), ea = U ? base + off : base - off, a = P ? ea : base, v = 0;
    if (L) v = B ? RD8(a) : rt_rd32_rot(c, a);
    else { uint32_t x = rd == 15 ? s->addr + 8 : c->r[rd]; if (B) WR8(a, (uint8_t)x); else WR32(a & ~3u, x); }
    if ((!P || W) && rn != 15) c->r[rn] = ea;
    if (L) { if (rd == 15) return loaded(s, v); c->r[rd] = v; }
    return s->next;
}

static uint32_t half_transfer(St *s, uint32_t w) {
    Cpu *c = s->c;
    int P = (w >> 24) & 1, U = (w >> 23) & 1, I = (w >> 22) & 1, W = (w >> 21) & 1, L = (w >> 20) & 1;
    uint32_t rn = (w >> 16) & 15, rd = (w >> 12) & 15, sh = (w >> 5) & 3;
    uint32_t off = I ? ((w >> 4) & 0xF0) | (w & 0xF) : reg(s, w & 15);
    uint32_t base = reg(s, rn), ea = U ? base + off : base - off, a = P ? ea : base, v = 0;
    if (L) v = sh == 1 ? RD16(a) : sh == 2 ? (uint32_t)(int32_t)(int8_t)RD8(a) : (uint32_t)(int32_t)(int16_t)RD16(a);
    else if (sh == 1) WR16(a, (uint16_t)(rd == 15 ? s->addr + 8 : c->r[rd]));
    else if (V4) return undefined(s, w);
    else if (sh == 2) { c->r[rd] = RD32(a & ~3u); c->r[rd + 1] = RD32((a & ~3u) + 4); }           /* LDRD */
    else { WR32(a & ~3u, c->r[rd]); WR32((a & ~3u) + 4, c->r[rd + 1]); }                          /* STRD */
    if ((!P || W) && rn != 15) c->r[rn] = ea;
    if (L) c->r[rd] = v;
    return s->next;
}

static uint32_t block_transfer(St *s, uint32_t w) {
    Cpu *c = s->c;
    int P = (w >> 24) & 1, U = (w >> 23) & 1, S = (w >> 22) & 1, W = (w >> 21) & 1, L = (w >> 20) & 1;
    uint32_t rn = (w >> 16) & 15, list = w & 0xFFFF, n = 0, pcv = 0;
    for (int r = 0; r < 16; r++) n += (list >> r) & 1;
    uint32_t base = reg(s, rn), a = U ? (P ? base + 4 : base) : (P ? base - 4 * n : base - 4 * n + 4), newbase = U ? base + 4 * n : base - 4 * n;
    int user = S && !(L && (list & 0x8000));
    for (int r = 0; r < 16; r++) {
        if (!((list >> r) & 1)) continue;
        if (L) { uint32_t v = RD32(a); if (r == 15) pcv = v; else if (user) *rt_user_reg(c, r) = v; else c->r[r] = v; }
        else WR32(a, r == 15 ? s->addr + 8 : user ? *rt_user_reg(c, r) : c->r[r]);
        a += 4;
    }
    if (W && rn != 15 && !(L && (list & (1u << rn)))) c->r[rn] = newbase;
    if (L && (list & 0x8000)) {
        if (S) { rt_cpsr_from_spsr(c); return spsr_state(c, pcv); }
        return loaded(s, pcv);
    }
    return s->next;
}

/* an ARM instruction word whose condition has been checked */
static uint32_t exec(St *s, uint32_t w) {
    Cpu *c = s->c;
    switch ((w >> 25) & 7) {
    case 5: {
        uint32_t t = s->addr + 8 + (uint32_t)((int32_t)(w << 8) >> 6);
        if (w & (1u << 24)) c->r[14] = s->next;
        return t;
    }
    case 4: return block_transfer(s, w);
    case 2: return single_transfer(s, w);
    case 3: return (w & 0x10) ? undefined(s, w) : single_transfer(s, w);
    case 6: return undefined(s, w);
    case 7:
        if (w & (1u << 24)) { rt_swi(c, w & 0xFFFFFF); return s->next; }
        if (!(w & 0x10)) return undefined(s, w);
        {
            int cp = (w >> 8) & 15, op1 = (w >> 21) & 7, crn = (w >> 16) & 15, crm = w & 15, op2 = (w >> 5) & 7;
            uint32_t rd = (w >> 12) & 15;
            if (!(w & (1u << 20))) rt_mcr(c, cp, op1, crn, crm, op2, reg(s, rd));
            else if (rd == 15) rt_mrc15_flags(c, cp, op1, crn, crm, op2);
            else c->r[rd] = rt_mrc(c, cp, op1, crn, crm, op2);
        }
        return s->next;
    case 1:
        if ((w & 0x01900000) == 0x01000000) {
            if ((w & 0x0FB0F000) != 0x0320F000) return undefined(s, w);
            uint32_t rot = ((w >> 8) & 15) * 2, v = w & 0xFF;
            if (rot) v = (v >> rot) | (v << (32 - rot));
            if (w & (1u << 22)) rt_spsr_set(c, v, (w >> 16) & 15); else rt_cpsr_set(c, v, (w >> 16) & 15);
            return s->next;
        }
        return data_proc(s, w);
    default:
        if ((w & 0x90) == 0x90) return ((w >> 5) & 3) ? half_transfer(s, w) : multiply(s, w);
        if ((w & 0x01900000) == 0x01000000) return misc(s, w);
        return data_proc(s, w);
    }
}

static uint32_t arm_step(St *s) {
    uint32_t w = bus_rd32(s->addr);
    if ((w >> 28) == 0xF) {
        if (!V4 && (w & 0xFE000000) == 0xFA000000) {                                             /* BLX immediate */
            uint32_t t = s->addr + 8 + ((uint32_t)((int32_t)(w << 8) >> 6) | ((w >> 23) & 2));
            s->c->r[14] = s->next;
            return t | 1u;
        }
        return !V4 && (w & 0xFD70F000) == 0xF550F000 ? s->next : undefined(s, w);                 /* PLD */
    }
    return cond_ok(s->c, w >> 28) ? exec(s, w) : s->next;
}

static uint32_t thumb_step(St *s) {
    Cpu *c = s->c;
    uint32_t h = bus_rd16(s->addr), pc = s->addr + 4, next = s->next;
    uint32_t rd = h & 7, rs = (h >> 3) & 7, rn = (h >> 6) & 7, r8 = (h >> 8) & 7, imm8 = h & 0xFF;
#define DP(op, n, d, m) (0xE0100000u | (uint32_t)(op) << 21 | (uint32_t)(n) << 16 | (uint32_t)(d) << 12 | (uint32_t)(m))
    uint32_t arm;
    switch (h >> 11) {
    case 0: case 1: case 2: arm = 0xE1B00000u | rd << 12 | ((h >> 6) & 31) << 7 | (h >> 11) << 5 | rs; break;
    case 3: arm = DP(h & 0x200 ? 2 : 4, rs, rd, rn) | (h & 0x400 ? 1u << 25 : 0); break;
    case 4: arm = DP(13, 0, r8, 0) | 1u << 25 | imm8; break;
    case 5: arm = DP(10, r8, 0, 0) | 1u << 25 | imm8; break;
    case 6: arm = DP(4, r8, r8, 0) | 1u << 25 | imm8; break;
    case 7: arm = DP(2, r8, r8, 0) | 1u << 25 | imm8; break;
    case 8:
        if (!(h & 0x400)) {
            uint32_t op = (h >> 6) & 15;
            switch (op) {
            case 2: case 3: case 4: case 7: arm = 0xE1B00010u | rd << 12 | rs << 8 | (op == 2 ? 0u : op == 3 ? 1u : op == 4 ? 2u : 3u) << 5 | rd; break;
            case 8: arm = DP(8, rd, 0, rs); break;
            case 9: arm = 0xE2700000u | rs << 16 | rd << 12; break;
            case 10: arm = DP(10, rd, 0, rs); break;
            case 11: arm = DP(11, rd, 0, rs); break;
            case 13: arm = 0xE0100090u | rd << 16 | rd << 8 | rs; break;
            case 15: arm = DP(15, 0, rd, rs); break;
            default: arm = DP(op, rd, rd, rs); break;                                            /* AND EOR ADC SBC ORR BIC */
            }
            break;
        } else {
            uint32_t d = rd | ((h >> 4) & 8), m = (h >> 3) & 15, x = reg(s, m);
            switch ((h >> 8) & 3) {
            case 3:
                if (!(h & 0x80)) return x;
                if (V4) return undefined(s, h);
                c->r[14] = next | 1u; return x;
            case 1: { uint32_t a = reg(s, d), r; SUB_F(r, a, x, 1u); (void)r; return next; }        /* CMP */
            default: {
                uint32_t v = ((h >> 8) & 3) == 0 ? reg(s, d) + x : x;
                if (d == 15) return stay(s, v);
                c->r[d] = v; return next; }
            }
        }
    case 9: c->r[r8] = RD32((pc & ~3u) + imm8 * 4); return next;
    case 10: case 11: {
        static const uint32_t base[8] = { 0xE7800000, 0xE18000B0, 0xE7C00000, 0xE19000D0, 0xE7900000, 0xE19000B0, 0xE7D00000, 0xE19000F0 };
        arm = base[(h >> 9) & 7] | rs << 16 | rd << 12 | rn; break; }
    case 12: arm = 0xE5800000u | rs << 16 | rd << 12 | ((h >> 6) & 31) * 4; break;
    case 13: arm = 0xE5900000u | rs << 16 | rd << 12 | ((h >> 6) & 31) * 4; break;
    case 14: arm = 0xE5C00000u | rs << 16 | rd << 12 | ((h >> 6) & 31); break;
    case 15: arm = 0xE5D00000u | rs << 16 | rd << 12 | ((h >> 6) & 31); break;
    case 16: case 17: { uint32_t off = ((h >> 6) & 31) * 2; arm = (h & 0x800 ? 0xE1D000B0u : 0xE1C000B0u) | rs << 16 | rd << 12 | (off & 0xF0) << 4 | (off & 0xF); break; }
    case 18: case 19: arm = (h & 0x800 ? 0xE5900000u : 0xE5800000u) | 13u << 16 | r8 << 12 | imm8 * 4; break;
    case 20: c->r[r8] = (pc & ~3u) + imm8 * 4; return next;
    case 21: c->r[r8] = c->r[13] + imm8 * 4; return next;
    case 22: case 23:
        switch ((h >> 8) & 15) {
        case 0: c->r[13] += (h & 0x80) ? -((h & 0x7F) * 4) : (h & 0x7F) * 4; return next;
        case 4: case 5: arm = 0xE92D0000u | imm8 | (h & 0x100) << 6; break;
        case 12: case 13: arm = 0xE8BD0000u | imm8 | (h & 0x100) << 7; break;
        default: return undefined(s, h);
        }
        break;
    case 24: arm = 0xE8A00000u | r8 << 16 | imm8; break;
    case 25: arm = 0xE8B00000u | r8 << 16 | imm8; break;
    case 26: case 27: {
        uint32_t cc = (h >> 8) & 15;
        if (cc == 15) { rt_swi(c, imm8 << 16); return next | 1u; }
        if (cc == 14) return undefined(s, h);
        return cond_ok(c, cc) ? (pc + (uint32_t)((int32_t)(int8_t)imm8 * 2)) | 1u : next | 1u; }
    case 28: return (pc + (uint32_t)((int32_t)(h << 21) >> 20)) | 1u;
    case 30: c->r[14] = pc + (uint32_t)((int32_t)(h << 21) >> 9); return next | 1u;              /* first half of BL / BLX */
    case 31: { uint32_t t = c->r[14] + (h & 0x7FF) * 2; c->r[14] = next | 1u; return t | 1u; }
    default: {                                                                                   /* 29: second half of BLX */
        if (V4 || (h & 1)) return undefined(s, h);
        uint32_t t = c->r[14] + (h & 0x7FF) * 2; c->r[14] = next | 1u; return t & ~3u; }
    }
#undef DP
    return exec(s, arm);
}

/* runs the instruction at pc (bit 0 = Thumb) and returns the next pc */
uint32_t rt_interp(Cpu *c, uint32_t pc) {
    St s = { c, pc & ~1u, 0, (int)(pc & 1) };
    if (!s.thumb) { s.next = s.addr + 4; return arm_step(&s); }
    s.next = (s.addr + 2) | 1u;                                   /* sequential instructions stay in Thumb state */
    return thumb_step(&s);
}
