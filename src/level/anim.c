/* anim.c - the .ins node animation of the instances (ROADMAP Phase 5): the key samplers 0x43ec80 / 0x43f1d0, the pose
 * walk 0x43e1c0, the skin palette the .hsm packs draw with, the PlayAnim messages of the instance handler 0x43a7d0
 * (ids 1..5, 7, 8) and the clock of 0x443xxx. The base class is Woody's (WoodyRE docs/INSTANCE.md §1, src/instance.c);
 * what differs in Strawberry is marked. Also the .mb2 names, which the walk tests ('~' and 0xa4 nodes).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "level.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- .mb2 (FORMAT_MB2.md): 'BNAM' size, u32 count, count x {u32 n, n bytes} ---- */
void mb2_free(Mb2 *m)
{
    free(m->name);
    free(m->data);
    memset(m, 0, sizeof *m);
}

int mb2_load(const wchar_t *path, Mb2 *m, char *err, size_t errn)
{
    memset(m, 0, sizeof *m);
    size_t size, o = 12;
    unsigned char *d = level_read_file(path, &size, err, errn);
    if (!d) return -1;
    uint32_t n = 0;
    if (size >= 12) memcpy(&n, d + 8, 4);
    if (size < 12 || memcmp(d, "BNAM", 4) || n > size / 4 || !(m->name = calloc(n ? n : 1, sizeof *m->name))) {
        free(d);
        snprintf(err, errn, "not a .mb2 file");
        return -1;
    }
    for (uint32_t i = 0; i < n; i++) {
        uint32_t k;
        if (o + 4 > size) break;
        memcpy(&k, d + o, 4);
        o += 4;
        if (!k || k > size - o || d[o + k - 1]) break;   /* NUL counted in n */
        m->name[i] = (const char *)d + o;
        o += k;
        m->n = i + 1;
    }
    m->data = d;
    if (m->n != n) {
        mb2_free(m);
        snprintf(err, errn, "truncated .mb2");
        return -1;
    }
    return 0;
}

/* ---- the samplers ---- */
/* the key pair around frame t as both samplers pick it: the first key at or after t, and the one before (none before
 * the first: both the first; none at or after: both the last); u = the fraction between them, 0 when their times are
 * equal. The original narrows the search by halves first (more than 10 keys), which finds the same key */
static uint32_t key_pair(const float *k, uint32_t stride, uint32_t n, float t, uint32_t *a, float *u)
{
    uint32_t i = 0;
    while (i < n && k[i * stride] < t) i++;
    if (i == n) i = *a = n - 1;
    else *a = i ? i - 1 : 0;
    float d = k[i * stride] - k[*a * stride];
    *u = d != 0 ? (t - k[*a * stride]) / d : 0;
    return i;
}

static int sample_pos(const InsNode *n, int anim, float t, float out[3])   /* 0x43ec80 */
{
    if (!n->pos || !n->pos_track || !n->pos_track[anim].count) return 0;
    const float *k = n->pos + 4 * (size_t)n->pos_track[anim].off;
    uint32_t a;
    float u;
    uint32_t b = key_pair(k, 4, n->pos_track[anim].count, t, &a, &u);
    for (int c = 0; c < 3; c++) out[c] = (1 - u) * k[4 * a + 1 + c] + u * k[4 * b + 1 + c];
    return 1;
}

/* 0x43f1d0 (the same as the mocap 0x4214c0, FORMAT_ANI.md §3.2): a lerp when the keys are within 0.999 of each other
 * (or of each other's negation), else a slerp on the shorter arc. The original samples its 12-byte packed form of the
 * keys (0x43f8e0: 24-bit magnitudes); this takes the file's floats */
static int sample_rot(const InsNode *n, int anim, float t, float q[4])
{
    if (!n->rot || !n->rot_track || !n->rot_track[anim].count) return 0;
    const float *k = n->rot + 5 * (size_t)n->rot_track[anim].off;
    uint32_t a;
    float u;
    uint32_t b = key_pair(k, 5, n->rot_track[anim].count, t, &a, &u);
    const float *q0 = k + 5 * a + 1, *q1 = k + 5 * b + 1;
    if (a == b) {
        memcpy(q, q0, 16);
        return 1;
    }
    float d = q0[0] * q1[0] + q0[1] * q1[1] + q0[2] * q1[2] + q0[3] * q1[3], s1 = 1;
    if (d > 0.999f || d < -0.999f) {
        s1 = d > 0 ? 1.0f : -1.0f;
        for (int c = 0; c < 4; c++) q[c] = (1 - u) * q0[c] + s1 * u * q1[c];
        return 1;
    }
    float dm = 0, dp = 0;
    for (int c = 0; c < 4; c++) dm += (q0[c] - q1[c]) * (q0[c] - q1[c]), dp += (q0[c] + q1[c]) * (q0[c] + q1[c]);
    if (dm > dp) s1 = -1, d = -d;
    float s = sqrtf(fabsf(1 - d * d)), th = atan2f(s, d);
    float k0 = s != 0 ? sinf((1 - u) * th) / s : 1 - u, k1 = s != 0 ? sinf(u * th) / s : u;   /* s = 0: port guard */
    for (int c = 0; c < 4; c++) q[c] = k0 * q0[c] + s1 * k1 * q1[c];
    return 1;
}

/* 0x43edb0, nodes with N+4 bit 0x800: when the keys around t are less than 25 frames apart and their positions more
 * than 200 units apart (a cut), the pose is taken at the later key's time instead of between them */
static float cut_time(const InsNode *n, int anim, float t)
{
    if (!n->pos || !n->pos_track || !n->pos_track[anim].count) return t;
    const float *k = n->pos + 4 * (size_t)n->pos_track[anim].off;
    uint32_t a;
    float u, p0[3], p1[3];
    uint32_t b = key_pair(k, 4, n->pos_track[anim].count, t, &a, &u);
    if ((int)(k[4 * b] - k[4 * a]) >= 25) return t;
    sample_pos(n, anim, k[4 * b], p1);
    sample_pos(n, anim, k[4 * a], p0);
    float dd = 0;
    for (int c = 0; c < 3; c++) dd += (p1[c] - p0[c]) * (p1[c] - p0[c]);
    return dd > 40000.0f ? k[4 * b] : t;
}

/* ---- the pose walk 0x43e1c0 ---- */
static void mat_mul(const Mat34 *a, const Mat34 *b, Mat34 *o)   /* o = a . b, column vectors */
{
    Mat34 r;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 4; j++)
            r.m[i][j] = a->m[i][0] * b->m[0][j] + a->m[i][1] * b->m[1][j] + a->m[i][2] * b->m[2][j];
        r.m[i][3] += a->m[i][3];
    }
    *o = r;
}

typedef struct {
    const InsModel *m;
    const Mb2 *names;
    int anim;
    float frame;
    Mat34 *out;
} Walk;

static char name0(const Walk *w, const InsNode *n)
{
    return w->names && n->id < w->names->n && w->names->name[n->id] ? w->names->name[n->id][0] : 0;
}

/* Every node gets a matrix: '~' nodes, kind 0x80 subtrees and nodes the walk does not reach keep their parent's (the
 * original leaves them unwritten; no .hsm palette names one). Per node, in the engine's row-vector terms: R from the
 * rotation key (x, y, z negated, 0x43e3fb), t from the position key, or else, for a node whose name does not start
 * with 0xa4, its tail minus the tail of its nearest ancestor not named '~'; no key and no such ancestor: the parent's
 * matrix; then local x parent. In column terms that is parent . local with local = (R(-x, -y, -z, w), t). */
static void walk(Walk *w, int32_t i, const Mat34 *parent, int depth)
{
    const InsModel *m = w->m;
    for (uint32_t guard = 0; i >= 1 && (uint32_t)i <= m->nnode && guard <= m->nnode; guard++) {
        const InsNode *n = &m->node[i - 1];
        Mat34 *o = &w->out[i];
        *o = *parent;
        if (name0(w, n) == '~') {
            if (depth < 256) walk(w, n->first_child, parent, depth + 1);
        } else if (!(n->flags & 0x80)) {
            float t = w->frame, q[4], p[3] = { 0, 0, 0 };
            if (w->anim >= 0 && (uint32_t)w->anim < m->nanim) {
                if ((n->head0 & 0x800) == 0x800) t = cut_time(n, w->anim, t);
            }
            int hr = w->anim >= 0 && (uint32_t)w->anim < m->nanim && sample_rot(n, w->anim, t, q);
            int hp = w->anim >= 0 && (uint32_t)w->anim < m->nanim && sample_pos(n, w->anim, t, p);
            if (!hp && (unsigned char)name0(w, n) != 0xa4) {
                int32_t j = n->parent;
                while (j >= 1 && (uint32_t)j <= m->nnode && name0(w, &m->node[j - 1]) == '~') j = m->node[j - 1].parent;
                if (j >= 1 && (uint32_t)j <= m->nnode) {
                    for (int c = 0; c < 3; c++) p[c] = n->tail[c] - m->node[j - 1].tail[c];
                    hp = 1;
                }
            }
            if (hr || hp) {
                Mat34 l;
                memset(&l, 0, sizeof l);
                if (hr) {
                    float x = -q[0], y = -q[1], z = -q[2], qw = q[3], nn = x * x + y * y + z * z + qw * qw;
                    float s = nn != 0 ? 2.0f / nn : 1.0f;   /* 0x43e42f: a zero quaternion counts as 1 */
                    l.m[0][0] = 1 - s * (y * y + z * z), l.m[0][1] = s * (x * y - z * qw), l.m[0][2] = s * (x * z + y * qw);
                    l.m[1][0] = s * (x * y + z * qw), l.m[1][1] = 1 - s * (x * x + z * z), l.m[1][2] = s * (y * z - x * qw);
                    l.m[2][0] = s * (x * z - y * qw), l.m[2][1] = s * (y * z + x * qw), l.m[2][2] = 1 - s * (x * x + y * y);
                } else
                    l.m[0][0] = l.m[1][1] = l.m[2][2] = 1;
                l.m[0][3] = p[0], l.m[1][3] = p[1], l.m[2][3] = p[2];
                mat_mul(parent, &l, o);
            }
            if (depth < 256) walk(w, n->first_child, o, depth + 1);
        }
        i = n->next_sibling;
    }
}

void ins_pose(const InsModel *m, const Mb2 *names, int anim, float frame, const Mat34 *base, Mat34 *out)
{
    Walk w = { m, names, anim, frame, out };
    for (uint32_t i = 0; i <= m->nnode; i++) out[i] = *base;
    walk(&w, (int32_t)m->first_top, base, 0);
}

/* the palette matrix of node k: its posed matrix times translate(-tail), checked against the original's uploads of
 * c17.. (tools/skincmp.py: equal to 0.001 on Level_02's ship, where the other candidates are hundreds of units off) */
void ins_skin(const InsModel *m, const Mat34 *pose, uint32_t node, float rows[3][4])
{
    const Mat34 *p = &pose[node <= m->nnode ? node : 0];
    const float *tl = node >= 1 && node <= m->nnode ? m->node[node - 1].tail : (const float[3]){ 0, 0, 0 };
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) rows[r][c] = p->m[r][c];
        rows[r][3] = p->m[r][3] - (p->m[r][0] * tl[0] + p->m[r][1] * tl[1] + p->m[r][2] * tl[2]);
    }
}

/* ---- the clock and the PlayAnim messages ---- */
float anim_len(const InsAnimState *s, const InsModel *m, int a)   /* GetAnimDuration 0x435920: seconds */
{
    if (a >= 1000)   /* the .ani clip's duration */
        return s->ani && (uint32_t)(a - 1000) < s->ani->nclip ? s->ani->clip[a - 1000].duration : 0.0f;
    return a >= 0 && (uint32_t)a < m->nanim ? (float)m->anim[a].duration * (1.0f / 4096.0f) : 0.0f;
}

int anim_valid(const InsAnimState *s, const InsModel *m, int a)
{
    if (a >= -1 && a < (int)m->nanim) return 1;
    return s->ani && a >= 1000 && (uint32_t)(a - 1000) < s->ani->nclip;
}

/* The blender's weight 0x441f70: 1 - +0x10 / +0xc while +0x10 is above 0. The clock 0x4438a0 counts +0x10 down by
 * the frame's dt before it poses (0x441e90, blend_count), so the frame that starts a blend already poses at
 * dt / +0xc. The .ins walk 0x43e1c0 also goes through 0x441f70; the objects with a blender play mocap clips only */

void anim_pose(const InsAnimState *s, const InsModel *m, const Mb2 *names, int anim, float frame, const Mat34 *base,
               Mat34 *out)
{
    if (anim >= 1000) {
        float w = 1;
        if (s->blend && s->blend->left > 0) w = 1.0f - s->blend->left / s->blend->dur;   /* 0x4bb250 */
        ani_pose_blend(s->ani, s->bind, m, names, anim - 1000, frame, s->blend, w < 1 ? w : 1, base, out);
    } else
        ins_pose(m, names, anim, frame, base, out);
}

static void set_speed(InsAnimState *s, float v) { s->speed = s->base_speed = v; }   /* 0x434930 */

void anim_play(InsAnimState *s, const InsModel *m, float now, float speed, int32_t a, int32_t q1, int32_t q2,
               int32_t q3)
{
    s->start = now;   /* the clock's time +0x20 */
    s->slot[0] = anim_valid(s, m, a) ? a : 0;
    s->slot[1] = anim_valid(s, m, q1) ? q1 : 0;
    s->slot[2] = anim_valid(s, m, q2) ? q2 : 0;
    s->slot[3] = anim_valid(s, m, q3) ? q3 : 0;
    set_speed(s, speed);
}

float anim_pass_len(const InsAnimState *s, const InsModel *m, int32_t a)
{
    return anim_valid(s, m, a) ? anim_len(s, m, a) / s->speed : -1.0f;
}

void anim_state_init(InsAnimState *s)
{
    memset(s, 0, sizeof *s);
    s->slot[1] = s->slot[2] = s->slot[3] = -1;
    s->loops = -1;   /* 0x434860 */
    s->ev_frame = -1;   /* 0x4346a0 */
}

/* the instance message handler 0x43a7d0, cases 1..5, 7 and 8 (Woody's 1..5, 12, 13). arg[0] is the instance, then
 * anim, flag (1 forward, 0 backward), duration in 1/100 s, offset in 1/1000. Mocap ids (1000 + clip) need an .ani on
 * the instance; the scripts send none (they go through type 190, FORMAT_ANI.md §8). Returns 1 when the message waits
 * (7/8 while an animation runs to its end) */
int anim_msg(InsAnimState *s, const InsModel *m, uint32_t id, const uint32_t *arg, uint32_t nargs, float now)
{
    int a = nargs > 1 ? (int)arg[1] : 0, flag = nargs > 2 ? (int)arg[2] : 0, dur = nargs > 3 ? (int)arg[3] : 0;
    int off = nargs > 4 ? (int)arg[4] : 0;
    if (id == 5) {
        set_speed(s, 0);
        return 0;
    }
    if (id == 7 || id == 8) {
        if (!s->ended) return 1;   /* 0x43ab4c: +0xc0 == 0, offer again */
        id -= 4;
    }
    if (id < 1 || id > 4) return 0;
    if (a < 0 || !anim_valid(s, m, a)) return 0;   /* "L'anim %d n'existe pas dans cet objet..." */
    float L = anim_len(s, m, a);
    switch (id) {
    case 1:   /* a still frame at flag/1000 of the NEW animation (Woody took the old one's length) */
        s->slot[0] = a, s->slot[1] = s->slot[2] = s->slot[3] = -1;
        set_speed(s, 0);
        s->pos = L * (float)flag * 0.001f;
        s->ended = 0;
        return 0;   /* the root motion 0x4373e0 that follows (instances without +8 bit 0x20) is not ported */
    case 2:   /* once, from off/1000 of the way */
        if (dur == 0) return 0;
        s->slot[0] = a;
        set_speed(s, L / ((float)dur * 0.01f));
        s->start = now - (float)off * 0.001f * (float)dur * 0.01f;
        if (!flag) set_speed(s, -s->speed);
        s->slot[1] = s->slot[2] = s->slot[3] = -1;
        s->ended = 0;
        return 0;
    case 3:   /* once; sent again with the other direction while it runs, it turns back from the current pose */
        if (dur <= 10) {   /* to the end (flag 1) or the start, at once; slot 0 unchanged */
            set_speed(s, 0);
            s->pos = flag ? anim_len(s, m, s->slot[0]) : 0;
            return 0;
        }
        if (s->slot[0] == a && s->speed != 0) {
            float v = L / ((float)dur * 0.01f);
            if (s->speed > 0) {
                if (flag) return 0;
                float p = (now - s->start) / (L / s->speed);
                p = 1 - (p - floorf(p));
                set_speed(s, v);
                s->start = now - (L / v) * p;
                set_speed(s, -v);
            } else {
                if (flag != 1) return 0;
                float p = (now - s->start) / -(L / s->speed);
                p -= floorf(p);
                set_speed(s, v);
                s->start = now - (L / v) * (1 - p);
            }
            return 0;
        }
        s->slot[0] = a;
        set_speed(s, L / ((float)dur * 0.01f));
        s->start = now;
        if (!flag) set_speed(s, -s->speed);
        s->slot[1] = s->slot[2] = s->slot[3] = -1;
        s->ended = 0;
        return 0;
    default:  /* 4: loop */
        if (dur == 0) return 0;
        s->slot[0] = s->slot[1] = s->slot[2] = s->slot[3] = a;
        set_speed(s, L / ((float)dur * 0.01f));
        s->start = now;
        if (!flag) set_speed(s, -s->speed);
        s->ended = 0;
        return 0;
    }
}

/* the clock (0x443xxx, Woody's 0x43eee0): the animation and frame to pose at now. A one-shot stops on its last (or,
 * backward, first) frame; a loop moves on to the next slot without losing time */
/* 0x441e90's first half, from the clock after the phase: when the animation changed since the last count, the first
 * table entry that matches (from = the last or -1, to = the new one or -1) starts a blend (0x442390); with keep 0,
 * 0x435ce0 sets +0xcc = now - L / +0xc4 x +0x08, so the new clip goes on at the old one's phase (next frame). Then
 * +0x04 = the animation and +0x08 = the phase. Its second half counts +0x10 down by dt (the weight, anim_pose) */
static void blend_count(InsAnimState *s, const InsModel *m, AniBlend *b, float now, float dt, float phase)
{
    int32_t cur = s->slot[0];
    if (b->last != cur && b->last >= 0 && b->autos)
        for (uint32_t i = 0; i < b->nauto; i++) {
            const AniAuto *e = &b->autos[i];
            if ((e->from != b->last && e->from != -1) || (e->to != cur && e->to != -1)) continue;
            ani_blend_start(b, e->t, now);
            if (!e->keep && s->speed != 0) {
                b->sync = 1;
                b->sync_now = now;
                b->sync_old = s->start;
                b->sync_start = now - anim_len(s, m, cur) / s->speed * b->frac;
            }
            break;
        }
    /* 0x441f1d: +0x10 down by the clock's dt (+0x28) while above 0, else no blend (+0xc = -1, +0x10 = 0). The port
     * runs the clock more than once a frame: the first counts */
    if (now != b->count_now) {
        b->count_now = now;
        if (b->left > 0) b->left = b->left - dt;
        else b->dur = -1, b->left = 0;
    }
    b->last = cur;
    b->frac = phase;
}

/* the clock left as its last run at now left it: nothing to run again (memo) */
static int clock_kept(const InsAnimState *s)
{
    return s->memo.ok && s->memo.speed == s->speed && s->memo.base_speed == s->base_speed &&
           s->memo.start == s->start && s->memo.pos == s->pos && !memcmp(s->memo.slot, s->slot, sizeof s->slot);
}

static int clock_same(const InsAnimState *s, float now)
{
    return clock_kept(s) && s->memo.now == now;
}

static void clock_keep(InsAnimState *s, float now, int anim, float frame)
{
    s->memo.ok = 1;
    s->memo.now = now;
    s->memo.speed = s->speed, s->memo.base_speed = s->base_speed;
    s->memo.start = s->start, s->memo.pos = s->pos;
    memcpy(s->memo.slot, s->slot, sizeof s->slot);
    s->memo.anim = anim, s->memo.frame = frame;
}

static void clock_run(InsAnimState *s, const InsModel *m, float now, float dt, int *anim, float *frame);

/* The original runs an instance's clock once a frame (slot 3, 0x4438a0) and poses from what it left: a pass that
 * wrapped or moved to the next clip carries its time (+0xd0) on, which (now - +0xcc) x speed gives back only to
 * within some ulps. The port asks the clock more than once a frame (the poses for the camera target, the tools, the
 * draw): run again at the same time with nothing changed since, it gives what its run gave */
void anim_clock(InsAnimState *s, const InsModel *m, float now, float dt, int *anim, float *frame)
{
    if (clock_same(s, now)) {
        *anim = s->memo.anim;
        *frame = s->memo.frame;
        return;
    }
    clock_run(s, m, now, dt, anim, frame);
    clock_keep(s, now, *anim, *frame);
}

static void clock_run(InsAnimState *s, const InsModel *m, float now, float dt, int *anim, float *frame)
{
    AniBlend *b = s->blend;
    if (b && b->sync && now != b->sync_now) {   /* the count's 0x435ce0 of the last frame */
        if (s->start == b->sync_old) s->start = b->sync_start;
        b->sync = 0;
    }
    float L = anim_len(s, m, s->slot[0]), phase;
    s->now = now;
    /* 0x443986: a running clip whose start is later than the clock ([0x50d174]+0x20) starts a frame's dt (+0x28)
     * before it. Without it a forward clip has a phase below 0, and the wrap below (whose sign is a backward clip's,
     * as in the original) moves the start further on each frame until it overflows: MG_01's and MG_06's wake took
     * NaN from her markers at 0.43 s */
    if (s->speed != 0 && s->start > now) s->start = now - dt;
    if (s->speed != 0 && L > 0) {
        s->ended = 0;
        phase = s->speed > 0 ? (now - s->start) / (L / s->speed) : 1 - (now - s->start) / -(L / s->speed);
        if (!(phase >= 0 && phase < 1)) {
            s->ended = 1;
            if (s->slot[1] != -1) {
                float L1 = anim_len(s, m, s->slot[1]), wraps = 0;
                if (phase < 0) wraps = -floorf(phase), phase += wraps;
                if (phase >= 1) wraps = floorf(phase), phase -= wraps;
                if (L1 > 0) phase *= L / L1;
                if (wraps != 0) s->start += wraps * (L / fabsf(s->speed));
                s->speed = s->base_speed;
                s->slot[0] = s->slot[1], s->slot[1] = s->slot[2], s->slot[2] = s->slot[3];
                L = L1;
            } else if (s->speed < 0) {
                if (phase < 0) set_speed(s, 0), phase = 0;
            } else if (phase > 1 || phase == 1) {
                set_speed(s, 0);
                phase = 1;
            }
        }
        s->pos = L * phase;
    } else
        phase = L > 0 ? s->pos / L : 0;
    s->loops = s->slot[0] == s->slot[1];   /* 0x443c84 */
    if (phase > 1) phase = 1;   /* the frame is nframes x phase, unclamped in the original; the samplers hold the ends */
    if (phase < 0) phase = 0;
    if (b) blend_count(s, m, b, now, dt, phase);
    *anim = s->slot[0];
    if (s->slot[0] >= 1000) *frame = L * phase;   /* mocap: the time in s (0x43de80) */
    else *frame = s->slot[0] >= 0 && (uint32_t)s->slot[0] < m->nanim ? (float)m->anim[s->slot[0]].nframes * phase : 0;
}

int anim_keep(AnimKeep *k, const InsAnimState *s)
{
    if (s->blend) {
        const uint32_t n = s->blend->nnode;
        if (n > k->cap) {
            float *p = realloc(k->slot, (size_t)n * 16 * sizeof *p);
            if (!p) return -1;
            k->slot = p, k->cap = n;
        }
        k->b = *s->blend;
        for (int i = 0; i < 2; i++) memcpy(k->slot + (size_t)i * n * 8, s->blend->slot[i], (size_t)n * 8 * sizeof(float));
    }
    k->st = *s;
    return 0;
}

void anim_put(const AnimKeep *k, InsAnimState *s)
{
    *s = k->st;
    if (!s->blend) return;
    *s->blend = k->b;
    const uint32_t n = k->b.nnode;
    for (int i = 0; i < 2; i++) memcpy(s->blend->slot[i], k->slot + (size_t)i * n * 8, (size_t)n * 8 * sizeof(float));
}

void anim_held(const InsAnimState *s, const InsModel *m, int *anim, float *frame)
{
    if (clock_kept(s)) {   /* as its last run left it */
        *anim = s->memo.anim;
        *frame = s->memo.frame;
        return;
    }
    float L = anim_len(s, m, s->slot[0]), phase = L > 0 ? s->pos / L : 0;
    if (phase > 1) phase = 1;
    if (phase < 0) phase = 0;
    *anim = s->slot[0];
    if (s->slot[0] >= 1000) *frame = L * phase;
    else *frame = s->slot[0] >= 0 && (uint32_t)s->slot[0] < m->nanim ? (float)m->anim[s->slot[0]].nframes * phase : 0;
}

/* 0x435200. A pass that wrapped (+0xc0 with +0xe4 = 1, speed not 0) or another clip splits the window: the old
 * clip's events up to t = 1000, then the new one's from 0, unless the old window was left at 1e9 (the controller
 * without sync). The .ins animations' node events are 0x434f90's, and none of the data has any */
void anim_events(InsAnimState *s, int32_t frame, AniEventFn fn, void *user)
{
    int32_t a = s->slot[0];
    if (a < 1000) return;
    float pos = s->pos;
    if (s->ev_frame == frame - 1) {
        int wrap = s->ended && s->loops == 1 && s->speed != 0;
        if (s->ev_anim == a && !wrap) ani_events(s->ani, a - 1000, s->ev_pos, pos, fn, user);
        else {
            if (s->ev_anim >= 1000) ani_events(s->ani, s->ev_anim - 1000, s->ev_pos, 1000.0f, fn, user);
            if (s->ev_pos < 1000.0f) ani_events(s->ani, a - 1000, 0, pos, fn, user);
        }
    }
    s->ev_frame = frame;
    s->ev_anim = a;
    s->ev_pos = pos;
}

/* ---- the animation request controller ---- */
void anim_ctl_init(AnimCtl *c, const AnimDesc *table, uint32_t ntable)
{
    memset(c, 0, sizeof *c);
    c->table = table;
    c->ntable = ntable;
    c->cur = -1;
}

void anim_ctl_post(AnimCtl *c, int32_t req)
{
    if (c->frozen || c->nreq >= 16 || c->hold > 0) return;   /* 0x435bc0: none while a pause runs */
    c->req[c->nreq++] = req;
}

static const AnimDesc *ctl_desc(const AnimCtl *c, int32_t r)   /* slot 3: table + 28 r, unchecked in the original */
{
    return r >= 0 && (uint32_t)r < c->ntable ? &c->table[r] : NULL;
}

/* 0x435bf0: the length in seconds of animation k (0..3) of request r at its speed, 0 when the instance cannot play
 * it (0x435e70). Returned on the x87 stack, so the caller keeps the double */
double anim_ctl_len(const AnimCtl *c, const InsAnimState *s, const InsModel *m, int32_t r, int k)
{
    const AnimDesc *d = ctl_desc(c, r);
    if (!d || k < 0 || k > 3 || !anim_valid(s, m, d->anim[k])) return 0;
    return (double)anim_len(s, m, d->anim[k]) / d->speed;
}

/* 0x4359e0. A pause (+0x48) counts down and then sets its speed. Otherwise the pending requests are taken from the
 * last posted to the first; the first with the highest priority (above 0) wins. Nothing changes when it is the one
 * playing, or when the one playing has the higher priority and does not loop (+0xe4). The winner's four animations
 * go to +0xd4..+0xe0 (an id the instance cannot play becomes 1000 with an .ani, else 0), its speed is set (slot 1,
 * 0x435ba0) and, when it syncs, the clock restarts now (slot 0) and the event window starts over (+0xf0, +0xf4) */
void anim_ctl_tick(AnimCtl *c, InsAnimState *s, const InsModel *m, float dt, float now)
{
    if (c->hold > 0) {
        c->hold -= dt;
        if (!(c->hold > 0)) s->speed = s->base_speed = c->hold_speed;
        return;
    }
    int32_t best = -1, bp = 0;
    while (c->nreq) {
        int32_t r = c->req[--c->nreq];
        const AnimDesc *d = ctl_desc(c, r);
        if (d && d->prio > bp) bp = d->prio, best = r;
    }
    if (best == -1 || best == c->cur) return;
    if (c->cur != -1 && ctl_desc(c, c->cur) && ctl_desc(c, c->cur)->prio > bp && s->loops != 1) return;
    const AnimDesc *d = ctl_desc(c, best);
    c->cur = best;
    for (int k = 0; k < 4; k++)
        s->slot[k] = anim_valid(s, m, d->anim[k]) ? d->anim[k] : s->ani ? 1000 : 0;
    s->speed = s->base_speed = d->speed;
    if (d->sync) {   /* slot 0, then the event window from 0 of the new clip (0 when the instance cannot play it) */
        s->start = now;
        s->ev_anim = anim_valid(s, m, d->anim[0]) ? d->anim[0] : 0;
        s->ev_pos = 0;
    } else
        s->ev_pos = 1e9f;
}
