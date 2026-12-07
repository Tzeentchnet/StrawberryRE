/* plant.c - type 60, the dream plant (docs/TOOLS.md §7): its list, its start (0x46c7c0) and the arithmetic of its
 * tick (0x46ca10). The x87 code keeps its sums on the FPU stack: the port keeps them in double and rounds to float
 * where the original stores.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <string.h>

#include "plant.h"

Plant *plant_add(Plants *ps, int32_t slot)
{
    if (ps->n >= PLANT_MAX) return NULL;
    Plant *p = &ps->p[ps->n++];
    memset(p, 0, sizeof *p);
    p->slot = slot;
    p->leaf[0] = p->leaf[1] = -1;   /* the init 0x46c6c0 */
    p->scale = 1.0f;
    return p;
}

Plant *plant_of(Plants *ps, int32_t slot)
{
    for (int i = 0; i < ps->n; i++)
        if (ps->p[i].slot == slot) return &ps->p[i];
    return NULL;
}

Plant *plant_pick(Plants *ps)
{
    for (int i = 0; i < ps->n; i++)
        if (!ps->p[i].used) return &ps->p[i];
    float best = 0;   /* 0x46c767: the largest +0x190 above 0 */
    Plant *r = NULL;
    for (int i = 0; i < ps->n; i++)
        if (best < ps->p[i].age) best = ps->p[i].age, r = &ps->p[i];
    return r;
}

void plant_start(Plant *p, const float at[3], const float b[3], const float probe[3], int rev)
{
    memcpy(p->pos, at, sizeof p->pos);
    memcpy(p->probe, probe, sizeof p->probe);
    double x = b[0];
    float y = b[1], z = b[2];
    double L = sqrt(((double)z * z + (double)y * y) + x * x);
    if (L > 0) {   /* 0x46c865 */
        double k = 1.0 / L;
        x *= k;
        y = (float)(k * y);
        z = (float)(k * z);
    }
    const float ax[3][3] = { { (float)-x, -y, -z }, { -z, 0, (float)x }, { 0, 1, 0 } };
    memcpy(p->axis, ax, sizeof p->axis);
    p->scale = 0.01f;   /* 0x3c23d70a */
    p->t = 0;
    p->age = 0;
    p->state = 1;
    p->used = 1;
    p->rev = (uint8_t)(rev != 0);
}

float plant_grow(float t)
{
    double u = (double)t * 0.6666666865348816;   /* 0x4bd474 */
    double v = 1.0 - u;
    double s = cos(v * 1.5707999467849731) + sin((1.0 - v) * v * 31.415998458862305) * 0.15000000596046448;
    if (s < 0.009999999776482582) s = 0.009999999776482582;   /* 0x4bb28c */
    return (float)s;
}

float plant_hold(int outfit)
{
    return outfit == 0 ? 3.0f : outfit == 2 ? 3.5f : 5.0f;   /* 0x46ce44 */
}

uint32_t plant_mask(int outfit)
{
    return 1u << ((outfit + 2) & 31);
}

uint32_t plant_leaf_mask(int outfit)
{
    int c = outfit + 2;
    return 1u << ((c == 5 ? 1 : c) & 31);
}

void plant_leaf_rows(const float p0[3], const float p1[3], float scale, float rows[3][4])
{
    float d[3] = { (float)((double)p0[0] - p1[0]), (float)((double)p0[1] - p1[1]), (float)((double)p0[2] - p1[2]) };
    double L = sqrt(((double)d[2] * d[2] + (double)d[1] * d[1]) + (double)d[0] * d[0]);
    if (L > 0) {
        double k = 1.0 / L;
        for (int i = 0; i < 3; i++) d[i] = (float)(d[i] * k);
    }
    const float ax[3][3] = { { -d[2], 0, d[0] }, { d[0], d[1], d[2] }, { 0, 1, 0 } };
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) rows[r][c] = ax[c][r] * scale;
        rows[r][3] = p0[r];
    }
}

void plant_rows(const Plant *p, float rows[3][4])
{
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) rows[r][c] = p->axis[c][r] * p->scale;
        rows[r][3] = p->pos[r];
    }
}
