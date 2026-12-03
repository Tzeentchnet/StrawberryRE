/* gencfg.c - write general.cfg for the original Strawberry.exe (docs/SETUP.md). C port of tools/gencfg.py: both write
 * the same bytes for the same options.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The file is the magic 0x20092004 and the 0x150-byte block that Setup.dll's SaveConfig (0x100026a0) writes and
 * Strawberry.exe reads at 0x401880 (into 0x4d53e8). This writes what Detect + SaveConfig produce on a fresh detection:
 * Setup.dll's defaults (0x10002180) and the fields that detection fills in. The game reads only the display mode,
 * graphic quality, vsync flag, sound switches, volumes, speaker setup, key tables and controller mode; the detected
 * hardware fields it ignores (sound device, DSCAPS, joystick GUID) are left 0. Setup.dll's own default mode is
 * meant to be 640x480 but it indexes the mode list before sorting it (0x10001fc4..0x1000205c), so Detect.exe stores
 * whatever mode lands in that slot; here the mode is chosen on purpose. */
#include "gencfg.h"
#include "disc/disc.h"
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CFG_MAGIC 0x20092004u
#define CFG_SIZE 0x150

/* Configuration 1 (keyboard, DIK scan codes) and Configuration 2 (joystick: arrows = the stick, 0x200 + n = button n);
 * 0x400 = no key. Setup.dll 0x1000f040 / 0x1000f088. Slots: Up, Down, Left, Right, Use dream, -, Jump, -, -, Next dream,
 * Previous dream, Pause, Centre camera, -, Pan camera left, right, up, down. */
static const int32_t KEYS1[18] = {0xc8, 0xd0, 0xcb, 0xcd, 0x38, 0x400, 0x39, 0x2c, 0x2d,
                                  0x0f, 0x2a, 0x19, 0x52, 0x400, 0x4b, 0x4d, 0x48, 0x50};
static const int32_t KEYS2[18] = {0xc8,  0xd0,  0xcb,  0xcd,  0x200, 0x400, 0x202, 0x203, 0x208,
                                  0x205, 0x204, 0x209, 0x20b, 0x400, 0x400, 0x400, 0x400, 0x400};

static void put(uint8_t *b, int off, int32_t v)
{
    uint32_t u = (uint32_t)v;
    b[off] = (uint8_t)u;
    b[off + 1] = (uint8_t)(u >> 8);
    b[off + 2] = (uint8_t)(u >> 16);
    b[off + 3] = (uint8_t)(u >> 24);
}

void gencfg_default_mode(int *w, int *h)
{
    DEVMODEW dm;
    memset(&dm, 0, sizeof dm);
    dm.dmSize = sizeof dm;
    for (DWORD i = 0; EnumDisplaySettingsW(NULL, i, &dm); i++)
        if (dm.dmPelsWidth == 1024 && dm.dmPelsHeight == 768 && dm.dmBitsPerPel == 32) {
            *w = 1024;
            *h = 768;
            return;
        }
    *w = 640;
    *h = 480;
}

int gencfg_parse_pad(const wchar_t *s)
{
    if (!_wcsicmp(s, L"keyboard")) return GENCFG_PAD_KEYBOARD;
    if (!_wcsicmp(s, L"analog") || !_wcsicmp(s, L"analogue")) return GENCFG_PAD_ANALOG;
    if (!_wcsicmp(s, L"digital")) return GENCFG_PAD_DIGITAL;
    return -1;
}

int gencfg_write(const wchar_t *dir, const gencfg_opts *o, int overwrite)
{
    wchar_t path[MAX_PATH], partial[MAX_PATH + 8];
    _snwprintf(path, MAX_PATH - 1, L"%ls\\general.cfg", dir);
    path[MAX_PATH - 1] = 0;
    if (!overwrite && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return 1;

    int w = o->width, h = o->height;
    if (w <= 0 || h <= 0) gencfg_default_mode(&w, &h);
    uint8_t f[4 + CFG_SIZE];
    memset(f, 0, sizeof f);
    put(f, 0, (int32_t)CFG_MAGIC);
    uint8_t *b = f + 4;
    put(b, 0x00, 1); /* set at the end of Detect (0x10002532/0x10002538) */
    put(b, 0x04, 1);
    put(b, 0x2c, 1);              /* SaveConfig 0x10002774 */
    put(b, 0x3c, o->quality);     /* "Graphic quality" Low/Medium/High; Setup default 1 */
    put(b, 0x40, w);              /* display mode, read at 0x403a39..0x403a47 */
    put(b, 0x44, h);
    put(b, 0x48, 32);             /* Setup lists X8R8G8B8 modes only */
    put(b, 0x68, 1);              /* sound effects, music, cinematic sound on */
    put(b, 0x6c, 1);
    put(b, 0x70, 1);
    put(b, 0x80, 30);             /* the two volume sliders and the third volume, Setup's defaults */
    put(b, 0x84, 80);
    put(b, 0x88, 100);
    for (int i = 0; i < 18; i++) {
        put(b, 0xac + 4 * i, KEYS1[i]);
        put(b, 0xf4 + 4 * i, KEYS2[i]);
    }
    put(b, 0x140, o->pad == GENCFG_PAD_DIGITAL);  /* 1 digital, 0 analog (0x44fe4a) */
    put(b, 0x144, o->pad == GENCFG_PAD_KEYBOARD); /* 1 = keyboard only (0x44fe2f) */

    _snwprintf(partial, MAX_PATH + 7, L"%ls.partial", path);
    HANDLE fh = CreateFileW(partial, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (fh == INVALID_HANDLE_VALUE) return disc_fail(L"%ls: cannot write (error %lu)", partial, GetLastError());
    DWORD put_n = 0;
    BOOL ok = WriteFile(fh, f, sizeof f, &put_n, NULL) && put_n == sizeof f;
    CloseHandle(fh);
    if (!ok) return disc_fail(L"%ls: write error", partial);
    if (!MoveFileExW(partial, path, MOVEFILE_REPLACE_EXISTING))
        return disc_fail(L"%ls: cannot rename (error %lu)", path, GetLastError());
    return 0;
}
