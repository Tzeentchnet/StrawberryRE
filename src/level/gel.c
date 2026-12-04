/* gel.c - the .gel collision/visibility mesh and the .vis sector lists (docs/FORMAT_GEL.md, loader 0x413d50, ported
 * from tools/gelparse.py; docs/FORMAT_COL_VIS_LIT.md §2, loader 0x414420, tools/colvislit.py), and the lookups the
 * world pass culls with: 0x414330 (cell), 0x414370 (sector), 0x416d90 (floor group), 0x4143c0 (the .vis entry) and
 * 0x4147b0 (the visible groups).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "level.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINK_NONE ((int32_t)0x80000000)

typedef struct {
    const unsigned char *p;
    size_t n, o;
    int bad;
} Rd;

static uint32_t u32(Rd *r)
{
    if (r->bad || r->n - r->o < 4) {
        r->bad = 1;
        return 0;
    }
    uint32_t v;
    memcpy(&v, r->p + r->o, 4);
    r->o += 4;
    return v;
}

/* n u32 or f32 words into dst (allocated when dst is NULL); NULL when the file is short */
static void *words(Rd *r, uint32_t n, void *dst)
{
    if (r->bad || (r->n - r->o) / 4 < n) {
        r->bad = 1;
        return NULL;
    }
    if (!dst && !(dst = malloc(n ? (size_t)n * 4 : 4))) {
        r->bad = 1;
        return NULL;
    }
    memcpy(dst, r->p + r->o, (size_t)n * 4);
    r->o += (size_t)n * 4;
    return dst;
}

static void free_cells(GelCell *c, uint32_t n)
{
    if (!c) return;
    for (uint32_t i = 0; i < n; i++) free(c[i].poly), free(c[i].node), free(c[i].ref);
    free(c);
}

void gel_free(Gel *g)
{
    if (g->poly)
        for (uint32_t i = 0; i < g->npoly; i++) free(g->poly[i].idx);
    free(g->poly);
    free(g->group_end);
    free(g->vert);
    free_cells(g->cell, g->ncell);
    free(g->kd);
    free_cells(g->sect, g->nsect);
    memset(g, 0, sizeof *g);
}

/* CELL = { u32 np, u32 poly[np], f32 bbox[6], i32 link[6], u32 nn, node[nn] } (cells and sectors alike) */
static GelCell *read_cells(Rd *r, uint32_t *count)
{
    uint32_t n = u32(r);
    if (r->bad || n > (r->n - r->o) / 56) {
        r->bad = 1;
        return NULL;
    }
    GelCell *c = calloc(n ? n : 1, sizeof *c);
    if (!c) {
        r->bad = 1;
        return NULL;
    }
    *count = n;
    for (uint32_t i = 0; i < n && !r->bad; i++) {
        c[i].np = u32(r);
        c[i].poly = words(r, c[i].np, NULL);
        words(r, 6, c[i].bbox);
        words(r, 6, c[i].link);
        c[i].nn = u32(r);
        c[i].node = words(r, c[i].nn * 4u, NULL);
        if (c[i].nn > 0x3fffffff) r->bad = 1;
    }
    return c;
}

int gel_load(const wchar_t *path, Gel *g, char *err, size_t errn)
{
    memset(g, 0, sizeof *g);
    size_t size;
    unsigned char *data = level_read_file(path, &size, err, errn);
    if (!data) return -1;
    Rd r = { data, size, 0, 0 };
    const char *why = NULL;
    g->npoly = u32(&r);
    uint32_t nidx = u32(&r), got = 0;
    if (r.bad || g->npoly > size / 24 || !(g->poly = calloc(g->npoly ? g->npoly : 1, sizeof *g->poly))) {
        why = "bad polygon header";
        goto out;
    }
    for (uint32_t i = 0; i < g->npoly && !r.bad; i++) {
        GelPoly *p = &g->poly[i];
        p->n = u32(&r);
        u32(&r);   /* material: one value per level, never read by these lookups */
        words(&r, 4, p->plane);
        p->idx = words(&r, p->n, NULL);
        got += p->n;
    }
    if (!r.bad && got != nidx) {
        why = "polygon index total";
        goto out;
    }
    g->ngroup = u32(&r);
    g->group_end = words(&r, g->ngroup, NULL);
    g->nvert = u32(&r);
    if (!r.bad && g->nvert > (size - r.o) / 16) r.bad = 1;
    if (!r.bad && !(g->vert = malloc((g->nvert ? g->nvert : 1) * 12u))) r.bad = 1;
    for (uint32_t i = 0; i < g->nvert && !r.bad; i++) {
        words(&r, 3, &g->vert[3 * i]);
        u32(&r);   /* colour */
    }
    if (!r.bad) g->cell = read_cells(&r, &g->ncell);
    if (!r.bad) {
        g->nnode = u32(&r);
        g->kd = words(&r, g->nnode * 4u, NULL);
        if (g->nnode > 0x3fffffff) r.bad = 1;
    }
    if (!r.bad) g->sect = read_cells(&r, &g->nsect);
    if (r.bad) why = "truncated";
    else if (r.o != size) why = "trailing bytes";
    else {
        /* the lookups below follow these without checks, as the exe does: check them once here */
        for (uint32_t i = 0; i < g->npoly && !why; i++)
            for (uint32_t k = 0; k < g->poly[i].n; k++)
                if (g->poly[i].idx[k] >= g->nvert) why = "vertex index out of range";
        for (uint32_t i = 0; i < g->ncell && !why; i++)
            for (uint32_t k = 0; k < g->cell[i].np; k++)
                if (g->cell[i].poly[k] >= g->npoly) why = "cell polygon out of range";
        for (uint32_t i = 0; i < g->nnode && !why; i++)
            for (int k = 0; k < 2; k++) {
                int32_t c = g->kd[i].child[k];
                if (c >= 0 ? (uint32_t)c >= g->nnode : (uint32_t)~c >= g->ncell) why = "kd child out of range";
            }
        if (!why && g->ncell && !g->nnode && g->ncell != 1) why = "no kd-tree";
    }
out:
    free(data);
    if (why) {
        snprintf(err, errn, "%s", why);
        gel_free(g);
        return -1;
    }
    return 0;
}

void vis_free(Vis *v)
{
    if (v->sect)
        for (uint32_t i = 0; i < v->nsect; i++) {
            for (uint32_t k = 0; k < v->sect[i].nentry; k++) free(v->sect[i].entry[k].pair);
            free(v->sect[i].entry);
        }
    free(v->sect);
    free(v->table);
    memset(v, 0, sizeof *v);
}

/* gel+0x24 x SECTOR = u32 nentry, u32 npair_total, nentry x { u32 id, u32 npair, npair x (u32 sector, u32 group) } */
int vis_load(const wchar_t *path, const Gel *g, Vis *v, char *err, size_t errn)
{
    memset(v, 0, sizeof *v);
    size_t size;
    unsigned char *data = level_read_file(path, &size, err, errn);
    if (!data) return -1;
    Rd r = { data, size, 0, 0 };
    const char *why = NULL;
    v->nsect = g->nsect;
    v->ngroup = g->ngroup;
    if (!(v->sect = calloc(v->nsect ? v->nsect : 1, sizeof *v->sect)) ||
        !(v->table = calloc((size_t)v->ngroup * v->ngroup + 1, 1))) {
        why = "out of memory";
        goto out;
    }
    /* 0x413d50 fills every byte with 0xFF, then LoadLevel (0x406d13) clears all but the diagonal */
    for (uint32_t k = 0; k < v->ngroup; k++) v->table[(size_t)k * v->ngroup + k] = 1;
    for (uint32_t s = 0; s < v->nsect && !r.bad; s++) {
        VisSector *vs = &v->sect[s];
        vs->nentry = u32(&r);
        u32(&r);   /* npair_total: only sizes the exe's block */
        if (r.bad || vs->nentry > (size - r.o) / 8 || !(vs->entry = calloc(vs->nentry ? vs->nentry : 1,
                                                                            sizeof *vs->entry))) {
            r.bad = 1;
            break;
        }
        for (uint32_t e = 0; e < vs->nentry && !r.bad; e++) {
            VisEntry *en = &vs->entry[e];
            en->id = u32(&r);
            en->npair = u32(&r);
            if (en->npair > 0x1fffffff) r.bad = 1;
            else en->pair = words(&r, 2 * en->npair, NULL);
            for (uint32_t k = 0; k < en->npair && !r.bad; k++)
                if (en->pair[2 * k] >= g->nsect || en->pair[2 * k + 1] >= g->ngroup) why = "pair out of range";
        }
    }
    if (!why) {
        if (r.bad) why = "truncated";
        else if (r.o != size) why = "trailing bytes";
    }
out:
    free(data);
    if (why) {
        snprintf(err, errn, "%s", why);
        vis_free(v);
        return -1;
    }
    return 0;
}

/* 0x41c560: the .col, per cell in the .gel's order u32 n and n refs (FORMAT_COL_VIS_LIT.md §1) */
int col_load(const wchar_t *path, Gel *g, char *err, size_t errn)
{
    size_t size;
    unsigned char *data = level_read_file(path, &size, err, errn);
    if (!data) return -1;
    Rd r = { data, size, 0, 0 };
    for (uint32_t i = 0; i < g->ncell && !r.bad; i++) {
        GelCell *c = &g->cell[i];
        c->nref = u32(&r);
        if (c->nref > 0x3fffffff) r.bad = 1;
        else if (c->nref) c->ref = words(&r, c->nref, NULL);
    }
    const char *why = r.bad ? "truncated" : r.o != size ? "trailing bytes" : NULL;
    free(data);
    if (why) {
        snprintf(err, errn, "%s", why);
        for (uint32_t i = 0; i < g->ncell; i++) free(g->cell[i].ref), g->cell[i].ref = NULL, g->cell[i].nref = 0;
        return -1;
    }
    return 0;
}

/* 0x419bb0: p[axis] + d, the axis being the low 16 bits of the type, sign-extended */
static float node_side(const GelNode *n, const float p[3])
{
    int axis = (int16_t)(n->type & 0xffff);
    return (axis >= 0 && axis < 3 ? p[axis] : 0) + n->d;
}

/* 0x414330 / 0x419bd0: down a kd-tree from node 0 of nodes to a cell (<= 0 goes to child[0]) */
static int32_t kd_cell(const GelNode *nodes, const float p[3])
{
    int32_t i = 0;
    for (;;) {
        int32_t c = nodes[i].child[node_side(&nodes[i], p) <= 0 ? 0 : 1];
        if (c < 0) return ~c;
        i = c;
    }
}

int32_t gel_cell_at(const Gel *g, const float p[3])
{
    if (!g->nnode) return g->ncell ? 0 : -1;
    return kd_cell(g->kd, p);
}

/* 0x414370: the first node on the way down whose type carries a sector number (high 16 bits not -1) */
int32_t gel_sector_at(const Gel *g, const float p[3])
{
    if (!g->nnode) return g->nsect ? 0 : -1;
    const GelNode *n = &g->kd[0];
    while (n->type < 0) {
        int32_t c = n->child[node_side(n, p) <= 0 ? 0 : 1];
        if (c < 0) return -1;   /* a cell outside every sector subtree: does not happen in the 16 levels */
        n = &g->kd[c];
    }
    return n->type >> 16;
}

/* 0x416d90(p, -1): the floor polygon under p and its group. In the cell of p, a polygon qualifies when it faces up
 * (ny >= 0), p is above its plane (dist > 0) by at most ny x (p.y - the cell's ymin) + 0.001, and p is inside it in
 * x/z; the last one in the cell's list wins. When none does, the search goes on in the cell below (link -y), until a
 * cell with none below (-1). The polygon's group is the first whose end is past it. */
int32_t gel_floor_group(const Gel *g, const float p[3], int32_t *poly_out)
{
    int32_t ci = gel_cell_at(g, p), found = -1;
    while (ci >= 0 && (uint32_t)ci < g->ncell) {
        const GelCell *c = &g->cell[ci];
        float t = p[1] - c->bbox[2];
        for (uint32_t k = 0; k < c->np; k++) {
            const GelPoly *q = &g->poly[c->poly[k]];
            float ny = q->plane[1];
            if (ny < 0) continue;
            float dist = q->plane[0] * p[0] + q->plane[1] * p[1] + q->plane[2] * p[2] + q->plane[3];
            if (dist <= 0 || ny * t + 0.001f < dist || !q->n) continue;
            const float *a = &g->vert[3 * q->idx[q->n - 1]];
            uint32_t e = 0;
            for (; e < q->n; e++) {
                const float *b = &g->vert[3 * q->idx[e]];
                float ax = a[0] - p[0], az = a[2] - p[2], bx = b[0] - p[0], bz = b[2] - p[2];
                if (bx * az - ax * bz < 0) break;
                a = b;
            }
            if (e == q->n) found = (int32_t)c->poly[k];
        }
        if (found >= 0) break;
        int32_t l = c->link[2];
        if (l == LINK_NONE) break;
        if (l < 0) ci = ~l;
        else if ((uint32_t)l < c->nn) ci = kd_cell(c->node + l, p);
        else break;
    }
    if (poly_out) *poly_out = found;
    if (found < 0) return -1;
    uint32_t gi = 0;
    while (gi < g->ngroup && (uint32_t)found > g->group_end[gi] - 1) gi++;
    return gi < g->ngroup ? (int32_t)gi : -1;
}

/* 0x416ad0, the world half of the floor query 0x4169e0 (docs/PLAYER_MOVE.md §4). From p's cell (or cell when not
 * -1) down through the -y links until a cell has a floor: each of its polygons not yet tested in this query (the
 * stamp +4) that faces up (ny > 1e-5) with p in front of it (dist = n.p + d > 0) and is no farther below than the
 * last hit by 0.1 (ny t + 0.1 >= dist, t = p.y - the cell's ymin at first) is stamped and tested in xz; a hit
 * replaces the last one, whatever its distance, and t becomes its vertical distance dist / ny */
void gel_floor_world(const Gel *g, const float p[3], int32_t cell, uint32_t *stamp, uint32_t gen, GelFloor *out)
{
    memset(out, 0, sizeof *out);
    out->type = 1;
    out->poly = -1;
    out->cell = -1;
    out->height = p[1];
    int32_t ci = cell != -1 ? cell : gel_cell_at(g, p);
    while (ci >= 0 && (uint32_t)ci < g->ncell) {
        if (out->ncell < GEL_FLOOR_CELLS) out->cells[out->ncell++] = ci;
        const GelCell *c = &g->cell[ci];
        double t = (double)p[1] - c->bbox[2];
        for (uint32_t k = 0; k < c->np; k++) {
            uint32_t pi = c->poly[k];
            const GelPoly *q = &g->poly[pi];
            if (stamp[pi] == gen) continue;
            float ny = q->plane[1];
            if (!(ny > 1e-5f)) {   /* 0x4bbe98 */
                stamp[pi] = gen;
                continue;
            }
            float dist = (float)((double)q->plane[2] * p[2] + (double)q->plane[1] * p[1] + (double)q->plane[0] * p[0] +
                                 q->plane[3]);
            if (!(dist > 0)) {
                stamp[pi] = gen;
                continue;
            }
            if (ny * t + 0.1f < dist) continue;   /* 0x4bb240, not stamped */
            stamp[pi] = gen;
            const float *a = q->n ? &g->vert[3 * q->idx[q->n - 1]] : NULL;   /* no vertex: a hit, as there */
            uint32_t e = 0;
            for (; e < q->n; e++) {
                const float *b = &g->vert[3 * q->idx[e]];
                double ax = (double)a[0] - p[0], az = (double)a[2] - p[2], bx = (double)b[0] - p[0],
                       bz = (double)b[2] - p[2];
                if (bx * az - ax * bz < 0) break;
                a = b;
            }
            if (e != q->n) continue;
            t = (double)dist / ny;
            out->type = 2;
            out->poly = (int32_t)pi;
            out->cell = ci;
            out->dist = (float)t;
            out->height = (float)((double)p[1] - t);
            memcpy(out->plane, q->plane, sizeof out->plane);
        }
        if (out->poly != -1) break;
        int32_t l = c->link[2];
        if (l == LINK_NONE) break;
        if (l < 0) ci = ~l;
        else if ((uint32_t)l < c->nn) ci = kd_cell(c->node + l, p);
        else break;
    }
}

/* 0x4143c0: the entry of p's sector whose id is the floor group under p; NULL when there is none (Woody took the
 * first entry here; this exe then draws no world at all) */
const VisEntry *vis_entry(const Gel *g, const Vis *v, const float p[3], int32_t *sector, int32_t *floor)
{
    int32_t s = gel_sector_at(g, p), f = gel_floor_group(g, p, NULL);
    if (sector) *sector = s;
    if (floor) *floor = f;
    if (s < 0 || (uint32_t)s >= v->nsect) return NULL;
    const VisSector *vs = &v->sect[s];
    for (uint32_t e = 0; e < vs->nentry; e++)
        if ((int32_t)vs->entry[e].id == f) return &vs->entry[e];
    return NULL;
}

static int pair_ok(const Vis *v, int32_t a, int32_t b)
{
    return a >= 0 && b >= 0 && (uint32_t)a < v->ngroup && (uint32_t)b < v->ngroup;
}

void vis_hide(Vis *v, int32_t a, int32_t b)
{
    if (!pair_ok(v, a, b)) return;
    v->table[(size_t)a * v->ngroup + b] = v->table[(size_t)b * v->ngroup + a] = 0;
}

void vis_show(Vis *v, int32_t a, int32_t b)
{
    if (!pair_ok(v, a, b)) return;
    v->table[(size_t)a * v->ngroup + b] = v->table[(size_t)b * v->ngroup + a] = 1;
}

void vis_show_one(Vis *v, int32_t a, int32_t b)
{
    if (!pair_ok(v, a, b)) return;
    v->table[(size_t)b * v->ngroup + a] = 1;
}

/* 0x4147b0 for one viewport, then the walk of 0x40b1ff: the groups the entry's pairs name that the table lets be seen
 * from the floor group, each once, in the order of the exe's list (each new group is put at its head, so the last one
 * first). The sector of a pair is only used for the object lists (the second half of 0x4147b0). Returns the count;
 * out has room for ngroup. */
uint32_t vis_groups(const Gel *g, const Vis *v, const VisEntry *e, int32_t floor, uint32_t *out)
{
    uint32_t n = 0;
    if (!e || floor < 0 || (uint32_t)floor >= v->ngroup) return 0;
    for (uint32_t k = 0; k < e->npair; k++) {
        uint32_t gr = e->pair[2 * k + 1], j = 0;
        if (gr >= g->ngroup || !v->table[(size_t)gr * v->ngroup + (uint32_t)floor]) continue;
        while (j < n && out[j] != gr) j++;
        if (j < n) continue;
        memmove(out + 1, out, n * sizeof *out);
        out[0] = gr;
        n++;
    }
    return n;
}

uint32_t vis_sectors(const Gel *g, const Vis *v, const VisEntry *e, int32_t floor, uint32_t *out)
{
    uint32_t n = 0;
    if (!e || floor < 0 || (uint32_t)floor >= v->ngroup) return 0;
    for (uint32_t k = 0; k < e->npair; k++) {
        uint32_t s = e->pair[2 * k], gr = e->pair[2 * k + 1], j = 0;
        if (gr >= g->ngroup || s >= g->nsect || !v->table[(size_t)gr * v->ngroup + (uint32_t)floor]) continue;
        while (j < n && out[j] != s) j++;   /* a sector is walked once a frame (its stamp +4) */
        if (j == n) out[n++] = s;
    }
    return n;
}
