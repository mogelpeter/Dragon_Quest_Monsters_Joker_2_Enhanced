/* ARM9 side of the machine: memory map, IO registers, CP15, BIOS SWIs, game card, Thumb stub. GPL-3.0-or-later. */
#include "machine.h"
#include "snapshot.h"
#include "blocks.h"
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>

CpuCtx arm9_ctx;
static uint8_t itcm[0x8000], dtcm[0x4000], pal[0x800], vram[0xA4000], vview[0x800000], vdummy[16], oam[0x800], io9[0x1100];
static uint32_t dtcm_base = 0x027C0000, dtcm_size = 0x4000;
static uint32_t cp15_ctrl, cp15_dtcm_reg, cp15_itcm_reg;
static int log_budget = 40;

static void unmapped(const char *what, uint32_t a, uint32_t v) {
    if (log_budget-- > 0) fprintf(stderr, "[arm9 bus] unmapped %s %08X (%08X)\n", what, a, v);
}

/* ---- VRAM banks A-I (storage in LCDC layout) mapped into the engines' BG/OBJ regions according to VRAMCNT ---- */
static const struct { uint16_t cnt; uint32_t flat, size; } vbank[9] = {
    { 0x240, 0x00000, 0x20000 }, { 0x241, 0x20000, 0x20000 }, { 0x242, 0x40000, 0x20000 }, { 0x243, 0x60000, 0x20000 }, { 0x244, 0x80000, 0x10000 },
    { 0x245, 0x90000, 0x4000 }, { 0x246, 0x94000, 0x4000 }, { 0x248, 0x98000, 0x8000 }, { 0x249, 0xA0000, 0x4000 } };
/* region 0 = engine A BG, 1 = engine B BG, 2 = engine A OBJ, 3 = engine B OBJ; returns the bank's offset inside the region or -1 */
static int64_t vbank_base(int b, int region) {
    uint8_t c = io9[vbank[b].cnt]; if (!(c & 0x80)) return -1;
    int mst = c & 7, ofs = (c >> 3) & 3; int64_t fg = (ofs & 1) * 0x4000 + (ofs & 2) * 0x8000;
    switch (region) {
    case 0: if (b < 4) return mst == 1 ? ofs * 0x20000 : -1; if (b == 4) return mst == 1 ? 0 : -1; if (b < 7) return mst == 1 ? fg : -1; return -1;
    case 1: if (b == 2) return mst == 4 ? 0 : -1; if (b == 7) return mst == 1 ? 0 : -1; if (b == 8) return mst == 1 ? 0x8000 : -1; return -1;
    case 2: if (b < 2) return mst == 2 ? (ofs & 1) * 0x20000 : -1; if (b == 4) return mst == 2 ? 0 : -1; if (b == 5 || b == 6) return mst == 2 ? fg : -1; return -1;
    default: if (b == 3) return mst == 4 ? 0 : -1; if (b == 8) return mst == 2 ? 0 : -1; return -1;
    }
}
static uint8_t *vram_ptr(uint32_t a) {
    int region = (a >> 21) & 7; uint32_t off = a & 0x1FFFFF;
    if (region == 4) return off < sizeof vram ? vram + off : vdummy;
    if (region < 4) for (int b = 0; b < 9; b++) { int64_t base = vbank_base(b, region); if (base >= 0 && off >= base && off < base + vbank[b].size) return vram + vbank[b].flat + (off - base); }
    return vdummy;                                               /* unmapped VRAM reads garbage/zero, writes vanish */
}
const uint8_t *rt_vram_banks(void) { return vram; }
static void build_vview(void) {
    memset(vview, 0, sizeof vview);
    for (int r = 0; r < 4; r++) for (int b = 0; b < 9; b++) { int64_t base = vbank_base(b, r); if (base >= 0) memcpy(vview + r * 0x200000 + base, vram + vbank[b].flat, vbank[b].size); }
}

static uint8_t *mem_ptr(uint32_t a) {
    if (a - dtcm_base < dtcm_size) return dtcm + (a - dtcm_base);
    switch (a >> 24) {
    case 0x00: case 0x01: return itcm + (a & 0x7FFF);
    case 0x02: return ram + (a & 0x3FFFFF);
    case 0x03:
        switch (wramcnt & 3) {                                   /* shared WRAM allocation */
        case 0: return swram + (a & 0x7FFF);
        case 1: return swram + 0x4000 + (a & 0x3FFF);
        case 2: return swram + (a & 0x3FFF);
        default: return NULL;
        }
    case 0x05: return pal + (a & 0x7FF);
    case 0x06: return vram_ptr(a);
    case 0x07: return oam + (a & 0x7FF);
    }
    return NULL;
}

/* ---- hardware divider (0x280) and square-root unit (0x2B0): results are computed when read ---- */
static void math_update(void) {
    uint32_t cnt; memcpy(&cnt, io9 + 0x280, 4); int mode = cnt & 3;
    int64_t num, den, q, r; memcpy(&num, io9 + 0x290, 8); memcpy(&den, io9 + 0x298, 8);
    if (mode == 0) { num = (int32_t)num; den = (int32_t)den; } else if (mode == 1) den = (int32_t)den;
    if (den == 0) { q = num < 0 ? 1 : -1; r = num; if (mode == 0) q = (int32_t)q; cnt |= 0x4000; }
    else if (num == INT64_MIN && den == -1) { q = INT64_MIN; r = 0; cnt &= ~0x4000u; }
    else { q = num / den; r = num % den; cnt &= ~0x4000u; }
    cnt &= ~0x8000u; memcpy(io9 + 0x280, &cnt, 4); memcpy(io9 + 0x2A0, &q, 8); memcpy(io9 + 0x2A8, &r, 8);
    uint32_t sc; memcpy(&sc, io9 + 0x2B0, 4); uint64_t sp; memcpy(&sp, io9 + 0x2B8, 8); if (!(sc & 1)) sp &= 0xFFFFFFFFu;
    uint64_t root = (uint64_t)sqrtl((long double)sp); while (root * root > sp) root--; while ((root + 1) * (root + 1) <= sp) root++;
    uint32_t r32 = (uint32_t)root; memcpy(io9 + 0x2B4, &r32, 4); sc &= ~0x8000u; memcpy(io9 + 0x2B0, &sc, 4);
}

/* The geometry FIFO interrupt is level-triggered: it stays requested as long as the FIFO is (half) empty, and ours always is (commands run as
   they are written). Display lists sent with MI_SendGXCommandAsync move one chunk per interrupt. */
static void gxfifo_irq(void) { if (gx_irq_mode()) irq_raise(0, 1u << 21); }

/* ---- IO ---- */
static uint32_t io_read(uint32_t a, int size) {
    uint32_t off = a & 0xFFFFFF;
    if (off >= sizeof io9) return 0;
    if ((off & ~1u) == 0x006) return rt_line();
    if ((off & ~1u) == 0x004) return (rt_line() >= 192 && rt_line() != 262 ? 1u : 0u) | (io9[4] & 0xB8);
    if (off == 0x180 && size >= 2) return ipc_sync_read(0);
    if (off == 0x184 && size >= 2) return ipc_fifocnt_read(0);
    if (off == 0x1A4 && size == 4) return card_ctrl_read(0);
    if (off == 0x1A0 || off == 0x1A2) return auxspi_read(0, off, size);
    if (off >= 0x100 && off < 0x110) {                           /* timers: counter (low half) and control (high half) */
        uint32_t w = timers_read(0, off & ~3u) | (timers_read(0, (off & ~3u) + 2) << 16);
        return (w >> ((off & 3) * 8)) & (size == 4 ? 0xFFFFFFFFu : size == 2 ? 0xFFFFu : 0xFFu);
    }
    if (off >= 0x600 && off < 0x6A4 && size == 4) return gx_read(off);
    if (off >= 0x280 && off < 0x2C0) math_update();
    if (off == 0x130) return 0x03FF & ~host_keys;
    if (off == 0x247) return wramcnt;
    if (off == 0x204 && size >= 2) return exmemcnt;
    uint32_t v = 0; memcpy(&v, io9 + off, size); return v;
}
static void io_write(uint32_t a, uint32_t v, int size) {
    uint32_t off = a & 0xFFFFFF;
    if (off >= sizeof io9) return;
    if (off >= 0x400 && off < 0x600 && size == 4) { if (off < 0x440) gx_write_fifo(v); else gx_write_port(off, v); return; }
    if (off == 0x600 && size == 4) { gx_write_stat(v); gxfifo_irq(); return; }
    if (off == 0x180 && size >= 2) { ipc_sync_write(0, v); return; }
    if (off == 0x184 && size >= 2) { ipc_fifocnt_write(0, v); return; }
    if (off == 0x188 && size == 4) { ipc_fifo_send(0, v); return; }
    if ((off == 0x1A0 || off == 0x1A2) && size >= 1) { auxspi_write(0, off, v, size); return; }
    if (off == 0x1A4 && size == 4) { memcpy(io9 + 0x1A4, &v, 4); card_ctrl_write(0, v); return; }
    if (off == 0x204 && size >= 2) { exmemcnt = (uint16_t)v; return; }
    if (off >= 0x100 && off < 0x110 && size >= 2) { timers_write(0, off, v, size); return; }
    if (off == 0x247) { wramcnt = v & 3; return; }
    if (off == 0x214 && size == 4) { uint32_t f; memcpy(&f, io9 + 0x214, 4); f &= ~v; memcpy(io9 + 0x214, &f, 4); gxfifo_irq(); return; }
    memcpy(io9 + off, &v, size);
    if (off >= 0xB0 && off < 0xE0) dma_write_hook(0, off, size);
}

uint32_t a9_rd32(uint32_t a) {
    a &= ~3u;                                                    /* as the hardware does; also keeps the access inside its block */
    uint8_t *p = mem_ptr(a);
    if (p) { uint32_t v; memcpy(&v, p, 4); return v; }
    if (a == 0x04100000u) return ipc_fifo_recv(0);
    if (a == 0x04100010u) return card_pop_word(0);
    if ((a >> 24) == 4) return io_read(a, 4);
    unmapped("rd32", a, 0); return 0;
}
uint32_t a9_rd16(uint32_t a) {
    a &= ~1u;                                                    /* as the hardware does; also keeps the access inside its block */
    uint8_t *p = mem_ptr(a);
    if (p) { uint16_t v; memcpy(&v, p, 2); return v; }
    if ((a >> 24) == 4) return io_read(a, 2);
    unmapped("rd16", a, 0); return 0;
}
uint32_t a9_rd8(uint32_t a) {
    uint8_t *p = mem_ptr(a);
    if (p) return *p;
    if ((a >> 24) == 4) return io_read(a, 1);
    unmapped("rd8", a, 0); return 0;
}
void a9_wr32(uint32_t a, uint32_t v) {
    a &= ~3u;                                                    /* as the hardware does; also keeps the access inside its block */
    uint8_t *p = mem_ptr(a);
    if (p) { memcpy(p, &v, 4); return; }
    if ((a >> 24) == 4) { io_write(a, v, 4); return; }
    unmapped("wr32", a, v);
}
void a9_wr16(uint32_t a, uint32_t v) {
    a &= ~1u;                                                    /* as the hardware does; also keeps the access inside its block */
    uint8_t *p = mem_ptr(a);
    if (p) { uint16_t h = (uint16_t)v; memcpy(p, &h, 2); return; }
    if ((a >> 24) == 4) { io_write(a, v & 0xFFFF, 2); return; }
    unmapped("wr16", a, v);
}
void a9_wr8(uint32_t a, uint32_t v) {
    uint8_t *p = mem_ptr(a);
    if (p) { *p = (uint8_t)v; return; }
    if ((a >> 24) == 4) { io_write(a, v & 0xFF, 1); return; }
    unmapped("wr8", a, v);
}
/* the lifted ARM9 code uses these names */
uint32_t bus_rd32(uint32_t a) { return a9_rd32(a); }
uint32_t bus_rd16(uint32_t a) { return a9_rd16(a); }
uint32_t bus_rd8(uint32_t a) { return a9_rd8(a); }
void bus_wr32(uint32_t a, uint32_t v) { a9_wr32(a, v); }
void bus_wr16(uint32_t a, uint32_t v) { a9_wr16(a, v); }
void bus_wr8(uint32_t a, uint32_t v) { a9_wr8(a, v); }
static const BusFns bus9 = { a9_rd32, a9_rd16, a9_wr32, a9_wr16 };

/* ---- CP15 ---- */
uint32_t rt_mrc(Cpu *c, int cp, int op1, int crn, int crm, int op2) {
    (void)c; (void)op1;
    if (cp != 15) return 0;
    if (crn == 0 && crm == 0) return op2 == 1 ? 0x0F0D2112u : 0x41059461u;
    if (crn == 1 && crm == 0) return cp15_ctrl;
    if (crn == 9 && crm == 1) return op2 == 0 ? cp15_dtcm_reg : cp15_itcm_reg;
    return 0;
}
void rt_mrc15_flags(Cpu *c, int cp, int op1, int crn, int crm, int op2) { (void)c; (void)cp; (void)op1; (void)crn; (void)crm; (void)op2; }
void rt_mcr(Cpu *c, int cp, int op1, int crn, int crm, int op2, uint32_t v) {
    (void)c; (void)op1;
    if (cp != 15) return;
    if (crn == 7 && crm == 0 && op2 == 4) { arm9_ctx.halted = 1; arm9_ctx.wait_mask = 0; }   /* wait for interrupt */
    else if (crn == 1 && crm == 0) cp15_ctrl = v;
    else if (crn == 9 && crm == 1 && op2 == 0) {
        cp15_dtcm_reg = v; dtcm_base = v & 0xFFFFF000u; dtcm_size = 512u << ((v >> 1) & 31); if (dtcm_size > 0x4000) dtcm_size = 0x4000;
        arm9_ctx.irq_vec_addr = dtcm_base + 0x3FFC; arm9_ctx.bios_flag_addr = dtcm_base + 0x3FF8;
    } else if (crn == 9 && crm == 1 && op2 == 1) cp15_itcm_reg = v;
}

/* ---- BIOS SWI ---- */
void rt_swi(Cpu *c, uint32_t num) {
    CpuCtx *x = &arm9_ctx; uint32_t *R = c->r;
    switch (num >> 16) {
    case 0x03: x->stall = (R[0] * 4) / 5 + 1; break;                /* WaitByLoop: 4 cycles per iteration, ~5 cycles per lifted block */                                            /* WaitByLoop */
    case 0x06: x->halted = 1; x->wait_mask = 0; break;          /* Halt */
    case 0x04: case 0x05: {                                      /* IntrWait / VBlankIntrWait */
        uint32_t flags = (num >> 16) == 5 ? 1u : R[1];
        if ((num >> 16) == 5 || R[0]) { uint32_t f = a9_rd32(x->bios_flag_addr); a9_wr32(x->bios_flag_addr, f & ~flags); }
        x->halted = 1; x->wait_mask = flags; break; }
    case 0x09: {
        int32_t n = (int32_t)R[0], d = (int32_t)R[1]; if (d == 0) d = 1;
        int32_t q = n / d, r = n % d; R[0] = (uint32_t)q; R[1] = (uint32_t)r; R[3] = (uint32_t)(q < 0 ? -q : q); break; }
    case 0x0B: {
        uint32_t src = R[0], dst = R[1], ctl = R[2], n = ctl & 0x1FFFFF; int fill = (ctl >> 24) & 1, w32 = (ctl >> 26) & 1;
        uint32_t fv = 0; if (fill) fv = w32 ? a9_rd32(src) : a9_rd16(src);
        for (uint32_t i = 0; i < n; i++) { if (w32) a9_wr32(dst + i * 4, fill ? fv : a9_rd32(src + i * 4)); else a9_wr16(dst + i * 2, fill ? fv : a9_rd16(src + i * 2)); }
        break; }
    case 0x0C: {
        uint32_t src = R[0], dst = R[1], ctl = R[2], n = ((ctl & 0x1FFFFF) + 7) & ~7u; int fill = (ctl >> 24) & 1;
        uint32_t fv = a9_rd32(src);
        for (uint32_t i = 0; i < n; i++) a9_wr32(dst + i * 4, fill ? fv : a9_rd32(src + i * 4));
        break; }
    case 0x0D: R[0] = (uint32_t)sqrt((double)R[0]); break;
    case 0x0E: {                                                 /* GetCRC16(initial, data, bytes) */
        uint16_t crc = (uint16_t)R[0]; for (uint32_t i = 0; i < R[2]; i++) { crc ^= (uint8_t)a9_rd8(R[1] + i); for (int b = 0; b < 8; b++) crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1; }
        R[0] = crc; break; }
    case 0x0F: R[0] = 0; break;                                  /* IsDebugger */
    default: fprintf(stderr, "[swi] unimplemented ARM9 BIOS call %#x at lr=%08X\n", num >> 16, R[14]); exit(4);
    }
}
uint32_t rt_undefined(Cpu *c, uint32_t addr, uint32_t word) { (void)c; fprintf(stderr, "[arm9] undefined instruction %08X at %08X\n", word, addr); cpu_fatal(&arm9_ctx, arm9_ctx.pc, "undefined instruction"); return addr; }

/* ---- overlays: all load at the same address, so the one in memory is told apart by its first bytes (code, which the game never changes) ---- */
#define OVL_SIG 64
static uint8_t ovl_sig[16][OVL_SIG]; static uint32_t ovl_off[16]; static int novl, ovl_cur = -1;
static uint32_t ovl_lo = 0xFFFFFFFF, ovl_hi;                     /* the address range overlays occupy (code, data and bss) */
int rt_in_overlay_area(uint32_t a) { return a >= ovl_lo && a < ovl_hi; }
static void overlays_load(const char *dir) {
    char path[600]; snprintf(path, sizeof path, "%s/overlay/table.txt", dir);
    FILE *t = fopen(path, "r"); if (!t) { fprintf(stderr, "cannot open %s\n", path); exit(2); }
    char line[200];
    while (fgets(line, sizeof line, t) && novl < 16) {
        int id; unsigned at, size, bss; if (line[0] == '#' || sscanf(line, "%d %x %x %x", &id, &at, &size, &bss) != 4 || id != novl) continue;
        if (at < ovl_lo) ovl_lo = at; if (at + size + bss > ovl_hi) ovl_hi = at + size + bss;
        snprintf(path, sizeof path, "%s/overlay/ov9_%d.bin", dir, id);
        FILE *f = fopen(path, "rb"); if (!f || fread(ovl_sig[id], 1, OVL_SIG, f) != OVL_SIG) { fprintf(stderr, "cannot read %s\n", path); exit(2); }
        fclose(f); ovl_off[id] = at & 0x3FFFFF;
        for (int i = 0; i < id; i++) if (ovl_off[i] == ovl_off[id] && !memcmp(ovl_sig[i], ovl_sig[id], OVL_SIG)) { fprintf(stderr, "overlays %d and %d start alike\n", i, id); exit(2); }
        novl++;
    }
    fclose(t);
}
int rt_overlay(void) {
    if (ovl_cur >= 0 && !memcmp(ram + ovl_off[ovl_cur], ovl_sig[ovl_cur], OVL_SIG)) return ovl_cur;
    for (int i = 0; i < novl; i++) if (!memcmp(ram + ovl_off[i], ovl_sig[i], OVL_SIG)) return ovl_cur = i;
    return ovl_cur = -1;
}

void arm9_snap(Snap *s) {
    cpu_snap(s, &arm9_ctx); cpu_patched_snap(s);
    SNAP(s, itcm); SNAP(s, dtcm); SNAP(s, pal); SNAP(s, vram); SNAP(s, oam); SNAP(s, io9);
    SNAP(s, dtcm_base); SNAP(s, dtcm_size); SNAP(s, cp15_ctrl); SNAP(s, cp15_dtcm_reg); SNAP(s, cp15_itcm_reg);
    SNAP_OK(s, dtcm_size <= sizeof dtcm && !(dtcm_size & 511) && !(dtcm_base & 0xFFF));      /* memory accesses are bounded by these */
}

void rt_dump_state(void) {
    uint32_t w;
    memcpy(&w, io9 + 0x000, 4); fprintf(stderr, "overlay %d  DISPCNT_A %08X", rt_overlay(), w);
    memcpy(&w, io9 + 0x1000, 4); fprintf(stderr, "  DISPCNT_B %08X  POWCNT1 %04X  VRAMCNT A-I:", w, *(uint16_t *)(io9 + 0x304));
    for (int i = 0; i < 9; i++) fprintf(stderr, " %02X", io9[0x240 + i]);
    fprintf(stderr, "\nIME %u IE %08X IF %08X\n", io9[0x208] & 1, *(uint32_t *)(io9 + 0x210), *(uint32_t *)(io9 + 0x214));
}

void rt_video_state(const uint8_t **io, const uint8_t **p, const uint8_t **v, const uint8_t **o) { *io = io9; *p = pal; build_vview(); *v = vview; *o = oam; }

void arm9_init(const char *extracted_dir) {
    overlays_load(extracted_dir);
    rt_card_load_program();
    gx_reset();
    uint32_t entry; memcpy(&entry, ram + 0x3FFE24, 4);           /* from the cartridge header the firmware copies to 0x027FFE00 */
    cpu_init(&arm9_ctx, "arm9", 0, arm9_regions, ARM9_NREGIONS, entry);
    arm9_ctx.io = io9; arm9_ctx.rd32 = a9_rd32; arm9_ctx.wr32 = a9_wr32;
    arm9_ctx.irq_vec_addr = dtcm_base + 0x3FFC; arm9_ctx.bios_flag_addr = dtcm_base + 0x3FF8;
    machine_set_bus(0, &bus9);
}
