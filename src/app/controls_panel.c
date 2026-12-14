/* The controls editor (F1): DS button, keyboard key, gamepad button. Every change is written to controls.ini at once. GPL-3.0-or-later. */
#include "panels.h"
#include "settings.h"
#include <stdio.h>

static int row, col, waiting, top, all, flash = -1; static char msg[200];   /* row, column (0 key / 1 pad), waiting for a press, "set all" walk, last change */
static const char *const labels[K_COUNT] = { "A", "B", "Select", "Start", "D-pad Right", "D-pad Left", "D-pad Up", "D-pad Down", "R", "L", "X", "Y" };

static const char *key_name(int sc) {                            /* the key's name on this keyboard's layout (a German keyboard's Z, not the US Y) */
    const char *n = SDL_GetKeyName(SDL_GetKeyFromScancode((SDL_Scancode)sc, SDL_KMOD_NONE, false));
    return n && *n ? n : SDL_GetScancodeName((SDL_Scancode)sc);
}
static const char *pad_name(int b) {
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return "A (bottom)"; case SDL_GAMEPAD_BUTTON_EAST: return "B (right)";
    case SDL_GAMEPAD_BUTTON_WEST: return "X (left)"; case SDL_GAMEPAD_BUTTON_NORTH: return "Y (top)";
    case SDL_GAMEPAD_BUTTON_BACK: return "Back / Select"; case SDL_GAMEPAD_BUTTON_START: return "Start";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return "Left shoulder (LB)"; case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return "Right shoulder (RB)";
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return "D-pad Up"; case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return "D-pad Down";
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return "D-pad Left"; case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return "D-pad Right";
    default: { const char *n = SDL_GetGamepadStringForButton((SDL_GamepadButton)b); return n ? n : "?"; }
    }
}
static const char *reserved(SDL_Scancode sc) {                   /* keys the window itself uses cannot be a DS button too */
    switch (sc) {
    case SDL_SCANCODE_ESCAPE: return "Esc (it closes windows)";
    case SDL_SCANCODE_TAB: return "Tab (fast forward)";
    case SDL_SCANCODE_P: return "P (pause)";
    case SDL_SCANCODE_M: return "M (mute)";
    default: return sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12 ? "the F keys (the window's shortcuts)" : NULL;
    }
}
static void set(int dev, int v) {                                /* dev 0: key, 1: gamepad button. A binding another button had is swapped. */
    int r = row, *tab = dev ? k_pad : k_scancode, old = tab[r];
    msg[0] = 0;
    for (int i = 0; i < K_COUNT; i++) if (i != r && tab[i] == v) {
        tab[i] = old;
        snprintf(msg, sizeof msg, "%s was on %s: the two were swapped.", dev ? pad_name(v) : key_name(v), labels[i]);
    }
    tab[r] = v; col = dev; waiting = 0; flash = r; controls_save();
    if (all) { if (r + 1 < K_COUNT) { row = r + 1; waiting = 1; } else { all = 0; if (!msg[0]) snprintf(msg, sizeof msg, "All buttons are set."); } }
}
static void key(SDL_Scancode sc) {
    if (waiting) {                                               /* the key pressed becomes this row's keyboard key */
        if (sc == SDL_SCANCODE_ESCAPE) { waiting = 0; all = 0; snprintf(msg, sizeof msg, "Cancelled."); return; }
        const char *why = reserved(sc);
        if (why) { snprintf(msg, sizeof msg, "That key is taken by the window: %s. Press another one.", why); return; }
        set(0, sc); return;
    }
    msg[0] = 0;
    switch (sc) {
    case SDL_SCANCODE_UP: row = (row + K_COUNT - 1) % K_COUNT; break;
    case SDL_SCANCODE_DOWN: row = (row + 1) % K_COUNT; break;
    case SDL_SCANCODE_LEFT: case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_TAB: col = !col; break;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_KP_ENTER: waiting = 1; break;
    case SDL_SCANCODE_DELETE: case SDL_SCANCODE_BACKSPACE:
        if (col) { k_pad[row] = -1; flash = row; controls_save(); }
        else snprintf(msg, sizeof msg, "Every DS button needs a key; a gamepad button can be cleared.");
        break;
    case SDL_SCANCODE_A: all = 1; row = 0; waiting = 1; snprintf(msg, sizeof msg, "Setting all buttons from the top: press the key or gamepad button for each one (Esc stops)."); break;
    case SDL_SCANCODE_R: controls_reset(row); flash = row; controls_save(); break;
    case SDL_SCANCODE_D: for (int i = 0; i < K_COUNT; i++) controls_reset(i); controls_save(); flash = -1; snprintf(msg, sizeof msg, "Every button is back to its default."); break;
    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_F1: panel_close(); break;
    default: break;
    }
}
static void pad(int b) {
    if (waiting) {
        if (b == SDL_GAMEPAD_BUTTON_GUIDE) { waiting = 0; all = 0; return; }
        set(1, b); return;
    }
    switch (b) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP: key(SDL_SCANCODE_UP); break;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: key(SDL_SCANCODE_DOWN); break;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: key(SDL_SCANCODE_TAB); break;
    case SDL_GAMEPAD_BUTTON_SOUTH: col = 1; key(SDL_SCANCODE_RETURN); break;
    case SDL_GAMEPAD_BUTTON_WEST: key(SDL_SCANCODE_R); break;
    case SDL_GAMEPAD_BUTTON_NORTH: key(SDL_SCANCODE_DELETE); break;
    case SDL_GAMEPAD_BUTTON_EAST: case SDL_GAMEPAD_BUTTON_START: key(SDL_SCANCODE_ESCAPE); break;
    default: break;
    }
}
static void mouse(float x, float y, int click) {
    int r, c;
    if (waiting) return;
    if (ui_cell_at(x, y, &r, &c) && r < K_COUNT) { row = r; if (c >= 0) col = c; if (click && c >= 0) { msg[0] = 0; waiting = 1; } }
    else if (click && !ui_inside(x, y)) panel_close();
}
static void draw(void) {
    static char cell[K_COUNT][2][64]; static const char *cp[K_COUNT][2];
    for (int i = 0; i < K_COUNT; i++) {
        const char *kn = key_name(k_scancode[i]);
        snprintf(cell[i][0], sizeof cell[0][0], "%s", kn && *kn ? kn : "-");
        snprintf(cell[i][1], sizeof cell[0][1], "%s", k_pad[i] < 0 ? "-" : pad_name(k_pad[i]));
        cp[i][0] = cell[i][0]; cp[i][1] = cell[i][1];
    }
    static const char *const heads[3] = { "DS button", "Keyboard", "Gamepad" };
    const char *note = msg[0] ? msg : waiting ? "Press a key for the keyboard or a gamepad button for the gamepad (Esc cancels)." : "The mouse is the touch screen.";
    ui_table("Controls", heads, labels, NULL, (const char *const (*)[2])cp, K_COUNT, row, col, waiting, flash, &top, note,
             "Enter: change   A: set all   R / D: default   Del: clear   Esc: close");
}
static void closed(void) { waiting = 0; all = 0; msg[0] = 0; flash = -1; }

const Panel controls_panel = { draw, key, pad, mouse, closed };
