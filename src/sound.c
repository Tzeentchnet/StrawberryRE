/* sound.c - the sound manager of Strawberry.exe and the game's sound paths (see sound.h, docs/SOUND.md).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "sound.h"
#include "ekovm.h"

#include <windows.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "crtrand.h"

/* 0x4ce408: the game's 115 sound events of 28 bytes (0x45eea0): the sample (a common bank sound), the volume in %,
 * the pitch, the loop time (0: one shot; the looping ones 99999 s or more), the next event of a chain (-1 none) and
 * the wait before it (0x456300), the range r: min distance r x 100, max r x 300, heard to (r + 1) x 300 */
static const struct {
    uint32_t smp;
    float vol, pitch, loop;
    int32_t next;
    float delay, range;
} k_ev[] = {
    { 0x00, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x0c, 70.0f, 1.0f, 99999.0f, -1, 0.0f, 6.0f },
    { 0x0d, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x0e, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x2a, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x27, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x2b, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x0a, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x0b, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x10, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x1b, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x1d, 80.0f, 1.0f, 99999.0f, -1, 0.0f, 10.0f },
    { 0x1e, 80.0f, 1.0f, 99999.0f, -1, 0.0f, 6.0f }, { 0x1f, 80.0f, 1.0f, 99999.0f, -1, 0.0f, 6.0f },
    { 0x20, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x21, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x22, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x23, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x29, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x28, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x06, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x07, 30.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x08, 30.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x09, 50.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x3b, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x3c, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x3d, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x0f, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x38, 40.0f, 1.0f, 99999.0f, -1, 0.0f, 6.0f }, { 0x39, 80.0f, 1.0f, 99999.0f, -1, 0.0f, 6.0f },
    { 0x3a, 80.0f, 1.0f, 99999.0f, -1, 0.0f, 12.0f }, { 0x3e, 100.0f, 1.0f, 99999.0f, -1, 0.0f, 20.0f },
    { 0x2c, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x2d, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x2e, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x2f, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x30, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x31, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x32, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x33, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x34, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x35, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x2c, 100.0f, 1.0f, 0.0f, 43, 0.119999997f, 6.0f }, { 0x2d, 100.0f, 1.0f, 0.0f, 44, 0.119999997f, 6.0f },
    { 0x2e, 100.0f, 1.0f, 0.0f, 45, 0.119999997f, 6.0f }, { 0x2f, 100.0f, 1.0f, 0.0f, 46, 0.119999997f, 6.0f },
    { 0x30, 100.0f, 1.0f, 0.0f, 47, 0.119999997f, 6.0f }, { 0x31, 100.0f, 1.0f, 0.0f, 48, 0.119999997f, 6.0f },
    { 0x32, 100.0f, 1.0f, 0.0f, 49, 0.119999997f, 6.0f }, { 0x2c, 100.0f, 1.0f, 0.0f, 50, 0.119999997f, 6.0f },
    { 0x2d, 100.0f, 1.0f, 0.0f, 51, 0.119999997f, 6.0f }, { 0x2e, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x1c, 80.0f, 1.0f, 99999.0f, -1, 0.0f, 6.0f }, { 0x17, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x18, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x19, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x1a, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x24, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x25, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x26, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x72, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x72, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x72, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x72, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x72, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x72, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x44, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x45, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x46, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x47, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x48, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x49, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x4a, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x4b, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x4c, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x4d, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x4e, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x4f, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x50, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x51, 50.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x52, 50.0f, 1.0f, 1e9f, -1, 0.0f, 6.0f }, { 0x53, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x54, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x56, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x55, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x57, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x58, 70.0f, 1.0f, 1e9f, -1, 0.0f, 6.0f }, { 0x59, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x5b, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x5a, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x5c, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x5d, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x5e, 70.0f, 1.0f, 9.9999998e10f, -1, 0.0f, 6.0f }, { 0x5f, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x60, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x61, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x62, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x63, 70.0f, 1.0f, 1e10f, -1, 0.0f, 6.0f },
    { 0x64, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x63, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x69, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x6a, 80.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x6b, 100.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x6c, 70.0f, 1.0f, 9.99999996e11f, -1, 0.0f, 6.0f },
    { 0x6d, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x6e, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x6f, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x70, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x71, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x73, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x74, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x75, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x76, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f }, { 0x77, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
    { 0x43, 70.0f, 1.0f, 0.0f, -1, 0.0f, 6.0f },
};
#define NEV ((int)(sizeof k_ev / sizeof k_ev[0]))

/* 0x4c3478, [0x4c3a48] = 93 entries: the stream's files under StrawData, the language's three letters for %s (0x403a80
 * and 0x408000 write them into the strings): 0 the title, 1..20 the music, 21.. the voice lines (VOICE.md) */
static const char *const k_files[] = {
    "MUSIC\\TITLE%s.WAV", "MUSIC\\DF01.WAV", "MUSIC\\DF02.WAV", "MUSIC\\DF03.WAV",
    "MUSIC\\DF04.WAV", "MUSIC\\DL01.WAV", "MUSIC\\DL02.WAV", "MUSIC\\DL03.WAV",
    "MUSIC\\DL04.WAV", "MUSIC\\JINGLE01.WAV", "MUSIC\\JINGLE02.WAV", "MUSIC\\JINGLE03.WAV",
    "MUSIC\\MG.WAV", "MUSIC\\RACE.WAV", "MUSIC\\SL01.WAV", "MUSIC\\SL02.WAV",
    "MUSIC\\SL03.WAV", "MUSIC\\BONUS.WAV", "MUSIC\\UC_01.WAV", "MUSIC\\UC_02.WAV",
    "MUSIC\\UC_03.WAV", "VOICES\\%s\\01_RTC_A.WAV", "VOICES\\%s\\01_RTC_B.WAV", "VOICES\\%s\\01_RTC_C.WAV",
    "VOICES\\%s\\01_RTC_D.WAV", "VOICES\\%s\\01_RTC_E.WAV", "VOICES\\%s\\08_RTC_A.WAV", "VOICES\\%s\\08_RTC_B.WAV",
    "VOICES\\%s\\08_RTC_C.WAV", "VOICES\\%s\\08_RTC_D.WAV", "VOICES\\%s\\08_RTC_E.WAV", "VOICES\\%s\\01\\14.WAV",
    "VOICES\\%s\\01\\15.WAV", "VOICES\\%s\\01\\19.WAV", "VOICES\\%s\\01\\20.WAV", "VOICES\\%s\\01\\21.WAV",
    "VOICES\\%s\\GANGEL.WAV", "VOICES\\%s\\01\\23.WAV", "VOICES\\%s\\01\\24.WAV", "VOICES\\%s\\01\\25.WAV",
    "VOICES\\%s\\01\\27.WAV", "VOICES\\%s\\01\\29.WAV", "VOICES\\%s\\01\\30.WAV", "VOICES\\%s\\01\\31.WAV",
    "VOICES\\%s\\01\\32.WAV", "VOICES\\%s\\GGINGER.WAV", "VOICES\\%s\\01\\34.WAV", "VOICES\\%s\\01\\35.WAV",
    "VOICES\\%s\\01\\36.WAV", "VOICES\\%s\\01\\37.WAV", "VOICES\\%s\\01\\38.WAV", "VOICES\\%s\\01\\40.WAV",
    "VOICES\\%s\\01\\41.WAV", "VOICES\\%s\\02\\42.WAV", "VOICES\\FREE.WAV", "VOICES\\%s\\02\\44.WAV",
    "VOICES\\%s\\02\\45.WAV", "VOICES\\%s\\02\\46.WAV", "VOICES\\%s\\02\\47.WAV", "VOICES\\%s\\02\\48.WAV",
    "VOICES\\%s\\02\\49.WAV", "VOICES\\%s\\02\\50.WAV", "VOICES\\%s\\02\\51.WAV", "VOICES\\%s\\02\\52.WAV",
    "VOICES\\%s\\02\\53.WAV", "VOICES\\%s\\02\\54.WAV", "VOICES\\%s\\02\\56.WAV", "VOICES\\%s\\02\\57.WAV",
    "VOICES\\%s\\02\\58.WAV", "VOICES\\%s\\02\\59.WAV", "VOICES\\%s\\02\\60.WAV", "VOICES\\%s\\GLEMON.WAV",
    "VOICES\\%s\\GORANGE.WAV", "VOICES\\%s\\02\\63.WAV", "VOICES\\%s\\02\\64.WAV", "VOICES\\%s\\02\\65.WAV",
    "VOICES\\%s\\02\\66.WAV", "VOICES\\%s\\02\\67.WAV", "VOICES\\%s\\02\\69.WAV", "VOICES\\%s\\03\\70.WAV",
    "VOICES\\%s\\03\\71.WAV", "VOICES\\%s\\03\\72.WAV", "VOICES\\%s\\03\\73.WAV", "VOICES\\%s\\03\\74.WAV",
    "VOICES\\%s\\03\\75.WAV", "VOICES\\%s\\03\\76.WAV", "VOICES\\%s\\GRASP.WAV", "VOICES\\%s\\03\\79.WAV",
    "VOICES\\%s\\GSTRAW.WAV", "VOICES\\%s\\01\\22.WAV", "VOICES\\%s\\03\\83.WAV", "VOICES\\%s\\03\\85.WAV",
    "VOICES\\FREE.WAV",
};
#define NFILES ((int)(sizeof k_files / sizeof k_files[0]))

/* 0x407e70: the level's music by App+0xe4 (0 Level_01 .. 13 Level_08, 14 Garden, 15/16 LvlMenu; -1 none) */
static const int8_t k_level_music[17] = { 14, 13, 5, 12, 6, 13, 1, 2, 12, 3, 13, 7, 13, 15, 0, -1, 0 };

#define NVOICE 256   /* 0x42b120(0x100) */
#define NCHAN 24     /* the low layer's channels (0x42ee50: 0x18) */
#define CH_MUSIC 24
#define CH_VOICE 25
#define FADE (1.0f / 60)   /* the channels' fades 0x3c888889 (0x42b600, 0x42cbb3) */

typedef struct {
    int used, submitted, ended;
    uint32_t flags;      /* +0: 1 one shot, 2 loop, 4 2D, 8 3D */
    int group;           /* +0x2c: 0 the game's, 1 the menus' (0x45eec0) */
    const TextSound *smp;
    uint32_t sample;
    float dur;           /* +0x34: the sample's length, the pitch included */
    float len;           /* +0x38: how long it plays (the loop time; a one shot's length) */
    float pitch;         /* +0x50 */
    float tdur;          /* +0x60: a length to fit the sample into (the pitch from it) */
    float delay;         /* +0x58 */
    double t0;           /* +0x30: the manager's clock at the submit */
    float pos[3];        /* +0x64 */
    float mind, maxd, heard;   /* +0x7c, +0x80, +0x84 */
    float vol;           /* +0x8c: listener 0's volume */
    int chan;            /* the output channel, -1 none */
    float env;           /* the channel's fades */
} Voice;

typedef struct {
    int32_t id;
    const void *obj;     /* the key of 0x456240 (NULL: 2D) */
    float pos[3];        /* the object's +0xc (the original reads it at the submit, the next 0x456300) */
    float el;            /* +8 */
    int voice;           /* +0x10: -1 none */
} Event;

typedef struct {
    int idx;
    uint32_t flags;      /* +0x120 / +0x150: 1 playing, 2 paused (or queued), 4 stopping, 8 the pause's wait */
    float vol;           /* +0x110 / +0x140 */
    float base;          /* +0x108 / +0x138: the volume */
    float target;        /* +0x10c / +0x13c */
    float mult;          /* +0x11c / +0x14c */
    double t_start;      /* +0x114 / +0x144 */
    float t_len;         /* +0x118 / +0x148 */
    float fo_len, fo_t;  /* +0xf8 / +0x128, +0xfc / +0x12c: stop after this */
    float pz_t;          /* +0x104 */
    int open, chan;
    HANDLE file, map;
    const uint8_t *view;
} Stream;

static struct {
    int out;                 /* the output runs */
    wchar_t dir[MAX_PATH];
    char lang[4];
    const TextBank *bank[2];
    FILE *log;
    int32_t time;
    int sfx, music;
    float sfxf, musicf, voicef;    /* +0xd8, +0xdc, +0xe0 */
    int group;               /* +8 */
    double clock;            /* +0x38 */
    double now;              /* [0x50d174]+0x24: the streams' clock */
    float lpos[3], lr[3], lu[3], lf[3];
    int listener;
    Voice v[NVOICE];
    int chan_voice[NCHAN];   /* the voice on each output channel, -1 */
    Event pend[0x20], act[0x20];   /* 0x456670: 0x20 each */
    int npend, nact;
    Stream mus, voc;
    int voc_idx;             /* +0xe8 */
    int dir_mode;            /* App+0x5c */
    float dir_t;             /* App+0x60 */
    struct {                 /* the ambience [0x558600] (ctor 0x45b970): 0x20 entries of 0x18 bytes */
        struct { uint32_t smp; float lo, hi, t, vol; } e[0x20];
        int n;               /* +0x300 */
        int loop;            /* +0x304: the loop's voice + 1, 0 none */
        float gain;          /* +0x308: 1 */
        uint32_t loop_smp;   /* +0x30c */
        float loop_vol;      /* +0x310 */
    } amb;
} S;

void snd_set_log(FILE *f) { S.log = f; }

static int32_t (*obj_slot)(const void *obj);
void snd_set_obj_slot(int32_t (*fn)(const void *obj)) { obj_slot = fn; }
void snd_set_time(int32_t t) { S.time = t; }
void snd_set_banks(const TextBank *common, const TextBank *level) { S.bank[0] = common, S.bank[1] = level; }

static void say(const char *fmt, ...)
{
    if (!S.log) return;
    va_list ap;
    va_start(ap, fmt);
    fprintf(S.log, "%d ", S.time);
    vfprintf(S.log, fmt, ap);
    fputc('\n', S.log);
    va_end(ap);
}

/* 0x4282c0: a sample by its id, bank << 24 | type << 16 | n; only type 0, the sounds */
static const TextSound *sample(uint32_t id)
{
    uint32_t bank = id >> 24, type = (id >> 16) & 0xff, n = id & 0xffff;
    if (bank > 1 || type != 0 || !S.bank[bank] || n >= S.bank[bank]->nsnd) return NULL;
    const TextSound *s = &S.bank[bank]->snd[n];
    return s->pcm && s->frames && s->rate ? s : NULL;
}

void snd_init(const wchar_t *strawdata, const char *lang3, int output)
{
    if (output && !S.out && !audio_open()) S.out = 1;
    wcsncpy(S.dir, strawdata, MAX_PATH - 1);
    S.dir[MAX_PATH - 1] = 0;
    strncpy(S.lang, lang3, 3);
    S.lang[3] = 0;
    for (int i = 0; i < NCHAN; i++) S.chan_voice[i] = -1;
    S.mus.chan = CH_MUSIC, S.voc.chan = CH_VOICE;
    S.mus.mult = S.voc.mult = 1;
    S.mus.t_len = S.voc.t_len = 1;
}

void snd_set_lang(const char *lang3)
{
    strncpy(S.lang, lang3, 3);
    S.lang[3] = 0;
}

/* ---- the voices ---- */

static void chan_free(Voice *v)
{
    if (v->chan < 0) return;
    if (S.out) {
        audio_lock();
        audio_chan(v->chan)->on = 0;
        audio_unlock();
    }
    S.chan_voice[v->chan] = -1;
    v->chan = -1;
}

static void voice_free(int i)
{
    chan_free(&S.v[i]);
    memset(&S.v[i], 0, sizeof S.v[i]);
    S.v[i].chan = -1;
}

/* 0x42c720: a free voice (its defaults: 2D, volume 1, pitch 1), -1 when none */
static int voice_alloc(void)
{
    for (int i = 0; i < NVOICE; i++)
        if (!S.v[i].used) {
            Voice *v = &S.v[i];
            memset(v, 0, sizeof *v);
            v->used = 1, v->chan = -1, v->vol = 1, v->pitch = 1;
            return i;
        }
    return -1;
}

/* 0x42dd00: the sample given and the voice played: its length (+0x34 = frames / rate), the pitch from a length to fit
 * (+0x60) or the pitch itself, a one shot's play length, 2D unless 3D was set */
static int voice_submit(int i, uint32_t id)
{
    Voice *v = &S.v[i];
    const TextSound *s = sample(id);
    if (!s) {
        say("SMISS %08x", id);
        return 0;
    }
    v->smp = s, v->sample = id;
    v->dur = (float)s->frames / (float)s->rate;
    if (v->tdur != 0) v->pitch = v->dur / v->tdur;
    if (v->pitch != 1) v->dur = v->dur / v->pitch;
    if (!(v->flags & 8)) v->flags |= 4;
    if (!(v->flags & 2)) {
        v->flags |= 1;
        if (v->len == 0) v->len = v->dur;
    }
    v->submitted = 1;
    v->t0 = S.clock;
    v->env = 0;
    say("SPLAY %08x %.2f %.3f %.1f %d %d %d", id, v->vol, v->pitch, (v->flags & 2) ? v->len : 0.0f, (v->flags & 8) != 0,
        v->group, i);
    return 1;
}

static void voice_pos(Voice *v, const float *p, float mind, float maxd, float heard)
{
    v->flags |= 8;
    v->flags &= ~4u;
    memcpy(v->pos, p, sizeof v->pos);
    v->mind = mind, v->maxd = maxd, v->heard = heard;
}

/* the gains of a playing voice: its volume and fade times the sound effects' volume (0x42ba60: SetVolume(+0x94 x +0xd8
 * x 100), 2000 log10 of it, so linear); a 3D voice through DirectSound 3D at (pos - listener) x 0.01 in the camera's
 * axes with min +0x7c and max +0x80 x 0.01 (0x42c9b0): min / distance, the distance held at max, and a pan */
static void voice_gains(const Voice *v, float *gl, float *gr)
{
    float g = v->env * v->vol * S.sfxf, l = 1, r = 1;
    if ((v->flags & 8) && S.listener) {
        float d[3] = { v->pos[0] - S.lpos[0], v->pos[1] - S.lpos[1], v->pos[2] - S.lpos[2] };
        float dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        float mind = v->mind > 0 ? v->mind : 1, maxd = v->maxd >= mind ? v->maxd : 1e9f;
        float dc = dist < maxd ? dist : maxd;
        if (dc > mind) g *= mind / dc;
        if (dist > 1e-3f) {   /* the pan: the far side down to half (an approximation of DirectSound 3D's) */
            float x = (d[0] * S.lr[0] + d[1] * S.lr[1] + d[2] * S.lr[2]) / dist;
            if (x > 0) l = 1 - 0.5f * x;
            else r = 1 + 0.5f * x;
        }
    }
    *gl = g * l, *gr = g * r;
}

/* the channel's frequency: +0x5c = fistp(rate x pitch) (0x42dd00, 0x42e090); 0x42ef10 plays 0 or more than 8 x the
 * rate at the rate */
static double voice_rate(const Voice *v)
{
    if (v->pitch == 1) return (double)v->smp->rate;
    long f = lrintf((float)(v->smp->rate * v->pitch));
    if (f <= 0 || f > (long)v->smp->rate * 8) return (double)v->smp->rate;
    return (double)f;
}

/* 0x42b430 for listener 0: the end (+0x30 + +0x58 + the play length against the clock; a loop of length 0 plays on),
 * the distance it is heard to (+0x84), the group (+0x2c against the manager's +8), the 1/60 s fades in and out */
static void voice_tick(int i, float dt)
{
    Voice *v = &S.v[i];
    if (!v->used || !v->submitted) return;
    if (!v->ended) {
        float len = (v->flags & 2) ? v->len : v->dur;
        if (!((v->flags & 2) && v->len == 0) && len != 0 && v->delay + v->t0 + len <= S.clock) v->ended = 1;
    }
    if (S.clock < v->t0 + v->delay && !v->ended) return;
    int on = !v->ended && v->group == S.group;
    if (on && (v->flags & 8) && S.listener && v->heard > 0) {
        float d[3] = { v->pos[0] - S.lpos[0], v->pos[1] - S.lpos[1], v->pos[2] - S.lpos[2] };
        if (sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) > v->heard) on = 0;
    }
    v->env += (on ? dt : -dt) / FADE;
    if (v->env > 1) v->env = 1;
    if (v->env <= 0) {
        v->env = 0;
        if (v->ended) {
            voice_free(i);
            return;
        }
    }
    if (v->chan < 0 && on) {   /* 0x42c480: a channel, when one is free; the sample from its start (0x42c9b0) */
        for (int c = 0; c < NCHAN; c++)
            if (S.chan_voice[c] < 0) {
                S.chan_voice[c] = i;
                v->chan = c;
                if (S.out) {
                    audio_lock();
                    AudioChan *h = audio_chan(c);
                    h->on = 0;
                    h->pcm = v->smp->pcm, h->frames = v->smp->frames, h->channels = 1;
                    h->rate = voice_rate(v);
                    h->loop = (v->flags & 2) != 0;
                    h->pos = 0, h->paused = 0;
                    h->gl = h->gr = h->cl = h->cr = 0;
                    h->on = 1;
                    audio_unlock();
                }
                break;
            }
    }
    if (v->chan >= 0 && S.out) {
        float gl, gr;
        voice_gains(v, &gl, &gr);
        audio_lock();
        AudioChan *h = audio_chan(v->chan);
        h->gl = gl, h->gr = gr;
        h->rate = voice_rate(v);   /* 0x42ba60 -> 0x42ef10: the frequency +0x5c, each frame */
        int done = !h->on;
        audio_unlock();
        if (done && !(v->flags & 2)) v->ended = 1;
    }
}

/* 0x42cb70(voice, 0): stopped, its channels fading out (state 5, 1/60 s) */
static void voice_stop(int i)
{
    if (i >= 0 && i < NVOICE && S.v[i].used) {
        if (!S.v[i].submitted) voice_free(i);
        else S.v[i].ended = 1;
    }
}

int snd_play(uint32_t sample_id, const float *pos, float mind, float vol, float pitch, float looptime, int group)
{
    int i = voice_alloc();
    if (i < 0) return -1;
    Voice *v = &S.v[i];
    if (pos) voice_pos(v, pos, mind, mind * 3.0f, mind * 5.0f);   /* 0x4bb288, 0x4bbdd4 */
    if (pitch < 0) v->tdur = -pitch;
    else v->pitch = pitch;
    if (looptime != 0) {
        v->flags |= 2;
        if (looptime != -1) v->len = looptime;
    }
    v->vol = vol;
    v->group = group;
    if (!voice_submit(i, sample_id)) {
        voice_free(i);
        return -1;
    }
    return i;
}

/* ---- the events: 0x456200 queues, 0x456300 plays and chains ---- */

void snd_event(int32_t id, const void *obj, const float *pos)
{
    say("SQUEUE %d %d", id, obj && obj_slot ? obj_slot(obj) : -1);
    if (S.npend >= 0x20) return;
    Event *e = &S.pend[S.npend++];
    memset(e, 0, sizeof *e);
    e->id = id, e->obj = obj && pos ? obj : NULL, e->voice = -1;
    if (e->obj) memcpy(e->pos, pos, sizeof e->pos);
}

void snd_event_stop(int32_t id, const void *obj)   /* 0x456240 */
{
    say("SSTOP %d %d", id, obj && obj_slot ? obj_slot(obj) : -1);
    for (int i = 0; i < S.nact; i++)
        if (S.act[i].id == id && S.act[i].obj == obj) {
            voice_stop(S.act[i].voice);
            S.act[i--] = S.act[--S.nact];
        }
    for (int i = 0; i < S.npend; i++)
        if (S.pend[i].id == id && S.pend[i].obj == obj) S.pend[i--] = S.pend[--S.npend];
}

void snd_events_tick(float dt)
{
    for (int i = 0; i < S.npend; i++)
        if (S.nact < 0x20 && S.pend[i].id >= 0 && S.pend[i].id < NEV) S.act[S.nact++] = S.pend[i];
    S.npend = 0;
    for (int i = 0; i < S.nact; i++) {
        Event *e = &S.act[i];
        if (e->voice < 0) {
            int vi = voice_alloc();
            if (vi < 0) {
                S.act[i--] = S.act[--S.nact];
                continue;
            }
            Voice *v = &S.v[vi];
            const float r = k_ev[e->id].range;
            if (k_ev[e->id].loop > 0) v->flags |= 2, v->len = k_ev[e->id].loop;
            if (k_ev[e->id].pitch < 0) v->tdur = -k_ev[e->id].pitch;
            else v->pitch = k_ev[e->id].pitch;
            if (e->obj) voice_pos(v, e->pos, r * 100, r * 300, (r + 1) * 300);   /* 0x4bb258, 0x4bbe10, 0x4bb250 */
            v->vol = k_ev[e->id].vol * 0.01f;
            if (!voice_submit(vi, k_ev[e->id].smp)) {
                voice_free(vi);
                S.act[i--] = S.act[--S.nact];
                continue;
            }
            e->voice = vi;
        }
        e->el += dt;
        if (k_ev[e->id].loop != 0) continue;
        int32_t next = k_ev[e->id].next;
        if (next < 0) {
            S.act[i--] = S.act[--S.nact];
            continue;
        }
        float d = k_ev[e->id].delay;
        float wait = d < 0 ? (S.v[e->voice].used ? S.v[e->voice].dur : 0) : d;
        if (wait <= e->el) e->id = next, e->el = 0, e->voice = -1;
    }
}

/* ---- the scripts: 0x42a750, messages 1701 .. 1756 ---- */

static Voice *handle(uint32_t h)   /* 0x42ccf0: a voice of the pool (the scripts keep its address; here i + 1) */
{
    return h >= 1 && h <= NVOICE && S.v[h - 1].used ? &S.v[h - 1] : NULL;
}

int snd_script(uint32_t id, const uint32_t *a, int n, const float *(*inst_pos)(void *, uint32_t), void *user,
               void (*set_var)(void *, uint32_t, int32_t))
{
    if (id < 1700 || id > 1800) return 0;
    Voice *v = n >= 1 ? handle(a[0]) : NULL;
    float x = n >= 2 ? (float)(int32_t)(a[1] & 0xffffff) : 0;
    switch (id) {
    case 1701:   /* [var]: a voice into var (0x4493e0), with the default controller */
        if (n >= 1) {
            int i = voice_alloc();
            if (set_var) set_var(user, a[0], i + 1);
        }
        break;
    case 1703:   /* [h, mask, v]: listener 0's volume when mask is 0 or has bit 0 */
        if (v && n >= 3 && (!(a[1] & 0xffffff) || (a[1] & 1))) v->vol = (float)(int32_t)(a[2] & 0xffffff) * 0.01f;
        break;
    case 1706:   /* [h, p]: the pitch p / 100 */
        if (v) v->pitch = x * 0.01f;
        break;
    case 1707:   /* [h, t]: +0x60, the length to fit, t / 100 s */
        if (v) v->tdur = x * 0.01f;
        break;
    case 1708:   /* [h, t]: the loop time t / 100 s */
        if (v) v->len = x * 0.01f;
        break;
    case 1710:   /* [h, t]: +0x58, the delay t / 100 s */
        if (v) v->delay = x * 0.01f;
        break;
    case 1712: case 1713: case 1714:   /* [h, d]: min, max, the distance heard to (raw ints) */
        if (v && n >= 2) {
            float d = (float)(int32_t)a[1];
            if (id == 1712) v->mind = d;
            else if (id == 1713) v->maxd = d;
            else v->heard = d;
        }
        break;
    case 1715:   /* [h]: loops */
        if (v) v->flags |= 2;
        break;
    case 1717:   /* [h, inst]: 3D at the instance's +0xc, as it is now ("Call Tridi on an already Played sound!") */
        if (v && !v->submitted && n >= 2 && inst_pos) {
            const float *p = inst_pos(user, a[1]);
            if (p) v->flags |= 8, v->flags &= ~4u, memcpy(v->pos, p, sizeof v->pos);
        }
        break;
    case 1718:   /* [h, g]: the group */
        if (v) v->group = (int)(a[1] & 0xffffff);
        break;
    case 1750:   /* [h, sample]: played ("Problem during PlaySound! Impossible to validate sound.") */
        if (v && n >= 2 && !voice_submit((int)(v - S.v), a[1])) voice_free((int)(v - S.v));
        break;
    case 1751:   /* [h]: stopped (0x42cb70) */
        if (v) voice_stop((int)(v - S.v));
        break;
    case 1755:   /* [i, loop]: the music (0x42d300(i, loop == 1)) */
        if (n >= 2) snd_music_play((int)(int32_t)a[0], a[1] == 1);
        break;
    case 1756:   /* [t]: the music's fade out over t / 100 s */
        snd_music_stop(eko_arg_k(a[0], 0.01f));
        break;
    default:
        break;
    }
    return 1;
}

/* ---- the streams (0x42f450: a WAV played from the disk by the sound thread) ---- */

static void stream_close(Stream *s)
{
    if (S.out) {
        audio_lock();
        audio_chan(s->chan)->on = 0;
        audio_unlock();
    }
    if (s->view) UnmapViewOfFile(s->view);
    if (s->map) CloseHandle(s->map);
    if (s->file && s->file != INVALID_HANDLE_VALUE) CloseHandle(s->file);
    s->view = NULL, s->map = s->file = NULL;
    s->open = 0;
}

static int stream_open(Stream *s, int idx, int loop)
{
    char rel[128];
    wchar_t path[MAX_PATH * 2];
    if (idx < 0 || idx >= NFILES) return 0;
    snprintf(rel, sizeof rel, k_files[idx], S.lang);
    _snwprintf(path, MAX_PATH * 2 - 1, L"%ls\\%hs", S.dir, rel);
    path[MAX_PATH * 2 - 1] = 0;
    s->file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (s->file == INVALID_HANDLE_VALUE) {
        s->file = NULL;
        say("SNOFILE %d", idx);
        return 0;
    }
    LARGE_INTEGER sz;
    GetFileSizeEx(s->file, &sz);
    s->map = CreateFileMappingW(s->file, NULL, PAGE_READONLY, 0, 0, NULL);
    s->view = s->map ? MapViewOfFile(s->map, FILE_MAP_READ, 0, 0, 0) : NULL;
    const uint8_t *b = s->view;
    size_t n = (size_t)sz.QuadPart, p = 12;
    int ch = 0;
    uint32_t rate = 0, bits = 0;
    const int16_t *pcm = NULL;
    uint32_t frames = 0;
    if (b && n >= 12 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WAVE", 4))
        while (p + 8 <= n) {   /* the mmio chunks of NWaveIO (0x431700): fmt then data */
            uint32_t len;
            memcpy(&len, b + p + 4, 4);
            if (!memcmp(b + p, "fmt ", 4) && len >= 16) {
                uint16_t tag, c, bb;
                memcpy(&tag, b + p + 8, 2), memcpy(&c, b + p + 10, 2), memcpy(&rate, b + p + 12, 4);
                memcpy(&bb, b + p + 22, 2);
                ch = tag == 1 ? c : 0, bits = bb;
            } else if (!memcmp(b + p, "data", 4) && ch && bits == 16) {
                if (len > n - p - 8) len = (uint32_t)(n - p - 8);
                pcm = (const int16_t *)(b + p + 8), frames = len / (2u * ch);
                break;
            }
            p += 8 + len + (len & 1);
        }
    if (!pcm || ch < 1 || ch > 2 || !rate) {
        say("SBADWAV %d", idx);
        stream_close(s);
        return 0;
    }
    s->open = 1;
    if (S.out) {
        audio_lock();
        AudioChan *h = audio_chan(s->chan);
        h->pcm = pcm, h->frames = frames, h->channels = ch, h->rate = rate, h->loop = loop;
        h->pos = 0, h->paused = 0;
        h->gl = h->gr = h->cl = h->cr = s->vol;
        h->on = 1;
        audio_unlock();
    }
    return 1;
}

static void stream_pause(Stream *s, int on)
{
    if (!S.out || !s->open) return;
    audio_lock();
    audio_chan(s->chan)->paused = on;
    audio_unlock();
}

/* 0x42d7c0: the volume eased toward the target, k = the ramp's time over its length (0..1; NaN 0) */
static void stream_ramp(Stream *s)
{
    if (!(s->flags & 4)) s->target = s->mult * s->base;
    float k = (float)((S.now - s->t_start) / s->t_len);
    if (k > 1) k = 1;
    else if (!(k >= 0)) k = 0;
    s->vol = (1 - k) * s->vol + k * s->target;
}

void snd_music_play(int idx, int loop)
{
    if (idx < 0 || idx >= NFILES) return;
    Stream *m = &S.mus;
    if (m->open) snd_music_stop(0);
    m->flags &= ~4u;
    m->t_len = 1;
    m->base = m->target = S.musicf;
    m->t_start = S.now;
    stream_ramp(m);
    m->idx = idx;
    say("MPLAY %d %d", idx, loop);
    if (stream_open(m, idx, loop)) m->flags = (m->flags & ~2u) | 1;
    m->flags &= ~4u;
    if (S.music == 0) snd_music_pause(0);
}

void snd_music_stop(float t)
{
    Stream *m = &S.mus;
    say("MSTOP %.2f", t);
    if ((m->flags & 1) && t == 0) {
        stream_close(m);
        m->vol = 0;
        m->flags &= ~3u;
        return;
    }
    m->flags |= 4;
    m->fo_len = t, m->fo_t = 0;
    m->t_len = t, m->t_start = S.now;
    m->target = 0;
}

void snd_music_pause(float t)
{
    Stream *m = &S.mus;
    say("MPAUSE %.2f", t);
    if (!(m->flags & 1) || (m->flags & 2)) return;
    if (t == 0) {
        stream_pause(m, 1);
        m->flags |= 2;
        return;
    }
    m->flags |= 8 | 2;   /* 0x42d110 pauses it 1 s later, whatever t is ([esi+0x104] against bit 3 as 1.0) */
    m->pz_t = 0;
    m->t_start = S.now, m->t_len = t;
    m->target = 0;
}

void snd_music_resume(float t)
{
    Stream *m = &S.mus;
    say("MRESUME %.2f", t);
    if (!(m->flags & 1) || !(m->flags & 2)) return;
    stream_pause(m, 0);
    m->flags &= ~2u;
    if (t != 0) {
        m->flags |= 8;
        m->pz_t = 0;
        m->t_start = S.now, m->t_len = t;
        m->target = m->base;
        m->vol = 0;
    }
}

void snd_music_duck(float mult, float t)
{
    say("MDUCK %.2f %.2f", mult, t);
    if (t != 0) S.mus.t_start = S.now, S.mus.t_len = t;
    S.mus.mult = mult;
}

void snd_voice_queue(int idx)
{
    say("VQUEUE %d", idx);
    S.voc_idx = idx;
    snd_voice_stop(0);
    S.voc.flags = (S.voc.flags & ~1u) | 2;
}

void snd_voice_play(void)
{
    Stream *v = &S.voc;
    say("VPLAY %d", S.voc_idx);
    if ((v->flags & 1) == 1) return;
    v->flags &= ~4u;
    v->t_len = 0.1f;
    v->base = v->target = S.voicef;
    v->t_start = S.now;
    stream_ramp(v);
    if (v->open) stream_close(v);
    stream_open(v, S.voc_idx, 0);
    v->flags = (v->flags & ~2u) | 1;
}

void snd_voice_stop(float t)
{
    Stream *v = &S.voc;
    say("VSTOP %.2f", t);
    if (!v->open) return;
    if (t == 0) {
        stream_close(v);
        return;
    }
    v->flags |= 4;
    v->fo_len = t, v->fo_t = 0;
    v->t_len = t, v->t_start = S.now;
    v->target = 0;
}

int snd_voice_playing(void) { return S.voc.open; }

double snd_now(void) { return S.now; }

int snd_output(void) { return S.out && audio_ok(); }

uint32_t snd_event_sample(int32_t id) { return id >= 0 && id < NEV ? k_ev[id].smp : 0; }
float snd_event_volume(int32_t id) { return id >= 0 && id < NEV ? k_ev[id].vol : 0; }
float snd_event_range(int32_t id) { return id >= 0 && id < NEV ? k_ev[id].range : 0; }

/* 0x42e090 (the manager [0x50bb88]'s slot 0x2c, 0x42e8c0): +0x50 = the pitch, +0x34 = frames / rate / pitch; the
 * frequency follows on the next frame */
void snd_set_pitch(int h, float pitch)
{
    if (h < 0 || h >= NVOICE || !S.v[h].used) return;
    Voice *v = &S.v[h];
    v->pitch = pitch;
    if (v->smp) v->dur = (float)((float)v->smp->frames / (float)v->smp->rate / pitch);
}

void snd_set_volume(int h, float vol)
{
    if (h >= 0 && h < NVOICE && S.v[h].used) S.v[h].vol = vol;
}

void snd_set_pos(int h, const float pos[3])
{
    if (h >= 0 && h < NVOICE && S.v[h].used) memcpy(S.v[h].pos, pos, sizeof S.v[h].pos);
}

void snd_stop(int h) { voice_stop(h); }

static void voice_pause(int on)   /* 0x42d610(0) / 0x42d6b0(0) */
{
    Stream *v = &S.voc;
    if (!(v->flags & 1) || ((v->flags & 2) != 0) == on) return;
    if (v->open) stream_pause(v, on);
    v->flags = on ? v->flags | 2 : v->flags & ~2u;
}

void snd_resume_voice(void) { voice_pause(0); }

void snd_mode(int game)
{
    S.group = !game;
    if (!game) {
        voice_pause(1);
        snd_music_duck(1.0f, 0.5f);
    }
}

void snd_volumes(int sfx, int music)
{
    static int set;
    if (!set) {   /* the boot's (0x403a80): no pause or resume */
        set = 1;
        S.music = music, S.musicf = music * 0.01f;
        int v = (int)(music * 1.2f);
        S.voicef = (v > 100 ? 100 : v) * 0.01f;
    }
    if (sfx != S.sfx) S.sfx = sfx, S.sfxf = sfx * 0.01f;
    if (music != S.music) {   /* 0x42ce90: to 0 pauses the music, from 0 resumes it */
        if (S.music != 0 && music == 0) snd_music_pause(0);
        else if (S.music == 0 && music != 0) snd_music_resume(0);
        S.music = music, S.musicf = music * 0.01f;
        int v = (int)(music * 1.2f);   /* 0x478cef: _ftol(music x 1.2), at most 100 (0x42cf10) */
        S.voicef = (v > 100 ? 100 : v) * 0.01f;
    }
}

void snd_listener(const float pos[3], const float right[3], const float up[3], const float fwd[3])
{
    memcpy(S.lpos, pos, sizeof S.lpos);
    memcpy(S.lr, right, sizeof S.lr);
    memcpy(S.lu, up, sizeof S.lu);
    memcpy(S.lf, fwd, sizeof S.lf);
    S.listener = 1;
}

/* 0x42d110 (the streams' timers) and 0x42d750 (their volumes), from the manager's frame */
static void streams_tick(float dt)
{
    Stream *m = &S.mus, *v = &S.voc;
    if ((m->flags & 1) && (m->flags & 4)) {
        m->fo_t += dt;
        if (m->fo_t >= m->fo_len) {
            stream_close(m);
            m->flags &= ~7u;
        }
    }
    if ((m->flags & 1) && (m->flags & 8)) {
        m->pz_t += dt;
        if (m->pz_t >= 1.0f) {
            m->flags &= ~8u;
            if (m->flags & 2) stream_pause(m, 1);
        }
    }
    if (v->open && (v->flags & 4)) {
        v->fo_t += dt;
        if (v->fo_t >= v->fo_len) {
            stream_close(v);
            v->flags &= ~5u;
        }
    }
    if (!(m->flags & 1) && !v->open) return;
    v->base = S.voicef, m->base = S.musicf;
    stream_ramp(m);
    stream_ramp(v);
    if (S.out) {
        audio_lock();
        if (m->open) {
            AudioChan *h = audio_chan(m->chan);
            h->gl = h->gr = m->vol;
            if (!h->on) m->open = 0;
        }
        if (v->open) {
            AudioChan *h = audio_chan(v->chan);
            h->gl = h->gr = v->vol;
            if (!h->on) v->open = 0;   /* the line's end */
        }
        audio_unlock();
    }
}

void snd_frame(float dt)
{
    for (int i = 0; i < NVOICE; i++) voice_tick(i, dt);
    S.now += dt;
    streams_tick(dt);
    S.clock += dt;
}

/* ---- App's music director App+0x5c ---- */

void snd_director_reset(void) { S.dir_mode = 0, S.dir_t = 0; }

void snd_director(int mode)
{
    if (S.dir_mode == mode) return;
    S.dir_mode = mode;
    if (S.dir_t <= 0) {
        S.dir_t = 0.5f;
        snd_music_stop(0.3f);
    }
}

void snd_director_tick(float game_dt, int level)
{
    if (!(S.dir_t > 0)) return;
    S.dir_t -= game_dt;
    if (S.dir_t > 0) return;
    switch (S.dir_mode) {
    case 1:
        if (level >= 0 && level < 17 && k_level_music[level] >= 0) snd_music_play(k_level_music[level], 1);
        break;
    case 2: snd_music_play(0x11, 1); break;
    case 3: snd_music_play(9, 1); break;
    case 4: snd_music_play(10, 1); break;
    case 5: snd_music_play(11, 1); break;
    default: break;
    }
}

/* ---- the ambience [0x558600]: messages 1120 .. 1122 (0x44b31a ..), its tick 0x45b9d0 from Game::Frame ---- */

static double rand01(void) { return (double)crt_rand() / 32767.0; }   /* 0x41fff0: x87, not rounded */

void snd_amb_reset(void)   /* 0x45b970 */
{
    memset(&S.amb, 0, sizeof S.amb);
    S.amb.gain = 1;
}

void snd_amb_add(uint32_t smp, float lo, float hi, float vol)   /* 0x45ba60: the first wait 1 .. hi */
{
    if (S.amb.n >= 0x20) return;   /* the original writes past its 0x20 */
    S.amb.e[S.amb.n].smp = smp, S.amb.e[S.amb.n].lo = lo, S.amb.e[S.amb.n].hi = hi;
    S.amb.e[S.amb.n].t = (float)(rand01() * ((double)hi - 1.0) + 1.0);
    S.amb.e[S.amb.n].vol = vol;
    S.amb.n++;
}

void snd_amb_loop(uint32_t smp, float vol)   /* 0x45bae0: the last loop stopped, this one played (2D, no end) */
{
    S.amb.loop_smp = smp;
    if (S.amb.loop) voice_stop(S.amb.loop - 1);
    S.amb.loop = 0;
    S.amb.loop = snd_play(smp, NULL, 0, vol * S.amb.gain, 1.0f, -1.0f, 0) + 1;
    S.amb.loop_vol = vol;
}

void snd_amb_volume(float v)   /* 0x45bb50: 0 or less stops the loop, else it is played again at the new gain */
{
    S.amb.gain = v;
    if (!(v > 0)) {
        if (S.amb.loop) voice_stop(S.amb.loop - 1);
        S.amb.loop = 0;
        return;
    }
    S.amb.loop = snd_play(S.amb.loop_smp, NULL, 0, v * S.amb.loop_vol, 1.0f, -1.0f, 0) + 1;
}

void snd_amb_tick(float dt)   /* 0x45b9d0 with the game's dt: each entry's wait, then the next lo .. hi later */
{
    for (int i = 0; i < S.amb.n; i++) {
        float t = S.amb.e[i].t - dt;
        S.amb.e[i].t = t;
        if (t > 0) continue;
        float lo = S.amb.e[i].lo, hi = S.amb.e[i].hi;
        S.amb.e[i].t = (float)(rand01() * ((double)hi - lo) + t + lo);
        snd_play(S.amb.e[i].smp, NULL, 0, S.amb.e[i].vol * S.amb.gain, 1.0f, 0, 0);   /* 0x45ef00 */
    }
}

void snd_level_end(void)
{
    for (int i = 0; i < NVOICE; i++)
        if (S.v[i].used) voice_free(i);
    S.npend = S.nact = 0;
    snd_amb_reset();
    snd_voice_stop(0);
    snd_music_stop(0);
}

void snd_shutdown(void)
{
    snd_level_end();
    stream_close(&S.mus);
    stream_close(&S.voc);
    audio_close();
    S.out = 0;
}
