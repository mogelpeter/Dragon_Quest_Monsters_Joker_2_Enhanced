/* The cheat list (F4): folders and codes, on / off; which are on is kept in cheats.ini. GPL-3.0-or-later. */
#include "panels.h"
#include "cheats.h"
#include "machine.h"
#include <stdio.h>
#include <string.h>

#define VIS 512
static int sel, top, codes, nvis, vis[VIS], backed_up;

static void refilter(void) {                                     /* the rows that show: everything outside closed folders */
    nvis = 0;
    for (int i = 0; i < g_ncheats && nvis < VIS; i++) if (g_cheats[i].parent < 0 || g_cheats[g_cheats[i].parent].open) vis[nvis++] = i;
    if (sel >= nvis) sel = nvis ? nvis - 1 : 0;
}
void cheats_start(void) {
    char game[5] = { 0 }, ini[800]; memcpy(game, ram + 0x3FFE00 + 0xC, 4);
    uint32_t crc = 0xFFFFFFFF; for (int i = 0; i < 0x15E; i++) { crc ^= ram[0x3FFE00 + i]; for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & -(crc & 1)); }
    snprintf(ini, sizeof ini, "%scheats.ini", app_base());
    codes = cheats_load(game, ~crc, ini); refilter();
}
static void set(int i) {                                         /* on / off; the save is backed up before the first one of a session */
    if (!g_cheats[i].on && !backed_up) { backup_make("before-cheats"); backed_up = 1; }
    cheats_toggle(i); refilter();
}
static void risky_answer(int button, int i) { if (button == 0) set(i); }
static void choose(int i) {
    Cheat *c = &g_cheats[i];
    if (c->folder) { cheats_toggle(i); refilter(); return; }
    if (c->unsupported) return;
    if (!c->on && c->risky) {
        char m[1200]; snprintf(m, sizeof m, "\"%s\" warns about itself:\n%s\n\nYour save is backed up first (F8 brings it back), and a save that would come out broken is never written over a good one. Turn it on?", c->name, c->note && *c->note ? c->note : "(no note)");
        ask_open("Risky cheat", m, "Turn it on", "Cancel", 1, risky_answer, i); return;
    }
    set(i);
}
static void key(SDL_Scancode sc) {
    Cheat *c = nvis ? &g_cheats[vis[sel]] : NULL;
    switch (sc) {
    case SDL_SCANCODE_UP: if (sel > 0) sel--; break;
    case SDL_SCANCODE_DOWN: if (sel + 1 < nvis) sel++; break;
    case SDL_SCANCODE_PAGEUP: sel = sel > 10 ? sel - 10 : 0; break;
    case SDL_SCANCODE_PAGEDOWN: sel = sel + 10 < nvis ? sel + 10 : nvis ? nvis - 1 : 0; break;
    case SDL_SCANCODE_LEFT:                                      /* close the folder, or go to it */
        if (c && c->folder && c->open) choose(vis[sel]);
        else if (c && c->parent >= 0) for (int k = 0; k < nvis; k++) if (vis[k] == c->parent) sel = k;
        break;
    case SDL_SCANCODE_RIGHT: if (c && c->folder && !c->open) choose(vis[sel]); break;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_KP_ENTER: if (c) choose(vis[sel]); break;
    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_F4: panel_close(); break;
    default: break;
    }
}
static void mouse(float x, float y, int click) {
    int r = ui_row_at(x, y);
    if (r >= 0 && r < nvis) { sel = r; if (click) choose(vis[r]); }
    else if (click && !ui_inside(x, y)) panel_close();
}
static void draw(void) {
    static UiRow rows[VIS];
    char info[40]; snprintf(info, sizeof info, "%d on", cheats_active());
    if (!codes || !nvis) { UiRow r = { "No codes for this game.", NULL, 0, -1, 0, 1, 0, 0 }; ui_list("Cheats", info, &r, 1, 0, &top, NULL, "Esc / B: close"); return; }
    for (int k = 0; k < nvis; k++) {
        Cheat *c = &g_cheats[vis[k]];
        rows[k] = (UiRow){ c->name, c->unsupported ? "not available" : c->risky ? "risky" : NULL, c->depth, c->folder ? -1 : c->on, c->folder ? (c->open ? 2 : 1) : 0, c->unsupported, c->risky && !c->unsupported, 0 };
    }
    Cheat *c = &g_cheats[vis[sel]];
    ui_list("Cheats", info, rows, nvis, sel, &top, c->unsupported ? "This code writes to DS hardware, which it cannot reach here." : c->note,
            "Enter / A: on / off    Left / Right: fold    Esc / B: close");
}

const Panel cheats_panel = { draw, key, NULL, mouse, NULL };
