/* voice.h - the voice and subtitle controller (App+0x132c, 0x4718b0 .. 0x471ec0; ROADMAP Phase 5, docs/VOICE.md):
 * a voice line of the table 0x4cfed8 played on the stream [0x50ba54] while its subtitle box (three text lines) slides
 * up from the bottom of the screen; the dialogue holder's speaker ([0x558638], src/dialog.c) talks while it plays.
 * The clock, the states, the talking and the box (its clouds and text, src/text.c) are ported; the sound is not.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef VOICE_H
#define VOICE_H
#include <stdint.h>

#include "text.h"

/* The game's language, App+0x18c (docs/SETUP.md): 0 FRA, 1 ENG (the constructor's, and the language screen's
 * highlighted item), 2 DAN, 3 NOR */
enum { VOICE_FRA, VOICE_ENG, VOICE_DAN, VOICE_NOR };

typedef struct {
    void *user;
    /* 0x45cdb0 (talk = 1) / 0x45cd60 (talk = 0) on the holder [0x558638]: its current card's face; nothing without a
     * holder */
    void (*face)(void *user, int talk);
    int32_t (*get_var)(void *user, uint32_t var);   /* VM::VarEntry 0x449410 */
    void (*set_var)(void *user, uint32_t var, int32_t v);   /* VM::SetVar 0x4493e0 */
    void (*log)(void *user, const char *tag, int32_t a, float f);   /* may be NULL */
} VoiceHost;

typedef struct {
    int32_t state;   /* +0x00: 0 idle, 1 the box comes up, 2 shown, 3 a pause before it goes, 5 it goes down,
                      * 4 a pause before the next line's text */
    float t;         /* +0x08: the state's clock */
    uint8_t starting;   /* +0x0c: a line is queued on the stream, not playing yet */
    uint8_t playing;    /* +0x0d: the line plays */
    float clock;     /* +0x10: m_fTimeSynchroStream, seconds since the line started playing */
    float len;       /* +0x14: the line's length in this language + 0.5 */
    uint32_t text[3];   /* +0x18 .. +0x20: the box's three text ids (the first is the line's id) */
    int32_t var;     /* +0x24: the VM variable that ends the line when it is not 0, -1 = none */
    int32_t portrait;   /* +0x28: 0..5 the portrait 0x49b430 draws by the clouds (message 1063), else none; -1 from
                         * each line's start (0x471ca2), 0 from the ctor (the box is down until a line starts) */
    float box_y;     /* the box's height on the 640 x 480 screen this frame (490 down .. 310 up), before 0x49b430 */
    int placed;      /* 0x49b430 drew the clouds this tick (every state but 0) */
    int shown;       /* the box is up (0x471de0 set its text; 0x4723d0 hides it) */
    int lang;        /* App+0x18c */
    TextBox *box;    /* +0x04: the text box App+0x8c, with its font (NULL: no text) */
    TextFont *font;
    int level;       /* App+0x3f0, the level index (VM.md 9.1) */
} Voice;

void voice_init(Voice *v, int lang, int level);   /* the ctor: all 0, state 0 */
/* 0x471c80, message 1061 [line, text 2, text 3, var] (0x44b275) and the classes 321, 111, 0x4643b0 / 0x4649e0 */
void voice_start(Voice *v, const VoiceHost *h, uint32_t line, uint32_t text2, uint32_t text3, int32_t var);
/* 0x471bc0, message 1064 [line, var] (0x44b252): the line's length + 1.5 s; var (when not -1) = that x 100. 0 when
 * the line is not in the table */
float voice_len(const Voice *v, const VoiceHost *h, uint32_t line, int32_t var);
/* 0x471f20, message 1063 [k] (0x44b29f): the portrait +0x28 = k. No script sends it */
void voice_portrait(Voice *v, int32_t k);
void voice_end(Voice *v, const VoiceHost *h);    /* 0x471e60: the line ends, its box goes */
/* 0x471ec0, message 1062 (0x44b2b7), which the cutscenes send when they are skipped: the box gone at once, a playing
 * line stopped */
void voice_reset(Voice *v, const VoiceHost *h);
void voice_tick(Voice *v, const VoiceHost *h, float dt);   /* 0x4718b0, from 0x44cac0 at the end of the frame */

#endif
