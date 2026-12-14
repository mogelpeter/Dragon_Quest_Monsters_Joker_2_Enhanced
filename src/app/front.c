/* SDL3 front end: a window with both DS screens and a menu bar, keyboard / gamepad / mouse as touch screen, sound and the save file. GPL-3.0-or-later.
   usage: dqm [<extracted-dir> <rom.nds> [save-file]]     without arguments: extracted/, the .nds in roms/ it was built from and dqm.sav in the
   folder above the program's. settings.ini, controls.ini and screenshots/ lie next to the save file.
   env (tests): DQM_EXIT=<frames> quits after that many, unthrottled and without questions; DQM_WINSHOT=<file.png> the window's last picture;
   DQM_MENU="<tick>:<menu id>,..." chooses menu items, DQM_KEYS="<tick>:<SDL scancode>,..." presses keys (a tick is a pass of the main loop,
   one frame of the game while no panel is open; DQM_EXIT counts ticks too). */
#include "machine.h"
#include "menu.h"
#include "panels.h"
#include "mods.h"
#include "cheats.h"
#include "settings.h"
#include <SDL3/SDL.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define APP_TITLE "Dragon Quest Monsters: Joker 2 Enhanced"
#define APP_VERSION "0.1.0"                                   /* follows VERSION (release/make_release.py) */

static SDL_Window *win; static SDL_Renderer *ren; static SDL_Texture *tex[2];
static uint32_t fb[2][256 * 192];
static SDL_Texture *texhi[2]; static int texhi_size[2];          /* Enhanced: a screen with its 3D at hi-res */
static Uint64 mouse_moved;                                       /* widescreen: when the mouse last moved (dynamic small screen) */
static SDL_Gamepad *pad;
static SDL_AudioStream *astream;
static char base[700];                                            /* folder of settings.ini, controls.ini and screenshots */
static int running = 1, paused, turbo, focused = 1, relaunch, swallow, headless;
static char savefile_path[800];
static int eu = 1;                                                /* the European release has the game in five languages, the USA one in English only */

const char *app_base(void) { return base; }
const char *app_save(void) { return savefile_path; }
void app_restart(void) { relaunch = 1; running = 0; }
void app_quit(void) { running = 0; }
void app_open(const char *path) { if (headless) fprintf(stderr, "open: %s\n", path); else menu_open_path(path); }
const uint32_t *app_screen(int s) { return fb[s]; }
const char *app_version(void) { return APP_VERSION; }
void app_state_loaded(void) {
    if (astream) SDL_ClearAudioStream(astream);
    swallow = 1;
    if (eu && g_set.language && rt_language != g_set.language && rt_language >= 1 && rt_language <= 5) { g_set.language = rt_language; settings_save(); }   /* the texts in memory are in the snapshot's language */
}

static void fail(const char *msg) { fprintf(stderr, "%s\n", msg); if (!headless) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, APP_TITLE, msg, win); exit(2); }

static size_t load(const char *dir, const char *name, uint8_t *dst, size_t max) {
    char path[800]; snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "rb"); if (!f) { char m[900]; snprintf(m, sizeof m, "Cannot open %s.\nExtract your ROM with ndsx first.", path); fail(m); }
    size_t n = fread(dst, 1, max, f); fclose(f); return n;
}

/* what the firmware and the BIOS leave behind before the game starts */
static void boot(const char *dir, const char *rom, const char *save) {
    load(dir, "arm7.bin", ram + 0x380000, 0x80000);
    load(dir, "header.bin", ram + 0x3FFE00, 0x200);
    uint32_t chip = CARD_CHIP_ID; memcpy(ram + 0x3FF800, &chip, 4); memcpy(ram + 0x3FFC00, &chip, 4);
    uint16_t normal = 1; memcpy(ram + 0x3FFC40, &normal, 2);
    FILE *r = fopen(rom, "rb"); if (!r) fail("Cannot open the ROM.");
    rt_card_set_rom(r);
    { char code[5] = { 0 }, mods[800]; memcpy(code, ram + 0x3FFE00 + 0xC, 4);      /* mods: their files over the ROM's (read once, before the game starts) */
      snprintf(mods, sizeof mods, "%smods", base); SDL_CreateDirectory(mods);
      if (rt_mods_scan(mods, code, APP_VERSION, g_set.mods_off)) rt_mods_apply(r); }
    wramcnt = 3;
    rt_save_init(save); atexit(rt_save_flush);                  /* also written when the runtime stops with an error */
    arm9_init(dir); arm7_init();
}

/* the game code (header offset 0x0C) of a ROM or of an unpacked header.bin */
static void game_code(const char *path, char code[5]) {
    memset(code, 0, 5);
    FILE *f = fopen(path, "rb"); if (!f) return;
    if (fseek(f, 0x0C, SEEK_SET) || fread(code, 1, 4, f) != 4) memset(code, 0, 5);
    fclose(f);
}
/* the ROM in <root>roms that the game in <dir> was built from (game.nds, the installer's copy, goes first) */
static void find_rom(const char *root, const char *dir, char *rom, size_t max) {
    char path[900], want[5], have[5], roms[700];
    snprintf(path, sizeof path, "%s/header.bin", dir); game_code(path, want);
    if (!want[0]) { char m[900]; snprintf(m, sizeof m, "Cannot open %s.\nExtract your ROM with ndsx first.", path); fail(m); }
    snprintf(roms, sizeof roms, "%sroms", root);
    snprintf(rom, max, "%s/game.nds", roms); game_code(rom, have);
    if (!strcmp(have, want)) return;
    int n = 0; char **found = SDL_GlobDirectory(roms, "*.nds", SDL_GLOB_CASEINSENSITIVE, &n);
    for (int i = 0; found && i < n; i++) {
        snprintf(rom, max, "%s/%s", roms, found[i]); game_code(rom, have);
        if (!strcmp(have, want)) { SDL_free(found); return; }
    }
    char m[900]; snprintf(m, sizeof m, "No ROM with the game code %s in %s.\nThe game was built from that release: put its .nds file there.", want, roms); fail(m);
}

static int system_language(void) {
    static const struct { const char *code; int id; } known[] = { { "en", 1 }, { "fr", 2 }, { "de", 3 }, { "it", 4 }, { "es", 5 } };
    int n = 0, id = 1; SDL_Locale **l = SDL_GetPreferredLocales(&n);
    if (l && n) for (int i = 0; i < 5; i++) if (!strcmp(l[0]->language, known[i].code)) id = known[i].id;
    SDL_free(l); return id;
}

static void run_frame(void) {
    for (int line = 0; line < 263; line++) {
        for (int k = 0; k < 16; k++) {                          /* fine interleaving: the CPUs poll each other */
            cpu_run_slice(&arm9_ctx, 50);
            cpu_run_slice(&arm7_ctx, 25);
        }
        machine_tick();
    }
}

/* ---- sound: the game makes one frame at a time, the card takes blocks at its own pace. A cushion is kept queued and the playback speed
   follows the queue (within 0.8 percent), so it neither drains nor grows when the two clocks differ. ---- */
#define AU_TARGET (32768 * 80 / 1000)
static void audio_pump(int idle) {
    static int16_t buf[4096 * 2]; static const int16_t zero[1024 * 2]; static double avg = AU_TARGET;
    int n = audio_drain(buf, 4096);
    if (!astream) return;
    if (idle) { SDL_ClearAudioStream(astream); return; }         /* paused / fast forward: drop the samples */
    int q = SDL_GetAudioStreamQueued(astream) / 4;
    if (q == 0 || q > AU_TARGET * 3) {                           /* start, an underrun or far too much queued: back to the cushion */
        SDL_ClearAudioStream(astream);
        for (int need = AU_TARGET; need > 0; need -= 1024) SDL_PutAudioStreamData(astream, zero, (need < 1024 ? need : 1024) * 4);
        avg = AU_TARGET;
    }
    SDL_PutAudioStreamData(astream, buf, n * 4);
    avg += (SDL_GetAudioStreamQueued(astream) / 4 - avg) * 0.02;
    double r = 1.0 + (avg - AU_TARGET) / AU_TARGET * 0.04;
    SDL_SetAudioStreamFrequencyRatio(astream, (float)fmin(1.008, fmax(0.992, r)));
}

/* ---- input: KEYINPUT bits 0-9 = A B Select Start Right Left Up Down R L, 10 / 11 = X / Y ---- */
static unsigned keys_now(void) {
    const bool *k = SDL_GetKeyboardState(NULL); unsigned m = 0;
    for (int i = 0; i < K_COUNT; i++) if (k[k_scancode[i]] || (pad && k_pad[i] >= 0 && SDL_GetGamepadButton(pad, (SDL_GamepadButton)k_pad[i]))) m |= 1u << i;
    if (pad) {                                                   /* the left stick as a second D-pad */
        int x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX), y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
        if (x > 16000) m |= 1u << K_RIGHT; if (x < -16000) m |= 1u << K_LEFT; if (y < -16000) m |= 1u << K_UP; if (y > 16000) m |= 1u << K_DOWN;
    }
    static unsigned held;                                        /* what closed a menu or a question reaches the game only after it is let go */
    if (swallow) { held = m; swallow = 0; }
    held &= m;
    return m & ~held;
}

/* ---- layout: the two screens in a picture of 256x384 (stacked), 512x192 (side by side) or 512x288 (widescreen: one big, one small) ---- */
static void layout_size(int *w, int *h) { *w = g_set.layout == LAYOUT_STACKED ? 256 : 512; *h = g_set.layout == LAYOUT_STACKED ? 384 : g_set.layout == LAYOUT_SIDE ? 192 : 288; }
static SDL_FRect screen_rect(int s) {                            /* where the DS screen s (0 = top, 1 = bottom) is shown */
    int place = s ^ g_set.swap_screens;
    if (g_set.layout == LAYOUT_WIDE) {                           /* the big one in the middle (4:3 in 16:9), the other small in a corner */
        if (!place) { SDL_FRect big = { 64, 0, 384, 288 }; return big; }
        float w = 384.0f * g_set.wide_size / 100.0f, h = w * 0.75f, m = 4;
        SDL_FRect small = { (g_set.wide_corner & 1) ? 512 - w - m : m, (g_set.wide_corner & 2) ? m : 288 - h - m, w, h }; return small;
    }
    SDL_FRect r = { g_set.layout == LAYOUT_SIDE ? place * 256.0f : 0, g_set.layout == LAYOUT_SIDE ? 0 : place * 192.0f, 256, 192 }; return r;
}
static void apply_layout(void) {
    int w, h; layout_size(&w, &h);
    SDL_SetRenderLogicalPresentation(ren, w, h, g_set.integer_scaling ? SDL_LOGICAL_PRESENTATION_INTEGER_SCALE : SDL_LOGICAL_PRESENTATION_LETTERBOX);
    for (int s = 0; s < 2; s++) SDL_SetTextureScaleMode(tex[s], g_set.smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
    if (!g_set.fullscreen) SDL_SetWindowSize(win, w * g_set.window_scale, h * g_set.window_scale);
}

static void touch_update(void) {                                 /* left mouse button on the bottom DS screen */
    float wx, wy, x, y; Uint32 b = SDL_GetMouseState(&wx, &wy);
    SDL_RenderCoordinatesFromWindow(ren, wx, wy, &x, &y);
    SDL_FRect r = screen_rect(1);
    touch_down = focused && (b & SDL_BUTTON_LMASK) && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
    if (touch_down) { touch_x = (int)((x - r.x) * 256 / r.w); touch_y = (int)((y - r.y) * 192 / r.h); }
}

static void draw(void) {
    rt_render_screens(fb[0], fb[1]);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255); SDL_RenderClear(ren);
    SDL_Texture *show[2];
    for (int s = 0; s < 2; s++) {
        SDL_UpdateTexture(tex[s], NULL, fb[s], 256 * 4); show[s] = tex[s];
        if (rt_hires_has[s]) {                                   /* Enhanced: this screen with its 3D at hi-res */
            if (!texhi[s] || texhi_size[s] != rt_hires_scale) {
                if (texhi[s]) SDL_DestroyTexture(texhi[s]);
                texhi[s] = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, 256 * rt_hires_scale, 192 * rt_hires_scale); texhi_size[s] = rt_hires_scale;
            }
            if (texhi[s]) { SDL_SetTextureScaleMode(texhi[s], g_set.smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_PIXELART); SDL_UpdateTexture(texhi[s], NULL, rt_hires_buf[s], 256 * 4 * rt_hires_scale); show[s] = texhi[s]; }
        }
    }
    int small = g_set.layout == LAYOUT_WIDE ? 1 ^ g_set.swap_screens : -1;       /* the DS screen that is the small one */
    for (int k = 0; k < 2; k++) {                                /* the small one last: it lies over the big one */
        int s = small == 0 ? 1 - k : k; SDL_FRect r = screen_rect(s);
        SDL_SetTextureBlendMode(show[s], SDL_BLENDMODE_BLEND); SDL_SetTextureAlphaMod(show[s], 255);
        if (s == small) {
            if (g_set.wide_autohide && !touch_down && SDL_GetTicks() - mouse_moved > 3000) continue;
            SDL_SetTextureAlphaMod(show[s], (Uint8)(g_set.wide_opacity * 255 / 100));
        }
        SDL_RenderTexture(ren, show[s], NULL, &r);
    }
}

/* ---- menu ---- */
static void screenshot(void) {                                   /* both screens at DS size, arranged as in the window */
    int w, h; layout_size(&w, &h);
    SDL_Surface *out = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_XRGB8888); if (!out) return;
    for (int s = 0; s < 2; s++) {
        SDL_FRect f = screen_rect(s); SDL_Rect r = { (int)f.x, (int)f.y, (int)f.w, (int)f.h };
        SDL_Surface *src = SDL_CreateSurfaceFrom(256, 192, SDL_PIXELFORMAT_XRGB8888, fb[s], 256 * 4);
        if (src) { SDL_BlitSurfaceScaled(src, NULL, out, &r, SDL_SCALEMODE_NEAREST); SDL_DestroySurface(src); }
    }
    char dir[800], path[900], ts[32]; time_t now = time(NULL);
    snprintf(dir, sizeof dir, "%sscreenshots", base); SDL_CreateDirectory(dir);
    strftime(ts, sizeof ts, "%Y%m%d-%H%M%S", localtime(&now));
    for (int n = 1; n < 100; n++) {                              /* never over an earlier one */
        snprintf(path, sizeof path, n == 1 ? "%s/dqm-%s.png" : "%s/dqm-%s-%d.png", dir, ts, n);
        if (!SDL_GetPathInfo(path, NULL)) break;
    }
    if (!SDL_SavePNG(out, path)) fprintf(stderr, "screenshot: %s\n", SDL_GetError());
    SDL_DestroySurface(out);
}

static void sync_menu(void) {
    static const int volumes[5] = { 100, 75, 50, 25, 0 };
    menu_check(MI_PAUSE, paused); menu_check(MI_TURBO, turbo); menu_check(MI_MUTE, g_set.mute);
    for (int i = 0; i < 5; i++) menu_check(MI_VOL0 + i, g_set.volume == volumes[i]);
    for (int i = 0; i < 6; i++) { menu_check(MI_LANG0 + i, eu && g_set.language == i); menu_enable(MI_LANG0 + i, eu); }
    for (int i = 0; i < 8; i++) menu_check(MI_SIZE1 + i, g_set.window_scale == i + 1);
    menu_check(MI_STACKED, g_set.layout == LAYOUT_STACKED); menu_check(MI_SIDE, g_set.layout == LAYOUT_SIDE); menu_check(MI_WIDE, g_set.layout == LAYOUT_WIDE); menu_check(MI_SWAP, g_set.swap_screens);
    menu_check(MI_CLASSIC, g_set.res3d == 1); menu_check(MI_ENHANCED, g_set.res3d > 1); menu_check(MI_RES1, g_set.res3d == 1); menu_check(MI_RES2, g_set.res3d == 2); menu_check(MI_RES4, g_set.res3d == 4); menu_check(MI_RES8, g_set.res3d == 8);
    { static const int sizes[3] = { 25, 33, 50 }, alphas[4] = { 100, 75, 50, 25 };
      for (int i = 0; i < 4; i++) { menu_check(MI_WCORNER + i, g_set.wide_corner == i); menu_check(MI_WOPACITY + i, g_set.wide_opacity == alphas[i]); }
      for (int i = 0; i < 3; i++) menu_check(MI_WSIZE + i, g_set.wide_size == sizes[i]); }
    menu_check(MI_WAUTO, g_set.wide_autohide);
    menu_check(MI_HDTEXT, g_set.hd_text); menu_check(MI_INTEGER, g_set.integer_scaling); menu_check(MI_SMOOTH, g_set.smooth); menu_check(MI_FULL, g_set.fullscreen);
    menu_check(MI_SNAP_AUTO, g_set.snap_auto > 0); menu_check(MI_UPDATE_AUTO, g_set.update_check);
    menu_check(MI_FPS, g_set.show_fps); menu_check(MI_PAUSE_BG, g_set.pause_unfocused);
    for (int i = 0; i < 5; i++) menu_check(MI_SLOT1 + i, g_set.save_slot == i + 1);
}

static void set_fullscreen(void) {
    menu_show(!g_set.fullscreen);
    SDL_SetWindowFullscreen(win, g_set.fullscreen != 0);
    if (!g_set.fullscreen) apply_layout();
}
static int ask(const char *title, const char *text) { swallow = 1; return headless || menu_confirm(title, text); }

/* a file chosen by the player; DQM_PICK (tests) answers for the system's box */
static int pick(int save, const char *title, const char *def_name, char *out, size_t n) {
    swallow = 1;
    if (headless) { const char *p = getenv("DQM_PICK"); if (p) snprintf(out, n, "%s", p); return p != NULL; }
    return menu_pick_file(save, title, def_name, out, n);
}
static void save_export(void) {
    char out[1024], def[64]; time_t now = time(NULL); strftime(def, sizeof def, "dqm-save-%Y%m%d.sav", localtime(&now));
    if (!pick(1, "Export the save file", def, out, sizeof out)) return;
    const char *e = rt_save_export(out);
    ask_open("Export save file", e ? e : "The save file was exported. It holds what was last saved in the game.", "OK", NULL, 0, NULL, 0);
}
static void save_import(void) {
    char in[1024];
    if (!pick(0, "Import a save file", NULL, in, sizeof in)) return;
    if (!ask("Import save file", "Replace your current save with this file? The current save is backed up first, and the game starts again.")) return;
    backup_make("before-import");
    const char *e = rt_save_import(in);
    if (e) ask_open("Import save file", e, "OK", NULL, 0, NULL, 0); else app_restart();
}

static void handle(int id) {
    char path[800];
    report_note(id);
    int resize = 0;
    if (id >= MI_VOL0 && id < MI_VOL0 + 5) { g_set.volume = 100 - 25 * (id - MI_VOL0); g_set.mute = 0; }
    else if (id >= MI_SIZE1 && id < MI_SIZE1 + 8) { g_set.window_scale = id - MI_SIZE1 + 1; resize = 1; }
    else if (id >= MI_LANG0 && id < MI_LANG0 + 6) {
        if (eu && g_set.language != id - MI_LANG0) {
            g_set.language = id - MI_LANG0;                      /* read by the game when it starts */
            if (ask("Language", "The game takes the new language when it starts. Start it again now?\nAnything that is not saved in the game is lost.")) relaunch = 1;
        }
    } else if (id >= MI_SLOT1 && id < MI_SLOT1 + 5) {
        if (g_set.save_slot != id - MI_SLOT1 + 1) {
            char m[300]; snprintf(m, sizeof m, "Play save slot %d? The game starts again.\nAnything that is not saved in the game is lost.", id - MI_SLOT1 + 1);
            if (ask("Save slot", m)) { g_set.save_slot = id - MI_SLOT1 + 1; relaunch = 1; }
        }
    } else if (id >= MI_WCORNER && id < MI_WCORNER + 4) g_set.wide_corner = id - MI_WCORNER;
    else if (id >= MI_WSIZE && id < MI_WSIZE + 3) g_set.wide_size = id == MI_WSIZE ? 25 : id == MI_WSIZE + 1 ? 33 : 50;
    else if (id >= MI_WOPACITY && id < MI_WOPACITY + 4) g_set.wide_opacity = 100 - 25 * (id - MI_WOPACITY);
    else switch (id) {
    case MI_CLASSIC: case MI_RES1: g_set.res3d = 1; break;
    case MI_ENHANCED: if (g_set.res3d == 1) g_set.res3d = 4; break;
    case MI_RES2: g_set.res3d = 2; break;
    case MI_RES4: g_set.res3d = 4; break;
    case MI_RES8: g_set.res3d = 8; break;
    case MI_WIDE: g_set.layout = LAYOUT_WIDE; resize = 1; break;
    case MI_WAUTO: g_set.wide_autohide ^= 1; break;
    case MI_SAVE_EXPORT: save_export(); break;
    case MI_SAVE_IMPORT: save_import(); break;
    case MI_BACKUPS: panel_open(&backups_panel); break;
    case MI_CHEATS: panel_open(&cheats_panel); break;
    case MI_SNAP_SAVE: snap_quick(0); break;
    case MI_SNAP_LOAD: snap_quick(1); break;
    case MI_SNAPS: panel_open(&snap_panel); break;
    case MI_SNAP_UNDO: snap_undo(); break;
    case MI_SNAP_AUTO: g_set.snap_auto = g_set.snap_auto ? 0 : 5; break;
    case MI_BUG: report_bug(); break;
    case MI_DISCORD: app_open("https://discord.gg/Vb48qwrg9B"); break;
    case MI_GITHUB: app_open("https://github.com/mogelpeter/Dragon_Quest_Monsters_Joker_2_Enhanced"); break;
    case MI_UPDATE: update_ask(); break;
    case MI_UPDATE_AUTO: g_set.update_check ^= 1; break;
    case MI_CHEATS_OFF: cheats_all_off(); notice("Cheats", "All cheats are off. Program changes made by them last until the game is reset."); break;
    case MI_PAUSE: paused = !paused; break;
    case MI_TURBO: turbo = !turbo; break;
    case MI_MUTE: g_set.mute = !g_set.mute; break;
    case MI_RESET: if (ask("Reset", "Restart the game? Anything that is not saved in the game is lost.")) relaunch = 1; break;
    case MI_SHOT: screenshot(); break;
    case MI_MODS: panel_open(&mods_panel); break;
    case MI_EXIT: running = 0; break;
    case MI_FOLDER: app_open(base[0] ? base : "."); break;
    case MI_STACKED: g_set.layout = LAYOUT_STACKED; resize = 1; break;
    case MI_SIDE: g_set.layout = LAYOUT_SIDE; resize = 1; break;
    case MI_SWAP: g_set.swap_screens ^= 1; break;
    case MI_INTEGER: g_set.integer_scaling ^= 1; resize = 1; break;
    case MI_HDTEXT: g_set.hd_text ^= 1; rt_hd_text = g_set.hd_text; rt_text_reset(); break;
    case MI_SMOOTH: g_set.smooth ^= 1; resize = 1; break;
    case MI_FULL: g_set.fullscreen ^= 1; set_fullscreen(); break;
    case MI_FPS: g_set.show_fps ^= 1; if (!g_set.show_fps) SDL_SetWindowTitle(win, APP_TITLE " v" APP_VERSION); break;
    case MI_PAUSE_BG: g_set.pause_unfocused ^= 1; break;
    case MI_CONTROLS: panel_open(&controls_panel); break;
    case MI_OPEN_CONTROLS: snprintf(path, sizeof path, "%scontrols.ini", base); app_open(path); break;
    case MI_OPEN_SETTINGS: snprintf(path, sizeof path, "%ssettings.ini", base); app_open(path); break;
    case MI_ABOUT: swallow = 1; if (!headless) menu_message("About", APP_TITLE " " APP_VERSION "\n\nThe game's own code, recompiled for this computer from your cartridge dump.\nGPL-3.0-or-later. Not affiliated with Square Enix or Nintendo."); break;
    }
    if (resize) apply_layout();
    if (relaunch) running = 0;
    if (astream) SDL_SetAudioStreamGain(astream, g_set.mute ? 0.0f : g_set.volume / 100.0f);
    settings_save(); sync_menu();
}

static void hotkey(const SDL_KeyboardEvent *k) {
    static const int sizes[] = { 1, 2, 3, 4, 6, 8 };
    switch (k->scancode) {
    case SDL_SCANCODE_P: handle(MI_PAUSE); break;
    case SDL_SCANCODE_M: handle(MI_MUTE); break;
    case SDL_SCANCODE_F1: handle(MI_CONTROLS); break;
    case SDL_SCANCODE_F2: handle(g_set.layout == LAYOUT_STACKED ? MI_SIDE : g_set.layout == LAYOUT_SIDE ? MI_WIDE : MI_STACKED); break;
    case SDL_SCANCODE_F3: { int i = 0; while (i < 6 && sizes[i] <= g_set.window_scale) i++; handle(MI_SIZE1 + sizes[i % 6] - 1); break; }
    case SDL_SCANCODE_F4: handle((k->mod & SDL_KMOD_SHIFT) ? MI_MODS : MI_CHEATS); break;
    case SDL_SCANCODE_F5: handle((k->mod & SDL_KMOD_SHIFT) ? MI_SNAPS : MI_SNAP_SAVE); break;
    case SDL_SCANCODE_F6: handle(MI_UPDATE); break;
    case SDL_SCANCODE_F7: handle(MI_SNAP_LOAD); break;
    case SDL_SCANCODE_F10: handle(MI_BUG); break;
    case SDL_SCANCODE_F8: handle(MI_BACKUPS); break;
    case SDL_SCANCODE_F9: handle(MI_SWAP); break;
    case SDL_SCANCODE_F11: handle(MI_FULL); break;
    case SDL_SCANCODE_F12: handle(MI_SHOT); break;
    case SDL_SCANCODE_ESCAPE: if (g_set.fullscreen) handle(MI_FULL); break;
    case SDL_SCANCODE_R: if (k->mod & SDL_KMOD_CTRL) handle(MI_RESET); break;
    default: break;
    }
}

int main(int argc, char **argv) {
    static char root[600], dir[700], rom[900], save[700];
    headless = getenv("DQM_EXIT") != NULL;
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) fail(SDL_GetError());
    if (argc >= 3) {
        snprintf(dir, sizeof dir, "%s", argv[1]); snprintf(rom, sizeof rom, "%s", argv[2]); snprintf(save, sizeof save, "%s", argc > 3 ? argv[3] : "dqm.sav");
        snprintf(base, sizeof base, "%s", save);
        char *end = base + strlen(base); while (end > base && end[-1] != '/' && end[-1] != '\\') *--end = 0;
    } else {
        snprintf(root, sizeof root, "%s../", SDL_GetBasePath());
        snprintf(dir, sizeof dir, "%sextracted", root); snprintf(save, sizeof save, "%sdqm.sav", root); snprintf(base, sizeof base, "%s", root);
        find_rom(root, dir, rom, sizeof rom);
    }
    settings_load(base); controls_load(base);
    rt_hd_text = g_set.hd_text;
    if (g_set.save_slot > 1) {                                   /* slot 2..5: <name>-slotN.sav next to the slot 1 file */
        char *dot = strrchr(save, '.'); if (dot && (strchr(dot, '/') || strchr(dot, '\\'))) dot = NULL;
        char ext[40]; snprintf(ext, sizeof ext, "%s", dot ? dot : ".sav"); if (dot) *dot = 0;
        size_t len = strlen(save); snprintf(save + len, sizeof save - len, "-slot%d%s", g_set.save_slot, ext);
    }
    snprintf(savefile_path, sizeof savefile_path, "%s", save);
    { char path[900], code[5]; snprintf(path, sizeof path, "%s/header.bin", dir); game_code(path, code); eu = !strcmp(code, "CJRP"); }
    rt_language = !eu ? 1 : g_set.language ? g_set.language : system_language();
    boot(dir, rom, save);
    backup_make("start");
    cheats_start();
    update_start(g_set.update_check && (argc < 3 || getenv("DQM_FAKE_RELEASE")));     /* (tests do not ask the network) */

    int lw, lh; layout_size(&lw, &lh);
    if (!SDL_CreateWindowAndRenderer(APP_TITLE " v" APP_VERSION, lw * g_set.window_scale, lh * g_set.window_scale, SDL_WINDOW_RESIZABLE, &win, &ren)) fail(SDL_GetError());
    for (int s = 0; s < 2; s++) tex[s] = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, 256, 192);
    menu_init(win); ui_init(ren, win);
    SDL_AudioSpec spec = { SDL_AUDIO_S16, 2, 32768 };
    astream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (astream) { SDL_SetAudioStreamGain(astream, g_set.mute ? 0.0f : g_set.volume / 100.0f); SDL_ResumeAudioStreamDevice(astream); } else fprintf(stderr, "audio: %s\n", SDL_GetError());
    apply_layout(); sync_menu();
    if (g_set.fullscreen) set_fullscreen();

    unsigned long long frame = 0, tick = 0, limit = headless ? strtoull(getenv("DQM_EXIT"), 0, 10) : 0;
    const char *script = getenv("DQM_MENU"), *keys = getenv("DQM_KEYS");
    int was_panel = 0;
    Uint64 next = SDL_GetTicksNS(), start = next, fps_t = next; unsigned fps_n = 0;
    const Uint64 period = 16715113;                              /* ns: 33.513982 MHz / (6 * 355 * 263) = 59.8261 frames a second */
    while (running) {
        SDL_Event e;
        for (int at, sc, used; keys && sscanf(keys, "%d:%d%n", &at, &sc, &used) == 2 && (unsigned long long)at <= tick; ) {     /* tests */
            SDL_Event k = { 0 }; k.type = SDL_EVENT_KEY_DOWN; k.key.scancode = (SDL_Scancode)sc; SDL_PushEvent(&k);
            keys += used; if (*keys == ',') keys++;
        }
        while (SDL_PollEvent(&e)) {
            if (panel_event(&e)) continue;
            if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT && update_click(e.button.x, e.button.y)) continue;
            if (e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) mouse_moved = SDL_GetTicks();
            if (e.type == SDL_EVENT_QUIT) running = 0;
            else if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) focused = 0;
            else if (e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) focused = 1;
            else if (e.type == SDL_EVENT_GAMEPAD_ADDED && !pad) pad = SDL_OpenGamepad(e.gdevice.which);
            else if (e.type == SDL_EVENT_GAMEPAD_REMOVED && pad && SDL_GetGamepadID(pad) == e.gdevice.which) { SDL_CloseGamepad(pad); pad = NULL; }
            else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) hotkey(&e.key);
        }
        update_frame();
        for (int id; (id = menu_poll()); ) { handle(id); swallow = 1; }    /* the Enter that chose it is still held */
        while (script && *script) {                              /* tests: menu items chosen at a frame */
            unsigned long long at; int id, used = 0;
            if (sscanf(script, "%llu:%d%n", &at, &id, &used) != 2) { script = NULL; break; }
            if (at > tick) break;
            script += used; if (*script == ',') script++;
            handle(id);
        }
        if (!running) break;
        int fast = turbo || SDL_GetKeyboardState(NULL)[SDL_SCANCODE_TAB];
        int idle = paused || panel_active() || (g_set.pause_unfocused && !focused && !headless);
        if (was_panel && !panel_active()) swallow = 1;           /* the key that closed it is still held */
        was_panel = panel_active();
        unsigned m = panel_active() ? 0 : keys_now(); host_keys = (uint16_t)(m & 0x3FF); host_ext = (uint16_t)(m >> 10);
        touch_update(); if (panel_active()) touch_down = 0;
        if (!limit) tick++;
        gx_scale = g_set.res3d;
        if (!idle) { run_frame(); frame++; fps_n++; rt_save_frame(); cheats_apply(); snap_frame(); }
        if (rt_save_refused()) { static int told; if (!told && !panel_active()) { told = 1;
            ask_open("Your save was protected", "The game wrote a save that came out broken, so it was not written over your save file: the last good save on disk is kept.\n\nThis can come from a cheat: turn cheats off. The refused save is kept as a .refused file.", "OK", NULL, 0, NULL, 0); } }
        audio_pump(idle || fast);
        draw();
        panel_draw();
        if (limit && ++tick >= limit) break;
        SDL_RenderPresent(ren);
        if (g_set.show_fps && SDL_GetTicksNS() - fps_t >= 1000000000ull) {
            char title[160]; snprintf(title, sizeof title, APP_TITLE " v" APP_VERSION "  [%u fps%s]", fps_n, idle ? ", paused" : "");
            SDL_SetWindowTitle(win, title); fps_n = 0; fps_t = SDL_GetTicksNS();
        }
        if (limit || (fast && !idle)) { next = SDL_GetTicksNS(); continue; }
        next += period;
        Uint64 now = SDL_GetTicksNS();
        if (now < next) SDL_DelayPrecise(next - now); else if (now - next > 4 * period) next = now;    /* too slow: do not try to catch up */
    }
    if (limit) fprintf(stderr, "front: %llu frames in %.2f s\n", frame, (double)(SDL_GetTicksNS() - start) / 1e9);
    if (getenv("DQM_WINSHOT")) { SDL_Surface *s = SDL_RenderReadPixels(ren, NULL); if (s) { SDL_SavePNG(s, getenv("DQM_WINSHOT")); SDL_DestroySurface(s); } }
    rt_save_flush();
    SDL_Quit();
    if (relaunch) {                                              /* reset = the program again, from the card as at the first start */
        SDL_setenv_unsafe("DQM_MENU", "", 1); fflush(NULL); menu_relaunch();
    }
    return 0;
}
