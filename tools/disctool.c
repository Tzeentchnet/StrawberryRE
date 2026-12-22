/* disctool.c - the disc reader (src/disc) alone: lists a disc image, drive or folder with SHA-1s and unpacks its files,
 * its cabinets and its Setup.exe. Plain C99, for Windows and POSIX systems: "build.bat disctool" or "sh build.sh".
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 *   disctool list SRC              size, SHA-1 and path of every file
 *   disctool extract SRC DIR       every file into DIR
 *   disctool cab SRC FILE [DIR]    the files of the cabinet FILE in SRC, into DIR (default:
 *                                  disctool-out), listed with their SHA-1s
 *   disctool nsis SRC FILE         the files inside the installer FILE in SRC, listed with their SHA-1s
 * Output is UTF-8, "size sha1 path" a line; tools/disctest.py reads it. */
#include "../src/disc/disc.h"
#include "../src/disc/osfile.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

static void put(FILE *f, const wchar_t *w) /* UTF-8, whatever the console or the locale is */
{
    for (; *w; w++) {
        uint32_t c = (uint32_t)*w;
        if (sizeof(wchar_t) == 2 && (c & 0xfc00) == 0xd800 && ((uint32_t)w[1] & 0xfc00) == 0xdc00)
            c = 0x10000 + ((c & 0x3ff) << 10) + ((uint32_t)*++w & 0x3ff);
        if (c < 0x80) fputc((int)c, f);
        else if (c < 0x800) fputc((int)(0xc0 | c >> 6), f), fputc((int)(0x80 | (c & 0x3f)), f);
        else {
            if (c < 0x10000) fputc((int)(0xe0 | c >> 12), f);
            else fputc((int)(0xf0 | c >> 18), f), fputc((int)(0x80 | (c >> 12 & 0x3f)), f);
            fputc((int)(0x80 | (c >> 6 & 0x3f)), f), fputc((int)(0x80 | (c & 0x3f)), f);
        }
    }
}

static int fail(void)
{
    put(stderr, disc_err);
    fputc('\n', stderr);
    return 1;
}

static void line(uint64_t size, const char *sha1, const wchar_t *path)
{
    printf("%llu %s ", (unsigned long long)size, sha1);
    put(stdout, path);
    putchar('\n');
}

static void join(wchar_t *out, const wchar_t *dir, const wchar_t *rel)
{
    _snwprintf(out, OSF_PATH - 1, L"%ls/%ls", dir, rel);
    out[OSF_PATH - 1] = 0;
#ifdef _WIN32
    for (wchar_t *q = out; *q; q++)
        if (*q == L'/') *q = OSF_SEP;
#endif
}

/* hash every file, and write it below dir unless that is NULL */
static int all_files(disc_fs *fs, const wchar_t *dir)
{
    static uint8_t buf[1 << 20];
    for (int i = 0; i < fs->n; i++) {
        disc_file f;
        void *out = NULL;
        if (df_open(&f, fs, &fs->e[i])) return fail();
        if (dir) {
            wchar_t p[OSF_PATH];
            join(p, dir, fs->e[i].path);
            if (osf_mkdirs(p) || !(out = osf_create(p))) return disc_fail(L"%ls: cannot write", p), fail();
        }
        sha1_ctx c;
        sha1_init(&c);
        uint64_t total = 0;
        int bad = 0;
        for (size_t got; (got = df_read(&f, buf, sizeof buf)) > 0; total += got) {
            sha1_update(&c, buf, got);
            if (out && osf_write(out, buf, got)) bad = 1;
        }
        df_close(&f);
        if (out && osf_close(out)) bad = 1;
        if (bad || total != fs->e[i].size) return disc_fail(L"%ls: read or write error", fs->e[i].path), fail();
        char hex[41];
        sha1_hex(&c, hex);
        line(total, hex, fs->e[i].path);
    }
    return 0;
}

typedef struct job { const wchar_t *dir; wchar_t path[OSF_PATH]; } job;

static const wchar_t *want(void *ctx, const wchar_t *name, uint32_t size)
{
    job *j = ctx;
    (void)size;
    join(j->path, j->dir, name);
    return j->path;
}

static int done(void *ctx, const wchar_t *name, const wchar_t *dest, uint64_t size, const char *sha1)
{
    (void)ctx, (void)dest;
    line(size, sha1, name);
    return 0;
}

static int installer(disc_fs *fs, const disc_entry *e)
{
    uint8_t *exe;
    size_t size;
    nsis n;
    if (df_slurp(fs, e, &exe, &size) || nsis_open(&n, exe, size)) return fail();
    for (int i = 0; i < n.nfiles; i++) {
        const uint8_t *d;
        uint32_t len;
        if (nsis_file_data(&n, n.files[i].data_off, &d, &len)) return fail();
        sha1_ctx c;
        char hex[41];
        sha1_init(&c);
        sha1_update(&c, d, len);
        sha1_hex(&c, hex);
        wchar_t rel[600];
        _snwprintf(rel, 599, L"%ls\\%ls", n.files[i].outdir, n.files[i].name);
        rel[599] = 0;
        line(len, hex, rel);
    }
    nsis_close(&n);
    free(exe);
    return 0;
}

static int run(int argc, wchar_t **a)
{
    const wchar_t *cmd = argc > 2 ? a[1] : L"";
    int list = !wcscmp(cmd, L"list"), extract = !wcscmp(cmd, L"extract") && argc > 3;
    int cab = !wcscmp(cmd, L"cab") && argc > 3, setup = !wcscmp(cmd, L"nsis") && argc > 3;
    if (!list && !extract && !cab && !setup) {
        fputs("usage: disctool list SRC | extract SRC DIR | cab SRC FILE [DIR] | nsis SRC FILE\n"
              "SRC: a disc image (.mds/.mdf, .iso, .cue/.bin, .ccd/.img, .nrg), a drive or a folder\n", stderr);
        return 2;
    }
    disc_fs fs;
    if (fs_open(&fs, a[2])) return fail();
    put(stderr, fs.is_image ? fs.img.desc : a[2]);
    fputs("\nvolume ", stderr);
    put(stderr, fs.label);
    fprintf(stderr, ", %d files\n", fs.n);
    int rc;
    if (list || extract) {
        rc = all_files(&fs, extract ? a[3] : NULL);
    } else {
        const disc_entry *e = fs_find(&fs, a[3]);
        job j = {argc > 4 ? a[4] : L"disctool-out", L""};
        cab_sink k = {want, done, &j};
        if (!e) rc = disc_fail(L"%ls: not found", a[3]), rc = fail();
        else if (setup) rc = installer(&fs, e);
        else rc = cab_extract(&fs, e, &k) ? fail() : 0;
    }
    fs_close(&fs);
    return rc;
}

#ifdef _WIN32
int wmain(int argc, wchar_t **argv)
{
    _setmode(_fileno(stdout), _O_BINARY);
    return run(argc, argv);
}
#else
int main(int argc, char **argv)
{
    wchar_t **a = calloc((size_t)argc + 1, sizeof *a);
    for (int i = 0; a && i < argc; i++) {
        size_t n = strlen(argv[i]);
        if (!(a[i] = calloc(n + 1, sizeof **a))) return 1;
        if (n && !osf_from_utf8(argv[i], n, a[i], n + 1)) osf_from_1252(argv[i], n, a[i], n + 1);
    }
    return a ? run(argc, a) : 1;
}
#endif
