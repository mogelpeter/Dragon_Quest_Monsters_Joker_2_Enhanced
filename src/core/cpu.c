/* Generic ARM CPU support shared by ARM9 and ARM7: CPSR/banking, IRQ entry/return, BIOS-style halt, block dispatcher.
   The state (ARM / Thumb) lives in bit 0 of the pc; the lifted code does not keep the CPSR's T bit up to date, it is filled in where a saved
   status register matters (interrupt entry and return). GPL-3.0-or-later. */
#include "machine.h"
#include "snapshot.h"
#include <stdlib.h>
#include <string.h>

CpuCtx *cpu_ctx[2];

static int mode_idx(uint32_t mode) {
    switch (mode & 0x1F) {
    case 0x10: case 0x1F: return 0;
    case 0x11: return 1;
    case 0x12: return 2;
    case 0x13: return 3;
    case 0x17: return 4;
    case 0x1B: return 5;
    }
    return 0;
}
/* MRS exists only in ARM state, so T reads as 0: the bit left in cpsr_ctl by a return to Thumb code must not end up in a saved thread context */
uint32_t rt_cpsr_get(Cpu *c) {
    return ((uint32_t)c->n << 31) | ((uint32_t)c->z << 30) | ((uint32_t)c->cf << 29) | ((uint32_t)c->vf << 28) | ((uint32_t)c->q << 27) | (c->cpsr_ctl & 0xDF);
}
static void switch_mode(Cpu *c, uint32_t newctl) {
    int o = mode_idx(c->cpsr_ctl), n = mode_idx(newctl);
    if (o != n) {
        c->bank_sp[o] = c->r[13]; c->bank_lr[o] = c->r[14]; c->bank_spsr[o] = c->spsr;
        if (o == 1) { memcpy(c->fiq_r8_12, c->r + 8, 20); memcpy(c->r + 8, c->usr_r8_12, 20); }
        if (n == 1) { memcpy(c->usr_r8_12, c->r + 8, 20); memcpy(c->r + 8, c->fiq_r8_12, 20); }
        c->r[13] = c->bank_sp[n]; c->r[14] = c->bank_lr[n]; c->spsr = c->bank_spsr[n];
    }
    c->cpsr_ctl = newctl & 0xFF;
}
void rt_cpsr_set(Cpu *c, uint32_t v, uint32_t mask) {
    if (mask & 8) { c->n = v >> 31; c->z = (v >> 30) & 1; c->cf = (v >> 29) & 1; c->vf = (v >> 28) & 1; c->q = (v >> 27) & 1; }
    if (mask & 1) switch_mode(c, v & 0xFF);
}
uint32_t rt_spsr_get(Cpu *c) { return c->spsr; }
void rt_spsr_set(Cpu *c, uint32_t v, uint32_t mask) {
    uint32_t m = (mask & 1 ? 0xFF : 0) | (mask & 8 ? 0xFF000000u : 0);
    c->spsr = (c->spsr & ~m) | (v & m);
}
void rt_cpsr_from_spsr(Cpu *c) {
    uint32_t s = c->spsr;
    c->n = s >> 31; c->z = (s >> 30) & 1; c->cf = (s >> 29) & 1; c->vf = (s >> 28) & 1; c->q = (s >> 27) & 1;
    switch_mode(c, s & 0xFF);
}
uint32_t *rt_user_reg(Cpu *c, int r) {
    int m = mode_idx(c->cpsr_ctl);
    if (m == 0 || r < 8 || r == 15) return &c->r[r];
    if (r < 13) return m == 1 ? &c->usr_r8_12[r - 8] : &c->r[r];
    return r == 13 ? &c->bank_sp[0] : &c->bank_lr[0];
}

#define BIOS_IRQ_RET 0xFFFF0100u

int cpu_irq_line(CpuCtx *x) {
    uint32_t ie, f; memcpy(&ie, x->io + 0x210, 4); memcpy(&f, x->io + 0x214, 4);
    return (x->io[0x208] & 1) && (ie & f);
}
static uint32_t irq_enter(CpuCtx *x, uint32_t ret_pc) {
    Cpu *c = &x->cpu;
    { uint32_t ie, f; memcpy(&ie, x->io + 0x210, 4); memcpy(&f, x->io + 0x214, 4); for (int i = 0; i < 32; i++) if (((ie & f) >> i) & 1) x->irq_count[i]++; }
    uint32_t old = (rt_cpsr_get(c) & ~0x20u) | ((ret_pc & 1) << 5);
    rt_cpsr_set(c, 0x92, 1);                                    /* IRQ mode, I=1, ARM */
    c->spsr = old;
    /* BIOS stub: stmfd sp!, {r0-r3, r12, lr}; handler address comes from [irq_vec_addr] */
    c->r[14] = (ret_pc & ~1u) + 4;
    c->r[13] -= 24;
    x->wr32(c->r[13] + 0, c->r[0]); x->wr32(c->r[13] + 4, c->r[1]); x->wr32(c->r[13] + 8, c->r[2]);
    x->wr32(c->r[13] + 12, c->r[3]); x->wr32(c->r[13] + 16, c->r[12]); x->wr32(c->r[13] + 20, c->r[14]);
    c->r[14] = BIOS_IRQ_RET;
    return x->rd32(x->irq_vec_addr);
}
static uint32_t irq_return(CpuCtx *x) {
    Cpu *c = &x->cpu;
    c->r[0] = x->rd32(c->r[13] + 0); c->r[1] = x->rd32(c->r[13] + 4); c->r[2] = x->rd32(c->r[13] + 8);
    c->r[3] = x->rd32(c->r[13] + 12); c->r[12] = x->rd32(c->r[13] + 16);
    uint32_t lr = x->rd32(c->r[13] + 20); c->r[13] += 24;
    uint32_t thumb = (c->spsr >> 5) & 1;
    rt_cpsr_from_spsr(c);
    return (lr - 4) | thumb;
}

void cpu_snap(Snap *s, CpuCtx *x) {
    Cpu *c = &x->cpu;
    SNAP(s, c->r); SNAP(s, c->n); SNAP(s, c->z); SNAP(s, c->cf); SNAP(s, c->vf); SNAP(s, c->q); SNAP(s, c->cpsr_ctl); SNAP(s, c->spsr);
    SNAP(s, c->bank_sp); SNAP(s, c->bank_lr); SNAP(s, c->bank_spsr); SNAP(s, c->fiq_r8_12); SNAP(s, c->usr_r8_12); SNAP(s, c->pc_in);
    SNAP(s, x->pc); SNAP(s, x->halted); SNAP(s, x->wait_mask); SNAP(s, x->irq_vec_addr); SNAP(s, x->bios_flag_addr); SNAP(s, x->stall);
    SNAP(s, x->blocks); SNAP(s, x->irq_count);
    if (s->loading) x->in_interp = 0;
}

void cpu_init(CpuCtx *x, const char *name, int is7, const CodeRegion *regions, int n, uint32_t entry) {
    memset(x, 0, sizeof *x);
    x->name = name; x->is7 = is7; x->regions = regions; x->nregions = n; x->pc = entry;
    x->cpu.cpsr_ctl = 0xD3;                                     /* svc mode, IRQ/FIQ off: state after BIOS boot */
    x->cpu.user = x;
    cpu_ctx[is7] = x;
}

/* pages of main RAM whose code a cheat changed: the lifted blocks no longer match memory there, so the interpreter runs them */
static uint8_t patched[0x400];
void rt_code_patched(uint32_t a) {
    uint32_t off = a - 0x02000000u; if (off >= 0x400000u) return;
    patched[off >> 12] = 1;
    if ((off & 0xFFF) < 0x400 && off >= 0x1000) patched[(off >> 12) - 1] = 1;       /* a block that starts just before and runs into it */
}
void cpu_patched_snap(Snap *s) { SNAP(s, patched); }
static int is_patched(uint32_t a) { uint32_t off = (a & ~1u) - 0x02000000u; return off < 0x400000u && patched[off >> 12]; }

/* the lifted block for a pc (bit0 = Thumb), or NULL */
static ArmBlock find_block(CpuCtx *x, uint32_t pc) {
    int thumb = pc & 1, ovl = -2;
    uint32_t a = pc & ~1u;
    if (!thumb && (a & 2)) return 0;
    if (!x->is7 && is_patched(a)) return 0;
    for (int i = 0; i < x->nregions; i++) {
        const CodeRegion *r = &x->regions[i];
        uint32_t off = a - r->base;
        if (off >= r->size) continue;
        if (r->overlay >= 0) { if (ovl == -2) ovl = rt_overlay(); if (r->overlay != ovl) continue; }
        const ArmBlock *tab = thumb ? r->thumb : r->arm;
        return tab ? tab[off >> (thumb ? 1 : 2)] : 0;
    }
    return 0;
}

void cpu_fatal(CpuCtx *x, uint32_t pc, const char *why) {
    fprintf(stderr, "[%s] %s at pc=%08X %s (blocks run: %llu)\nlast blocks:", x->name, why, pc & ~1u, pc & 1 ? "thumb" : "arm", (unsigned long long)x->blocks);
    for (unsigned i = 0; i < 64; i++) fprintf(stderr, " %08X", x->trace[(x->trace_i + 960 + i) % 1024]);
    fprintf(stderr, "\nregs:");
    for (int i = 0; i < 16; i++) fprintf(stderr, " r%d=%08X", i, x->cpu.r[i]);
    fprintf(stderr, " mode=%02X\n", x->cpu.cpsr_ctl & 0x1F);
    rt_dump_state();
    exit(6);
}

/* places where the interpreter took over from lifted code: candidates for tools/armlift/seeds.txt */
static struct { uint32_t pc; int8_t cpu, overlay; } miss[64];
static int nmiss;
static void note_miss(CpuCtx *x, uint32_t pc) {
    int ovl = !x->is7 && rt_in_overlay_area(pc & ~1u) ? rt_overlay() : -1;   /* the program itself is -1 whatever is loaded */
    if (ovl == 2) return;                                        /* never lifted: it decrypts its own code while running */
    if (!x->is7 && is_patched(pc)) return;                       /* changed by a cheat: not a gap in the lifter */
    for (int i = 0; i < nmiss; i++) if (miss[i].pc == pc && miss[i].cpu == x->is7) return;
    if (nmiss < 64) { miss[nmiss].pc = pc; miss[nmiss].cpu = (int8_t)x->is7; miss[nmiss].overlay = (int8_t)ovl; nmiss++; }
}
void cpu_report(void) {
    for (int i = 0; i < 2; i++) if (cpu_ctx[i]->interpreted) fprintf(stderr, "%s: %llu instructions interpreted\n", cpu_ctx[i]->name, (unsigned long long)cpu_ctx[i]->interpreted);
    for (int i = 0; i < nmiss; i++) fprintf(stderr, "MISS %s %d %08X %c\n", miss[i].cpu ? "arm7" : "arm9", miss[i].overlay, miss[i].pc & ~1u, miss[i].pc & 1 ? 't' : 'a');
}

void cpu_run_slice(CpuCtx *x, unsigned nblocks) {
    Cpu *c = &x->cpu;
    for (unsigned n = 0; n < nblocks; n++) {
        if (x->stall) { uint32_t t = nblocks - n; if (t > x->stall) t = x->stall; x->stall -= t; n += t - 1; continue; }
        uint32_t pc = x->pc;
        if ((pc & ~1u) == BIOS_IRQ_RET) {
            pc = irq_return(x);
            if (x->halted) {                                    /* returning from the interrupt that ended a BIOS wait */
                if (x->wait_mask) {
                    uint32_t f = x->rd32(x->bios_flag_addr);
                    if (f & x->wait_mask) { x->wr32(x->bios_flag_addr, f & ~x->wait_mask); x->halted = 0; }
                } else x->halted = 0;
            }
            x->pc = pc; continue;
        }
        if (x->halted) {
            uint32_t ie, f; memcpy(&ie, x->io + 0x210, 4); memcpy(&f, x->io + 0x214, 4);
            if (!(ie & f)) return;                              /* sleep until the next event */
            if (cpu_irq_line(x) && !(c->cpsr_ctl & 0x80)) { x->pc = irq_enter(x, pc); continue; }
            if (!x->wait_mask) x->halted = 0;                   /* Halt wakes even with IRQs masked */
            else return;
            continue;
        }
        if (cpu_irq_line(x) && !(c->cpsr_ctl & 0x80)) { x->pc = irq_enter(x, pc); continue; }
        if (pc == x->break_pc && x->break_pc) cpu_fatal(x, pc, "break");
        ArmBlock b = find_block(x, pc);
        if (!b) {                                              /* code made or changed at run time, or not found by the lifter */
            if (pc - 0x01FF8000u >= 0x02800000u - 0x01FF8000u && pc - 0x037F8000u >= 0x20000u) cpu_fatal(x, pc, "jump outside of memory with code");
            if (!x->in_interp) { note_miss(x, pc); x->trace[x->trace_i++ % 1024] = pc; x->in_interp = 1; }
            x->pc = x->is7 ? a7_interp(c, pc) : rt_interp(c, pc);
            x->interpreted++;
            continue;
        }
        x->in_interp = 0;
        if (x->trace[(x->trace_i + 1023) % 1024] != pc) x->trace[x->trace_i++ % 1024] = pc;
        c->pc_in = pc & ~1u;
        x->pc = b(c);
        x->blocks++;
    }
}
