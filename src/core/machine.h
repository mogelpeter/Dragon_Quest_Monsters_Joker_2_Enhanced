/* Dual-CPU machine model: shared state, scheduler, per-CPU dispatcher. GPL-3.0-or-later. */
#pragma once
#include "arm_rt.h"
#include <stdio.h>

typedef struct CpuCtx CpuCtx;
struct CpuCtx {
    Cpu cpu;
    uint32_t pc;                          /* next pc (bit0 = Thumb) */
    const CodeRegion *regions; int nregions;
    int halted; uint32_t wait_mask;       /* BIOS Halt / IntrWait state */
    uint32_t irq_vec_addr;                /* address of the game's IRQ handler pointer */
    uint32_t bios_flag_addr;              /* BIOS "IRQ check flags" word used by IntrWait */
    int is7;
    uint8_t *io;                          /* IO register backing store (ME/IE/IF live at 0x208/0x210/0x214) */
    uint32_t (*rd32)(uint32_t); void (*wr32)(uint32_t, uint32_t);
    uint64_t blocks;
    uint64_t interpreted;                 /* instructions run by interp.c */
    int in_interp;
    uint32_t irq_count[32];
    uint32_t break_pc;                    /* debugging: stop with a register/trace dump when this pc is reached */
    uint32_t stall;                       /* blocks of simulated time consumed by BIOS delay loops */
    uint32_t trace[1024]; unsigned trace_i;
    const char *name;
};

/* ---- interp.c ---- */
uint32_t rt_interp(Cpu *c, uint32_t pc);   /* ARM9: runs one instruction at pc (bit0 = Thumb), returns the next pc */
uint32_t a7_interp(Cpu *c, uint32_t pc);   /* the same for the ARM7 */

/* ---- cpu.c ---- */
void cpu_report(void);                     /* what ran without lifted code */
void rt_code_patched(uint32_t a);          /* a cheat changed this main RAM byte: if it is program code, that page runs from memory now */
void cpu_init(CpuCtx *x, const char *name, int is7, const CodeRegion *regions, int n, uint32_t entry);
void cpu_run_slice(CpuCtx *x, unsigned nblocks);
void cpu_fatal(CpuCtx *x, uint32_t pc, const char *why);
int cpu_irq_line(CpuCtx *x);
extern CpuCtx *cpu_ctx[2];               /* [0] = ARM9, [1] = ARM7 */

/* ---- machine.c ---- */
extern uint8_t ram[0x400000];            /* main RAM (shared) */
extern uint8_t swram[0x8000];            /* shared WRAM */
extern uint8_t wram7[0x10000];           /* ARM7 WRAM */
extern uint8_t wramcnt;                  /* WRAMCNT (0x04000247) */
extern uint64_t machine_clock;           /* scanlines since start */
uint32_t rt_line(void);
void irq_raise(int cpu, uint32_t bit);
uint32_t ipc_sync_read(int cpu);
void ipc_sync_write(int cpu, uint32_t v);
uint32_t ipc_fifocnt_read(int cpu);
void ipc_fifocnt_write(int cpu, uint32_t v);
void ipc_fifo_send(int cpu, uint32_t v);
uint32_t ipc_fifo_recv(int cpu);
uint32_t auxspi_read(int cpu, uint32_t off, int size);
void auxspi_write(int cpu, uint32_t off, uint32_t v, int size);
void rt_save_init(const char *path);     /* the save chip's contents; NULL = kept in memory only */
void rt_save_flush(void);                /* writes the save file if the game changed it (at the end; see also rt_save_frame) */
void rt_save_frame(void);                /* once per frame: writes it once the game has finished writing the chip */
int rt_save_idle(void);                  /* frames since the game last wrote the chip */
int rt_program_age(void);                /* frames since the program was last loaded from the card (start, soft reset) */
int rt_save_valid(const uint8_t *chip);  /* 1 = the 64 KiB hold a saved game with matching checksums */
int rt_save_refused(void);               /* 1 once a broken save was kept away from the good one on disk */
const char *rt_save_export(const char *path);   /* the chip's contents to a file; NULL or what went wrong */
const char *rt_save_import(const char *path);   /* replaces the save (the old one becomes .bak), the game has to be started again */
void machine_tick(void);                 /* once per scanline: VBlank/HBlank/VCount IRQs, timers */
void dma_write_hook(int cpu, uint32_t off, int size);   /* call after a DMA register write */
void dma_card_trigger(int cpu, uint32_t words);
extern uint16_t exmemcnt;                /* EXMEMCNT: bit 11 gives the game card to the ARM7 */
uint32_t card_ctrl_read(int cpu);
void card_ctrl_write(int cpu, uint32_t v);
uint32_t card_pop_word(int cpu);
#define CARD_CHIP_ID 0x00007FC2u
typedef struct BusFns { uint32_t (*rd32)(uint32_t); uint32_t (*rd16)(uint32_t); void (*wr32)(uint32_t, uint32_t); void (*wr16)(uint32_t, uint32_t); } BusFns;
void machine_set_bus(int cpu, const BusFns *b);
void timers_tick(int cpu, uint32_t cycles);
void timers_write(int cpu, uint32_t off, uint32_t v, int size);
uint32_t timers_read(int cpu, uint32_t off);

/* ---- audio.c ---- */
void audio_tick(void);
int audio_drain(int16_t *dst, int max_frames);
void audio_key(int n, int on);                                 /* a sound channel was switched off / on (audio.c) */

/* ---- gx.c (3D engine) ---- */
void gx_reset(void);
void gx_write_fifo(uint32_t v);
void gx_write_port(uint32_t off, uint32_t v);
void gx_write_stat(uint32_t v);
uint32_t gx_read(uint32_t off);
void gx_vblank(void);
void gx_render_line(void);
int gx_irq_mode(void);
void rt_par_run(void (*fn)(int, void *), void *arg, int n);   /* gx.c: runs fn(0..n-1) on a small thread pool, returns when all are done */
extern int gx_scale, gx_smooth;           /* Enhanced mode: 3D at gx_scale x the DS resolution (1, 2, 4, 8), filtered textures */
extern uint32_t *gx_hi;                  /* the hi-res 3D frame when gx_scale > 1 */
extern uint32_t *rt_hires_buf[2]; extern int rt_hires_scale, rt_hires_has[2];   /* after rt_render_screens: screens with a hi-res picture, size 256 * scale x 192 * scale */
extern uint32_t gx_frame[256 * 192];       /* last rendered 3D frame, 0xAARRGGBB (A = 0: transparent) */
extern int gx_frames;

/* ---- arm9.c / arm7.c ---- */
void arm9_init(const char *extracted_dir); void arm7_init(void);
extern CpuCtx arm9_ctx, arm7_ctx;
int rt_overlay(void);                    /* the ARM9 overlay that is in memory, -1 = none */
int rt_in_overlay_area(uint32_t a);      /* is this an address overlays are loaded to */
void rt_dump_state(void);

/* ---- render.c ---- */
/* text.c: HD text */
typedef struct RtTextHit { uint32_t id; int8_t lx, ly; uint8_t fill, under; } RtTextHit;   /* a letter pixel: which letter, where in its cell, fill or outline, the pixel below it */
#define RT_HDTEXT 1
extern int rt_hd_text;                    /* set before the game runs: letters drawn from then on are known */
void rt_text_note_copy(uint32_t src, uint32_t dst, uint32_t len);
int rt_text_pixel(uint32_t tile_addr, int nib, int shown, RtTextHit *hit);
void rt_text_draw(uint32_t *hr, int S, const RtTextHit *hit, const uint32_t *shown);
void rt_text_reset(void);
void rt_render_screens(uint32_t *top, uint32_t *bottom);
void rt_dump_screens(const char *prefix);

/* ---- front end input ---- */
extern uint16_t host_keys, host_ext;       /* KEYINPUT bits 0-9 (1 = pressed), EXTKEYIN bits 0-1 = X/Y */
extern int touch_down, touch_x, touch_y;
extern int rt_language;                    /* firmware language the game reads at boot (1 English, 2 French, 3 German, 4 Italian, 5 Spanish) */
void rt_card_set_rom(FILE *f);
void rt_card_load_program(void);
