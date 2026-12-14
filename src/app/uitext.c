/* Text for the window's panels (ui.c): a system TrueType font, drawn into a 0xAARRGGBB picture with stb_truetype. GPL-3.0-or-later. */
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define STB_TRUETYPE_IMPLEMENTATION
#include "../third_party/stb_truetype.h"

static stbtt_fontinfo font; static unsigned char *font_data; static int font_state;          /* 0 = not tried, 1 = ok, -1 = none */
static int load_font(void) {                                     /* only trusted system fonts are loaded (stb_truetype does no range checks) */
    static const char *const paths[] = { "C:/Windows/Fonts/segoeui.ttf", "C:/Windows/Fonts/arial.ttf" };
    if (font_state) return font_state > 0;
    font_state = -1;
    for (int i = 0; i < 2; i++) {
        FILE *f = fopen(paths[i], "rb"); if (!f) continue;
        fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
        if (sz < 1000 || sz > 40 * 1024 * 1024) { fclose(f); continue; }
        font_data = malloc((size_t)sz); int got = font_data && fread(font_data, 1, (size_t)sz, f) == (size_t)sz; fclose(f);
        if (got && stbtt_InitFont(&font, font_data, stbtt_GetFontOffsetForIndex(font_data, 0))) { font_state = 1; return 1; }
        free(font_data); font_data = NULL;
    }
    return 0;
}
static int utf8_next(const char **ps) {
    const unsigned char *p = (const unsigned char *)*ps; int c = *p++;
    if (c >= 0xF0 && (p[0] & 0xC0) == 0x80 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) { c = (c & 7) << 18 | (p[0] & 63) << 12 | (p[1] & 63) << 6 | (p[2] & 63); p += 3; }
    else if (c >= 0xE0 && (p[0] & 0xC0) == 0x80 && (p[1] & 0xC0) == 0x80) { c = (c & 15) << 12 | (p[0] & 63) << 6 | (p[1] & 63); p += 2; }
    else if (c >= 0xC0 && (p[0] & 0xC0) == 0x80) { c = (c & 31) << 6 | (p[0] & 63); p += 1; }
    *ps = (const char *)p; return c;
}
int rt_ui_text_width(float px, const char *s) {
    if (!load_font() || !s) return (int)(s ? strlen(s) * px * 0.5f : 0);
    float sc = stbtt_ScaleForPixelHeight(&font, px), x = 0; int prev = 0;
    while (*s) { int cp = utf8_next(&s), adv, lsb; stbtt_GetCodepointHMetrics(&font, cp, &adv, &lsb); if (prev) x += sc * stbtt_GetCodepointKernAdvance(&font, prev, cp); x += adv * sc; prev = cp; }
    return (int)(x + 0.5f);
}
int rt_ui_text(uint32_t *buf, int W, int H, int x, int y, float px, uint32_t rgb, const char *s) {   /* y = top of the line; returns the width */
    if (!load_font() || !s) return 0;
    float sc = stbtt_ScaleForPixelHeight(&font, px), fx = (float)x; int asc, desc, gap, prev = 0; stbtt_GetFontVMetrics(&font, &asc, &desc, &gap);
    int base = y + (int)(asc * sc + 0.5f);
    static unsigned char bm[256 * 256];
    while (*s) {
        int cp = utf8_next(&s), adv, lsb; stbtt_GetCodepointHMetrics(&font, cp, &adv, &lsb);
        if (prev) fx += sc * stbtt_GetCodepointKernAdvance(&font, prev, cp);
        int x0, y0, x1, y1; float sub = fx - (int)fx; stbtt_GetCodepointBitmapBoxSubpixel(&font, cp, sc, sc, sub, 0, &x0, &y0, &x1, &y1);
        int bw = x1 - x0, bh = y1 - y0;
        if (bw > 0 && bh > 0 && bw <= 256 && bh <= 256) {
            stbtt_MakeCodepointBitmapSubpixel(&font, bm, bw, bh, bw, sc, sc, sub, 0, cp);
            for (int j = 0; j < bh; j++) { int Y = base + y0 + j; if (Y < 0 || Y >= H) continue;
                for (int i = 0; i < bw; i++) { int X = (int)fx + x0 + i, a = bm[j * bw + i]; if (X < 0 || X >= W || !a) continue;
                    uint32_t d = buf[Y * W + X]; int da = d >> 24;
                    uint32_t r = (((rgb >> 16) & 255) * a + ((d >> 16) & 255) * (255 - a)) / 255, g = (((rgb >> 8) & 255) * a + ((d >> 8) & 255) * (255 - a)) / 255, b = ((rgb & 255) * a + (d & 255) * (255 - a)) / 255;
                    int na = a + da * (255 - a) / 255;
                    buf[Y * W + X] = (uint32_t)na << 24 | r << 16 | g << 8 | b; } }
        }
        fx += adv * sc; prev = cp;
    }
    return (int)(fx - x + 0.5f);
}
