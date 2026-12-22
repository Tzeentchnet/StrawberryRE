/* voice.c - the voice and subtitle controller App+0x132c (0x4718b0 .. 0x471ec0; docs/VOICE.md). See voice.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "voice.h"
#include <string.h>

#include "sound.h"

/* 0x4cfed8: 60 lines of 32 bytes, ended by id -1: the line's id (also its subtitle's first text id), its track on
 * the stream (0x42d8d0) and its length in seconds per language column (+8: FRA, ENG, two unused 2.0, DAN, NOR; 0x471c80
 * reads column App+0x18c, with 2 and 3 moved to 4 and 5). Only the four used columns are kept, in language order. */
static const struct {
    uint32_t id;
    int32_t track;
    float len[4];
} lines[] = {
    { 0x200b6,  31, { 6.92999983f, 6.5f, 8.31000042f, 6.67999983f } },
    { 0x200b9,  32, { 3.41000009f, 2.70000005f, 3.50999999f, 3.30999994f } },
    { 0x200c2,  33, { 4.05999994f, 3.57999992f, 4.23000002f, 3.3499999f } },
    { 0x200c5,  34, { 7.57000017f, 8.11999989f, 7.92999983f, 7.76999998f } },
    { 0x200d1,  35, { 11.9099998f, 12.6899996f, 12.46f, 10.5f } },
    { 0x200d4,  89, { 4.42999983f, 4.8499999f, 4.76000023f, 4.59000015f } },
    { 0x200d7,  37, { 5.03000021f, 4.78000021f, 4.78000021f, 4.26999998f } },
    { 0x200da,  38, { 2.50999999f, 2.28999996f, 2.46000004f, 2.30999994f } },
    { 0x200dd,  39, { 5.26999998f, 5.46999979f, 4.90999985f, 4.0f } },
    { 0x200e3,  40, { 4.53999996f, 4.44999981f, 4.8499999f, 4.30000019f } },
    { 0x200e6,  41, { 6.26999998f, 5.73000002f, 4.63000011f, 4.01000023f } },
    { 0x200c8,  42, { 6.32000017f, 6.15999985f, 8.39000034f, 8.94999981f } },
    { 0x200e9,  43, { 4.3499999f, 5.0999999f, 3.19000006f, 3.26999998f } },
    { 0x200ec,  44, { 4.13000011f, 4.0999999f, 4.13000011f, 3.82999992f } },
    { 0x200f5,  46, { 8.46000004f, 9.10000038f, 9.14999962f, 9.10999966f } },
    { 0x200ef,  47, { 5.3499999f, 6.4000001f, 4.80000019f, 4.46999979f } },
    { 0x202d3,  48, { 2.81999993f, 2.70000005f, 2.96000004f, 2.36999989f } },
    { 0x202cd,  49, { 6.15999985f, 7.0999999f, 6.13000011f, 6.26000023f } },
    { 0x202d0,  50, { 8.10999966f, 8.80000019f, 8.98999977f, 8.05000019f } },
    { 0x202d6,  51, { 7.9000001f, 7.5999999f, 7.23999977f, 9.81000042f } },
    { 0x200fe,  52, { 3.45000005f, 3.70000005f, 2.0999999f, 2.43000007f } },
    { 0x20101,  53, { 10.3900003f, 11.5f, 9.96000004f, 10.6400003f } },
    { 0x2010a,  55, { 10.0500002f, 10.3999996f, 9.25f, 8.38000011f } },
    { 0x201c3,  56, { 6.6500001f, 7.0f, 5.84000015f, 5.73000002f } },
    { 0x201c9,  57, { 5.07000017f, 5.19999981f, 5.19000006f, 6.69999981f } },
    { 0x201cc,  58, { 6.80000019f, 7.0f, 7.32000017f, 7.73000002f } },
    { 0x201cf,  59, { 4.09000015f, 4.19999981f, 3.50999999f, 4.05000019f } },
    { 0x201db,  60, { 1.89999998f, 1.79999995f, 1.97000003f, 1.83000004f } },
    { 0x201de,  61, { 2.8599999f, 3.70000005f, 5.21000004f, 4.44999981f } },
    { 0x201d2,  62, { 7.82000017f, 8.60000038f, 6.13000011f, 8.06999969f } },
    { 0x201d5,  63, { 4.63999987f, 5.0999999f, 2.76999998f, 3.6500001f } },
    { 0x201e1,  64, { 4.69000006f, 5.5999999f, 3.55999994f, 3.11999989f } },
    { 0x20119,  65, { 2.97000003f, 3.70000005f, 2.52999997f, 2.50999999f } },
    { 0x20116,  66, { 4.38000011f, 4.4000001f, 4.17000008f, 3.68000007f } },
    { 0x201ae,  67, { 4.48000002f, 4.5999999f, 5.51999998f, 5.8499999f } },
    { 0x201b1,  68, { 7.88999987f, 9.10000038f, 6.25f, 6.78000021f } },
    { 0x201b7,  69, { 2.32999992f, 3.0f, 3.58999991f, 3.36999989f } },
    { 0x201ba,  70, { 5.53999996f, 6.0f, 7.21999979f, 6.73999977f } },
    { 0x202dc,  73, { 5.42999983f, 4.9000001f, 7.0999999f, 6.51000023f } },
    { 0x202df,  74, { 3.72000003f, 3.20000005f, 3.82999992f, 3.27999997f } },
    { 0x202e2,  75, { 4.71000004f, 5.0999999f, 5.30000019f, 5.55999994f } },
    { 0x2011c,  76, { 6.5f, 6.5999999f, 6.11999989f, 7.0f } },
    { 0x20122,  77, { 5.25f, 5.0999999f, 3.78999996f, 3.96000004f } },
    { 0x20125,  78, { 4.34000015f, 4.4000001f, 4.42000008f, 3.95000005f } },
    { 0x2019f,  79, { 6.05000019f, 6.5f, 5.17999983f, 5.8499999f } },
    { 0x2019c,  80, { 4.5f, 4.5f, 5.78000021f, 5.55999994f } },
    { 0x2014b,  81, { 8.31000042f, 8.80000019f, 8.80000019f, 9.30000019f } },
    { 0x20157,  82, { 6.55000019f, 6.80000019f, 6.44000006f, 6.0f } },
    { 0x2016c,  83, { 4.94999981f, 5.5999999f, 4.57000017f, 3.80999994f } },
    { 0x2016f,  84, { 5.75f, 6.4000001f, 4.15999985f, 5.21000004f } },
    { 0x2015d,  85, { 5.86000013f, 5.19999981f, 5.90999985f, 6.21000004f } },
    { 0x2029d,  87, { 9.57999992f, 9.64999962f, 8.53999996f, 7.32000017f } },
    { 0x202a9,  90, { 2.82999992f, 3.70000005f, 2.6400001f, 2.33999991f } },
    { 0x202af,  91, { 7.92999983f, 9.5f, 6.38999987f, 6.92000008f } },
    { 0x2018d,  45, { 3.29999995f, 3.28999996f, 3.26999998f, 3.83999991f } },
    { 0x20199,  36, { 4.61000013f, 5.13000011f, 3.8599999f, 3.71000004f } },
    { 0x2018a,  88, { 5.36999989f, 6.36000013f, 4.51999998f, 4.21000004f } },
    { 0x20193,  72, { 4.30000019f, 5.21999979f, 3.1500001f, 3.68000007f } },
    { 0x20196,  86, { 3.58999991f, 3.9000001f, 3.6500001f, 3.17000008f } },
    { 0x20190,  71, { 5.53999996f, 5.80000019f, 4.38000011f, 4.73999977f } },
};
#define NLINES ((int)(sizeof lines / sizeof lines[0]))

#define LINE_SKIP 0x200d4   /* not played on level index 0 (Level_01): 0x471c30, 0x471cf3 */
#define BOX_UP 310.0f       /* 0x439b0000: the box's height when up (a local of 0x4718b0) */
#define BOX_DOWN 490.0f     /* 0x4beafc */

static void say(const VoiceHost *h, const char *tag, int32_t a, float f)
{
    if (h->log) h->log(h->user, tag, a, f);
}

static int find(const Voice *v, uint32_t line)
{
    for (int i = 0; i < NLINES; i++)
        if (lines[i].id == line) return v->level == 0 && line == LINE_SKIP ? -1 : i;
    return -1;
}

static float line_len(const Voice *v, int i)
{
    return lines[i].len[v->lang >= 0 && v->lang < 4 ? v->lang : VOICE_ENG];
}

void voice_init(Voice *v, int lang, int level)
{
    memset(v, 0, sizeof *v);
    v->var = -1;
    v->box_y = BOX_DOWN;
    v->lang = lang;
    v->level = level;
}

/* 0x471de0: the box's text (0x472ab0(222, 345), then 0x471fc0(1, 3, the three ids, 0, red 0xffff0000, pink 0xffff66cc,
 * -1)); a line queued on the stream starts playing now (0x42d910, which zeroes the clock +0x10) and the speaker talks */
static void show(Voice *v, const VoiceHost *h)
{
    v->shown = 1;
    if (v->box && v->font) {
        textbox_pos(v->box, 222, 345);
        textbox_set(v->box, v->font, 1, 3, v->text[0], v->text[1], v->text[2], 0, 0xffff0000u, 0xffff66ccu, -1);
    }
    say(h, "VSHOW", (int32_t)v->text[0], 0);
    if (v->starting) {
        h->face(h->user, 1);
        v->clock = 0;
        v->starting = 0;
        v->playing = 1;
        snd_voice_play();
    }
}

void voice_portrait(Voice *v, int32_t k)
{
    v->portrait = k;
}

void voice_start(Voice *v, const VoiceHost *h, uint32_t line, uint32_t text2, uint32_t text3, int32_t var)
{
    v->text[0] = line, v->text[1] = text2, v->text[2] = text3;
    v->var = var;
    v->portrait = -1;   /* 0x471ca2: +0x28, the 0x49b430 argument of the box's placing */
    say(h, "VSTART", (int32_t)line, (float)var);
    int i = find(v, line);
    int start = 0;
    if (i >= 0) {   /* with the stream [0x50ba54]: a playing line is stopped (0x42da50(0)), this one queued (0x42d8d0),
                     * its volume 0.5 over 0.5 s (0x42da00) */
        start = 1;
        v->playing = 0;
        snd_voice_stop(0);
        snd_voice_queue(lines[i].track);
        snd_music_duck(0.5f, 0.5f);
        v->clock = 0;
        v->len = line_len(v, i) + 0.5f;
    }
    v->starting = (uint8_t)start;
    if (!v->starting && !v->playing) h->face(h->user, 0);
    if (v->state == 2 || v->state == 3 || v->state == 4) {
        if (v->state == 2) {   /* the shown box hides (0x4723d0), half a second before the new text */
            v->shown = 0;
            if (v->box) textbox_hide(v->box);
            v->t = 0.5f;
        }
        v->state = 4;
    } else {
        v->state = 1;
        v->t = 0;
    }
}

float voice_len(const Voice *v, const VoiceHost *h, uint32_t line, int32_t var)
{
    if (var != -1) h->set_var(h->user, (uint32_t)var, 0);
    say(h, "VLEN", (int32_t)line, (float)var);
    int i = find(v, line);
    if (i < 0) return 0;
    float l = line_len(v, i) + 1.5f;   /* 0x4bbdec */
    if (var != -1) h->set_var(h->user, (uint32_t)var, (int32_t)(l * 100.0f));   /* _ftol: truncated */
    return l;
}

void voice_end(Voice *v, const VoiceHost *h)
{
    say(h, "VEND", v->state, 0);
    if (v->state != 2) return;
    v->state = 3;
    v->t = 0.5f;
    v->shown = 0;   /* 0x4723d0 */
    if (v->box) textbox_hide(v->box);
    if (v->playing) {   /* the stream's volume to 1 (0x42da50(1.0)), then 0x42da00(1.0, 0.5) */
        h->face(h->user, 0);
        v->playing = 0;
        snd_voice_stop(1.0f);
        snd_music_duck(1.0f, 0.5f);
    }
}

void voice_reset(Voice *v, const VoiceHost *h)
{
    say(h, "VCLEAR", v->state, 0);
    if (v->box) textbox_reset(v->box);   /* 0x471f40 */
    v->state = 0;
    v->shown = 0;
    if (v->playing) {   /* as voice_end's; a line queued and not started (+0xc) is left as it is */
        h->face(h->user, 0);
        v->playing = 0;
        snd_voice_stop(1.0f);
        snd_music_duck(1.0f, 0.5f);
    }
}

void voice_tick(Voice *v, const VoiceHost *h, float dt)
{
    float y = BOX_UP;
    if (!v->starting && !v->playing) h->face(h->user, 0);   /* every frame while no line is queued or playing */
    switch (v->state) {
    case 0:   /* the clock runs on; a line still flagged as playing within its length stops (0x42da00(1.0, 0.5)) */
        v->clock += dt;
        if (v->clock < v->len && v->playing) {
            v->playing = 0;
            snd_voice_stop(1.0f);
            snd_music_duck(1.0f, 0.5f);
        }
        v->placed = 0;
        return;   /* 0x471941: the box is not placed */
    case 1: {   /* the box comes up over 1 s (0.5 s with no line on the stream), then shows its text */
        v->t += dt;
        float lim = v->playing || v->starting ? 1.0f : 0.5f;   /* 0x4bb250, 0x4bbd50 */
        float f = v->t / lim;
        if (v->t >= lim) {
            f = 1;
            v->state = 2;
            v->t = 0;
            show(v, h);
        }
        y = (BOX_UP - BOX_DOWN) * f + BOX_DOWN;
        break;
    }
    case 2: {   /* shown: the speaker stops talking 0.5 s before the line's end, the line ends at +0x14; the box stays
                 * until the script's variable is set */
        int before_talk_end = v->len - 0.5f > v->clock;
        int before_end = v->clock < v->len;
        v->clock += dt;
        if (v->clock >= v->len - 0.5f && before_talk_end) h->face(h->user, 0);
        if (v->clock >= v->len && before_end && v->playing) {   /* volume 1, then 1.0 over 0.5 s */
            v->playing = 0;
            snd_voice_stop(1.0f);
            snd_music_duck(1.0f, 0.5f);
        }
        v->t += dt;
        if (v->var >= 0 && h->get_var(h->user, (uint32_t)v->var)) voice_end(v, h);
        break;
    }
    case 3:   /* half a second, then down */
        v->t -= dt;
        if (v->t <= 0) {
            v->state = 5;
            v->t = 0.5f;
        }
        break;
    case 4:   /* half a second, then the next line's text */
        v->t -= dt;
        if (v->t <= 0) {
            v->t = 0;
            v->state = 2;
            show(v, h);
        }
        break;
    case 5: {   /* down over 0.5 s */
        v->t -= dt;
        float f = v->t + v->t;
        if (v->t <= 0) {
            f = 0;
            v->state = 0;
        }
        y = (BOX_UP - BOX_DOWN) * f + BOX_DOWN;
        break;
    }
    default:
        break;
    }
    /* 0x471b2b: (190, y, +0x28) through 0x49b430 (the clouds, then the portrait), then the text at x + 32, y + 35, its colours'
     * alpha byte 1 (0x472ad0(1.0), 0x472ab0) */
    v->box_y = y;
    v->placed = 1;
    if (v->box) {
        textbox_alpha(v->box, 1.0f);
        textbox_pos(v->box, 190 + 32, y + 35);
    }
}
