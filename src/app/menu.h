/* The window's menu bar (Windows, dark). The front end owns the settings; menu.c only builds the menu, reports which item was chosen and
   shows check marks. GPL-3.0-or-later. */
#pragma once
#include <SDL3/SDL.h>

enum {
    MI_PAUSE = 100, MI_TURBO, MI_RESET, MI_MUTE, MI_SHOT, MI_EXIT, MI_FOLDER,
    MI_VOL0 = 110,                                  /* + 0..4: 100, 75, 50, 25, 0 % */
    MI_STACKED = 120, MI_SIDE, MI_SWAP, MI_INTEGER, MI_SMOOTH, MI_FULL, MI_FPS, MI_PAUSE_BG,
    MI_SIZE1 = 130,                                 /* + scale - 1 */
    MI_LANG0 = 140,                                 /* + Settings.language: the system's, English, French, German, Italian, Spanish */
    MI_CONTROLS = 150, MI_OPEN_CONTROLS, MI_OPEN_SETTINGS, MI_ABOUT,
    MI_SAVE_EXPORT = 160, MI_SAVE_IMPORT, MI_BACKUPS,
    MI_SLOT1 = 170,                                  /* + 0..4: save slot 1..5 */
    MI_CHEATS = 180, MI_CHEATS_OFF,
    MI_SNAP_SAVE = 190, MI_SNAP_LOAD, MI_SNAPS, MI_SNAP_UNDO, MI_SNAP_AUTO,
    MI_BUG = 200, MI_DISCORD, MI_GITHUB, MI_UPDATE, MI_UPDATE_AUTO,
    MI_CLASSIC = 210, MI_ENHANCED, MI_RES1, MI_RES2, MI_RES4, MI_RES8, MI_HDTEXT,
    MI_MODS = 240,
    MI_WIDE = 220, MI_WCORNER = 221 /* ..224 */, MI_WSIZE = 225 /* ..227 */, MI_WOPACITY = 228 /* ..231 */, MI_WAUTO = 232,
};

void menu_init(SDL_Window *win);
void menu_show(int on);                             /* hidden in fullscreen */
void menu_check(int id, int on);
void menu_enable(int id, int on);                   /* greyed out when off */
int menu_poll(void);                                /* the next chosen item id, or 0 */
void menu_open_path(const char *path);              /* opens a folder or file with the shell */
void menu_message(const char *title, const char *text);
int menu_confirm(const char *title, const char *text);   /* Yes / No box: 1 = yes */
int menu_pick_file(int save, const char *title, const char *def_name, char *out, size_t n);   /* the system's open / save box for .sav files: 1 = chosen */
int menu_http_get(const char *host, const char *path, char *out, size_t n);   /* HTTPS GET with short timeouts: 1 = got a 200 reply (body in out) */
void menu_os_version(char *out, size_t n);          /* name and build of the operating system (bug report) */
void menu_relaunch(void);                           /* starts this program again, with the same command line and output */
