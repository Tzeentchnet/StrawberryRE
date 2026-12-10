#!/usr/bin/env python3
# animcmp.py - the player's animation requests in the ORIGINAL Strawberry.exe and in StrawberryRE.exe --view, side by
# side. The original runs under tools/vmtrace.py (its level warp) with breakpoints on her choice 0x47c6c0, which posts
# one request a frame to her controller (+0x7dc), and on the idle pick 0x47d080. Logged are the request playing
# (controller +0x50) each time it changes, with the VM time, and the CRT rand() seed before each fidget pick. Then
# StrawberryRE.exe --view LEVEL --time S --anim-log FILE runs the level's code with src/player.c for the same time
# and logs the same lines. Written for ROADMAP Phase 5 (docs/FORMAT_ANI.md §9).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/animcmp.py LEVEL [GAME_DIR] [--seconds N] [--out DIR] [--exe PATH] [--view-only]
  LEVEL: Garden, Level_01..08, MG_01..06. N: seconds of level time to compare (default 60).
  Writes DIR/anim_orig_LEVEL.txt and DIR/anim_view_LEVEL.txt (default out/shots), then compares them.
  --view-only: keep the original's log from an earlier run.

Each pick is checked on both sides against the formula of 0x47d080: the seed gives rand() % 3 (the voice), then the
tool's draw (1: rand() % 2 -> 1, 2; 2: rand() % 4 -> 1, 2, else 3; 3: the same with 4; 4: rand() % 3 -> 0, 1, 2), and
the request that follows must be 41 + that. The two seeds differ in general: the engine draws from the same rand()
between frames, so the picks may differ while each follows the formula.
The original's idle count starts while the level's "confirm" screen is up (the VM is paused but her update runs); the
viewer starts it at VM time 0. The log gives the original's count at its first tick ('idle0')."""
import argparse
import difflib
import os
import struct
import subprocess
import sys
import time

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402

BP_CHOICE = 0x47c6c0       # her animation choice (ecx = player), once per frame, before the post and the tick
BP_PICK = 0x47d126         # 0x47d080: the frame that crosses 3 s, before rand() % 3 (esi = player)
APP = 0x534cf0             # [App]: +0x3f0 progress, +0x3f4 all unlocked (0x4509af)


def f32(dbg, a):
    b = dbg.read(a, 4)
    return struct.unpack('<f', b)[0] if len(b) == 4 else float('nan')


def run_original(a, path):
    st = {'lvl': False, 'cur': None, 'started': False, 'first': True, 'done': False}
    out = open(path, 'w')

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            return old_load(ctx)

        def on_choice(ctx):
            if not st['lvl'] or st['done']:
                return
            p = ctx.Ecx
            t = dbg.u32(vmtrace.VAR_TIME)
            if st['first']:
                app = dbg.u32(APP)
                out.write('player 198=%g tool=%d fidget=%d progress=%d unlocked=%d\n'
                          % (f32(dbg, p + 0x198), dbg.u32(p + 0xba8), dbg.u32(p + 0x7f8),
                             dbg.u32(app + 0x3f0) if app else -1, dbg.u32(app + 0x3f4) if app else -1))
                st['first'] = False
            if t and not st['started']:
                out.write('idle0 %.4f land %.4f\n' % (f32(dbg, p + 0x270), f32(dbg, p + 0x278)))
                st['started'] = True
            c = dbg.u32(p + 0x7dc)
            cur = dbg.u32(c + 0x50) if c else None
            if cur is not None and cur != st['cur']:
                out.write('REQ %d %d\n' % (t, cur if cur < 0x80000000 else cur - (1 << 32)))
                st['cur'] = cur
            if t > a.seconds * 100:
                st['done'] = True
                out.flush()
                dbg.kill()

        def on_pick(ctx):
            if st['lvl']:
                out.write('PICK %d %08x %d\n' % (dbg.u32(vmtrace.VAR_TIME), dbg.u32(vmtrace.VAR_HOLDRAND),
                                                 dbg.u32(ctx.Esi + 0xba8)))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_CHOICE] = on_choice
        dbg.pre_bps[BP_PICK] = on_pick

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_anim_%s.txt' % a.level)]
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    info, reqs, picks = {}, [], []
    for line in open(path):
        w = line.split()
        if not w:
            continue
        if w[0] == 'REQ':
            reqs.append((int(w[1]), int(w[2])))
        elif w[0] == 'PICK':
            picks.append((int(w[1]), int(w[2], 16), int(w[3])))
        elif w[0] == 'player':
            info.update(kv.split('=') for kv in w[1:])
        elif w[0] == 'idle0':
            info['idle0'] = w[1]
    return info, reqs, picks


def rand(seed):
    seed = (seed * 214013 + 2531011) & 0xffffffff
    return seed, (seed >> 16) & 0x7fff


def expected_fidget(seed, tool):
    """the request 0x47d080 posts after a pick from this seed"""
    seed, _ = rand(seed)   # rand() % 3: the voice
    seed, r = rand(seed)
    f = {1: lambda r: 2 if r % 2 else 1,
         2: lambda r: {1: 1, 2: 2}.get(r % 4, 3),
         3: lambda r: {1: 1, 2: 2}.get(r % 4, 4),
         4: lambda r: r % 3}.get(tool)
    return 41 + f(r) if f else None


def check_picks(name, reqs, picks):
    bad = 0
    for t, seed, tool in picks:
        want = expected_fidget(seed, tool)
        got = next((r for tt, r in reqs if tt >= t and 41 <= r <= 45), None)
        if want is not None and got != want:
            bad += 1
            print('  %s: the pick at %d (seed %08x, tool %d) should give %d, then %s plays' % (name, t, seed, tool,
                                                                                          want, got))
    return bad


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=60)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'anim_orig_%s.txt' % a.level)
    view = os.path.join(a.out, 'anim_view_%s.txt' % a.level)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    info, _, _ = load(orig)
    cmd = [exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
           '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view]
    if info.get('tool') == '0':
        cmd.append('--early-save')
    rc = subprocess.call(cmd)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))

    oi, oreq, opick = load(orig)
    vi, vreq, vpick = load(view)
    print('%s: the original: +0x198 = %s, tool %s, progress %s, idle count at the first tick %s s' % (
        a.level, oi.get('198'), oi.get('tool'), oi.get('progress'), oi.get('idle0')))
    t_end = int(a.seconds * 100)

    def norm(reqs):
        """the requests that last: -1 (a controller reset, e.g. her landing at the start) and all but the last one of
        the confirm screen (time 0) left out, repeats merged"""
        out = []
        for i, (t, r) in enumerate(reqs):
            if r < 0 or t > t_end or (t == 0 and i + 1 < len(reqs) and reqs[i + 1][0] == 0):
                continue
            if out and out[-1][1] == r:
                continue
            out.append((t, r))
        return out
    oreq, vreq = norm(oreq), norm(vreq)

    def kind(r):
        return 'fidget' if 41 <= r <= 45 else r
    # aligned by kind (difflib): a request one side has and the other has not (the original's first-frame 1, its
    # landing's 0) shifts the rest by one instead of failing it
    pairs = []
    sm = difflib.SequenceMatcher(None, [kind(r) for _, r in oreq], [kind(r) for _, r in vreq], autojunk=False)
    for op, i1, i2, j1, j2 in sm.get_opcodes():
        if op == 'equal':
            pairs += [(oreq[i1 + k], vreq[j1 + k]) for k in range(i2 - i1)]
        else:
            pairs += [(o, None) for o in oreq[i1:i2]] + [(None, v) for v in vreq[j1:j2]]
    n = len(pairs)
    same = 0
    print('  %-22s %-22s' % ('original (time req)', 'viewer'))
    for o, v in pairs:
        mark = ''
        if o and v:
            same += 1
            mark = '' if o[1] == v[1] else '  (other fidget)'
            if abs(o[0] - v[0]) > 2:
                mark += '  %+.2f s' % ((v[0] - o[0]) / 100)
        else:
            mark = '  <- only here'
        print('  %-22s %-22s%s' % ('%6d %3d' % o if o else '-', '%6d %3d' % v if v else '-', mark))
    bad = check_picks('original', oreq, opick) + check_picks('viewer', vreq, vpick)
    print('%s: %d of %d requests of the same kind, aligned in order; picks: %d in the original, %d in the viewer, %d off the '
          'formula' % (a.level, same, n, len(opick), len(vpick), bad))


if __name__ == '__main__':
    main()
