/* ekorun.c - test harness for the C script VM: load a level's code file, run the init and ticks the way Strawberry.exe
 * does, print the message stream in the format of tools/vmtrace.py so tools/tracecmp.py can diff the two.
 * Derived from jjmhalew/WoodyRE src/ekorun.c (GPL-3.0-or-later). Changes: the Strawberry init (pass 1, then round 2
 * object by object with the queue drained after each, MainLoad 0x406e30), SEND lines at the drain and SENDNOW lines at
 * once, and the replay script below, which also feeds the engine -> VM events of a live trace back in.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * usage: ekorun <code file> [ticks | @script]
 *   ticks: init at time 0, then that many ticks of 1/100 s (default 60).
 *   @script: one command per line, in order (tools/tracecmp.py writes it from a live trace):
 *     init <time>                     VM time when the level loads, then the whole init
 *     tick <time>                     one tick at that VM time, then the drain
 *     ev <anchor> <name> <a> <b>      an engine -> VM call; it is applied once <anchor> messages (SEND and SENDNOW,
 *                                     counted from the start of the script) have been printed, or at its place in the
 *                                     script, whichever comes later. Names: setvar volenter volin volleave pvolenter
 *                                     pvolin pvolleave colpress colin colunpress pcolpress pcolin pcolunpress maskset
 *                                     maskclear leaveall canceldelays
 *     evh <anchor> <name> <a> <b>     the same, for an event the live trace saw after VM::Tick had returned (its
 *                                     TICKEND line): never applied inside eko_tick, even when a SENDNOW of that tick
 *                                     reaches the anchor, but after it and before the drain
 *     rand <seed>                     the CRT rand() seed the original had at one RANDOM op (the engine draws from
 *                                     the same rand()); the n-th RANDOM of the replay starts from the n-th seed
 */
#include "ekovm.h"
#include "crtrand.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char cmd[8]; char name[16]; long anchor; long a, b; int host; } Line;

static Line *g_script; static int g_nscript, g_pos;
static long g_emitted;
static int g_in_tick;        /* inside eko_tick: host-side events (evh) wait */
static uint32_t *g_seeds; static long g_nseeds, g_seed_pos;   /* the rand lines, in order */

static void on_random(EkoVM *vm, void *user)
{
    (void)vm; (void)user;
    if (g_seed_pos < g_nseeds) crt_srand(g_seeds[g_seed_pos++]);
}
static int g_bad_events;

static void print_msg(const char *kind, const EkoMsg *m)
{
    printf("  %s %u [", kind, m->id);
    for (uint32_t i = 0; i < m->nargs; i++) {
        uint32_t a = m->args[i];
        if ((a & 0xff000000u) == EKO_STR_TAG) printf("%s'str:%u'", i ? ", " : "", a & 0xffffffu);
        else if (a >= 0x1000000) printf("%s'0x%x'", i ? ", " : "", a);
        else printf("%s'%d'", i ? ", " : "", (int32_t)a);
    }
    printf("]\n");
}

static void apply_event(EkoVM *vm, const Line *l)
{
    uint32_t a = (uint32_t)l->a, b = (uint32_t)l->b;
    const char *n = l->name;
    if (!strcmp(n, "setvar")) eko_set_var(vm, a, (int32_t)b);
    else if (!strcmp(n, "volenter")) eko_vol_enter(vm, a, b);
    else if (!strcmp(n, "volin")) eko_vol_in(vm, a, b);
    else if (!strcmp(n, "volleave")) eko_vol_leave(vm, a, b);
    else if (!strcmp(n, "pvolenter")) eko_vol_perso_enter(vm, a, b);
    else if (!strcmp(n, "pvolin")) eko_vol_perso_in(vm, a, b);
    else if (!strcmp(n, "pvolleave")) eko_vol_perso_leave(vm, a, b);
    else if (!strcmp(n, "colpress")) eko_col_press(vm, a, b);
    else if (!strcmp(n, "colin")) eko_col_in(vm, a, b);
    else if (!strcmp(n, "colunpress")) eko_col_unpress(vm, a, b);
    else if (!strcmp(n, "pcolpress")) eko_col_perso_press(vm, a, b);
    else if (!strcmp(n, "pcolin")) eko_col_perso_in(vm, a, b);
    else if (!strcmp(n, "pcolunpress")) eko_col_perso_unpress(vm, a, b);
    else if (!strcmp(n, "maskset")) eko_msgmask_set(vm, a, b);
    else if (!strcmp(n, "maskclear")) eko_msgmask_clear(vm, a, b);
    else if (!strcmp(n, "leaveall")) eko_actor_leave_all(vm, a);
    else if (!strcmp(n, "canceldelays")) eko_cancel_delays(vm, a);
    else { if (!g_bad_events++) fprintf(stderr, "unknown event %s\n", n); }
}

/* the events that are next in the script and whose anchor has been reached */
static void apply_due_events(EkoVM *vm)
{
    while (g_pos < g_nscript && g_script[g_pos].cmd[0] == 'e' && g_script[g_pos].anchor <= g_emitted
           && !(g_script[g_pos].host && g_in_tick))
        apply_event(vm, &g_script[g_pos++]);
}

static void emit(EkoVM *vm, const char *kind, const EkoMsg *m)
{
    print_msg(kind, m);
    g_emitted++;
    apply_due_events(vm);
}

static void on_now(EkoVM *vm, const EkoMsg *m, void *user) { (void)user; emit(vm, "SENDNOW", m); }
static void on_warn(EkoVM *vm, const char *s, void *user) { (void)vm; (void)user; fprintf(stderr, "warning: %s\n", s); }

/* Game::DrainMessages 0x402640: every queued record in order, then the queue is emptied. The records are copied first,
 * because an event applied after one of them may run nothing in the VM but the host must not see a moving queue */
static void drain(EkoVM *vm)
{
    int n = eko_msg_count(vm);
    EkoMsg *copy = (EkoMsg *)malloc(sizeof(EkoMsg) * (size_t)(n ? n : 1));
    if (!copy) { fprintf(stderr, "out of memory\n"); exit(1); }
    memcpy(copy, vm->msgs, sizeof(EkoMsg) * (size_t)n);
    eko_msg_reset(vm);
    for (int i = 0; i < n; i++) emit(vm, "SEND", &copy[i]);
    free(copy);
}

static void do_init(EkoVM *vm, int32_t time)   /* LoadLevel 0x406760: srand(1), time, MainLoad 0x406e30 */
{
    crt_srand(1);
    vm->time = time;
    printf("INIT time=%d\n", time);
    eko_init_pass1(vm);
    while (eko_init_next(vm)) drain(vm);
}

static void do_tick(EkoVM *vm, int32_t time, int *total)   /* 0x402600: tick, (deferred retries), drain */
{
    vm->time = time;
    printf("TICK time=%d\n", time);
    g_in_tick = 1;
    *total += eko_tick(vm);
    g_in_tick = 0;
    apply_due_events(vm);                    /* host-side events that a SENDNOW of this tick made due */
    drain(vm);
}

static int load_script(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) { perror(path); return -1; }
    char buf[256]; int cap = 0; long scap = 0;
    while (fgets(buf, sizeof buf, f)) {
        Line l; memset(&l, 0, sizeof l);
        if (sscanf(buf, "%7s", l.cmd) != 1) continue;
        if (!strcmp(l.cmd, "rand")) {
            unsigned long seed;
            if (sscanf(buf, "%*s %lu", &seed) != 1) continue;
            if (g_nseeds == scap) {
                scap = scap ? scap * 2 : 256;
                uint32_t *n = (uint32_t *)realloc(g_seeds, sizeof(uint32_t) * (size_t)scap);
                if (!n) { fclose(f); return -1; }
                g_seeds = n;
            }
            g_seeds[g_nseeds++] = (uint32_t)seed;
            continue;
        }
        if (!strcmp(l.cmd, "init") || !strcmp(l.cmd, "tick")) {
            if (sscanf(buf, "%*s %ld", &l.a) != 1) continue;
        } else if (!strcmp(l.cmd, "ev") || !strcmp(l.cmd, "evh")) {
            if (sscanf(buf, "%*s %ld %15s %ld %ld", &l.anchor, l.name, &l.a, &l.b) < 3) continue;
            l.host = l.cmd[2] == 'h';
        } else continue;
        if (g_nscript == cap) {
            cap = cap ? cap * 2 : 1024;
            Line *n = (Line *)realloc(g_script, sizeof(Line) * (size_t)cap);
            if (!n) { fclose(f); return -1; }
            g_script = n;
        }
        g_script[g_nscript++] = l;
    }
    fclose(f);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: ekorun <code file> [ticks | @script]\n"); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    if (fseek(f, 0, SEEK_END) != 0) {
        perror(argv[1]);
        fclose(f);
        return 1;
    }
    long sz = ftell(f);
    if (sz <= 0 || sz > (64L << 20) || fseek(f, 0, SEEK_SET) != 0) {
        fprintf(stderr, "%s: invalid file size\n", argv[1]);
        fclose(f);
        return 1;
    }
    void *buf = malloc((size_t)sz);
    if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        perror("read");
        free(buf);
        fclose(f);
        return 1;
    }
    fclose(f);
    EkoVM *vm = (EkoVM *)malloc(sizeof *vm);
    if (!vm || eko_load(vm, buf, (size_t)sz) != 0) {
        fprintf(stderr, "%s: not a valid EKO CODE file\n", argv[1]);
        free(buf);
        free(vm);
        return 1;
    }
    vm->on_now = on_now; vm->on_warn = on_warn;
    int ticks = 0, total = 0;
    if (argc > 2 && argv[2][0] == '@') {
        if (load_script(argv[2] + 1) != 0) return 1;
        vm->on_random = on_random;
        while (g_pos < g_nscript) {
            Line *l = &g_script[g_pos++];
            if (!strcmp(l->cmd, "init")) do_init(vm, (int32_t)l->a);
            else if (!strcmp(l->cmd, "tick")) { do_tick(vm, (int32_t)l->a, &total); ticks++; }
            else apply_event(vm, l);                 /* an event whose anchor came before its place */
            apply_due_events(vm);
        }
    } else {
        int n = argc > 2 ? atoi(argv[2]) : 60;
        do_init(vm, 0);
        for (int t = 1; t <= n; t++) { do_tick(vm, t, &total); ticks++; }
    }
    fprintf(stderr, "%s: objects=%u vars=%u volumes=%u strings=%u collisions=%u ticks=%d objects_run=%d delays_run=%u "
            "durings_run=%u messages=%ld seeds=%ld/%ld error=%d sp=%d bsp=%d\n", argv[1], vm->nobj, vm->nvars,
            vm->nvol, vm->nstr, vm->ncol, ticks, total, vm->stat_delays_run, vm->stat_durings_run, g_emitted,
            g_seed_pos, g_nseeds, vm->error, vm->sp, vm->bsp);
    eko_free(vm); free(vm); free(buf); free(g_script); free(g_seeds);
    return 0;
}
