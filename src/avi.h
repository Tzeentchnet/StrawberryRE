/* avi.h - the game's videos (StrawData\Videos\N.avi): an AVI reader with a Cinepak video decoder and an MS-ADPCM audio
 * decoder, in place of the DirectShow graph of Strawberry.exe (Video::Play 0x432fb0, which leaves the decoding to the
 * system's iccvid.dll and msadp32.acm). All six files on the disc are 640 x 480 Cinepak at 12.5 frames a second
 * (24-bit), with 22050 Hz MS-ADPCM sound (stereo in 0.avi, mono in the others). docs/VIDEO.md.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AVI_H
#define AVI_H
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

typedef struct Avi Avi;

/* NULL on failure, with the reason in err; *missing is set when the file is not there (the original's
 * VFW_E_NOT_FOUND, which ends the logos) */
Avi *avi_open(const wchar_t *path, int *missing, char *err, size_t errsz);
void avi_close(Avi *a);

int avi_width(const Avi *a);
int avi_height(const Avi *a);
int avi_frames(const Avi *a);       /* the video's frames */
double avi_fps(const Avi *a);       /* strh dwRate / dwScale */
double avi_duration(const Avi *a);  /* the longer of the two streams, in seconds */

/* Decodes up to frame n (Cinepak frames build on the one before: going back starts again from 0) and returns the
 * picture, width x height BGRA (alpha 255), top-down; NULL when a frame cannot be read. n past the end gives the last */
const uint32_t *avi_frame(Avi *a, int n);

/* the whole sound track, decoded at open: 16-bit PCM, interleaved; NULL when the file has none */
const int16_t *avi_pcm(const Avi *a, uint32_t *frames, int *channels, int *rate);

#endif
