/* The one panel that is open over the game, the question on top of it and the short notices at the bottom. While a panel or a question is open
   the game waits and keys, gamepad and mouse go to it. GPL-3.0-or-later. */
#pragma once
#include "ui.h"

typedef struct Panel {
    void (*draw)(void);                             /* calls ui_list / ui_table */
    void (*key)(SDL_Scancode sc);                   /* Escape closes: the panel calls panel_close */
    void (*pad)(int button);                        /* NULL: the gamepad acts as the keys (d-pad arrows, A Enter, B Escape, Y S, X Delete) */
    void (*mouse)(float x, float y, int click);     /* window coordinates */
    void (*closed)(void);                           /* NULL or called once when it goes away */
} Panel;

void panel_open(const Panel *p);                    /* closes the one that is open; the open one again = close */
void panel_close(void);
int panel_active(void);                             /* a panel or a question is open */

/* a question with up to two buttons (b1 NULL: one button); answer(button, or -1 when cancelled) may be NULL */
void ask_open(const char *title, const char *text, const char *b0, const char *b1, int def, void (*answer)(int, int), int arg);
void ask_third(const char *button);                 /* a third button for the question just opened */
void notice(const char *title, const char *body);   /* a strip at the bottom for a few seconds */

int panel_event(const SDL_Event *e);                /* 1 = the event belonged to the panel or question */
void panel_draw(void);                              /* after the game's picture, before SDL_RenderPresent */
