#!/usr/bin/env python3
# shadercmp.py - checks the HLSL vertex programs of src/shaders/game.hlsl against the original's vs.1.1 assembly:
# the programs Strawberry.exe loads (Shaders/*.vsh) and the two it assembles from strings (0x4ca778, 0x4ca8c0) run in
# a small vs.1.1 interpreter here, and the compiled HLSL runs on the D3D11 WARP device through build/vsout.exe
# (build.bat vsout), on the same vertices and constants. Written for docs/FORMAT_VSH.md §10.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/shadercmp.py [GAME_DIR] [--programs a,b,...] [--n N] [--seed S] [--keep DIR] [-v]
  GAME_DIR defaults to game/ (its Shaders/ and Strawberry.exe). Programs: straight, lightsource, toon, outline, skin2,
  cartoon (default all). N vertices per program and constant set (default 2000; three sets: all lights, light 0 or
  none, three lights). For every output the original writes (oPos, oD0, oT0.xy, oT1.xy; oD0 clamped to 0..1 as
  vs_1_1 does) it reports the largest difference in float32 ulps of the magnitude of the terms that made the value
  (the interpreter runs in double and tracks that magnitude, so cancellation, as in oPos = P x VP with VP's
  translation in the thousands, is not counted as a difference), and the number of components past --tol (default
  64 ulps). Exit 1 if any.
"""
import argparse
import math
import os
import random
import re
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)

INLINE = {'toon': 0x4ca778, 'outline': 0x4ca8c0}
FILES = {'straight': 'straight.vsh', 'lightsource': 'Lightsource.vsh', 'skin2': '2bones_skin.vsh',
         'cartoon': 'SkinnedCartoon.vsh'}
NODE = ('straight', 'lightsource', 'toon', 'outline')
ULP = 2.0 ** -23

# Garden's view x projection at the warp point (docs/RENDER_STATES.md §7), row vectors
VP = [[0.811531, 0, -0.822934, -0.822863], [0, 1.9042, 0, 0], [-1.17517, 0, -0.568289, -0.56824],
      [3321.61, -386.007, -1178.03, -1171.92]]
CAM = (-3000.0, 600.0, 1800.0)


# --- a vs.1.1 interpreter: the instructions these six programs use ---------------------------------------------
def tokens(src):
    lines = [l.split('//')[0] for l in src.replace('\r', '').split('\n')]
    text = ' '.join(lines)
    text = re.sub(r'\[\s*([^\]]*?)\s*\]', lambda m: '[' + re.sub(r'\s+', '', m.group(1)) + ']', text)
    return [t for t in re.split(r'[\s,]+', text) if t]


NARGS = {'nop': 0, 'mov': 2, 'rsq': 2, 'rcp': 2, 'expp': 2, 'add': 3, 'sub': 3, 'mul': 3, 'dp3': 3, 'dp4': 3,
         'max': 3, 'min': 3, 'm4x4': 3, 'mad': 4}


def parse(src):
    tk, i, prog, decl, defs = tokens(src), 0, [], {}, {}
    while i < len(tk):
        t = tk[i].lower()
        if t in ('vs.1.1', 'vs_1_1'):
            i += 1
        elif t.startswith('dcl_'):
            decl[tk[i + 1]] = re.sub(r'\d+$', '', t[4:])
            i += 2
        elif t == 'def':
            defs[int(tk[i + 1][1:])] = [float(x) for x in tk[i + 2:i + 6]]
            i += 6
        elif t in NARGS:
            prog.append((t, tk[i + 1:i + 1 + NARGS[t]]))
            i += 1 + NARGS[t]
        else:
            raise SystemExit('shadercmp: unknown token %r' % tk[i])
    return prog, decl, defs


def run(prog, v, c):
    """v: input registers by name ('v0' -> [4]), c: constants (list of [4]). Returns the outputs written, each
    component as (value, magnitude): the magnitude bounds the sum of the absolute values of the terms that made the
    value, so a float32 program may differ from it by a few ulps of the magnitude (cancellation), not of the value."""
    def pairs(x):
        return [(float(t), abs(float(t))) for t in x]

    regs = {k: pairs(x) for k, x in v.items()}
    out = {}
    a0 = [0]

    def src(op):
        neg = op.startswith('-')
        op = op.lstrip('-')
        m = re.match(r'^(c\[a0\.x\+(\d+)\]|[a-zA-Z]+\d*)(?:\.([xyzw]+))?$', op)
        if not m:
            raise SystemExit('shadercmp: operand %r' % op)
        if m.group(2):
            val = pairs(c[a0[0] + int(m.group(2))])
        elif m.group(1)[0] == 'c':
            val = pairs(c[int(m.group(1)[1:])])
        else:
            val = regs.get(m.group(1), pairs([0.0] * 4))
        sw = m.group(3) or 'xyzw'
        sw = (sw + sw[-1] * 4)[:4]
        r = [val['xyzw'.index(ch)] for ch in sw]
        return [(-x, mg) for x, mg in r] if neg else r

    def dst(op, val):
        name, _, mask = op.partition('.')
        if name == 'a0':
            a0[0] = int(math.floor(val[0][0] + 0.5))   # vs_1_1: mov to a0 rounds to the nearest
            return
        bank = out if name.startswith('o') else regs
        cur = bank.setdefault(name, pairs([0.0] * 4))
        for k, ch in enumerate('xyzw'):
            if not mask or ch in mask:
                cur[k] = val[k]

    def fresh(r, x):
        """a result of a non-linear function of x: its relative error is x's (mag / |x|)"""
        if math.isinf(r) or not x[0]:
            return (r, math.inf)
        return (r, abs(r) * max(1.0, x[1] / abs(x[0])))

    def mul(x, y):   # D3D9's legacy rule: 0 times anything, inf included, is 0
        return 0.0 if x == 0 or y == 0 else x * y

    def dot(a, b):
        return (sum(mul(x[0], y[0]) for x, y in zip(a, b)), sum(mul(x[1], y[1]) for x, y in zip(a, b)))

    for op, a in prog:
        if op == 'nop':
            continue
        s = [src(x) for x in a[1:]] if op != 'm4x4' else [src(a[1])]
        if op == 'mov':
            r = s[0]
        elif op == 'add':
            r = [(x[0] + y[0], x[1] + y[1]) for x, y in zip(s[0], s[1])]
        elif op == 'sub':
            r = [(x[0] - y[0], x[1] + y[1]) for x, y in zip(s[0], s[1])]
        elif op == 'mul':
            r = [(mul(x[0], y[0]), mul(x[1], y[1])) for x, y in zip(s[0], s[1])]
        elif op == 'mad':
            r = [(mul(x[0], y[0]) + z[0], mul(x[1], y[1]) + z[1]) for x, y, z in zip(s[0], s[1], s[2])]
        elif op == 'dp3':
            r = [dot(s[0][:3], s[1][:3])] * 4
        elif op == 'dp4':
            r = [dot(s[0], s[1])] * 4
        elif op == 'max':
            r = [x if x[0] >= y[0] else y for x, y in zip(s[0], s[1])]
        elif op == 'min':
            r = [x if x[0] <= y[0] else y for x, y in zip(s[0], s[1])]
        elif op == 'rsq':
            x = s[0][0]
            r = [fresh(1 / math.sqrt(abs(x[0])) if x[0] else math.inf, x)] * 4
        elif op == 'rcp':
            x = s[0][0]
            r = [fresh(1 / x[0] if x[0] else math.inf, x)] * 4
        elif op == 'expp':
            x = s[0][0]
            f = math.floor(x[0])
            r = [(2.0 ** f, 2.0 ** f), (x[0] - f, x[1]), fresh(2.0 ** x[0], x), (1.0, 1.0)]
        elif op == 'm4x4':
            base = int(a[2][1:])
            r = [dot(s[0], pairs(c[base + k])) for k in range(4)]
        dst(a[0], r)
    return out


# --- inputs ---------------------------------------------------------------------------------------------------
def unit(rng):
    while True:
        p = [rng.uniform(-1, 1) for _ in range(3)]
        n = math.sqrt(sum(x * x for x in p))
        if 0.1 < n <= 1:
            return [x / n for x in p]


def d3dcolor(b):   # bytes B, G, R, A in memory -> the register (r, g, b, a)
    return [b[2] / 255, b[1] / 255, b[0] / 255, b[3] / 255]


def rot_rows(rng):
    """a random rotation (scaled 0.8..1.2) and a translation, as the 3x4 rows the skinned programs read"""
    x, y = unit(rng), unit(rng)
    z = [x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]]
    n = math.sqrt(sum(t * t for t in z))
    z = [t / n for t in z]
    y = [z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]]
    s = rng.uniform(0.8, 1.2)
    t = [rng.uniform(-300, 300) for _ in range(3)]
    return [[x[k] * s, y[k] * s, z[k] * s, t[k]] for k in range(3)]


def consts(name, rng, variant):
    """the constant registers as the original uploads them for this program (FORMAT_VSH §3..§6), and the bytes for
    the HLSL side's constant buffer"""
    c = [[0.0] * 4 for _ in range(96)]
    cols = [[VP[r][k] for r in range(4)] for k in range(4)]
    # the node programs' vertices are in world space around this point; the skinned ones near the origin
    centre = (CAM[0] + 1500, 0.0, CAM[2] - 900) if name in NODE else (0.0, 0.0, 0.0)
    lights = []
    for k in range(4):
        if variant == 1 and k > 0 or variant == 2 and k == 3:   # absent lights, as the original fills them
            lights.append(None)
        else:
            lights.append(([centre[i] + rng.uniform(-600, 600) for i in range(3)], rng.uniform(400, 4000),
                           [rng.randrange(256) / 128 for _ in range(3)]))
    if name in NODE:
        c[0:4] = cols
        c[4] = [-x for x in cols[0]]
        c[5], c[6], c[7] = list(cols[1]), list(cols[3]), [0, 0, 0, 1]
        c[8] = list(CAM) + [1]
        if name in ('straight', 'lightsource'):
            c[9], c[10], c[11] = [0.0] * 4, [0.5] * 4, [1.0] * 4
            c[12] = [rng.randrange(256) / 128 for _ in range(3)] + [1.0]
            for k, l in enumerate(lights):
                c[13 + 2 * k] = l[0] + [1 / l[1]] if l else [1e6, 1e6, 1e6, 1 / 1000]
                c[14 + 2 * k] = l[2] + [0.0] if l else [0.0] * 4
        else:
            c[9] = [0.5] * 4
            c[10] = [0.2] * 4 if variant != 2 else [0.3, 0.3, 0.6, 1.0]
            c[11] = [0.0025, 0.5 if variant != 2 else 1.5, 5, 0]
            lp = lights[0][0] if lights[0] else [centre[0], 300.0, centre[2]]
            c[12] = lp + [1.0]
            c[13] = [1.0, 0.0, 0.0, 0.0] if variant != 1 else [0.0, 1.0, 0.0, 0.0]
        cb = b''.join(struct.pack('<4f', *c[i]) for i in range(21))
    else:
        c[0:4] = [list(r) for r in VP]
        c[4] = list(CAM) + [1]
        c[5] = [0.5, 0.5, 0.5, 1.0]
        c[6] = [rng.uniform(0.5, 1) for _ in range(3)] + [rng.uniform(0.05, 1)]
        c[7] = [0.0] * 4 if variant != 2 else [rng.uniform(0, 0.2) for _ in range(3)] + [0.0]
        if name == 'cartoon' and variant == 1:   # no light 0: every light absent, ramp (0, 1)
            lights = [None] * 4
        for k, l in enumerate(lights):
            c[8 + k] = l[0] + [1.0] if l else [1e10, 1e10, 1e10, 1.0]
            c[12][k] = 1 / l[1] if l else 1e10
            c[13 + k] = l[2] + [0.0] if l else [0.0] * 4
        if name == 'cartoon':
            c[13][0:2] = [1.0, 0.0] if lights[0] else [0.0, 1.0]
        for b in range(16):
            c[17 + 3 * b:20 + 3 * b] = rot_rows(rng)
        cb = b''.join(struct.pack('<4f', *c[i]) for i in range(65))
    return c, cb


def vertices(name, rng, n, c):
    """n vertices: the interpreter's input registers by usage, and the vertex bytes for build/vsout.exe"""
    out, raw = [], bytearray()
    centre = (CAM[0] + 1500, 0.0, CAM[2] - 900)
    for _ in range(n):
        pos = [centre[i] + rng.uniform(-700, 700) for i in range(3)]
        nrm = unit(rng)
        col = bytes(rng.randrange(256) for _ in range(4))
        uv = [rng.uniform(-2, 2), rng.uniform(-2, 2)]
        reg = {'position': pos + [1.0], 'normal': nrm + [1.0], 'color': d3dcolor(col), 'texcoord': uv + [0.0, 1.0]}
        if name in NODE:
            raw += struct.pack('<6f', *pos, *nrm) + col + struct.pack('<2f', *uv)
        else:
            # positions in bone space: the skinned ones move them by the bone rows, so keep them small
            pos = [rng.uniform(-150, 150) for _ in range(3)]
            reg['position'] = pos + [1.0]
            w0 = rng.uniform(0, 1)
            s0, s1 = rng.randrange(16), rng.randrange(16)
            slots = bytes([rng.randrange(256), s1, s0, rng.randrange(256)])   # byte 2 = .x, byte 1 = .y
            reg['blendweight'] = [w0, 1 - w0, 0.0, 0.0]
            reg['blendindices'] = d3dcolor(slots)
            raw += struct.pack('<10f', *pos, *nrm, w0, 1 - w0, 0.0, 0.0) + slots + col + struct.pack('<2f', *uv)
        out.append(reg)
    return out, bytes(raw)


# --- the comparison -----------------------------------------------------------------------------------------------
def source(name, game):
    if name in INLINE:
        from exelib import Exe
        exe = Exe(os.path.join(game, 'Strawberry.exe'))
        va = INLINE[name]
        b = exe.bytes_at(va, 1024)
        return b[:b.index(b'\0')].decode('latin1')
    return open(os.path.join(game, 'Shaders', FILES[name]), encoding='latin1').read()


def main():
    ap = argparse.ArgumentParser(usage=__doc__)
    ap.add_argument('game', nargs='?', default=os.path.join(ROOT, 'game'))
    ap.add_argument('--programs', default='straight,lightsource,toon,outline,skin2,cartoon')
    ap.add_argument('--n', type=int, default=2000)
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--tol', type=float, default=64)
    ap.add_argument('--keep')
    ap.add_argument('-v', action='store_true')
    a = ap.parse_args()
    vsout = os.path.join(ROOT, 'build', 'vsout.exe')
    if not os.path.isfile(vsout):
        raise SystemExit('shadercmp: build/vsout.exe missing: run build.bat vsout')
    work = a.keep or tempfile.mkdtemp(prefix='shadercmp')
    os.makedirs(work, exist_ok=True)
    bad_total = 0
    for name in a.programs.split(','):
        prog, decl, defs = parse(source(name, a.game))
        for variant in range(3):
            rng = random.Random(a.seed * 1000 + variant * 7 + len(name))
            c, cb = consts(name, rng, variant)
            for r, val in defs.items():
                c[r] = val
            vin, raw = vertices(name, rng, a.n, c)
            cbf, vf, of = (os.path.join(work, '%s%d.%s' % (name, variant, e)) for e in ('cb', 'vtx', 'out'))
            open(cbf, 'wb').write(cb)
            open(vf, 'wb').write(raw)
            subprocess.run([vsout, name, cbf, vf, of], check=True)
            got = open(of, 'rb').read()
            worst, nbad, skipped = {}, 0, 0
            for i, reg in enumerate(vin):
                v = {r: reg[u] for r, u in decl.items()}
                o = run(prog, v, c)
                h = struct.unpack_from('<12f', got, i * 48)
                if any(math.isinf(x) or math.isnan(x) for vals in o.values() for p in vals for x in p):
                    skipped += 1   # the original divides by zero (cartoon: every light out of range)
                    continue
                for key, lo, k in (('oPos', 0, 4), ('oD0', 4, 4), ('oT0', 8, 2), ('oT1', 10, 2)):
                    if key not in o:
                        continue
                    ref = [x for x, _ in o[key][:k]]
                    mag = [m for _, m in o[key][:k]]
                    if key == 'oD0':
                        ref = [min(1.0, max(0.0, x)) for x in ref]
                    for j in range(k):
                        # in float32 ulps of the terms' magnitude (at least of 1/256: the colours' own step)
                        e = abs(ref[j] - h[lo + j]) / (max(mag[j], 1 / 256) * ULP)
                        if e > worst.get(key, (0,))[0]:
                            worst[key] = (e, i, j, ref[j], h[lo + j])
                        if e > a.tol:
                            nbad += 1
                            if a.v and nbad <= 5:
                                print('  %s v%d %s.%s: vs.1.1 %.7g, HLSL %.7g (%.0f ulps of %.4g)' % (
                                    name, i, key, 'xyzw'[j], ref[j], h[lo + j], e, mag[j]))
            bad_total += nbad
            print('%-12s set %d: %d vertices%s, %s; %s' % (
                name, variant, a.n, ' (%d skipped: the original divides by 0)' % skipped if skipped else '',
                ', '.join('%s %.1f' % (k, w[0]) for k, w in sorted(worst.items())),
                'OK' if not nbad else '%d components past %g ulps' % (nbad, a.tol)))
    sys.exit(1 if bad_total else 0)


if __name__ == '__main__':
    main()
