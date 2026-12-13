/* SDL3 front end: a window with both DS screens, keyboard / gamepad / mouse as touch screen, sound and the save file. GPL-3.0-or-later.
   usage: dqm [<extracted-dir> <rom.nds> [save-file]]     without arguments: extracted/, the first .nds in roms/ and dqm.sav in the folder
   above the program's. env: DQM_EXIT=<frames> quits after that many, unthrottled; DQM_WINSHOT=<file.png> the window's last picture. */
#include "machine.h"
#include <SDL3/SDL.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define APP_TITLE "Dragon Quest Monsters: Joker 2 Enhanced"

static SDL_Window *win; static SDL_Renderer *ren; static SDL_Texture *tex[2];
static uint32_t fb[2][256 * 192];
static SDL_Gamepad *pad;
static SDL_AudioStream *astream;

static void fail(const char *msg) { fprintf(stderr, "%s\n", msg); if (!getenv("DQM_EXIT")) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, APP_TITLE, msg, win); exit(2); }

static size_t load(const char *dir, const char *name, uint8_t *dst, size_t max) {
    char path[800]; snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "rb"); if (!f) { char m[900]; snprintf(m, sizeof m, "Cannot open %s.\nExtract your ROM with ndsx first.", path); fail(m); }
    size_t n = fread(dst, 1, max, f); fclose(f); return n;
}

/* what the firmware and the BIOS leave behind before the game starts */
static void boot(const char *dir, const char *rom, const char *save) {
    load(dir, "arm9.bin", ram, 0x400000);
    load(dir, "arm7.bin", ram + 0x380000, 0x80000);
    load(dir, "header.bin", ram + 0x3FFE00, 0x200);
    uint32_t chip = CARD_CHIP_ID; memcpy(ram + 0x3FF800, &chip, 4); memcpy(ram + 0x3FFC00, &chip, 4);
    uint16_t normal = 1; memcpy(ram + 0x3FFC40, &normal, 2);
    FILE *r = fopen(rom, "rb"); if (!r) fail("Cannot open the ROM.");
    rt_card_set_rom(r);
    wramcnt = 3;
    rt_save_init(save); atexit(rt_save_flush);                  /* also written when the runtime stops with an error */
    arm9_init(dir); arm7_init();
}

static int system_language(void) {
    static const struct { const char *code; int id; } known[] = { { "en", 1 }, { "fr", 2 }, { "de", 3 }, { "it", 4 }, { "es", 5 } };
    int n = 0, id = 1; SDL_Locale **l = SDL_GetPreferredLocales(&n);
    if (l && n) for (int i = 0; i < 5; i++) if (!strcmp(l[0]->language, known[i].code)) id = known[i].id;
    SDL_free(l); return id;
}

static void run_frame(void) {
    for (int line = 0; line < 263; line++) {
        for (int k = 0; k < 16; k++) {                          /* fine interleaving: the CPUs poll each other */
            cpu_run_slice(&arm9_ctx, 50);
            cpu_run_slice(&arm7_ctx, 25);
        }
        machine_tick();
    }
}

/* ---- sound: the game makes one frame at a time, the card takes blocks at its own pace. A cushion is kept queued and the playback speed
   follows the queue (within 0.8 percent), so it neither drains nor grows when the two clocks differ. ---- */
#define AU_TARGET (32768 * 80 / 1000)
static void audio_pump(int idle) {
    static int16_t buf[4096 * 2]; static const int16_t zero[1024 * 2]; static double avg = AU_TARGET;
    int n = audio_drain(buf, 4096);
    if (!astream) return;
    if (idle) { SDL_ClearAudioStream(astream); return; }         /* paused / fast forward: drop the samples */
    int q = SDL_GetAudioStreamQueued(astream) / 4;
    if (q == 0 || q > AU_TARGET * 3) {                           /* start, an underrun or far too much queued: back to the cushion */
        SDL_ClearAudioStream(astream);
        for (int need = AU_TARGET; need > 0; need -= 1024) SDL_PutAudioStreamData(astream, zero, (need < 1024 ? need : 1024) * 4);
        avg = AU_TARGET;
    }
    SDL_PutAudioStreamData(astream, buf, n * 4);
    avg += (SDL_GetAudioStreamQueued(astream) / 4 - avg) * 0.02;
    double r = 1.0 + (avg - AU_TARGET) / AU_TARGET * 0.04;
    SDL_SetAudioStreamFrequencyRatio(astream, (float)fmin(1.008, fmax(0.992, r)));
}

/* ---- input: KEYINPUT bits 0-9 = A B Select Start Right Left Up Down R L, 10 / 11 = X / Y ---- */
static unsigned keys_now(void) {
    static const struct { SDL_Scancode key; SDL_GamepadButton btn; unsigned bit; } map[] = {
        { SDL_SCANCODE_X, SDL_GAMEPAD_BUTTON_EAST, 1 << 0 }, { SDL_SCANCODE_Z, SDL_GAMEPAD_BUTTON_SOUTH, 1 << 1 },
        { SDL_SCANCODE_BACKSPACE, SDL_GAMEPAD_BUTTON_BACK, 1 << 2 }, { SDL_SCANCODE_RETURN, SDL_GAMEPAD_BUTTON_START, 1 << 3 },
        { SDL_SCANCODE_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, 1 << 4 }, { SDL_SCANCODE_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT, 1 << 5 },
        { SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP, 1 << 6 }, { SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN, 1 << 7 },
        { SDL_SCANCODE_W, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, 1 << 8 }, { SDL_SCANCODE_Q, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 1 << 9 },
        { SDL_SCANCODE_S, SDL_GAMEPAD_BUTTON_NORTH, 1 << 10 }, { SDL_SCANCODE_A, SDL_GAMEPAD_BUTTON_WEST, 1 << 11 } };
    const bool *k = SDL_GetKeyboardState(NULL); unsigned m = 0;
    for (size_t i = 0; i < sizeof map / sizeof *map; i++) if (k[map[i].key] || (pad && SDL_GetGamepadButton(pad, map[i].btn))) m |= map[i].bit;
    if (pad) {                                                   /* the left stick as a second D-pad */
        int x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX), y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
        if (x > 16000) m |= 1 << 4; if (x < -16000) m |= 1 << 5; if (y < -16000) m |= 1 << 6; if (y > 16000) m |= 1 << 7;
    }
    return m;
}
static void touch_update(void) {                                 /* left mouse button on the lower screen */
    float wx, wy, x, y; Uint32 b = SDL_GetMouseState(&wx, &wy);
    SDL_RenderCoordinatesFromWindow(ren, wx, wy, &x, &y);
    touch_down = (b & SDL_BUTTON_LMASK) && x >= 0 && x < 256 && y >= 192 && y < 384;
    if (touch_down) { touch_x = (int)x; touch_y = (int)y - 192; }
}

static void draw(void) {
    rt_render_screens(fb[0], fb[1]);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255); SDL_RenderClear(ren);
    for (int s = 0; s < 2; s++) { SDL_UpdateTexture(tex[s], NULL, fb[s], 256 * 4); SDL_FRect r = { 0, s * 192.0f, 256, 192 }; SDL_RenderTexture(ren, tex[s], NULL, &r); }
}

int main(int argc, char **argv) {
    static char root[600], dir[700], rom[900], save[700];
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) fail(SDL_GetError());
    if (argc >= 3) {
        snprintf(dir, sizeof dir, "%s", argv[1]); snprintf(rom, sizeof rom, "%s", argv[2]); snprintf(save, sizeof save, "%s", argc > 3 ? argv[3] : "dqm.sav");
    } else {
        snprintf(root, sizeof root, "%s../", SDL_GetBasePath());
        snprintf(dir, sizeof dir, "%sextracted", root); snprintf(save, sizeof save, "%sdqm.sav", root);
        char roms[700]; snprintf(roms, sizeof roms, "%sroms", root);
        int n = 0; char **found = SDL_GlobDirectory(roms, "*.nds", SDL_GLOB_CASEINSENSITIVE, &n);
        if (!found || !n) fail("No .nds file in the roms folder.");
        snprintf(rom, sizeof rom, "%s/%s", roms, found[0]); SDL_free(found);
    }
    rt_language = system_language();
    boot(dir, rom, save);

    if (!SDL_CreateWindowAndRenderer(APP_TITLE, 512, 768, SDL_WINDOW_RESIZABLE, &win, &ren)) fail(SDL_GetError());
    SDL_SetRenderLogicalPresentation(ren, 256, 384, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    for (int s = 0; s < 2; s++) { tex[s] = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, 256, 192); SDL_SetTextureScaleMode(tex[s], SDL_SCALEMODE_NEAREST); }
    SDL_AudioSpec spec = { SDL_AUDIO_S16, 2, 32768 };
    astream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (astream) SDL_ResumeAudioStreamDevice(astream); else fprintf(stderr, "audio: %s\n", SDL_GetError());

    unsigned long long frame = 0, limit = getenv("DQM_EXIT") ? strtoull(getenv("DQM_EXIT"), 0, 10) : 0;
    int running = 1, paused = 0, full = 0;
    Uint64 next = SDL_GetTicksNS(), start = next;
    const Uint64 period = 16715113;                              /* ns: 33.513982 MHz / (6 * 355 * 263) = 59.8261 frames a second */
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) running = 0;
            else if (e.type == SDL_EVENT_GAMEPAD_ADDED && !pad) pad = SDL_OpenGamepad(e.gdevice.which);
            else if (e.type == SDL_EVENT_GAMEPAD_REMOVED && pad && SDL_GetGamepadID(pad) == e.gdevice.which) { SDL_CloseGamepad(pad); pad = NULL; }
            else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                if (e.key.scancode == SDL_SCANCODE_P) paused = !paused;
                else if (e.key.scancode == SDL_SCANCODE_F11 || (e.key.scancode == SDL_SCANCODE_ESCAPE && full)) SDL_SetWindowFullscreen(win, full = !full);
            }
        }
        int turbo = SDL_GetKeyboardState(NULL)[SDL_SCANCODE_TAB];
        unsigned m = keys_now(); host_keys = (uint16_t)(m & 0x3FF); host_ext = (uint16_t)(m >> 10);
        touch_update();
        if (!paused) { run_frame(); frame++; if (frame % 60 == 0) rt_save_flush(); }
        audio_pump(paused || turbo);
        draw();
        if (limit && frame >= limit) break;
        SDL_RenderPresent(ren);
        if (limit || (turbo && !paused)) { next = SDL_GetTicksNS(); continue; }
        next += period;
        Uint64 now = SDL_GetTicksNS();
        if (now < next) SDL_DelayPrecise(next - now); else if (now - next > 4 * period) next = now;    /* too slow: do not try to catch up */
    }
    if (limit) fprintf(stderr, "front: %llu frames in %.2f s\n", frame, (double)(SDL_GetTicksNS() - start) / 1e9);
    if (getenv("DQM_WINSHOT")) { SDL_Surface *s = SDL_RenderReadPixels(ren, NULL); if (s) { SDL_SavePNG(s, getenv("DQM_WINSHOT")); SDL_DestroySurface(s); } }
    rt_save_flush();
    SDL_Quit();
    return 0;
}
