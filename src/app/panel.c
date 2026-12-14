/* Panel, question and notice (panel.h). GPL-3.0-or-later. */
#include "panel.h"
#include "panels.h"
#include <stdio.h>

static const Panel *open_panel;
static struct { int on, n, sel, arg; char title[160], text[1600]; const char *btn[3]; void (*answer)(int, int); } q;
static char note_title[120], note_body[600]; static Uint64 note_until;

int panel_active(void) { return open_panel || q.on; }
void panel_close(void) {
    const Panel *p = open_panel; open_panel = NULL;
    if (p && p->closed) p->closed();
}
void panel_open(const Panel *p) {
    int same = p == open_panel;
    panel_close();
    if (!same) open_panel = p;
}
void ask_third(const char *button) { if (q.on) { q.btn[2] = button; q.n = 3; } }
void ask_open(const char *title, const char *text, const char *b0, const char *b1, int def, void (*answer)(int, int), int arg) {
    q.on = 1; q.sel = def; q.arg = arg; q.answer = answer; q.btn[0] = b0; q.btn[1] = b1; q.n = b1 ? 2 : 1;
    snprintf(q.title, sizeof q.title, "%s", title); snprintf(q.text, sizeof q.text, "%s", text);
}
static void answer(int b) {
    void (*f)(int, int) = q.answer; int arg = q.arg;
    q.on = 0;
    if (f) f(b, arg);                              /* may ask the next question */
}
void notice(const char *title, const char *body) {
    snprintf(note_title, sizeof note_title, "%s", title); snprintf(note_body, sizeof note_body, "%s", body);
    note_until = SDL_GetTicksNS() + 3000000000ull;
}

static SDL_Scancode pad_as_key(int b) {
    switch (b) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return SDL_SCANCODE_UP;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return SDL_SCANCODE_DOWN;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return SDL_SCANCODE_LEFT;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return SDL_SCANCODE_RIGHT;
    case SDL_GAMEPAD_BUTTON_SOUTH: return SDL_SCANCODE_RETURN;
    case SDL_GAMEPAD_BUTTON_EAST: return SDL_SCANCODE_ESCAPE;
    case SDL_GAMEPAD_BUTTON_NORTH: return SDL_SCANCODE_S;
    case SDL_GAMEPAD_BUTTON_WEST: return SDL_SCANCODE_DELETE;
    default: return SDL_SCANCODE_UNKNOWN;
    }
}
static void question_key(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_LEFT: case SDL_SCANCODE_UP: if (q.sel > 0) q.sel--; break;
    case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_DOWN: case SDL_SCANCODE_TAB: if (q.sel + 1 < q.n) q.sel++; break;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_KP_ENTER: answer(q.sel); break;
    case SDL_SCANCODE_ESCAPE: answer(-1); break;
    default: break;
    }
}

int panel_event(const SDL_Event *e) {
    if (!panel_active()) return 0;
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:
        if (q.on) { if (!e->key.repeat) question_key(e->key.scancode); }
        else open_panel->key(e->key.scancode);
        return 1;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (q.on) question_key(pad_as_key(e->gbutton.button));
        else if (open_panel->pad) open_panel->pad(e->gbutton.button);
        else open_panel->key(pad_as_key(e->gbutton.button));
        return 1;
    case SDL_EVENT_MOUSE_WHEEL:
        if (!q.on) for (int i = 0; i < 3 && e->wheel.y != 0; i++) open_panel->key(e->wheel.y > 0 ? SDL_SCANCODE_UP : SDL_SCANCODE_DOWN);
        return 1;
    case SDL_EVENT_MOUSE_MOTION: case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        int click = e->type == SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button == SDL_BUTTON_LEFT;
        float x = e->type == SDL_EVENT_MOUSE_MOTION ? e->motion.x : e->button.x, y = e->type == SDL_EVENT_MOUSE_MOTION ? e->motion.y : e->button.y;
        if (q.on) { int b = ui_button_at(x, y); if (b >= 0) { q.sel = b; if (click) answer(b); } }
        else if (open_panel->mouse) open_panel->mouse(x, y, click);
        return 1; }
    default: return 0;
    }
}

void panel_draw(void) {
    if (open_panel) open_panel->draw();
    if (q.on) ui_dialog(q.title, q.text, q.btn, q.n, q.sel);
    else if (!open_panel) { if (SDL_GetTicksNS() < note_until) ui_banner(note_title, note_body, -1, 0, 0); else update_draw(); }
    ui_present();
}
