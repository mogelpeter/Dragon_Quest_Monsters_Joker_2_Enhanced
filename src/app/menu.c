/* Native Windows menu bar in dark mode. Popups use Windows' own dark menu theme (uxtheme ordinals, Windows 10 1903+), the bar itself is
   painted through the undocumented WM_UAHDRAWMENU / WM_UAHDRAWMENUITEM messages of a subclassed window procedure. GPL-3.0-or-later. */
#include "menu.h"
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <commdlg.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- every option of the menu bar, once: a new one needs a line here and a case in front.c ---- */
enum { END_OF_LIST, SUB, END, ITEM, SEP };
typedef struct { unsigned char kind; int id; const char *label, *key; } Item;
#define S(t)       { SUB, 0, t, NULL }
#define E          { END, 0, NULL, NULL }
#define LINE       { SEP, 0, NULL, NULL }
#define I(id, t, k) { ITEM, id, t, k }
static const Item items[] = {
    S("&Game"),
        I(MI_PAUSE, "&Pause", "P"), I(MI_TURBO, "&Fast forward", "Tab"), I(MI_RESET, "&Reset...", "Ctrl+R"),
        LINE,
        S("&Volume"),
            I(MI_MUTE, "&Mute", "M"), LINE, I(MI_VOL0, "100%", NULL), I(MI_VOL0 + 1, "75%", NULL), I(MI_VOL0 + 2, "50%", NULL), I(MI_VOL0 + 3, "25%", NULL), I(MI_VOL0 + 4, "0%", NULL),
        E,
        S("&Language"),
            I(MI_LANG0, "&Like this computer", NULL), LINE, I(MI_LANG0 + 1, "&English", NULL), I(MI_LANG0 + 2, "&Fran\xc3\xa7" "ais", NULL), I(MI_LANG0 + 3, "&Deutsch", NULL),
            I(MI_LANG0 + 4, "&Italiano", NULL), I(MI_LANG0 + 5, "E&spa\xc3\xb1ol", NULL),
        E,
        LINE,
        S("Save s&lot"),
            I(MI_SLOT1, "Slot &1", NULL), I(MI_SLOT1 + 1, "Slot &2", NULL), I(MI_SLOT1 + 2, "Slot &3", NULL), I(MI_SLOT1 + 3, "Slot &4", NULL), I(MI_SLOT1 + 4, "Slot &5", NULL),
        E,
        S("S&napshots (save states)"),
            I(MI_SNAP_SAVE, "&Take a snapshot (quick slot)", "F5"), I(MI_SNAP_LOAD, "&Load the quick snapshot", "F7"), I(MI_SNAPS, "&All snapshots...", "Shift+F5"),
            LINE,
            I(MI_SNAP_UNDO, "&Undo the last load", NULL), I(MI_SNAP_AUTO, "A&utomatic snapshot every 5 minutes", NULL),
        E,
        I(MI_SAVE_EXPORT, "&Export save file...", NULL), I(MI_SAVE_IMPORT, "&Import save file...", NULL), I(MI_BACKUPS, "Save &backups...", "F8"),
        LINE,
        I(MI_MODS, "&Mods...", "Shift+F4"),
        I(MI_SHOT, "Save &screenshot", "F12"), I(MI_FOLDER, "&Open the game folder (saves, screenshots)", NULL),
        LINE,
        I(MI_EXIT, "E&xit", "Alt+F4"),
    E,
    S("G&raphics"),
        I(MI_CLASSIC, "&Classic: exactly like the DS", NULL), I(MI_ENHANCED, "&Enhanced: sharper 3D", NULL),
        LINE,
        S("3D &resolution (Enhanced)"),
            I(MI_RES1, "1x (DS)", NULL), I(MI_RES2, "2x", NULL), I(MI_RES4, "4x", NULL), I(MI_RES8, "8x (needs a fast PC)", NULL),
        E,
        I(MI_HDTEXT, "&HD text", NULL),
        I(MI_SMOOTH, "S&mooth scaling", NULL),
    E,
    S("&View"),
        I(MI_STACKED, "S&tacked", "F2"), I(MI_SIDE, "&Side by side", "F2"), I(MI_WIDE, "&Widescreen", "F2"), I(MI_SWAP, "Swa&p the screens", "F9"),
        S("Widescreen &options"),
            I(MI_WCORNER, "Small screen: bottom &left", NULL), I(MI_WCORNER + 1, "Small screen: bottom &right", NULL), I(MI_WCORNER + 2, "Small screen: &top left", NULL), I(MI_WCORNER + 3, "Small screen: t&op right", NULL),
            LINE,
            I(MI_WSIZE, "Small screen size: &25%", NULL), I(MI_WSIZE + 1, "Small screen size: &33%", NULL), I(MI_WSIZE + 2, "Small screen size: &50%", NULL),
            LINE,
            I(MI_WOPACITY, "Opacity &100%", NULL), I(MI_WOPACITY + 1, "Opacity &75%", NULL), I(MI_WOPACITY + 2, "Opacity &50%", NULL), I(MI_WOPACITY + 3, "Opacity 2&5%", NULL),
            LINE,
            I(MI_WAUTO, "&Dynamic: hide the small screen when the mouse rests", NULL),
        E,
        LINE,
        S("&Window size"),
            I(MI_SIZE1, "1x", "F3"), I(MI_SIZE1 + 1, "2x", "F3"), I(MI_SIZE1 + 2, "3x", "F3"), I(MI_SIZE1 + 3, "4x", "F3"), I(MI_SIZE1 + 5, "6x", "F3"), I(MI_SIZE1 + 7, "8x", "F3"),
        E,
        I(MI_INTEGER, "&Integer scaling", NULL), I(MI_FULL, "&Fullscreen", "F11"),
        LINE,
        I(MI_FPS, "Show the frame &rate in the title", NULL), I(MI_PAUSE_BG, "Pause when the window is in the &background", NULL),
    E,
    S("&Cheats"),
        I(MI_CHEATS, "&Cheat list...", "F4"), I(MI_CHEATS_OFF, "Turn &all cheats off", NULL),
    E,
    S("&Help"),
        I(MI_CONTROLS, "&Controls...", "F1"), I(MI_OPEN_CONTROLS, "&Edit controls.ini", NULL), I(MI_OPEN_SETTINGS, "Edit &settings.ini", NULL),
        I(MI_BUG, "&Report a bug...", "F10"), I(MI_UPDATE, "Check for &updates...", "F6"), I(MI_UPDATE_AUTO, "Look for updates when the game &starts", NULL),
        I(MI_DISCORD, "Join the &Discord (message me)", NULL), I(MI_GITHUB, "Project on &GitHub", NULL),
        LINE,
        I(MI_ABOUT, "&About...", NULL),
    E,
    { END_OF_LIST, 0, NULL, NULL },
};

#define WM_UAHDRAWMENU 0x0091
#define WM_UAHDRAWMENUITEM 0x0092
typedef struct { HMENU hmenu; HDC hdc; DWORD dwFlags; } UAHMENU;
typedef union { struct { DWORD cx, cy; } rgsizeBar[2]; struct { DWORD cx, cy; } rgsizePopup[4]; } UAHMENUITEMMETRICS;
typedef struct { DWORD rgcx[4]; DWORD fUpdateMaxWidths : 2; } UAHMENUPOPUPMETRICS;
typedef struct { int iPosition; UAHMENUITEMMETRICS umim; UAHMENUPOPUPMETRICS umpm; } UAHMENUITEM;
typedef struct { DRAWITEMSTRUCT dis; UAHMENU um; UAHMENUITEM umi; } UAHDRAWMENUITEM;

#define QUEUE_N 32
static HWND g_hwnd; static HMENU g_bar; static WNDPROC g_orig;
static int g_queue[QUEUE_N], g_qr, g_qw;
static HBRUSH br_bar, br_hot, br_sel;
static const COLORREF col_bar = RGB(30, 30, 33), col_hot = RGB(52, 52, 58), col_sel = RGB(68, 68, 76), col_text = RGB(235, 235, 240), col_dim = RGB(120, 120, 128);

static wchar_t *widen(const char *s, wchar_t *out, int n) { if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, out, n)) out[0] = 0; return out; }

static void paint_bottom_line(HWND hwnd) {                      /* the 1 px light line Windows draws under the bar */
    MENUBARINFO mbi = { sizeof mbi };
    if (!GetMenuBarInfo(hwnd, OBJID_MENU, 0, &mbi)) return;
    RECT rc, rw; GetClientRect(hwnd, &rc); MapWindowPoints(hwnd, NULL, (POINT *)&rc, 2); GetWindowRect(hwnd, &rw);
    OffsetRect(&rc, -rw.left, -rw.top);
    RECT line = rc; line.bottom = line.top; line.top--;
    HDC dc = GetWindowDC(hwnd); FillRect(dc, &line, br_bar); ReleaseDC(hwnd, dc);
}

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_UAHDRAWMENU: {
        UAHMENU *um = (UAHMENU *)lp; MENUBARINFO mbi = { sizeof mbi };
        if (GetMenuBarInfo(hwnd, OBJID_MENU, 0, &mbi)) {
            RECT rc = mbi.rcBar, rw; GetWindowRect(hwnd, &rw); OffsetRect(&rc, -rw.left, -rw.top);
            FillRect(um->hdc, &rc, br_bar);
        }
        return 0; }
    case WM_UAHDRAWMENUITEM: {
        UAHDRAWMENUITEM *d = (UAHDRAWMENUITEM *)lp; wchar_t text[128] = L"";
        MENUITEMINFOW mi = { sizeof mi }; mi.fMask = MIIM_STRING; mi.dwTypeData = text; mi.cch = 127;
        GetMenuItemInfoW(d->um.hmenu, (UINT)d->umi.iPosition, TRUE, &mi);
        UINT st = d->dis.itemState;
        FillRect(d->um.hdc, &d->dis.rcItem, (st & ODS_SELECTED) ? br_sel : (st & ODS_HOTLIGHT) ? br_hot : br_bar);
        SetBkMode(d->um.hdc, TRANSPARENT);
        SetTextColor(d->um.hdc, (st & (ODS_GRAYED | ODS_DISABLED)) ? col_dim : col_text);
        DrawTextW(d->um.hdc, text, (int)mi.cch, &d->dis.rcItem, DT_CENTER | DT_SINGLELINE | DT_VCENTER | ((st & ODS_NOACCEL) ? DT_HIDEPREFIX : 0));
        return 0; }
    case WM_NCPAINT: case WM_NCACTIVATE: { LRESULT r = CallWindowProcW(g_orig, hwnd, msg, wp, lp); paint_bottom_line(hwnd); return r; }
    case WM_COMMAND:
        if (HIWORD(wp) == 0 && lp == 0) { int id = LOWORD(wp); if (id >= 100) { g_queue[g_qw] = id; g_qw = (g_qw + 1) % QUEUE_N; return 0; } }
        break;
    }
    return CallWindowProcW(g_orig, hwnd, msg, wp, lp);
}

static HMENU build(const Item **p) {                            /* the items from *p to the matching END */
    HMENU m = CreatePopupMenu(); wchar_t w[256];
    for (;; (*p)++) {
        const Item *it = *p;
        if (it->kind == END_OF_LIST || it->kind == END) return m;
        if (it->kind == SEP) AppendMenuW(m, MF_SEPARATOR, 0, NULL);
        else if (it->kind == SUB) { (*p)++; HMENU sub = build(p); AppendMenuW(m, MF_POPUP | MF_STRING, (UINT_PTR)sub, widen(it->label, w, 256)); }
        else {
            char t[200]; if (it->key) snprintf(t, sizeof t, "%s\t%s", it->label, it->key); else snprintf(t, sizeof t, "%s", it->label);
            AppendMenuW(m, MF_STRING, (UINT_PTR)it->id, widen(t, w, 256));
        }
    }
}

void menu_init(SDL_Window *win) {
    g_hwnd = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(win), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    if (!g_hwnd) return;                                         /* no real window (dummy video driver) */
    br_bar = CreateSolidBrush(col_bar); br_hot = CreateSolidBrush(col_hot); br_sel = CreateSolidBrush(col_sel);
    HMODULE ux = LoadLibraryW(L"uxtheme.dll");                   /* dark popups */
    if (ux) {
        typedef int (WINAPI *SetPreferredAppMode_t)(int); typedef BOOL (WINAPI *Allow_t)(HWND, BOOL); typedef void (WINAPI *Flush_t)(void);
        SetPreferredAppMode_t spam = (SetPreferredAppMode_t)(void *)GetProcAddress(ux, MAKEINTRESOURCEA(135));
        Allow_t allow = (Allow_t)(void *)GetProcAddress(ux, MAKEINTRESOURCEA(133));
        Flush_t flush = (Flush_t)(void *)GetProcAddress(ux, MAKEINTRESOURCEA(136));
        if (spam) spam(2);                                       /* ForceDark */
        if (allow) allow(g_hwnd, TRUE);
        if (flush) flush();
    }
    BOOL dark = TRUE; DwmSetWindowAttribute(g_hwnd, 20, &dark, sizeof dark);       /* DWMWA_USE_IMMERSIVE_DARK_MODE */
    COLORREF cap = RGB(30, 30, 33); DwmSetWindowAttribute(g_hwnd, 35, &cap, sizeof cap);   /* DWMWA_CAPTION_COLOR (Windows 11) */
    g_bar = CreateMenu(); wchar_t w[256];
    for (const Item *p = items; p->kind == SUB; p++) {
        const Item *head = p; p++; HMENU sub = build(&p);
        AppendMenuW(g_bar, MF_POPUP | MF_STRING, (UINT_PTR)sub, widen(head->label, w, 256));
    }
    HICON icon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1));      /* the game's DS title icon (scripts/build.bat) */
    if (icon) { SendMessageW(g_hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon); SendMessageW(g_hwnd, WM_SETICON, ICON_SMALL, (LPARAM)icon); }
    SetMenu(g_hwnd, g_bar);
    g_orig = (WNDPROC)SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, (LONG_PTR)proc);
    DrawMenuBar(g_hwnd);
}

void menu_show(int on) { if (g_bar) { SetMenu(g_hwnd, on ? g_bar : NULL); if (on) DrawMenuBar(g_hwnd); } }
void menu_check(int id, int on) { if (g_bar) CheckMenuItem(g_bar, (UINT)id, MF_BYCOMMAND | (on ? MF_CHECKED : MF_UNCHECKED)); }
void menu_enable(int id, int on) { if (g_bar) EnableMenuItem(g_bar, (UINT)id, MF_BYCOMMAND | (on ? MF_ENABLED : MF_GRAYED)); }
int menu_poll(void) { if (g_qr == g_qw) return 0; int id = g_queue[g_qr]; g_qr = (g_qr + 1) % QUEUE_N; return id; }
void menu_open_path(const char *path) { wchar_t w[1024]; ShellExecuteW(NULL, L"open", widen(path, w, 1024), NULL, NULL, SW_SHOWNORMAL); }
void menu_message(const char *title, const char *text) { wchar_t a[200], b[1600]; MessageBoxW(g_hwnd, widen(text, b, 1600), widen(title, a, 200), MB_OK | MB_ICONINFORMATION); }
int menu_confirm(const char *title, const char *text) {
    wchar_t a[200], b[800]; return MessageBoxW(g_hwnd, widen(text, b, 800), widen(title, a, 200), MB_YESNO | MB_ICONQUESTION) == IDYES;
}
int menu_pick_file(int save, const char *title, const char *def_name, char *out, size_t n) {
    wchar_t file[1024] = L"", t[200]; if (def_name) widen(def_name, file, 1024);
    OPENFILENAMEW o = { sizeof o }; o.hwndOwner = g_hwnd; o.lpstrFilter = L"Save files (*.sav;*.dsv)\0*.sav;*.dsv\0All files\0*.*\0";
    o.lpstrFile = file; o.nMaxFile = 1024; o.lpstrTitle = widen(title, t, 200); o.lpstrDefExt = L"sav";
    o.Flags = OFN_NOCHANGEDIR | OFN_EXPLORER | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST);
    if (!(save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o))) return 0;
    return WideCharToMultiByte(CP_UTF8, 0, file, -1, out, (int)n, NULL, NULL) > 0;
}
void menu_os_version(char *out, size_t n) {
    typedef LONG (WINAPI *Ver_t)(OSVERSIONINFOW *); OSVERSIONINFOW v = { sizeof v }; Ver_t f = (Ver_t)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    if (f && !f(&v)) snprintf(out, n, "Windows %lu.%lu build %lu", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber); else snprintf(out, n, "Windows");
}
int menu_http_get(const char *host, const char *path, char *out, size_t n) {
    wchar_t h[200], p[400]; int ok = 0; out[0] = 0; widen(host, h, 200); widen(path, p, 400);
    HINTERNET s = WinHttpOpen(L"dqm-enhanced", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0); if (!s) return 0;
    WinHttpSetTimeouts(s, 4000, 4000, 4000, 6000);
    HINTERNET c = WinHttpConnect(s, h, INTERNET_DEFAULT_HTTPS_PORT, 0), r = c ? WinHttpOpenRequest(c, L"GET", p, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : NULL;
    if (r && WinHttpSendRequest(r, L"Accept: application/vnd.github+json\r\n", (DWORD)-1, NULL, 0, 0, 0) && WinHttpReceiveResponse(r, NULL)) {
        DWORD code = 0, sz = sizeof code; WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &code, &sz, WINHTTP_NO_HEADER_INDEX);
        size_t used = 0; DWORD got;
        while (used + 1 < n && WinHttpReadData(r, out + used, (DWORD)(n - 1 - used), &got) && got) used += got;
        out[used] = 0; ok = code == 200;
    }
    if (r) WinHttpCloseHandle(r); if (c) WinHttpCloseHandle(c); WinHttpCloseHandle(s); return ok;
}
void menu_relaunch(void) {
    STARTUPINFOW si = { sizeof si }; PROCESS_INFORMATION pi;
    wchar_t *cmd = _wcsdup(GetCommandLineW());                   /* CreateProcessW may write into it */
    if (cmd && CreateProcessW(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    free(cmd);
}
