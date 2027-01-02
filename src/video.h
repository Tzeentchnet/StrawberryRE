/* video.h - the video player of Strawberry.exe (the object [0x50c590], vtable 0x4bc070, 0x1c bytes; docs/VIDEO.md):
 * App's state 2 (App::BootStep 0x401f20) plays StrawData\Videos\N.avi through it, the logos 0..3 at the start and the
 * bonus area's trailer (10, or 20 in French). The original builds a DirectShow graph (Video::Play 0x432fb0) whose
 * window covers the game's; here src/avi.c decodes, the sound goes to a mixer channel of src/audio.c and the picture
 * is handed to the caller to draw.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef VIDEO_H
#define VIDEO_H
#include <stdint.h>
#include <wchar.h>

typedef struct Video Video;

/* new + slot 1 (0x432db0, 0x432e90): opens path with the volume v (slot 9 0x432f70: App's [0x4cb018] x 0.01, the music
 * volume read at the boot). 1 = playing can start, -2 = the file is missing (VFW_E_NOT_FOUND), -1 = it cannot be
 * played; *out is NULL unless 1 */
int video_open(Video **out, const wchar_t *path, float v);
/* slot 2 (0x432ed0): IMediaControl::Run the first time; App::BootStep calls it every frame it neither ends nor skips */
void video_run(Video *p);
/* slot 3 (0x432f10): 1 once EC_COMPLETE has come, the picture and the sound both at their end */
int video_done(Video *p);
/* 0x432e00: Stop, the graph released, the object deleted */
void video_close(Video *p);
/* the picture due now (BGRA, top-down, w x h); *serial changes when it does. NULL before Run */
const uint32_t *video_picture(Video *p, int *w, int *h, int *serial);
/* seconds since Run, without the time it was paused */
double video_time(const Video *p);
/* ours: the clock, and with it the picture, and the sound stand (1) or go on (0): the window without the focus */
void video_pause(Video *p, int on);

#endif
