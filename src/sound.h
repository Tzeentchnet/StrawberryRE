/* sound.h - the sound of Strawberry.exe (ROADMAP Phase 6, docs/SOUND.md): the sound manager [0x50ba54] (ctor 0x42ad60,
 * App+0x54) with its voices, the two WAV streams (the music and the voice lines) and their volume ramps, the game's
 * sound events (the queue [0x54515c], 0x456200 / 0x456300, and the table 0x4ce408), the play helpers 0x45eec0 ..
 * 0x45efc0 (0x45f000), the scripts' messages 1701 .. 1756 (0x42a750) and App's music director App+0x5c (0x456c30,
 * 0x456ce0, 0x407e70). One manager, as the original's singleton; the output is src/audio.c.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SOUND_H
#define SOUND_H
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>

#include "text.h"

/* the start: StrawData's folder, the language's voice folder name (Eng, Fra, Dan, Nor) for the stream's file table
 * 0x4c3478, and the output (0, or no device: everything below still runs, silent) */
void snd_init(const wchar_t *strawdata, const char *lang3, int output);
/* the language page's choice (0x408e5c): that language's voice table (0x4c3190, 0x4c35ec, 0x4c3304, 0x4c3478) */
void snd_set_lang(const char *lang3);
void snd_shutdown(void);
void snd_set_log(FILE *f);              /* the SND lines of tools/soundcmp.py (NULL: none) */
void snd_set_obj_slot(int32_t (*fn)(const void *obj));   /* the logs' object of an event: its slot (+4 & 0xffffff) */
void snd_set_time(int32_t t);           /* the clock the log lines carry (the VM's 1/100 s) */
/* the banks the sample ids point into: 0 the common bank, 1 the level's (0x4282c0: id = bank << 24 | type << 16 | n) */
void snd_set_banks(const TextBank *common, const TextBank *level);

/* the volumes 0..100: [0x4d5468] the sound effects (0x42ce70), [0x4d546c] the music (0x42ce90; 0 pauses the music
 * stream, back from 0 resumes it), the voices min(100, music x 1.2) (0x42cf10, 0x403a80 and the options 0x478cef) */
void snd_volumes(int sfx, int music);
/* App+0 (0x401d60): 1 a game, 0 the front end or a paused game. The manager's +8 (the voices of the other group are
 * silenced), and in the front end the voice line paused (0x42d610(0)) and the music's multiplier back to 1 over
 * 0.5 s (0x42da00(1.0, 0.5)) */
void snd_mode(int game);
/* App::Frame 0x40222b: the voice stream resumed (0x42d6b0(0)) on the first game frame after a pause */
void snd_resume_voice(void);
/* the listener 0x42de70 / 0x42de50: the camera's position and its right, up and forward axes */
void snd_listener(const float pos[3], const float right[3], const float up[3], const float fwd[3]);

/* ---- the frame (0x402b50 from Game::Frame) ---- */
/* App+0x5c's tick 0x456c30 with the game's dt [0x55a110] (0 while paused): the level's music once its wait is over */
void snd_director_tick(float game_dt, int level_index);
/* 0x456ce0(mode): a new mode fades the music out over 0.3 s and waits 0.5 s; 1 the level's music, 2 Bonus.wav, 3..5
 * the jingles. LoadLevel resets the director, then asks for mode 1 */
void snd_director(int mode);
void snd_director_reset(void);
/* 0x456300: the sound events queued this frame, and the chains of those playing (game dt; not while paused) */
void snd_events_tick(float dt);
/* 0x42b380: the voices (their end, distance and group), the streams' timers and volumes, with the timer's dt */
void snd_frame(float dt);

/* ---- the play paths ---- */
/* 0x456200 on [0x54515c]: sound event id (the table 0x4ce408) for an object at pos (obj NULL: 2D); obj is the key of
 * snd_event_stop */
void snd_event(int32_t id, const void *obj, const float *pos);
/* 0x456240(id, obj): the events id of that object stopped (their voices), the queued ones dropped */
void snd_event_stop(int32_t id, const void *obj);
/* 0x45f000(sound, obj, min distance, volume, pitch, loop time, group, pos): pos NULL is 2D; returns the voice or -1 */
int snd_play(uint32_t sample, const float *pos, float mind, float vol, float pitch, float looptime, int group);
static inline void snd_menu(uint32_t sample) { snd_play(sample, 0, 0, 0.5f, 1.0f, 0, 1); }      /* 0x45eec0(s, .5, 1) */
/* 0x42a750: the scripts' 1701..1756 [args, as the VM gives them]; 1701 writes the voice's handle into its var through
 * set_var, 1717 reads an instance's position through inst_pos. Returns 1 when the id is one of the sound's */
int snd_script(uint32_t id, const uint32_t *args, int nargs, const float *(*inst_pos)(void *, uint32_t), void *user,
               void (*set_var)(void *, uint32_t, int32_t));
/* the ambience [0x558600]: 1120 [sample, lo, hi, vol] a sound played every lo .. hi s (rand), 1121 [sample, vol] a
 * loop, 1122 [v] their gain (0 stops the loop); the tick 0x45b9d0 with the game's dt */
void snd_amb_reset(void);
void snd_amb_add(uint32_t sample, float lo, float hi, float vol);
void snd_amb_loop(uint32_t sample, float vol);
void snd_amb_volume(float v);
void snd_amb_tick(float dt);
/* level unload 0x407650: every voice stopped (0x42cdf0), the voice line and the music stopped at once */
void snd_level_end(void);

/* ---- the streams ---- */
void snd_music_play(int idx, int loop);     /* 0x42d300: the file table's entry idx */
void snd_music_stop(float t);               /* 0x42d420: 0 at once, else over t */
void snd_music_pause(float t);              /* 0x42d4d0 */
void snd_music_resume(float t);             /* 0x42d570 */
void snd_music_duck(float mult, float t);   /* 0x42da00: the music's multiplier, ramped over t */
void snd_voice_queue(int idx);              /* 0x42d8d0(idx, 0): the voice line stopped, the next one chosen */
void snd_voice_play(void);                  /* 0x42d910: the queued line starts */
void snd_voice_stop(float t);               /* 0x42da50 */
int snd_voice_playing(void);
int snd_output(void);                       /* 1 when the output runs */
double snd_now(void);                       /* [0x50d174]: the clock the streams' ramps read */
uint32_t snd_event_sample(int32_t id);      /* the queue's vtable +0: event id's sample (0x477e02) */
float snd_event_volume(int32_t id);         /* and its volume in % */
float snd_event_range(int32_t id);          /* and its range r (+0x18): min distance r x 100 */
void snd_set_pitch(int voice, float pitch); /* 0x42e090: a voice's pitch (snd_play's handle) */
void snd_set_volume(int voice, float vol);  /* 0x42e870 (the manager's slot 0x28, mask 0xff): its volume */
void snd_set_pos(int voice, const float pos[3]);   /* a 3D voice's position +0x64, as type 370's slot 4 sets it */
void snd_stop(int voice);                   /* 0x42cb70(voice, 0): stopped, its channels fading out */

#endif
