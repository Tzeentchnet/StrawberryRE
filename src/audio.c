/* audio.c - WASAPI output and the mixer (see audio.h).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#define COBJMACROS
#define CINTERFACE
#include "audio.h"

#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const GUID k_clsid_enum = { 0xbcde0395, 0xe52f, 0x467c, { 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e } };
static const GUID k_iid_enum = { 0xa95664d2, 0x9614, 0x4f35, { 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6 } };
static const GUID k_iid_client = { 0x1cb9ad4c, 0xdbfa, 0x4c32, { 0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2 } };
static const GUID k_iid_render = { 0xf294acfc, 0x3146, 0x4483, { 0xa7, 0xbf, 0xad, 0xdc, 0xa7, 0xc2, 0x60, 0xe2 } };
static const GUID k_float = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };

#define RATE 48000
#define FLAG_AUTOCONVERT 0x80000000u
#define FLAG_SRC_QUALITY 0x08000000u

static struct {
    SRWLOCK lock;
    AudioChan ch[AUDIO_CHANS];
    HANDLE thread, ready, stop;
    volatile LONG ok;   /* 1 running, -1 failed */
    float *mix;
    uint32_t mixcap;
    FILE *rec;           /* audio_record: the mix as 32-bit float stereo WAV */
    uint32_t rec_frames;
} A;   /* the lock: SRWLOCK_INIT is all zero */

void audio_lock(void) { AcquireSRWLockExclusive(&A.lock); }
void audio_unlock(void) { ReleaseSRWLockExclusive(&A.lock); }
AudioChan *audio_chan(int i) { return i >= 0 && i < AUDIO_CHANS ? &A.ch[i] : NULL; }
int audio_ok(void) { return A.ok == 1; }
int audio_rate(void) { return RATE; }

/* one buffer: each channel read at its rate with linear interpolation, its gains ramped from the last buffer's */
static void mix(float *out, uint32_t n)
{
    memset(out, 0, sizeof(float) * 2 * n);
    audio_lock();
    for (int c = 0; c < AUDIO_CHANS; c++) {
        AudioChan *h = &A.ch[c];
        if (!h->on || !h->pcm || !h->frames) continue;
        float gl0 = h->cl, gr0 = h->cr, dl = (h->gl - gl0) / n, dr = (h->gr - gr0) / n;
        h->cl = h->gl, h->cr = h->gr;
        if (h->paused) continue;
        double step = h->rate / RATE, pos = h->pos;
        if (!(step > 0.0) || !(pos >= 0.0)) continue;
        const int16_t *s = h->pcm;
        uint32_t fr = h->frames;
        int st = h->channels == 2;
        for (uint32_t i = 0; i < n; i++) {
            if (pos >= fr) {
                if (!h->loop) {
                    h->on = 0;
                    break;
                }
                pos = fmod(pos, (double)fr);
            }
            uint32_t a = (uint32_t)pos, b = a + 1 < fr ? a + 1 : h->loop ? 0 : a;
            float f = (float)(pos - a), l, r;
            if (st) {
                l = (s[2 * a] + (s[2 * b] - s[2 * a]) * f) * (1.0f / 32768);
                r = (s[2 * a + 1] + (s[2 * b + 1] - s[2 * a + 1]) * f) * (1.0f / 32768);
            } else
                l = r = (s[a] + (s[b] - s[a]) * f) * (1.0f / 32768);
            out[2 * i] += l * (gl0 + dl * i);
            out[2 * i + 1] += r * (gr0 + dr * i);
            pos += step;
        }
        h->pos = pos;
    }
    audio_unlock();
    for (uint32_t i = 0; i < 2 * n; i++) out[i] = out[i] > 1 ? 1 : out[i] < -1 ? -1 : out[i];
}

static DWORD WINAPI run(void *arg)
{
    (void)arg;
    IMMDeviceEnumerator *en = NULL;
    IMMDevice *dev = NULL;
    IAudioClient *cl = NULL;
    IAudioRenderClient *rc = NULL;
    HANDLE ev = NULL;
    UINT32 bufn = 0;
    int com = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    WAVEFORMATEXTENSIBLE fx;
    memset(&fx, 0, sizeof fx);
    fx.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    fx.Format.nChannels = 2;
    fx.Format.nSamplesPerSec = RATE;
    fx.Format.wBitsPerSample = 32;
    fx.Format.nBlockAlign = 8;
    fx.Format.nAvgBytesPerSec = RATE * 8;
    fx.Format.cbSize = sizeof fx - sizeof fx.Format;
    fx.Samples.wValidBitsPerSample = 32;
    fx.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    fx.SubFormat = k_float;
    if (!com || FAILED(CoCreateInstance(&k_clsid_enum, NULL, CLSCTX_ALL, &k_iid_enum, (void **)&en)) ||
        FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev)) ||
        FAILED(IMMDevice_Activate(dev, &k_iid_client, CLSCTX_ALL, NULL, (void **)&cl)) ||
        FAILED(IAudioClient_Initialize(cl, AUDCLNT_SHAREMODE_SHARED,
                                       AUDCLNT_STREAMFLAGS_EVENTCALLBACK | FLAG_AUTOCONVERT | FLAG_SRC_QUALITY,
                                       400000 /* 40 ms */, 0, &fx.Format, NULL)) ||
        !(ev = CreateEventW(NULL, FALSE, FALSE, NULL)) || FAILED(IAudioClient_SetEventHandle(cl, ev)) ||
        FAILED(IAudioClient_GetBufferSize(cl, &bufn)) ||
        FAILED(IAudioClient_GetService(cl, &k_iid_render, (void **)&rc)) || !(A.mix = malloc(8 * bufn)) ||
        FAILED(IAudioClient_Start(cl))) {
        A.ok = -1;
        SetEvent(A.ready);
        goto done;
    }
    A.mixcap = bufn;
    A.ok = 1;
    SetEvent(A.ready);
    HANDLE w[2] = { A.stop, ev };
    while (WaitForMultipleObjects(2, w, FALSE, 200) != WAIT_OBJECT_0) {
        UINT32 pad = 0;
        BYTE *p;
        if (FAILED(IAudioClient_GetCurrentPadding(cl, &pad)) || pad >= bufn) continue;
        UINT32 n = bufn - pad;
        if (FAILED(IAudioRenderClient_GetBuffer(rc, n, &p))) continue;
        mix(A.mix, n);
        memcpy(p, A.mix, 8 * (size_t)n);
        audio_lock();
        if (A.rec && fwrite(A.mix, 8, n, A.rec) == n) A.rec_frames += n;
        audio_unlock();
        IAudioRenderClient_ReleaseBuffer(rc, n, 0);
    }
    IAudioClient_Stop(cl);
done:
    if (rc) IAudioRenderClient_Release(rc);
    if (cl) IAudioClient_Release(cl);
    if (dev) IMMDevice_Release(dev);
    if (en) IMMDeviceEnumerator_Release(en);
    if (ev) CloseHandle(ev);
    if (com) CoUninitialize();
    return 0;
}

int audio_open(void)
{
    if (A.thread) return audio_ok() ? 0 : -1;
    A.ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    A.stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!A.ready || !A.stop || !(A.thread = CreateThread(NULL, 0, run, NULL, 0, NULL))) {
        if (A.ready) CloseHandle(A.ready);
        if (A.stop) CloseHandle(A.stop);
        A.ready = A.stop = NULL;
        return -1;
    }
    SetThreadPriority(A.thread, THREAD_PRIORITY_TIME_CRITICAL);
    WaitForSingleObject(A.ready, 3000);
    return audio_ok() ? 0 : -1;
}

static void wav_header(FILE *f, uint32_t frames)
{
    uint32_t data = frames * 8, v;
    uint16_t h;
    fseek(f, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, f), v = 36 + data, fwrite(&v, 4, 1, f), fwrite("WAVEfmt ", 1, 8, f);
    v = 16, fwrite(&v, 4, 1, f), h = 3, fwrite(&h, 2, 1, f), h = 2, fwrite(&h, 2, 1, f);
    v = RATE, fwrite(&v, 4, 1, f), v = RATE * 8, fwrite(&v, 4, 1, f), h = 8, fwrite(&h, 2, 1, f);
    h = 32, fwrite(&h, 2, 1, f), fwrite("data", 1, 4, f), fwrite(&data, 4, 1, f);
}

int audio_record(const wchar_t *path)
{
    FILE *f = _wfopen(path, L"wb");
    if (!f) return -1;
    wav_header(f, 0);
    audio_lock();
    FILE *old = A.rec;
    uint32_t old_frames = A.rec_frames;
    A.rec = f, A.rec_frames = 0;
    audio_unlock();
    if (old) {
        wav_header(old, old_frames);
        fclose(old);
    }
    return 0;
}

static void record_end(void)
{
    if (!A.rec) return;
    wav_header(A.rec, A.rec_frames);
    fclose(A.rec);
    A.rec = NULL;
}

void audio_close(void)
{
    if (!A.thread) return;
    SetEvent(A.stop);
    WaitForSingleObject(A.thread, 2000);
    record_end();
    CloseHandle(A.thread);
    CloseHandle(A.ready);
    CloseHandle(A.stop);
    free(A.mix);
    A.thread = A.ready = A.stop = NULL;
    A.mix = NULL;
    A.ok = 0;
    memset(A.ch, 0, sizeof A.ch);
}
