/* install.c - install the original game from the user's disc into one folder, nothing system-wide (ROADMAP §3,
 * Phase 1). C port of tools/devinstall.py + the extraction part of tools/discscan.py, reading the disc directly.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * What goes where (docs/INSTALL.md has what the original Setup.exe does instead):
 *   Strawberry.exe, Setup.dll, dsetup.dll     from Setup.exe (NSIS), byte-identical
 *   Detect.exe                                Detect_<LANG>.exe, renamed as the original setup does
 *   Print.exe                                 Print_<LANG>.exe, only when asked
 *   Shaders\*.vsh                             the PC shaders; the XBOX ones are left out
 *   d3dx9_29.dll                              from DirectX\Feb2006_d3dx9_29_x86.cab, app-local (DXSETUP never runs)
 *   StrawData\...                             DATA1.CAB: everything but the other languages' Voices\<Lang>\
 *                                             (ROADMAP Q7 (b)): all four common.<lang> and Music\Title<Lang>.wav,
 *                                             because the game boots in English and changes language in its own
 *                                             menu; a missing voice WAV just plays as silence (CStream::Play)
 *   general.cfg                               the settings Detect.exe would write (src/gencfg.c), only when the
 *                                             folder has none: the game rewrites it with the player's settings
 *   d3d9.dll                                  ours, unless --fullscreen: the windowed-mode shim (src/shim/), embedded
 *                                             in this exe; on Win11 the original's full screen stays black
 *   StrawberryRE.ini                          the shim's [Original] settings, only when the folder has none
 *   install.json                              written last: source, language, size + SHA-1 of every file
 * Every file is written as <name>.partial and renamed when complete; install.json is removed first and written only
 * when everything succeeded, so its presence means "complete install". Each file is checked against src/datafiles.h.
 * On the known disc (told by the sizes of its Setup.exe and DATA1.CAB, known_disc()) a known file with another hash
 * stops the install as a damaged disc or a bad read. Any other disc is another edition: its files are installed, those
 * equal to the known disc's counted "verified", the rest "unverified", and a missing Detect_<LANG>.exe or d3dx9_29.dll
 * is only a warning (the original may then not start; the recomp reads only the data).
 * general.cfg is not listed in install.json (it is not a disc file and the game changes it). */
#include "install.h"
#include "datafiles.h"
#include "disc/disc.h"
#include "resource.h"
#include "version.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const LANGS[4] = {"eng", "fra", "nor", "dan"};

const char *install_default_lang(void)
{
    switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
    case LANG_FRENCH: return "fra";
    case LANG_NORWEGIAN: return "nor";
    case LANG_DANISH: return "dan";
    default: return "eng";
    }
}

/* --- known hashes ------------------------------------------------------------------------------------------------- */
static const datafile *known(const wchar_t *key)
{
    char k[600];
    if (!WideCharToMultiByte(CP_UTF8, 0, key, -1, k, sizeof k, NULL, NULL)) return NULL;
    for (int i = 0; i < DATAFILES_COUNT; i++)
        if (!_stricmp(DATAFILES[i].key, k)) return &DATAFILES[i];
    return NULL;
}

/* Is the source the known disc? Told by the sizes of Setup.exe and DATA1.CAB in its directory, which a bad read cannot
 * change (it changes only the bytes, which the SHA-1s then catch). Another edition differs in both, or at least in the
 * 559 MB DATA1.CAB. */
static int known_disc(const disc_fs *fs)
{
    static const wchar_t *const files[] = {L"Setup.exe", L"DATA1.CAB"};
    for (int i = 0; i < 2; i++) {
        wchar_t key[64];
        _snwprintf(key, 64, L"disc/%ls", files[i]);
        const disc_entry *e = fs_find(fs, files[i]);
        const datafile *k = known(key);
        if (!e || !k || e->size != k->size) return 0;
    }
    return 1;
}

static void say_other_edition(void)
{
    say(L"This is not the known disc (%hs): another edition or revision.\n"
        L"Its files are installed as \"unverified\". Please report it: an issue with the output of\n"
        L"StrawberryRE.exe --list <this disc> (names, sizes and SHA-1s only) helps add it.\n", DATAFILES_DISC);
}

/* DirectX\Feb2006_d3dx9_29_x86.cab (FEB20064.CAB in ISO names), else any DirectX\*d3dx9_29_x86*.cab: a later
 * DirectX redistributable on another edition still carries it */
static const disc_entry *find_d3dx_cab(const disc_fs *fs)
{
    const disc_entry *e = fs_find(fs, L"DirectX/Feb2006_d3dx9_29_x86.cab");
    if (!e) e = fs_find(fs, L"DirectX/FEB20064.CAB");
    for (int i = 0; i < fs->n && !e; i++) {
        const wchar_t *p = fs->e[i].path;
        size_t l = wcslen(p);
        if (!_wcsnicmp(p, L"DirectX/", 8) && l > 4 && !_wcsicmp(p + l - 4, L".cab")) {
            wchar_t low[300];
            wcsncpy(low, p, 299);
            low[299] = 0;
            _wcslwr(low);
            if (wcsstr(low, L"d3dx9_29_x86")) e = &fs->e[i];
        }
    }
    return e;
}

/* --- install state ------------------------------------------------------------------------------------------------ */
typedef struct rec { wchar_t *path; uint64_t size; char sha1[41]; int verified; } rec;

typedef struct inst {
    const install_opts *o;
    wchar_t dest[MAX_PATH];
    rec *r;
    int n, cap;
    int known_disc;            /* known_disc(): strict hashes; else another edition, installed unverified */
    int verified, unverified;
    uint64_t total, next_report, expected;
    wchar_t outpath[MAX_PATH]; /* scratch for cab_sink.want */
} inst;

static int mkdirs(const wchar_t *dir)
{
    wchar_t p[MAX_PATH];
    wcsncpy(p, dir, MAX_PATH - 1);
    p[MAX_PATH - 1] = 0;
    size_t len = wcslen(p);
    for (size_t i = 3; i <= len; i++) {
        if (p[i] != L'\\' && p[i] != L'/' && p[i]) continue;
        wchar_t c = p[i];
        p[i] = 0;
        if (!CreateDirectoryW(p, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
            return disc_fail(L"%ls: cannot create the folder (error %lu)", p, GetLastError());
        p[i] = c;
    }
    return 0;
}

static void join(wchar_t *out, const wchar_t *dir, const wchar_t *rel)
{
    _snwprintf(out, MAX_PATH - 1, L"%ls\\%ls", dir, rel);
    out[MAX_PATH - 1] = 0;
    for (wchar_t *q = out; *q; q++)
        if (*q == L'/') *q = L'\\';
}

/* note a finished file: check it against the known hashes (key = its name in datafiles.h; NULL = one of our own files,
 * listed in install.json but neither verified nor unverified) */
static int record(inst *s, const wchar_t *rel, const wchar_t *key, uint64_t size, const char *sha1)
{
    if (s->o->cancel && *s->o->cancel) return disc_fail(L"cancelled");
    const datafile *k = key ? known(key) : NULL;
    int match = k && k->size == size && !strcmp(k->sha1, sha1);
    if (k && !match && s->known_disc)
        return disc_fail(L"%ls: SHA-1 %hs, expected %hs: damaged disc or bad read", rel, sha1, k->sha1);
    if (s->n == s->cap) {
        int cap = s->cap ? s->cap * 2 : 512;
        rec *r = realloc(s->r, sizeof *r * (size_t)cap);
        if (!r) return disc_fail(L"out of memory");
        s->r = r;
        s->cap = cap;
    }
    rec *r = &s->r[s->n];
    r->path = _wcsdup(rel);
    if (!r->path) return disc_fail(L"out of memory");
    s->n++;
    r->size = size;
    memcpy(r->sha1, sha1, 41);
    r->verified = match;
    if (match) s->verified++;
    else if (key) {
        s->unverified++;
        if (s->known_disc) say(L"  unverified (not on the known disc): %ls\n", rel); /* another edition: summed */
    }
    s->total += size;
    if (s->o->progress) s->o->progress(s->o->progress_ctx, s->total, s->expected > s->total ? s->expected : s->total);
    if (s->total >= s->next_report) {
        say(L"  %llu MB\n", (unsigned long long)(s->total >> 20));
        s->next_report = s->total + (64u << 20);
    }
    return 0;
}

static int write_file(inst *s, const wchar_t *rel, const wchar_t *key, const uint8_t *data, size_t size)
{
    if (!disc_safe_relpath(rel)) return disc_fail(L"%ls: unsafe destination path", rel);
    if (size > 0xFFFFFFFFu) return disc_fail(L"%ls: file too large to write", rel);
    wchar_t path[MAX_PATH], partial[MAX_PATH + 8];
    join(path, s->dest, rel);
    wchar_t dir[MAX_PATH];
    wcscpy(dir, path);
    wchar_t *slash = wcsrchr(dir, L'\\');
    if (!slash) return disc_fail(L"%ls: invalid destination path", path);
    *slash = 0;
    if (mkdirs(dir)) return -1;
    _snwprintf(partial, MAX_PATH + 7, L"%ls.partial", path);
    partial[MAX_PATH + 7] = 0;
    HANDLE h = CreateFileW(partial, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return disc_fail(L"%ls: cannot write (error %lu)", partial, GetLastError());
    DWORD put = 0;
    BOOL ok = WriteFile(h, data, (DWORD)size, &put, NULL) && put == size;
    CloseHandle(h);
    if (!ok) {
        DeleteFileW(partial);
        return disc_fail(L"%ls: write error (disk full?)", partial);
    }
    if (!MoveFileExW(partial, path, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(partial);
        return disc_fail(L"%ls: cannot rename the finished file (error %lu)", path, GetLastError());
    }
    sha1_ctx c;
    char hex[41];
    sha1_init(&c);
    sha1_update(&c, data, size);
    sha1_hex(&c, hex);
    return record(s, rel, key, size, hex);
}

/* --- Setup.exe ---------------------------------------------------------------------------------------------------- */
static int contains_ci(const wchar_t *s, const wchar_t *sub)
{
    size_t n = wcslen(sub);
    for (; *s; s++)
        if (!_wcsnicmp(s, sub, n)) return 1;
    return 0;
}

/* the folder of a File instruction relative to $INSTDIR, as tools/discscan.py names it ("" or "Shaders") */
static void nsis_rel(const nsis_file *f, wchar_t *rel, size_t n)
{
    wchar_t sub[260];
    const wchar_t *d = f->outdir;
    if (!_wcsnicmp(d, L"$_OUTDIR", 8)) d += 8;
    else if (!_wcsnicmp(d, L"$INSTDIR", 8)) d += 8;
    while (*d == L'\\') d++;
    wcsncpy(sub, d, 259);
    sub[259] = 0;
    size_t l = wcslen(sub);
    while (l && sub[l - 1] == L'\\') sub[--l] = 0;
    _snwprintf(rel, n - 1, L"%ls%ls%ls", sub, l ? L"/" : L"", f->name);
    rel[n - 1] = 0;
    for (wchar_t *q = rel; *q; q++)
        if (*q == L'\\') *q = L'/';
}

static int install_setup(inst *s, disc_fs *fs)
{
    const disc_entry *e = fs_find(fs, L"Setup.exe");
    if (!e) return disc_fail(L"Setup.exe is not on this disc: is it Strawberry Shortcake: The Sweet Dreams Game?");
    uint8_t *exe;
    size_t size;
    if (df_slurp(fs, e, &exe, &size)) return -1;
    say(L"Setup.exe: unpacking the installer payload...\n");
    nsis n;
    int rc = nsis_open(&n, exe, size);
    free(exe);
    if (rc) return -1;
    wchar_t detect[32], print[32];
    char L[4];
    for (int i = 0; i < 3; i++) L[i] = (char)(s->o->lang[i] & ~0x20);
    L[3] = 0;
    _snwprintf(detect, 32, L"Detect_%hs.exe", L);
    _snwprintf(print, 32, L"Print_%hs.exe", L);
    wchar_t **seen = calloc((size_t)n.nfiles + 1, sizeof *seen);
    int nseen = 0, have_exe = 0, have_detect = 0;
    for (int i = 0; i < n.nfiles && !rc; i++) {
        const nsis_file *f = &n.files[i];
        if (!_wcsnicmp(f->name, L"$PLUGINSDIR", 11)) continue; /* the installer's own plugins */
        wchar_t rel[300], key[320];
        nsis_rel(f, rel, 300);
        if (!disc_safe_relpath(rel)) {
            rc = disc_fail(L"Setup.exe: unsafe path %ls", rel);
            break;
        }
        int dup = 0;
        for (int j = 0; j < nseen; j++)
            if (!_wcsicmp(seen[j], rel)) dup = 1;
        if (dup) continue;
        seen[nseen] = _wcsdup(rel);
        if (!seen[nseen]) {
            rc = disc_fail(L"out of memory");
            break;
        }
        nseen++;
        const wchar_t *to = NULL;
        if (!_wcsicmp(rel, L"Strawberry.exe") || !_wcsicmp(rel, L"Setup.dll") || !_wcsicmp(rel, L"dsetup.dll"))
            to = rel;
        else if (!_wcsicmp(rel, detect)) to = L"Detect.exe";
        else if (!_wcsicmp(rel, print)) to = s->o->print_exe ? L"Print.exe" : NULL;
        else if (!_wcsnicmp(rel, L"Shaders/", 8) && !contains_ci(rel, L"xbox")) to = rel;
        if (!to) continue;
        const uint8_t *data;
        uint32_t len;
        _snwprintf(key, 320, L"setup/%ls", rel);
        rc = nsis_file_data(&n, f->data_off, &data, &len);
        if (!rc) rc = write_file(s, to, key, data, len);
        if (!_wcsicmp(to, L"Strawberry.exe")) have_exe = 1;
        if (!_wcsicmp(to, L"Detect.exe")) have_detect = 1;
    }
    for (int j = 0; j < nseen; j++) free(seen[j]);
    free(seen);
    nsis_close(&n);
    if (!rc && !have_exe) rc = disc_fail(L"Setup.exe holds no Strawberry.exe");
    if (!rc && !have_detect) {
        if (s->known_disc) rc = disc_fail(L"Setup.exe holds no %ls: language not on this disc", detect);
        else say(L"Setup.exe holds no %ls: Detect.exe not installed (general.cfg is written instead)\n", detect);
    }
    return rc;
}

/* --- cabinets ----------------------------------------------------------------------------------------------------- */
/* Index in LANGS of a Voices\<Lang>\ file, or -1 for a file every install gets. common.<lang> and Title<Lang>.wav are
 * not filtered (Q7 (b)): the game boots with common.eng and the English title music, and its language menu loads the
 * other common.<lang>, which must exist. Voices are the bulk (~70 MB a language) and a missing one is silent: the
 * music/voice player CStream::Play (0x431010) returns 0 on "Wave file OPEN Not OK" and its caller (0x42f450) gives
 * back a NULL handle. */
static int voice_lang_of(const wchar_t *name)
{
    wchar_t low[300];
    wcsncpy(low, name, 299);
    low[299] = 0;
    _wcslwr(low);
    for (int i = 0; i < 4; i++) {
        wchar_t t[64];
        _snwprintf(t, 64, L"voices/%hs/", LANGS[i]);
        if (!wcsncmp(low, t, wcslen(t))) return i;
    }
    return -1;
}

unsigned long long install_expected_bytes(const install_opts *o)
{
    char detect[40], print[40];
    snprintf(detect, sizeof detect, "setup/Detect_%s.exe", o->lang);
    snprintf(print, sizeof print, "setup/Print_%s.exe", o->lang);
    unsigned long long n = 0;
    for (int i = 0; i < DATAFILES_COUNT; i++) {
        const char *k = DATAFILES[i].key;
        int take = 0;
        if (!strcmp(k, "d3dx9_29.dll") || !_stricmp(k, "setup/Strawberry.exe") || !_stricmp(k, "setup/Setup.dll") ||
            !_stricmp(k, "setup/dsetup.dll") || !_stricmp(k, detect))
            take = 1;
        else if (!_stricmp(k, print)) take = o->print_exe;
        else if (!_strnicmp(k, "setup/Shaders/", 14)) take = !strstr(k, "XBOX");
        else if (!_strnicmp(k, "StrawData/", 10)) {
            wchar_t w[600];
            MultiByteToWideChar(CP_UTF8, 0, k + 10, -1, w, 600);
            int l = voice_lang_of(w);
            take = l < 0 || o->all_voices || !strcmp(LANGS[l], o->lang);
        }
        if (take) n += DATAFILES[i].size;
    }
    return n;
}

static const wchar_t *want_d3dx(void *ctx, const wchar_t *name, uint32_t size)
{
    inst *s = ctx;
    (void)size;
    if (_wcsicmp(name, L"d3dx9_29.dll")) return NULL;
    join(s->outpath, s->dest, L"d3dx9_29.dll");
    return s->outpath;
}

static int done_d3dx(void *ctx, const wchar_t *name, const wchar_t *dest, uint64_t size, const char *sha1)
{
    (void)name;
    (void)dest;
    return record(ctx, L"d3dx9_29.dll", L"d3dx9_29.dll", size, sha1);
}

static const wchar_t *want_data(void *ctx, const wchar_t *name, uint32_t size)
{
    inst *s = ctx;
    (void)size;
    int l = voice_lang_of(name);
    if (l >= 0 && !s->o->all_voices && strcmp(LANGS[l], s->o->lang)) return NULL;
    wchar_t rel[MAX_PATH];
    _snwprintf(rel, MAX_PATH - 1, L"StrawData/%ls", name);
    rel[MAX_PATH - 1] = 0;
    join(s->outpath, s->dest, rel);
    return s->outpath;
}

static int done_data(void *ctx, const wchar_t *name, const wchar_t *dest, uint64_t size, const char *sha1)
{
    (void)dest;
    wchar_t rel[MAX_PATH];
    _snwprintf(rel, MAX_PATH - 1, L"StrawData/%ls", name);
    rel[MAX_PATH - 1] = 0;
    return record(ctx, rel, rel, size, sha1);
}

/* --- windowed-mode shim ------------------------------------------------------------------------------------------- */
/* d3d9.dll from this exe's resources; StrawberryRE.ini only when the folder has none, so the player's edits stay.
 * Returns 1 when the ini was already there. */
static int install_shim(inst *s)
{
    HRSRC r = FindResourceW(NULL, MAKEINTRESOURCEW(IDR_D3D9_SHIM), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    HGLOBAL g = r ? LoadResource(NULL, r) : NULL;
    const uint8_t *dll = g ? LockResource(g) : NULL;
    DWORD len = r ? SizeofResource(NULL, r) : 0;
    if (!dll || len < 2 || dll[0] != 'M' || dll[1] != 'Z')
        return disc_fail(L"this StrawberryRE.exe has no windowed-mode shim inside (build it with build.bat)");
    say(L"d3d9.dll: windowed-mode shim for Strawberry.exe (--fullscreen to leave it out)\n");
    if (write_file(s, L"d3d9.dll", NULL, dll, len)) return -1;

    wchar_t ini[MAX_PATH];
    join(ini, s->dest, L"StrawberryRE.ini");
    if (GetFileAttributesW(ini) != INVALID_FILE_ATTRIBUTES) {
        if (s->o->borderless || s->o->scale || s->o->skip_intro)
            say(L"StrawberryRE.ini is already there and is kept: --borderless/--scale/--skip-intro not applied (edit it\n"
                L"or delete it; StrawberryRE.exe --play --skip-intro skips the logo videos for one run)\n");
        return 1;
    }
    int scale = s->o->scale < 1 ? 1 : s->o->scale > 4 ? 4 : s->o->scale;
    char text[512];
    int n = snprintf(text, sizeof text,
                     "; settings of the d3d9.dll shim for the original Strawberry.exe (src/shim/d3d9_shim.c)\r\n"
                     "; delete d3d9.dll to play the original in full screen again\r\n"
                     "[Original]\r\nWindowed=1\r\nBorderless=%d\r\nScale=%d\r\nFreeMouse=1\r\nCursor=1\r\n"
                     "; 1 = skip the logo videos at start (StrawData\\Videos\\0.avi to 3.avi)\r\nSkipIntro=%d\r\nLog=0\r\n",
                     s->o->borderless ? 1 : 0, scale, s->o->skip_intro ? 1 : 0);
    wchar_t partial[MAX_PATH + 8];
    _snwprintf(partial, MAX_PATH + 7, L"%ls.partial", ini);
    HANDLE h = CreateFileW(partial, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return disc_fail(L"%ls: cannot write (error %lu)", partial, GetLastError());
    DWORD put = 0;
    BOOL ok = WriteFile(h, text, (DWORD)n, &put, NULL) && put == (DWORD)n;
    CloseHandle(h);
    if (!ok || !MoveFileExW(partial, ini, MOVEFILE_REPLACE_EXISTING))
        return disc_fail(L"%ls: cannot write (error %lu)", ini, GetLastError());
    return 0;
}

/* --fullscreen over an earlier windowed install: remove d3d9.dll if it is our shim (it names "StrawberryRE.ini"; the
 * system's d3d9.dll does not), so the original really starts in full screen. Any other d3d9.dll is left alone. */
static void remove_shim(inst *s)
{
    wchar_t path[MAX_PATH];
    join(path, s->dest, L"d3d9.dll");
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD size = GetFileSize(h, NULL), got = 0;
    char *buf = size && size < (16u << 20) ? malloc(size) : NULL;
    int ours = 0;
    if (buf && ReadFile(h, buf, size, &got, NULL) && got == size)
        for (DWORD i = 0; i + 16 <= size && !ours; i++) ours = !memcmp(buf + i, "StrawberryRE.ini", 16);
    free(buf);
    CloseHandle(h);
    if (!ours) say(L"d3d9.dll is there but is not StrawberryRE's shim: left as it is\n");
    else if (DeleteFileW(path)) say(L"d3d9.dll (windowed-mode shim) removed: the original starts in full screen\n");
    else say_err(L"%ls: cannot remove (error %lu)\n", path, GetLastError());
}

/* --- install.json ------------------------------------------------------------------------------------------------- */
static void json_str(FILE *f, const wchar_t *w)
{
    int need = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char fixed[2048], *u = fixed;
    if (need <= 0) {
        fputs("\"\"", f);
        return;
    }
    if ((size_t)need > sizeof fixed) {
        u = malloc((size_t)need);
        if (!u) {
            fputs("\"\"", f);
            return;
        }
    }
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, u, need, NULL, NULL)) u[0] = 0;
    fputc('"', f);
    for (const unsigned char *p = (const unsigned char *)u; *p; p++) {
        if (*p == '"' || *p == '\\') fprintf(f, "\\%c", *p);
        else if (*p < 0x20) fprintf(f, "\\u%04x", *p);
        else fputc(*p, f);
    }
    fputc('"', f);
    if (u != fixed) free(u);
}

static int write_json(inst *s, const wchar_t *label)
{
    wchar_t path[MAX_PATH], partial[MAX_PATH + 8];
    join(path, s->dest, L"install.json");
    _snwprintf(partial, MAX_PATH + 7, L"%ls.partial", path);
    FILE *f = _wfopen(partial, L"wb");
    if (!f) return disc_fail(L"%ls: cannot write", partial);
    wchar_t lang[8];
    _snwprintf(lang, 8, L"%hs", s->o->lang);
    fprintf(f, "{\n \"installer\": \"StrawberryRE %s\",\n \"source\": ", STRAWBERRYRE_VERSION);
    json_str(f, s->o->src);
    fprintf(f, ",\n \"volume\": ");
    json_str(f, label);
    fprintf(f, ",\n \"known_disc\": %s,\n \"language\": ", s->known_disc && !s->unverified ? "true" : "false");
    json_str(f, lang);
    fprintf(f, ",\n \"voices\": ");
    json_str(f, s->o->all_voices ? L"all" : lang);
    fprintf(f, ",\n \"files\": [\n");
    for (int i = 0; i < s->n; i++) {
        fprintf(f, "  {\"path\": ");
        json_str(f, s->r[i].path);
        fprintf(f, ", \"size\": %llu, \"sha1\": \"%s\", \"verified\": %s}%s\n", (unsigned long long)s->r[i].size,
                s->r[i].sha1, s->r[i].verified ? "true" : "false", i + 1 < s->n ? "," : "");
    }
    fprintf(f, " ]\n}\n");
    int bad = ferror(f);
    if (fclose(f) || bad) return disc_fail(L"%ls: write error", partial);
    if (!MoveFileExW(partial, path, MOVEFILE_REPLACE_EXISTING))
        return disc_fail(L"%ls: cannot rename (error %lu)", path, GetLastError());
    return 0;
}

/* --- entry points ------------------------------------------------------------------------------------------------- */
int install_run(const install_opts *o)
{
    int li = -1;
    for (int i = 0; i < 4; i++)
        if (!strcmp(o->lang, LANGS[i])) li = i;
    if (li < 0) {
        say_err(L"unknown language \"%hs\": use eng, fra, nor or dan\n", o->lang);
        return 1;
    }
    inst s;
    memset(&s, 0, sizeof s);
    s.o = o;
    s.next_report = 64u << 20;
    s.expected = install_expected_bytes(o);
    if (!GetFullPathNameW(o->dest, MAX_PATH, s.dest, NULL)) wcsncpy(s.dest, o->dest, MAX_PATH - 1);
    size_t dl = wcslen(s.dest);
    while (dl > 3 && (s.dest[dl - 1] == L'\\' || s.dest[dl - 1] == L'/')) s.dest[--dl] = 0;

    disc_fs fs;
    if (fs_open(&fs, o->src)) {
        say_err(L"%ls\n", disc_err);
        return 1;
    }
    say(L"Source: %ls\n", fs.is_image ? fs.img.desc : o->src);
    say(L"Volume: %ls, %d files\n", fs.label, fs.n);
    if (!fs_find(&fs, L"Setup.exe") || !fs_find(&fs, L"DATA1.CAB")) {
        say_err(L"No Setup.exe and DATA1.CAB there: is it the Strawberry Shortcake: The Sweet Dreams Game disc?\n");
        fs_close(&fs);
        return 1;
    }
    say(L"Installing into %ls (language %hs, voices %hs)\n", s.dest, o->lang, o->all_voices ? "all" : o->lang);
    int rc = mkdirs(s.dest);
    wchar_t json[MAX_PATH];
    join(json, s.dest, L"install.json");
    if (!rc && !DeleteFileW(json) && GetLastError() != ERROR_FILE_NOT_FOUND)
        rc = disc_fail(L"%ls: cannot remove the old one (error %lu)", json, GetLastError());

    s.known_disc = known_disc(&fs);
    if (!s.known_disc) say_other_edition();
    if (!rc) rc = install_setup(&s, &fs);
    if (!rc) {
        const disc_entry *e = find_d3dx_cab(&fs);
        if (!e && s.known_disc)
            rc = disc_fail(L"DirectX\\Feb2006_d3dx9_29_x86.cab is not on this disc: no d3dx9_29.dll to install");
        else if (!e)
            say(L"No DirectX\\*d3dx9_29_x86*.cab on this disc: d3dx9_29.dll not installed, so the original\n"
                L"Strawberry.exe may not start (put the x86 d3dx9_29.dll next to it)\n");
        else {
            say(L"%ls: d3dx9_29.dll\n", e->path);
            cab_sink k = {want_d3dx, done_d3dx, &s};
            int before = s.n;
            rc = cab_extract(&fs, e, &k);
            if (!rc && s.n == before) rc = disc_fail(L"%ls holds no d3dx9_29.dll", e->path);
        }
    }
    if (!rc) {
        const disc_entry *e = fs_find(&fs, L"DATA1.CAB");
        if (!e) rc = disc_fail(L"DATA1.CAB is not on this disc");
        else {
            say(L"DATA1.CAB: game data (%llu MB compressed)...\n", (unsigned long long)(e->size >> 20));
            cab_sink k = {want_data, done_data, &s};
            rc = cab_extract(&fs, e, &k);
        }
    }
    int shim = 0;
    if (!rc && !o->fullscreen) {
        shim = install_shim(&s);
        if (shim < 0) rc = -1;
    } else if (!rc) remove_shim(&s);
    int cfg = 0;
    if (!rc) {
        cfg = gencfg_write(s.dest, &o->cfg, 0);
        if (cfg < 0) rc = -1;
    }
    if (!rc) rc = write_json(&s, fs.label);
    fs_close(&fs);
    if (rc && o->cancel && *o->cancel)
        say_err(L"Install cancelled: the folder holds an incomplete install (no install.json).\n");
    else if (rc) say_err(L"Install FAILED: %ls\n", disc_err);
    else {
        if (!s.known_disc) say_other_edition();
        say(L"Done: %d files, %llu MB; %d equal to the known disc's, %d unverified.\n"
            L"general.cfg: %ls. %ls\n"
            L"Play: StrawberryRE.exe --play \"%ls\"\n"
            L"(or start Strawberry.exe there, with that folder as the working directory).\n",
            s.n, (unsigned long long)(s.total >> 20), s.verified, s.unverified,
            cfg ? L"kept the one already there" : L"written",
            o->fullscreen ? L"No windowed-mode shim (--fullscreen)."
            : shim ? L"Windowed mode: d3d9.dll installed, StrawberryRE.ini kept."
                   : L"Windowed mode: d3d9.dll + StrawberryRE.ini installed.",
            s.dest);
    }
    for (int i = 0; i < s.n; i++) free(s.r[i].path);
    free(s.r);
    return rc ? 1 : 0;
}

/* --verify: re-hash every file install.json lists (also reads tools/devinstall.py's install.json) */
static int hash_file(const wchar_t *path, uint64_t *size, char hex[41])
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;
    static uint8_t buf[1 << 20];
    sha1_ctx c;
    sha1_init(&c);
    *size = 0;
    DWORD got;
    while (ReadFile(h, buf, sizeof buf, &got, NULL) && got) {
        sha1_update(&c, buf, got);
        *size += got;
    }
    CloseHandle(h);
    sha1_hex(&c, hex);
    return 0;
}

static const char *json_after(const char *p, const char *key) /* the text after "key": */
{
    p = strstr(p, key);
    if (!p) return NULL;
    p += strlen(key);
    while (*p == ' ' || *p == ':' || *p == '\t') p++;
    return p;
}

int install_verify(const wchar_t *dir)
{
    wchar_t json[MAX_PATH];
    join(json, dir, L"install.json");
    FILE *f = _wfopen(json, L"rb");
    if (!f) {
        say_err(L"%ls: not found (no complete install in that folder)\n", json);
        return 1;
    }
    if (fseek(f, 0, SEEK_END)) {
        fclose(f);
        say_err(L"%ls: read error\n", json);
        return 1;
    }
    long len = ftell(f);
    if (len <= 0 || len > (16L << 20) || fseek(f, 0, SEEK_SET)) {
        fclose(f);
        say_err(L"%ls: invalid or unreadable file size\n", json);
        return 1;
    }
    char *t = malloc((size_t)len + 1);
    if (!t || fread(t, 1, (size_t)len, f) != (size_t)len) {
        fclose(f);
        free(t);
        say_err(L"%ls: read error\n", json);
        return 1;
    }
    fclose(f);
    t[len] = 0;
    int n = 0, bad = 0;
    for (const char *p = t; (p = json_after(p, "\"path\"")) && *p == '"';) {
        char path[1024];
        size_t k = 0;
        for (p++; *p && *p != '"' && k < sizeof path - 1; p++) {
            if (*p == '\\' && p[1]) p++;
            path[k++] = *p;
        }
        path[k] = 0;
        /* this entry's own size and hash, not the next one's. An entry without them is a problem, and the files after
         * it are checked all the same */
        const char *next = strstr(p, "\"path\"");
        const char *ps = json_after(p, "\"size\""), *ph = json_after(p, "\"sha1\"");
        int ok = ps && ph && (!next || (ps < next && ph < next)) && *ph == '"' &&
                 strspn(ph + 1, "0123456789abcdefABCDEF") == 40 && ph[41] == '"';
        unsigned long long want_size = ok ? strtoull(ps, NULL, 10) : 0;
        char want[41] = "";
        if (ok) memcpy(want, ph + 1, 40), want[40] = 0;
        wchar_t wrel[1024], full[MAX_PATH];
        if (!ok || !MultiByteToWideChar(CP_UTF8, 0, path, -1, wrel, 1024) || !disc_safe_relpath(wrel)) {
            say(L"INVALID  %hs\n", path);
            bad++;
            n++;
            continue;
        }
        join(full, dir, wrel);
        uint64_t size;
        char got[41];
        n++;
        if (hash_file(full, &size, got)) {
            say(L"MISSING  %ls\n", wrel);
            bad++;
        } else if (size != want_size || strcmp(got, want)) {
            say(L"CHANGED  %ls (SHA-1 %hs, expected %hs)\n", wrel, got, want);
            bad++;
        }
    }
    free(t);
    if (!n) {
        say_err(L"%ls lists no files\n", json);
        return 1;
    }
    say(L"%ls: %d files, %d %ls\n", dir, n, bad, bad == 1 ? L"problem" : L"problems");
    return bad ? 1 : 0;
}

/* --list: the disc's files and the Setup.exe payload, with SHA-1s (compare with tools/discscan.py) */
int install_list(const wchar_t *src)
{
    disc_fs fs;
    if (fs_open(&fs, src)) {
        say_err(L"%ls\n", disc_err);
        return 1;
    }
    say(L"%ls\nvolume %ls%ls, %d files\n", fs.is_image ? fs.img.desc : src, fs.label, fs.joliet ? L" (Joliet)" : L"",
        fs.n);
    int kd = known_disc(&fs);
    if (!kd) say_other_edition(); /* its differences are no problem: "differs", not "MISMATCH" */
    int bad = 0;
    static uint8_t buf[1 << 20];
    for (int i = 0; i < fs.n; i++) {
        disc_file f;
        if (df_open(&f, &fs, &fs.e[i])) {
            say_err(L"%ls\n", disc_err);
            bad++;
            continue;
        }
        sha1_ctx c;
        sha1_init(&c);
        size_t got;
        uint64_t total = 0;
        while ((got = df_read(&f, buf, sizeof buf)) > 0) {
            sha1_update(&c, buf, got);
            total += got;
        }
        df_close(&f);
        char hex[41];
        sha1_hex(&c, hex);
        wchar_t key[1100];
        _snwprintf(key, 1100, L"disc/%ls", fs.e[i].path);
        const datafile *k = known(key);
        const wchar_t *mark = !k ? L""
                             : (k->size == total && !strcmp(k->sha1, hex)) ? L"  ok"
                             : kd ? L"  MISMATCH" : L"  differs";
        if (k && *mark == L' ' && mark[2] == L'M') bad++;
        if (total != fs.e[i].size) {
            mark = L"  SHORT READ";
            bad++;
        }
        say(L"%11llu  %hs  %ls%ls\n", (unsigned long long)total, hex, fs.e[i].path, mark);
    }
    const disc_entry *e = fs_find(&fs, L"Setup.exe");
    uint8_t *exe;
    size_t size;
    if (e && !df_slurp(&fs, e, &exe, &size)) {
        nsis n;
        if (nsis_open(&n, exe, size)) {
            say_err(L"Setup.exe: %ls\n", disc_err);
            bad++;
        } else {
            say(L"\nSetup.exe: NSIS solid LZMA, %u-byte header, %d File instructions, %llu bytes unpacked\n",
                n.hdr_len, n.nfiles, (unsigned long long)n.stream_size);
            for (int i = 0; i < n.nfiles; i++) {
                const uint8_t *d;
                uint32_t len;
                if (nsis_file_data(&n, n.files[i].data_off, &d, &len)) {
                    say_err(L"%ls\n", disc_err);
                    bad++;
                    continue;
                }
                sha1_ctx c;
                char hex[41];
                sha1_init(&c);
                sha1_update(&c, d, len);
                sha1_hex(&c, hex);
                wchar_t rel[300], key[320];
                nsis_rel(&n.files[i], rel, 300);
                _snwprintf(key, 320, L"setup/%ls", rel);
                const datafile *k = known(key);
                const wchar_t *mark = !k ? L""
                                     : (k->size == len && !strcmp(k->sha1, hex)) ? L"  ok"
                                     : kd ? L"  MISMATCH" : L"  differs";
                if (k && mark[2] == L'M') bad++;
                say(L"%11u  %hs  %ls\\%ls%ls\n", len, hex, n.files[i].outdir, n.files[i].name, mark);
            }
            nsis_close(&n);
        }
        free(exe);
    }
    fs_close(&fs);
    if (bad) say_err(L"%d problems\n", bad);
    return bad ? 1 : 0;
}
