/* settings.ini / controls.ini: plain text files next to the save file. GPL-3.0-or-later. */
#pragma once

typedef struct {
    int side_by_side;           /* layout (F2) */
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
