/* The mods (Shift+F4, ../core/mods.h): the folders in <folder>\mods, on or off. The game reads its files once, so a change takes effect at the
   next start, which the list offers when it closes. GPL-3.0-or-later. */
#include "panels.h"
#include "mods.h"
#include "settings.h"
#include <stdio.h>
#include <string.h>

static int sel, top, changed;

static void toggle(int i) {
    ModInfo *m = &g_mods[i]; m->enabled = !m->enabled; changed = 1;
    char out[sizeof g_set.mods_off] = ""; size_t n = 0;
    for (int k = 0; k < g_nmods; k++) if (!g_mods[k].enabled && n + strlen(g_mods[k].folder) + 2 < sizeof out) n += (size_t)snprintf(out + n, sizeof out - n, "%s%s", n ? ";" : "", g_mods[k].folder);
    snprintf(g_set.mods_off, sizeof g_set.mods_off, "%s", out); settings_save();
}
static void restart(int button, int unused) { (void)unused; if (button == 0) app_restart(); }
static void open_folder(void) { char d[800]; snprintf(d, sizeof d, "%smods", app_base()); app_open(d); }
static void key(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_UP: if (sel > 0) sel--; break;
    case SDL_SCANCODE_DOWN: if (sel + 1 < g_nmods) sel++; break;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_KP_ENTER: if (g_nmods && g_mods[sel].ok) toggle(sel); break;
    case SDL_SCANCODE_O: open_folder(); break;
    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_F4: panel_close(); break;
    default: break;
    }
}
static void mouse(float x, float y, int click) {
    int r = ui_row_at(x, y);
    if (r >= 0 && r < g_nmods) { sel = r; if (click) key(SDL_SCANCODE_RETURN); }
    else if (click && !ui_inside(x, y)) panel_close();
}
static void closed(void) {
    int differ = 0; for (int i = 0; i < g_nmods; i++) if ((g_mods[i].enabled && g_mods[i].ok) != g_mods[i].loaded && (g_mods[i].nfiles || g_mods[i].loaded)) differ = 1;
    if (changed && differ) ask_open("Mods", "The game loads its files once, at the start. Start again now to use the mods as you set them?\n\nAnything not saved in the game is lost.", "Start again", "Later", 0, restart, 0);
    changed = 0;
}
static void draw(void) {
    static UiRow rows[MODS_MAX]; static char lab[MODS_MAX][140], right[MODS_MAX][60], note[900];
    char info[64]; snprintf(info, sizeof info, "%d loaded", rt_mods_active());
    if (!g_nmods) { UiRow r = { "No mods yet. Put a mod's folder into the mods folder (O opens it) and start the game again.", NULL, 0, -1, 0, 1, 0, 0 };
        ui_list("Mods", info, &r, 1, 0, &top, "A mod is a folder with a mod.ini and a data folder; its files take the place of the game's files of the same path. Your ROM is never changed.", "O: open the mods folder    Esc / B: close"); return; }
    for (int i = 0; i < g_nmods; i++) {
        ModInfo *m = &g_mods[i];
        snprintf(lab[i], sizeof lab[0], "%s%s%s", m->name, m->version[0] ? "  " : "", m->version);
        if (!m->ok) snprintf(right[i], sizeof right[0], "does not fit");
        else if ((m->enabled && m->ok) != m->loaded && m->nfiles) snprintf(right[i], sizeof right[0], "after a restart");
        else if (m->loaded) snprintf(right[i], sizeof right[0], "%d file%s", m->nfiles, m->nfiles == 1 ? "" : "s");
        else right[i][0] = 0;
        rows[i] = (UiRow){ lab[i], right[i][0] ? right[i] : NULL, 0, m->ok ? m->enabled : -1, 0, !m->ok, m->ok && (m->lost > 0 || m->problem[0] || m->nnew), 0 };
    }
    ModInfo *m = &g_mods[sel]; int n = snprintf(note, sizeof note, "%s", m->desc[0] ? m->desc : "(no description)");
    if (m->author[0]) n += snprintf(note + n, sizeof note - n, "  By %s.", m->author);
    if (m->problem[0]) n += snprintf(note + n, sizeof note - n, "  %s", m->problem);
    if (m->lost) n += snprintf(note + n, sizeof note - n, "  %d of its files are also changed by a mod later in the load order (that one wins).", m->lost);
    ui_list("Mods", info, rows, g_nmods, sel, &top, note, "Enter / A: on / off    O: open the mods folder    Esc / B: close");
}

const Panel mods_panel = { draw, key, NULL, mouse, closed };
