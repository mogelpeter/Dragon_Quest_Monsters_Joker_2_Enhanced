/* Updates: a thread asks the GitHub releases of the project whether there is a newer one; then a strip at the bottom offers it. Choosing it runs
   installer\update.ps1, which downloads and builds the new version beside this one while the game keeps running (progress in update\status.txt)
   and finally swaps the files and starts the new version. Without an answer (no internet, no public release) nothing is shown. GPL-3.0-or-later. */
#include "panels.h"
#include "machine.h"
#include "menu.h"
#include "settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#endif

#define REPO "mogelpeter/Dragon_Quest_Monsters_Joker_2_Enhanced"
static char tag[40]; static SDL_AtomicInt state;                 /* 0 asking, 1 newer release (tag), 2 current, 3 no answer */
static SDL_Thread *asking;
static int job, percent, hidden, asked;                          /* job: 0 none, 1 building in the background, 2 finishing */
static char message[200];

static int version_part(const char **s) { while (**s && (**s < '0' || **s > '9')) (*s)++; int v = atoi(*s); while (**s >= '0' && **s <= '9') (*s)++; return v; }
static int newer(const char *a, const char *b) { for (int k = 0; k < 3; k++) { int x = version_part(&a), y = version_part(&b); if (x != y) return x > y; } return 0; }
static int plain_tag(const char *t) { return t[0] == 'v' && t[1] && strspn(t + 1, "0123456789.") == strlen(t + 1); }   /* it goes into a command line */
static int fetch(void) {
    static char body[16384]; char found[40] = { 0 };
    const char *fake = getenv("DQM_FAKE_RELEASE");               /* tests without the network: the newest release's tag */
    if (fake) snprintf(found, sizeof found, "%s", fake);
    else {
        if (!menu_http_get("api.github.com", "/repos/" REPO "/releases/latest", body, sizeof body)) return 3;
        char *t = strstr(body, "\"tag_name\""); if (!t || !(t = strchr(t + 10, '"'))) return 3;
        t++; for (int i = 0; i < 39 && t[i] && t[i] != '"'; i++) found[i] = t[i];
    }
    if (!plain_tag(found)) return 3;
    snprintf(tag, sizeof tag, "%s", found);
    return newer(tag, app_version()) ? 1 : 2;
}
static int SDLCALL ask_thread(void *arg) { (void)arg; SDL_SetAtomicInt(&state, fetch()); return 0; }
void update_start(int auto_check) {
    if (!auto_check) { SDL_SetAtomicInt(&state, 3); return; }
    SDL_SetAtomicInt(&state, 0);
    asking = SDL_CreateThread(ask_thread, "update", NULL); if (!asking) SDL_SetAtomicInt(&state, 3);
}
/* The program must not end while the request runs: a thread killed inside a system call can keep the process from ever ending (seen with
   WinHTTP loading its libraries). The request has its own short timeouts. */
void update_stop(void) { if (asking) { SDL_WaitThread(asking, NULL); asking = NULL; } }

static int spawn(const char *mode) {                             /* installer\update.ps1 in the installed folder */
    char root[800], script[900], pid[20]; snprintf(root, sizeof root, "%s", app_base());
    size_t n = strlen(root); while (n > 1 && (root[n - 1] == '/' || root[n - 1] == '\\')) root[--n] = 0;
    if (!n) snprintf(root, sizeof root, ".");
    snprintf(script, sizeof script, "%s/installer/update.ps1", root);
    if (!SDL_GetPathInfo(script, NULL)) return 0;
#ifdef _WIN32
    snprintf(pid, sizeof pid, "%d", _getpid());
#else
    snprintf(pid, sizeof pid, "0");
#endif
    const char *args[] = { "powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script, "-Mode", mode, "-Tag", tag, "-Dest", root,
                           "-WaitProcess", strcmp(mode, "Finish") ? "0" : pid, NULL };
    SDL_PropertiesID pr = SDL_CreateProperties();
    SDL_SetPointerProperty(pr, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
    SDL_SetBooleanProperty(pr, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);          /* no console window */
    SDL_Process *p = SDL_CreateProcessWithProperties(pr); SDL_DestroyProperties(pr);
    if (!p) return 0;
    SDL_DestroyProcess(p); return 1;
}
static void status_path(char *out, size_t n) { snprintf(out, n, "%supdate/status.txt", app_base()); }
static void run(int button, int unused) {
    (void)unused;
    if (button != 0) return;
    char p[900]; status_path(p, sizeof p); SDL_RemovePath(p);
    if (!spawn("Stage")) { ask_open("Update", "The updater could not be started (this is not an installed copy). The download page is opened instead.", "OK", NULL, 0, NULL, 0); app_open("https://github.com/" REPO "/releases/latest"); return; }
    job = 1; percent = 0; snprintf(message, sizeof message, "Starting...");
}
static void offer(void) {
    char m[500]; snprintf(m, sizeof m, "Version %s is available (you have %s).\n\nUpdate now? It is downloaded and built in the background while you keep playing (a few minutes). When it is ready the game starts again by itself, so save in the game first. Your save and settings stay.", tag, app_version());
    ask_open("Update available", m, "Update", "Later", 0, run, 0);
}
void update_ask(void) {
    if (job) { notice("Update", "The update is being prepared in the background. The game starts again when it is ready."); return; }
    if (SDL_GetAtomicInt(&state) == 1) { offer(); return; }
    SDL_SetAtomicInt(&state, fetch());
    int s = SDL_GetAtomicInt(&state); char m[200];
    if (s == 1) offer();
    else { snprintf(m, sizeof m, s == 2 ? "You have the newest version (%s)." : "No published release was found (or there is no internet connection). You have version %s.", app_version()); ask_open("Check for updates", m, "OK", NULL, 0, NULL, 0); }
}
void update_frame(void) {                                        /* reads update\status.txt twice a second while the updater builds */
    static Uint64 last; if (job != 1 || SDL_GetTicks() - last < 500) return;
    last = SDL_GetTicks();
    char p[900], buf[400] = { 0 }; status_path(p, sizeof p);
    FILE *f = fopen(p, "r"); if (!f) return; size_t n = fread(buf, 1, sizeof buf - 1, f); fclose(f); buf[n] = 0;
    char *s = buf; if (!memcmp(s, "\xEF\xBB\xBF", 3)) s += 3;
    char *a = strchr(s, '\n'), *b = a ? strchr(a + 1, '\n') : NULL; if (!b) return;
    *a = 0; *b = 0; percent = atoi(a + 1); char *text = b + 1; text[strcspn(text, "\r\n")] = 0;
    snprintf(message, sizeof message, "%s", text);
    if (!strncmp(s, "ready", 5)) {                               /* the one question was asked at the start: swap the files and start the new version */
        job = 2; rt_save_flush(); settings_save();
        if (spawn("Finish")) app_quit(); else { job = 0; ask_open("Update", "The new version is built, but the updater could not be started to finish it. Try Help > Check for updates again.", "OK", NULL, 0, NULL, 0); }
    } else if (!strncmp(s, "error", 5)) {
        job = 0; char m[500]; snprintf(m, sizeof m, "The update failed:\n%s\n\nNothing was changed. Details: update\\update.log", text); ask_open("Update", m, "OK", NULL, 0, NULL, 0);
    }
}
static int offered(void) { return !job && !hidden && SDL_GetAtomicInt(&state) == 1; }
void update_draw(void) {
    char t[100], m[200];
    if (job) { snprintf(t, sizeof t, "Updating to %s  %d%%", tag, percent); ui_banner(t, message, percent < 0 ? 0 : percent, 0, 0); }
    else if (offered()) {
        snprintf(t, sizeof t, "Update %s available", tag); snprintf(m, sizeof m, "Click here or press F6 to install it.\nThe game starts again when it is ready: save first.");
        ui_banner(t, m, -1, 1, 0); asked = 1;
    }
}
int update_click(float x, float y) {
    if (!offered() || !asked) return 0;
    int at = ui_banner_at(x, y);
    if (at == 2) hidden = 1; else if (at == 1) offer();
    return at != 0;
}
