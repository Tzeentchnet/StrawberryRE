/* ekovm.h - the EKO CODE script VM of Strawberry Shortcake: The Sweet Dreams Game (Strawberry.exe, FR/Nordic disc).
 *
 * Derived from jjmhalew/WoodyRE src/ekovm.h (GPL-3.0-or-later), the same VM in Woody Woodpecker (2001). Changes for
 * Strawberry.exe (docs/VM.md): 65 opcode slots and op 64 SENDNOW, a 1024-record queue drained by the host after each
 * round-2 init object and after each tick, the init split into VM::InitPass1 / VM::InitNext, the sorted wake list, DURING
 * inserted at the head, the per-tick re-mark of volumes the player is in, srand(1) at each level load.
 *
 * Addresses are Strawberry.exe: loader 0x447b20/0x447bf0, opcode table 0x4480f0 (slots at 0x51f4d0), interpreter
 * 0x4480b0, init 0x447e60 + 0x447fa0, tick 0x447880, queue 0x449880 (records at 0x51f640), timer lists 0x449cf0..0x44a140,
 * volume/collision helpers 0x449460..0x449cb0 and 0x44a150..0x44a4d0.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef EKOVM_H
#define EKOVM_H

#include <stdint.h>
#include <stddef.h>

#define EKO_NUM_OPS       65     /* VM::Step 0x4480b0: cmp ecx, 0x41 / jae stop */
#define EKO_MAX_MSGS      1024   /* 0x400 records of 48 bytes (0x449880, "Trop de mesages a l'init") */
#define EKO_MAX_MSG_ARGS  10     /* 48-byte record: id, nargs, 10 args */
#define EKO_MAX_WAKE      1001   /* 0x447850: appends while count <= 0x3e8 */
#define EKO_MAX_TIMERS    1000   /* MAX_DELAY (0x449d40); the DURING pool is the same size */
#define EKO_MAX_ACTORS    500    /* actor-entry pool of the volume/collision lists */
#define EKO_STACK         1024
/* PUSHSTR pushes a char* into the loaded file in the exe (0x4483a0). A 64-bit port cannot keep pointers on the int32
 * stack, so it pushes EKO_STR_TAG | index; the message handlers get the text back with eko_str() */
#define EKO_STR_TAG       0x7f000000u

typedef struct {
    uint32_t id;
    uint32_t nargs;
    uint32_t args[EKO_MAX_MSG_ARGS];
} EkoMsg;

/* actor entry in a volume / collision list: {next, actor, flags} */
typedef struct EkoActorEntry {
    struct EkoActorEntry *next;
    uint32_t actor;
    uint32_t flags;
} EkoActorEntry;

/* world_volume slot (16 bytes in the exe: count u16, flags u16, time, watch, list at +0xc) */
typedef struct {
    uint16_t count;
    uint16_t flags;
    uint32_t time;          /* frame of the last event */
    const uint32_t *watch;  /* [count][obj ids...] inside the code image */
    EkoActorEntry *list;
    uint32_t stamp;         /* frame stamp of the changed list (0x51f618) */
} EkoVolume;

/* world_collision slot (12 bytes: count u16, flags u8 at +2, flags2 u8 at +3, watch +4, list +8) */
typedef struct {
    uint16_t count;
    uint8_t flags;
    uint8_t flags2;
    const uint32_t *watch;
    EkoActorEntry *list;
    uint32_t stamp;
} EkoCollision;

typedef struct {
    int32_t time;           /* absolute VM time (1/100 s) */
    uint32_t target;        /* code index */
} EkoTimer;

typedef struct EkoVM EkoVM;
typedef void (*EkoMsgCallback)(EkoVM *vm, const EkoMsg *msg, void *user);
typedef void (*EkoWarnCallback)(EkoVM *vm, const char *text, void *user);

struct EkoVM {
    /* code image */
    uint32_t *w; size_t nwords;
    uint32_t nobj; const uint32_t *objs; uint32_t base;
    uint32_t nvars; int32_t *varval; const uint32_t **varwatch;
    uint32_t nvol;  EkoVolume *vol;
    uint32_t nstr;  const char **str;
    uint32_t ncol;  EkoCollision *col;
    uint32_t compiler_version;

    /* execution state */
    int32_t stack[EKO_STACK]; int sp;
    uint8_t bstack[EKO_STACK]; int bsp;
    int32_t globals[2];
    int32_t time;           /* 0x51f5d4: set by the host (the game sets it after each tick, for the next one) */
    uint32_t frame;         /* 0x4cb454: 1 at process start, +1 per tick, never reset by a level load */
    int stop;
    int error;              /* stack over/underflow, bad opcode, runaway */

    /* outgoing queue (script -> game), drained by the host: eko_msg_count / eko_msg_get / eko_msg_reset */
    EkoMsg msgs[EKO_MAX_MSGS]; int nmsgs;
    int warned_too_many_msgs;

    /* timers: delays sorted by time (0x5304a0 list), durings newest first (0x533b74 list) */
    EkoTimer delays[EKO_MAX_TIMERS];  int ndelays;
    EkoTimer durings[EKO_MAX_TIMERS]; int ndurings;

    /* wake lists (double buffered, 0x4cb458/0x4cb45c) and per-object stamps */
    uint32_t wake_a[EKO_MAX_WAKE], wake_b[EKO_MAX_WAKE];
    uint32_t *wake_cur, *wake_run; int nwake_cur, nwake_run;
    uint32_t *stamp;        /* 0x51f614: per object, frame it last ran in */
    uint32_t *msgmask;      /* 0x51f610: per object, message flag bits */
    uint32_t *changed_vol;  int nchanged_vol;   /* 0x51f61c / 0x51f620 */
    uint32_t *changed_col;  int nchanged_col;   /* 0x51f628 / 0x51f62c */
    EkoActorEntry actor_pool[EKO_MAX_ACTORS]; EkoActorEntry *actor_free;
    uint32_t last_perso_vol, last_perso_col;   /* 0x533b7c / 0x533b80 */
    int warned_cut;
    uint32_t init_next;     /* 0x51f5e8: next object of init round 2 */

    /* statistics (0x51f4a8..0x51f4c8) */
    uint32_t stat_objects_run, stat_objects_total, stat_msgs_out, stat_msgs_total,
             stat_delays_run, stat_durings_run;

    /* host hooks */
    EkoMsgCallback on_now;  /* SENDNOW (op 64): called at once, from inside the run; also in init pass 1 */
    EkoWarnCallback on_warn;
    /* RANDOM (op 62), before its rand(): the game's engine draws from the same CRT rand() between ticks, so a replay
     * of a live trace sets the seed the original had at that op here (crt_srand); NULL: rand() as it stands */
    void (*on_random)(EkoVM *vm, void *user);
    void *user;
};

/* lifecycle */
int  eko_load(EkoVM *vm, const void *data, size_t size);   /* 0 on success */
void eko_free(EkoVM *vm);
void eko_init_pass1(EkoVM *vm);           /* 0x447e60: every object once, its queued messages thrown away */
int  eko_init_next(EkoVM *vm);            /* 0x447fa0: one object of round 2; 0 once all have run. The host drains the
                                           * queue after each call that returns 1 (MainLoad 0x406e30) */
int  eko_tick(EkoVM *vm);                 /* 0x447880: returns the number of woken objects run. Set vm->time first */
void eko_run(EkoVM *vm, uint32_t pc);     /* 0x4480b0 */

/* engine -> VM */
void eko_set_var(EkoVM *vm, uint32_t var, int32_t value);          /* 0x4493e0 (callback 100) */
void eko_vol_enter(EkoVM *vm, uint32_t vol, uint32_t actor);       /* 0x449950 (101) -> 0x44a150 */
void eko_vol_leave(EkoVM *vm, uint32_t vol, uint32_t actor);       /* 0x449a20 (102) -> 0x44a1d0 */
void eko_vol_in(EkoVM *vm, uint32_t vol, uint32_t actor);          /* 0x4499c0 (103) -> 0x44a190 */
void eko_vol_perso_enter(EkoVM *vm, uint32_t vol, uint32_t actor); /* 0x449ab0 -> 0x44a240 */
void eko_vol_perso_in(EkoVM *vm, uint32_t vol, uint32_t actor);    /* 0x449af0 -> 0x44a290 */
void eko_vol_perso_leave(EkoVM *vm, uint32_t vol, uint32_t actor); /* 0x449b30 -> 0x44a2b0 */
void eko_col_perso_press(EkoVM *vm, uint32_t col, uint32_t actor); /* 0x449b70 -> 0x44a400 */
void eko_col_perso_in(EkoVM *vm, uint32_t col, uint32_t actor);    /* 0x449bb0 -> 0x44a440 */
void eko_col_perso_unpress(EkoVM *vm, uint32_t col, uint32_t actor);/* 0x449bf0 -> 0x44a460 */
void eko_col_press(EkoVM *vm, uint32_t col, uint32_t actor);       /* 0x449c30 -> 0x44a350 */
void eko_col_in(EkoVM *vm, uint32_t col, uint32_t actor);          /* 0x449c70 -> 0x44a380 */
void eko_col_unpress(EkoVM *vm, uint32_t col, uint32_t actor);     /* 0x449cb0 -> 0x44a3c0 */
void eko_msgmask_set(EkoVM *vm, uint32_t obj, uint32_t bits);      /* 0x4495a0 */
void eko_msgmask_clear(EkoVM *vm, uint32_t obj, uint32_t bits);    /* 0x4495e0 */
int  eko_vol_has_actor_f1(EkoVM *vm, uint32_t vol, uint32_t actor);/* 0x449570 -> 0x44a210 */
void eko_actor_leave_all(EkoVM *vm, uint32_t actor);               /* 0x449730 */
void eko_cancel_delays(EkoVM *vm, uint32_t obj);                   /* 0x449e40 */
uint32_t eko_obj_of(const EkoVM *vm, uint32_t pc);                 /* 0x4497a0 */
static inline const char *eko_str(const EkoVM *vm, uint32_t v)     /* a PUSHSTR value -> its text, else NULL */
{
    return (v & 0xff000000u) == EKO_STR_TAG && (v & 0xffffffu) < vm->nstr ? vm->str[v & 0xffffffu] : NULL;
}

/* a message's int argument times a float constant as the handlers compute it: fild (exact) then fmul, rounded once
 * to 24 bits (e.g. 373's 0x45c853). (float)i * k rounds i first when |i| > 2^24 (a script's 99999999 becomes 1e8);
 * the double product is exact for |i| < 2^29 */
static inline float eko_arg_k(uint32_t arg, float k) { return (float)((double)(int32_t)arg * k); }

/* outgoing queue (Game::DrainMessages 0x402640: count 0x4498d0, record i 0x4498e0, reset 0x4498f0) */
static inline int eko_msg_count(const EkoVM *vm) { return vm->nmsgs; }
static inline const EkoMsg *eko_msg_get(const EkoVM *vm, int i) { return &vm->msgs[i]; }
static inline void eko_msg_reset(EkoVM *vm) { vm->nmsgs = 0; }

extern const char *eko_opcode_names[EKO_NUM_OPS];

#endif
