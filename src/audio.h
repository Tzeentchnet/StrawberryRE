/* audio.h - the sound output of StrawberryRE (ROADMAP Phase 6): a WASAPI shared-mode stream (float, stereo, 48 kHz,
 * converted by Windows to the device's format) fed by a small mixer thread. It stands in for the DirectSound buffers
 * of Strawberry.exe: what to play and how loud is decided by src/sound.c (docs/SOUND.md); this file only mixes
 * channels of 16-bit PCM at a rate, a gain per side and a loop flag.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AUDIO_H
#define AUDIO_H
#include <stdint.h>
#include <wchar.h>

#define AUDIO_CHANS 40   /* 24 for the sound effects (the original's low layer, 0x42ee50's 0x18), 2 streams, spare */

typedef struct {
    const int16_t *pcm;   /* interleaved, channels per frame */
    uint32_t frames;
    int channels;         /* 1 or 2 */
    double rate;          /* the source's frames per second, the pitch included */
    float gl, gr;         /* the gains wanted (0..1); the mixer ramps to them over one buffer */
    int loop;
    int on;               /* 1 plays; the mixer sets 0 at the end of a one-shot */
    int paused;           /* kept but not advanced */
    double pos;           /* in frames: read it, or set it with on = 0 first */
    float cl, cr;         /* the gains of the last buffer (the mixer's) */
} AudioChan;

int audio_open(void);    /* 0 = sound on; otherwise the game runs silent */
void audio_close(void);
int audio_ok(void);
int audio_rate(void);    /* the mixer's rate (48000) */
/* Every change to a channel is made between audio_lock and audio_unlock (an SRW lock the mixer takes per buffer) */
void audio_lock(void);
void audio_unlock(void);
AudioChan *audio_chan(int i);
/* the mix written to a WAV file (float stereo at audio_rate) until audio_close: for tests */
int audio_record(const wchar_t *path);

#endif
