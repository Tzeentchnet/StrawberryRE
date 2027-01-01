/* d3d9_shim.c - an optional d3d9.dll for the ORIGINAL Strawberry.exe: windowed mode, nothing else changed.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Why: on Windows 11 the original's exclusive full screen stays black after the logo videos (the game itself runs: it
 * shows when alt-tabbing), and the engine has no switch for windowed mode. Its renderer does have a complete windowed
 * path (Strawberry.exe 0x41a366: Windowed = TRUE, SwapEffect = DISCARD, desktop format, picked when the device object's
 * field +0 is set), but the only thing that sets that field passes a member that a constructor sets to 0 and nothing else
 * writes (0x403a33 -> [[this+0xbc]+0x3e0], 0x44fd2b). So instead of patching the exe, this DLL sits next to it, loads the
 * real d3d9.dll from the system folder and changes the device parameters the game asks for:
 *   IDirect3D9::CreateDevice and IDirect3DDevice9::Reset: Windowed = TRUE, FullScreen_RefreshRateInHz = 0 (as the
 *   game's own windowed path), and the game's window (WS_POPUP + WS_EX_TOPMOST, centred, the size from general.cfg,
 *   0x4098b8) gets a title bar and loses "always on top"; its client area keeps the configured size, times Scale.
 * The hooks patch the two slots of the real vtables (shared by every object of the class), which is enough here: the
 * game creates one IDirect3D9 and one device.
 *
 * The mouse, in windowed mode: the game takes its DirectInput mouse with DISCL_EXCLUSIVE | DISCL_FOREGROUND
 * (0x485085), which captures and hides the Windows cursor while the window has focus, so the title bar, the close
 * button and other windows cannot be clicked. It also calls ShowCursor(FALSE) at startup (0x40994b) and SetCursor(NULL)
 * on every WM_SETCURSOR (0x409e82; its window class has no cursor). The shim patches Strawberry.exe's import table (in
 * memory, the file is untouched) for DirectInput8Create, ShowCursor and SetCursor:
 *   the mouse device gets DISCL_NONEXCLUSIVE instead (the game still reads it, the cursor stays free), ShowCursor(FALSE)
 *   is ignored, and SetCursor(NULL) shows the arrow, or with Cursor=0 hides it over the game picture only.
 *
 * Settings: StrawberryRE.ini next to this DLL, section [Original]:
 *   Windowed=1     (default 1: the DLL being there is the opt-in)    0 = pass everything through unchanged
 *   Borderless=0   1 = no title bar (a borderless window of the configured size, not exclusive full screen)
 *   Scale=1        window size = configured resolution x Scale (1-4); D3D9 stretches the picture when presenting
 *   FreeMouse=1    1 = the mouse is not captured (the fix above); 0 = the game's exclusive mouse, as the original
 *   Cursor=1       with FreeMouse: 1 = Windows cursor visible over the game picture, 0 = hidden there (title bar and
 *                  the rest of the desktop still show it)
 *   SkipIntro=0    1 = skip the logo videos at start (see below); the environment variable STRAWBERRYRE_SKIPINTRO=0/1
 *                  overrides it (StrawberryRE.exe --play --skip-intro / --intro sets it for one run)
 *   Log=0          1 = write d3d9_shim.log next to the DLL
 *   RenderLog=0    1 = write d3d9_render.log next to the DLL: every distinct render-state combination the game draws
 *                  with (renderlog.c); the environment variable STRAWBERRYRE_RENDERLOG=<file> turns it on too
 *   Shot=0         1 = F12 saves the picture and its camera to shots\orig_NNNN.png (+ .txt) next to the DLL
 *                  (shot.c); the environment variable STRAWBERRYRE_SHOT=<file.png> turns it on too, for tools/shotcmp.py
 *
 * SkipIntro: the boot state machine (0x401f20) plays StrawData\Videos\<n>.avi for n = 0, 1, 2, 3, ... through DirectShow
 * (CoCreateInstance(CLSID_FilterGraph) + IGraphBuilder::RenderFile, 0x432fb0) and goes on to the language screen when
 * the next one fails to open: RenderFile's VFW_E_NOT_FOUND gives -2 (0x432ea7), and the state machine then leaves the
 * intro (0x40210a), as it does after 3.avi because there is no 4.avi. So the shim hooks Strawberry.exe's import of
 * CoCreateInstance and answers VFW_E_NOT_FOUND for Videos\0.avi to 3.avi. Videos 10 and 20 (story videos started
 * later in the game) still play. The game's own skip key on a logo also skips all of them (it sets n = -10).
 * Built 32-bit (Strawberry.exe is x86): build.bat shim. */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <wchar.h>
#include "renderlog.h"
#include "shot.h"

typedef IDirect3D9 *(WINAPI *PFN_Create9)(UINT);
typedef HRESULT (WINAPI *PFN_Create9Ex)(UINT, IDirect3D9Ex **);
typedef HRESULT (STDMETHODCALLTYPE *PFN_CreateDevice)(IDirect3D9 *, UINT, D3DDEVTYPE, HWND, DWORD,
                                                      D3DPRESENT_PARAMETERS *, IDirect3DDevice9 **);
typedef HRESULT (STDMETHODCALLTYPE *PFN_Reset)(IDirect3DDevice9 *, D3DPRESENT_PARAMETERS *);

static HMODULE g_real, g_self;
static PFN_CreateDevice g_CreateDevice;
static PFN_Reset g_Reset;
static int g_rlog, g_shot;
static int g_windowed = 1, g_borderless = 0, g_scale = 1, g_log = 0, g_freemouse = 1, g_cursor = 1, g_skipintro = 0;
static char g_dir[MAX_PATH];
static HWND g_hwnd;

static void logf(const char *fmt, ...)
{
    if (!g_log) return;
    char path[MAX_PATH + 32];
    snprintf(path, sizeof path, "%sd3d9_shim.log", g_dir);
    FILE *f = fopen(path, "a");
    if (!f) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static void load_settings(void)
{
    DWORD mlen = GetModuleFileNameA(g_self, g_dir, MAX_PATH);
    if (!mlen || mlen >= MAX_PATH) g_dir[0] = 0;
    char *slash = strrchr(g_dir, '\\');
    if (slash) slash[1] = 0;
    char ini[MAX_PATH + 32];
    snprintf(ini, sizeof ini, "%sStrawberryRE.ini", g_dir);
    g_windowed = GetPrivateProfileIntA("Original", "Windowed", 1, ini);
    g_borderless = GetPrivateProfileIntA("Original", "Borderless", 0, ini);
    g_scale = GetPrivateProfileIntA("Original", "Scale", 1, ini);
    if (g_scale < 1) g_scale = 1;
    if (g_scale > 4) g_scale = 4;
    g_freemouse = GetPrivateProfileIntA("Original", "FreeMouse", 1, ini);
    g_cursor = GetPrivateProfileIntA("Original", "Cursor", 1, ini);
    g_skipintro = GetPrivateProfileIntA("Original", "SkipIntro", 0, ini);
    char env[8];
    DWORD n = GetEnvironmentVariableA("STRAWBERRYRE_SKIPINTRO", env, sizeof env);
    if (n && n < sizeof env) g_skipintro = atoi(env) != 0;
    g_log = GetPrivateProfileIntA("Original", "Log", 0, ini);
}

static int load_real(void)
{
    if (g_real) return 1;
    char path[MAX_PATH + 16];
    UINT n = GetSystemDirectoryA(path, MAX_PATH);   /* "system32": WOW64 sends a 32-bit process to SysWOW64 */
    if (!n || n >= MAX_PATH) return 0;
    strcat(path, "\\d3d9.dll");
    g_real = LoadLibraryA(path);
    logf("real d3d9: %s -> %p", path, (void *)g_real);
    return g_real != NULL;
}

/* the game's window: a title bar (unless Borderless), not topmost, client area = backbuffer x Scale, centred on its monitor */
static void fix_window(HWND w, UINT bw, UINT bh)
{
    if (!w || !bw || !bh) return;
    g_hwnd = w;
    LONG style = GetWindowLongA(w, GWL_STYLE), ex = GetWindowLongA(w, GWL_EXSTYLE);
    LONG nstyle = g_borderless ? (WS_POPUP | WS_VISIBLE)
                               : (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE);
    nstyle |= style & (WS_CLIPCHILDREN | WS_CLIPSIBLINGS);
    LONG nex = ex & ~WS_EX_TOPMOST;
    SetWindowLongA(w, GWL_STYLE, nstyle);
    SetWindowLongA(w, GWL_EXSTYLE, nex);
    RECT r = { 0, 0, (LONG)(bw * g_scale), (LONG)(bh * g_scale) };
    AdjustWindowRectEx(&r, (DWORD)nstyle, FALSE, (DWORD)nex);
    int ww = r.right - r.left, wh = r.bottom - r.top;
    MONITORINFO mi;
    ZeroMemory(&mi, sizeof mi);
    mi.cbSize = sizeof mi;
    GetMonitorInfoA(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi);
    int x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - ww) / 2;
    int y = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - wh) / 2;
    if (x < mi.rcWork.left) x = mi.rcWork.left;
    if (y < mi.rcWork.top) y = mi.rcWork.top;
    SetWindowPos(w, HWND_NOTOPMOST, x, y, ww, wh, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    logf("window %p: style %08lx -> %08lx, ex %08lx -> %08lx, %dx%d at %d,%d", (void *)w, style, nstyle, ex, nex,
         ww, wh, x, y);
}

static void make_windowed(D3DPRESENT_PARAMETERS *pp)
{
    logf("asked: %ux%u fmt %d count %u swap %d windowed %d refresh %u interval %08x", pp->BackBufferWidth,
         pp->BackBufferHeight, pp->BackBufferFormat, pp->BackBufferCount, pp->SwapEffect, pp->Windowed,
         pp->FullScreen_RefreshRateInHz, pp->PresentationInterval);
    pp->Windowed = TRUE;
    pp->FullScreen_RefreshRateInHz = 0;
    /* a 16-bit backbuffer cannot be windowed on a 32-bit desktop: let D3D use the desktop format (as the game's own
     * windowed path does) */
    if (pp->BackBufferFormat == D3DFMT_R5G6B5 || pp->BackBufferFormat == D3DFMT_X1R5G5B5 ||
        pp->BackBufferFormat == D3DFMT_A1R5G5B5)
        pp->BackBufferFormat = D3DFMT_UNKNOWN;
}

static HRESULT STDMETHODCALLTYPE hk_Reset(IDirect3DDevice9 *dev, D3DPRESENT_PARAMETERS *pp)
{
    if (g_windowed && pp) {
        make_windowed(pp);
        D3DDEVICE_CREATION_PARAMETERS cp;
        if (SUCCEEDED(IDirect3DDevice9_GetCreationParameters(dev, &cp)))
            fix_window(pp->hDeviceWindow ? pp->hDeviceWindow : cp.hFocusWindow, pp->BackBufferWidth, pp->BackBufferHeight);
    }
    HRESULT hr = g_Reset(dev, pp);
    logf("Reset -> %08lx", hr);
    return hr;
}

static void patch_slot(void **vtbl, int slot, void *fn, void **orig)
{
    DWORD old;
    if (vtbl[slot] == fn) return;
    if (!VirtualProtect(&vtbl[slot], sizeof(void *), PAGE_EXECUTE_READWRITE, &old)) return;
    *orig = vtbl[slot];
    vtbl[slot] = fn;
    VirtualProtect(&vtbl[slot], sizeof(void *), old, &old);
}

static HRESULT STDMETHODCALLTYPE hk_CreateDevice(IDirect3D9 *d3d, UINT adapter, D3DDEVTYPE type, HWND focus, DWORD flags,
                                                 D3DPRESENT_PARAMETERS *pp, IDirect3DDevice9 **out)
{
    if (g_windowed && pp) {
        make_windowed(pp);
        fix_window(pp->hDeviceWindow ? pp->hDeviceWindow : focus, pp->BackBufferWidth, pp->BackBufferHeight);
    }
    HRESULT hr = g_CreateDevice(d3d, adapter, type, focus, flags, pp, out);
    logf("CreateDevice(adapter %u, type %d, flags %08lx) -> %08lx", adapter, type, flags, hr);
    if (SUCCEEDED(hr) && out && *out) {
        if (g_windowed)
            patch_slot(*(void ***)*out, 16, (void *)hk_Reset, (void **)&g_Reset);   /* IDirect3DDevice9::Reset */
        /* the screenshot hooks first: the render log's hooks then sit outside them and still see the game's own
         * return addresses as call sites */
        if (g_shot) shot_device(*out, patch_slot);
        if (g_rlog) rlog_device(*out, patch_slot);
    }
    return hr;
}

/* ---- the mouse (see the top comment) ---- */

/* DirectInput, by vtable slot, so no dinput.h/dxguid are needed: IDirectInput8::CreateDevice is slot 3 (the game's
 * call [ecx+0xc]), IDirectInputDevice8::SetCooperativeLevel slot 13 ([ecx+0x34]) */
#define DISCL_EXCLUSIVE_ 0x1
#define DISCL_NONEXCLUSIVE_ 0x2
typedef HRESULT (WINAPI *PFN_DI8Create)(HINSTANCE, DWORD, REFIID, void **, IUnknown *);
typedef HRESULT (STDMETHODCALLTYPE *PFN_DICreateDevice)(void *, const GUID *, void **, IUnknown *);
typedef HRESULT (STDMETHODCALLTYPE *PFN_DISetCoop)(void *, HWND, DWORD);
typedef int (WINAPI *PFN_ShowCursor)(BOOL);
typedef HCURSOR (WINAPI *PFN_SetCursor)(HCURSOR);
static const GUID k_SysMouse = { 0x6F1D2B60, 0xD5A0, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
static PFN_DI8Create g_DI8Create;
static PFN_DICreateDevice g_DICreateDevice;
static PFN_DISetCoop g_DISetCoop;
static PFN_ShowCursor g_ShowCursor;
static PFN_SetCursor g_SetCursor;
static void *g_mouse_dev;

static HRESULT STDMETHODCALLTYPE hk_DISetCoop(void *dev, HWND w, DWORD flags)
{
    DWORD asked = flags;
    if (dev == g_mouse_dev && (flags & DISCL_EXCLUSIVE_))
        flags = (flags & ~(DWORD)DISCL_EXCLUSIVE_) | DISCL_NONEXCLUSIVE_;
    HRESULT hr = g_DISetCoop(dev, w, flags);
    logf("DInput SetCooperativeLevel(%s, %08lx -> %08lx) -> %08lx", dev == g_mouse_dev ? "mouse" : "device", asked,
         flags, hr);
    return hr;
}

static HRESULT STDMETHODCALLTYPE hk_DICreateDevice(void *di, const GUID *g, void **out, IUnknown *outer)
{
    HRESULT hr = g_DICreateDevice(di, g, out, outer);
    if (SUCCEEDED(hr) && g && out && *out && !memcmp(g, &k_SysMouse, sizeof k_SysMouse)) {
        g_mouse_dev = *out;
        patch_slot(*(void ***)*out, 13, (void *)hk_DISetCoop, (void **)&g_DISetCoop);
        logf("DInput mouse device %p", *out);
    }
    return hr;
}

static HRESULT WINAPI hk_DirectInput8Create(HINSTANCE inst, DWORD ver, REFIID riid, void **out, IUnknown *outer)
{
    HRESULT hr = g_DI8Create(inst, ver, riid, out, outer);
    logf("DirectInput8Create(%08lx) -> %08lx", ver, hr);
    if (SUCCEEDED(hr) && out && *out)
        patch_slot(*(void ***)*out, 3, (void *)hk_DICreateDevice, (void **)&g_DICreateDevice);
    return hr;
}

static int WINAPI hk_ShowCursor(BOOL show)
{
    (void)show;   /* the game only ever hides it, once; in a window that would hide it over the title bar too */
    return 0;
}

/* the cursor is over the game picture (the client area of its window) */
static int cursor_in_picture(void)
{
    POINT p;
    RECT r;
    if (!g_hwnd || !GetCursorPos(&p) || WindowFromPoint(p) != g_hwnd) return 0;
    ScreenToClient(g_hwnd, &p);
    GetClientRect(g_hwnd, &r);
    return PtInRect(&r, p);
}

static HCURSOR WINAPI hk_SetCursor(HCURSOR c)
{
    if (!c && (g_cursor || !cursor_in_picture()))
        c = LoadCursorA(NULL, IDC_ARROW);
    return g_SetCursor(c);
}

/* point one import of Strawberry.exe (in memory) at fn; *orig gets the real function the first time */
static void hook_import(const char *dll, const char *name, void *fn, void **orig)
{
    BYTE *b = (BYTE *)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dd->VirtualAddress) return;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(b + dd->VirtualAddress); d->Name; d++) {
        if (lstrcmpiA((const char *)(b + d->Name), dll) || !d->OriginalFirstThunk) continue;
        IMAGE_THUNK_DATA *nm = (IMAGE_THUNK_DATA *)(b + d->OriginalFirstThunk);
        IMAGE_THUNK_DATA *at = (IMAGE_THUNK_DATA *)(b + d->FirstThunk);
        for (; nm->u1.AddressOfData; nm++, at++) {
            if (IMAGE_SNAP_BY_ORDINAL(nm->u1.Ordinal)) continue;
            if (strcmp((const char *)((IMAGE_IMPORT_BY_NAME *)(b + nm->u1.AddressOfData))->Name, name)) continue;
            if ((void *)at->u1.Function == fn) return;
            DWORD old;
            if (!VirtualProtect(&at->u1.Function, sizeof at->u1.Function, PAGE_READWRITE, &old)) return;
            *orig = (void *)at->u1.Function;
            at->u1.Function = (ULONG_PTR)fn;
            VirtualProtect(&at->u1.Function, sizeof at->u1.Function, old, &old);
            logf("import %s!%s hooked", dll, name);
            return;
        }
    }
    logf("import %s!%s not found", dll, name);
}

static void hook_mouse(void)
{
    if (!g_windowed || !g_freemouse) return;
    hook_import("DINPUT8.dll", "DirectInput8Create", (void *)hk_DirectInput8Create, (void **)&g_DI8Create);
    hook_import("USER32.dll", "ShowCursor", (void *)hk_ShowCursor, (void **)&g_ShowCursor);
    hook_import("USER32.dll", "SetCursor", (void *)hk_SetCursor, (void **)&g_SetCursor);
}

/* ---- SkipIntro (see the top comment) ---- */

/* IGraphBuilder::RenderFile is vtable slot 13 (IUnknown 3 + IFilterGraph 8 + Connect, Render; the game's call
 * [ecx+0x34]) */
#define VFW_E_NOT_FOUND_ ((HRESULT)0x80040216L)
typedef HRESULT (WINAPI *PFN_CoCreateInstance)(REFCLSID, IUnknown *, DWORD, REFIID, void **);
typedef HRESULT (STDMETHODCALLTYPE *PFN_RenderFile)(void *, LPCWSTR, LPCWSTR);
static const GUID k_IID_IGraphBuilder = { 0x56A868A9, 0x0AD4, 0x11CE, { 0xB0, 0x3A, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70 } };
static PFN_CoCreateInstance g_CoCreateInstance;
static PFN_RenderFile g_RenderFile;

/* "...\Videos\<0-3>.avi", any case */
static int is_intro_video(LPCWSTR path)
{
    static const WCHAR tail[] = L"\\videos\\";
    size_t n = path ? wcslen(path) : 0, t = (sizeof tail / sizeof tail[0]) - 1;
    if (n < t + 5) return 0;
    LPCWSTR f = path + n - 5;   /* "<d>.avi" */
    if (f[0] < L'0' || f[0] > L'3' || _wcsicmp(f + 1, L".avi")) return 0;
    return !_wcsnicmp(f - t, tail, t);
}

static HRESULT STDMETHODCALLTYPE hk_RenderFile(void *graph, LPCWSTR file, LPCWSTR playlist)
{
    if (g_skipintro && is_intro_video(file)) {
        logf("RenderFile(%ls): skipped (SkipIntro)", file);
        return VFW_E_NOT_FOUND_;
    }
    return g_RenderFile(graph, file, playlist);
}

static HRESULT WINAPI hk_CoCreateInstance(REFCLSID clsid, IUnknown *outer, DWORD ctx, REFIID riid, void **out)
{
    HRESULT hr = g_CoCreateInstance(clsid, outer, ctx, riid, out);
    if (SUCCEEDED(hr) && out && *out && riid && !memcmp(riid, &k_IID_IGraphBuilder, sizeof(GUID)))
        patch_slot(*(void ***)*out, 13, (void *)hk_RenderFile, (void **)&g_RenderFile);
    return hr;
}

static void hook_intro(void)
{
    if (g_skipintro)
        hook_import("ole32.dll", "CoCreateInstance", (void *)hk_CoCreateInstance, (void **)&g_CoCreateInstance);
}

IDirect3D9 *WINAPI Direct3DCreate9(UINT sdk)
{
    if (!load_real()) return NULL;
    hook_mouse();   /* normally already done in DllMain; a no-op then */
    PFN_Create9 create = (PFN_Create9)(void *)GetProcAddress(g_real, "Direct3DCreate9");
    IDirect3D9 *d3d = create ? create(sdk) : NULL;
    logf("Direct3DCreate9(%u) -> %p, windowed %d borderless %d scale %d", sdk, (void *)d3d, g_windowed, g_borderless,
         g_scale);
    if (d3d && (g_windowed || g_rlog || g_shot))
        patch_slot(*(void ***)d3d, 16, (void *)hk_CreateDevice, (void **)&g_CreateDevice);   /* IDirect3D9::CreateDevice */
    return d3d;
}

HRESULT WINAPI Direct3DCreate9Ex(UINT sdk, IDirect3D9Ex **out)
{
    if (!load_real()) return E_FAIL;
    PFN_Create9Ex create = (PFN_Create9Ex)(void *)GetProcAddress(g_real, "Direct3DCreate9Ex");
    return create ? create(sdk, out) : E_NOTIMPL;   /* the game never calls it; passed through unchanged */
}

/* D3DPERF_*: passed through for tools (PIX, RenderDoc) that look for them */
typedef int (WINAPI *PFN_PerfEvent)(D3DCOLOR, LPCWSTR);
typedef int (WINAPI *PFN_PerfEnd)(void);
typedef void (WINAPI *PFN_PerfMark)(D3DCOLOR, LPCWSTR);
typedef BOOL (WINAPI *PFN_PerfRepeat)(void);
typedef void (WINAPI *PFN_PerfOptions)(DWORD);
typedef DWORD (WINAPI *PFN_PerfStatus)(void);
static FARPROC real_fn(const char *name) { return load_real() ? GetProcAddress(g_real, name) : NULL; }
#define REAL(type, name) type p = (type)(void *)real_fn(name)
int WINAPI D3DPERF_BeginEvent(D3DCOLOR c, LPCWSTR n) { REAL(PFN_PerfEvent, "D3DPERF_BeginEvent"); return p ? p(c, n) : -1; }
int WINAPI D3DPERF_EndEvent(void) { REAL(PFN_PerfEnd, "D3DPERF_EndEvent"); return p ? p() : -1; }
void WINAPI D3DPERF_SetMarker(D3DCOLOR c, LPCWSTR n) { REAL(PFN_PerfMark, "D3DPERF_SetMarker"); if (p) p(c, n); }
void WINAPI D3DPERF_SetRegion(D3DCOLOR c, LPCWSTR n) { REAL(PFN_PerfMark, "D3DPERF_SetRegion"); if (p) p(c, n); }
BOOL WINAPI D3DPERF_QueryRepeatFrame(void) { REAL(PFN_PerfRepeat, "D3DPERF_QueryRepeatFrame"); return p ? p() : FALSE; }
void WINAPI D3DPERF_SetOptions(DWORD o) { REAL(PFN_PerfOptions, "D3DPERF_SetOptions"); if (p) p(o); }
DWORD WINAPI D3DPERF_GetStatus(void) { REAL(PFN_PerfStatus, "D3DPERF_GetStatus"); return p ? p() : 0; }

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = inst;
        DisableThreadLibraryCalls(inst);
        load_settings();
        logf("--- d3d9 shim loaded (StrawberryRE)");
        /* the loader has bound Strawberry.exe's imports before it runs any DLL's DllMain, and the game creates its
         * DirectInput mouse later, from WinMain */
        hook_mouse();
        hook_intro();
        g_rlog = rlog_init(g_dir);
        logf("render log %s", g_rlog ? "on" : "off");
        g_shot = shot_init(g_dir);
        logf("screenshots %s", g_shot ? "on" : "off");
    } else if (reason == DLL_PROCESS_DETACH) {
        rlog_shutdown();
    }
    return TRUE;
}
