/* ins.c - the .ins models and instances (docs/FORMAT_INS.md; loader 0x41c700, ported from tools/insparse.py).
 * Keeps the node tree with its animation tracks, the animation table and the instances; reads past the rest, every
 * byte, so a short or long file is an error.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "level.h"
#include <math.h>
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

/* the same, kept: the points (the u32 before each is dropped) -> s->traj, NULL when n = 0 (inst+0x8c is then 0) */
static int read_trajectory(Rd *r, InsInstance *s)
{
    uint32_t n = u32(r);
    if (!n) return 0;
    if (!need(r, 16 * (uint64_t)n + 4) || !(s->traj = malloc(n * sizeof *s->traj))) return -1;
    for (uint32_t k = 0; k < n; k++) {
        u32(r);
        for (int c = 0; c < 3; c++) s->traj[k][c] = f32(r);
    }
    s->ntraj = n;
    s->traj_closed = u32(r) != 0;
    return 0;
}

void ins_free(Ins *s)
{
    if (s->model)
        for (uint32_t i = 0; i < s->nmodel; i++) {
            for (uint32_t k = 0; s->model[i].node && k < s->model[i].nnode; k++) {
                free(s->model[i].node[k].face);
                free(s->model[i].node[k].pool);
                free(s->model[i].node[k].pos_track);
                free(s->model[i].node[k].rot_track);
                for (uint32_t p = 0; p < s->model[i].node[k].npoly; p++) free(s->model[i].node[k].poly[p].idx);
                free(s->model[i].node[k].poly);
                free(s->model[i].node[k].adj);
            }
            free(s->model[i].node);
            free(s->model[i].anim);
            free(s->model[i].matref);
            for (uint32_t g = 0; s->model[i].group && g < s->model[i].ngroup; g++) free(s->model[i].group[g].tri);
            free(s->model[i].group);
            free(s->model[i].vpt);
            for (uint32_t k = 0; s->model[i].inst && k < s->model[i].ninst; k++) {
                free(s->model[i].inst[k].vol);
                free(s->model[i].inst[k].traj);
            }
            free(s->model[i].inst);
            free(s->model[i].volnode);
            free(s->model[i].press);
            free(s->model[i].marker);
            free(s->model[i].mesh);
            free(s->model[i].hull);
            free(s->model[i].pt);
        }
    free(s->model);
    free(s->camera);
    memset(s, 0, sizeof *s);
}

/* 0x41d553: a face's plane. Over the triples (v[j-1], v[j], v[j+1]) of its vertices, j = 1..n with wrap, the cross
 * product (C - B) x (C - A) with the largest length above 0.01 (0x4bb28c) gives the normal, and the plane passes
 * through that triple's C. No such triple: (1, 0, 0, 0) */
static void face_plane(const float *pt, const uint32_t *idx, uint32_t n, float out[4])
{
    const float *ba = NULL, *bb = NULL, *bc = NULL;
    double best = 0;
    for (uint32_t j = 1; j <= n && n >= 3; j++) {
        const float *A = pt + 3 * idx[j - 1], *B = pt + 3 * idx[j % n], *C = pt + 3 * idx[(j + 1) % n];
        double ux = (double)C[0] - B[0], uy = (double)C[1] - B[1], uz = (double)C[2] - B[2];
        double vx = (double)C[0] - A[0], vy = (double)C[1] - A[1], vz = (double)C[2] - A[2];
        float x = (float)(uy * vz - uz * vy), y = (float)(uz * vx - ux * vz);
        double z = ux * vy - uy * vx, len = sqrt((double)x * x + (double)y * y + z * z);
        if ((!bc || len > best) && len > 0.01f) best = len, ba = A, bb = B, bc = C;
    }
    if (!bc) {
        out[0] = 1, out[1] = out[2] = out[3] = 0;
        return;
    }
    double ux = (double)bc[0] - bb[0], uy = (double)bc[1] - bb[1], uz = (double)bc[2] - bb[2];
    double vx = (double)bc[0] - ba[0], vy = (double)bc[1] - ba[1], vz = (double)bc[2] - ba[2];
    float x = (float)(uy * vz - uz * vy), y = (float)(uz * vx - ux * vz);
    double z = ux * vy - uy * vx, len = sqrt((double)x * x + (double)y * y + z * z);
    out[0] = (float)(x / len), out[1] = (float)(y / len), out[2] = (float)(z / len);
    out[3] = (float)-((double)out[0] * bc[0] + (double)out[1] * bc[1] + (double)out[2] * bc[2]);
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
    uint32_t nmarker = m->nmarker = u32(r);   /* markers (S+0x4c) */
    if (r->bad || nmarker > (r->n - r->o) / 4) return "bad marker list";
    if (!(m->marker = malloc((nmarker ? nmarker : 1) * sizeof *m->marker))) return "out of memory";
    for (uint32_t i = 0; i < nmarker; i++) m->marker[i] = u32(r);
    m->nlight = skip_list(r);                 /* lights (S+0x24) */
    uint32_t nvol = m->nvol = u32(r);
    if (r->bad || nvol > (r->n - r->o) / 4) return "bad volume list";
    if (!(m->volnode = malloc((nvol ? nvol : 1) * sizeof *m->volnode))) return "out of memory";
    for (uint32_t i = 0; i < nvol; i++) m->volnode[i] = u32(r);
    uint32_t nhull = m->nhull = u32(r);
    if (r->bad || nhull > (r->n - r->o) / 4) return "bad hull list";
    if (!(m->hull = malloc((nhull ? nhull : 1) * sizeof *m->hull))) return "out of memory";
    for (uint32_t i = 0; i < nhull; i++) m->hull[i] = u32(r);   /* S+0x38 */
    skip_list(r);                             /* helpers */
    uint32_t npress = u32(r), ncol = u32(r);
    if (r->bad || npress > (r->n - r->o) / 4) return "bad press list";
    m->npress = npress;
    m->ncol = ncol;
    if (!(m->press = malloc((npress ? npress : 1) * sizeof *m->press))) return "out of memory";
    for (uint32_t i = 0; i < npress; i++) m->press[i] = u32(r);   /* S+0x58 */
    uint32_t nmesh = m->nmesh = u32(r);       /* mesh nodes (S+0x2c, S+0x30) */
    if (r->bad || nmesh > (r->n - r->o) / 4) return "bad mesh list";
    if (!(m->mesh = malloc((nmesh ? nmesh : 1) * sizeof *m->mesh))) return "out of memory";
    for (uint32_t i = 0; i < nmesh; i++) m->mesh[i] = u32(r);
    if (r->bad) return "truncated model header";

    m->nnode = B - 1;
    m->node = calloc(B, sizeof *m->node);
    uint32_t *np = realloc(*npolys, B * sizeof *np);
    if (np) *npolys = np;   /* the old block is gone: the caller frees this one */
    if (!m->node || !np) return "out of memory";
    for (uint32_t k = 0; k < m->nnode && !r->bad; k++) {
        InsNode *n = &m->node[k];
        n->id = u32(r);
        n->flags = u32(r);
        n->head0 = u32(r);                    /* head */
        n->head1 = u32(r);
        n->head2 = u32(r);
        n->head3 = u32(r);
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
    for (uint32_t k = 0; k < m->nnode; k++) {   /* N+0x1c: its N+0xc and its ancestors' (read in the original) */
        uint32_t mask = 0, guard = 0;
        for (int32_t j = (int32_t)k + 1; j >= 1 && (uint32_t)j <= m->nnode && guard++ <= m->nnode;
             j = m->node[j - 1].parent)
            mask |= m->node[j - 1].head2;
        m->node[k].mask = mask;
    }
    for (uint32_t k = 0; k < m->nnode; k++) {   /* N+0x20: N+0x10 of the node and of its ancestors, ORed, 1 for none
                                                 * (traced on Level_02's boxes: 1, 0x100000 and its children's) */
        uint32_t g = 0, guard = 0;
        for (int32_t j = (int32_t)k + 1; j >= 1 && (uint32_t)j <= m->nnode && guard++ <= m->nnode;
             j = m->node[j - 1].parent)
            g |= m->node[j - 1].head3;
        m->node[k].group = g ? g : 1;
    }

    /* "optimisation/shadow mesh" lists (0x41d031): u32 node, u32 n, n x u32, kept at the node's N+0x8c */
    uint32_t nextra = nhull + (nhull || nmesh || npress ? 1 : 0);
    for (uint32_t i = 0; i < nextra && !r->bad; i++) {
        uint32_t id = u32(r), n = u32(r);
        if (r->bad || !need(r, 4 * (uint64_t)n)) break;
        if (id >= 1 && id <= m->nnode && !m->node[id - 1].adj && n) {
            InsNode *nd = &m->node[id - 1];
            if (!(nd->adj = malloc(4 * (size_t)n))) return "out of memory";
            memcpy(nd->adj, r->p + r->o, 4 * (size_t)n);
            nd->nadj = n;
        }
        r->o += 4 * (size_t)n;
    }
    for (uint32_t i = 0; i < nhull; i++)
        if (m->hull[i] < 1 || m->hull[i] > m->nnode) return "bad hull node";
        else m->node[m->hull[i] - 1].is_hull = 1;
    uint32_t npt = u32(r), first = 0;         /* points: positions, then normals and colours */
    size_t pt_at = r->o;                      /* the kept UV groups' points are read back from here */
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
    /* the volume and press nodes' faces need the points, made relative to their node's pivot (0x41d306); the press
     * nodes keep them (S+0x1c) and their radius, the largest |point| (N+0x5c, 0x41d385) */
    for (uint32_t i = 0; i < nvol; i++)
        if (m->volnode[i] < 1 || m->volnode[i] > m->nnode) return "bad volume node";
    for (uint32_t i = 0; i < npress; i++)
        if (m->press[i] < 1 || m->press[i] > m->nnode) return "bad press node";
    for (uint32_t i = 0; i < nmarker; i++)
        if (m->marker[i] < 1 || m->marker[i] > m->nnode) return "bad marker node";
    for (uint32_t k = 0, o = 0; k < m->nnode; o += m->node[k].npoints, k++) m->node[k].first_pt = o;
    /* N+0x60: the mean of the node's points less its pivot, summed in floats in order (0x41d3a6) and divided by
     * their count (0x41d3ef); 0 for a node without points */
    if (need(r, 12 * (uint64_t)npt))
        for (uint32_t k = 0; k < m->nnode; k++) {
            InsNode *n = &m->node[k];
            float sum[3] = { 0, 0, 0 };
            for (uint32_t q = n->first_pt; q < n->first_pt + n->npoints && q < npt; q++)
                for (int c = 0; c < 3; c++) {
                    float f;
                    memcpy(&f, r->p + r->o + 12 * (size_t)q + 4 * c, 4);
                    sum[c] = sum[c] + (f - n->pivot[c]);
                }
            if (n->npoints)
                for (int c = 0; c < 3; c++) n->center[c] = sum[c] / (float)n->npoints;
        }
    float *pt = NULL;
    if (nvol || npress || nmarker || nhull) {
        if (!need(r, 12 * (uint64_t)npt) || !(pt = malloc(12 * ((size_t)npt + 1)))) return "out of memory";
        memcpy(pt, r->p + r->o, 12 * (size_t)npt);
        for (uint32_t k = 0, o = 0; k < m->nnode; o += m->node[k].npoints, k++)
            for (uint32_t q = o; q < o + m->node[k].npoints && q < npt; q++) {
                for (int c = 0; c < 3; c++) pt[3 * q + c] -= m->node[k].pivot[c];
                const float *v = pt + 3 * q;
                float len = (float)sqrt((double)v[2] * v[2] + (double)v[1] * v[1] + (double)v[0] * v[0]);
                if (len > m->node[k].radius) m->node[k].radius = len;
            }
        if (npress || nmarker || nhull) m->pt = (float (*)[3])pt, m->npt = npt;
    }
    for (uint32_t i = 0; i < npress; i++) m->node[m->press[i] - 1].is_press = 1;
    skip(r, 36 * (uint64_t)npt);
    u32(r);                                   /* polygons */
    u32(r);                                   /* their indices */
    for (uint32_t k = 0; k < m->nnode && !r->bad; k++) {
        InsNode *n = &m->node[k];
        if (n->flags & 0x70) continue;
        int vol = (n->flags & 0xff) == 8 && pt, press = (n->is_press || n->is_hull) && pt;
        if ((vol && np[k] && !(n->face = calloc(np[k], sizeof *n->face))) ||
            (press && np[k] && !(n->poly = calloc(np[k], sizeof *n->poly)))) {
            if (!m->pt) free(pt);
            return "out of memory";
        }
        for (uint32_t p = 0; p < np[k] && !r->bad; p++) {
            u32(r);                           /* material */
            u32(r);                           /* flags */
            uint32_t nv = u32(r);
            if (!need(r, 4 * (uint64_t)nv)) break;
            uint32_t *ix = (vol || press) && nv ? malloc(4 * (size_t)nv) : NULL;
            if (ix) {
                uint32_t ok = 1;
                memcpy(ix, r->p + r->o, 4 * (size_t)nv);
                for (uint32_t e = 0; e < nv; e++) ok &= ix[e] < npt;
                if (ok && vol) face_plane(pt, ix, nv, n->face[n->nface++]);
                if (ok && press) {   /* the record N+0x40: plane +8, u16 indices +0x18 (press and hull nodes) */
                    InsPoly *q = &n->poly[n->npoly++];
                    face_plane(pt, ix, nv, q->plane);
                    q->n = nv;
                    q->idx = ix;
                    ix = NULL;
                }
                free(ix);
            }
            r->o += 4 * (size_t)nv;
        }
    }
    if (!m->pt) free(pt);
    uint32_t ngroups = u32(r);                /* UV triangle groups */
    skip(r, 12);
    if (ngroups > (r->n - r->o) / 16 || !(m->matref = malloc(4 * (size_t)(ngroups ? ngroups : 1))))
        return "bad group count";
    if (!(m->group = calloc(ngroups ? ngroups : 1, sizeof *m->group))) return "out of memory";
    for (uint32_t g = 0; g < ngroups && !r->bad; g++) {
        uint32_t mat = u32(r), k = 0;         /* material (bit 31: none), then field4, keep */
        uint32_t f4 = u32(r), keep = u32(r), nt = u32(r);
        if (keep && nt && need(r, 36 * (uint64_t)nt)) {   /* the .hsm option keeps it (0x41eab0): u16 corners */
            InsGroup *q = &m->group[m->ngroup];
            if (!(q->tri = malloc(sizeof *q->tri * (size_t)nt))) return "out of memory";
            for (uint32_t t = 0; t < nt; t++)
                for (int c = 0; c < 3; c++) {
                    uint32_t ix;
                    memcpy(&ix, r->p + r->o + 36 * (size_t)t + 4 * c, 4);
                    q->tri[t][c] = (uint16_t)ix;
                }
            q->material = mat, q->mask = f4, q->ntri = nt;
            m->ngroup++;
        }
        skip(r, 36 * (uint64_t)nt);
        while (k < m->nmatref && m->matref[k] != mat) k++;   /* first appearance (the stamp material+0x134) */
        if (!(mat & 0x80000000u) && k == m->nmatref) m->matref[m->nmatref++] = mat;
    }
    if (r->bad) return "truncated geometry";
    if (m->ngroup) {   /* the points a kept group reads (0x4891d0): position less the pivot, colour */
        if (!(m->vpt = malloc(sizeof *m->vpt * ((size_t)npt + 1)))) return "out of memory";
        m->nvpt = npt;
        for (uint32_t k = 0, o = 0; k < m->nnode; o += m->node[k].npoints, k++)
            for (uint32_t q = o; q < o + m->node[k].npoints && q < npt; q++)
                for (int c = 0; c < 3; c++) {
                    float f, col;
                    memcpy(&f, r->p + pt_at + 12 * (size_t)q + 4 * c, 4);
                    memcpy(&col, r->p + pt_at + 24 * (size_t)npt + 12 * (size_t)q + 4 * c, 4);
                    m->vpt[q][c] = f - m->node[k].pivot[c];
                    m->vpt[q][3 + c] = col;
                }
    }

    m->ninst = u32(r);
    if (r->bad || m->ninst > (r->n - r->o) / 48) return "bad instance count";
    m->inst = calloc(m->ninst ? m->ninst : 1, sizeof *m->inst);
    if (!m->inst) return "out of memory";
    for (uint32_t i = 0; i < m->ninst && !r->bad; i++) {
        InsInstance *s = &m->inst[i];
        u32(r);                               /* unk0 */
        if (read_trajectory(r, s)) return "bad trajectory";
        for (int k = 0; k < 3; k++) s->pos[k] = f32(r);
        for (int k = 0; k < 4; k++) s->quat[k] = f32(r);
        for (int k = 0; k < 3; k++) s->scale[k] = f32(r);
        s->id = u32(r) & 0x0fffffffu;
        if (nvol || ncol) {                   /* volume ids, then collision ids (inst+0x84) */
            uint64_t nid = (uint64_t)nvol + ncol;
            if (!need(r, 4 * nid) || !(s->vol = malloc(4 * (size_t)nid))) return "bad volume ids";
            for (uint32_t k = 0; k < nid; k++) s->vol[k] = u32(r);
        }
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
    if (r.bad || s->ncamera > size / 16) {
        why = "bad camera count";
        goto out;
    }
    s->camera = calloc(s->ncamera ? s->ncamera : 1, sizeof *s->camera);
    if (!s->camera) {
        why = "out of memory";
        goto out;
    }
    for (uint32_t i = 0; i < s->ncamera && !r.bad; i++) {
        for (int k = 0; k < 3; k++) s->camera[i].pos[k] = f32(&r);   /* position, id */
        s->camera[i].id = u32(&r);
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
