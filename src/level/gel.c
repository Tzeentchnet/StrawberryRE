/* gel.c - the .gel collision/visibility mesh and the .vis sector lists (docs/FORMAT_GEL.md, loader 0x413d50, ported
 * from tools/gelparse.py; docs/FORMAT_COL_VIS_LIT.md §2, loader 0x414420, tools/colvislit.py), and the lookups the
 * world pass culls with: 0x414330 (cell), 0x414370 (sector), 0x416d90 (floor group), 0x4143c0 (the .vis entry) and
 * 0x4147b0 (the visible groups).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "level.h"
#include <math.h>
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
            vs->nentry = 0;   /* no entries: vis_free walks them */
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
 * replaces the last one, whatever its distance, and t becomes its vertical distance dist / ny. In floats, in the
 * original's order (the x87 at 24 bits) */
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
        float t = p[1] - c->bbox[2];
        for (uint32_t k = 0; k < c->np; k++) {
            uint32_t pi = c->poly[k];
            const GelPoly *q = &g->poly[pi];
            if (stamp[pi] == gen) continue;
            float ny = q->plane[1];
            if (!(ny > 1e-5f)) {   /* 0x4bbe98 */
                stamp[pi] = gen;
                continue;
            }
            float dist = ((q->plane[2] * p[2] + q->plane[1] * p[1]) + q->plane[0] * p[0]) + q->plane[3];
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
                float ax = a[0] - p[0], az = a[2] - p[2], bx = b[0] - p[0], bz = b[2] - p[2];
                if (bx * az - ax * bz < 0) break;
                a = b;
            }
            if (e != q->n) continue;
            t = dist / ny;
            out->type = 2;
            out->poly = (int32_t)pi;
            out->cell = ci;
            out->dist = t;
            out->height = p[1] - t;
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

/* ---- the ray 0x416410's world half (docs/RAY.md) ---- */

/* 0x4177f0(poly, a, d): the point where the ray a + t d meets the polygon is inside when every edge (from the last
 * vertex round) sees d on the same side: ((v[e-1] - a) x (v[e] - a)) . d <= 0 */
static int ray_in_poly(const Gel *g, const GelPoly *q, const float a[3], const float d[3])
{
    if (!q->n) return 1;
    const float *p0 = &g->vert[3 * q->idx[q->n - 1]];
    for (uint32_t e = 0; e < q->n; e++) {
        const float *p1 = &g->vert[3 * q->idx[e]];
        /* in floats, as the x87 at 24 bits rounds each operation */
        float ux = p0[0] - a[0], uy = p0[1] - a[1], uz = p0[2] - a[2];
        float vx = p1[0] - a[0], vy = p1[1] - a[1], vz = p1[2] - a[2];
        float cx = uy * vz - uz * vy, cy = uz * vx - ux * vz, cz = ux * vy - uy * vx;
        if ((cz * d[2] + cy * d[1]) + cx * d[0] > 0) return 0;
        p0 = p1;
    }
    return 1;
}

/* the faces of the cell the ray leaves by: among faces (those it heads out of, d[k >> 1] toward face k), the one
 * whose plane it meets first, as num / den (both <= 0); best -1 when none */
static void ray_exit(const GelCell *c, const float a[3], const float d[3], const int *faces, int nface, float *num,
                     float *den, int *best)
{
    int first = 1;
    for (int i = 0; i < nface; i++) {
        int k = faces[i], ax = k >> 1, flip = k & 1;
        float dk = flip ? -d[ax] : d[ax];
        if (!(dk < 0)) continue;
        float n = a[ax] - c->bbox[k];
        if (!flip) n = -n;
        if (n > 0) continue;
        if (!first && !(*num * dk > *den * n)) continue;
        *num = n, *den = dk, *best = k;
        first = 0;
    }
}

void gel_ray_world(const Gel *g, const float a[3], const float b[3], int32_t cell, uint32_t *stamp, uint32_t gen,
                   GelRay *out)
{
    memset(out, 0, sizeof *out);
    out->poly = -1;
    out->cell = -1;
    out->node = -1;
    float d[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };   /* floats throughout (the x87 at 24 bits) */
    int32_t ci = cell != -1 ? cell : gel_cell_at(g, a);
    if (ci < 0 || (uint32_t)ci >= g->ncell) return;
    out->cells[out->ncell++] = ci;
    int faces[6], nface = 0;
    for (int k = 0; k < 6; k++) {   /* the faces it heads out of, kept for every cell after (0x416605) */
        int ax = k >> 1;
        float dk = (k & 1) ? -d[ax] : d[ax];
        float n = a[ax] - g->cell[ci].bbox[k];
        if (!(k & 1)) n = -n;
        if (dk < 0 && !(n > 0)) faces[nface++] = k;
    }
    float num = 0, den = 0;
    int best = -1, res = 0, hit = -1;
    ray_exit(&g->cell[ci], a, d, faces, nface, &num, &den, &best);
    if (num < den) res = 1;   /* b is in this cell */
    if (best == -1) {   /* 0x4166b3: no way out (a = b) */
        out->type = 1;
        return;
    }
    for (;;) {
        const GelCell *c = &g->cell[ci];
        for (uint32_t k = 0; k < c->np; k++) {   /* 0x4166f5 */
            uint32_t pi = c->poly[k];
            if (pi >= g->npoly || stamp[pi] == gen) continue;
            uint32_t old = stamp[pi];
            stamp[pi] = gen;
            const GelPoly *q = &g->poly[pi];
            const float *pl = q->plane;
            float s = -(((pl[1] * a[1] + pl[2] * a[2]) + a[0] * pl[0]) + pl[3]);
            if (s > 0) continue;   /* a behind it */
            float e = (d[2] * pl[2] + d[1] * pl[1]) + d[0] * pl[0];
            if (e > 0) continue;   /* heading away */
            if (!(s > e)) continue;   /* b in front of it too */
            stamp[pi] = old;   /* past this cell's way out: tested again in the cells after */
            if (den * s > num * e + 0.1f) continue;   /* 0x4bb240 */
            stamp[pi] = gen;
            if (!ray_in_poly(g, q, a, d)) continue;
            num = s, den = e, res = 2, hit = (int32_t)pi;
        }
        if (res) break;
        int32_t l = c->link[best];
        if (l >= 0) {   /* a local subtree: down it from where the ray leaves */
            float f = num / den;
            float p[3] = { f * d[0] + a[0], f * d[1] + a[1], f * d[2] + a[2] };
            if ((uint32_t)l >= c->nn) return;
            ci = kd_cell(c->node + l, p);
        } else if (l == LINK_NONE) {   /* 0x4169c0: out of the world */
            out->cell = -1;
            return;
        } else
            ci = ~l;
        if (ci < 0 || (uint32_t)ci >= g->ncell) return;
        if (out->ncell < GEL_RAY_CELLS) out->cells[out->ncell++] = ci;
        ray_exit(&g->cell[ci], a, d, faces, nface, &num, &den, &best);   /* 0x416888: best kept when none */
        if (num < den) res = 1;
    }
    out->cell = ci;
    if (res != 2) return;   /* 0x4169ca: type 0 */
    const GelPoly *q = &g->poly[hit];
    out->type = 2;
    out->frac = num / den;
    out->poly = hit;
    memcpy(out->plane, q->plane, sizeof out->plane);
}

/* ---- the walls (docs/PLAYER_MOVE.md §9): the cells the body's band touches, and the band against one polygon ---- */

/* 0x417470: does the band [c.y - down, c.y + up] of radius r touch the cell's bbox? Out above or below; then by the
 * region of c in xz (x > xmax 8, x < xmin 4, z > zmax 2, z < zmin 1): inside, within r of the face it is beyond, or
 * within r of the corner */
static int cyl_cell(const GelCell *cl, const float c[3], float r, float up, float down)
{
    const float *b = cl->bbox;
    if ((double)up + c[1] < b[2]) return 0;
    if ((double)c[1] - down > b[3]) return 0;
    int code = c[0] > b[1] ? 8 : c[0] < b[0] ? 4 : 0;
    code |= c[2] > b[5] ? 2 : c[2] < b[4] ? 1 : 0;
    float r2 = (float)((double)r * r);
    double dx, dz;
    switch (code) {
    case 0: return 1;
    case 1: return (double)r + c[2] > b[4];
    case 2: return (double)c[2] - r < b[5];
    case 4: return (double)r + c[0] > b[0];
    case 8: return (double)c[0] - r < b[1];
    case 5: dx = (double)c[0] - b[0], dz = (double)c[2] - b[4]; break;
    case 6: dx = (double)c[0] - b[0], dz = (double)c[2] - b[5]; break;
    case 9: dx = (double)c[0] - b[1], dz = (double)c[2] - b[4]; break;
    case 10: dx = (double)c[0] - b[1], dz = (double)c[2] - b[5]; break;
    default: return 0;
    }
    return dz * dz + dx * dx < r2;
}

typedef struct {
    const Gel *g;
    const float *c;
    float r, up, down;
    uint32_t *stamp, gen;
    int32_t *out;
    uint32_t n;
} CylWalk;

/* 0x417600: a link. A local subtree (idx >= 0 in nodes) is walked whole, the <= child first; a cell ~idx is stamped,
 * and when the band touches it, listed and its six links walked */
static void cyl_flood(CylWalk *q, const GelNode *nodes, uint32_t nn, int32_t idx)
{
    while (idx >= 0) {
        if ((uint32_t)idx >= nn) return;
        cyl_flood(q, nodes, nn, nodes[idx].child[0]);
        idx = nodes[idx].child[1];
    }
    if (idx == LINK_NONE) return;
    int32_t ci = ~idx;
    if ((uint32_t)ci >= q->g->ncell || q->stamp[ci] == q->gen) return;
    q->stamp[ci] = q->gen;
    const GelCell *cl = &q->g->cell[ci];
    if (!cyl_cell(cl, q->c, q->r, q->up, q->down)) return;
    q->out[q->n++] = ci;
    for (int k = 0; k < 6; k++) {
        int32_t l = cl->link[k];
        if (l < 0) cyl_flood(q, NULL, 0, l);
        else if ((uint32_t)l < cl->nn) cyl_flood(q, cl->node + l, cl->nn - (uint32_t)l, 0);
    }
}

uint32_t gel_walk_cyl(const Gel *g, const float c[3], float r, float up, float down, int32_t cell, uint32_t *stamp,
                      uint32_t gen, int32_t *out)
{
    if (cell == -1) cell = gel_cell_at(g, c);
    if (cell < 0 || (uint32_t)cell >= g->ncell) return 0;
    CylWalk q = { g, c, r, up, down, stamp, gen, out, 0 };
    stamp[cell] = gen;
    out[q.n++] = cell;   /* the start cell is listed whatever 0x417470 says of it (0x417762 ignores the answer) */
    const GelCell *cl = &g->cell[cell];
    for (int k = 0; k < 6; k++) {
        int32_t l = cl->link[k];
        if (l < 0) cyl_flood(&q, NULL, 0, l);
        else if ((uint32_t)l < cl->nn) cyl_flood(&q, cl->node + l, cl->nn - (uint32_t)l, 0);
    }
    return q.n;
}

#define CYL_MAXV 32

/* the x87's C0 after a compare: below, or unordered */
static int cyl_lt(float a, float b)
{
    return !(a >= b);
}

/* 0x414f2f: a .gel vertex through the wall query's frame (0x414e10's last argument: x' = F0 x + F3 y + F6 z + F9 ...),
 * in its order */
void gel_frame_point(const float F[12], const float p[3], float out[3])
{
    const float x = p[0], y = p[1], z = p[2];
    out[0] = ((x * F[0] + y * F[3]) + z * F[6]) + F[9];
    out[1] = ((z * F[7] + y * F[4]) + F[1] * x) + F[10];
    out[2] = ((z * F[8] + y * F[5]) + x * F[2]) + F[11];
}

/* a crossing of the edge P -> C at t: (C - P) t + P */
static void cyl_at(const float P[3], const float C[3], float t, float out[3])
{
    for (int i = 0; i < 3; i++) out[i] = (C[i] - P[i]) * t + P[i];
}

/* One edge P -> Q of a clipped list (0x418a2a, 0x43d8cc): where the body meets it in xz, and the push from there. The
 * frustum's radius at Q sums (K + down) + Q.y in 0x4179c0, (K + Q.y) + down in 0x43d010 (obj) */
static void cyl_edge(const float P[3], const float Q[3], float r, float down, float K, int obj, int *hit, float mx[3],
                     float mn[3])
{
    float r0 = r, dr = 0;
    if (cyl_lt(Q[1], -0.01f) || cyl_lt(P[1], -0.01f)) {   /* 0x4bbe9c: the frustum below the centre */
        float base = K + down;
        r0 = ((K + down) + P[1]) * r / base;
        dr = (obj ? ((K + Q[1]) + down) * r / base : ((K + down) + Q[1]) * r / base) - r0;
    }
    float dx = Q[0] - P[0], dz = Q[2] - P[2];
    float a = (dz * dz + dx * dx) - dr * dr;
    if (!(a > 0.01f)) return;   /* 0x4bb28c */
    float b = ((P[2] * dz + P[0] * dx) - dr * r0) * 2;
    float cq = (P[2] * P[2] + P[0] * P[0]) - r0 * r0;
    float D = b * b - (cq * a) * 4.0f;
    if (cyl_lt(D, 0)) return;
    float s = sqrtf(D), a2 = a + a;
    float t1 = (-b - s) / a2, t2 = (s - b) / a2;
    if (t1 > t2) {
        float x = t1;
        t1 = t2, t2 = x;
    }
    if (t1 > 1.0f || cyl_lt(t2, 0)) return;
    if (!*hit) {
        *hit = 1;
        memset(mx, 0, 3 * sizeof(float));
        memset(mn, 0, 3 * sizeof(float));
    }
    float tm = (t2 + t1) * 0.5f;
    if (cyl_lt(tm, 0)) tm = 0;
    else if (tm > 1.0f) tm = 1.0f;
    float cx = dx * tm + P[0], cz = dz * tm + P[2];
    float cy = (Q[1] - P[1]) * tm + P[1];
    float pen;
    if (cyl_lt(cy, 0)) {   /* below the centre: the frustum's radius there, less the contact's distance */
        float x2 = tm * dx + P[0], z2 = tm * dz + P[2], base = K + down;
        float rad = (base + cy) * r / base;
        float q2 = z2 * z2 + x2 * x2;
        float d = cyl_lt(q2, 0) ? 0 : sqrtf(q2);
        pen = rad > 0.01f ? rad - d : 0;
    } else {
        float q2 = ((tm * a + b) * tm + r * r) + cq;
        pen = r - (cyl_lt(q2, 0) ? 0 : sqrtf(q2));
    }
    /* the push: away from the contact point in xz (0x418d39), not along the polygon's normal as in Woody */
    float len = sqrtf(cz * cz + cx * cx);
    if (len > 0) {
        float inv = 1.0f / len;
        cx = inv * cx;
        cz = cz * inv;
    }
    float v = -(cx * pen);
    if (cyl_lt(v, 0)) {
        if (cyl_lt(v, mn[0])) mn[0] = v;
    } else if (v > mx[0]) mx[0] = v;
    v = -(cz * pen);
    if (cyl_lt(v, 0)) {
        if (cyl_lt(v, mn[2])) mn[2] = v;
    } else if (v > mx[2]) mx[2] = v;
}

/* 0x4179c0 (a .gel polygon) and 0x43d010 (obj: an instance's press polygon in world space): the body against one
 * polygon, in floats in their order (the x87 at 24 bits). The body: centre c, a cylinder of radius r up to c.y + up,
 * and below the centre a frustum down to c.y - down whose radius falls from r to 13.75 at the bottom (0x4bbea0).
 * Returns 1 on contact, with mx / mn the largest push each way per axis; 1 with no push when c's outline is inside the
 * clipped polygon in xz */
int gel_cyl_poly(const float (*v)[3], uint32_t n, const float pl[4], const float c[3], float r, float up, float down,
                 int obj, float mx[3], float mn[3])
{
    if (n < 1 || n > CYL_MAXV) return 0;
    float dist = ((pl[2] * c[2] + pl[1] * c[1]) + c[0] * pl[0]) + pl[3];
    if (cyl_lt(dist, 0)) return 0;   /* c behind the polygon */
    float lo = dist - down * pl[1], hi = up * pl[1] + dist, mr = -r;
    if (!(lo > mr) && !(hi > mr)) return 0;
    if (!cyl_lt(lo, r) && !cyl_lt(hi, r)) return 0;
    /* clip into two lists: U, the part in [0, up] (the cylinder), and B, the part in [-down, 0] (the frustum). An edge
     * keeps its start in the list of its band, and its crossings of y = up (U), 0 (both) and -down (B) in the order
     * it meets them: the switch 0x418fac / 0x43de44 on code(prev) + 4 code(cur) - 1, code = (y < up) + (y < 0) + (y <
     * -down). A single crossing divides; two or more share the reciprocal of the edge's rise */
    float U[3 * CYL_MAXV + 3][3], B[3 * CYL_MAXV + 3][3], P[3], C[3], q[3];
    uint32_t nu = 0, nb = 0;
    const float mdown = -down;
    for (int i = 0; i < 3; i++) P[i] = v[n - 1][i] - c[i];
    int pc = cyl_lt(P[1], up) + cyl_lt(P[1], 0) + cyl_lt(P[1], mdown);
#define CYL_U(x) memcpy(U[nu++], (x), sizeof q)
#define CYL_B(x) memcpy(B[nb++], (x), sizeof q)
#define CYL_AT(t) cyl_at(P, C, (t), q)
    for (uint32_t k = 0; k < n; k++) {
        for (int i = 0; i < 3; i++) C[i] = v[k][i] - c[i];
        int cc = cyl_lt(C[1], up) + cyl_lt(C[1], 0) + cyl_lt(C[1], mdown);
        const float py = P[1], cy = C[1];
        float inv;
        switch (pc + 4 * cc - 1) {
        case 0:   /* U -> above */
            CYL_U(P), CYL_AT((up - py) / (cy - py)), CYL_U(q);
            break;
        case 1:   /* B -> above */
            CYL_B(P), inv = 1.0f / (cy - py);
            CYL_AT(-(inv * py)), CYL_B(q), CYL_U(q);
            CYL_AT((up - py) * inv), CYL_U(q);
            break;
        case 2:   /* below -> above */
            inv = 1.0f / (cy - py);
            CYL_AT((mdown - py) * inv), CYL_B(q);
            CYL_AT(-(inv * py)), CYL_B(q), CYL_U(q);
            CYL_AT((up - py) * inv), CYL_U(q);
            break;
        case 3:   /* above -> U */
            CYL_AT((py - up) / (py - cy)), CYL_U(q);
            break;
        case 4:   /* U -> U */
            CYL_U(P);
            break;
        case 5:   /* B -> U */
            CYL_B(P), CYL_AT(-(py / (cy - py))), CYL_B(q), CYL_U(q);
            break;
        case 6:   /* below -> U */
            inv = 1.0f / (cy - py);
            CYL_AT((mdown - py) * inv), CYL_B(q);
            CYL_AT(-(inv * py)), CYL_B(q), CYL_U(q);
            break;
        case 7:   /* above -> B */
            inv = 1.0f / (py - cy);
            CYL_AT((py - up) * inv), CYL_U(q);
            CYL_AT(inv * py), CYL_U(q), CYL_B(q);
            break;
        case 8:   /* U -> B */
            CYL_U(P), CYL_AT(py / (py - cy)), CYL_U(q), CYL_B(q);
            break;
        case 9:   /* B -> B */
            CYL_B(P);
            break;
        case 10:   /* below -> B */
            inv = 1.0f / (cy - py);
            CYL_AT((mdown - py) * inv), CYL_B(q);
            break;
        case 11:   /* above -> below */
            inv = 1.0f / (py - cy);
            CYL_AT((py - up) * inv), CYL_U(q);
            CYL_AT(inv * py), CYL_U(q), CYL_B(q);
            CYL_AT((py + down) * inv), CYL_B(q);
            break;
        case 12:   /* U -> below */
            CYL_U(P), inv = 1.0f / (py - cy);
            CYL_AT(inv * py), CYL_U(q), CYL_B(q);
            CYL_AT((py + down) * inv), CYL_B(q);
            break;
        case 13:   /* B -> below */
            CYL_B(P), CYL_AT((py + down) / (py - cy)), CYL_B(q);
            break;
        default:   /* above -> above, below -> below */
            break;
        }
        memcpy(P, C, sizeof P);
        pc = cc;
    }
#undef CYL_U
#undef CYL_B
#undef CYL_AT
    if (!nu && !nb) return 0;
    float K = down * 13.75f / (r - 13.75f);   /* the frustum's apex below */
    int hit = 0;
    if (nu) {
        for (uint32_t e = 0; e < nu; e++) cyl_edge(U[e ? e - 1 : nu - 1], U[e], r, down, K, obj, &hit, mx, mn);
        /* then B as 0x418e4a switches to it: from its closing edge on, one edge short of the whole ring */
        for (uint32_t e = 1; e < nb; e++)
            cyl_edge(e == 1 ? B[nb - 1] : B[e - 2], B[e - 1], r, down, K, obj, &hit, mx, mn);
    } else
        for (uint32_t e = 0; e < nb; e++) cyl_edge(B[e ? e - 1 : nb - 1], B[e], r, down, K, obj, &hit, mx, mn);
    if (hit) return 1;
    /* 0x418e93: no edge touched, but c inside U's outline in xz (or B's when U's says no) */
    for (int list = 0; list < 2; list++) {
        float (*L)[3] = list ? B : U;
        uint32_t nl = list ? nb : nu;
        if (!nl) continue;
        uint32_t le = 0, ge = 0;
        for (uint32_t e = 0; e < nl; e++) {
            const float *A = L[e ? e - 1 : nl - 1], *Q = L[e];
            float cr = Q[2] * A[0] - A[2] * Q[0];
            le += !(cr > 0);
            ge += !cyl_lt(cr, 0);
        }
        if (le == nl || ge == nl) {
            memset(mx, 0, 3 * sizeof(float));
            memset(mn, 0, 3 * sizeof(float));
            return 1;
        }
    }
    return 0;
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
