/* texpack.c - see texpack.h and docs/TEXTURES.md. The hash, the file names and the folders' layout follow WoodyRE's
 * src/texpack.c (GPL-3.0-or-later); the hashes themselves are of other pixels, so the two games' packs never meet.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "texpack.h"
#include "install.h"   /* say */
#include "level/level.h"
#include "png.h"
#include "text.h"

#define SIDE_MAX 8192   /* a side every D3D11 device takes */
#define PATH_N 1024

/* ---- the names ---- */

/* FNV-1a over the width and the height (u32, little endian), then the pixels' bytes (B, G, R, A) in the file's row order */
static uint64_t tex_hash(const uint32_t *bgra, int w, int h)
{
    uint64_t x = 0xcbf29ce484222325ull;
    uint32_t head[2] = { (uint32_t)w, (uint32_t)h };
    const uint8_t *p = (const uint8_t *)head;
    for (int i = 0; i < 8; i++) x = (x ^ p[i]) * 0x100000001b3ull;
    p = (const uint8_t *)bgra;
    for (size_t i = 0, n = (size_t)w * h * 4; i < n; i++) x = (x ^ p[i]) * 0x100000001b3ull;
    return x;
}

/* <anything>_<16 hex digits>.png, or the digits alone */
static int name_hash(const wchar_t *name, uint64_t *out)
{
    size_t n = wcslen(name);
    if (n < 20 || _wcsicmp(name + n - 4, L".png") || (n > 20 && name[n - 21] != L'_')) return 0;
    uint64_t v = 0;
    for (const wchar_t *c = name + n - 20; c < name + n - 4; c++) {
        int d = *c >= L'0' && *c <= L'9' ? *c - L'0' : *c >= L'a' && *c <= L'f' ? *c - L'a' + 10
              : *c >= L'A' && *c <= L'F' ? *c - L'A' + 10 : -1;
        if (d < 0) return 0;
        v = v << 4 | (uint64_t)d;
    }
    *out = v;
    return 1;
}

/* ---- the pack: its files, sorted by hash ---- */
typedef struct {
    uint64_t hash;
    wchar_t *path;
    uint32_t order;   /* two files for one texture: the first found stays */
} Entry;
static Entry *g_e;
static uint32_t g_n, g_cap;

static void add_file(uint64_t hash, const wchar_t *path)
{
    if (g_n == g_cap) {
        uint32_t cap = g_cap ? 2 * g_cap : 256;
        Entry *e = realloc(g_e, cap * sizeof *e);
        if (!e) return;
        g_e = e, g_cap = cap;
    }
    Entry e = { hash, _wcsdup(path), g_n };
    if (e.path) g_e[g_n++] = e;
}

static void scan(const wchar_t *dir, int depth)
{
    wchar_t p[PATH_N];
    WIN32_FIND_DATAW fd;
    if (_snwprintf(p, PATH_N, L"%ls\\*", dir) >= PATH_N - 1) return;
    HANDLE f = FindFirstFileW(p, &fd);
    if (f == INVALID_HANDLE_VALUE) return;
    do {
        uint64_t hash;
        if (fd.cFileName[0] == L'.') continue;
        int k = _snwprintf(p, PATH_N, L"%ls\\%ls", dir, fd.cFileName);
        if (k < 0 || k >= PATH_N) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth < 8) scan(p, depth + 1);
        } else if (name_hash(fd.cFileName, &hash)) add_file(hash, p);
    } while (FindNextFileW(f, &fd));
    FindClose(f);
}

static int by_hash(const void *a, const void *b)
{
    const Entry *x = a, *y = b;
    if (x->hash != y->hash) return x->hash < y->hash ? -1 : 1;
    return x->order < y->order ? -1 : 1;
}

void texpack_open(const wchar_t *gamedir)
{
    for (uint32_t i = 0; i < g_n; i++) free(g_e[i].path);
    g_n = 0;
    if (!gamedir) return;
    wchar_t dir[PATH_N];
    _snwprintf(dir, PATH_N - 1, L"%ls\\mods\\textures", gamedir);
    dir[PATH_N - 1] = 0;
    scan(dir, 0);
    if (!g_n) return;
    qsort(g_e, g_n, sizeof *g_e, by_hash);
    uint32_t n = 1;
    for (uint32_t i = 1; i < g_n; i++) {
        if (g_e[i].hash != g_e[n - 1].hash) {
            g_e[n++] = g_e[i];
            continue;
        }
        say(L"texture pack: %ls left out, %ls has the same number\n", g_e[i].path, g_e[n - 1].path);
        free(g_e[i].path);
    }
    g_n = n;
    say(L"texture pack: %u textures in %ls\n", g_n, dir);
}

static Entry *find(uint64_t hash)
{
    uint32_t a = 0, b = g_n;
    while (a < b) {
        uint32_t m = (a + b) / 2;
        if (g_e[m].hash < hash) a = m + 1;
        else b = m;
    }
    return a < g_n && g_e[a].hash == hash ? &g_e[a] : NULL;
}

static void flip(uint32_t *px, int w, int h)
{
    for (int y = 0; y < h / 2; y++)
        for (int x = 0; x < w; x++) {
            uint32_t *a = px + (size_t)y * w + x, *b = px + (size_t)(h - 1 - y) * w + x, t = *a;
            *a = *b, *b = t;
        }
}

/* the alpha all the pixels have, -1 when they differ */
static int one_alpha(const uint32_t *px, size_t n)
{
    for (size_t i = 1; i < n; i++)
        if ((px[i] ^ px[0]) >> 24) return -1;
    return (int)(px[0] >> 24);
}

/* the next level, a 2 x 2 box: dw x dh = the level above's halves, at least 1 */
static void half(const uint32_t *s, int w, int h, uint32_t *d, int dw, int dh)
{
    int sx = w > 1, sy = h > 1;
    for (int y = 0; y < dh; y++) {
        const uint32_t *r0 = s + (size_t)(y << sy) * w, *r1 = r0 + (sy ? w : 0);
        for (int x = 0; x < dw; x++) {
            uint32_t p[4] = { r0[x << sx], r0[(x << sx) + sx], r1[x << sx], r1[(x << sx) + sx] }, v = 0;
            for (int c = 0; c < 32; c += 8)
                v |= (((p[0] >> c & 255) + (p[1] >> c & 255) + (p[2] >> c & 255) + (p[3] >> c & 255) + 2) / 4) << c;
            *d++ = v;
        }
    }
}

static RhiTexture *replacement(RhiDevice *dev, Entry *e, const uint32_t *bgra, int ow, int oh, int bottom_up)
{
    char err[128] = "";
    const char *why = err;
    size_t size;
    int w, h;
    uint32_t *lv[16] = { 0 };
    RhiTexture *t = NULL;
    unsigned char *file = level_read_file(e->path, &size, err, sizeof err);
    if (file) lv[0] = png_read(file, size, SIDE_MAX, &w, &h, &why);
    free(file);
    if (lv[0]) {
        if (bottom_up) flip(lv[0], w, h);
        int a = one_alpha(bgra, (size_t)ow * oh);   /* a texture without a shape of its own keeps its one alpha */
        if (a >= 0)
            for (size_t i = 0, n = (size_t)w * h; i < n; i++) lv[0][i] = (lv[0][i] & 0xffffff) | (uint32_t)a << 24;
        /* smaller levels only down to the original's size: below it the game has none, and neither has the pack, so a
         * far wall or a picture beside another in its sheet looks as it did */
        int n = 1;
        for (int lw = w / 2, lh = h / 2; n < 16 && lw >= ow && lh >= oh; lw /= 2, lh /= 2, n++) {
            if (!(lv[n] = malloc((size_t)lw * lh * 4))) break;
            half(lv[n - 1], w >> (n - 1), h >> (n - 1), lv[n], lw, lh);
        }
        t = rhi_texture_create(dev, w, h, n, (const void *const *)lv);
        if (!t) why = rhi_error();
        for (int i = 0; i < n; i++) free(lv[i]);
    }
    if (!t) say_err(L"texture pack: %ls: %hs; the game's own is used\n", e->path, why);
    return t;
}

RhiTexture *texpack_texture(RhiDevice *dev, const uint32_t *bgra, int w, int h, int bottom_up)
{
    if (!bgra || w <= 0 || h <= 0) return NULL;
    Entry *e = g_n ? find(tex_hash(bgra, w, h)) : NULL;
    RhiTexture *t = e ? replacement(dev, e, bgra, w, h, bottom_up) : NULL;
    const void *lv = bgra;
    return t ? t : rhi_texture_create(dev, w, h, 1, &lv);
}

/* ---- --dump-textures ---- */
typedef struct {
    wchar_t root[PATH_N];   /* GAME\mods\dump */
    FILE *list;
    struct { uint64_t hash; char name[64]; } *seen;
    uint32_t n, cap, uses, written, bad;
} Dump;

static void dump_one(Dump *d, const char *place, const char *what, const uint32_t *bgra, int w, int h, int bottom_up)
{
    uint64_t hash = tex_hash(bgra, w, h);
    uint32_t i = 0;
    while (i < d->n && d->seen[i].hash != hash) i++;
    d->uses++;
    if (i == d->n) {
        if (d->n == d->cap) {
            uint32_t cap = d->cap ? 2 * d->cap : 1024;
            void *s = realloc(d->seen, cap * sizeof *d->seen);
            if (!s) {
                d->bad++;
                return;
            }
            d->seen = s, d->cap = cap;
        }
        d->seen[i].hash = hash;
        snprintf(d->seen[i].name, sizeof d->seen[i].name, "%s\\%s_%016llx.png", place, what, (unsigned long long)hash);
        d->n++;
        wchar_t p[PATH_N];
        _snwprintf(p, PATH_N - 1, L"%ls\\%hs", d->root, place);
        p[PATH_N - 1] = 0;
        CreateDirectoryW(p, NULL);
        _snwprintf(p, PATH_N - 1, L"%ls\\%hs", d->root, d->seen[i].name);
        p[PATH_N - 1] = 0;
        if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) {   /* one that is there may have been painted on */
            size_t n = (size_t)w * h;
            uint32_t *px = malloc(n * 4);
            FILE *f = px ? _wfopen(p, L"wb") : NULL;
            int rc = -1;
            if (f) {
                memcpy(px, bgra, n * 4);
                if (bottom_up) flip(px, w, h);
                rc = (one_alpha(px, n) >= 0 ? png_write : png_write_alpha)(f, px, w, h, (size_t)w * 4);
                if (fclose(f)) rc = -1;
            }
            free(px);
            if (rc) d->bad++, say_err(L"%ls: cannot write it\n", p);
            else d->written++;
        }
    }
    fprintf(d->list, "%016llx  %4d x %-4d  %-9s %-10s %s\n", (unsigned long long)hash, w, h, place, what,
            d->seen[i].name);
}

static void dump_bank(Dump *d, const char *place, const TextBank *b)
{
    char what[32];
    for (uint32_t i = 0; i < b->nimg; i++) {
        uint32_t *px;
        if (!b->img[i].px || !(px = text_image_pixels(&b->img[i]))) continue;
        snprintf(what, sizeof what, "img%03u", i);
        dump_one(d, place, what, px, b->img[i].w, b->img[i].h, 1);
        free(px);
    }
    for (uint32_t i = 0; b->have_font && i < b->npages; i++) {
        snprintf(what, sizeof what, "font%u", i);
        dump_one(d, place, what, b->pages + (size_t)i * b->page * b->page, (int)b->page, (int)b->page, 0);
    }
}

int texpack_dump(const wchar_t *gamedir)
{
    static const wchar_t *const lang[4] = { L"eng", L"fra", L"nor", L"dan" };
    static const wchar_t *const level[16] = { L"Garden", L"Level_01", L"Level_02", L"Level_03", L"Level_04", L"Level_05",
                                              L"Level_06", L"Level_07", L"Level_08", L"LvlMenu", L"MG_01", L"MG_02",
                                              L"MG_03", L"MG_04", L"MG_05", L"MG_06" };
    static Dump d;
    wchar_t p[PATH_N];
    char err[256], place[32], what[32];
    memset(&d, 0, sizeof d);
    _snwprintf(p, PATH_N - 1, L"%ls\\StrawData", gamedir), p[PATH_N - 1] = 0;
    if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) {
        say_err(L"%ls has no StrawData\n", gamedir);
        return -1;
    }
    _snwprintf(p, PATH_N - 1, L"%ls\\mods", gamedir), p[PATH_N - 1] = 0;
    CreateDirectoryW(p, NULL);
    _snwprintf(d.root, PATH_N - 1, L"%ls\\mods\\dump", gamedir);
    CreateDirectoryW(d.root, NULL);
    _snwprintf(p, PATH_N - 1, L"%ls\\textures.txt", d.root), p[PATH_N - 1] = 0;
    if (!(d.list = _wfopen(p, L"w"))) {
        say_err(L"%ls: cannot write it\n", p);
        return -1;
    }
    fprintf(d.list, "number            size         where     which      the file\n");
    for (int i = 0; i < 4; i++) {
        TextBank b;
        _snwprintf(p, PATH_N - 1, L"%ls\\StrawData\\common.%ls", gamedir, lang[i]), p[PATH_N - 1] = 0;
        if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) continue;
        if (text_bank_load(p, &b, err, sizeof err)) {
            d.bad++, say_err(L"%ls: %hs\n", p, err);
            continue;
        }
        dump_bank(&d, "Common", &b);
        text_bank_free(&b);
    }
    for (int i = 0; i < 16; i++) {
        TextBank b;
        Mat m;
        snprintf(place, sizeof place, "%ls", level[i]);
        _snwprintf(p, PATH_N - 1, L"%ls\\StrawData\\%ls\\%ls.mat", gamedir, level[i], level[i]), p[PATH_N - 1] = 0;
        if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) continue;
        if (mat_load(p, &m, err, sizeof err)) d.bad++, say_err(L"%ls: %hs\n", p, err);
        else {
            for (uint32_t k = 0; k < m.nmat; k++) {
                uint32_t n = 0;
                for (uint32_t l = 0; l < m.mat[k].nlayers; l++) n += m.mat[k].nframes[l];
                for (uint32_t j = 0; j < n; j++) {
                    const MatFrame *f = &m.frame[m.mat[k].first + j];
                    if (!f->bgra) continue;
                    snprintf(what, sizeof what, n > 1 ? "mat%03u_%u" : "mat%03u", k, j);
                    dump_one(&d, place, what, f->bgra, (int)f->w, (int)f->h, 0);
                }
            }
            mat_free(&m);
        }
        _snwprintf(p, PATH_N - 1, L"%ls\\StrawData\\%ls\\%ls.rck", gamedir, level[i], level[i]), p[PATH_N - 1] = 0;
        if (text_bank_load_level(p, &b, err, sizeof err)) d.bad++, say_err(L"%ls: %hs\n", p, err);
        else {
            dump_bank(&d, place, &b);
            text_bank_free(&b);
        }
    }
    if (fclose(d.list)) d.bad++;
    free(d.seen);
    say(L"%u textures, used in %u places: %u new PNG files in %ls\n", d.n, d.uses, d.written, d.root);
    return d.bad ? -1 : 0;
}
