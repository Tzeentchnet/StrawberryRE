/* video.c - the video player (video.h, docs/VIDEO.md). The clock starts at Run; the picture shown is frame
 * floor(t x fps), as DirectShow's renderer shows each frame from its time stamp; the sound is the whole track on one
 * mixer channel, started at Run. EC_COMPLETE comes when both streams are over: the longer one's length.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "video.h"

#include "audio.h"
#include "avi.h"

#include <math.h>
#include <stdlib.h>
#include <windows.h>

#define VIDEO_CHAN 26   /* a spare one of audio.h's 40: the sound manager has 0..23 and the streams 24, 25 */

struct Video {
    Avi *a;
    float gain;
    int running, paused;
    LARGE_INTEGER t0, stop;   /* Run, moved on by each pause; when the pause began */
    int shown;          /* the frame in the picture, -1 none */
    const uint32_t *pic;
};

/* slot 9 0x432f70: [0x50c5b0], IBasicAudio::put_Volume's hundredths of a dB: -10000 below 0.01, else
 * -(1 - v) x 1000 (_ftol) */
static float video_gain(float v)
{
    if (v < 0.01f) return 0;
    long cb = (long)(-((1.0f - v) * 1000.0f));
    return (float)pow(10.0, cb / 2000.0);
}

int video_open(Video **out, const wchar_t *path, float v)
{
    *out = NULL;
    int missing = 0;
    char err[128];
    Avi *a = avi_open(path, &missing, err, sizeof err);
    if (!a) return missing ? -2 : -1;   /* 0x432ea7: 0x80040216 -> -2, any other failure -1 */
    Video *p = calloc(1, sizeof *p);
    if (!p) {
        avi_close(a);
        return -1;
    }
    p->a = a, p->gain = video_gain(v), p->shown = -1;
    *out = p;
    return 1;
}

void video_run(Video *p)
{
    if (!p || p->running) return;
    p->running = 1;
    QueryPerformanceCounter(&p->t0);
    uint32_t n;
    int ch, rate;
    const int16_t *pcm = avi_pcm(p->a, &n, &ch, &rate);
    if (!pcm || !n || !audio_ok()) return;
    audio_lock();
    AudioChan *c = audio_chan(VIDEO_CHAN);
    c->on = 0;
    c->pcm = pcm, c->frames = n, c->channels = ch, c->rate = rate;
    c->gl = c->gr = c->cl = c->cr = p->gain;
    c->loop = 0, c->paused = 0, c->pos = 0;
    c->on = 1;
    audio_unlock();
}

double video_time(const Video *p)
{
    if (!p || !p->running) return 0;
    LARGE_INTEGER now, f;
    if (p->paused) now = p->stop;
    else QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&f);
    return (double)(now.QuadPart - p->t0.QuadPart) / f.QuadPart;
}

void video_pause(Video *p, int on)
{
    if (!p || !p->running || !on == !p->paused) return;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (on) p->stop = now;
    else p->t0.QuadPart += now.QuadPart - p->stop.QuadPart;
    p->paused = on != 0;
    if (!audio_ok()) return;
    audio_lock();
    AudioChan *c = audio_chan(VIDEO_CHAN);
    if (c->pcm && c->pcm == avi_pcm(p->a, NULL, NULL, NULL)) c->paused = p->paused;
    audio_unlock();
}

int video_done(Video *p)
{
    return p && p->running && video_time(p) >= avi_duration(p->a);
}

void video_close(Video *p)
{
    if (!p) return;
    if (audio_ok()) {
        audio_lock();
        AudioChan *c = audio_chan(VIDEO_CHAN);
        if (c->pcm == avi_pcm(p->a, NULL, NULL, NULL)) c->on = 0, c->pcm = NULL;
        audio_unlock();
    }
    avi_close(p->a);
    free(p);
}

const uint32_t *video_picture(Video *p, int *w, int *h, int *serial)
{
    if (!p || !p->running) return NULL;
    int n = (int)floor(video_time(p) * avi_fps(p->a));
    if (n >= avi_frames(p->a)) n = avi_frames(p->a) - 1;
    if (n != p->shown) {
        const uint32_t *pic = avi_frame(p->a, n);
        if (pic) p->pic = pic, p->shown = n;
    }
    *w = avi_width(p->a), *h = avi_height(p->a), *serial = p->shown;
    return p->pic;
}
