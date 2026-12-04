/* sts.c - the .sts static world meshes (docs/FORMAT_STS.md; loader 0x4200c0, ported from tools/stsparse.py).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "level.h"
#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

void sts_free(Sts *s)
{
    if (!s->batch) return;
    for (uint32_t i = 0; i < s->nbatch; i++) {
        free(s->batch[i].subs);
        free(s->batch[i].verts);
        free(s->batch[i].index);
    }
    free(s->batch);
    memset(s, 0, sizeof *s);
}

int sts_load(const wchar_t *path, Sts *s, char *err, size_t errn)
{
    memset(s, 0, sizeof *s);
    size_t size;
    unsigned char *data = level_read_file(path, &size, err, errn);
    if (!data) return -1;
    Rd r = { data, size, 0, 0 };
    const char *why = NULL;
    s->nbatch = u32(&r);
    u32(&r);   /* the file size, read and ignored */
    if (r.bad || s->nbatch > (size - r.o) / 16) {
        why = "bad header";
        goto out;
    }
    s->batch = calloc(s->nbatch ? s->nbatch : 1, sizeof *s->batch);
    if (!s->batch) {
        why = "out of memory";
        goto out;
    }
    for (uint32_t i = 0; i < s->nbatch; i++) {
        s->batch[i].nsub = u32(&r);
        u32(&r);   /* strips, strip indices and the batch's offset: read and dropped, as the exe does */
        u32(&r);
        u32(&r);
    }
    for (int k = 0; k < 3; k++) s->lo[k] = FLT_MAX, s->hi[k] = -FLT_MAX;
    for (uint32_t bi = 0; bi < s->nbatch && !r.bad; bi++) {
        StsBatch *b = &s->batch[bi];
        /* first pass over the batch: the sizes, so the vertex and index arrays are allocated once */
        size_t start = r.o;
        uint64_t nv = 0, ni = 0;
        if (b->nsub > size / 16) { r.bad = 1; break; }
        for (uint32_t si = 0; si < b->nsub && !r.bad; si++) {
            uint32_t nstrip = u32(&r);
            u32(&r);
            u32(&r);
            uint32_t nvert = u32(&r);
            if (!need(&r, (size_t)nvert * 24)) break;
            r.o += (size_t)nvert * 24;
            nv += nvert;
            for (uint32_t t = 0; t < nstrip && !r.bad; t++) {
                uint32_t n = u32(&r);
                if (!need(&r, (size_t)n * 4)) break;
                r.o += (size_t)n * 4;
                if (n >= 3) ni += 3ull * (n - 2);
            }
        }
        if (r.bad) break;
        r.o = start;
        b->subs = calloc(b->nsub ? b->nsub : 1, sizeof *b->subs);
        b->verts = malloc((size_t)(nv ? nv : 1) * sizeof *b->verts);
        b->index = malloc((size_t)(ni ? ni : 1) * sizeof *b->index);
        if (!b->subs || !b->verts || !b->index) {
            why = "out of memory";
            goto out;
        }
        uint32_t vbase = 0, ibase = 0;
        for (uint32_t si = 0; si < b->nsub; si++) {
            StsSub *sub = &b->subs[si];
            uint32_t nstrip = u32(&r);
            sub->material = u32(&r);
            u32(&r);   /* Σ strip lengths */
            sub->nvert = u32(&r);
            if (sub->nvert > 65536) {
                why = "a sub with more than 65536 vertices (16-bit indices)";
                goto out;
            }
            const unsigned char *pos = r.p + r.o, *uv = pos + (size_t)sub->nvert * 12, *col = uv + (size_t)sub->nvert * 8;
            r.o += (size_t)sub->nvert * 24;
            for (uint32_t v = 0; v < sub->nvert; v++) {
                StsVertex *o = &b->verts[vbase + v];
                uint32_t c;
                memcpy(&o->x, pos + 12 * v, 12);
                memcpy(&o->u, uv + 8 * v, 8);
                memcpy(&c, col + 4 * v, 4);
                o->color = ((c + 0xFFu) << 24) | (c >> 8);
                for (int k = 0; k < 3; k++) {
                    float f = (&o->x)[k];
                    if (f < s->lo[k]) s->lo[k] = f;
                    if (f > s->hi[k]) s->hi[k] = f;
                }
            }
            sub->base_vertex = (int32_t)vbase;
            sub->first_index = ibase;
            for (uint32_t t = 0; t < nstrip; t++) {
                uint32_t n = u32(&r);
                const unsigned char *ix = r.p + r.o;
                r.o += (size_t)n * 4;
                for (uint32_t k = 0; k + 2 < n; k++) {
                    uint32_t a, bb, c;
                    memcpy(&a, ix + 4 * k, 4);
                    memcpy(&bb, ix + 4 * (k + 1), 4);
                    memcpy(&c, ix + 4 * (k + 2), 4);
                    if (a >= sub->nvert || bb >= sub->nvert || c >= sub->nvert) {
                        why = "strip index out of range";
                        goto out;
                    }
                    uint16_t *o = &b->index[ibase];
                    if (k & 1) o[0] = (uint16_t)c, o[1] = (uint16_t)bb, o[2] = (uint16_t)a;   /* 0x4205d6 */
                    else o[0] = (uint16_t)a, o[1] = (uint16_t)bb, o[2] = (uint16_t)c;
                    ibase += 3;
                }
            }
            sub->nindex = ibase - sub->first_index;
            vbase += sub->nvert;
        }
        b->nvert = vbase;
        b->nindex = ibase;
    }
    if (r.bad) why = "truncated";
    else if (r.o != size) why = "trailing bytes";
out:
    free(data);
    if (why) {
        snprintf(err, errn, "%s", why);
        sts_free(s);
        return -1;
    }
    return 0;
}
