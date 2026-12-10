#!/usr/bin/env python3
# facecmp.py - the faces (eyes and mouth) in the ORIGINAL Strawberry.exe and in StrawberryRE.exe --view, side by side.
# The original runs under tools/vmtrace.py (its level warp) with breakpoints on the face controller's 0x47c090 (the
# frame it gives the eyes or the mouth), before the two rand() of a blink (0x47c35b, the run's length; 0x47c39b, the
# wait), on the event window 0x435200 (whose instance) and on 0x4aa3cc (each CSTM event it sends). Then
# StrawberryRE.exe --view LEVEL --time S --anim-log FILE logs the same lines (src/face.c, src/view.c). Written for
# ROADMAP Phase 5 (docs/FACE.md).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/facecmp.py LEVEL [GAME_DIR] [--seconds N] [--out DIR] [--exe PATH] [--view-only]
  LEVEL: Garden, Level_01..08, MG_01..06. N: seconds of level time (default 30).
  Writes DIR/face_orig_LEVEL.txt and DIR/face_view_LEVEL.txt (default out/shots), then compares them.

The two rand() streams differ (the engine draws from the same rand() as the VM), so each side's blinks are checked
against the formula of 0x47c310 from its own seeds: shut for 0.2 s; a new run of rand() % 8 -> 3, 1..2 -> 2, else 1
blinks; open for 0.1 s inside a run, else (rand() / 32767 + 1) x 2 s. The CSTM events (type 1 footsteps, type 7
faces) and the faces they set follow the clips, so they are compared in time."""
import argparse
import difflib
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402

BP_SET = 0x47c090      # the face's frame k (0..3 eyes, 4..8 mouth); ecx = face, [face] = the owner instance
BP_RUN = 0x47c35b      # 0x47c310 at its call 0x41ffc0(8); esi = face
BP_WAIT = 0x47c39b     # 0x47c310 at its call 0x41fff0(); esi = face
BP_WINDOW = 0x435200   # the event window; ecx = the instance
BP_EVENT = 0x4aa3cc    # 0x4aa350 before it calls the listener: [esp+0x14] clip, +0x18 time, +0x1c type
BP_CHOICE = 0x47c6c0   # her animation choice (ecx = player): her tool, once


def f32(dbg, a):
    b = dbg.read(a, 4)
    return struct.unpack('<f', b)[0] if len(b) == 4 else float('nan')


def run_original(a, path):
    st = {'lvl': False, 'done': False, 'inst': None, 'first': True}
    out = open(path, 'w')

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            return old_load(ctx)

        def now():
            t = dbg.u32(vmtrace.VAR_TIME)
            if t > a.seconds * 100 and not st['done']:
                st['done'] = True
                out.flush()
                dbg.kill()
            return t

        def slot(face):
            return dbg.u32(dbg.u32(face) + 4) & 0xffffff

        def on_set(ctx):
            if not st['lvl'] or st['done']:
                return
            owner = dbg.u32(ctx.Ecx)
            k = dbg.u32(ctx.Esp + 4)
            if dbg.u32(owner + 0x120) < 1 or k > 8:   # 0x47c090 returns at once
                return
            out.write('FACE %d %d %d\n' % (now(), dbg.u32(owner + 4) & 0xffffff, k))

        def on_rand(kind):
            def f(ctx):
                if st['lvl'] and not st['done']:
                    out.write('FRAND %d %d %08x %d\n' % (now(), slot(ctx.Esi), dbg.u32(vmtrace.VAR_HOLDRAND), kind))
            return f

        def on_window(ctx):
            st['inst'] = dbg.u32(ctx.Ecx + 4) & 0xffffff

        def on_event(ctx):
            if st['lvl'] and not st['done']:
                out.write('EV %d %d %d %.4f %d\n' % (now(), st['inst'] if st['inst'] is not None else -1,
                                                     dbg.u32(ctx.Esp + 0x14), f32(dbg, ctx.Esp + 0x18),
                                                     dbg.u32(ctx.Esp + 0x1c)))

        def on_choice(ctx):
            if st['lvl'] and st['first']:
                out.write('player tool=%d slot=%d\n' % (dbg.u32(ctx.Ecx + 0xba8), dbg.u32(ctx.Ecx + 4) & 0xffffff))
                st['first'] = False

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_SET] = on_set
        dbg.pre_bps[BP_RUN] = on_rand(8)
        dbg.pre_bps[BP_WAIT] = on_rand(0)
        dbg.pre_bps[BP_WINDOW] = on_window
        dbg.pre_bps[BP_EVENT] = on_event
        dbg.pre_bps[BP_CHOICE] = on_choice

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_face_%s.txt' % a.level)]
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    info, faces, rands, evs = {}, [], [], []
    for line in open(path):
        w = line.split()
        if not w:
            continue
        if w[0] == 'FACE':
            faces.append((int(w[1]), int(w[2]), int(w[3])))
        elif w[0] == 'FRAND':
            rands.append((int(w[1]), int(w[2]), int(w[3], 16), int(w[4])))
        elif w[0] == 'EV':
            evs.append((int(w[1]), int(w[2]), int(w[3]), float(w[4]), int(w[5])))
        elif w[0] == 'player':
            info.update(kv.split('=') for kv in w[1:])
    return info, faces, rands, evs


def rand(seed):
    seed = (seed * 214013 + 2531011) & 0xffffffff
    return seed, (seed >> 16) & 0x7fff


def check_blinks(name, faces, rands, slack):
    """each slot's shut (1) and open (0) frames against 0x47c310 from the logged seeds. Returns (checked, off, lines)"""
    checked, off, notes = 0, 0, []
    for s in sorted({f[1] for f in faces}):
        fs = [(t, k) for t, sl, k in faces if sl == s and k in (0, 1)]
        rs = {(t, kind): seed for t, sl, seed, kind in rands if sl == s}
        blinks, shut, want = 1, None, None
        for t, k in fs:
            if k == 1:
                if (t, 8) in rs:
                    r = rand(rs[(t, 8)])[1] % 8
                    blinks = 3 if r == 0 else 2 if r < 3 else 1
                if want is not None:
                    checked += 1
                    if abs(t - want) > slack:
                        off += 1
                        notes.append('  %s slot %d: shut at %d, the formula says %d' % (name, s, t, want))
                shut, want = t, None
            elif (t, 0) in rs:   # an open from 0x47c310 (the rests write 0 too, without a rand)
                if shut is not None:
                    checked += 1
                    if abs(t - shut - 20) > slack:
                        off += 1
                        notes.append('  %s slot %d: shut %d .. %d, not 0.2 s' % (name, s, shut, t))
                blinks -= 1
                gap = 0.1 if blinks > 0 else (rand(rs[(t, 0)])[1] / 32767.0 + 1) * 2
                want = t + int(round(gap * 100))
            else:
                want = None
    return checked, off, notes


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=30)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'face_orig_%s.txt' % a.level)
    view = os.path.join(a.out, 'face_view_%s.txt' % a.level)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    oi, ofaces, orands, oevs = load(orig)
    cmd = [exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
           '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view]
    if oi.get('tool') == '0':
        cmd.append('--early-save')
    rc = subprocess.call(cmd, stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    vi, vfaces, vrands, vevs = load(view)

    print('%s: faces set: %d in the original, %d in the viewer (by slot: %s / %s)' % (
        a.level, len(ofaces), len(vfaces),
        ', '.join('%d:%d' % (s, sum(1 for f in ofaces if f[1] == s)) for s in sorted({f[1] for f in ofaces})),
        ', '.join('%d:%d' % (s, sum(1 for f in vfaces if f[1] == s)) for s in sorted({f[1] for f in vfaces}))))
    for name, faces, rands, slack in (('original', ofaces, orands, 4), ('viewer', vfaces, vrands, 1)):
        n, bad, notes = check_blinks(name, faces, rands, slack)
        for line in notes[:12]:
            print(line)
        print('%s: %d blink steps checked against 0x47c310, %d off (within %d/100 s)' % (name, n, bad, slack))

    def evkey(e):
        return (e[2], round(e[3], 3), e[4])
    sm = difflib.SequenceMatcher(None, [evkey(e) for e in oevs], [evkey(e) for e in vevs], autojunk=False)
    same, dt = 0, []
    for op, i1, i2, j1, j2 in sm.get_opcodes():
        if op == 'equal':
            same += i2 - i1
            dt += [vevs[j1 + k][0] - oevs[i1 + k][0] for k in range(i2 - i1)]
        else:
            for e in oevs[i1:i2]:
                print('  only in the original: EV t=%d inst=%d clip %d at %.3f s, type %d' % e)
            for e in vevs[j1:j2]:
                print('  only in the viewer:   EV t=%d slot=%d clip %d at %.3f s, type %d' % e)
    print('%s: CSTM events: %d in the original, %d in the viewer, %d the same in order%s' % (
        a.level, len(oevs), len(vevs), same,
        (', the viewer %+.2f .. %+.2f s from the original' % (min(dt) / 100, max(dt) / 100)) if dt else ''))
    mouth = [(t, s, k) for t, s, k in ofaces if k >= 4], [(t, s, k) for t, s, k in vfaces if k >= 4]
    print('%s: mouth frames set (talking, 0x47c090 4..8): %d in the original, %d in the viewer' % (
        a.level, len(mouth[0]), len(mouth[1])))


if __name__ == '__main__':
    main()
