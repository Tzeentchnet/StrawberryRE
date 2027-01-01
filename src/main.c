/* main.c - StrawberryRE entry point.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Modes:
 *   StrawberryRE.exe                              start the game (Phase 5+); for now: the original, as --play does,
 *                                                 when an install is found, else the install window (--setup)
 *   StrawberryRE.exe --setup                      the install window: disc, folder, language, options, progress, Play
 *   StrawberryRE.exe --play [DIR] [--skip-intro | --intro] [--wait]
 *                                                 start the original Strawberry.exe in DIR (default: this exe's folder
 *                                                 if it holds one, else %LOCALAPPDATA%\StrawberryRE) with DIR as its
 *                                                 working directory
 *   StrawberryRE.exe --install <src> [--dest DIR] [--lang fra|eng|nor|dan] [--all-voices] [--print]
 *                                                 [--fullscreen | --borderless] [--scale 1-4]
 *                                                 install from a disc image, drive or folder (Phase 1)
 *                                                 [--mode WxH] [--quality 0-2] [--pad keyboard|analog|digital]
 *                                                 [--skip-intro]
 *   StrawberryRE.exe --config [DIR] [same cfg options] [--key ACTION=KEY] [--button ACTION=BUTTON] [--defaults]
 *                                                 change general.cfg (made when there is none)
 *   StrawberryRE.exe --controls [DIR]             the controls window: the keys and the controller's buttons
 *   StrawberryRE.exe --verify [DIR]               check an install against its install.json (default: this exe's folder)
 *   StrawberryRE.exe --list <src>                 list the disc and the Setup.exe payload with SHA-1s
 *   StrawberryRE.exe --view LEVEL [--dir GAME] [--size WxH] [--msaa N] [--cam X,Y,Z,YAW,PITCH] [--shot FILE.png]
 *                                                 draw a level's static world through the renderer (Phase 5,
 *                                                 src/view.c); GAME defaults as for --play, then .\game
 *   StrawberryRE.exe --dump-textures [DIR]        every texture of the game as a PNG in DIR\mods\dump, to make a texture pack
 *                                                 from (docs/TEXTURES.md)
 *   StrawberryRE.exe --avi-dump FILE.avi OUT     decode a video (src/avi.c) into OUT.rgb and OUT.pcm, the files
 *                                                 tools/aviref.c writes with the system's codecs (tools/videocmp.py)
 *   StrawberryRE.exe --version
 * Paths are wide everywhere (the install may sit under a user name the ANSI code page cannot spell). The GUI build
 * attaches to the console it was started from, so the command-line modes print there too. */
#include "avi.h"
#include "controls.h"
#include "install.h"
#include "setupui.h"
#include "texpack.h"
#include "disc/disc.h"
#include "gencfg.h"
#include "view.h"
#include "version.h"
#include <windows.h>
#include <shellapi.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

void (*say_hook)(int is_err, const wchar_t *text);

static void put(DWORD which, const wchar_t *fmt, va_list ap)
{
    wchar_t fixed[2048], *big = NULL, *buf = fixed;
    va_list len;
    va_copy(len, ap);
    int n = _vscwprintf(fmt, len);   /* the help is longer than fixed */
    va_end(len);
    if (n < 0) return;
    if (n > 2047) {
        if ((big = malloc(((size_t)n + 1) * sizeof *big))) buf = big;
        else n = 2047;
    }
    _vsnwprintf(buf, (size_t)n, fmt, ap);
    buf[n] = 0;
    HANDLE h = say_hook ? NULL : GetStdHandle(which);
    DWORD mode, done;
    if (say_hook) say_hook(which == STD_ERROR_HANDLE, buf);
    else if (!h || h == INVALID_HANDLE_VALUE) {}
    else if (GetConsoleMode(h, &mode)) WriteConsoleW(h, buf, (DWORD)n, &done, NULL);
    else {
        char *u = malloc(3 * (size_t)n + 1);   /* UTF-8 takes at most 3 bytes for a UTF-16 unit */
        int k = u ? WideCharToMultiByte(CP_UTF8, 0, buf, n, u, 3 * n, NULL, NULL) : 0;
        if (k > 0) WriteFile(h, u, (DWORD)k, &done, NULL);
        free(u);
    }
    free(big);
}

void say(const wchar_t *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    put(STD_OUTPUT_HANDLE, fmt, ap);
    va_end(ap);
}

void say_err(const wchar_t *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    put(STD_ERROR_HANDLE, fmt, ap);
    va_end(ap);
}

/* out: say when it was asked for (--help), say_err after a mistake */
static void usage(void (*out)(const wchar_t *fmt, ...))
{
    out(L"StrawberryRE " STRAWBERRYRE_VERSION_W L"\n"
        L"usage: StrawberryRE.exe --install <image|drive|folder> [--dest DIR] [--lang eng|fra|nor|dan]\n"
        L"                [--all-voices] [--print] [--fullscreen | --borderless] [--scale 1-4]\n"
        L"                [--mode WxH] [--quality 0-2] [--pad keyboard|analog|digital]\n"
        L"                [--skip-intro]\n"
        L"       StrawberryRE.exe --setup\n"
        L"       StrawberryRE.exe --play [DIR] [--skip-intro | --intro] [--wait]\n"
        L"       StrawberryRE.exe --config [DIR] [--mode WxH] [--quality 0-2] [--pad keyboard|analog|digital]\n"
        L"                [--key ACTION=KEY] [--button ACTION=BUTTON] [--defaults]\n"
        L"       StrawberryRE.exe --controls [DIR]\n"
        L"       StrawberryRE.exe --verify [DIR]\n"
        L"       StrawberryRE.exe --view LEVEL [--dir GAME] [--size WxH] [--msaa N] [--fov DEG] [--no-vsync]\n"
        L"                [--cam X,Y,Z,YAW,PITCH] [--shot FILE.png] [--only sky|world|models] [--no-models]\n"
        L"                [--debug] [--renderer d3d11|vulkan|d3d9] [--fullscreen] [--skip-intro | --intro]\n"
        L"                [--smooth | --no-smooth] [--hud-layout wide|4:3|stretch] [--hud-size 75|100|125|150]\n"
        L"                [--no-pad] [--no-mods] [--mute]\n"
        L"       StrawberryRE.exe --dump-textures [DIR]\n"
        L"       StrawberryRE.exe --avi-dump FILE.avi OUT\n"
        L"       StrawberryRE.exe --list <image|drive|folder>\n"
        L"       StrawberryRE.exe --version\n"
        L"--install reads the disc directly (.mds/.mdf, .iso, .cue/.bin, .ccd/.img, .nrg, a drive or a folder copy)\n"
        L"and installs the original game into DIR (default %%LOCALAPPDATA%%\\StrawberryRE), with nothing written\n"
        L"outside DIR. The game always starts in English and has its own language menu, so the text of all four\n"
        L"languages is installed, but only the voices of --lang (about 70 MB each; --all-voices: all four).\n"
        L"--lang also picks the language of Detect.exe and Print.exe.\n"
        L"The original's full screen stays black on Windows 11, so --install also puts our windowed-mode shim\n"
        L"(d3d9.dll + StrawberryRE.ini) next to it; --fullscreen leaves it out (and removes it from an earlier\n"
        L"install), --borderless and --scale N set the window in a new StrawberryRE.ini. Strawberry.exe itself\n"
        L"is never changed.\n"
        L"It also writes general.cfg (the original's settings, so Detect.exe never has to run) unless DIR\n"
        L"already has one; --config changes the settings it is given (--defaults: and resets the others).\n"
        L"--mode is the game's resolution (default 1024x768 if the display lists it), --quality the graphic\n"
        L"quality (default 1), --pad the controller (default keyboard, as the original setup).\n"
        L"--controls opens a window to change the keys and the controller's buttons; --config --key jump=c or\n"
        L"--button jump=B does the same. ACTION: up, down, left, right (keys only), jump, use, next, prev,\n"
        L"back, pause. The action that had the key takes the old one. For the new engine and the original.\n"
        L"--skip-intro writes SkipIntro=1 in a new StrawberryRE.ini: the shim then skips the logo videos.\n"
        L"--play starts the original Strawberry.exe in DIR (default: this exe's folder if it holds one, else\n"
        L"%%LOCALAPPDATA%%\\StrawberryRE) with DIR as its working directory, which it needs: it finds its files\n"
        L"relative to it. --skip-intro / --intro skip or play the logo videos for this run, whatever\n"
        L"StrawberryRE.ini says (needs the windowed-mode shim); --wait waits for the game and returns its exit code.\n"
        L"--view LvlMenu starts as the game does, with the logo videos (StrawData\\Videos\\0.avi to 3.avi) unless\n"
        L"--skip-intro, STRAWBERRYRE_SKIPINTRO=1 or SkipIntro=1 in GAME\\StrawberryRE.ini; a key skips them.\n"
        L"--dump-textures writes every texture of the game once, as a PNG, into DIR\\mods\\dump. A PNG of any size\n"
        L"put into DIR\\mods\\textures under the same number replaces it in --view (--no-mods: not this run).\n"
        L"--avi-dump decodes a video into OUT.rgb (every frame, BGRA) and OUT.pcm (16-bit PCM), for checks.\n"
        L"--setup opens the install window, which does what --install does, with a progress bar.\n"
        L"Started with no arguments, StrawberryRE.exe does the same as --play when it finds an install, and\n"
        L"opens the install window when it does not.\n");
}

static void exe_dir(wchar_t *out, DWORD n)
{
    DWORD k = GetModuleFileNameW(NULL, out, n);
    if (!k || k >= n) {
        wcscpy(out, L".");
        return;
    }
    wchar_t *s = wcsrchr(out, L'\\');
    if (s) *s = 0;
}

static int has_file(const wchar_t *dir, const wchar_t *name)
{
    wchar_t p[MAX_PATH + 64];
    _snwprintf(p, MAX_PATH + 63, L"%ls\\%ls", dir, name);
    p[MAX_PATH + 63] = 0;
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

/* where the original is: this exe's folder if Strawberry.exe is there, else %LOCALAPPDATA%\StrawberryRE (--install's
 * default). 0 = found */
static int find_install(wchar_t *dir, DWORD n)
{
    exe_dir(dir, n);
    if (has_file(dir, L"Strawberry.exe")) return 0;
    DWORD k = GetEnvironmentVariableW(L"LOCALAPPDATA", dir, n - 20);
    if (k && k < n - 20) {
        wcscat(dir, L"\\StrawberryRE");
        if (has_file(dir, L"Strawberry.exe")) return 0;
    }
    return -1;
}

/* the game folder for --view and --controls: where --play looks, else the developer layout's game\ next to this exe, the
 * current folder, and game\ in it. 0 = found, else it says so */
static int find_game(wchar_t dir[MAX_PATH])
{
    if (!find_install(dir, MAX_PATH)) return 0;
    exe_dir(dir, MAX_PATH - 8);
    wcscat(dir, L"\\game");
    if (!has_file(dir, L"Strawberry.exe")) GetFullPathNameW(L".", MAX_PATH, dir, NULL);
    if (!has_file(dir, L"Strawberry.exe")) GetFullPathNameW(L"game", MAX_PATH, dir, NULL);
    if (has_file(dir, L"Strawberry.exe")) return 0;
    say_err(L"No installed game found next to StrawberryRE.exe, in %%LOCALAPPDATA%%\\StrawberryRE or in this "
            L"folder.\nGive its folder with --dir, or install it first with --install or --setup.\n");
    return -1;
}

/* --play: start the original Strawberry.exe in dir with dir as its working directory (started anywhere else it exits
 * at once: it opens general.cfg and StrawData\ relative to the CWD; ROADMAP Q3). skip: -1 = as StrawberryRE.ini
 * says, 0/1 = for this run only, through STRAWBERRYRE_SKIPINTRO, which the shim reads. Errors go to err. Returns 0 when
 * started (or, with wait, the game's exit code), -1 on error. */
static int play_original(const wchar_t *dir_in, int skip, int wait, wchar_t *err, size_t errn)
{
    wchar_t dir[MAX_PATH], exe[MAX_PATH + 32], cmd[MAX_PATH + 40];
    if (!GetFullPathNameW(dir_in, MAX_PATH, dir, NULL)) wcsncpy(dir, dir_in, MAX_PATH - 1), dir[MAX_PATH - 1] = 0;
    size_t dl = wcslen(dir);
    while (dl > 3 && (dir[dl - 1] == L'\\' || dir[dl - 1] == L'/')) dir[--dl] = 0;
    if (!has_file(dir, L"Strawberry.exe")) {
        _snwprintf(err, errn, L"%ls has no Strawberry.exe: install it first with\n"
                              L"StrawberryRE.exe --install <disc image, drive or folder> --dest \"%ls\"", dir, dir);
        return -1;
    }
    if (!has_file(dir, L"general.cfg"))
        say(L"%ls has no general.cfg: the game will start Detect.exe to write one (or run StrawberryRE.exe --config)\n",
            dir);
    if (skip >= 0) {
        if (!has_file(dir, L"d3d9.dll"))
            say(L"--%ls: needs the windowed-mode shim (d3d9.dll), which this folder does not have; ignored\n",
                skip ? L"skip-intro" : L"intro");
        SetEnvironmentVariableW(L"STRAWBERRYRE_SKIPINTRO", skip ? L"1" : L"0");
    }
    _snwprintf(exe, MAX_PATH + 31, L"%ls\\Strawberry.exe", dir);
    exe[MAX_PATH + 31] = 0;
    _snwprintf(cmd, MAX_PATH + 39, L"\"%ls\"", exe);
    cmd[MAX_PATH + 39] = 0;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi)) {
        _snwprintf(err, errn, L"%ls: cannot start it (error %lu)", exe, GetLastError());
        return -1;
    }
    int rc = 0;
    if (wait) {
        DWORD code = 0;
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
        rc = (int)code;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return rc;
}

/* the install window; Play there starts the original from the folder it installed into */
static int run_setup(void)
{
    wchar_t dir[MAX_PATH], err[1024];
    int r = setupui_run(dir, MAX_PATH);
    if (r < 0) {
        say_err(L"cannot open the install window: use --install from a command prompt\n");
        return 1;
    }
    if (r == 1 && play_original(dir, -1, 0, err, sizeof err / sizeof err[0]) == -1) {
        MessageBoxW(NULL, err, L"StrawberryRE", MB_OK | MB_ICONERROR);
        return 1;
    }
    return 0;
}

/* --mode WxH, --quality 0-2, --pad keyboard|analog|digital: 1 = taken (i advanced), 0 = not a cfg option, -1 = bad */
static int cfg_arg(gencfg_opts *c, int argc, wchar_t **argv, int *i)
{
    const wchar_t *a = argv[*i];
    if (wcscmp(a, L"--mode") && wcscmp(a, L"--quality") && wcscmp(a, L"--pad")) return 0;
    if (*i + 1 >= argc) {
        say_err(L"%ls needs a value\n", a);
        return -1;
    }
    const wchar_t *v = argv[++*i];
    if (!wcscmp(a, L"--mode")) {
        wchar_t extra = 0;
        if (swscanf(v, L"%dx%d%lc", &c->width, &c->height, &extra) != 2 || c->width < 640 || c->height < 480) {
            say_err(L"--mode %ls: use WIDTHxHEIGHT, at least 640x480\n", v);
            c->width = c->height = 0;
            return -1;
        }
    } else if (!wcscmp(a, L"--quality")) {
        if (v[0] < L'0' || v[0] > L'2' || v[1]) {
            say_err(L"--quality %ls: use 0 (low), 1 (medium) or 2 (high)\n", v);
            return -1;
        }
        c->quality = v[0] - L'0';
    } else if ((c->pad = gencfg_parse_pad(v)) < 0) {
        say_err(L"--pad %ls: use keyboard, analog or digital\n", v);
        c->pad = GENCFG_PAD_KEYBOARD;
        return -1;
    }
    return 1;
}


/* --avi-dump: every frame (BGRA top-down) and the sound (16-bit PCM) of a video, as tools/aviref.c writes them */
static int avi_dump(const wchar_t *path, const wchar_t *out)
{
    char err[256];
    Avi *a = avi_open(path, NULL, err, sizeof err);
    if (!a) {
        say_err(L"%ls: %hs\n", path, err);
        return 1;
    }
    wchar_t name[MAX_PATH];
    _snwprintf(name, MAX_PATH - 1, L"%ls.rgb", out), name[MAX_PATH - 1] = 0;
    FILE *f = _wfopen(name, L"wb");
    int rc = !f;
    for (int i = 0; f && i < avi_frames(a); i++) {
        const uint32_t *p = avi_frame(a, i);
        if (!p) {
            say_err(L"%ls: frame %d cannot be decoded\n", path, i);
            rc = 1;
            break;
        }
        fwrite(p, 4, (size_t)avi_width(a) * avi_height(a), f);
    }
    if (f) fclose(f);
    uint32_t n;
    int ch, rate;
    const int16_t *pcm = avi_pcm(a, &n, &ch, &rate);
    _snwprintf(name, MAX_PATH - 1, L"%ls.pcm", out), name[MAX_PATH - 1] = 0;
    if (pcm) {
        f = _wfopen(name, L"wb");
        if (!f || fwrite(pcm, 2 * (size_t)ch, n, f) != n) rc = 1;
        if (f && fclose(f) != 0) rc = 1;
        if (rc) say_err(L"%ls: cannot write sound dump\n", name);
    }
    say(L"%ls: %dx%d, %d frames at %g fps; sound %d Hz, %d channels, %u frames; %.2f s\n", path, avi_width(a),
        avi_height(a), avi_frames(a), avi_fps(a), rate, ch, n, avi_duration(a));
    avi_close(a);
    return rc;
}
/* The release exe is a windowed program: it takes the console it was started from. AttachConsole puts that console in
   place of the files and pipes cmd.exe gave it (cmd leaves STARTF_USESTDHANDLES out), so they are put back. */
static void attach_console(void)
{
    static const DWORD which[2] = { STD_OUTPUT_HANDLE, STD_ERROR_HANDLE };
    HANDLE old[2];
    DWORD mode;
    if (GetConsoleWindow()) return;
    for (int i = 0; i < 2; i++) old[i] = GetStdHandle(which[i]);
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) return;
    for (int i = 0; i < 2; i++)
        if (old[i] && old[i] != INVALID_HANDLE_VALUE && !GetConsoleMode(old[i], &mode) &&
            GetFileType(old[i]) != FILE_TYPE_UNKNOWN)
            SetStdHandle(which[i], old[i]);
}

int main(void)
{
    attach_console();
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 1;
    int rc = 0;
    const wchar_t *mode = argc >= 2 ? argv[1] : NULL;
    if (mode && !wcscmp(mode, L"--version")) {
        say(L"StrawberryRE %ls\n", STRAWBERRYRE_VERSION_W);
    } else if (mode && (!wcscmp(mode, L"--help") || !wcscmp(mode, L"-h") || !wcscmp(mode, L"/?"))) {
        usage(say);
    } else if (mode && !wcscmp(mode, L"--install")) {
        install_opts o = {0};
        o.cfg.quality = 1;
        int k;
        wchar_t dest[MAX_PATH] = L"";
        char lang[8] = "";
        rc = -1;
        for (int i = 2; i < argc; i++) {
            if (!wcscmp(argv[i], L"--dest")) {
                if (i + 1 >= argc) { say_err(L"--dest needs a value\n"); rc = 1; continue; }
                o.dest = argv[++i];
            } else if (!wcscmp(argv[i], L"--lang")) {
                if (i + 1 >= argc) { say_err(L"--lang needs a value\n"); rc = 1; continue; }
                WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, lang, sizeof lang, NULL, NULL);
                _strlwr(lang);
            } else if (!wcscmp(argv[i], L"--print")) o.print_exe = 1;
            else if (!wcscmp(argv[i], L"--all-voices")) o.all_voices = 1;
            else if (!wcscmp(argv[i], L"--fullscreen")) o.fullscreen = 1;
            else if (!wcscmp(argv[i], L"--windowed")) o.fullscreen = 0;
            else if (!wcscmp(argv[i], L"--borderless")) o.borderless = 1;
            else if (!wcscmp(argv[i], L"--skip-intro")) o.skip_intro = 1;
            else if (!wcscmp(argv[i], L"--scale")) {
                if (i + 1 >= argc) { say_err(L"--scale needs a value\n"); rc = 1; continue; }
                wchar_t *end = NULL;
                long sc = wcstol(argv[++i], &end, 10);
                if (!end || *end || sc < 1 || sc > 4) {
                    say_err(L"--scale %ls: use 1, 2, 3 or 4\n", argv[i]);
                    rc = 1;
                } else o.scale = (int)sc;
            }
            else if ((k = cfg_arg(&o.cfg, argc, argv, &i)) != 0) {
                if (k < 0) rc = 1;
            }
            else if (argv[i][0] != L'-' && !o.src) o.src = argv[i];
            else {
                say_err(L"--install: unexpected argument %ls\n", argv[i]);
                rc = 1;
            }
        }
        if (!o.src) {
            usage(say_err);
            rc = 1;
        }
        if (rc != 1) {
            if (!o.dest) {
                DWORD k = GetEnvironmentVariableW(L"LOCALAPPDATA", dest, MAX_PATH - 20);
                if (!k || k >= MAX_PATH - 20) {
                    say_err(L"LOCALAPPDATA is not set: give --dest\n");
                    rc = 1;
                } else {
                    wcscat(dest, L"\\StrawberryRE");
                    o.dest = dest;
                }
            }
            o.lang = lang[0] ? lang : install_default_lang();
            if (rc != 1) rc = install_run(&o);
        }
    } else if (mode && !wcscmp(mode, L"--setup")) {
        rc = run_setup();
    } else if (mode && !wcscmp(mode, L"--play")) {
        wchar_t dir[MAX_PATH] = L"", err[1024];
        int skip = -1, wait = 0;
        for (int i = 2; i < argc && rc == 0; i++) {
            if (!wcscmp(argv[i], L"--skip-intro")) skip = 1;
            else if (!wcscmp(argv[i], L"--intro")) skip = 0;
            else if (!wcscmp(argv[i], L"--wait")) wait = 1;
            else if (argv[i][0] != L'-' && !dir[0]) wcsncpy(dir, argv[i], MAX_PATH - 1), dir[MAX_PATH - 1] = 0;
            else {
                say_err(L"--play: unexpected argument %ls\n", argv[i]);
                rc = 1;
            }
        }
        if (!rc && !dir[0] && find_install(dir, MAX_PATH)) {
            say_err(L"No install found next to this exe or in %%LOCALAPPDATA%%\\StrawberryRE: give the folder, or\n"
                    L"install first with StrawberryRE.exe --install <disc image, drive or folder>\n");
            rc = 1;
        }
        if (!rc) {
            rc = play_original(dir, skip, wait, err, sizeof err / sizeof err[0]);
            if (rc == -1) {
                say_err(L"%ls\n", err);
                rc = 1;
            }
        }
    } else if (mode && !wcscmp(mode, L"--verify")) {
        wchar_t dir[MAX_PATH];
        if (argc >= 3) wcsncpy(dir, argv[2], MAX_PATH - 1), dir[MAX_PATH - 1] = 0;
        else exe_dir(dir, MAX_PATH);
        rc = install_verify(dir);
    } else if (mode && !wcscmp(mode, L"--config")) {
        /* over the file that is there, so that the volumes and the keys stay; --defaults starts from Setup's */
        gencfg_opts c = {0, 0, -1, -1};
        wchar_t dir[MAX_PATH] = L"", err[512];
        int fresh = 0;
        uint8_t f[GENCFG_FILE_SIZE];
        for (int i = 2; i < argc && rc == 0; i++) {
            int k = cfg_arg(&c, argc, argv, &i);
            if (k < 0) rc = 1;
            else if (k) continue;
            else if (!wcscmp(argv[i], L"--defaults")) fresh = 1;
            else if (!wcscmp(argv[i], L"--key") || !wcscmp(argv[i], L"--button")) {
                if (i + 1 >= argc) { say_err(L"%ls needs a value\n", argv[i]); rc = 1; }
                else i++; /* below */
            }
            else if (argv[i][0] != L'-' && !dir[0]) wcsncpy(dir, argv[i], MAX_PATH - 1), dir[MAX_PATH - 1] = 0;
            else {
                say_err(L"--config: unexpected argument %ls\n", argv[i]);
                rc = 1;
            }
        }
        if (!rc) {
            if (!dir[0]) exe_dir(dir, MAX_PATH);
            int had = fresh ? 1 : gencfg_read(dir, f);
            if (had < 0) {
                say_err(L"%ls\n", disc_err);
                rc = 1;
            } else if (had) gencfg_defaults(f);
            if (!rc) gencfg_apply(f, &c);
            for (int i = 2; i + 1 < argc && !rc; i++) {
                int pad = !wcscmp(argv[i], L"--button");
                if (!pad && wcscmp(argv[i], L"--key")) continue;
                if (controls_parse(f, pad, argv[++i], err, sizeof err / sizeof err[0])) {
                    say_err(L"%ls\n", err);
                    rc = 1;
                }
            }
            if (!rc && gencfg_save(dir, f)) {
                say_err(L"%ls\n", disc_err);
                rc = 1;
            } else if (!rc)
                say(L"%ls\\general.cfg written\n", dir);
        }
    } else if (mode && !wcscmp(mode, L"--controls")) {
        wchar_t dir[MAX_PATH] = L"";
        if (argc >= 3) wcsncpy(dir, argv[2], MAX_PATH - 1), dir[MAX_PATH - 1] = 0;
        if (argc > 3) usage(say_err), rc = 1;
        else if (!dir[0] ? find_game(dir) != 0 : !has_file(dir, L"Strawberry.exe")) {
            if (argc >= 3) say_err(L"%ls has no Strawberry.exe\n", dir);
            rc = 1;
        } else if (controls_run(NULL, dir)) {
            say_err(L"%ls\n", disc_err);
            rc = 1;
        }
    } else if (mode && !wcscmp(mode, L"--dump-textures")) {
        wchar_t dir[MAX_PATH] = L"";
        if (argc >= 3) wcsncpy(dir, argv[2], MAX_PATH - 1), dir[MAX_PATH - 1] = 0;
        if (argc > 3) usage(say_err), rc = 1;
        else if ((!dir[0] && find_game(dir)) || texpack_dump(dir)) rc = 1;
    } else if (mode && !wcscmp(mode, L"--view")) {
        wchar_t dir[MAX_PATH] = L"";
        wchar_t **rest = malloc(sizeof *rest * (size_t)argc);
        int n = 0;
        for (int i = 2; rest && i < argc; i++) {
            if (!wcscmp(argv[i], L"--dir")) {
                if (i + 1 >= argc) {
                    say_err(L"--dir needs a value\n");
                    free(rest);
                    LocalFree(argv);
                    return 1;
                }
                wcsncpy(dir, argv[++i], MAX_PATH - 1);
            } else rest[n++] = argv[i];
        }
        dir[MAX_PATH - 1] = 0;
        if (!dir[0] && find_game(dir)) dir[0] = 0;
        rc = rest && dir[0] ? view_run(dir, n, rest) : 1;
        free(rest);
    } else if (mode && !wcscmp(mode, L"--avi-dump") && argc >= 4) {
        rc = avi_dump(argv[2], argv[3]);
    } else if (mode && !wcscmp(mode, L"--list") && argc >= 3) {
        rc = install_list(argv[2]);
    } else if (mode) {
        usage(say_err);
        rc = 1;
    } else {
        /* no engine yet (ROADMAP Phase 5+): start the original when there is one, else the install window */
        wchar_t dir[MAX_PATH], err[1024];
        if (find_install(dir, MAX_PATH)) rc = run_setup();
        else if (play_original(dir, -1, 0, err, sizeof err / sizeof err[0]) == -1) {
            MessageBoxW(NULL, err, L"StrawberryRE", MB_OK | MB_ICONERROR);
            rc = 1;
        }
    }
    LocalFree(argv);
    return rc;
}
