/* settings.ini / controls.ini reader and writer. GPL-3.0-or-later. */
#include "settings.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Settings g_set;
static char ini_path[800];
static const char *const languages[6] = { "system", "english", "french", "german", "italian", "spanish" };
static const char *const layouts[3] = { "stacked", "side_by_side", "widescreen" };
static const struct { const char *key; int *v, min, max; } numbers[] = {
    { "swap_screens", &g_set.swap_screens, 0, 1 }, { "window_scale", &g_set.window_scale, 1, 8 }, { "integer_scaling", &g_set.integer_scaling, 0, 1 },
    { "smooth", &g_set.smooth, 0, 1 }, { "fullscreen", &g_set.fullscreen, 0, 1 }, { "volume", &g_set.volume, 0, 100 }, { "mute", &g_set.mute, 0, 1 },
    { "show_fps", &g_set.show_fps, 0, 1 }, { "pause_unfocused", &g_set.pause_unfocused, 0, 1 }, { "save_slot", &g_set.save_slot, 1, 5 }, { "snap_slot", &g_set.snap_slot, 1, 8 }, { "snap_auto", &g_set.snap_auto, 0, 120 }, { "update_check", &g_set.update_check, 0, 1 },
    { "res3d", &g_set.res3d, 1, 8 }, { "hd_text", &g_set.hd_text, 0, 1 }, { "wide_corner", &g_set.wide_corner, 0, 3 }, { "wide_size", &g_set.wide_size, 15, 60 }, { "wide_opacity", &g_set.wide_opacity, 10, 100 }, { "wide_autohide", &g_set.wide_autohide, 0, 1 } };

static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s); while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
    return s;
}
/* the next "key = value" line of an ini file */
static int pair(FILE *f, char *line, int n, char **k, char **v) {
    while (fgets(line, n, f)) {
        char *t = trim(line), *eq = strchr(t, '=');
        if (*t == '#' || !eq) continue;
        *eq = 0; *k = trim(t); *v = trim(eq + 1); return 1;
    }
    return 0;
}

void settings_load(const char *dir) {
    memset(&g_set, 0, sizeof g_set); g_set.window_scale = 2; g_set.volume = 100; g_set.save_slot = 1; g_set.snap_slot = 1; g_set.snap_auto = 5; g_set.update_check = 1; g_set.res3d = 1; g_set.wide_corner = 1; g_set.wide_size = 33; g_set.wide_opacity = 100;
    snprintf(ini_path, sizeof ini_path, "%ssettings.ini", dir);
    FILE *f = fopen(ini_path, "r"); if (!f) { settings_save(); return; }
    char line[1200], *k, *v;
    while (pair(f, line, sizeof line, &k, &v)) {
        if (!strcmp(k, "layout")) { for (int i = 0; i < 3; i++) if (!SDL_strcasecmp(v, layouts[i])) g_set.layout = i; }
        else if (!strcmp(k, "language")) { for (int i = 0; i < 6; i++) if (!SDL_strcasecmp(v, languages[i])) g_set.language = i; }
        else if (!strcmp(k, "mods_off")) snprintf(g_set.mods_off, sizeof g_set.mods_off, "%s", v);
        else for (size_t i = 0; i < sizeof numbers / sizeof *numbers; i++) if (!strcmp(k, numbers[i].key)) {
            int n = atoi(v); *numbers[i].v = n < numbers[i].min ? numbers[i].min : n > numbers[i].max ? numbers[i].max : n;
        }
    }
    fclose(f);
    g_set.res3d = g_set.res3d >= 8 ? 8 : g_set.res3d >= 4 ? 4 : g_set.res3d >= 2 ? 2 : 1;
}

void settings_save(void) {
    FILE *f = fopen(ini_path, "w"); if (!f) return;
    fprintf(f, "# Dragon Quest Monsters: Joker 2 Enhanced: settings. Written by the game when you change something in the menu.\n"
               "# layout: stacked, side_by_side or widescreen. res3d: 3D resolution 1, 2, 4 or 8 times the DS. language: system, english, french, german, italian or spanish. Switches are 0 or 1.\n");
    fprintf(f, "layout = %s\nlanguage = %s\n", layouts[g_set.layout], languages[g_set.language]);
    for (size_t i = 0; i < sizeof numbers / sizeof *numbers; i++) fprintf(f, "%s = %d\n", numbers[i].key, *numbers[i].v);
    fprintf(f, "# mods turned off (folder names in the mods folder, separated by ;)\nmods_off = %s\n", g_set.mods_off);
    fclose(f);
}

/* ---------------------------------------------------------------- controls ---- */
const char *const k_names[K_COUNT] = { "A", "B", "Select", "Start", "Right", "Left", "Up", "Down", "R", "L", "X", "Y" };
int k_scancode[K_COUNT], k_pad[K_COUNT];
static const SDL_Scancode k_default[K_COUNT] = { SDL_SCANCODE_X, SDL_SCANCODE_Z, SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_RETURN, SDL_SCANCODE_RIGHT, SDL_SCANCODE_LEFT,
                                                 SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_W, SDL_SCANCODE_Q, SDL_SCANCODE_S, SDL_SCANCODE_A };
/* by position, as on the DS: A is the right face button, B the bottom one */
static const SDL_GamepadButton pad_default[K_COUNT] = { SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START,
    SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN,
    SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_WEST };

static char ctl_path[800];
void controls_reset(int i) { k_scancode[i] = k_default[i]; k_pad[i] = pad_default[i]; }
void controls_save(void) {
    FILE *f = fopen(ctl_path, "w"); if (!f) return;
    fprintf(f, "# Controls (change them in the game: Help > Controls, F1, or here; read when the game starts). DS button = keyboard key (SDL names:\n"
               "# Return, Left, Q, Right Shift, ...). The mouse is the touch screen. pad_<button> = gamepad button or none: a (bottom face button), b (right),\n"
               "# x (left), y (top), back, start, guide, leftstick, rightstick, leftshoulder, rightshoulder, dpup, dpdown, dpleft, dpright.\n"
               "# The defaults sit where the DS buttons sit, so the DS A button is pad_A = b.\n");
    for (int i = 0; i < K_COUNT; i++) fprintf(f, "%s = %s\n", k_names[i], SDL_GetScancodeName((SDL_Scancode)k_scancode[i]));
    for (int i = 0; i < K_COUNT; i++) fprintf(f, "pad_%s = %s\n", k_names[i], k_pad[i] < 0 ? "none" : SDL_GetGamepadStringForButton((SDL_GamepadButton)k_pad[i]));
    fclose(f);
}

void controls_load(const char *dir) {
    for (int i = 0; i < K_COUNT; i++) controls_reset(i);
    snprintf(ctl_path, sizeof ctl_path, "%scontrols.ini", dir);
    FILE *f = fopen(ctl_path, "r");
    if (!f) { controls_save(); return; }                         /* write the defaults so they can be edited */
    char line[300], *k, *v;
    while (pair(f, line, sizeof line, &k, &v)) {
        int pad = !SDL_strncasecmp(k, "pad_", 4); if (pad) k += 4;
        for (int i = 0; i < K_COUNT; i++) if (!SDL_strcasecmp(k, k_names[i])) {
            if (!pad) { SDL_Scancode sc = SDL_GetScancodeFromName(v); if (sc != SDL_SCANCODE_UNKNOWN) k_scancode[i] = sc; }
            else if (!SDL_strcasecmp(v, "none")) k_pad[i] = -1;
            else { SDL_GamepadButton b = SDL_GetGamepadButtonFromString(v); if (b != SDL_GAMEPAD_BUTTON_INVALID) k_pad[i] = b; }
        }
    }
    fclose(f);
}
