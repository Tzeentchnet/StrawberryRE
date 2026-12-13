/* wind.c - type 170, the blowers (docs/WIND.md). See wind.h. All in floats: the x87 at 24 bits.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <string.h>
#include "wind.h"

void wind_ctor(Wind *b, int32_t slot)
{
    memset(b, 0, sizeof *b);
    b->slot = slot;
    b->r0 = b->r1 = 300.0f;          /* 0x43960000 */
    b->len = 500.0f;                 /* 0x43fa0000 */
    b->power = b->target = 100.0f;   /* 0x42c80000 */
    b->mode = 1;
    b->radius = 40.0f;
}

void wind_start(Wind *b)
{
    part_wind_init(&b->fx, 1.5f, b->mode, b->len, b->r0, b->r1);   /* 0x3fc00000 */
}

int wind_sound(const Wind *b) { return b->mode ? 0xc : 0xd; }

int wind_msg(Wind *b, int32_t id, const int32_t *args, int nargs, int have, const float p0[3], const float p1[3])
{
    if (nargs < 4) return 0;
    if (id == 430) {   /* 0x46a45f: the marker, then the length and the radii */
        if (have) {   /* the original reads the buffer whether the marker was found or not */
            memcpy(b->pos, p0, sizeof b->pos);
            float d[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
            float n = sqrtf((d[0] * d[0] + d[1] * d[1]) + d[2] * d[2]);
            if (n > 0) {
                float k = 1.0f / n;   /* 0x4bb250 */
                d[0] = k * d[0], d[1] = k * d[1], d[2] = k * d[2];
            }
            memcpy(b->dir, d, sizeof b->dir);
        }
        b->len = (float)args[1];
        b->r0 = (float)args[2];
        b->r1 = (float)args[3];
        return 0;
    }
    b->mode = args[3] != 1;
    if (id == 431) {   /* 0x46a40a: the strength toward 100 or 0 in ms */
        b->target = args[1] == 1 ? 100.0f : 0.0f;
        b->rate = 100.0f / ((float)args[2] * 0.01f);   /* 0x4bb28c */
        if (args[1] == 1) {
            part_wind_init(&b->fx, 1.5f, b->mode, b->len, b->r0, b->r1);
            return 0;
        }
    } else if (id == 432) {   /* 0x46a39c: no strength; the leaves alone, for ms / 100 s */
        b->target = b->power = 0;
        if (args[1] == 1) {
            part_wind_init(&b->fx, (float)args[2] * 0.01f, b->mode, b->len, b->r0, b->r1);
            return 0;
        }
    } else
        return 0;
    part_wind_stop(&b->fx);   /* 0x499840, then the sound's stop 0x46a7e0 */
    return 1;
}

int wind_tick(Wind *b, float gdt, int seen, float pdt, WindOut *out)
{
    if (b->power != b->target) {
        if (b->target < 5.0f) {   /* 0x4bbdd4 */
            b->power = b->power - gdt * b->rate;
            if (b->power < 0) b->power = 0;
        } else {
            b->power = gdt * b->rate + b->power;
            if (!(b->power <= 100.0f)) b->power = 100.0f;
        }
    }
    b->radius = b->len;      /* 0x466380 */
    b->was_seen = b->seen;   /* 0x466390 */
    b->seen = (uint8_t)(seen != 0);
    if (!b->seen) return -1;   /* 0x46a7e0 */
    int r = b->was_seen ? 0 : 1;   /* 0x46a7b0 */
    part_wind_tick(&b->fx, -1.0f, pdt, b->len, b->r0, b->r1, b->pos, b->dir, out);
    return r;
}

int wind_test(const Wind *const *list, const uint8_t *attached, int n, const float pos[3], int entering, float out[3])
{
    float best = 9999999.0f;   /* 0x4be24c */
    int found = 0;
    for (int k = 0; k < n; k++) {
        const Wind *b = list[k];
        if (b->power < 50.0f || !attached[k]) continue;   /* 0x4bbdac; +0x1c = -1 */
        float dx = pos[0] - b->pos[0], dy = pos[1] - b->pos[1], dz = pos[2] - b->pos[2];
        float dist = sqrtf((dz * dz + dy * dy) + dx * dx);
        if (dist > 0) {
            float kk = 1.0f / dist;
            dx = dx * kk, dy = dy * kk, dz = dz * kk;
        }
        float proj = (dz * b->dir[2] + dy * b->dir[1]) + dx * b->dir[0];
        if (proj < 0) continue;   /* behind the source */
        float along = proj * dist;
        float fx = along * b->dir[0] + b->pos[0], fy = along * b->dir[1] + b->pos[1],
              fz = along * b->dir[2] + b->pos[2];
        float rx = fx - b->pos[0], ry = fy - b->pos[1], rz = fz - b->pos[2];
        float lc = b->len;
        if (entering) {   /* 0x4bbe10, 0x4bb258 */
            lc = lc - 300.0f;
            if (lc < 100.0f) lc = 100.0f;
        }
        float rr = (rz * rz + ry * ry) + rx * rx;
        if (rr > lc * lc) continue;   /* past the cone's end */
        float ex = fx - pos[0], ey = fy - pos[1], ez = fz - pos[2];
        float radius = (b->r1 - b->r0) * sqrtf(rr) / b->len + b->r0;
        float ee = (ez * ez + ey * ey) + ex * ex;
        if (radius * radius < ee) continue;   /* outside its radius there */
        if (dist < best) {
            best = dist;
            memcpy(out, b->dir, 3 * sizeof *out);
            found = 1;
        }
    }
    return found;
}
