#!/usr/bin/env python3
# wandpartcmp.py - tool 3's glows (0x48dfc0, 0x48e080), its spark (0x48e6c0, 0x48e760) and the conversion's bursts
# (0x48f6d0, 0x48eb30) in the ORIGINAL Strawberry.exe and in StrawberryRE.exe --view, side by side.
# The original runs tools/wandcmp.py's run (its keys, --set-pos and the sequence's arrows) with two more breakpoints:
# just after the use (0x47de59): each table entry's glow (entry + 0x10: its clocks, pulse and light) and the glows'
# quads in the renderer's lists 4 and 5 ([0x4efea8]+0x474, +0x478 and the pending [R+0x450]; images 44, 45, 46, 112);
# just after the pool's walk (0x487abf, the first frame of each VM tick): the timers of list T (the spark 0x48e760, the
# second burst 0x48f770), list B's sparkles, smoke and petals (0x48ead0, 0x48f150, 0x48f210, 0x48f590) and list M's
# petals (0x48f2d0). StrawberryRE.exe --view --anim-log writes the same GLOW, GLOWQ, PARTT, PART and PARTM lines
# (src/view.c). Written for ROADMAP Phase 5 (docs/PARTICLE.md §5).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/wandpartcmp.py [LEVEL] [GAME_DIR] [--run bush|seq] [--seconds N] [--keys ...] [--set-pos T:X,Y,Z]
                              [--out DIR] [--exe PATH] [--view-only] [-v]
  --run bush (default): Level_07's bush 1105, the direct use: "3:NEXT 7:USE", --set-pos 5:3250,-600,-260, 10 s.
  --run seq: object 59's sequence (simple): "3:NEXT 7:USE 13:SEQ:5", --set-pos 5:40300,400,1290, 17 s.
  Writes DIR/wandpart_orig_LEVEL_RUN.txt and DIR/wandpart_view_LEVEL_RUN.txt (default out/shots), then compares the
  glows' light and clocks, the spark (when, how long, its sparkles), each burst (when, how many of each kind, their
  images and lives) and, on the original's own lines, the port's updates (src/particle.c) applied to its inputs.

Lines (t in 1/100 s of VM time):
  GLOW t i obj= ph= c1= c2= pu= gl= tm= fd= fw=        an entry lit, fading or her target (entry + 0x10 + 0x9c ..)
  GLOWQ t k img= kind= pos= size= ang= rgba= uv=       a glow's quad (the original's: from its 4 corners)
  PARTT t i fn= t= life= age= pos= start= target= na= ang= nb=   list T: fn 1 the spark, 2 the second burst
  PART t i fn= t= pos= size= ang= rgba= kind= img= age= [org= pr= phi= om= | way= uv=]   list B: fn 3 a sparkle or
      glow of the spark, 4 smoke, 5 smoke added, 6 a petal
  PARTM t i fn= t= pos= size= rgba= kind= img= age= org= pr= phi= om= m=9 floats   list M's petals"""
import argparse
import math
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import wandcmp  # noqa: E402
import vmtrace  # noqa: E402

BP_FRAME = 0x487abf           # 0x487a70, just after the pool's walk 0x48d700
POOL = 0x5cd0cc
RENDERER = 0x4efea8
IMAGES = 0x50ba1c             # the common bank's image records, 0x138 bytes each
FN_B = {0x48ead0: 3, 0x48f150: 4, 0x48f210: 5, 0x48f590: 6}
GLOW_IMAGES = (44, 45, 46, 112)
RUNS = {'bush': ('3:NEXT 7:USE', '5:3250,-600,-260', 10),
        'seq': ('3:NEXT 7:USE 13:SEQ:5', '5:40300,400,1290', 17)}


def run_original(a, wand_path, path):
    out = open(path, 'w')

    def extra(dbg, st):
        old_used = dbg.pre_bps[wandcmp.BP_USED]
        seen = {'frame': -1}

        def f32s(addr, n):
            return struct.unpack('<%df' % n, dbg.read(addr, 4 * n))

        def slot(obj):
            return (dbg.u32(obj + 4) & 0xffffff) if obj else -1

        def quads(t):
            r = dbg.u32(RENDERER)
            base = dbg.u32(IMAGES)
            got = []
            for lst in (4, 5):
                es, e = [], dbg.u32(r + 0x464 + 4 * lst)
                while e and len(es) < 2000:
                    es.append(e)
                    e = dbg.u32(e + 0x2c)
                got += [(lst, e) for e in reversed(es)]   # 0x422e80 puts each new one first
            e = dbg.u32(r + 0x450)   # the newest, linked at the next one's making
            if e and dbg.u32(e + 0xc) in (4, 5):
                got.append((dbg.u32(e + 0xc), e))
            k = 0
            for lst, e in got:
                tex = dbg.u32(e + 0x10)
                img = (tex - base) // 0x138 if tex >= base and (tex - base) % 0x138 == 0 else -1
                if img not in GLOW_IMAGES or dbg.u32(e) != 0 or dbg.u32(e + 0x34) != 6:
                    continue
                raw = dbg.read(dbg.u32(e + 0x3c), 24 * 6)
                vs = [struct.unpack_from('<3fI2f', raw, 24 * j) for j in (0, 1, 2, 5)]
                cen = [sum(v[j] for v in vs) / 4 for j in range(3)]
                side = math.dist(vs[0][:3], vs[2][:3]) / math.sqrt(2)
                c = vs[0][3]
                rgba = '%02x%02x%02x%02x' % ((c >> 16) & 255, (c >> 8) & 255, c & 255, c >> 24)
                out.write('GLOWQ %d %d img=%d kind=%d pos=%.2f,%.2f,%.2f size=%.2f ang=0 rgba=%s uv=-1\n' % (
                    (t, k, img, lst) + tuple(cen) + (side, rgba)))
                k += 1

        def on_used(ctx):
            old_used(ctx)
            if not st['lvl'] or st['done']:
                return
            t = dbg.u32(wandcmp.vmtrace.VAR_TIME)
            p = ctx.Esi
            near = dbg.u32(p + 0xbe8)
            for i in range(dbg.u32(wandcmp.WAND_COUNT)):
                e = wandcmp.WAND_TABLE + i * 0xf4
                g = e + 0x10
                ph, c1, c2, pu, gl = f32s(g + 0x9c, 5)
                tm, = f32s(g + 0xc0, 1)
                fw, = f32s(g + 0xc8, 1)
                fd = dbg.read(g + 0xcc, 1)[0]
                if not gl > 0 and not fd and near != e:
                    continue
                out.write('GLOW %d %d obj=%d ph=%.4f c1=%.4f c2=%.4f pu=%.4f gl=%.4f tm=%.4f fd=%d fw=%.4f\n' % (
                    t, i, slot(dbg.u32(e)), ph, c1, c2, pu, gl, tm, fd, fw))
            quads(t)

        def on_frame(ctx):
            if not st['lvl'] or st['done']:
                return
            t = dbg.u32(wandcmp.vmtrace.VAR_TIME)
            if t == seen['frame']:
                return
            seen['frame'] = t
            pool = dbg.u32(POOL)
            if not pool:
                return
            nt, nb, _, nm = struct.unpack('<4i', dbg.read(pool + 0x70cb0, 16))
            if 0 < nt <= 1000:
                raw = dbg.read(pool, nt * 0x58)
                for i in range(nt):
                    r = raw[i * 0x58:(i + 1) * 0x58]
                    upd, _, end = struct.unpack_from('<3I', r, 0x4c)
                    fn = 1 if upd == 0x48e760 else 2 if end == 0x48f770 else 0
                    if not fn:
                        continue
                    life, age, pt = struct.unpack_from('<3f', r, 0)
                    tgt = struct.unpack_from('<I', r, 0x28)[0]
                    out.write('PARTT %d %d fn=%d t=%.4f life=%.4f age=%.4f pos=%.2f,%.2f,%.2f start=%.2f,%.2f,%.2f '
                              'target=%d na=%.4f ang=%.4f nb=%.4f\n' % (
                                  (t, i, fn, pt, life, age) + struct.unpack_from('<3f', r, 0xc)
                                  + struct.unpack_from('<3f', r, 0x1c)
                                  + (slot(tgt - 0xc) if fn == 1 and tgt else -1,)
                                  + struct.unpack_from('<2f', r, 0x2c) + struct.unpack_from('<f', r, 0x38)))
            bank = dbg.u32(IMAGES)
            if 0 < nb <= 1000:
                raw = dbg.read(pool + 0x157c0, nb * 0x94)
                for i in range(nb):
                    r = raw[i * 0x94:(i + 1) * 0x94]
                    fn = FN_B.get(struct.unpack_from('<I', r, 0x88)[0])
                    if not fn:
                        continue
                    life, age, pt = struct.unpack_from('<3f', r, 0)
                    ln = ('PART %d %d fn=%d t=%.4f pos=%.2f,%.2f,%.2f size=%.2f ang=%d rgba=%s kind=%d img=%d '
                          'age=%.4f' % ((t, i, fn, pt) + struct.unpack_from('<3f', r, 0xc)
                                        + (struct.unpack_from('<f', r, 0x24)[0], struct.unpack_from('<i', r, 0x20)[0],
                                           r[0x1c:0x20].hex(), struct.unpack_from('<i', r, 0x38)[0],
                                           (struct.unpack_from('<I', r, 0x30)[0] - bank) // 0x138, age)))
                    if fn == 6:
                        ln += ' org=%.2f,%.2f,%.2f pr=%.4f phi=%.4f om=%.4f' % struct.unpack_from('<6f', r, 0x58)
                    elif fn in (4, 5):
                        ln += ' way=%.4f,%.4f,%.4f uv=%d' % (struct.unpack_from('<3f', r, 0x58)
                                                             + struct.unpack_from('<i', r, 0x34))
                    out.write(ln + '\n')
            if 0 < nm <= 500:
                raw = dbg.read(pool + 0x5cc60, nm * 0xa4)
                for i in range(nm):
                    r = raw[i * 0xa4:(i + 1) * 0xa4]
                    if struct.unpack_from('<I', r, 0x98)[0] != 0x48f2d0:
                        continue
                    life, age, pt = struct.unpack_from('<3f', r, 0)
                    out.write('PARTM %d %d fn=1 t=%.4f pos=%.2f,%.2f,%.2f size=%.2f rgba=%s kind=%d img=%d age=%.4f '
                              'org=%.2f,%.2f,%.2f pr=%.4f phi=%.4f om=%.4f m=%s\n' % (
                                  (t, i, pt) + struct.unpack_from('<3f', r, 0xc)
                                  + (struct.unpack_from('<f', r, 0x24)[0], r[0x1c:0x20].hex(),
                                     struct.unpack_from('<i', r, 0x3c)[0],
                                     (struct.unpack_from('<I', r, 0x30)[0] - bank) // 0x138, age)
                                  + struct.unpack_from('<6f', r, 0x68)
                                  + (','.join('%.4f' % x for x in struct.unpack_from('<9f', r, 0x40)),)))

        dbg.pre_bps[wandcmp.BP_USED] = on_used
        dbg.pre_bps[BP_FRAME] = on_frame

    wandcmp.run_original(a, wand_path, extra)
    out.close()


def kv(p):
    return dict(x.split('=', 1) for x in p if '=' in x)


def fl(s):
    return [float(x) for x in s.split(',')]


def load(path):
    """{kind: {t: [lines as dicts]}} for GLOW, GLOWQ, PARTT, PART, PARTM"""
    d = {k: {} for k in ('GLOW', 'GLOWQ', 'PARTT', 'PART', 'PARTM')}
    for ln in open(path):
        p = ln.split()
        if not p or p[0] not in d:
            continue
        e = kv(p[3:])
        e['i'] = int(p[2])
        for k, v in list(e.items()):
            if k in ('pos', 'start', 'org', 'way', 'm'):
                e[k] = fl(v)
            elif k in ('rgba',):
                pass
            elif k != 'i':
                e[k] = float(v)
        if p[0] == 'PART' and int(e['fn']) not in (3, 4, 5, 6):
            continue
        d[p[0]].setdefault(int(p[1]), []).append(e)
    return d


def first(d, cond):
    return min((t for t, es in d.items() if any(cond(e) for e in es)), default=None)


def made(d, fn):
    """the ticks particles of fn were seen new at (t = 0 on the line: their first update), with how many; petals
    (fn 6, list M) wait with t < 0, so all of a burst's are counted on its first tick"""
    out, last = {}, -10
    for t, es in sorted(d.items()):
        mine = [e for e in es if int(e.get('fn', 1)) == fn]
        if fn in (1, 6):
            if mine and t - last > 3:
                out[t] = len(mine)
            if mine:
                last = t
            continue
        n = sum(1 for e in mine if e['t'] == 0)
        if n:
            out[t] = n
    return out


def bursts(d, fn, gap=3):
    """runs of ticks particles of fn were made at: [(t0, count)]"""
    runs = []
    for t, n in sorted(made(d, fn).items()):
        if runs and t - runs[-1][2] <= gap:
            runs[-1][1] += n
            runs[-1][2] = t
        else:
            runs.append([t, n, t])
    return [(r[0], r[1]) for r in runs]


SIN = [math.sin(i * 0.012271846644580364) for i in range(512)]


def quat_y(th, y, z):
    """(0, y, z) turned as 0x40f660 turns it for (0, sin(-th/2), 0, cos(-th/2)): about y by th"""
    h = -th * 0.5
    s, c = math.sin(h), math.cos(h)
    n = c * c + s * s
    k = 2 / n
    # the conjugate's matrix (X = Z = 0, Y = -s): out = v . M
    Y, W = -s, c
    return (W * k * Y * z, y, (1 - k * Y * Y) * z)


def petal_pos(e):
    s = e['t'] * 0.8 * 1.25   # the age the update saw (the line's is after the walk added the frame's dt)
    th = s * e['om'] * math.pi + e['phi']
    y, z = s * 200 - 30, s * e['pr'] + 50
    o = quat_y(th, y, z)
    return [e['org'][j] + o[j] for j in range(3)]


def stat(xs):
    xs = sorted(xs)
    if not xs:
        return 'none'
    return 'median %.3f, worst %.3f (%d)' % (xs[len(xs) // 2], xs[-1], len(xs))


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level', nargs='?', default='Level_07')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--run', choices=sorted(RUNS), default='bush')
    ap.add_argument('--seconds', type=float)
    ap.add_argument('--keys')
    ap.add_argument('--set-pos')
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('-v', '--verbose', action='store_true')
    a = ap.parse_args()
    keys, pos, secs = RUNS[a.run]
    a.keys = a.keys or keys
    a.set_pos = a.set_pos or pos
    a.seconds = a.seconds or secs
    a.tag = None
    os.makedirs(a.out, exist_ok=True)
    tag = '%s_%s' % (a.level, a.run)
    orig = os.path.join(a.out, 'wandpart_orig_%s.txt' % tag)
    view = os.path.join(a.out, 'wandpart_view_%s.txt' % tag)
    if not a.view_only:
        run_original(a, os.path.join(a.out, 'wand_orig_%s_part.txt' % tag), orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    cmd = [exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
           '--dir', a.gamedir, '--time', str(a.seconds), '--press-vm',
           '--press', wandcmp.view_keys(a.keys), '--anim-log', view, '--mute', '--set-pos', a.set_pos]
    rc = subprocess.call(cmd, stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    o, v = load(orig), load(view)
    print('%s, run %s (keys "%s", --set-pos %s), %g s:' % (a.level, a.run, a.keys, a.set_pos, a.seconds))
    # the glows: the light of each entry over time, from when it first lights in each
    for name, s in (('original', o), ('viewer', v)):
        lit = {}
        for t, es in sorted(s['GLOW'].items()):
            for e in es:
                lit.setdefault(int(e['obj']), []).append((t, e))
        for obj, xs in sorted(lit.items()):
            top = max(xs, key=lambda x: x[1]['gl'])
            print('  %s: glow of object %d from %.2f to %.2f, light %.3f at most (%.2f), pulse %.3f..%.3f' % (
                name, obj, xs[0][0] / 100, xs[-1][0] / 100, top[1]['gl'], top[0] / 100,
                min(x[1]['pu'] for x in xs), max(x[1]['pu'] for x in xs)))
    # the light and pulse of each object on the same ticks
    objs = sorted({int(e['obj']) for es in o['GLOW'].values() for e in es})
    for obj in objs:
        oo = {t: e for t, es in o['GLOW'].items() for e in es if int(e['obj']) == obj}
        vv = {t: e for t, es in v['GLOW'].items() for e in es if int(e['obj']) == obj}
        ts = sorted(set(oo) & set(vv))
        print('  object %d on %d common ticks: light %s; pulse %s; clock 1 %s' % (
            obj, len(ts), stat([abs(oo[t]['gl'] - vv[t]['gl']) for t in ts]),
            stat([abs(oo[t]['pu'] - vv[t]['pu']) for t in ts]),
            stat([min(abs(oo[t]['c1'] - vv[t]['c1']), 1 - abs(oo[t]['c1'] - vv[t]['c1'])) for t in ts])))
    # the glows' quads: their kinds and sides on the same ticks
    for name, s in (('original', o), ('viewer', v)):
        n = {}
        for t, es in s['GLOWQ'].items():
            for e in es:
                n[int(e['img'])] = n.get(int(e['img']), 0) + 1
        print('  %s: glow quads by image %s' % (name, ' '.join('%d:%d' % kv_ for kv_ in sorted(n.items()))))
    common = sorted(set(o['GLOWQ']) & set(v['GLOWQ']))
    dpos, dsize, dal = [], [], []
    for t in common:
        for qo in o['GLOWQ'][t]:
            qv = min((q for q in v['GLOWQ'][t] if q['img'] == qo['img']), key=lambda q: math.dist(q['pos'], qo['pos']),
                     default=None)
            if qv:
                dpos.append(math.dist(qo['pos'], qv['pos']))
                dsize.append(abs(qo['size'] - qv['size']))
                dal.append(abs(int(qo['rgba'][6:8], 16) - int(qv['rgba'][6:8], 16)))
    print('  glow quads on %d common ticks: centre %s; side %s; alpha %s' % (len(common), stat(dpos), stat(dsize),
                                                                           stat(dal)))
    # the spark
    for name, s in (('original', o), ('viewer', v)):
        sp = [(t, e) for t, es in sorted(s['PARTT'].items()) for e in es if int(e['fn']) == 1]
        if sp:
            print('  %s: the spark from %.2f to %.2f, life %.4f, to object %d' % (
                name, sp[0][0] / 100, sp[-1][0] / 100, sp[0][1]['life'], int(sp[0][1]['target'])))
        tb = [(t, e) for t, es in sorted(s['PARTT'].items()) for e in es if int(e['fn']) == 2]
        if tb:
            print('  %s: the second burst\'s timer from %.2f to %.2f' % (name, tb[0][0] / 100, tb[-1][0] / 100))
        for fn, what in ((3, 'spark trail'), (4, 'smoke'), (5, 'smoke added'), (6, 'petals B')):
            bs = bursts(s['PART'], fn, gap=3 if fn != 3 else 200)
            if bs:
                imgs = sorted({int(e['img']) for es in s['PART'].values() for e in es if int(e['fn']) == fn})
                print('    %s %s: %s, images %s' % (name, what, ', '.join('%d at %.2f' % (n, t / 100) for t, n in bs),
                                                  imgs))
        bm = bursts(s['PARTM'], 1)
        if bm:
            print('    %s petals M: %s' % (name, ', '.join('%d at %.2f' % (n, t / 100) for t, n in bm)))
    # the port's updates on the original's own lines
    dp = [math.dist(petal_pos(e), e['pos']) for es in o['PART'].values() for e in es
          if int(e['fn']) == 6 and e['t'] >= 0]
    dm = [math.dist(petal_pos(e), e['pos']) for es in o['PARTM'].values() for e in es if e['t'] >= 0]
    # list M's matrices stay a rotation: rows of length 1, at right angles
    orth = []
    for es in o['PARTM'].values():
        for e in es:
            m = e['m']
            r = [m[0:3], m[3:6], m[6:9]]
            orth.append(max([abs(sum(x * x for x in r[i]) - 1) for i in range(3)] +
                            [abs(sum(r[i][k] * r[j][k] for k in range(3))) for i, j in ((0, 1), (0, 2), (1, 2))]))
    print("  list M's matrices in the original, off a rotation by %s" % stat(orth))
    print("  petals on the original's lines: B %s; M %s" % (stat(dp), stat(dm)))
    fa = []
    for es in o['PART'].values():
        for e in es:
            fn = int(e['fn'])
            if fn in (3, 4, 5):
                v8 = round((1 - e['t']) * 255) & 255
                if int(e['kind']) == 5:
                    want, got = (v8 >> 1 if fn != 5 else v8), int(e['rgba'][0:2], 16)
                else:
                    want, got = v8, int(e['rgba'][6:8], 16)
                fa.append(abs(want - got))
    print("  sparkle and smoke fades on the original's lines: %s" % stat(fa))
    # the smoke's growth (side = 50 + 100 age, 20 + 30 age added) and speed: its burst point (pos - way (30 + 200 age))
    # is the same for every one of a burst
    ds, pts = [], {}
    for t, es in o['PART'].items():
        for e in es:
            fn = int(e['fn'])
            if fn == 4:
                ds.append(abs(e['size'] - (50 + 100 * e['age'])))
                at = [e['pos'][j] - e['way'][j] * (30 + 200 * e['age']) for j in range(3)]
                pts.setdefault(round(t - e['age'] * 100), []).append(at)
            elif fn == 5:
                ds.append(abs(e['size'] - (20 + 30 * e['age'])))
    spread = []
    for ps in pts.values():
        m = [sorted(p[j] for p in ps)[len(ps) // 2] for j in range(3)]
        spread += [math.dist(p, m) for p in ps]
    print("  smoke on the original's lines: side %s; burst point %s" % (stat(ds), stat(spread)))
    if a.verbose:
        for t in sorted(set(o['PARTT']) | set(v['PARTT'])):
            print('   T %d %s | %s' % (t, o['PARTT'].get(t), v['PARTT'].get(t)))


if __name__ == '__main__':
    main()
