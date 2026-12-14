/* settings.ini / controls.ini: plain text files next to the save file. GPL-3.0-or-later. */
#pragma once

enum { LAYOUT_STACKED, LAYOUT_SIDE, LAYOUT_WIDE };

typedef struct {
    int layout;                 /* LAYOUT_* (F2) */
    int wide_corner;            /* widescreen: where the small screen sits: 0 bottom left, 1 bottom right, 2 top left, 3 top right */
    int wide_size;              /* its width in % of the big screen: 25, 33, 50 */
    int wide_opacity;           /* 25..100 */
    int wide_autohide;          /* the small screen fades out when the mouse rests */
    int hd_text;                /* letters drawn again from a system font */
    int res3d;                  /* 3D resolution: 1 = the DS's, 2, 4 or 8 times = Enhanced */
    int swap_screens;           /* F9 */
    int window_scale;           /* 1..8 times the DS screens (F3) */
    int integer_scaling;        /* only whole-number zoom steps */
    int smooth;                 /* linear filtering instead of crisp pixels */
    int fullscreen;             /* F11 */
    int volume;                 /* 0..100 */
    int mute;
    int show_fps;
    int pause_unfocused;        /* pause while the window is in the background */
    int language;               /* 0 = the system's, 1 English, 2 French, 3 German, 4 Italian, 5 Spanish */
    int save_slot;              /* 1..5: dqm.sav, dqm-slot2.sav ... */
    int snap_slot;              /* the snapshot slot F5 / F7 use, 1..8 */
    int snap_auto;              /* an automatic snapshot every this many minutes of play (0 = off) */
    int update_check;           /* look for a new version when the game starts */
    char mods_off[1024];        /* mods turned off (their folder names, separated by ';'); a new mod is on */
} Settings;
extern Settings g_set;

void settings_load(const char *dir);        /* defaults, then <dir>settings.ini (dir ends with a separator or is empty) */
void settings_save(void);

enum { K_A, K_B, K_SELECT, K_START, K_RIGHT, K_LEFT, K_UP, K_DOWN, K_R, K_L, K_X, K_Y, K_COUNT };
extern const char *const k_names[K_COUNT];  /* "A", "B", ... (the order of the DS key bits) */
extern int k_scancode[K_COUNT];             /* SDL scancode per DS button */
extern int k_pad[K_COUNT];                  /* SDL_GamepadButton per DS button, -1 = none */
void controls_load(const char *dir);        /* defaults, then <dir>controls.ini; writes the file if there is none */
void controls_save(void);                   /* writes controls.ini (the controls editor) */
void controls_reset(int i);                 /* DS button i back to its default key and gamepad button */
