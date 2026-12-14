/* The window's panels, one file each. GPL-3.0-or-later. */
#pragma once
#include "panel.h"

extern const Panel controls_panel;                  /* controls_panel.c: keys and gamepad buttons (F1) */
extern const Panel backups_panel;                   /* backups_panel.c: save backups (F8) */
extern const Panel cheats_panel;                    /* cheats_panel.c: the cheat list (F4) */
void cheats_start(void);                            /* reads the codes of the game in memory and which are on */
extern const Panel snap_panel;                      /* snap_panel.c: the snapshot list (Shift+F5) */
extern const Panel mods_panel;                      /* mods_panel.c: the mods folder (Shift+F4) */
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
void app_quit(void);                                /* ends the program */
const uint32_t *app_screen(int s);                  /* the DS screen as shown last (256 x 192), for previews */
void app_state_loaded(void);                        /* a snapshot was loaded: sound and held keys start fresh */
const char *app_version(void);
void app_open(const char *path);                    /* opens a folder, file or web address with the system (nothing in tests) */

/* ---- bugreport.c ---- */
void report_note(int id);                           /* remembers what was chosen, for the report */
void report_bug(void);                              /* makes the report zip and asks where to send it */

/* ---- update.c ---- */
void update_start(int auto_check);                  /* asks GitHub for a newer release (quiet when there is none or no answer) */
void update_frame(void);                            /* once per pass of the main loop: follows a running update */
void update_stop(void);                             /* before the program ends: waits for the request to GitHub */
void update_ask(void);                              /* from the menu or F6 */
void update_draw(void);                             /* the strip: update available, or its progress */
int update_click(float x, float y);                 /* 1 = the click belonged to the strip */
