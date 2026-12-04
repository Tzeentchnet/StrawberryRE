/* mat.c - the .mat materials and textures (docs/FORMAT_MAT.md; loader 0x431e00, frames 0x4323b0; ported from
 * tools/matparse.py). Also level_read_file.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "level.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

unsigned char *level_read_file(const wchar_t *path, size_t *size, char *err, size_t errn)
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        snprintf(err, errn, "cannot open it (error %lu)", GetLastError());
        return NULL;
    }
    LARGE_INTEGER n;
    unsigned char *b = NULL;
    DWORD got = 0;
    if (GetFileSizeEx(h, &n) && n.QuadPart < 0x40000000 && (b = malloc((size_t)n.QuadPart + 1)) &&
        ReadFile(h, b, (DWORD)n.QuadPart, &got, NULL) && got == (DWORD)n.QuadPart) {
        *size = (size_t)n.QuadPart;
    } else {
        snprintf(err, errn, "cannot read it");
        free(b);
        b = NULL;
    }
    CloseHandle(h);
    return b;
}

typedef struct {
    const unsigned char *p;
    size_t n, o;
    int bad;
} Rd;

static int need(Rd *r, size_t k)
{
    if (r->bad || k > r->n - r->o) {
        r->bad = 1;
        return 0;
    }
    return 1;
}

static uint32_t u32(Rd *r)
{
    if (!need(r, 4)) return 0;
    uint32_t v;
    memcpy(&v, r->p + r->o, 4);
    r->o += 4;
    return v;
}

static int tag(Rd *r, const char *t)
{
    if (!need(r, 8) || memcmp(r->p + r->o, t, 4)) return r->bad = 1, -1;
    r->o += 4;
    return (int)u32(r);
}

void mat_free(Mat *m)
{
    if (m->frame)
        for (uint32_t i = 0; i < m->nframe; i++) free(m->frame[i].bgra);
    free(m->frame);
    free(m->mat);
    memset(m, 0, sizeof *m);
}

/* one TEX chunk as 0x4323b0 reads it */
static int read_frame(Rd *r, const Material *mt, MatFrame *f)
{
    tag(r, "TEX ");
    uint32_t w = u32(r), h = u32(r), fmt = u32(r);
    if (r->bad || !w || !h || w > 4096 || h > 4096) return -1;
    uint32_t bpp = fmt == 5 ? 1 : fmt == 4 ? 4 : 2;
    size_t npx = (size_t)w * h;
    f->w = w;
    f->h = h;
    if (fmt == 5) {
        if (!need(r, 1024 + npx)) return -1;
        const unsigned char *pal = r->p + r->o, *ix = pal + 1024;
        if (!(f->bgra = malloc(npx * 4))) return -1;
        for (size_t i = 0; i < npx; i++) memcpy(&f->bgra[i], pal + 4 * ix[i], 4);
        r->o += 1024 + npx;
    } else if (fmt == 4) {
        if (!need(r, npx * 4)) return -1;
        if (!(f->bgra = malloc(npx * 4))) return -1;
        memcpy(f->bgra, r->p + r->o, npx * 4);
        r->o += npx * 4;
        if (mt->mode == MAT_MODE_ALPHATEST)   /* colour key: RGB == a[0] -> a[1] with alpha 0 */
            for (size_t i = 0; i < npx; i++)
                if ((f->bgra[i] & 0xFFFFFF) == (mt->a[0] & 0xFFFFFF)) f->bgra[i] = mt->a[1] & 0xFFFFFF;
    } else {
        if (!need(r, npx * 2)) return -1;   /* read and dropped: the texture stays empty */
        r->o += npx * 2;
    }
    if (mt->flags & MAT_FLAG_MIPS) {   /* stored levels down to 8x8, dropped: the engine makes its own */
        size_t tail = 0;
        for (uint32_t lw = w, lh = h; lw > 8; ) {
            lw /= 2;
            lh /= 2;
            tail += (size_t)lw * lh * bpp;
        }
        if (!need(r, tail)) return -1;
        r->o += tail;
    }
    return 0;
}

int mat_load(const wchar_t *path, Mat *m, char *err, size_t errn)
{
    memset(m, 0, sizeof *m);
    size_t size;
    unsigned char *data = level_read_file(path, &size, err, errn);
    if (!data) return -1;
    Rd r = { data, size, 0, 0 };
    const char *why = NULL;
    tag(&r, "MATF");
    m->nmat = u32(&r);
    m->nframe = u32(&r);
    if (r.bad || m->nmat > size / 16 || m->nframe > size / 16) {
        why = "bad header";
        goto out;
    }
    m->mat = calloc(m->nmat ? m->nmat : 1, sizeof *m->mat);
    m->frame = calloc(m->nframe ? m->nframe : 1, sizeof *m->frame);
    if (!m->mat || !m->frame) {
        why = "out of memory";
        goto out;
    }
    uint32_t fi = 0;
    for (uint32_t i = 0; i < m->nmat && !r.bad; i++) {
        Material *mt = &m->mat[i];
        tag(&r, "MAT ");
        u32(&r);   /* zero */
        mt->nlayers = u32(&r);
        if (mt->nlayers < 1 || mt->nlayers > 4) {
            why = "material with more than 4 layers";
            goto out;
        }
        uint32_t total = 0;
        for (uint32_t l = 0; l < mt->nlayers; l++) total += mt->nframes[l] = u32(&r);
        mt->mode = u32(&r);
        mt->flags = u32(&r);
        mt->tag = u32(&r);
        for (int k = 0; k < 4; k++) mt->a[k] = u32(&r);
        for (int k = 0; k < 4; k++) mt->b[k] = u32(&r);
        for (int k = 0; k < 4; k++) mt->c[k] = u32(&r);
        if (r.bad || total > m->nframe - fi) {
            why = "more frames than the header says";
            goto out;
        }
        mt->first = fi;
        for (uint32_t k = 0; k < total; k++)
            if (read_frame(&r, mt, &m->frame[fi++])) {
                why = r.bad ? "truncated" : "bad frame";
                goto out;
            }
    }
    if (r.bad) why = "truncated";
    else if (r.o != size) why = "trailing bytes";
out:
    free(data);
    if (why) {
        snprintf(err, errn, "%s", why);
        mat_free(m);
        return -1;
    }
    return 0;
}
