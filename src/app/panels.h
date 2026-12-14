/* The window's panels, one file each. GPL-3.0-or-later. */
#pragma once
#include "panel.h"

extern const Panel controls_panel;                  /* controls_panel.c: keys and gamepad buttons (F1) */
extern const Panel backups_panel;                   /* backups_panel.c: save backups (F8) */
extern const Panel cheats_panel;                    /* cheats_panel.c: the cheat list (F4) */
void cheats_start(void);                            /* reads the codes of the game in memory and which are on */
extern const Panel snap_panel;                      /* snap_panel.c: the snapshot list (Shift+F5) */
void snap_take(int slot);                           /* slot 0..7; while the game writes its save it waits */
void snap_load(int entry);
void snap_quick(int load);                          /* F5 / F7: the quick slot */
void snap_undo(void);
void snap_frame(void);                              /* once per frame the game ran: waiting and automatic snapshots */
int backup_make(const char *why);                   /* copies the save as it is on disk into backups\; 1 = done or nothing to copy */

/* ---- front.c ---- */
const char *app_base(void);                         /* the folder of settings, backups, screenshots (ends with a separator) */
const char *app_save(void);                         /* the save file in use */
void app_restart(void);                             /* ends the program and starts it again */
const uint32_t *app_screen(int s);                  /* the DS screen as shown last (256 x 192), for previews */
void app_state_loaded(void);                        /* a snapshot was loaded: sound and held keys start fresh */
const char *app_version(void);
