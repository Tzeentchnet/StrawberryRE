#!/usr/bin/env python3
# camcmp.py - the game camera (camera 0's holder: CCactusCameraMotionManager and its motions) in the ORIGINAL
# Strawberry.exe and in StrawberryRE.exe --view, side by side.
# The original runs under tools/vmtrace.py (its level warp) with a breakpoint right after the frame's camera update
# (0x44c833, after 0x40c300 in 0x44bc40): each frame logs the camera as the frame's drawing will see it.
# StrawberryRE.exe --view LEVEL --time S --anim-log FILE writes the same lines after each tick (src/camera.c).
# Written for ROADMAP Phase 5 (docs/CAMERA.md).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/camcmp.py LEVEL [GAME_DIR] [--seconds N] [--out DIR] [--exe PATH] [--view-only] [-v]
  LEVEL: Garden, Level_01, MG_02, ... N: seconds of level time (default 10).
  Writes DIR/cam_orig_LEVEL.txt and DIR/cam_view_LEVEL.txt (default out/shots), then compares them: for each of the
  original's frames, the viewer's camera at the same level time (interpolated between its ticks): the distance
  between the eyes, the angle between the forward axes, the fov; the motion kind at each change.

Lines (time in 1/100 s of VM time):
  CAM t sel kind ex ey ez fx fy fz ux uy uz fov lx ly lz
      the holder (0x4de6d0: 0 the free camera, 1 the scripts', 2 another), its motion kind (M+0x198), the eye +0x30,
      forward +0x24, up +0x18, the fov +4 (degrees across) and the look-at +0x15e0
  FOL t dx dz bwd coef dist hc ht front back blend r
      kind 10 (2DCAMERA, M+0x1330): its direction +0x14, its backwards byte +4, +0x38, the distance +0xd4, the heights
      +0x88 / the target's, the front and back leads, the blend +0x194 and M+0x194
  STICK t on
      the feed's [0x5349b4]+0x78 when it changes: the second stick may move M+0x194 (message 1105)
  SHAKE t cam len size
      a shake's start (0x40e720 on a scripts' holder): its length +0x162c and size +0x1638
  SHK t len clock size [y]
      a frame the shake moved in: the scripts' holder's +0x162c, +0x1630, +0x1638 (the viewer adds the y it gave)
The shakes are compared by their starts, and each side's forward axis against the closed form
  y = sin(50 t) d (1 / (t + 1) - k) size / (1 - k), k = 1 / (len + 1), d = |look-at - eye|
added to the look-at (0x40e760)."""
import argparse
import bisect
import math
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402

BP_CAMS = 0x44c833       # 0x44bc40 just after 0x40c300(dt): every camera has run this frame
BP_SHAKE = 0x40e720      # the scripts' holder's shake setter (len, size)
BP_FEED = 0x44bc40       # the feed's entry, before it reads the second stick
TABLE0 = 0x559f98        # player 0's action table
FEED = 0x5349b4          # the feed's object; +0x78: the second stick may move the height (message 1105)
SEL = 0x4de6d0           # camera 0's holder selector
HOLDER = (0x4da4f0, 0x4dbac0, 0x4dd108)


def f32(dbg, a):
    b = dbg.read(a, 4)
    return struct.unpack('<f', b)[0] if len(b) == 4 else float('nan')


def fv(dbg, a, n=3):
    b = dbg.read(a, 4 * n)
    return list(struct.unpack('<%df' % n, b)) if len(b) == 4 * n else [float('nan')] * n


def parse_stick(s):
    """'T:Y:D ...' -> [(T, Y, D)]"""
    return [tuple(float(x) for x in item.split(':')) for item in s.split()]


def run_original(a, path):
    st = {'lvl': False, 'done': False}
    stick = parse_stick(a.stick)
    out = open(path, 'w')

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            return old_load(ctx)

        def on_cams(ctx):
            if not st['lvl'] or st['done']:
                return
            t = dbg.u32(vmtrace.VAR_TIME)
            if t > a.seconds * 100:
                st['done'] = True
                out.flush()
                dbg.kill()
                return
            sel = dbg.u32(SEL)
            h = HOLDER[sel] if sel < 3 else HOLDER[0]
            m = h + 0x3c
            kind = dbg.u32(m + 0x198)
            out.write('CAM %d %d %d %s %s %s %.4f %s\n' % (
                t, sel, kind, ' '.join('%.3f' % x for x in fv(dbg, h + 0x30)),
                ' '.join('%.5f' % x for x in fv(dbg, h + 0x24)), ' '.join('%.5f' % x for x in fv(dbg, h + 0x18)),
                f32(dbg, h + 4), ' '.join('%.3f' % x for x in fv(dbg, h + 0x15e0))))
            out.write('CAMX %d %d %d %s\n' % (t, sel, kind, ' '.join('%.9g' % x for x in (
                fv(dbg, h + 0x30) + fv(dbg, h + 0x24) + fv(dbg, h + 0x18) + [f32(dbg, h + 4)] + fv(dbg, h + 0x15e0)
                + [f32(dbg, dbg.u32(vmtrace.CLOCK) + 0x28)]))))
            if kind == 10:
                d = m + 0x1330
                bwd = dbg.read(d + 4, 1)
                out.write('FOL %d %.5f %.5f %d %.4f %.3f %.3f %.3f %.3f %.3f %.3f %.4f\n' % (
                    t, f32(dbg, d + 0x14), f32(dbg, d + 0x1c), bwd[0] if bwd else -1, f32(dbg, d + 0x38),
                    f32(dbg, d + 0xd4), f32(dbg, d + 0x88 + 4), f32(dbg, d + 0x40), f32(dbg, d + 0x114),
                    f32(dbg, d + 0x154), f32(dbg, d + 0x194), f32(dbg, m + 0x194)))
            elif kind == 6:
                c = m + 0x210
                p = dbg.u32(m + 0x148)
                fl = dbg.read(m + 0x15c, 4) or b'\xff' * 4
                ax = fv(dbg, p - 0x2d0 + 0x40) if p else [0, 0, 0]
                fc = fv(dbg, p - 0x2d0 + 0x65c) if p else [0, 0, 0]
                out.write('CIR %d %.5f %.3f %s %d %d %d %d %.3f %.3f %.4f %.4f %.4f %s %s %s\n' % (
                    t, f32(dbg, c + 8), f32(dbg, c + 4), ' '.join('%.5f' % x for x in fv(dbg, m + 0x150)),
                    fl[0], fl[1], fl[2], fl[3], f32(dbg, m + 0x160), f32(dbg, m + 0x164), f32(dbg, m + 0x168),
                    f32(dbg, m + 0x16c), f32(dbg, m + 0x170),
                    ' '.join('%.3f' % x for x in (fv(dbg, p) if p else [0, 0, 0])),
                    ' '.join('%.5f' % x for x in ax), ' '.join('%.5f' % x for x in fc)))
            fd = dbg.u32(FEED)
            on = dbg.read(fd + 0x78, 1) if fd else b''
            if on and on[0] != st.get('stick'):
                out.write('STICK %d %d\n' % (t, on[0]))
                st['stick'] = on[0]
            b = HOLDER[1]
            ln, ck = f32(dbg, b + 0x162c), f32(dbg, b + 0x1630)
            if ln > 0 and ck <= ln and ck != st.get('clock'):
                out.write('SHK %d %.4f %.4f %.6f\n' % (t, ln, ck, f32(dbg, b + 0x1638)))
            st['clock'] = ck

        def on_shake(ctx):
            if st['lvl'] and not st['done']:
                out.write('SHAKE %d %d %.4f %.6f\n' % (dbg.u32(vmtrace.VAR_TIME), (ctx.Ecx - HOLDER[1]) // 0x41e8,
                                                       f32(dbg, ctx.Esp + 4), f32(dbg, ctx.Esp + 8)))

        def on_feed(ctx):
            # --stick: the pads' second stick, which no key gives. Before the feed reads it, player 0's action table
            # ([0x559f98], 0x14 bytes an action: +0 the value, +0xc the state) gets action 0x18 (y < 0) or 0x19 with
            # the value, held; the table's next start clears it again
            if not st['lvl'] or st['done']:
                return
            t = dbg.u32(vmtrace.VAR_TIME) / 100
            tbl = dbg.u32(TABLE0)
            for at, y, d in stick:
                if tbl and at <= t < at + d:
                    e = tbl + (0x18 if y < 0 else 0x19) * 0x14
                    dbg.write(e, struct.pack('<f', y))
                    dbg.write(e + 0xc, struct.pack('<I', 2))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_CAMS] = on_cams
        dbg.pre_bps[BP_SHAKE] = on_shake
        if stick:
            dbg.pre_bps[BP_FEED] = on_feed

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_cam_%s.txt' % a.level)]
    if a.keys:
        argv += ['--keys', a.keys, '--keys-vm']
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


CAMX = 'sel kind ex ey ez fx fy fz ux uy uz fov lx ly lz'.split()


def load_x(path):
    """the CAMX lines by (VM time, nth frame at that time)"""
    rows, nth = {}, {}
    for line in open(path):
        w = line.split()
        if len(w) < 3 or w[0] != 'CAMX':
            continue
        t = int(w[1])
        nth[t] = nth.get(t, 0) + 1
        rows[(t, nth[t])] = [float(x) for x in w[2:]]
    return rows


def compare_x(level, orig, view, show=5):
    """under --frames the viewer runs the original's frames: its CAMX lines against the original's, frame by frame
    from the first after the VM's time 10, every field at full precision"""
    o, v = load_x(orig), load_x(view)
    ks = [k for k in sorted(o) if k[0] > 10 and k in v]
    if not ks:
        return
    exact, count, first, worst = 0, {}, {}, {}
    for k in ks:
        bad = [i for i in range(len(CAMX)) if o[k][i] != v[k][i]]
        if not bad:
            exact += 1
            continue
        for i in bad:
            count[i] = count.get(i, 0) + 1
            first.setdefault(i, k[0])
            worst[i] = max(worst.get(i, 0.0), abs(o[k][i] - v[k][i]))
        if show > 0:
            show -= 1
            print('  %5d.%d %s (dt %.9g/%.9g)' % (k[0], k[1], ' '.join(
                '%s %.9g/%.9g' % (CAMX[i], o[k][i], v[k][i]) for i in bad), o[k][-1], v[k][-1]))
    print('%s: the CAMX lines equal in %d of %d frames%s' % (level, exact, len(ks), ''.join(
        '; %s in %d (from %d, at most %.3g)' % (CAMX[i], count[i], first[i], worst[i]) for i in sorted(count))))


def load(path):
    """[(t, sel, kind, eye, fwd, up, fov, look)]"""
    r = []
    with open(path) as f:
        for ln in f:
            p = ln.split()
            if len(p) >= 17 and p[0] == 'CAM':
                v = [float(x) for x in p[4:17]]
                r.append((int(p[1]), int(p[2]), int(p[3]), v[0:3], v[3:6], v[6:9], v[9], v[10:13]))
    return r


def height(path):
    """the FOL lines' M+0x194: [(t, r)]"""
    r = []
    with open(path) as f:
        for ln in f:
            p = ln.split()
            if p[0] == 'FOL' and len(p) >= 13:
                r.append((int(p[1]), float(p[12])))
    return r


def away(track):
    """the spans [(t0, t1)] in which M+0x194 is not 1"""
    out, t0, last = [], None, None
    for t, r in track:
        if r != 1 and t0 is None:
            t0 = t
        elif r == 1 and t0 is not None:
            out.append((t0, last))
            t0 = None
        last = t
    if t0 is not None:
        out.append((t0, last))
    return out


def shakes(path):
    """the SHAKE starts [(t, cam, len, size)], and for each frame the shake moved in, the angle (degrees) between
    its CAM line's forward axis and the closed form's: [(t, angle, y)]"""
    starts, frames, cam = [], [], {}
    with open(path) as f:
        for ln in f:
            p = ln.split()
            if p[0] == 'SHAKE':
                starts.append((int(p[1]), int(p[2]), float(p[3]), float(p[4])))
            elif p[0] == 'CAM' and len(p) >= 17:
                cam = {'t': int(p[1]), 'sel': int(p[2]), 'eye': [float(x) for x in p[4:7]],
                       'fwd': [float(x) for x in p[7:10]], 'look': [float(x) for x in p[14:17]]}
            elif p[0] == 'SHK' and cam.get('t') == int(p[1]) and cam['sel'] == 1:
                T, t, size = float(p[2]), float(p[3]), float(p[4])
                k = 1 / (T + 1)
                d = math.dist(cam['look'], cam['eye'])
                y = math.sin(50 * t) * d * (1 / (t + 1) - k) * size / (1 - k)
                w = [cam['look'][0] - cam['eye'][0], cam['look'][1] + y - cam['eye'][1], cam['look'][2] - cam['eye'][2]]
                frames.append((int(p[1]), angle(w, cam['fwd']), y))
    return starts, frames


def at(track, t):
    """the viewer's camera at time t (1/100 s), between its samples"""
    ts = [x[0] for x in track]
    k = bisect.bisect_right(ts, t)
    if k == 0:
        return track[0]
    if k >= len(track):
        return track[-1]
    a, b = track[k - 1], track[k]
    u = (t - a[0]) / (b[0] - a[0]) if b[0] != a[0] else 0
    lerp = lambda p, q: [p[i] + u * (q[i] - p[i]) for i in range(3)]
    return (t, b[1], b[2], lerp(a[3], b[3]), lerp(a[4], b[4]), lerp(a[5], b[5]), a[6] + u * (b[6] - a[6]),
            lerp(a[7], b[7]))


def angle(a, b):
    la, lb = math.hypot(*a), math.hypot(*b)
    if not la or not lb:
        return float('nan')
    return math.degrees(math.acos(max(-1.0, min(1.0, sum(a[i] * b[i] for i in range(3)) / (la * lb)))))


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=10)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('--orig-only', action='store_true')
    ap.add_argument('--shift', type=float, default=0, help='add S seconds to the viewer\'s times')
    ap.add_argument('--keys', default='', help='"T:KEY[:D] ..." in VM seconds, for both runs (as tools/movecmp.py)')
    ap.add_argument('--stick', default='', help='"T:Y:D ..." the second stick\'s y (-1 up, 1 down) held D seconds '
                    'from VM second T, in both runs: the follow camera\'s height M+0x194')
    ap.add_argument('-v', '--verbose', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'cam_orig_%s.txt' % a.level)
    view = os.path.join(a.out, 'cam_view_%s.txt' % a.level)
    if not a.view_only:
        run_original(a, orig)
    if a.orig_only:
        return
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    cmd = [exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
           '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view, '--cam-log']
    press = []
    if a.keys:
        import movecmp
        press.append(movecmp.view_press(a.keys))
    press += ['%g:%s:%g' % (t, 'camup' if y < 0 else 'camdown', d) for t, y, d in parse_stick(a.stick)]
    if press:
        cmd += ['--press-vm', '--press', ','.join(press)]
    rc = subprocess.call(cmd, stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    o, v = load(orig), load(view)
    v = [(x[0] + a.shift * 100,) + x[1:] for x in v]
    if not o or not v:
        sys.exit('no CAM lines in %s' % (orig if not o else view))
    print('%s: %d frames of the original (%.2f..%.2f s), %d ticks of the viewer' % (
        a.level, len(o), o[0][0] / 100, o[-1][0] / 100, len(v)))
    for name, s in (('original', o), ('viewer', v)):
        ch, last = [], None
        for x in s:
            if (x[1], x[2]) != last:
                ch.append('%.2f s holder %d kind %d' % (x[0] / 100, x[1], x[2]))
                last = (x[1], x[2])
        print('  %s: %s' % (name, '; '.join(ch)))
    de, df, dl, dv, worst = [], [], [], [], None
    for x in o:
        y = at(v, x[0])
        if (x[1], x[2]) != (y[1], y[2]):
            continue
        e, g, l = math.dist(x[3], y[3]), angle(x[4], y[4]), math.dist(x[7], y[7])
        de.append(e)
        df.append(g)
        dl.append(l)
        dv.append(abs(x[6] - y[6]))
        if worst is None or e > worst[0]:
            worst = (e, x[0])
        if a.verbose:
            print('    t=%.2f eye %s / %s (%.2f) fwd %.3f deg fov %.2f/%.2f look %.2f' % (
                x[0] / 100, ' '.join('%.1f' % c for c in x[3]), ' '.join('%.1f' % c for c in y[3]), e, g, x[6], y[6],
                l))
    if de:
        med = lambda s: sorted(s)[len(s) // 2]
        print('  %d frames with the same holder and kind: eye median %.3f, max %.3f (at %.2f s); forward median '
              '%.3f deg, max %.3f; look-at median %.3f, max %.3f; fov max %.3f' % (
                  len(de), med(de), max(de), worst[1] / 100, med(df), max(df), med(dl), max(dl), max(dv)))
    for name, path in (('original', orig), ('viewer', view)):   # the feed's +0x78
        with open(path) as f:
            sw = [ln.split() for ln in f if ln.startswith('STICK ')]
        if len(sw) > 1:
            print('  %s: the stick\'s switch: %s' % (name, '; '.join('%.2f s %s' % (int(p[1]) / 100, p[2]) for p in sw)))
    ro, rv = height(orig), height(view)   # M+0x194, when either side moves it
    if any(x[1] != 1 for x in ro + rv) and ro and rv:
        rv = [(t + a.shift * 100, r) for t, r in rv]
        ts = [x[0] for x in rv]
        gap = []
        for t, r in ro:
            k = bisect.bisect_right(ts, t)
            if 0 < k < len(rv):
                (t0, r0), (t1, r1) = rv[k - 1], rv[k]
                gap.append(abs(r - (r0 + (r1 - r0) * ((t - t0) / (t1 - t0) if t1 != t0 else 0))))
        span = lambda s: ', '.join('%.2f..%.2f s' % (b[0] / 100, b[1] / 100) for b in away(s))
        print('  the height\'s factor M+0x194: original up to %.4f (off 1: %s), viewer up to %.4f (off 1: %s); '
              'apart by at most %.4f, median %.4f' % (max(x[1] for x in ro), span(ro), max(x[1] for x in rv), span(rv),
                                                     max(gap), sorted(gap)[len(gap) // 2]))
    for name, path in (('original', orig), ('viewer', view)):
        starts, frames = shakes(path)
        if not starts and not frames:
            continue
        print('  %s: %d shakes: %s' % (name, len(starts), '; '.join(
            '%.2f s cam %d %.2f s size %.6f' % (t / 100, c, ln, sz) for t, c, ln, sz in starts)))
        if frames:
            print('    %d frames it moved in (%.2f..%.2f s): the forward axis within %.4f deg of the closed form, '
                  '|y| up to %.3f' % (len(frames), frames[0][0] / 100, frames[-1][0] / 100,
                                      max(x[1] for x in frames), max(abs(x[2]) for x in frames)))
            ts = set(x[0] for x in frames)   # how far the shake turns the axis from the plain look-at
            turn = [angle(x[4], [x[7][i] - x[3][i] for i in range(3)]) for x in (o if name == 'original' else v)
                    if round(x[0] - (0 if name == 'original' else a.shift * 100)) in ts and x[1] == 1]
            if turn:
                print('    it turns the axis by up to %.4f deg' % max(turn))
    if a.frames:
        compare_x(a.level, orig, view)


if __name__ == '__main__':
    main()
