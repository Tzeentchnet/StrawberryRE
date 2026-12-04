/* ins.c - the .ins models and instances (docs/FORMAT_INS.md; loader 0x41c700, ported from tools/insparse.py).
 * Keeps the node tree with its animation tracks, the animation table and the instances; reads past the rest, every
 * byte, so a short or long file is an error.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "level.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const unsigned char *p;
    size_t n, o;
    int bad;
} Rd;

static int need(Rd *r, uint64_t k)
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

static float f32(Rd *r)
{
    uint32_t u = u32(r);
    float f;
    memcpy(&f, &u, 4);
    return f;
}

static void skip(Rd *r, uint64_t bytes)
{
    if (need(r, bytes)) r->o += (size_t)bytes;
}

static uint32_t skip_list(Rd *r)   /* u32 n, n x u32; returns n */
{
    uint32_t n = u32(r);
    skip(r, 4 * (uint64_t)n);
    return n;
}

/* 0x41c610: u32 n, n x {u32, vec3}, then u32 closed when n != 0 */
static void skip_trajectory(Rd *r)
{
    uint32_t n = u32(r);
    if (n) skip(r, 16 * (uint64_t)n + 4);
}

void ins_free(Ins *s)
{
    if (s->model)
        for (uint32_t i = 0; i < s->nmodel; i++) {
            for (uint32_t k = 0; s->model[i].node && k < s->model[i].nnode; k++) {
                free(s->model[i].node[k].pool);
                free(s->model[i].node[k].pos_track);
                free(s->model[i].node[k].rot_track);
            }
            free(s->model[i].node);
            free(s->model[i].anim);
            free(s->model[i].inst);
        }
    free(s->model);
    memset(s, 0, sizeof *s);
}

static const char *read_model(Rd *r, InsModel *m, uint32_t **npolys)
{
    uint32_t B = u32(r);
    m->nanim = u32(r);
    u32(r);                                   /* polygons (S+0x10) */
    u32(r);                                   /* points (S+0x18) */
    if (r->bad || B == 0 || B - 1 > (r->n - r->o) / 32 || m->nanim > (r->n - r->o) / 8) return "bad model header";
    m->anim = calloc(m->nanim ? m->nanim : 1, sizeof *m->anim);
    if (!m->anim) return "out of memory";
    for (uint32_t i = 0; i < m->nanim; i++) {
        m->anim[i].nframes = u32(r);
        m->anim[i].duration = u32(r);
    }
    m->first_top = u32(r);                    /* first top-level node (S+0x68) */
    m->bbox = u32(r);                         /* bounding-box node (S+0x20) */
    skip_list(r);                             /* markers */
    skip_list(r);                             /* lights */
    uint32_t nvol = skip_list(r);
    uint32_t nhull = m->nhull = skip_list(r);
    skip_list(r);                             /* helpers */
    uint32_t npress = u32(r), ncol = u32(r);
    skip(r, 4 * (uint64_t)npress);
    uint32_t nmesh = m->nmesh = skip_list(r);
    if (r->bad) return "truncated model header";

    m->nnode = B - 1;
    m->node = calloc(B, sizeof *m->node);
    uint32_t *np = realloc(*npolys, B * sizeof *np);
    if (!m->node || !np) return "out of memory";
    *npolys = np;
    for (uint32_t k = 0; k < m->nnode && !r->bad; k++) {
        InsNode *n = &m->node[k];
        n->id = u32(r);
        n->flags = u32(r);
        n->head0 = u32(r);                    /* head */
        skip(r, 12);
        np[k] = 0;
        if (n->flags & 0x20) u32(r);          /* marker: a value, read where npolys is */
        else if (n->flags & 0x50) skip(r, 12);   /* light or helper */
        else np[k] = u32(r);
        n->npoints = u32(r);
        for (int i = 0; i < 3; i++) n->pivot[i] = f32(r);
        for (int i = 0; i < 3; i++) n->tail[i] = f32(r);
        uint32_t a = u32(r), b = u32(r), c = u32(r);
        if ((uint64_t)a + b + c) {   /* the pool: a dwords of {t, x, y, z}, b of {t, qx, qy, qz, qw}, c bytes of events */
            if (!need(r, 4 * ((uint64_t)a + b + c / 4))) break;
            if (a + b) {
                if (!(n->pool = malloc(4 * ((size_t)a + b)))) return "out of memory";
                memcpy(n->pool, r->p + r->o, 4 * ((size_t)a + b));
            }
            r->o += 4 * ((size_t)a + b + c / 4);
            for (int t = 0; t < 2; t++) {   /* {off, count} per animation; offsets in dwords, rotations from b's start */
                uint32_t size = t ? b : a, per = t ? 5 : 4;
                if (!size) continue;
                InsTrack *tr = calloc(m->nanim ? m->nanim : 1, sizeof *tr);
                if (!tr) return "out of memory";
                *(t ? &n->rot_track : &n->pos_track) = tr;
                for (uint32_t i = 0; i < m->nanim; i++) {
                    uint32_t off = u32(r), cnt = u32(r);
                    if (off % per || (uint64_t)off + (uint64_t)cnt * per > size) return "bad track reference";
                    tr[i].off = off / per;
                    tr[i].count = cnt;
                }
            }
            if (c) skip(r, 8 * (uint64_t)m->nanim);   /* events: none in the data (FORMAT_INS.md §2.1) */
            n->pos = a ? n->pool : NULL;
            n->rot = b ? n->pool + a : NULL;
        }
        n->first_child = (int32_t)u32(r);
        n->next_sibling = (int32_t)u32(r);
        n->parent = 0;
    }
    if (r->bad) return "truncated node";
    for (uint32_t k = 0; k < m->nnode; k++) {   /* parents, from the child lists */
        uint32_t guard = 0;
        for (int32_t c = m->node[k].first_child; c != -1; c = m->node[c - 1].next_sibling) {
            if (c < 1 || (uint32_t)c > m->nnode || ++guard > m->nnode) return "bad child index";
            m->node[c - 1].parent = (int32_t)k + 1;
        }
    }

    uint32_t nextra = nhull + (nhull || nmesh || npress ? 1 : 0);   /* "optimisation/shadow mesh" lists */
    for (uint32_t i = 0; i < nextra; i++) {
        u32(r);
        skip_list(r);
    }
    uint32_t npt = u32(r), first = 0;         /* points: positions, then normals and colours */
    if (m->bbox >= 1 && m->bbox <= m->nnode) {   /* the bbox node's: 0x435590 averages 8 of them */
        const InsNode *b = &m->node[m->bbox - 1];
        for (uint32_t k = 0; k + 1 < m->bbox; k++) first += m->node[k].npoints;
        if (b->npoints != 8 || (uint64_t)first + 8 > npt || !need(r, 12 * (uint64_t)npt)) return "bad bbox node";
        for (int i = 0; i < 8; i++)
            for (int c = 0; c < 3; c++) {
                float f;
                memcpy(&f, r->p + r->o + 12 * ((size_t)first + i) + 4 * c, 4);
                m->bbox_pt[i][c] = f - b->pivot[c];
            }
    }
    skip(r, 36 * (uint64_t)npt);
    u32(r);                                   /* polygons */
    u32(r);                                   /* their indices */
    for (uint32_t k = 0; k < m->nnode && !r->bad; k++) {
        if (m->node[k].flags & 0x70) continue;
        for (uint32_t p = 0; p < np[k] && !r->bad; p++) {
            u32(r);                           /* material */
            u32(r);                           /* flags */
            skip_list(r);                     /* indices */
        }
    }
    uint32_t ngroups = u32(r);                /* UV triangle groups */
    skip(r, 12);
    for (uint32_t g = 0; g < ngroups && !r->bad; g++) {
        skip(r, 12);                          /* material, field4, keep */
        skip(r, 36 * (uint64_t)u32(r));
    }
    if (r->bad) return "truncated geometry";

    m->ninst = u32(r);
    if (r->bad || m->ninst > (r->n - r->o) / 48) return "bad instance count";
    m->inst = calloc(m->ninst ? m->ninst : 1, sizeof *m->inst);
    if (!m->inst) return "out of memory";
    for (uint32_t i = 0; i < m->ninst && !r->bad; i++) {
        InsInstance *s = &m->inst[i];
        u32(r);                               /* unk0 */
        skip_trajectory(r);
        for (int k = 0; k < 3; k++) s->pos[k] = f32(r);
        for (int k = 0; k < 4; k++) s->quat[k] = f32(r);
        for (int k = 0; k < 3; k++) s->scale[k] = f32(r);
        s->id = u32(r) & 0x0fffffffu;
        skip(r, 4 * ((uint64_t)nvol + ncol)); /* volume and collision ids */
    }
    return r->bad ? "truncated instance" : NULL;
}

int ins_load(const wchar_t *path, Ins *s, char *err, size_t errn)
{
    memset(s, 0, sizeof *s);
    size_t size;
    unsigned char *data = level_read_file(path, &size, err, errn);
    if (!data) return -1;
    Rd r = { data, size, 0, 0 };
    const char *why = NULL;
    uint32_t *npolys = NULL;
    s->nslots = u32(&r);
    s->nmodel = u32(&r);
    if (r.bad || s->nmodel > size / 16) {
        why = "bad header";
        goto out;
    }
    s->model = calloc(s->nmodel ? s->nmodel : 1, sizeof *s->model);
    if (!s->model) {
        why = "out of memory";
        goto out;
    }
    for (uint32_t mi = 0; mi < s->nmodel && !why; mi++) why = read_model(&r, &s->model[mi], &npolys);
    if (why) goto out;
    s->ncamera = u32(&r);
    for (uint32_t i = 0; i < s->ncamera && !r.bad; i++) {
        skip(&r, 16);                         /* position, id */
        skip_trajectory(&r);
    }
    u32(&r);                                  /* trailer */
    if (r.bad) why = "truncated cameras";
    else if (r.o != size) why = "bytes left after the trailer";
out:
    free(npolys);
    free(data);
    if (why) {
        snprintf(err, errn, "%s at 0x%zx", why, r.o);
        ins_free(s);
        return -1;
    }
    return 0;
}
