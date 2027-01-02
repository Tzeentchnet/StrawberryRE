/* save.h - the game's progress and its save file game.sav (ROADMAP Phase 5, docs/MENU.md §10): the progress object
 * App+0xc0 (0x45ead0 .. 0x45eb90, 0x20 bytes) and the save object App+0xc4 / [0x559e54] (vtable 0x4bd78c on the base
 * 0x471720: four progress slots, two volumes and a pad value a slot), whose PC slots read and write game.sav in the
 * working folder (0x45ed70, 0x45eca0). The file is the object from +4 on, 0xd4 bytes, written as it is; the recomp
 * reads and writes the same bytes.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SAVE_H
#define SAVE_H
#include <stdint.h>
#include <wchar.h>

#define SAVE_VERSION 0x60703u   /* +4: anything else is "Save file %s is obsolete..." (0x45ee05) */
#define SAVE_SLOTS 4

/* the progress, App+0xc0 ([0x55869c]); 0x45ead0 clears it */
typedef struct {
    int32_t level;        /* +0x00: the level index to play next (VM.md §9.1); 0x479cd0 sets it at a level's end */
    int32_t seeds;        /* +0x04: the seeds (0x45eb80); the recipes cost 300/400/200/150 (0x45eaf0, 0x45eb50) */
    int32_t difficulty;   /* +0x08: [0x534cf0]+0x3f4 when a level ends (0x407bcb) */
    uint8_t owned[16];    /* +0x0c: bytes the bonus pages read (0x45eb90: 6..9 the recipes of page 0x28) */
    uint8_t done;         /* +0x1c: set when Level_08 ends at difficulty 4 (0x407ba4) */
    uint8_t pad[3];
} SaveProgress;

/* the save object from +4: what game.sav holds */
typedef struct {
    uint32_t version;              /* +0x04 */
    SaveProgress slot[SAVE_SLOTS]; /* +0x08: 0x4717a0(i) */
    int32_t music[SAVE_SLOTS];     /* +0x88: [0x4d546c] when saved (0x471810, 0x471830) */
    int32_t sfx[SAVE_SLOTS];       /* +0x98: [0x4d5468] (0x471840) */
    float pad[SAVE_SLOTS];         /* +0xa8: the first pad's [0x559fd8]+4 (0x471850, 0x471860) */
    uint8_t rest[0x20];            /* +0xb8 .. +0xd8 (operator new(0xd8), 0x4037eb): nothing reads them; kept */
} SaveFile;

void save_progress_clear(SaveProgress *p);              /* 0x45ead0 */
/* a slot the slot pages show as "Free" (0x482083): level 0 and difficulty 0 */
int save_slot_free(const SaveProgress *p);
/* the save object's slot +0xc (0x45ebf0): 0 when the file opens, else 7 */
int save_check(const wchar_t *path);
/* slot +0x14 (0x45ed70): the file's 0xd4 bytes read over the object; 1 when all of them were there and the version is
 * SAVE_VERSION, else 0 and the object cleared (the original checks the version alone, and keeps what it read) */
int save_read(SaveFile *s, const wchar_t *path);
/* ours: 1 when the file opens but save_read cannot use it (cut short, or of another version) */
int save_damaged(const wchar_t *path);
/* slot +0x10 (0x45eca0): the version set, the 0xd4 bytes written; 1 when all of them are in the file. They go to
 * <path>.partial first, which then takes the file's place; a damaged file (above) is kept as <path>.bak */
int save_write(SaveFile *s, const wchar_t *path);

#endif
