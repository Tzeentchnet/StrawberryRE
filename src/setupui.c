/* setupui.c - the first-start window (ROADMAP Phase 1, item 3 "Progress UI"): pick the disc, the folder, the language
 * and the options, install with a progress bar, then play. It drives the same install_run() as --install, on a worker
 * thread; its console output (say/say_err) goes to the window's log through say_hook.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Plain Win32 controls laid out in code (no dialog templates), at the window's DPI (the manifest asks for per-monitor
 * v2), so it is sharp on any display and follows the window between monitors. Shown when StrawberryRE.exe starts with
 * no arguments and finds no install, or with --setup. */
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#define COBJMACROS
#include "setupui.h"
#include "controls.h"
#include "disc/disc.h"
#include "install.h"
#include "version.h"
#include <windows.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

enum {
    ID_SRC = 100, ID_SRC_IMAGE, ID_SRC_FOLDER, ID_DEST, ID_DEST_BROWSE, ID_LANG, ID_QUALITY, ID_MODE, ID_PAD,
    ID_WINDOWED, ID_BORDERLESS, ID_SKIP, ID_VOICES, ID_PRINT, ID_PROGRESS, ID_STATUS, ID_LOG, ID_INSTALL, ID_PLAY,
    ID_CLOSE, ID_KEYS,
    L_SRC = 200, L_DEST, L_LANG, L_QUALITY, L_MODE, L_PAD
};
#define WM_APP_LOG (WM_APP + 1)      /* wParam: is_err, lParam: malloc'd text */
#define WM_APP_PROGRESS (WM_APP + 2) /* wParam: permille */
#define WM_APP_DONE (WM_APP + 3)     /* wParam: install_run's result */

static const char *const LANG_CODE[4] = {"eng", "fra", "nor", "dan"};
static const wchar_t *const LANG_NAME[4] = {L"English", L"Français", L"Norsk", L"Dansk"};

typedef struct ui {
    HWND wnd;
    HFONT font;
    UINT dpi;
    HANDLE worker;
    volatile long cancel;
    int busy, installed, play;
    LONG last_permille;
    int modes[32][2], nmodes;
    /* what the worker reads; stays put while it runs */
    install_opts o;
    wchar_t src[MAX_PATH], dest[MAX_PATH];
    char lang[4];
} ui;

static ui U;

static int S(int v) { return MulDiv(v, (int)U.dpi, 96); }
static HWND item(int id) { return GetDlgItem(U.wnd, id); }

/* --- helpers ------------------------------------------------------------------------------------------------------ */
static int file_exists(const wchar_t *dir, const wchar_t *name)
{
    wchar_t p[MAX_PATH + 64];
    _snwprintf(p, MAX_PATH + 63, L"%ls\\%ls", dir, name);
    p[MAX_PATH + 63] = 0;
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static void get_text(int id, wchar_t *buf, int n)
{
    GetWindowTextW(item(id), buf, n);
    /* trim spaces and the quotes a pasted path may carry */
    wchar_t *a = buf;
    while (*a == L' ' || *a == L'"') a++;
    size_t l = wcslen(a);
    while (l && (a[l - 1] == L' ' || a[l - 1] == L'"')) a[--l] = 0;
    memmove(buf, a, (l + 1) * sizeof *buf);
}

static int checked(int id) { return SendMessageW(item(id), BM_GETCHECK, 0, 0) == BST_CHECKED; }

static void log_append(const wchar_t *text)
{
    HWND e = item(ID_LOG);
    wchar_t buf[4200];
    size_t k = 0;
    for (const wchar_t *p = text; *p && k < 4190; p++) {
        if (*p == L'\n' && (p == text || p[-1] != L'\r')) buf[k++] = L'\r';
        buf[k++] = *p;
    }
    buf[k] = 0;
    int len = GetWindowTextLengthW(e);
    if (len > 60000) { /* keep the log short: drop the older half */
        SendMessageW(e, EM_SETSEL, 0, len / 2);
        SendMessageW(e, EM_REPLACESEL, FALSE, (LPARAM)L"");
        len = GetWindowTextLengthW(e);
    }
    SendMessageW(e, EM_SETSEL, len, len);
    SendMessageW(e, EM_REPLACESEL, FALSE, (LPARAM)buf);
}

static void hook_say(int is_err, const wchar_t *text)
{
    wchar_t *copy = _wcsdup(text);
    if (copy && !PostMessageW(U.wnd, WM_APP_LOG, (WPARAM)is_err, (LPARAM)copy)) free(copy);
}

static void hook_progress(void *ctx, unsigned long long done, unsigned long long total)
{
    (void)ctx;
    LONG pm = total ? (LONG)(done * 1000 / total) : 0;
    if (pm != InterlockedExchange(&U.last_permille, pm)) PostMessageW(U.wnd, WM_APP_PROGRESS, (WPARAM)pm, 0);
}

/* the first CD/DVD drive that holds the game's disc, else "" */
static void find_disc_drive(wchar_t *out, size_t n)
{
    out[0] = 0;
    DWORD mask = GetLogicalDrives();
    UINT old = SetErrorMode(SEM_FAILCRITICALERRORS); /* no "insert a disc" box for empty drives */
    for (int i = 2; i < 26; i++) {
        if (!(mask & (1u << i))) continue;
        wchar_t root[4] = {(wchar_t)(L'A' + i), L':', L'\\', 0};
        if (GetDriveTypeW(root) != DRIVE_CDROM) continue;
        root[2] = 0;
        if (file_exists(root, L"Setup.exe") && file_exists(root, L"DATA1.CAB")) {
            _snwprintf(out, n, L"%ls\\", root);
            break;
        }
    }
    SetErrorMode(old);
}

static void default_dest(wchar_t *out, size_t n)
{
    wchar_t base[MAX_PATH];
    DWORD k = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH - 20);
    if (k && k < MAX_PATH - 20) _snwprintf(out, n, L"%ls\\StrawberryRE", base);
    else out[0] = 0;
}

/* the options as the controls show them, for install_expected_bytes and install_run */
static void read_opts(install_opts *o, char lang[4])
{
    int li = (int)SendMessageW(item(ID_LANG), CB_GETCURSEL, 0, 0);
    if (li < 0 || li > 3) li = 0;
    memcpy(lang, LANG_CODE[li], 4);
    memset(o, 0, sizeof *o);
    o->lang = lang;
    o->all_voices = checked(ID_VOICES);
    o->print_exe = checked(ID_PRINT);
    o->fullscreen = !checked(ID_WINDOWED);
    o->borderless = checked(ID_BORDERLESS);
    o->skip_intro = checked(ID_SKIP);
    o->cfg.quality = (int)SendMessageW(item(ID_QUALITY), CB_GETCURSEL, 0, 0);
    if (o->cfg.quality < 0) o->cfg.quality = 1;
    o->cfg.pad = (int)SendMessageW(item(ID_PAD), CB_GETCURSEL, 0, 0);
    if (o->cfg.pad < 0) o->cfg.pad = GENCFG_PAD_KEYBOARD;
    int mi = (int)SendMessageW(item(ID_MODE), CB_GETCURSEL, 0, 0) - 1; /* entry 0 = automatic */
    if (mi >= 0 && mi < U.nmodes) {
        o->cfg.width = U.modes[mi][0];
        o->cfg.height = U.modes[mi][1];
    }
}

/* status line: what the install needs, the free space, and whether the folder already holds one */
static void update_status(void)
{
    if (U.busy) return;
    install_opts o;
    char lang[4];
    read_opts(&o, lang);
    wchar_t dest[MAX_PATH], line[512];
    get_text(ID_DEST, dest, MAX_PATH);
    unsigned long long need = install_expected_bytes(&o);
    int have = dest[0] && file_exists(dest, L"install.json") && file_exists(dest, L"Strawberry.exe");
    int n = _snwprintf(line, 511, L"Needs about %llu MB.", (need + (1u << 20) - 1) >> 20);
    /* free space of the folder, or of the nearest parent that exists */
    wchar_t probe[MAX_PATH];
    wcscpy(probe, dest);
    ULARGE_INTEGER freeb;
    while (probe[0]) {
        if (GetDiskFreeSpaceExW(probe, &freeb, NULL, NULL)) {
            n += _snwprintf(line + n, 511 - n, L" %llu MB free there.", freeb.QuadPart >> 20);
            break;
        }
        wchar_t *s = wcsrchr(probe, L'\\');
        if (!s) break;
        *s = 0;
    }
    if (have) _snwprintf(line + n, 511 - n, L" This folder already has an install: Play starts it.");
    line[511] = 0;
    SetWindowTextW(item(ID_STATUS), line);
    if (!U.installed) EnableWindow(item(ID_PLAY), have);
    EnableWindow(item(ID_KEYS), have);
    EnableWindow(item(ID_BORDERLESS), checked(ID_WINDOWED));
}

/* --- file/folder pickers (IFileOpenDialog) ------------------------------------------------------------------------ */
static const GUID my_CLSID_FileOpenDialog = {0xDC1C5A9C, 0xE88A, 0x4DDE, {0xA5, 0xA1, 0x60, 0xF8, 0x2A, 0x20, 0xAE, 0xF7}};
static const GUID my_IID_IFileOpenDialog = {0xD57C7288, 0xD4AD, 0x4768, {0xBE, 0x02, 0x9D, 0x96, 0x95, 0x32, 0xD9, 0x60}};

static int pick(int folders, const wchar_t *title, wchar_t *out)
{
    IFileOpenDialog *d = NULL;
    if (FAILED(CoCreateInstance(&my_CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &my_IID_IFileOpenDialog,
                                (void **)&d)))
        return 0;
    FILEOPENDIALOGOPTIONS fo = 0;
    IFileOpenDialog_GetOptions(d, &fo);
    fo |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;
    if (folders) fo |= FOS_PICKFOLDERS;
    else fo |= FOS_FILEMUSTEXIST;
    IFileOpenDialog_SetOptions(d, fo);
    IFileOpenDialog_SetTitle(d, title);
    if (!folders) {
        COMDLG_FILTERSPEC f[] = {
            {L"Disc images (*.mds, *.mdf, *.iso, *.cue, *.bin, *.ccd, *.img, *.nrg)",
             L"*.mds;*.mdf;*.iso;*.cue;*.bin;*.ccd;*.img;*.nrg"},
            {L"All files", L"*.*"},
        };
        IFileOpenDialog_SetFileTypes(d, 2, f);
    }
    int ok = 0;
    if (SUCCEEDED(IFileOpenDialog_Show(d, U.wnd))) {
        IShellItem *it = NULL;
        if (SUCCEEDED(IFileOpenDialog_GetResult(d, &it))) {
            wchar_t *p = NULL;
            if (SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &p))) {
                wcsncpy(out, p, MAX_PATH - 1);
                out[MAX_PATH - 1] = 0;
                CoTaskMemFree(p);
                ok = 1;
            }
            IShellItem_Release(it);
        }
    }
    IFileOpenDialog_Release(d);
    return ok;
}

/* --- install ------------------------------------------------------------------------------------------------------ */
/* copy this exe into the install folder, so it starts the game from there too (find_install looks next to itself) */
static void copy_self(const wchar_t *dest)
{
    wchar_t me[MAX_PATH], to[MAX_PATH + 32], full_to[MAX_PATH];
    if (!GetModuleFileNameW(NULL, me, MAX_PATH)) return;
    _snwprintf(to, MAX_PATH + 31, L"%ls\\StrawberryRE.exe", dest);
    to[MAX_PATH + 31] = 0;
    if (!GetFullPathNameW(to, MAX_PATH, full_to, NULL) || !_wcsicmp(me, full_to)) return;
    if (CopyFileW(me, full_to, FALSE)) say(L"StrawberryRE.exe copied into the folder: start the game from there\n");
    else say(L"StrawberryRE.exe could not be copied into the folder (error %lu); this copy still works\n",
             GetLastError());
}

static DWORD WINAPI worker(void *arg)
{
    (void)arg;
    int rc = install_run(&U.o);
    if (!rc) copy_self(U.dest);
    PostMessageW(U.wnd, WM_APP_DONE, (WPARAM)rc, 0);
    return 0;
}

static void set_busy(int busy)
{
    U.busy = busy;
    static const int ids[] = {ID_SRC, ID_SRC_IMAGE, ID_SRC_FOLDER, ID_DEST, ID_DEST_BROWSE, ID_LANG, ID_QUALITY,
                              ID_MODE, ID_PAD, ID_WINDOWED, ID_BORDERLESS, ID_SKIP, ID_VOICES, ID_PRINT, ID_PLAY,
                              ID_KEYS};
    for (size_t i = 0; i < sizeof ids / sizeof ids[0]; i++) EnableWindow(item(ids[i]), !busy);
    SetWindowTextW(item(ID_INSTALL), busy ? L"Cancel" : L"Install");
    if (!busy) update_status();
}

static void start_install(void)
{
    get_text(ID_SRC, U.src, MAX_PATH);
    get_text(ID_DEST, U.dest, MAX_PATH);
    if (!U.src[0]) {
        MessageBoxW(U.wnd, L"Choose the game's disc: a drive, a folder copy, or a disc image (.mds/.mdf, .iso, "
                           L".cue/.bin, .ccd/.img, .nrg).", L"StrawberryRE", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (!U.dest[0]) {
        MessageBoxW(U.wnd, L"Choose the folder to install into.", L"StrawberryRE", MB_OK | MB_ICONINFORMATION);
        return;
    }
    read_opts(&U.o, U.lang);
    U.o.src = U.src;
    U.o.dest = U.dest;
    U.o.progress = hook_progress;
    U.o.cancel = &U.cancel;
    U.cancel = 0;
    U.last_permille = -1;
    U.installed = 0;
    SendMessageW(item(ID_PROGRESS), PBM_SETPOS, 0, 0);
    SetWindowTextW(item(ID_LOG), L"");
    SetWindowTextW(item(ID_STATUS), L"Installing...");
    set_busy(1);
    U.worker = CreateThread(NULL, 0, worker, NULL, 0, NULL);
    if (!U.worker) {
        set_busy(0);
        log_append(L"Cannot start the install thread.\n");
    }
}

/* --- layout ------------------------------------------------------------------------------------------------------- */
static void make_font(void)
{
    NONCLIENTMETRICSW m;
    memset(&m, 0, sizeof m);
    m.cbSize = sizeof m;
    HFONT f = NULL;
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof m, &m, 0, U.dpi))
        f = CreateFontIndirectW(&m.lfMessageFont);
    if (!f) f = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    if (U.font && U.font != (HFONT)GetStockObject(DEFAULT_GUI_FONT)) DeleteObject(U.font);
    U.font = f;
}

static BOOL CALLBACK set_font(HWND c, LPARAM f)
{
    SendMessageW(c, WM_SETFONT, (WPARAM)f, TRUE);
    return TRUE;
}

/* all sizes in 96-dpi units, scaled by S() */
#define MARGIN 12
#define ROW 30
#define LABEL_W 78
#define BTN_W 92
#define CTL_H 24

static void place(int id, int x, int y, int w, int h)
{
    SetWindowPos(item(id), NULL, S(x), S(y), S(w), S(h), SWP_NOZORDER | SWP_NOACTIVATE);
}

static void layout(void)
{
    RECT rc;
    GetClientRect(U.wnd, &rc);
    int W = MulDiv(rc.right, 96, (int)U.dpi), H = MulDiv(rc.bottom, 96, (int)U.dpi);
    int x0 = MARGIN, xe = W - MARGIN, y = MARGIN, lx = x0 + LABEL_W;
    int lab_dy = 4; /* labels sit a little lower than the edit boxes beside them */

    place(L_SRC, x0, y + lab_dy, LABEL_W, CTL_H);
    place(ID_SRC_FOLDER, xe - BTN_W, y, BTN_W, CTL_H);
    place(ID_SRC_IMAGE, xe - 2 * BTN_W - 6, y, BTN_W, CTL_H);
    place(ID_SRC, lx, y, xe - 2 * BTN_W - 12 - lx, CTL_H);
    y += ROW;
    place(L_DEST, x0, y + lab_dy, LABEL_W, CTL_H);
    place(ID_DEST_BROWSE, xe - BTN_W, y, BTN_W, CTL_H);
    place(ID_DEST, lx, y, xe - BTN_W - 6 - lx, CTL_H);
    y += ROW + 6;

    int half = (xe - x0) / 2, cw = half - LABEL_W - 12;
    place(L_LANG, x0, y + lab_dy, LABEL_W, CTL_H);
    place(ID_LANG, lx, y, cw, 200);
    place(L_QUALITY, x0 + half, y + lab_dy, LABEL_W, CTL_H);
    place(ID_QUALITY, x0 + half + LABEL_W, y, cw, 200);
    y += ROW;
    place(L_MODE, x0, y + lab_dy, LABEL_W, CTL_H);
    place(ID_MODE, lx, y, cw, 300);
    place(L_PAD, x0 + half, y + lab_dy, LABEL_W, CTL_H);
    place(ID_PAD, x0 + half + LABEL_W, y, cw, 200);
    y += ROW + 6;

    place(ID_WINDOWED, x0, y, half - 6, CTL_H - 4);
    place(ID_VOICES, x0 + half, y, half, CTL_H - 4);
    y += CTL_H - 2;
    place(ID_BORDERLESS, x0 + 18, y, half - 24, CTL_H - 4);
    place(ID_PRINT, x0 + half, y, half, CTL_H - 4);
    y += CTL_H - 2;
    place(ID_SKIP, x0, y, half - 6, CTL_H - 4);
    y += CTL_H + 6;

    place(ID_STATUS, x0, y, xe - x0, CTL_H - 6);
    y += CTL_H - 2;
    place(ID_PROGRESS, x0, y, xe - x0, 16);
    y += 24;
    int by = H - MARGIN - CTL_H + 2;
    place(ID_LOG, x0, y, xe - x0, by - 8 - y);
    place(ID_KEYS, x0, by, BTN_W, CTL_H + 2);
    place(ID_CLOSE, xe - BTN_W, by, BTN_W, CTL_H + 2);
    place(ID_PLAY, xe - 2 * BTN_W - 6, by, BTN_W, CTL_H + 2);
    place(ID_INSTALL, xe - 3 * BTN_W - 12, by, BTN_W, CTL_H + 2);
}

static HWND ctl(const wchar_t *cls, const wchar_t *text, DWORD style, DWORD ex, int id)
{
    return CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, U.wnd, (HMENU)(INT_PTR)id,
                           GetModuleHandleW(NULL), NULL);
}

static void fill_modes(HWND combo)
{
    SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)L"Automatic (1024 x 768)");
    DEVMODEW dm;
    memset(&dm, 0, sizeof dm);
    dm.dmSize = sizeof dm;
    U.nmodes = 0;
    for (DWORD i = 0; EnumDisplaySettingsW(NULL, i, &dm) && U.nmodes < 32; i++) {
        int w = (int)dm.dmPelsWidth, h = (int)dm.dmPelsHeight, dup = 0;
        if (w < 640 || h < 480 || dm.dmBitsPerPel < 32) continue;
        for (int j = 0; j < U.nmodes; j++) dup |= U.modes[j][0] == w && U.modes[j][1] == h;
        if (dup) continue;
        /* sorted by size */
        int at = U.nmodes;
        while (at && (U.modes[at - 1][0] > w || (U.modes[at - 1][0] == w && U.modes[at - 1][1] > h))) {
            U.modes[at][0] = U.modes[at - 1][0];
            U.modes[at][1] = U.modes[at - 1][1];
            at--;
        }
        U.modes[at][0] = w;
        U.modes[at][1] = h;
        U.nmodes++;
    }
    for (int j = 0; j < U.nmodes; j++) {
        wchar_t t[32];
        _snwprintf(t, 32, L"%d x %d", U.modes[j][0], U.modes[j][1]);
        SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)t);
    }
    SendMessageW(combo, CB_SETCURSEL, 0, 0);
}

static void create_controls(void)
{
    const DWORD edit = WS_TABSTOP | ES_AUTOHSCROLL, btn = WS_TABSTOP | BS_PUSHBUTTON,
                chk = WS_TABSTOP | BS_AUTOCHECKBOX, combo = WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST;
    ctl(L"STATIC", L"Disc:", SS_LEFT, 0, L_SRC);
    ctl(L"EDIT", L"", edit, WS_EX_CLIENTEDGE, ID_SRC);
    ctl(L"BUTTON", L"Image file...", btn, 0, ID_SRC_IMAGE);
    ctl(L"BUTTON", L"Drive/folder...", btn, 0, ID_SRC_FOLDER);
    ctl(L"STATIC", L"Install to:", SS_LEFT, 0, L_DEST);
    ctl(L"EDIT", L"", edit, WS_EX_CLIENTEDGE, ID_DEST);
    ctl(L"BUTTON", L"Browse...", btn, 0, ID_DEST_BROWSE);
    ctl(L"STATIC", L"Voices:", SS_LEFT, 0, L_LANG);
    HWND c = ctl(L"COMBOBOX", L"", combo, 0, ID_LANG);
    const char *def = install_default_lang();
    for (int i = 0; i < 4; i++) {
        SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)LANG_NAME[i]);
        if (!strcmp(def, LANG_CODE[i])) SendMessageW(c, CB_SETCURSEL, (WPARAM)i, 0);
    }
    ctl(L"STATIC", L"Graphics:", SS_LEFT, 0, L_QUALITY);
    c = ctl(L"COMBOBOX", L"", combo, 0, ID_QUALITY);
    SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)L"Low");
    SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)L"Medium");
    SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)L"High");
    SendMessageW(c, CB_SETCURSEL, 1, 0);
    ctl(L"STATIC", L"Resolution:", SS_LEFT, 0, L_MODE);
    fill_modes(ctl(L"COMBOBOX", L"", combo, 0, ID_MODE));
    ctl(L"STATIC", L"Controls:", SS_LEFT, 0, L_PAD);
    c = ctl(L"COMBOBOX", L"", combo, 0, ID_PAD);
    SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)L"Keyboard");
    SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)L"Gamepad (analog)");
    SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)L"Gamepad (digital)");
    SendMessageW(c, CB_SETCURSEL, GENCFG_PAD_KEYBOARD, 0);
    ctl(L"BUTTON", L"Play in a window (recommended)", chk, 0, ID_WINDOWED);
    ctl(L"BUTTON", L"Without a frame", chk, 0, ID_BORDERLESS);
    ctl(L"BUTTON", L"Skip the logo videos", chk, 0, ID_SKIP);
    ctl(L"BUTTON", L"Install the voices of all four languages", chk, 0, ID_VOICES);
    ctl(L"BUTTON", L"Also install the colouring-page printer", chk, 0, ID_PRINT);
    ctl(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, 0, ID_STATUS);
    c = ctl(PROGRESS_CLASSW, L"", 0, 0, ID_PROGRESS);
    SendMessageW(c, PBM_SETRANGE32, 0, 1000);
    ctl(L"EDIT", L"", WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, WS_EX_CLIENTEDGE, ID_LOG);
    ctl(L"BUTTON", L"Keys...", btn, 0, ID_KEYS);
    ctl(L"BUTTON", L"Install", btn | BS_DEFPUSHBUTTON, 0, ID_INSTALL);
    ctl(L"BUTTON", L"Play", btn, 0, ID_PLAY);
    ctl(L"BUTTON", L"Close", btn, 0, ID_CLOSE);
    SendMessageW(item(ID_WINDOWED), BM_SETCHECK, BST_CHECKED, 0);

    wchar_t t[MAX_PATH];
    find_disc_drive(t, MAX_PATH);
    SetWindowTextW(item(ID_SRC), t);
    default_dest(t, MAX_PATH);
    SetWindowTextW(item(ID_DEST), t);
    log_append(L"StrawberryRE " STRAWBERRYRE_VERSION_W L" installs the original Strawberry Shortcake: The Sweet Dreams "
               L"Game from your own disc into one folder. Nothing is written anywhere else: no registry, no DirectX "
               L"setup, no admin rights.\n"
               L"The game has its own menu for the language of its text; the choice here is for the spoken voices.\n");
    if (!item(ID_SRC) || !GetWindowTextLengthW(item(ID_SRC)))
        log_append(L"No game disc found in a drive: choose a disc image or a folder copy.\n");
}

/* --- window ------------------------------------------------------------------------------------------------------- */
static LRESULT CALLBACK wndproc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        U.wnd = w;
        U.dpi = GetDpiForWindow(w);
        create_controls();
        make_font();
        EnumChildWindows(w, set_font, (LPARAM)U.font);
        layout();
        update_status();
        return 0;
    case WM_SIZE:
        layout();
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *m = (MINMAXINFO *)lp;
        UINT dpi = U.dpi ? U.dpi : 96;
        m->ptMinTrackSize.x = MulDiv(560, (int)dpi, 96);
        m->ptMinTrackSize.y = MulDiv(500, (int)dpi, 96);
        return 0;
    }
    case WM_DPICHANGED: {
        U.dpi = HIWORD(wp);
        make_font();
        EnumChildWindows(w, set_font, (LPARAM)U.font);
        RECT *r = (RECT *)lp;
        SetWindowPos(w, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        layout();
        return 0;
    }
    case WM_CTLCOLORSTATIC: /* labels on the window colour, the read-only log white */
        if ((HWND)lp == item(ID_LOG)) {
            SetBkColor((HDC)wp, GetSysColor(COLOR_WINDOW));
            return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
        }
        SetBkMode((HDC)wp, TRANSPARENT);
        return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        wchar_t p[MAX_PATH];
        switch (id) {
        case ID_SRC_IMAGE:
            if (pick(0, L"Choose the disc image", p)) SetWindowTextW(item(ID_SRC), p);
            return 0;
        case ID_SRC_FOLDER:
            if (pick(1, L"Choose the disc drive, or a folder with a copy of the disc", p))
                SetWindowTextW(item(ID_SRC), p);
            return 0;
        case ID_DEST_BROWSE:
            if (pick(1, L"Choose the folder to install the game into", p)) {
                /* an empty folder or one with an install: as chosen; otherwise a StrawberryRE folder inside it */
                size_t l = wcslen(p);
                WIN32_FIND_DATAW fd;
                wchar_t pat[MAX_PATH + 4];
                _snwprintf(pat, MAX_PATH + 3, L"%ls\\*", p);
                pat[MAX_PATH + 3] = 0;
                int empty = 1;
                HANDLE h = FindFirstFileW(pat, &fd);
                if (h != INVALID_HANDLE_VALUE) {
                    do
                        if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) empty = 0;
                    while (empty && FindNextFileW(h, &fd));
                    FindClose(h);
                }
                if (!empty && !file_exists(p, L"Strawberry.exe") && l + 14 < MAX_PATH)
                    wcscat(p, p[l - 1] == L'\\' ? L"StrawberryRE" : L"\\StrawberryRE");
                SetWindowTextW(item(ID_DEST), p);
            }
            return 0;
        case ID_DEST:
            if (code == EN_CHANGE) update_status();
            return 0;
        case ID_LANG:
        case ID_MODE:
        case ID_QUALITY:
        case ID_PAD:
            if (code == CBN_SELCHANGE) update_status();
            return 0;
        case ID_WINDOWED:
        case ID_VOICES:
        case ID_PRINT:
            update_status();
            return 0;
        case ID_INSTALL:
            if (U.busy) {
                InterlockedExchange(&U.cancel, 1);
                SetWindowTextW(item(ID_STATUS), L"Cancelling after the current file...");
                EnableWindow(item(ID_INSTALL), FALSE);
            } else
                start_install();
            return 0;
        case IDOK: /* Enter: Play when there is an install to start, else Install */
            if (U.busy) return 0;
            if (!IsWindowEnabled(item(ID_PLAY))) {
                start_install();
                return 0;
            }
            /* fall through */
        case ID_PLAY:
            get_text(ID_DEST, U.dest, MAX_PATH);
            U.play = 1;
            DestroyWindow(w);
            return 0;
        case ID_KEYS:
            get_text(ID_DEST, U.dest, MAX_PATH);
            if (controls_run(w, U.dest)) MessageBoxW(w, disc_err, L"StrawberryRE", MB_OK | MB_ICONERROR);
            return 0;
        case ID_CLOSE:
        case IDCANCEL:
            SendMessageW(w, WM_CLOSE, 0, 0);
            return 0;
        }
        break;
    }
    case WM_APP_LOG: {
        wchar_t *t = (wchar_t *)lp;
        if (t) {
            log_append(t);
            free(t);
        }
        return 0;
    }
    case WM_APP_PROGRESS:
        SendMessageW(item(ID_PROGRESS), PBM_SETPOS, wp, 0);
        return 0;
    case WM_APP_DONE:
        WaitForSingleObject(U.worker, INFINITE);
        CloseHandle(U.worker);
        U.worker = NULL;
        EnableWindow(item(ID_INSTALL), TRUE);
        if (wp == 0) {
            U.installed = 1;
            SendMessageW(item(ID_PROGRESS), PBM_SETPOS, 1000, 0);
            set_busy(0);
            SetWindowTextW(item(ID_STATUS), L"Installed. Press Play to start the game.");
            EnableWindow(item(ID_PLAY), TRUE);
            SetFocus(item(ID_PLAY));
        } else {
            set_busy(0);
            SetWindowTextW(item(ID_STATUS), U.cancel ? L"Cancelled: the folder holds an incomplete install."
                                                     : L"The install failed: see the log below.");
        }
        return 0;
    case WM_CLOSE:
        if (U.busy) {
            if (MessageBoxW(w, L"Stop the install? The folder will hold an incomplete install.", L"StrawberryRE",
                            MB_YESNO | MB_ICONQUESTION) != IDYES)
                return 0;
            InterlockedExchange(&U.cancel, 1);
            WaitForSingleObject(U.worker, INFINITE);
        }
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

int setupui_run(wchar_t *play_dir, size_t n)
{
    INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    HRESULT co = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    memset(&U, 0, sizeof U);
    U.dpi = 96;
    say_hook = hook_say;

    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    wc.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    wc.lpszClassName = L"StrawberryRESetup";
    RegisterClassExW(&wc);

    UINT dpi = GetDpiForSystem();
    RECT r = {0, 0, MulDiv(620, (int)dpi, 96), MulDiv(560, (int)dpi, 96)};
    DWORD style = WS_OVERLAPPEDWINDOW;
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, dpi);
    HWND w = CreateWindowExW(0, wc.lpszClassName, L"StrawberryRE " STRAWBERRYRE_VERSION_W L" — install from your disc",
                             style, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, inst,
                             NULL);
    if (!w) {
        say_hook = NULL;
        if (SUCCEEDED(co)) CoUninitialize();
        return -1;
    }
    ShowWindow(w, SW_SHOWNORMAL);
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (IsDialogMessageW(w, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    say_hook = NULL;
    if (U.font && U.font != (HFONT)GetStockObject(DEFAULT_GUI_FONT)) DeleteObject(U.font);
    if (SUCCEEDED(co)) CoUninitialize();
    if (!U.play) return 0;
    wcsncpy(play_dir, U.dest, n - 1);
    play_dir[n - 1] = 0;
    return 1;
}
