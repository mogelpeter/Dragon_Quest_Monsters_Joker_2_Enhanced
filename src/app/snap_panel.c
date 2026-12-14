/* Snapshots (save states, ../core/snapshot.h): <folder>\snapshots\<save name>\slot1..8, auto1..3 and undo .dqms. Taken and loaded between two
   frames, never while the game writes its save (they wait for it). A snapshot never changes the save file. GPL-3.0-or-later. */
#include "panels.h"
#include "machine.h"
#include "menu.h"
#include "settings.h"
#include "../core/snapshot.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#define SLOTS 8
#define AUTOS 3
#define UNDO (SLOTS + AUTOS)                                     /* "before the last load" */
#define ENTRIES (UNDO + 1)

static int sel, top, have[ENTRIES], pending_take = -1, pending_load = -1, pending_quiet;
static SnapInfo info[ENTRIES];
static unsigned auto_frames;

static const char *stem(void) {                                  /* the save file's name: each save slot has its own snapshots */
    static char s[200]; const char *p = app_save(), *f = strrchr(p, '/'), *g = strrchr(p, '\\');
    if (g > f) f = g;
    snprintf(s, sizeof s, "%s", f ? f + 1 : p); char *d = strrchr(s, '.'); if (d) *d = 0;
    return s;
}
static void folder(char *out, size_t n) { snprintf(out, n, "%ssnapshots/%s", app_base(), stem()); }
static void path_of(int e, char *out, size_t n) {
    char d[800]; folder(d, sizeof d);
    if (e < SLOTS) snprintf(out, n, "%s/slot%d.dqms", d, e + 1); else if (e < UNDO) snprintf(out, n, "%s/auto%d.dqms", d, e - SLOTS + 1); else snprintf(out, n, "%s/undo.dqms", d);
}
static const char *name_of(int e) {
    static char s[40];
    if (e < SLOTS) snprintf(s, sizeof s, "Slot %d", e + 1); else if (e < UNDO) snprintf(s, sizeof s, "Auto %d", e - SLOTS + 1); else snprintf(s, sizeof s, "Undo load");
    return s;
}
static void when(int e, char *out, size_t n, const char *fmt) { time_t t = (time_t)info[e].when; struct tm *tm = localtime(&t); if (!tm || !strftime(out, n, fmt, tm)) snprintf(out, n, "?"); }
static void scan_one(int e) { char p[1000]; path_of(e, p, sizeof p); have[e] = rt_snap_info(p, &info[e]) == NULL; }
static void scan(void) { for (int e = 0; e < ENTRIES; e++) scan_one(e); }
static int busy(void) { return rt_save_idle() < 30; }            /* the game is writing its save: a snapshot now would catch it half way */

static void take(int e, int quiet) {
    if (e < 0 || e >= ENTRIES) return;
    if (busy()) { pending_take = e; pending_quiet = quiet; if (!quiet) notice("Snapshot", "The game is saving: the snapshot is taken as soon as it has finished."); return; }
    char d[800], p[1000]; folder(d, sizeof d); SDL_CreateDirectory(d); path_of(e, p, sizeof p);
    const char *err = rt_snap_write(p, app_version(), app_screen(0), app_screen(1));
    scan_one(e);
    if (err) { ask_open("Snapshot", err, "OK", NULL, 0, NULL, 0); return; }
    if (e < SLOTS && g_set.snap_slot != e + 1) { g_set.snap_slot = e + 1; settings_save(); }
    if (!quiet) { char m[200]; snprintf(m, sizeof m, "The game as it is now is in %s. F7 loads it, Shift+F5 lists all snapshots.", name_of(e)); notice("Snapshot taken", m); }
}
void snap_take(int slot) { take(slot, 0); }
void snap_load(int e) {
    if (e < 0 || e >= ENTRIES) return;
    scan_one(e);
    if (!have[e]) { char m[200]; snprintf(m, sizeof m, "%s is empty. F5 takes a snapshot.", name_of(e)); notice("Snapshots", m); return; }
    if (busy()) { pending_load = e; notice("Snapshot", "The game is saving: the snapshot is loaded as soon as it has finished."); return; }
    rt_save_flush();                                             /* the save file is up to date before the game changes under it */
    char d[800], p[1000], u[1000], fresh[1100]; folder(d, sizeof d); SDL_CreateDirectory(d); path_of(e, p, sizeof p); path_of(UNDO, u, sizeof u); snprintf(fresh, sizeof fresh, "%s.new", u);
    const char *kept = rt_snap_write(fresh, app_version(), app_screen(0), app_screen(1));       /* the game as it is now, for "Undo the last load" */
    char m[700];
    if (rt_snap_load(p, app_version(), m, sizeof m)) { remove(fresh); ask_open("Snapshot", m, "OK", NULL, 0, NULL, 0); return; }
    if (!kept) { remove(u); rename(fresh, u); }
    app_state_loaded(); auto_frames = 0; scan_one(UNDO);
    if (e < SLOTS && g_set.snap_slot != e + 1) { g_set.snap_slot = e + 1; settings_save(); }
    char w[40], t[300]; when(e, w, sizeof w, "%Y-%m-%d %H:%M:%S");
    snprintf(t, sizeof t, "%s (%s). %s", name_of(e), w, e == UNDO ? "Loading it again goes back." : "Game > Snapshots > Undo the last load goes back.");
    notice("Snapshot loaded", t);
}
void snap_quick(int load) { if (load) snap_load(g_set.snap_slot - 1); else take(g_set.snap_slot - 1, 0); }
void snap_undo(void) { snap_load(UNDO); }
void snap_frame(void) {
    if (pending_take >= 0 && !busy()) { int e = pending_take; pending_take = -1; take(e, pending_quiet); }
    if (pending_load >= 0 && !busy()) { int e = pending_load; pending_load = -1; snap_load(e); }
    if (g_set.snap_auto && ++auto_frames >= (unsigned)g_set.snap_auto * 3600u) {     /* minutes of play at 60 frames a second */
        auto_frames = 0; int e = SLOTS; int64_t oldest = INT64_MAX;
        for (int k = SLOTS; k < UNDO; k++) { scan_one(k); if (!have[k]) { e = k; break; } if (info[k].when < oldest) { oldest = info[k].when; e = k; } }
        take(e, 1);
    }
}

static void replace_answer(int b, int e) { if (b == 0) take(e, 0); }
static void delete_answer(int b, int e) { if (b == 0) { char p[1000]; path_of(e, p, sizeof p); remove(p); scan_one(e); } }
static void key(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_UP: if (sel > 0) sel--; break;
    case SDL_SCANCODE_DOWN: if (sel + 1 < ENTRIES) sel++; break;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_KP_ENTER:
        if (have[sel]) { int e = sel; panel_close(); snap_load(e); }
        else if (sel < SLOTS) take(sel, 0);
        break;
    case SDL_SCANCODE_S:
        if (sel >= SLOTS) break;
        if (have[sel]) { char w[40], m[300]; when(sel, w, sizeof w, "%Y-%m-%d %H:%M:%S"); snprintf(m, sizeof m, "Replace the snapshot in %s (made %s) with the game as it is now?", name_of(sel), w);
            ask_open("Snapshot", m, "Replace", "Cancel", 1, replace_answer, sel); }
        else take(sel, 0);
        break;
    case SDL_SCANCODE_DELETE: case SDL_SCANCODE_BACKSPACE:
        if (have[sel]) { char m[200]; snprintf(m, sizeof m, "Delete the snapshot in %s? (Your save file is not touched.)", name_of(sel)); ask_open("Snapshot", m, "Delete", "Cancel", 1, delete_answer, sel); }
        break;
    case SDL_SCANCODE_O: { char d[800]; folder(d, sizeof d); SDL_CreateDirectory(d); menu_open_path(d); break; }
    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_F5: panel_close(); break;
    default: break;
    }
}
static void mouse(float x, float y, int click) {
    int r = ui_row_at(x, y);
    if (r >= 0 && r < ENTRIES) { sel = r; if (click) key(SDL_SCANCODE_RETURN); }
    else if (click && !ui_inside(x, y)) panel_close();
}
static int scanned;
static void draw(void) {
    static UiRow rows[ENTRIES]; static char lab[ENTRIES][60], right[ENTRIES][40], note[600];
    if (!scanned) { scan(); scanned = 1; }
    for (int e = 0; e < ENTRIES; e++) {
        int quick = e < SLOTS && e + 1 == g_set.snap_slot;
        snprintf(lab[e], sizeof lab[0], "%s%s", name_of(e), quick ? " (F5)" : "");
        if (have[e]) when(e, right[e], sizeof right[0], "%m-%d %H:%M"); else snprintf(right[e], sizeof right[0], "empty");
        rows[e] = (UiRow){ lab[e], right[e], 0, -1, 0, !have[e] && e >= SLOTS, have[e] && info[e].other_format, quick };
    }
    if (!have[sel]) snprintf(note, sizeof note, "%s", sel < SLOTS ? "Empty. Enter / A or S takes a snapshot of the game as it is now." : sel < UNDO ? "Taken by itself every few minutes of play (Game > Snapshots)." : "Undo load: the game as it was before a snapshot was loaded.");
    else {
        char w[40]; when(sel, w, sizeof w, "%Y-%m-%d %H:%M:%S"); unsigned long long sec = info[sel].frames * 263ull * 355 * 6 / 33513982ull;
        snprintf(note, sizeof note, "Taken %s, %llu:%02llu:%02llu after the game was started.%s Loading it never changes your save file.", w, sec / 3600, sec / 60 % 60, sec % 60,
                 info[sel].other_format ? " Made by another version: this one cannot load it." : "");
    }
    ui_list("Snapshots", stem(), rows, ENTRIES, sel, &top, note,
            sel < SLOTS ? "Enter / A: load    S / Y: take here    Del: delete    O: folder    Esc / B: close" : "Enter / A: load    Del: delete    O: folder    Esc / B: close");
    if (have[sel]) ui_list_image(info[sel].preview, SNAP_PREV_W, SNAP_PREV_H);
}
static void closed(void) { scanned = 0; }

const Panel snap_panel = { draw, key, NULL, mouse, closed };
