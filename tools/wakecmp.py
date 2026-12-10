#!/usr/bin/env python3
# wakecmp.py - the wake's particles of the mini-games' ride (0x47f304 -> 0x49b930 -> 0x49b7c0, their update 0x49b8b0)
# in the ORIGINAL Strawberry.exe and in StrawberryRE.exe --view, side by side (docs/PARTICLE.md §11). The original
# runs under tools/vmtrace.py's level warp with breakpoints in 0x49b930 once both of her boat's points are read
# (0x49b986: WAKE, with the clock [0x5ceb30] and toggle [0x4d23d0] as the call leaves them, read at its next call),
# on its "No vector in the boat" (0x49b975) and just after the pool's walk (0x487abf: PART lines of update 0x49b8b0).
# The viewer logs the same lines (--anim-log). Written for ROADMAP Phase 5 (the rest of the mini-games' ride).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/wakecmp.py LEVEL [GAME_DIR] [--seconds N] [--out DIR] [--exe PATH] [--view-only] [--until T]
  LEVEL: MG_01 or MG_06. Writes DIR/wake_orig_LEVEL.txt and DIR/wake_view_LEVEL.txt (default out/shots).

Lines (t in 1/100 s of VM time):
  WAKE t have p0=x,y,z p1=x,y,z v=x,y,z her=x,y,z clock=c side=s seed=n   (her +0xc; the clock, side and the CRT's
                                                                         holdrand after the call)
  PART t i fn=7 t=.. pos=x,y,z size=.. ang=.. rgba=.. kind=.. img=.. age=.. dir=x,y,z"""
import argparse
import math
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402

BP_HAVE = 0x49b986     # both points read: [esp] p0, [esp+0x18] p1, [esp+0x34] her, [esp+0x38] v
BP_NONE = 0x49b975     # "No vector in the boat for the FX"
BP_ENTRY = 0x49b930
BP_FRAME = 0x487abf    # 0x487a70, just after the pool's walk 0x48d700
POOL = 0x5cd0cc
IMAGES = 0x50ba1c
CLOCK, SIDE = 0x5ceb30, 0x4d23d0
SEED = 0x4d2470        # the CRT's holdrand (srand(1) at each level load)
WAKE_FN = 0x49b8b0
MOTE_FN = {0x46e600: 8, 0x46e810: 9}   # type 8's mote (list 4) and glow (list 5)
BP_MOTE = (0x46e9c9, 0x46e9da)         # 0x46e980 after either spawn (esi = the type 8 object)
RIDE_DIR, RIDE_PT = 0x559aa0, 0x559ac0
MOTE_N = 0x559acc
POOL_DT = 0x55a110     # the pool's dt of the walk


def run_original(a, path):
    st = {'lvl': False, 'done': False, 'frame': -1, 'pend': None}
    out = open(path, 'w')

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def vec(addr, n=3):
            b = dbg.read(addr, 4 * n)
            return struct.unpack('<%df' % n, b) if len(b) == 4 * n else (float('nan'),) * n

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            return old_load(ctx)

        def t_now():
            t = dbg.u32(vmtrace.VAR_TIME)
            if t > a.seconds * 100 and not st['done']:
                st['done'] = True
                out.flush()
                dbg.kill()
            return t

        def flush_pend():   # the clock and the toggle as the last call left them
            if st['pend']:
                c = vec(CLOCK, 1)[0]
                s = dbg.read(SIDE, 1)[0]
                out.write('%s clock=%.4f side=%d seed=%d\n' % (st['pend'], c, s, dbg.u32(SEED)))
                st['pend'] = None

        def on_entry(ctx):
            if st['lvl']:
                flush_pend()

        def on_have(ctx):
            if not st['lvl']:
                return
            her = dbg.u32(ctx.Esp + 0x34)
            st['pend'] = 'WAKE %d 1 p0=%s p1=%s v=%s her=%s' % (
                t_now(), ','.join('%.3f' % x for x in vec(ctx.Esp)), ','.join('%.3f' % x for x in vec(ctx.Esp + 0x18)),
                ','.join('%.3f' % x for x in vec(dbg.u32(ctx.Esp + 0x38))), ','.join('%.3f' % x for x in vec(her + 0xc)))

        def on_none(ctx):
            if st['lvl']:
                st['pend'] = 'WAKE %d 0 p0=0,0,0 p1=0,0,0 v=0,0,0 her=0,0,0' % t_now()

        def on_frame(ctx):
            if not st['lvl'] or st['done']:
                return
            flush_pend()
            t = dbg.u32(vmtrace.VAR_TIME)
            if t == st['frame']:
                return
            st['frame'] = t
            pool = dbg.u32(POOL)
            if not pool:
                return
            nb = struct.unpack('<i', dbg.read(pool + 0x70cb4, 4))[0]
            out.write('FX %d dir=%s pt=%s dt=%.6f\n' % (t, ','.join('%.5f' % x for x in vec(RIDE_DIR)),
                                                        ','.join('%.3f' % x for x in vec(RIDE_PT)), vec(POOL_DT, 1)[0]))
            bank = dbg.u32(IMAGES)
            if 0 < nb <= 1000:
                raw = dbg.read(pool + 0x157c0, nb * 0x94)
                for i in range(nb):
                    r = raw[i * 0x94:(i + 1) * 0x94]
                    upd = struct.unpack_from('<I', r, 0x88)[0]
                    if upd != WAKE_FN and upd not in MOTE_FN:
                        continue
                    life, age, pt = struct.unpack_from('<3f', r, 0)
                    if upd in MOTE_FN:
                        out.write('PART %d %d fn=%d t=%.4f pos=%.2f,%.2f,%.2f size=%.2f ang=%d rgba=%s kind=%d img=%d '
                                  'age=%.4f phase=%.4f\n' % (
                                      (t, i, MOTE_FN[upd], pt) + struct.unpack_from('<3f', r, 0xc)
                                      + (struct.unpack_from('<f', r, 0x24)[0], struct.unpack_from('<i', r, 0x20)[0],
                                         r[0x1c:0x20].hex(), struct.unpack_from('<i', r, 0x38)[0],
                                         (struct.unpack_from('<I', r, 0x30)[0] - bank) // 0x138, age,
                                         struct.unpack_from('<f', r, 0x58)[0])))
                        continue
                    out.write('PART %d %d fn=7 t=%.4f pos=%.2f,%.2f,%.2f size=%.2f ang=%d rgba=%s kind=%d img=%d '
                              'age=%.4f dir=%.4f,%.4f,%.4f\n' % (
                                  (t, i, pt) + struct.unpack_from('<3f', r, 0xc)
                                  + (struct.unpack_from('<f', r, 0x24)[0], struct.unpack_from('<i', r, 0x20)[0],
                                     r[0x1c:0x20].hex(), struct.unpack_from('<i', r, 0x38)[0],
                                     (struct.unpack_from('<I', r, 0x30)[0] - bank) // 0x138, age)
                                  + struct.unpack_from('<3f', r, 0x5c)))

        def on_mote(ctx):
            if not st['lvl']:
                return
            o = ctx.Esi
            out.write('MOTE %d %d idx=%d n=%d phase=%.4f seed=%d\n' % (
                t_now(), dbg.u32(o + 4) & 0xffff, dbg.u32(o + 0x174), dbg.u32(MOTE_N), vec(o + 0x16c, 1)[0],
                dbg.u32(SEED)))

        for bp in BP_MOTE:
            dbg.pre_bps[bp] = on_mote
        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_ENTRY] = on_entry
        dbg.pre_bps[BP_HAVE] = on_have
        dbg.pre_bps[BP_NONE] = on_none
        dbg.pre_bps[BP_FRAME] = on_frame

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_wake_%s.txt' % a.level)]
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def kv(p):
    return {x.split('=', 1)[0]: x.split('=', 1)[1] for x in p if '=' in x}


def fl(s):
    return [float(x) for x in s.split(',')]


def mote_at(fx, age, phase, glow):
    """0x46e600 / 0x46e810 from the state after the walk: the age and phase before it, then the centre and the
    alpha (or grey) the update gave"""
    f, c, dt = fx
    age, phase = age - dt, phase - dt * 0.31416
    d = (1 - age * 0.2) * 4000
    a = phase * 0.5
    s = math.sin(a)
    X, Y, Z, W = -s * f[0], -s * f[1], -s * f[2], math.cos(a)   # 0x40f660 conjugates
    k = 2 / (W * W + X * X + Y * Y + Z * Z)
    row1 = (k * (X * Y - W * Z), 1 - k * (Z * Z + X * X), k * (Y * Z + W * X))
    u = 1 - d * 0.00025
    w = (1 - u) * 525 + 700
    pos = [c[j] + f[j] * d + w * row1[j] for j in range(3)]
    al = int(min(u * 92, 92)) if glow else int(min(u * 383, 255) * 0.75)
    return pos, al


def load(path):
    r = {'wake': {}, 'part': {}, 'spawn': [], 'res': [], 'mote': [], 'mres': [], 'malpha': [], 'mparts': 0}
    fx = None
    side, last = None, None
    for ln in open(path):
        p = ln.split()
        if not p:
            continue
        if p[0] == 'WAKE':
            d = kv(p[3:])
            t = int(p[1])
            r['wake'].setdefault(t, (int(p[2]), fl(d['p0']), fl(d['p1']), fl(d['v']), fl(d['her']),
                                     float(d.get('clock', 'nan')), int(d.get('side', -1))))
            s = int(d.get('side', -1))
            if side is not None and s != side:   # the toggle flips on each spawn
                r['spawn'].append(t)
            side = s
            last = d
        elif p[0] == 'MOTE':
            d = kv(p[3:])
            r['mote'].append((int(p[1]), int(p[2]), int(d['idx']), int(d['n']), float(d['phase']), int(d['seed'])))
        elif p[0] == 'FX':
            d = kv(p[2:])
            fx = (fl(d['dir']), fl(d['pt']), float(d.get('dt', '0.01')))
        elif p[0] == 'PART' and ('fn=8' in p or 'fn=9' in p) and fx:
            d = kv(p[3:])
            r['mparts'] += 1
            e, al = mote_at(fx, float(d['age']), float(d['phase']), p[3] == 'fn=9')
            r['mres'].append(max(abs(x - y) for x, y in zip(e, fl(d['pos']))))
            c = d['rgba']
            r['malpha'].append(abs((int(c[0:2], 16) if p[3] == 'fn=9' else int(c[6:8], 16)) - al))
        elif p[0] == 'PART' and 'fn=7' in p:
            d = kv(p[3:])
            r['part'].setdefault(int(p[1]), []).append(d)
            if last:   # off 0x49b8b0's closed form from the nearer of the last call's points
                tt, pos, dr = float(d['t']), fl(d['pos']), fl(d['dir']) if 'dir' in d else None
                for q in (fl(last['p0']), fl(last['p1'])):
                    if dr is None:   # the viewer's line has no dir: the last call's v, normalized
                        vv = fl(last['v'])
                        n = math.hypot(*vv) or 1
                        dr = [x / n for x in vv]
                    e = [q[0] - 200 * tt * dr[0], q[1] - 200 * tt * dr[1] + 100 * tt, q[2] - 200 * tt * dr[2]]
                    d.setdefault('res', []).append(max(abs(x - y) for x, y in zip(e, pos)))
                r['res'].append(min(d['res']))
    return r


def draws(seeds):
    """holdrand -> the number of rand() since srand(1)"""
    want, out, h, n = set(seeds), {}, 1, 0
    while want - set(out) and n < 5000000:
        if h in want:
            out.setdefault(h, n)
        h = (h * 214013 + 2531011) & 0xffffffff
        n += 1
    return out


def stat(xs):
    xs = sorted(xs)
    return '%d, median %.3f, worst %.3f' % (len(xs), xs[len(xs) // 2], xs[-1]) if xs else 'none'


def sub(a, b):
    return [x - y for x, y in zip(a, b)]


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
    ap.add_argument('--until', type=int, help='count the spawns before this VM time (1/100 s)')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'wake_orig_%s.txt' % a.level)
    view = os.path.join(a.out, 'wake_view_%s.txt' % a.level)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    rc = subprocess.call([exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
                          '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view],
                         stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    o, v = load(orig), load(view)
    for name, d in (('original', o), ('viewer', v)):
        w = d['wake']
        ts = sorted(w)
        sp = d['spawn']
        print('%s: calls on %d ticks %d..%d, %d without points; %d spawns after the first: %s%s' % (
            name, len(ts), ts[0] if ts else -1, ts[-1] if ts else -1, sum(1 for t in ts if not w[t][0]), len(sp),
            ' '.join(str(t) for t in sp[:16]), ' ..' if len(sp) > 16 else ''))
        if a.until:
            print('  %d spawns before %d' % (sum(1 for t in sp if t < a.until), a.until))
    # the CRT's draws since the level's srand(1), at the same VM times
    seeds = {}
    for name, path in (('original', orig), ('viewer', view)):
        seeds[name] = {}
        for ln in open(path):
            p = ln.split()
            if p and p[0] == 'WAKE' and 'seed=' in ln:
                seeds[name].setdefault(int(p[1]), int(kv(p[3:])['seed']))
    idx = draws(list(seeds['original'].values()) + list(seeds['viewer'].values()))
    ts = sorted(set(seeds['original']) & set(seeds['viewer']))
    marks = [t for t in ts if t % 200 == 0 or t == ts[-1]]
    if a.until:
        marks = sorted(set(marks) | {max((t for t in ts if t < a.until), default=ts[0])})
    print('rand() draws since srand(1), original / viewer: %s' % ', '.join(
        '%d: %s/%s' % (t, idx.get(seeds['original'][t], '?'), idx.get(seeds['viewer'][t], '?')) for t in marks))
    # her boat's points relative to her +0xc, the speed vector, at the same VM time
    common = sorted(set(o['wake']) & set(v['wake']))
    g0, g1, gv, gl = [], [], [], []
    for t in common:
        wo, wv = o['wake'][t], v['wake'][t]
        if not (wo[0] and wv[0]):
            continue
        g0.append(max(abs(x) for x in sub(sub(wo[1], wo[4]), sub(wv[1], wv[4]))))
        g1.append(max(abs(x) for x in sub(sub(wo[2], wo[4]), sub(wv[2], wv[4]))))
        gv.append(abs(math.hypot(*wo[3]) - math.hypot(*wv[3])))
        gl.append(abs(math.dist(wo[1], wo[2]) - math.dist(wv[1], wv[2])))
    print('points from her +0xc, p0: %s' % stat(g0))
    print('points from her +0xc, p1: %s' % stat(g1))
    print('|v| gap: %s; the points\' spacing gap: %s' % (stat(gv), stat(gl)))
    # the particles by age: each live one against the point it follows (from the WAKE line of its frame)
    for name, d in (('original', o), ('viewer', v)):
        n, worst = 0, 0.0
        for t, ps in sorted(d['part'].items()):
            n = max(n, len(ps))
            for e in ps:
                tt = float(e['t'])
                worst = max(worst, abs(float(e['size']) - (tt + 0.25) * 64),
                            abs(int(e['rgba'][6:8], 16) - int((1 - tt) * 255)))
        print('%s: at most %d wake particles live; size/alpha off the closed form by %.3f, the centre by %s' % (
            name, n, worst, stat(d['res'])))
    # the same particle (by its age) in both at the same time: its offset from the point it started at is the same
    gaps = []
    for t in sorted(set(o['part']) & set(v['part'])):
        for eo in o['part'][t]:
            for ev in v['part'][t]:
                if abs(float(eo['age']) - float(ev['age'])) < 0.02 and t in o['wake'] and t in v['wake']:
                    po, pv = fl(eo['pos']), fl(ev['pos'])
                    ho, hv = o['wake'][t][4], v['wake'][t][4]
                    gaps.append(max(abs(x) for x in sub(sub(po, ho), sub(pv, hv))))
    print('the same-aged particles from her +0xc: %s' % stat(gaps))
    # type 8: its spawns, the CRT's draws there, and its particles against 0x46e600 / 0x46e810's closed form
    for name, d in (('original', o), ('viewer', v)):
        m = d['mote']
        if not m:
            print('%s: no type 8 spawns' % name)
            continue
        objs = sorted({(x[2], x[1]) for x in m})
        per = {}
        for x in m:
            per.setdefault(x[1], []).append(x[0])
        gaps = [b - a for ts in per.values() for a, b in zip(ts, ts[1:])]
        print('%s: type 8 (idx, slot) %s, n=%d; %d spawns, every %.2f ticks; %d particles, the centre off the '
              'closed form by %s, alpha by %s' % (name, objs, m[0][3], len(m), sum(gaps) / max(1, len(gaps)),
                                                   d['mparts'], stat(d['mres']), stat(d['malpha'])))
    if o['mote'] and v['mote']:
        idx = draws([x[5] for x in o['mote']] + [x[5] for x in v['mote']])
        for name, d in (('original', o), ('viewer', v)):
            print('  %s: rand() draws after the spawns at %s' % (name, ', '.join(
                '%d: %s' % (x[0], idx.get(x[5], '?')) for x in d['mote'][:: max(1, len(d['mote']) // 10)])))


if __name__ == '__main__':
    main()
