/* Save backups: <folder>\backups\<save name>_<date>-<time>_<why>.sav, made when the game starts, before a restore or an import and before the
   first cheat of a session. The newest 20 per save file are kept. F8 lists them; one can be put back. GPL-3.0-or-later. */
#include "panels.h"
#include "machine.h"
#include "menu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define KEEP 20
static int n, sel, top, valid[KEEP]; static char names[KEEP][260];

static const char *stem(void) {                                  /* the save file's name without folder and extension */
    static char s[200]; const char *p = app_save(), *f = strrchr(p, '/'), *g = strrchr(p, '\\');
    if (g > f) f = g;
    snprintf(s, sizeof s, "%s", f ? f + 1 : p); char *d = strrchr(s, '.'); if (d) *d = 0;
    return s;
}
static void folder(char *out, size_t size) { snprintf(out, size, "%sbackups", app_base()); }
static size_t read_save(const char *path, uint8_t *buf) {
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    size_t k = fread(buf, 1, 0x10000, f); fclose(f); return k;
}
static int newest_first(const void *a, const void *b) { return strcmp(*(const char *const *)b, *(const char *const *)a); }
static void scan(void) {                                         /* reads the list, newest first, and drops what is beyond KEEP */
    char dir[800], pattern[260]; folder(dir, sizeof dir); snprintf(pattern, sizeof pattern, "%s_2*.sav", stem());
    int count = 0; char **f = SDL_GlobDirectory(dir, pattern, SDL_GLOB_CASEINSENSITIVE, &count);
    n = 0;
    if (f) qsort(f, (size_t)count, sizeof *f, newest_first);
    for (int i = 0; f && i < count; i++) {
        if (n < KEEP) snprintf(names[n++], sizeof names[0], "%s", f[i]);
        else { char p[1100]; snprintf(p, sizeof p, "%s/%s", dir, f[i]); remove(p); }
    }
    SDL_free(f);
    static uint8_t buf[0x10000];
    for (int i = 0; i < n; i++) { char p[1100]; snprintf(p, sizeof p, "%s/%s", dir, names[i]); valid[i] = read_save(p, buf) == 0x10000 && rt_save_valid(buf); }
    if (sel >= n) sel = n ? n - 1 : 0;
}

int backup_make(const char *why) {
    static uint8_t cur[0x10000], last[0x10000];
    if (read_save(app_save(), cur) != 0x10000 || !rt_save_valid(cur)) return 1;       /* no save yet, or nothing valid in it */
    char dir[800], p[1100]; folder(dir, sizeof dir); SDL_CreateDirectory(dir);
    scan();
    if (n) { snprintf(p, sizeof p, "%s/%s", dir, names[0]); if (read_save(p, last) == 0x10000 && !memcmp(cur, last, sizeof cur)) return 1; }   /* the same as the newest */
    char stamp[40]; time_t now = time(NULL); strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", localtime(&now));
    snprintf(p, sizeof p, "%s/%s_%s_%s.sav", dir, stem(), stamp, why);
    for (int k = 2; k < 100 && SDL_GetPathInfo(p, NULL); k++) snprintf(p, sizeof p, "%s/%s_%s-%d_%s.sav", dir, stem(), stamp, k, why);      /* never over an earlier one */
    FILE *o = fopen(p, "wb"); if (!o) return 0;
    int ok = fwrite(cur, 1, sizeof cur, o) == sizeof cur; ok &= fclose(o) == 0;
    scan(); return ok;
}

static void restore(int button, int i) {
    if (button != 0 || i < 0 || i >= n) return;
    char dir[800], p[1100]; folder(dir, sizeof dir); snprintf(p, sizeof p, "%s/%s", dir, names[i]);
    static uint8_t chosen[0x10000]; char copy[1100]; snprintf(copy, sizeof copy, "%s.restore", app_save());
    if (read_save(p, chosen) != 0x10000) return;                  /* copied first: making the backup of the current save may drop the chosen one */
    FILE *o = fopen(copy, "wb"); if (!o) return;
    int ok = fwrite(chosen, 1, sizeof chosen, o) == sizeof chosen; ok &= fclose(o) == 0;
    backup_make("before-restore");
    const char *e = ok ? rt_save_import(copy) : "The file could not be written.";
    remove(copy);
    if (e) ask_open("Restore a backup", e, "OK", NULL, 0, NULL, 0); else app_restart();
}
static void key(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_UP: if (sel > 0) sel--; break;
    case SDL_SCANCODE_DOWN: if (sel + 1 < n) sel++; break;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_KP_ENTER:
        if (n && valid[sel]) { char m[600]; snprintf(m, sizeof m, "Put this backup back as your save?\n%s\n\nYour current save is backed up first. The game starts again: anything not saved in the game is lost.", names[sel]);
            ask_open("Restore a backup", m, "Restore", "Cancel", 1, restore, sel); } break;
    case SDL_SCANCODE_O: { char d[800]; folder(d, sizeof d); SDL_CreateDirectory(d); menu_open_path(d); break; }
    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_F8: panel_close(); break;
    default: break;
    }
}
static void mouse(float x, float y, int click) {
    int r = ui_row_at(x, y);
    if (r >= 0 && r < n) { sel = r; if (click) key(SDL_SCANCODE_RETURN); }
    else if (click && !ui_inside(x, y)) panel_close();
}
static void draw(void) {
    static UiRow rows[KEEP]; static char lab[KEEP][160];
    static int listed; if (!listed) { scan(); listed = 1; }
    if (!n) { UiRow r = { "No backups yet (one is made each time the game starts).", NULL, 0, -1, 0, 1, 0, 0 };
        ui_list("Save backups", stem(), &r, 1, 0, &top, NULL, "O: open the folder    Esc / B: close"); return; }
    size_t skip = strlen(stem()) + 1;
    for (int i = 0; i < n; i++) {                                /* <name>_YYYYmmdd-HHMMSS_<why>.sav -> "2026-12-11  14:03:22   before restore" */
        const char *t = names[i] + skip; char why[60] = ""; const char *u = strchr(t, '_');
        if (u) { snprintf(why, sizeof why, "%s", u + 1); char *d = strrchr(why, '.'); if (d) *d = 0; for (char *q = why; *q; q++) if (*q == '-') *q = ' '; }
        if (strlen(t) >= 15) snprintf(lab[i], sizeof lab[0], "%.4s-%.2s-%.2s  %.2s:%.2s:%.2s   %s", t, t + 4, t + 6, t + 9, t + 11, t + 13, why);
        else snprintf(lab[i], sizeof lab[0], "%s", t);
        rows[i] = (UiRow){ lab[i], valid[i] ? NULL : "broken", 0, -1, 0, !valid[i], 0, 0 };
    }
    ui_list("Save backups", stem(), rows, n, sel, &top, "Made when the game starts, before a restore and before an import. The newest 20 are kept in the backups folder.",
            "Enter / A: restore    O: open the folder    Esc / B: close");
}
static void closed(void) { n = 0; }

const Panel backups_panel = { draw, key, NULL, mouse, closed };
