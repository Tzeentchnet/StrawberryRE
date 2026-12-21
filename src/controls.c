/* controls.c - the keys and the controller's buttons (ROADMAP Phase 8, docs/INPUT.md 10): Detect.exe's "Controls" page
 * in our own window. It edits general.cfg's two key tables, which the original and --view both read
 * (Settings::Load 0x44fdf0): Configuration 1 has the keyboard's keys, Configuration 2 the controller's buttons.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#include "controls.h"
#include "disc/disc.h"
#include "gencfg.h"
#include "input.h"
#include "pad.h"
#include <stdio.h>
#include <string.h>

#define NSLOT 18
#define NO_KEY 0x400u
#define NROW CONTROLS_ROWS

/* the slots of SETUP.md 1.1 that do something in the game (INPUT.md 4, 6) */
static const struct {
    const wchar_t *name, *label;
    int slot;
} ROW_OF[NROW] = {
    {L"up", L"Up", 0},
    {L"down", L"Down", 1},
    {L"left", L"Left", 2},
    {L"right", L"Right", 3},
    {L"jump", L"Jump / confirm", 6},
    {L"use", L"Use the dream", 4},
    {L"next", L"Next dream", 9},
    {L"prev", L"Previous dream", 10},
    {L"back", L"Back (menus)", 7},
    {L"pause", L"Pause", 11},
};

/* keys by position (DirectInput's codes); a single character is looked up in the keyboard's layout instead */
static const struct {
    const wchar_t *name;
    uint32_t code;
} KEY_NAME[] = {
    {L"space", 0x39}, {L"tab", 0x0f}, {L"backspace", 0x0e}, {L"capslock", 0x3a}, {L"lshift", 0x2a}, {L"rshift", 0x36},
    {L"lctrl", 0x1d}, {L"rctrl", 0x9d}, {L"lalt", 0x38}, {L"ralt", 0xb8}, {L"up", 0xc8}, {L"down", 0xd0},
    {L"left", 0xcb}, {L"right", 0xcd}, {L"insert", 0xd2}, {L"delete", 0xd3}, {L"home", 0xc7}, {L"end", 0xcf},
    {L"pageup", 0xc9}, {L"pagedown", 0xd1}, {L"num0", 0x52}, {L"num1", 0x4f}, {L"num2", 0x50}, {L"num3", 0x51},
    {L"num4", 0x4b}, {L"num5", 0x4c}, {L"num6", 0x4d}, {L"num7", 0x47}, {L"num8", 0x48}, {L"num9", 0x49},
}, PAD_NAME[] = {   /* pad_from_xinput's numbers (src/pad.c) */
    {L"X", 0x200}, {L"Y", 0x201}, {L"A", 0x202}, {L"B", 0x203}, {L"LB", 0x204}, {L"RB", 0x205}, {L"LT", 0x206},
    {L"RT", 0x207}, {L"Back", 0x208}, {L"Start", 0x209}, {L"LS", 0x20a}, {L"RS", 0x20b},
};

/* --- the tables --------------------------------------------------------------------------------------------------- */
static size_t at(int set, int slot) { return (size_t)(0xb0 + set * 4 * NSLOT + slot * 4); }

static uint32_t get(const uint8_t *f, int set, int slot)
{
    uint32_t v;
    memcpy(&v, f + at(set, slot), 4);
    return v;
}

static void put(uint8_t *f, int set, int slot, uint32_t v) { memcpy(f + at(set, slot), &v, 4); }

static int shown(int slot)
{
    for (int r = 0; r < NROW; r++)
        if (ROW_OF[r].slot == slot) return 1;
    return 0;
}

/* give the slot a code. The action that had it takes this one's old code, so none is left without; a slot that does
 * nothing in the game loses it */
static void assign(uint8_t *f, int set, int slot, uint32_t code)
{
    uint32_t old = get(f, set, slot);
    for (int i = 0; i < NSLOT; i++)
        if (i != slot && get(f, set, i) == code) put(f, set, i, shown(i) ? old : NO_KEY);
    put(f, set, slot, code);
    /* the keyboard is read through both tables (0x404b30), and Configuration 2 has the arrows as the directions: an
     * arrow given to another action no longer moves her. The stick needs no code (0x4043a0) */
    if (set == 0)
        for (int i = 0; i < NSLOT; i++)
            if (i != slot && get(f, 1, i) == code) put(f, 1, i, NO_KEY);
}

/* why a key cannot be bound, or NULL */
const wchar_t *controls_refused(uint32_t code)
{
    switch (code) {
    case 0x01: return L"Esc closes the game";
    case 0x1c: return L"Enter always confirms in the menus";
    case 0x57: return L"F11 is the full screen";
    case 0x58: return L"F12 takes a picture";
    case 0xdb: case 0xdc: return L"the Windows key leaves the game";
    case 0x00: case 0x45: case 0xc5: case 0x90: case 0x91: return L"the game cannot tell this key";
    }
    return code > 0xff ? L"the game cannot tell this key" : NULL;
}

int controls_parse(uint8_t *f, int pad, const wchar_t *arg, wchar_t *err, size_t errn)
{
    const wchar_t *opt = pad ? L"--button" : L"--key", *eq = wcschr(arg, L'='), *v = eq ? eq + 1 : L"";
    int row = -1;
    for (int r = 0; eq && r < NROW; r++)
        if (wcslen(ROW_OF[r].name) == (size_t)(eq - arg) && !_wcsnicmp(arg, ROW_OF[r].name, (size_t)(eq - arg)))
            row = r;
    err[errn - 1] = 0;
    if (row < 0 || (pad && row < 4)) {
        _snwprintf(err, errn - 1, L"%ls %ls: use ACTION=%ls, ACTION one of %lsjump, use, next, prev, back, pause", opt,
                   arg, pad ? L"BUTTON" : L"KEY", pad ? L"" : L"up, down, left, right, ");
        return -1;
    }
    uint32_t code = 0;
    if (pad) {
        for (size_t i = 0; i < sizeof PAD_NAME / sizeof PAD_NAME[0]; i++)
            if (!_wcsicmp(v, PAD_NAME[i].name)) code = PAD_NAME[i].code;
        if (!code) {
            _snwprintf(err, errn - 1, L"--button %ls: the buttons are A, B, X, Y, LB, RB, LT, RT, Back, Start, LS, RS",
                       arg);
            return -1;
        }
    } else {
        for (size_t i = 0; i < sizeof KEY_NAME / sizeof KEY_NAME[0]; i++)
            if (!_wcsicmp(v, KEY_NAME[i].name)) code = KEY_NAME[i].code;
        int fn = 0, used = 0;
        if (!code && (v[0] == L'f' || v[0] == L'F') && swscanf(v + 1, L"%d%n", &fn, &used) == 1 && !v[1 + used] &&
            fn >= 1 && fn <= 10)
            code = 0x3a + (uint32_t)fn;
        if (!code && v[0] && !v[1]) {
            SHORT vk = VkKeyScanW(v[0]);
            if (vk != -1) code = MapVirtualKeyW(LOBYTE(vk), MAPVK_VK_TO_VSC);
        }
        if (!code) {
            _snwprintf(err, errn - 1, L"--key %ls: no such key; use a character, space, tab, backspace, capslock, "
                                      L"lshift, rshift, lctrl, rctrl, lalt, ralt, up, down, left, right, insert, delete, "
                                      L"home, end, pageup, pagedown, num0 to num9 or f1 to f10", arg);
            return -1;
        }
        const wchar_t *no = controls_refused(code);
        if (no) {
            _snwprintf(err, errn - 1, L"--key %ls: %ls", arg, no);
            return -1;
        }
    }
    assign(f, pad, ROW_OF[row].slot, code);
    return 0;
}

static void code_text(uint32_t code, wchar_t *t, int n)
{
    t[0] = 0;
    if (code < 0x100) GetKeyNameTextW((LONG)((code & 0x7f) << 16 | (code & 0x80) << 17), t, n);
    for (size_t i = 0; i < sizeof PAD_NAME / sizeof PAD_NAME[0]; i++)
        if (code == PAD_NAME[i].code) _snwprintf(t, (size_t)n, L"%ls", PAD_NAME[i].name);
    if (!t[0]) _snwprintf(t, (size_t)n, code == NO_KEY ? L"(none)" : L"code 0x%x", code);
    t[n - 1] = 0;
}

void controls_text(const uint8_t *f, int pad, int row, wchar_t *t, int n)
{
    uint32_t code = get(f, pad, ROW_OF[row].slot);
    code_text(code, t, n);
    int latin = 1;
    for (const wchar_t *p = t; *p; p++) latin &= *p < 0x250;
    if (latin || code > 0xff) return;
    /* the game's font has Latin letters only: another alphabet's key by its position's name or its virtual key */
    UINT vk = MapVirtualKeyW(code, MAPVK_VSC_TO_VK);
    _snwprintf(t, (size_t)n, (vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') ? L"%c" : L"0x%x",
               vk >= '0' && vk <= 'Z' ? vk : code);
    for (size_t i = 0; i < sizeof KEY_NAME / sizeof KEY_NAME[0]; i++)
        if (code == KEY_NAME[i].code) _snwprintf(t, (size_t)n, L"%ls", KEY_NAME[i].name);
    t[n - 1] = 0;
}

void controls_hint(const uint8_t *f, int pad, int row, wchar_t *t, int n)
{
    uint8_t d[GENCFG_FILE_SIZE];
    uint32_t code = get(f, pad, ROW_OF[row].slot);
    memset(d, 0, sizeof d);
    gencfg_default_keys(d);
    memset(t, 0, sizeof *t * (size_t)n);
    if (code >= NO_KEY || (!pad && code == get(d, 0, ROW_OF[row].slot))) return;
    controls_text(f, pad, row, t, n);
    CharUpperW(t);
}

void controls_assign(uint8_t *f, int pad, int row, uint32_t code) { assign(f, pad, ROW_OF[row].slot, code); }

/* --- the window --------------------------------------------------------------------------------------------------- */
enum { ID_KEY = 100, ID_PAD = 120, ID_STATUS = 140, ID_DEFAULTS, ID_SAVE, L_ROW = 160, L_KEY = 180, L_PAD };
#define PAD_TIMER 1

static struct {
    HWND wnd, owner;
    HFONT font;
    UINT dpi;
    const wchar_t *dir;
    uint8_t f[GENCFG_FILE_SIZE];
    int dirty, open;
    int wait_row, wait_pad;    /* the row waiting for a key or a button, -1 none */
    int swallow;               /* the key just taken is still down: its repeats and its release are not the dialog's */
    uint32_t was;              /* the controller's buttons at the last look */
} C;

static HWND item(int id) { return GetDlgItem(C.wnd, id); }

static void show(const wchar_t *status)
{
    for (int r = 0; r < NROW; r++) {
        wchar_t t[64];
        code_text(get(C.f, 0, ROW_OF[r].slot), t, 64);
        SetWindowTextW(item(ID_KEY + r), C.wait_row == r && !C.wait_pad ? L"..." : t);
        if (r < 4) continue;
        code_text(get(C.f, 1, ROW_OF[r].slot), t, 64);
        SetWindowTextW(item(ID_PAD + r), C.wait_row == r && C.wait_pad ? L"..." : t);
    }
    SetWindowTextW(item(ID_STATUS), status);
}

/* the buttons down, by the original's numbers */
static int pad_buttons(uint32_t *b)
{
    PadX x;
    Pad p;
    InputBindings k;
    *b = 0;
    if (!pad_poll(&x, GetTickCount64() * 0.001)) return 0;
    input_bindings_default(&k);
    pad_from_xinput(&p, &x, &k);
    for (int i = 0; i < 12; i++)
        if (p.button[i]) *b |= 1u << i;
    return 1;
}

static void stop_waiting(const wchar_t *status)
{
    C.wait_row = -1;
    KillTimer(C.wnd, PAD_TIMER);
    show(status);
}

static void start_waiting(int row, int pad)
{
    wchar_t t[160];
    KillTimer(C.wnd, PAD_TIMER);
    if (pad && !pad_buttons(&C.was)) {
        stop_waiting(L"No Xbox-type (XInput) controller found: connect one and try again.");
        return;
    }
    C.wait_row = row;
    C.wait_pad = pad;
    if (pad) SetTimer(C.wnd, PAD_TIMER, 20, NULL);
    _snwprintf(t, 159, L"%ls: press %ls (Esc: leave it as it is).", ROW_OF[row].label,
               pad ? L"a button of the controller" : L"a key");
    t[159] = 0;
    show(t);
}

static void take(uint32_t code)
{
    assign(C.f, C.wait_pad, ROW_OF[C.wait_row].slot, code);
    C.dirty = 1;
    stop_waiting(L"Changed. Save keeps it.");
}

/* a key while a row waits. 1 = the message is ours */
static int waiting_key(const MSG *m)
{
    int down = m->message == WM_KEYDOWN || m->message == WM_SYSKEYDOWN;
    int up = m->message == WM_KEYUP || m->message == WM_SYSKEYUP;
    if (!down && !up) return 0;
    if (C.swallow) {
        if (up) C.swallow = 0;
        return 1;
    }
    if (C.wait_row < 0) return 0;
    if (!down || (m->lParam & (1 << 30))) return 1;   /* the key that pressed the button here, held or let go */
    uint32_t code = (uint32_t)((m->lParam >> 16) & 0x7f) | (uint32_t)((m->lParam >> 17) & 0x80);   /* as view.c */
    C.swallow = 1;
    if (code == 0x01) {
        stop_waiting(L"");
        return 1;
    }
    if (C.wait_pad) return 1;
    const wchar_t *no = controls_refused(code);
    if (no) {
        wchar_t t[160];
        _snwprintf(t, 159, L"Not that one: %ls. Press another key (Esc: leave it).", no);
        t[159] = 0;
        show(t);
    } else
        take(code);
    return 1;
}

static int save(void)
{
    if (gencfg_save(C.dir, C.f)) {
        MessageBoxW(C.wnd, disc_err, L"StrawberryRE", MB_OK | MB_ICONERROR);
        return -1;
    }
    C.dirty = 0;
    return 0;
}

static int S(int v) { return MulDiv(v, (int)C.dpi, 96); }

static void place(int id, int x, int y, int w, int h)
{
    SetWindowPos(item(id), NULL, S(x), S(y), S(w), S(h), SWP_NOZORDER | SWP_NOACTIVATE);
}

#define CLIENT_W 420
#define CLIENT_H (12 + 22 + 30 * NROW + 6 + 38 + 26 + 12)

static void layout(void)
{
    int y = 12;
    place(L_KEY, 142, y, 128, 20);
    place(L_PAD, 280, y, 128, 20);
    y += 22;
    for (int r = 0; r < NROW; r++, y += 30) {
        place(L_ROW + r, 12, y + 4, 126, 20);
        place(ID_KEY + r, 142, y, 128, 26);
        if (r >= 4) place(ID_PAD + r, 280, y, 128, 26);
        else if (!r) place(ID_PAD, 280, y + 4, 128, 40);
    }
    y += 6;
    place(ID_STATUS, 12, y, CLIENT_W - 24, 36);
    y += 38;
    place(ID_DEFAULTS, 12, y, 92, 26);
    place(ID_SAVE, CLIENT_W - 12 - 2 * 92 - 6, y, 92, 26);
    place(IDCANCEL, CLIENT_W - 12 - 92, y, 92, 26);
}

static BOOL CALLBACK set_font(HWND c, LPARAM f)
{
    SendMessageW(c, WM_SETFONT, (WPARAM)f, TRUE);
    return TRUE;
}

static void make_font(void)
{
    NONCLIENTMETRICSW m;
    memset(&m, 0, sizeof m);
    m.cbSize = sizeof m;
    HFONT f = NULL;
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof m, &m, 0, C.dpi))
        f = CreateFontIndirectW(&m.lfMessageFont);
    if (f) {
        EnumChildWindows(C.wnd, set_font, (LPARAM)f);
        if (C.font) DeleteObject(C.font);
        C.font = f;
    }
}

static void ctl(const wchar_t *cls, const wchar_t *text, DWORD style, int id)
{
    CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, C.wnd, (HMENU)(INT_PTR)id,
                    GetModuleHandleW(NULL), NULL);
}

static LRESULT CALLBACK wndproc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        const DWORD btn = WS_TABSTOP | BS_PUSHBUTTON;
        C.wnd = w;
        C.dpi = GetDpiForWindow(w);
        ctl(L"STATIC", L"Keyboard", SS_CENTER, L_KEY);
        ctl(L"STATIC", L"Controller", SS_CENTER, L_PAD);
        for (int r = 0; r < NROW; r++) {
            ctl(L"STATIC", ROW_OF[r].label, SS_LEFT, L_ROW + r);
            ctl(L"BUTTON", L"", btn, ID_KEY + r);
            if (r >= 4) ctl(L"BUTTON", L"", btn, ID_PAD + r);
            else if (!r) ctl(L"STATIC", L"left stick or cross", SS_CENTER, ID_PAD);
        }
        ctl(L"STATIC", L"", SS_LEFT, ID_STATUS);
        ctl(L"BUTTON", L"Defaults", btn, ID_DEFAULTS);
        ctl(L"BUTTON", L"Save", btn, ID_SAVE);
        ctl(L"BUTTON", L"Close", btn, IDCANCEL);
        make_font();
        layout();
        show(L"Click a key or a button to change it.");
        return 0;
    }
    case WM_DPICHANGED: {
        const RECT *r = (const RECT *)lp;
        C.dpi = HIWORD(wp);
        make_font();
        SetWindowPos(w, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        layout();
        return 0;
    }
    case WM_CTLCOLORSTATIC:
        SetBkMode((HDC)wp, TRANSPARENT);
        return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    case WM_TIMER: {
        uint32_t b;
        if (C.wait_row < 0 || !C.wait_pad) return 0;
        if (!pad_buttons(&b)) {
            stop_waiting(L"The controller is gone.");
            return 0;
        }
        uint32_t went = b & ~C.was;
        C.was = b;
        for (int i = 0; i < 12; i++)
            if (went & 1u << i) {
                take(0x200u + (uint32_t)i);
                break;
            }
        return 0;
    }
    case WM_ACTIVATE:
        C.swallow = 0;   /* its release may go to another window */
        if (LOWORD(wp) == WA_INACTIVE && C.wait_row >= 0) stop_waiting(L"");
        break;
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (HIWORD(wp) != BN_CLICKED) break;
        if (id >= ID_KEY && id < ID_KEY + NROW) start_waiting(id - ID_KEY, 0);
        else if (id >= ID_PAD + 4 && id < ID_PAD + NROW) start_waiting(id - ID_PAD, 1);
        else if (id == ID_DEFAULTS) {
            gencfg_default_keys(C.f);
            C.dirty = 1;
            stop_waiting(L"The original's defaults. Save keeps them.");
        } else if (id == ID_SAVE) {
            if (!save()) stop_waiting(L"Saved. The game reads it at its next start.");
        } else if (id == IDCANCEL)
            SendMessageW(w, WM_CLOSE, 0, 0);
        return 0;
    }
    case WM_CLOSE:
        if (C.wait_row >= 0) stop_waiting(L"");
        if (C.dirty) {
            int r = MessageBoxW(w, L"Save the changed controls?", L"StrawberryRE", MB_YESNOCANCEL | MB_ICONQUESTION);
            if (r == IDCANCEL || (r == IDYES && save())) return 0;
        }
        if (C.owner) EnableWindow(C.owner, TRUE);   /* before it goes, so that the owner gets the focus */
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        C.open = 0;
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

int controls_run(HWND owner, const wchar_t *dir)
{
    memset(&C, 0, sizeof C);
    C.owner = owner;
    C.dir = dir;
    C.wait_row = -1;
    int r = gencfg_read(dir, C.f);
    if (r < 0) return -1;
    if (r) gencfg_defaults(C.f);

    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    wc.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    wc.lpszClassName = L"StrawberryREControls";
    RegisterClassExW(&wc);
    UINT dpi = owner ? GetDpiForWindow(owner) : GetDpiForSystem();
    RECT rc = {0, 0, MulDiv(CLIENT_W, (int)dpi, 96), MulDiv(CLIENT_H, (int)dpi, 96)};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRectExForDpi(&rc, style, FALSE, 0, dpi);
    HWND w = CreateWindowExW(0, wc.lpszClassName, L"StrawberryRE: controls", style, CW_USEDEFAULT, CW_USEDEFAULT,
                             rc.right - rc.left, rc.bottom - rc.top, owner, NULL, inst, NULL);
    if (!w) return disc_fail(L"cannot open the controls window (error %lu)", GetLastError());
    C.open = 1;
    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(w, SW_SHOWNORMAL);
    SetFocus(item(ID_KEY));
    MSG m;
    while (C.open) {
        if (GetMessageW(&m, NULL, 0, 0) <= 0) {   /* WM_QUIT is the caller's loop's */
            PostQuitMessage((int)m.wParam);
            break;
        }
        if ((m.hwnd == w || IsChild(w, m.hwnd)) && waiting_key(&m)) continue;
        if (IsDialogMessageW(w, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (C.font) DeleteObject(C.font);
    return 0;
}
