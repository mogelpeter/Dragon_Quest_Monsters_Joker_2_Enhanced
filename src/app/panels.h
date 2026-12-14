/* The window's panels, one file each. GPL-3.0-or-later. */
#pragma once
#include "panel.h"

extern const Panel controls_panel;                  /* controls_panel.c: keys and gamepad buttons (F1) */
extern const Panel backups_panel;                   /* backups_panel.c: save backups (F8) */
extern const Panel cheats_panel;                    /* cheats_panel.c: the cheat list (F4) */
void cheats_start(void);                            /* reads the codes of the game in memory and which are on */
int backup_make(const char *why);                   /* copies the save as it is on disk into backups\; 1 = done or nothing to copy */

/* ---- front.c ---- */
const char *app_base(void);                         /* the folder of settings, backups, screenshots (ends with a separator) */
const char *app_save(void);                         /* the save file in use */
void app_restart(void);                             /* ends the program and starts it again */
