#!/usr/bin/env python3
# dialcmp.py - the dialogues of type 110 (a friend's card shown in front of the camera) in the ORIGINAL Strawberry.exe
# and in StrawberryRE.exe --view, side by side. The original runs under tools/vmtrace.py (its level warp) with
# breakpoints on the card holder's code 0x45c4a0..0x45ce00: the start 0x45c6c0 (message 373), the talk and the reset
# of the friend's face (0x45cdb0, 0x45cd60), the queued clips (0x45cbdc), the outro (0x45c750) and the end (0x45c604),
# the pose blender's start 0x442390, and the card's placement 0x45c920 (the camera it read and the matrix it wrote).
# StrawberryRE.exe --view LEVEL --time S --anim-log FILE writes the same lines (src/dialog.c). Written for ROADMAP
# Phase 5 (docs/DIALOG.md).
# Both sides also write a DX line at each placement once the card is posed (0x45cb6d): the holder's state +0x28c, the
# intro's timer +0x290 and the hold +0x294, the game's dt [0x55a110], the camera 0x45c920 read (fov, eye, rows) and
# the card's +0xc, axes +0x34.. and scales +0x58.., the floats as raw words (the viewer with --dial-log); under
# --frames they are compared frame by frame (compare_x).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/dialcmp.py LEVEL [GAME_DIR] [--seconds N] [--out DIR] [--exe PATH] [--view-only]
  LEVEL: Garden, Level_02, Level_03, Level_06, ... N: seconds of level time (default 20).
  Writes DIR/dial_orig_LEVEL.txt and DIR/dial_view_LEVEL.txt (default out/shots), then compares them.

Lines (time in 1/100 s of VM time):
  DSTART t owner card i hold      373: card i, held hold s after its intro (373's t x 0.01 - 1, at least 0)
  DTALK t owner card / DRESET t owner card    the friend's face talks (0x45cdb0) / is reset (0x45cd60)
  DQUEUE t owner card anim        a clip of 375 starts (0x435d70 with 1020 queued)
  DOUTRO t owner card / DEND t owner card     clip 1023 starts / the card is detached
  DBLEND t inst dur               0x442390: a 0.3 s blend asked for on inst's pose
  DCAM t fov px py pz c00 .. c22  the camera 0x45c920 read (once a second)
  DCARD t card px py pz r00 .. r22 sx sy sz   the matrix it wrote (once a second)
  DX t holder card state intro hold dt fov eye c0 c1 c2 pos ax0 ax1 ax2 sc   each placement, raw words
  --frames: the viewer runs the original's frames (a fresh run's trace_dial_LEVEL.txt has them) and the DX lines are
  paired frame by frame."""
import argparse
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402

BP_START = 0x45c6c0    # ecx = holder, [esp+4] = i, [esp+8] = hold
BP_TALK = 0x45cdb0     # ecx = holder
BP_RESET = 0x45cd60    # ecx = holder
BP_QUEUE = 0x45cbdc    # 0x45cb80 at its call 0x435d70: [esp] card, [esp+8] anim
BP_OUTRO = 0x45c750    # ecx = holder
BP_END = 0x45c604      # 0x45c5c0 after the detach 0x413b10; esi = holder
BP_BLEND = 0x442390    # ecx = the blender (its +0 the instance), [esp+4] = the time
BP_CAM = 0x45ca54      # 0x45c920 after the re-cell: [esp+8] fov, [esp+0x10] position, [esp+0x1c] 3x3; esi = holder
BP_CARD = 0x45cb6d     # 0x45c920 after the pose (slot 3); esi = holder
VAR_GDT = 0x55a110     # the game's dt
DX = ['state', 'intro', 'hold', 'dt', 'fov'] + ['eye%d' % k for k in range(3)] + ['c%d%d' % (k // 3, k % 3)
                                                                             for k in range(9)] + \
    ['pos%d' % k for k in range(3)] + ['ax%d%d' % (k // 3, k % 3) for k in range(9)] + ['sc%d' % k for k in range(3)]


def f32(dbg, a):
    b = dbg.read(a, 4)
    return struct.unpack('<f', b)[0] if len(b) == 4 else float('nan')


def fl(dbg, a, n):
    return ' '.join('%.4f' % f32(dbg, a + 4 * k) for k in range(n))


def run_original(a, path):
    st = {'lvl': False, 'done': False, 'cam': -1000, 'card': -1000, 'camw': None}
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

        def slot(o):
            return dbg.u32(o + 4) & 0xffffff if o else -1

        def live():
            return st['lvl'] and not st['done']

        def on_start(ctx):
            if live():
                h = ctx.Ecx
                i = dbg.u32(ctx.Esp + 4)
                card = dbg.u32(h + 0x16c + 4 * i)
                out.write('DSTART %d %d %d %d %.4f\n' % (now(), slot(h), slot(card), i, f32(dbg, ctx.Esp + 8)))

        def holder_line(tag, reg, own=None):
            def f(ctx):
                if live():
                    h = getattr(ctx, reg)
                    t = tag
                    if own is not None and dbg.u32(ctx.Esp) != own:
                        t = 'V' + tag[1:]   # the voice controller's 0x4718b0 .. 0x471ec0
                    out.write('%s %d %d %d\n' % (t, now(), slot(h), slot(dbg.u32(h + 0x288))))
            return f

        def on_queue(ctx):
            if live():
                out.write('DQUEUE %d %d %d %d\n' % (now(), slot(ctx.Esi), slot(dbg.u32(ctx.Esp)),
                                                    dbg.u32(ctx.Esp + 8)))

        def on_blend(ctx):
            if live():
                b = ctx.Ecx
                if f32(dbg, b + 0xc) == f32(dbg, b + 0x10):
                    return
                out.write('DBLEND %d %d %.4f\n' % (now(), slot(dbg.u32(b)), f32(dbg, ctx.Esp + 4)))

        def on_cam(ctx):
            if live():
                st['camw'] = struct.unpack('<13I', dbg.read(ctx.Esp + 8, 4) + dbg.read(ctx.Esp + 0x10, 48))
                t = now()
                if t - st['cam'] >= 100:
                    st['cam'] = t
                    out.write('DCAM %d %.4f %s %s\n' % (t, f32(dbg, ctx.Esp + 8), fl(dbg, ctx.Esp + 0x10, 3),
                                                       fl(dbg, ctx.Esp + 0x1c, 9)))

        def on_card(ctx):
            if live():
                t = now()
                h, c = ctx.Esi, dbg.u32(ctx.Esi + 0x288)
                hw = struct.unpack('<3I', dbg.read(h + 0x28c, 12))
                cw = struct.unpack('<3I', dbg.read(c + 0xc, 12)) + struct.unpack('<12I', dbg.read(c + 0x34, 48))
                if st['camw'] is not None:
                    out.write('DX %d %d %d %d %s\n' % (t, slot(h), slot(c), hw[0], ' '.join(
                        '%08x' % u for u in hw[1:] + (dbg.u32(VAR_GDT),) + st['camw'] + cw)))
                if t - st['card'] >= 100:
                    st['card'] = t
                    c = dbg.u32(ctx.Esi + 0x288)
                    out.write('DCARD %d %d %s %s %s\n' % (t, slot(c), fl(dbg, c + 0xc, 3), fl(dbg, c + 0x34, 9),
                                                          fl(dbg, c + 0x58, 3)))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_START] = on_start
        dbg.pre_bps[BP_TALK] = holder_line('DTALK', 'Ecx', 0x45c68b)     # from the tick 0x45c5c0
        dbg.pre_bps[BP_RESET] = holder_line('DRESET', 'Ecx', 0x45c7b7)   # from the outro 0x45c750
        dbg.pre_bps[BP_QUEUE] = on_queue
        dbg.pre_bps[BP_OUTRO] = holder_line('DOUTRO', 'Ecx')
        dbg.pre_bps[BP_END] = holder_line('DEND', 'Esi')
        dbg.pre_bps[BP_BLEND] = on_blend
        dbg.pre_bps[BP_CAM] = on_cam
        dbg.pre_bps[BP_CARD] = on_card

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_dial_%s.txt' % a.level)]
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    ev = []
    for line in open(path):
        w = line.split()
        if w and w[0].startswith('D') and len(w) >= 2:
            ev.append((w[0], int(w[1]), w[2:]))
    return ev


def check_cards(oall, vall):
    """0x45c920's matrix recomputed from the camera it read (dialog_place's formula, in Python) against the matrix it
    wrote: the original's pairs check the formula, the viewer's the port"""
    import math

    def place(cam):
        fov, eye, c = cam[0], cam[1:4], [cam[4:7], cam[7:10], cam[10:13]]
        s = math.tan(fov * math.pi / 360) / math.tan(0.30543258413672447)
        pos = [eye[r] + 100 * s * c[0][r] - 190 * s * c[1][r] + 540 * c[2][r] for r in range(3)]
        return pos + [-x for x in c[0]] + c[2] + c[1] + [s, 1.0, s]

    for name, ev in (('original', oall), ('viewer', vall)):
        cams = {e[1]: [float(x) for x in e[2]] for e in ev if e[0] == 'DCAM'}
        worst, n = 0.0, 0
        for e in ev:
            if e[0] != 'DCARD' or e[1] not in cams:
                continue
            got = [float(x) for x in e[2][1:]]
            want = place(cams[e[1]])
            worst = max(worst, max(abs(a - b) for a, b in zip(got, want)))
            n += 1
        if n:
            print('%s: %d card matrices against their camera, largest difference %.4f' % (name, n, worst))


def load_x(path):
    """the DX lines: {(card, VM time, nth placement at that time): [state, then the raw words]}"""
    rows, nth = {}, {}
    for line in open(path):
        if not line.startswith('DX '):
            continue
        w = line.split()
        if len(w) != 4 + len(DX):
            continue
        t, c = int(w[1]), int(w[3])
        n = nth[(c, t)] = nth.get((c, t), -1) + 1
        rows[(c, t, n)] = [int(w[4])] + [int(x, 16) for x in w[5:]]
    return rows


def compare_x(level, orig, view, show=5):
    """under --frames the viewer runs the original's frames: each placement's DX line against the original's, from
    the first after the VM's time 10, every field exact"""
    def txt(i, u):
        return '%d' % u if i == 0 else '%.9g' % struct.unpack('<f', struct.pack('<I', u))[0]
    o, v = load_x(orig), load_x(view)
    if not o:
        print('%s: no DX lines in the original\'s log (a run from before 2026-12-17)' % level)
        return
    ks = [k for k in sorted(o, key=lambda k: (k[1], k[0], k[2])) if k[1] > 10 and k in v]
    exact, count, first = 0, {}, {}
    for k in ks:
        bad = [i for i in range(len(DX)) if o[k][i] != v[k][i]]
        if not bad:
            exact += 1
            continue
        for i in bad:
            count[i] = count.get(i, 0) + 1
            first.setdefault(i, k[1])
        if show > 0:
            show -= 1
            print('  card %d at %d.%d: %s' % (k[0], k[1], k[2], ' '.join(
                '%s %s/%s' % (DX[i], txt(i, o[k][i]), txt(i, v[k][i])) for i in bad)))
    print('  DX: %d placements of the original after 10, %d of the viewer, %d paired' % (
        sum(1 for k in o if k[1] > 10), sum(1 for k in v if k[1] > 10), len(ks)))
    for k in sorted(set(o) ^ set(v), key=lambda k: (k[1], k[0], k[2]))[:show]:
        if k[1] > 10:
            print('  only in the %s: card %d at %d.%d' % ('original' if k in o else 'viewer', k[0], k[1], k[2]))
    print('%s: the DX lines equal in %d of %d placements%s' % (level, exact, len(ks), ''.join(
        '; %s in %d (from %d)' % (DX[i], count[i], first[i]) for i in sorted(count))))


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=20)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'dial_orig_%s.txt' % a.level)
    view = os.path.join(a.out, 'dial_view_%s.txt' % a.level)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    rc = subprocess.call([exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
                          '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view] +
                         (['--dial-log'] if a.frames else []),
                         stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    oall, vall = load(orig), load(view)
    cards = {e[2][1] for e in oall + vall if e[0] == 'DSTART'}
    keep = ('DSTART', 'DTALK', 'DRESET', 'DQUEUE', 'DOUTRO', 'DEND')
    o = [e for e in oall if e[0] in keep or (e[0] == 'DBLEND' and e[2][0] in cards)]
    v = [e for e in vall if e[0] in keep or (e[0] == 'DBLEND' and e[2][0] in cards)]
    voice = [e for e in oall if e[0] in ('VTALK', 'VRESET')]
    if voice:
        print('the voice controller (not ported): %d talks, %d resets, the first at %.2f s' % (
            sum(1 for e in voice if e[0] == 'VTALK'), sum(1 for e in voice if e[0] == 'VRESET'), voice[0][1] / 100))
    check_cards(oall, vall)
    print('%s: %d dialogue events in the original, %d in the viewer' % (a.level, len(o), len(v)))
    keyed = {}
    for e in v:
        keyed.setdefault((e[0], tuple(e[2])), []).append(e[1])
    same = 0
    for tag, t, rest in o:
        ts = keyed.get((tag, tuple(rest)))
        if ts:
            tv = ts.pop(0)
            same += 1
            print('  %-7s %-24s orig %6.2f s  view %6.2f s  (%+.2f)' % (tag, ' '.join(rest), t / 100, tv / 100,
                                                                     (tv - t) / 100))
        else:
            print('  %-7s %-24s orig %6.2f s  view -' % (tag, ' '.join(rest), t / 100))
    for k, ts in keyed.items():
        for tv in ts:
            print('  %-7s %-24s orig -         view %6.2f s' % (k[0], ' '.join(k[1]), tv / 100))
    print('%d of %d the same' % (same, len(o)))
    if a.frames:
        compare_x(a.level, orig, view)


if __name__ == '__main__':
    main()
