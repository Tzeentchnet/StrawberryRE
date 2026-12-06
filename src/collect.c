/* collect.c - what the player picks up (ROADMAP Phase 5, docs/COLLECT.md): the seeds (type 20) and the energy
 * pickups (types 21 and 23). The caller (src/view.c) detaches, hides and shows the objects.
 * Not ported: the seeds' sparkles (0x495090, 0x495270) and pickup burst (0x4954f0), the sounds, the seeds she drops
 * when hurt (0x465540 and their flight 0x465830 / 0x465dd0), the reset list (0x456790).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "collect.h"

void collect_made(Collect *c)
{
    c->made++;
    c->count = 0;
    c->seq = 0;
    c->last = -10.0f;   /* 0xc1200000 */
}

int collect_take(Collect *c, int32_t slot, float retake, float now)
{
    if (!(retake <= 4.5f)) return 0;   /* 0x4bd3c4 */
    if (c->count < COLLECT_MAX) c->list[c->count] = slot;
    c->count++;
    if (++c->seq >= 7) c->seq = 0;
    c->last = now;
    return 1;
}

int energy_take(float *clock, float *gauge)
{
    if (*clock > 0) return 0;
    *gauge += 1.0f;
    if (*gauge > 1.0f) *gauge = 1.0f;
    *clock = 4.0f;
    return 1;
}

int energy_tick(float *clock, float dt, float dist2)
{
    if (!(*clock > 0)) return 0;
    *clock -= dt;
    if (*clock > 0) return 0;
    if (dist2 < 16900.0f) {   /* 0x4bdbd4: 130 squared */
        *clock = dt;
        return 0;
    }
    *clock = 0;
    return 1;
}
