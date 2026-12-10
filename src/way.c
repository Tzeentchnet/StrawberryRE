/* way.c - the Ways and the player's query 0x46ec10 (way.h, docs/PLAYER_MOVE.md §2). The original's x87 runs at
 * 24-bit precision (Direct3D's; docs/PLAYER_MOVE.md), so each operation rounds to a float: the code is in floats,
 * in the original's order of operations.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <string.h>

#include "way.h"

int way_add(Ways *w, const float (*pt)[3], uint32_t n, uint32_t slot)
{
    if (w->n >= WAY_MAX) return -1;   /* 0x46ea85: "Trop d'instance WAY_2D" */
    Way *y = &w->way[w->n++];
    y->pt = pt;
    y->n = (int16_t)(n & 0xffff);
    y->prio = 0;   /* 0x46ea8e */
    y->slot = slot;
    return 0;
}

void way_set_prio(Ways *w, uint32_t slot, int32_t prio)
{
    for (uint32_t i = 0; i < w->n; i++)
        if (w->way[i].slot == slot) w->way[i].prio = prio;
}

/* 0x4402d0 (thiscall on the curve; pos, out, start, end, flag). Each segment's direction is normalized (its length
 * kept as a float, the inverse of sqrt(len * len)), the point projected on it: before the start the candidate is the
 * segment's first point, past the end its last, else the projection. A first point counts only when the segment
 * before ended past its end (cl), a last point only when the segment began before its start (bl), unless flag: the
 * end points of a convex bend are seen once. The nearest candidate (squared distance <= best, 1e16 at first) wins.
 * None: -1 when !flag and n > 1, else out = the first point and 0 */
int32_t poly_nearest(const float (*pt)[3], int32_t n, const float q[3], float out[3], int32_t start, int32_t end,
                     int flag)
{
    float best = 1e16f;   /* 0x5a0e1bca */
    int32_t res = -1;
    if (start < 0 || start > n - 2) start = 0;
    int32_t last = end != -1 ? end : n - 1;
    int bl = 0, cl = 0;
    for (int32_t i = start; i < last; i++) {   /* floats throughout (the x87 at 24 bits) */
        const float *a = pt[i], *b = pt[i + 1];
        float dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
        float len = sqrtf((dz * dz + dy * dy) + dx * dx);
        float inv = 1.0f / sqrtf(len * len);
        float ux = dx * inv, uy = dy * inv, uz = dz * inv;
        float t = ((q[2] - a[2]) * uz + (q[1] - a[1]) * uy) + (q[0] - a[0]) * ux;
        int skip = 0;
        float c[3];
        if (!(t > 0)) {
            if (!cl) skip = 1;
            memcpy(c, a, sizeof c);
            bl = 1, cl = 0;
        } else if (!(t < len)) {
            if (!bl) skip = 1;
            memcpy(c, b, sizeof c);
            bl = 0, cl = 1;
        } else {
            c[0] = ux * t + a[0];
            c[1] = uy * t + a[1];
            c[2] = uz * t + a[2];
            bl = cl = 0;
        }
        if (skip && !flag) continue;
        float ex = c[0] - q[0], ey = c[1] - q[1], ez = c[2] - q[2];
        float d2 = (ez * ez + ey * ey) + ex * ex;
        if (!(d2 <= best)) continue;
        best = d2;
        memcpy(out, c, 3 * sizeof *out);
        res = i;
    }
    if (res != -1) return res;
    if (!flag && n > 1) return -1;
    memcpy(out, pt[0], 3 * sizeof *out);
    return 0;
}

/* 0x440550 (thiscall on the curve; pos, out, start, end): the same in xz, without the end point rule; the candidate
 * keeps the segment's height (a projection takes its first point's). None: out = the first point and 0 */
int32_t poly_nearest_xz(const float (*pt)[3], int32_t n, const float q[3], float out[3], int32_t start, int32_t end)
{
    float best = 1e16f;
    int32_t res = -1;
    if (start < 0 || start > n - 2) start = 0;
    int32_t last = end != -1 ? end : n - 1;
    for (int32_t i = start; i < last; i++) {   /* floats throughout */
        const float *a = pt[i], *b = pt[i + 1];
        float dx = b[0] - a[0], dz = b[2] - a[2];
        float lensq = dz * dz + dx * dx;
        float l = sqrtf((dx * dx + 0.0f) + dz * dz);   /* 0x40e8a0, y = 0 */
        float ux = dx, uz = dz;
        if (l > 0) {
            float inv = 1.0f / l;
            ux = inv * dx, uz = inv * dz;
        }
        float t = (q[2] - a[2]) * uz + (q[0] - a[0]) * ux;
        float c[3];
        if (!(t > 0)) memcpy(c, a, sizeof c);
        else if (!(sqrtf(lensq) > t)) memcpy(c, b, sizeof c);
        else {
            c[0] = ux * t + a[0];
            c[1] = a[1];
            c[2] = uz * t + a[2];
        }
        float ex = c[0] - q[0], ez = c[2] - q[2];
        float d2 = ez * ez + ex * ex;
        if (!(d2 <= best)) continue;
        best = d2;
        memcpy(out, c, 3 * sizeof *out);
        res = i;
    }
    if (res != -1) return res;
    memcpy(out, pt[0], 3 * sizeof *out);
    return 0;
}

/* 0x4aa0d0: c0 = 2 P1, c1 = P2 - P0, c2 = 2 P0 - 5 P1 + 4 P2 - P3, c3 = 3 P1 - P0 - 3 P2 + P3, in floats left to
 * right (the x87 at 24 bits) */
static void catmull_coef(const float P[4][3], float c[4][3])
{
    for (int k = 0; k < 3; k++) {
        c[0][k] = P[1][k] + P[1][k];
        c[1][k] = P[2][k] - P[0][k];
        c[2][k] = (((P[0][k] + P[0][k]) - P[1][k] * 5.0f) + P[2][k] * 4.0f) - P[3][k];
        c[3][k] = ((P[1][k] * 3.0f - P[0][k]) - P[2][k] * 3.0f) + P[3][k];
    }
}

/* 0x4aa1d0(ctrl, out, n, a, b): n points of the Catmull-Rom segment between P1 and P2, t from a by (b - a) / (n - 1)
 * (summed on the x87 stack): 0.5 (c3 t^3 + c2 t^2 + c1 t + c0) */
static void catmull(const float P[4][3], float (*out)[3], int n, float a, float b)
{
    float c[4][3];
    catmull_coef(P, c);
    float step = (b - a) / (float)(n - 1);
    float t = a;
    for (int i = 0; i < n; i++, t += step) {
        float t2 = t * t, t3 = t2 * t;
        for (int k = 0; k < 3; k++) out[i][k] = (((c[3][k] * t3 + c[2][k] * t2) + c[1][k] * t) + c[0][k]) * 0.5f;
    }
}

void way_catmull(const float P[4][3], float (*out)[3], int n, float a, float b)
{
    catmull(P, out, n, a, b);
}

/* 0x4aa2a0(ctrl, out, t): one point of the same curve; here t^2 and t^3 are stored as floats first */
void way_curve_point(const float P[4][3], float t, float out[3])
{
    float c[4][3], t2 = t * t, t3 = t2 * t;
    catmull_coef(P, c);
    for (int k = 0; k < 3; k++) out[k] = (((c[3][k] * t3 + c[2][k] * t2) + c[1][k] * t) + c[0][k]) * 0.5f;
}

/* 0x46ef56: (x, 0, z) normalized, as 0x40e8a0 in floats */
static void flat_normalize(float v[3])
{
    v[1] = 0;
    float l = sqrtf(v[0] * v[0] + v[2] * v[2]);
    if (!(l > 0)) return;
    float inv = 1.0f / l;
    v[0] = inv * v[0];
    v[2] = inv * v[2];
}

/* 0x46ec10. Each Way with a curve gives its nearest point (0x4402d0 over its segments 3..n-5): the first nearer
 * Way wins, a farther one only with a higher priority and within 300 of the best; a nearer one of no higher priority
 * only when nearer by more than 300; the winner also needs 2 < k and k + 4 < n. Around the winning segment k the
 * scratch curve 0x559b54 gets 46 points: 16 Catmull-Rom samples of each of the spans k-1..k, k..k+1, k+1..k+2 (the
 * last sample of one is the first of the next). The point nearest pos in xz (0x440550) gives the height, dir and the
 * tangent */
int way_query(const Ways *w, float pos[3], float dir[3], int fwd, float point[3], float tangent[3])
{
    if (!w->n) return 0;
    float best_d = 1e11f;   /* 0x51ba43b7 */
    int32_t maxprio = -10000000, best = -1, best_k = -1;
    for (uint32_t i = 0; i < w->n; i++) {
        const Way *y = &w->way[i];
        if (!y->pt) continue;
        float c[3];
        int32_t k = poly_nearest(y->pt, y->n, pos, c, 3, y->n - 4, 0);
        if (k == -1) continue;
        float ex = c[0] - pos[0], ey = c[1] - pos[1], ez = c[2] - pos[2];
        float d = sqrtf((ez * ez + ey * ey) + ex * ex);
        float diff = fabsf(best_d - d);
        int take;
        if (d > best_d) take = y->prio > maxprio && diff < 300.0f;
        else take = y->prio > maxprio || diff > 300.0f;
        if (!take || k <= 2 || k + 4 >= y->n) continue;
        best_d = d, best = (int32_t)i, best_k = k, maxprio = y->prio;
    }
    if (best == -1) return 0;
    const Way *y = &w->way[best];
    float s[46][3];
    for (int j = 0; j < 3; j++) {
        float P[4][3], o[16][3];
        for (int m = 0; m < 4; m++) memcpy(P[m], y->pt[best_k + j - 2 + m], sizeof P[m]);
        catmull((const float (*)[3])P, o, 16, 0, 1);
        memcpy(s[15 * j], o, sizeof o);
    }
    float pt[3];
    int32_t k2 = poly_nearest_xz((const float (*)[3])s, 46, pos, pt, 0, -1);
    if (point) memcpy(point, pt, sizeof pt);
    pos[1] = pt[1];
    /* the original reads past the 46 points when the nearest is an end segment; kept inside here */
    int32_t a = fwd ? k2 + 2 : k2 - 2, b = fwd ? k2 + 1 : k2 - 1;
    if (a < 0) a = 0;
    if (a > 45) a = 45;
    if (b < 0) b = 0;
    if (b > 45) b = 45;
    for (int i = 0; i < 3; i++) dir[i] = s[a][i] - pos[i];
    if (tangent) {
        for (int i = 0; i < 3; i++) tangent[i] = s[a][i] - s[b][i];
        flat_normalize(tangent);
    }
    flat_normalize(dir);
    return 1;
}
