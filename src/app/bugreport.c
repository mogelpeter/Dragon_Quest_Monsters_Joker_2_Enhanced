/* Bug report (Help > Report a bug, F10): what is needed to see and repeat a problem, in one zip: both screens, a snapshot of the running game,
   the save file, the settings, some facts about the PC and what was chosen in the menu before. The player then picks where to send it; the game
   itself sends nothing. No names, no folders, no ROM. GPL-3.0-or-later. */
#include "panels.h"
#include "cheats.h"
#include "machine.h"
#include "menu.h"
#include "report.h"
#include "settings.h"
#include "../core/snapshot.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define REPO_URL "https://github.com/mogelpeter/Dragon_Quest_Monsters_Joker_2_Enhanced"
#define DISCORD_URL "https://discord.gg/Vb48qwrg9B"

static struct { Uint64 ms; int id; } act[40]; static unsigned act_n;      /* the last things chosen (menu or key), oldest overwritten */
static char folder[800], info[6000], brief[500];

void report_note(int id) { act[act_n % 40].ms = SDL_GetTicks(); act[act_n++ % 40].id = id; }
static void add(const char *fmt, ...) {
    size_t n = strlen(info); va_list ap; va_start(ap, fmt); vsnprintf(info + n, sizeof info - n, fmt, ap); va_end(ap);
}
static void describe(void) {
    char os[120], game[5] = { 0 }; menu_os_version(os, sizeof os); memcpy(game, ram + 0x3FFE00 + 0xC, 4); info[0] = 0;
    snprintf(brief, sizeof brief, "Version %s, game %s, %s\n", app_version(), game, os);
    add("Dragon Quest Monsters: Joker 2 Enhanced %s\nGame code: %s\nSystem: %s\nCPU threads: %d, RAM: %d MB\nVideo: %s, audio: %s\n", app_version(), game, os,
        SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM(), SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "?", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "none");
    add("Running for %u s, ARM9 pc %08X, ARM7 pc %08X, game is saving: %d, a save was refused: %d\n", (unsigned)(SDL_GetTicks() / 1000), (unsigned)arm9_ctx.pc, (unsigned)arm7_ctx.pc,
        rt_save_idle() < 30, rt_save_refused());
    add("Save slot %d, language %d (all settings: settings.txt)\n\nCheats on:", g_set.save_slot, rt_language);
    int any = 0;
    for (int i = 0; i < g_ncheats && strlen(info) < 4000; i++) if (g_cheats[i].on && !g_cheats[i].folder) { add("%s %s", any ? "," : "", g_cheats[i].name); any = 1; }
    add("%s\n\nChosen before (seconds since the start, menu item ids of menu.h):\n", any ? "" : " none");
    for (unsigned i = act_n > 40 ? act_n - 40 : 0; i < act_n; i++) add("  %6.1f  %d\n", act[i % 40].ms / 1000.0, act[i % 40].id);
}
static void url_encode(const char *in, char *out, size_t n) {
    static const char hex[] = "0123456789ABCDEF"; size_t o = 0;
    for (; *in && o + 4 < n; in++) { unsigned char c = (unsigned char)*in;
        if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_' || c == '.') out[o++] = (char)c;
        else { out[o++] = '%'; out[o++] = hex[c >> 4]; out[o++] = hex[c & 15]; } }
    out[o] = 0;
}
static void send(int where, int unused) {                        /* 0 Discord, 1 GitHub, 2 or cancelled: only the file */
    (void)unused;
    app_open(folder);
    if (where != 0 && where != 1) return;
    char body[900]; snprintf(body, sizeof body, "**What happened?**\n\n\n**What did you expect?**\n\n\n**How to repeat it**\n\n\n```\n%s```\n", brief);
    if (where == 0) {
        SDL_SetClipboardText(body); app_open(DISCORD_URL);
        notice("Report a bug", "The text of the report is in the clipboard: paste it on Discord (Ctrl+V) and drag the .zip from the opened folder into the same message.");
    } else {
        char encoded[1800], url[2000]; url_encode(body, encoded, sizeof encoded);
        snprintf(url, sizeof url, REPO_URL "/issues/new?title=Bug%%3A%%20&labels=bug&body=%s", encoded); app_open(url);
        notice("Report a bug", "Describe what happened in the form that opened and drag the .zip from the opened folder into it.");
    }
}
static int screens_png(const char *path) {
    static uint32_t both[256 * 384];
    memcpy(both, app_screen(0), 256 * 192 * 4); memcpy(both + 256 * 192, app_screen(1), 256 * 192 * 4);
    SDL_Surface *s = SDL_CreateSurfaceFrom(256, 384, SDL_PIXELFORMAT_XRGB8888, both, 256 * 4); int ok = s && SDL_SavePNG(s, path);
    SDL_DestroySurface(s); return ok;
}
void report_bug(void) {
    char dir[800], f[900], zip_path[900], stamp[40]; time_t now = time(NULL); strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", localtime(&now));
    snprintf(dir, sizeof dir, "%sbugreports", app_base()); SDL_CreateDirectory(dir);
    snprintf(folder, sizeof folder, "%sbugreports/%s", app_base(), stamp); SDL_CreateDirectory(folder);
    snprintf(zip_path, sizeof zip_path, "%s/dqm-bugreport-%s.zip", folder, stamp);
    Zip z; int ok = zip_open(&z, zip_path);
    if (ok) {
        rt_save_flush(); describe();
        snprintf(f, sizeof f, "%s/game.dqms", folder); const char *se = rt_snap_write(f, app_version(), app_screen(0), app_screen(1));
        if (se) add("\nNo snapshot: %s\n", se); else zip_add_file(&z, "game.dqms", f);
        SDL_RemovePath(f);
        zip_add(&z, "info.txt", info, strlen(info));
        snprintf(f, sizeof f, "%ssettings.ini", app_base()); zip_add_file(&z, "settings.txt", f);     /* (holds no paths) */
        snprintf(f, sizeof f, "%s/screenshot.png", folder); if (screens_png(f)) zip_add_file(&z, "screenshot.png", f);     /* stays beside the zip, to show in a post */
        zip_add_file(&z, "save.sav", app_save());
        snprintf(f, sizeof f, "%s.refused", app_save()); zip_add_file(&z, "save.refused.sav", f);
        ok = zip_close(&z);
    }
    if (!ok) { SDL_RemovePath(zip_path); ask_open("Report a bug", "The report could not be written. Is the disk full or the game folder write-protected?", "OK", NULL, 0, NULL, 0); return; }
    ask_open("Report a bug", "One file with what is needed to find the problem was made: a picture of both screens, a snapshot of the game as it is now, your save file, your settings and some facts about the PC (not your name, no folders, not the ROM).\n\nNothing was sent. Where do you want to report it? The folder with the file opens too: drag the .zip into your post and write what happened.", "Discord", "GitHub", 0, send, 0);
    ask_third("Only the file");
}
