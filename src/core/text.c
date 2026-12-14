/* HD text (see docs/HD-TEXT.md): follows the letters the game draws and draws them again from a TrueType font at the size of the hi-res picture.
   The game has one routine that draws a character into a 4 bit tile picture in RAM and copies that picture to video memory with its general copy
   routine. The lifter hooks both: every pixel the letter routine changes is tagged with the letter, every copy tells which video tile shows which
   part of which picture. The 2D renderer then reports where tagged pixels land on a screen, leaves them out of the hi-res picture, and
   rt_text_draw puts the letters there. The game runs exactly the same; only the picture changes. GPL-3.0-or-later. */
#include "machine.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "../third_party/stb_truetype.h"

uint32_t a9_rd32(uint32_t a); uint32_t a9_rd8(uint32_t a);

#define MAXC 12                       /* text pictures known at once */
#define CNIB 65536                    /* pixels of the largest one (1024 tiles) */
#define NINST 8192                    /* letters remembered */
#define VTILES (0x80000 / 32 + 0x20000 / 32)      /* 4 bit tiles of the two BG video regions */
#define MAXW 16

int rt_hd_text;
typedef struct { uint32_t base; int stride, h; unsigned used; } Canvas;
typedef struct { uint32_t id; uint16_t ch; uint8_t canvas, fill; int16_t x, y; uint8_t w, h; int8_t ix0, ix1, iy0, iy1; } Inst;   /* ix / iy: the box of the fill pixels in the cell */
static Canvas cv[MAXC];
static uint32_t tag[MAXC][CNIB];      /* letter id << 4 | pixel value, 0 = none */
static uint8_t bef[MAXC][CNIB];       /* the pixel before the letter was drawn there */
static Inst inst[NINST];
static uint32_t next_id = 1;
static unsigned use_clock;
static uint32_t vmap[VTILES];         /* video tile -> canvas + 1 in bits 28.., first pixel of the canvas it shows in the low bits */
static struct { int active, canvas, x, y, w, h; uint32_t id; uint8_t before[MAXW * 32]; } pend;
static uint16_t next_char;
static uint8_t cap_top[33], cap_base[33];         /* per cell height: where capitals start and end, learned from the game's own letters */

static int vtile(uint32_t a) {
    if (a >= 0x06000000u && a < 0x06080000u) return (int)((a - 0x06000000u) / 32);
    if (a >= 0x06200000u && a < 0x06220000u) return (int)(0x80000 / 32 + (a - 0x06200000u) / 32);
    return -1;
}
static inline uint32_t nib_of(const Canvas *c, int x, int y) { return (uint32_t)((y >> 3) * c->stride + (x >> 3)) * 64u + (uint32_t)((y & 7) * 8 + (x & 7)); }
static inline uint32_t canvas_size(const Canvas *c) { return (uint32_t)(c->stride * c->h) * 32u; }         /* bytes */
static inline int canvas_px(const Canvas *c, uint32_t ni) { uint8_t b = ram[((c->base & 0x3FFFFF) + (ni >> 1)) & 0x3FFFFF]; return (ni & 1) ? b >> 4 : b & 15; }

static int canvas_get(uint32_t base, int stride, int h) {
    int lru = 0;
    for (int i = 0; i < MAXC; i++) {
        if (cv[i].base == base) {
            if (cv[i].stride != stride || cv[i].h != h) { memset(tag[i], 0, sizeof tag[i]); cv[i].stride = stride; cv[i].h = h; }
            cv[i].used = ++use_clock; return i;
        }
        if (cv[i].used < cv[lru].used) lru = i;
    }
    memset(tag[lru], 0, sizeof tag[lru]);
    for (int t = 0; t < VTILES; t++) if ((vmap[t] >> 28) == (uint32_t)lru + 1) vmap[t] = 0;
    cv[lru].base = base; cv[lru].stride = stride; cv[lru].h = h; cv[lru].used = ++use_clock;
    return lru;
}

/* a copy to video memory (the game's copy routine or a DMA): remember which tiles of a text picture went where */
void rt_text_note_copy(uint32_t src, uint32_t dst, uint32_t len) {
    if (!rt_hd_text || vtile(dst) < 0 || (src >> 24) != 2 || len < 2 || len > 0x20000) return;
    int c = -1;
    for (int i = 0; i < MAXC; i++) if (cv[i].base && src + len > cv[i].base && src < cv[i].base + canvas_size(&cv[i])) { c = i; break; }
    for (uint32_t a = dst & ~31u; a < dst + len; a += 32) {
        int t = vtile(a); if (t < 0) break;
        uint32_t s = src + (a - dst);                                       /* what this tile shows now */
        vmap[t] = c >= 0 && ((s - cv[c].base) & 31) == 0 && s >= cv[c].base && s < cv[c].base + canvas_size(&cv[c]) ? (uint32_t)(c + 1) << 28 | (s - cv[c].base) * 2 : 0;
    }
}
void rt_text_copy_hook(Cpu *c) { if (rt_hd_text) rt_text_note_copy(c->r[0], c->r[1], c->r[2]); }

/* the pixel `nib` (0..63) of the video tile at bus address `tile_addr`: the letter it belongs to, if it still shows what the letter routine drew */
int rt_text_pixel(uint32_t tile_addr, int nib, int shown, RtTextHit *hit) {
    int t = vtile(tile_addr); if (t < 0 || !vmap[t]) return 0;
    int c = (int)(vmap[t] >> 28) - 1; uint32_t ni = (vmap[t] & 0x0FFFFFFF) + (uint32_t)nib;
    if (ni >= CNIB) return 0;
    uint32_t g = tag[c][ni]; if (!g || (int)(g & 15) != shown || canvas_px(&cv[c], ni) != shown) return 0;
    const Inst *q = &inst[(g >> 4) % NINST]; if (q->id != (g >> 4) || q->canvas != c) return 0;
    uint32_t tile = ni / 64; int x = (int)(tile % (uint32_t)cv[c].stride) * 8 + (int)(ni & 7), y = (int)(tile / (uint32_t)cv[c].stride) * 8 + (int)((ni >> 3) & 7);
    hit->id = q->id; hit->lx = (int8_t)(x - q->x); hit->ly = (int8_t)(y - q->y); hit->fill = shown == q->fill; hit->under = bef[c][ni];
    return 1;
}

static void flush_pending(void) {
    if (!pend.active) return;
    pend.active = 0;
    int c = pend.canvas; Canvas *k = &cv[c]; Inst *q = &inst[pend.id % NINST];
    int top = 0;
    for (int yy = 0; yy < pend.h; yy++) for (int xx = 0; xx < pend.w; xx++) {
        int x = pend.x + xx, y = pend.y + yy; if (x < 0 || y < 0 || x >= k->stride * 8 || y >= k->h * 8) continue;
        uint32_t ni = nib_of(k, x, y); int now = canvas_px(k, ni);
        if (!now || now == pend.before[yy * MAXW + xx]) continue;
        uint32_t old = tag[c][ni];
        if (!(old >> 4 && pend.before[yy * MAXW + xx] == (old & 15))) bef[c][ni] = pend.before[yy * MAXW + xx];    /* over a letter that still shows: keep its background */
        tag[c][ni] = pend.id << 4 | (uint32_t)now;
        if (now > top) top = now;
    }
    if (!top) return;                                             /* drawn again without a change: the tags of the first time stay */
    q->fill = (uint8_t)top;                                       /* the glyphs are an outline value and, one above it, the fill */
    q->ix0 = q->iy0 = 127; q->ix1 = q->iy1 = -1;
    for (int yy = 0; yy < pend.h; yy++) for (int xx = 0; xx < pend.w; xx++) {
        int x = pend.x + xx, y = pend.y + yy; if (x < 0 || y < 0 || x >= k->stride * 8 || y >= k->h * 8) continue;
        uint32_t g = tag[c][nib_of(k, x, y)]; if ((g >> 4) != pend.id || (int)(g & 15) != top) continue;
        if (xx < q->ix0) q->ix0 = (int8_t)xx;
        if (xx > q->ix1) q->ix1 = (int8_t)xx;
        if (yy < q->iy0) q->iy0 = (int8_t)yy;
        if (yy > q->iy1) q->iy1 = (int8_t)yy;
    }
    if (q->h <= 32 && q->iy1 >= 0 && q->ch < 128 && strchr("ABDEFHIKLMNPRTXZ0123456789", q->ch)) { cap_top[q->h] = (uint8_t)q->iy0; cap_base[q->h] = (uint8_t)(q->iy1 + 1); }
}

/* entry of "draw this character": the character code is the second stack argument */
void rt_glyph_char(Cpu *c) { if (rt_hd_text) next_char = (uint16_t)a9_rd32(c->r[13] + 4); }
/* entry of the glyph blit: r0 the picture {pixels, width, height (tiles), bits a pixel, row length (tiles)}, r1 the font, r2 x, r3 y, [sp+4] -> the glyph's widths */
void rt_glyph_hook(Cpu *c) {
    if (!rt_hd_text) return;
    flush_pending();
    uint32_t s = c->r[0], base = a9_rd32(s), stride = a9_rd32(s + 0x10), th = a9_rd32(s + 8);
    uint32_t metrics = a9_rd32(a9_rd32(c->r[13] + 4)), head = a9_rd32(a9_rd32(c->r[1]) + 8);
    int w = (int)a9_rd8(metrics + 1), h = (int)a9_rd8(head + 1), x = (int)c->r[2], y = (int)c->r[3];
    static int log = -1; if (log < 0) log = getenv("DQM_GLYPHLOG") != NULL;
    if (log) fprintf(stderr, "[glyph] char %04X x %d y %d w %d h %d picture %08X stride %u height %u bpp %u\n", next_char, x, y, w, h, base, stride, th, a9_rd8(s + 0xC));
    if ((base >> 24) != 2 || a9_rd8(s + 0xC) != 4 || !stride || !th || stride > 128 || th > 128 || stride * th * 64 > CNIB || w < 1 || w > MAXW || h < 1 || h > 32) return;
    int ci = canvas_get(base, (int)stride, (int)th);
    Canvas *k = &cv[ci];
    pend.active = 1; pend.canvas = ci; pend.x = x; pend.y = y; pend.w = w; pend.h = h;
    for (int yy = 0; yy < h; yy++) for (int xx = 0; xx < w; xx++) {
        int px = x + xx, py = y + yy;
        pend.before[yy * MAXW + xx] = px >= 0 && py >= 0 && px < k->stride * 8 && py < k->h * 8 ? (uint8_t)canvas_px(k, nib_of(k, px, py)) : 0;
    }
    int letter = (next_char > 32 && next_char < 127) || (next_char >= 0xA1 && next_char < 0x180);      /* signs of the game's own stay as drawn */
    if (!letter) {
        for (int yy = 0; yy < h; yy++) for (int xx = 0; xx < w; xx++) { int px = x + xx, py = y + yy; if (px >= 0 && py >= 0 && px < k->stride * 8 && py < k->h * 8) tag[ci][nib_of(k, px, py)] = 0; }
        pend.active = 0; return;
    }
    if (x >= 0 && y >= 0 && x < k->stride * 8 && y < k->h * 8)        /* the same letter in the same place again: keep its number */
        for (int yy = 0; yy < h && y + yy < k->h * 8; yy++) for (int xx = 0; xx < w && x + xx < k->stride * 8; xx++) {
            uint32_t g = tag[ci][nib_of(k, x + xx, y + yy)] >> 4; const Inst *q = &inst[g % NINST];
            if (g && q->id == g && q->canvas == ci && q->ch == next_char && q->x == x && q->y == y) { pend.id = g; return; }
        }
    pend.id = next_id++;
    Inst *q = &inst[pend.id % NINST];
    *q = (Inst){ .id = pend.id, .ch = next_char, .canvas = (uint8_t)ci, .x = (int16_t)x, .y = (int16_t)y, .w = (uint8_t)w, .h = (uint8_t)h, .ix0 = 127, .iy0 = 127, .ix1 = -1, .iy1 = -1 };
}
void rt_glyph_done(Cpu *c) { (void)c; if (rt_hd_text) flush_pending(); }

void rt_text_reset(void) {                                        /* the game's memory was replaced (snapshot): nothing known about it holds any more */
    memset(tag, 0, sizeof tag); memset(vmap, 0, sizeof vmap); memset(cv, 0, sizeof cv); pend.active = 0;
}

/* ---- drawing ---- */
static stbtt_fontinfo font; static int font_state;               /* 0 not tried, 1 ok, -1 none */
static int load_font(void) {                                     /* only trusted system fonts are loaded (stb_truetype does no range checks) */
    if (font_state) return font_state > 0;
    static const char *paths[] = { "C:/Windows/Fonts/segoeuib.ttf", "C:/Windows/Fonts/arialbd.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
                                   "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf" };
    font_state = -1;
    for (int i = 0; i < 6; i++) {
        FILE *f = fopen(paths[i], "rb"); if (!f) continue;
        fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
        unsigned char *d = n > 1000 && n < 40 * 1024 * 1024 ? malloc((size_t)n) : NULL;
        if (d && fread(d, 1, (size_t)n, f) == (size_t)n && stbtt_InitFont(&font, d, stbtt_GetFontOffsetForIndex(d, 0))) { fclose(f); font_state = 1; return 1; }
        free(d); fclose(f);
    }
    return 0;
}
static void blend(uint32_t *p, uint32_t col, int a) {
    uint32_t o = 0; for (int sh = 0; sh < 24; sh += 8) o |= ((((col >> sh) & 255) * (uint32_t)a + ((*p >> sh) & 255) * (uint32_t)(255 - a)) / 255) << sh;
    *p = o;
}

/* a letter's coverage and that of its outline, made once: a screen of text is drawn again every frame */
#define NPIC 1024
typedef struct { uint32_t key; int w, h, x0, y0; float sx; unsigned char *fill, *ring; } Pic;      /* w x h with the outline's margin; x0 / y0: from the pen to its corner */
static Pic pics[NPIC];
static const Pic *picture(int ch, int inkw, int cap, int S, int outlined) {
    uint32_t key = (uint32_t)ch | (uint32_t)inkw << 9 | (uint32_t)cap << 14 | (uint32_t)S << 20 | (uint32_t)outlined << 24 | 1u << 31;
    unsigned at = key * 2654435761u >> 22;                          /* NPIC slots */
    Pic *p = &pics[at % NPIC];
    if (p->key == key) return p;
    free(p->fill); p->fill = p->ring = NULL; p->key = 0;
    int g = stbtt_FindGlyphIndex(&font, ch); if (!g) return NULL;
    int x0, y0, x1, y1, hx0, hy0, hx1, hy1;
    stbtt_GetGlyphBox(&font, g, &x0, &y0, &x1, &y1);
    stbtt_GetCodepointBox(&font, 'H', &hx0, &hy0, &hx1, &hy1);
    if (x1 <= x0 || hy1 <= hy0) return NULL;
    float sy = (float)cap * S / (float)(hy1 - hy0);
    float want = (float)inkw * S, sx = want / (float)(x1 - x0);
    if (sx > sy * 1.15f) sx = sy * 1.15f;                          /* thin letters are not blown up to the width of the DS's pixels */
    if (sx < sy * 0.6f) sx = sy * 0.6f;
    if ((x1 - x0) * 5 < (hy1 - hy0) * 2) sx = sy * 0.9f;           /* strokes (l, I, i, punctuation) keep the weight of the other letters */
    int bx0, by0, bx1, by1; stbtt_GetGlyphBitmapBox(&font, g, sx, sy, &bx0, &by0, &bx1, &by1);
    int gw = bx1 - bx0, gh = by1 - by0; if (gw <= 0 || gh <= 0 || gw > 512 || gh > 512) return NULL;
    float r = outlined ? (float)S * 0.8f : 0.0f; int R = (int)ceilf(r);
    int w = gw + 2 * R, h = gh + 2 * R;
    unsigned char *fill = calloc((size_t)w * h, 2); if (!fill) return NULL;
    unsigned char *ring = fill + (size_t)w * h;
    stbtt_MakeGlyphBitmap(&font, fill + (size_t)R * w + R, gw, gh, w, sx, sy, g);
    for (int y = 0; y < h && R; y++) for (int x = 0; x < w; x++) {
        if (fill[y * w + x] == 255) continue;
        int best = 0;
        for (int dy = -R; dy <= R; dy++) for (int dx = -R; dx <= R; dx++) {
            int u = x + dx, v = y + dy; if (u < 0 || v < 0 || u >= w || v >= h) continue;
            float d = r + 0.5f - sqrtf((float)(dx * dx + dy * dy)); if (d <= 0) continue;
            int a = d >= 1 ? fill[v * w + u] : (int)(fill[v * w + u] * d); if (a > best) best = a;
        }
        ring[y * w + x] = (unsigned char)best;
    }
    *p = (Pic){ key, w, h, (int)lroundf((want - (float)(x1 - x0) * sx) / 2.0f) - R, by0 - R, sx, fill, ring };
    return p;
}

/* one letter into the hi-res picture hr (256 S x 192 S): its cell's top left is at (ox, oy) of the DS screen */
static void draw_letter(uint32_t *hr, int S, const Inst *q, int ox, int oy, uint32_t fill, uint32_t line, int outlined) {
    if (q->ix1 < 0) return;
    int top = cap_top[q->h], base = cap_base[q->h]; if (base <= top) { top = q->h / 5; base = q->h * 4 / 5; }
    const Pic *p = picture(q->ch, q->ix1 - q->ix0 + 1, base - top, S, outlined); if (!p) return;
    int gx = (ox + q->ix0) * S + p->x0, gy = (oy + base) * S + p->y0, W = 256 * S, H = 192 * S;
    for (int y = 0; y < p->h; y++) {
        int Y = gy + y; if (Y < 0 || Y >= H) continue;
        for (int x = 0; x < p->w; x++) {
            int X = gx + x; if (X < 0 || X >= W) continue;
            int i = y * p->w + x; uint32_t *d = hr + (size_t)Y * W + X;
            if (outlined && p->ring[i]) blend(d, line, p->ring[i]);
            if (p->fill[i]) blend(d, fill, p->fill[i]);
        }
    }
}

/* the letters of one engine: hit[] says which letter shows at each of its 256 x 192 pixels, shown[] is its picture with the letters */
void rt_text_draw(uint32_t *hr, int S, const RtTextHit *hit, const uint32_t *shown) {
    if (!load_font()) return;
    static struct Seen { uint32_t id, fill, line; int16_t ox, oy; uint8_t nf, nl; } seen[2048];
    static int16_t head[4096], link[2048]; int n = 0;
    memset(head, 0, sizeof head);
    for (int p = 0; p < 256 * 192; p++) {
        const RtTextHit *h = &hit[p]; if (!h->id) continue;
        int ox = p % 256 - h->lx, oy = p / 256 - h->ly;
        unsigned k = (h->id * 2654435761u ^ (unsigned)ox * 97u ^ (unsigned)oy * 131071u) & 4095;
        int i = head[k] - 1; while (i >= 0 && !(seen[i].id == h->id && seen[i].ox == ox && seen[i].oy == oy)) i = link[i] - 1;
        if (i < 0) {
            if (n == 2048) continue;
            i = n++; seen[i] = (struct Seen){ .id = h->id, .ox = (int16_t)ox, .oy = (int16_t)oy }; link[i] = head[k]; head[k] = (int16_t)(i + 1);
        }
        if (h->fill) { seen[i].fill = shown[p]; seen[i].nf = 1; } else { seen[i].line = shown[p]; seen[i].nl = 1; }
    }
    for (int i = 0; i < n; i++) {                                   /* all outlines and fills, letter by letter as the game drew them */
        const Inst *q = &inst[seen[i].id % NINST];
        if (q->id == seen[i].id && seen[i].nf) draw_letter(hr, S, q, seen[i].ox, seen[i].oy, seen[i].fill, seen[i].line, seen[i].nl);
    }
}
