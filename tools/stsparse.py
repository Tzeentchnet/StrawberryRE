#!/usr/bin/env python3
"""Parser for the .sts / .std files (static world render meshes) of Strawberry Shortcake: The Sweet Dreams Game
(Eko Software, 2007). New in Strawberry: Woody drew the world from the .gel polygons. See docs/FORMAT_STS.md.

Loader 0x4200c0(this, path, use_std), called once from LoadLevel (0x406c95) with use_std = 0, so only the .sts is
ever read. use_std != 0 would load the .std instead and replace every vertex colour with a debug colour made from
the position. The object (0x18 bytes) is kept in the global 0x4efe8c.

File order (all little-endian):
  u32 nbatch                     -> +8 (batch records of 0x18 bytes at +0xc)
  u32 size                       the file size, read and ignored
  nbatch x {u32 nsub, u32 a, u32 b, u32 offset}  -> batch+0x10 = nsub; a, b, offset are read and dropped
  nbatch x nsub x SUB            batch by batch
  SUB = u32 nstrip, u32 material (-> sub+0), u32 nidx (sum of the strip lengths: temp allocation only),
        u32 nvert (-> sub+4), nvert x f32[3] pos, nvert x f32[2] uv, nvert x u32 colour,
        nstrip x {u32 n, n x u32 index}
  Every strip becomes n-2 triangles with alternating winding (0x4205d6) in one 16-bit index buffer per batch, and the
  vertices go into one FVF 0x142 (XYZ | DIFFUSE | TEX1, 24-byte) vertex buffer per batch. Indices are local to the
  sub and the loader does not rebase them (open point, see the doc).
  File colour c -> D3DCOLOR ((c + 0xff) << 24) | (c >> 8): the file holds R,G,B in the high three bytes and
  alpha - 1 in the low byte.

Use as a module:  parse_sts(data) -> dict, triangles(strip) -> list of (a, b, c), d3dcolor(c)
Use as a script:  python tools/stsparse.py [file ...]   (no arguments: every game/StrawData/*/*.sts and .std)
                  --dump FILE   one line per batch / sub
"""
import glob
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))


class Reader:
    def __init__(self, data):
        self.d = data
        self.o = 0

    def take(self, fmt, n):
        size = 4 * n
        if self.o + size > len(self.d):
            raise EOFError('read past EOF at 0x%x (+%d)' % (self.o, size))
        v = struct.unpack_from('<%d%s' % (n, fmt), self.d, self.o)
        self.o += size
        return v

    def u32(self):
        return self.take('I', 1)[0]


def d3dcolor(c):
    return (((c + 0xFF) << 24) | (c >> 8)) & 0xFFFFFFFF


def triangles(strip):
    """0x4205d6: triangle k of a strip is (s[k], s[k+1], s[k+2]) for even k and (s[k+2], s[k+1], s[k]) for odd k."""
    out = []
    for k in range(len(strip) - 2):
        a, b, c = strip[k], strip[k + 1], strip[k + 2]
        out.append((a, b, c) if k % 2 == 0 else (c, b, a))
    return out


def parse_sts(data):
    r = Reader(data)
    nbatch = r.u32()
    out = {'size_field': r.u32()}
    batches = []
    for _ in range(nbatch):
        nsub, a, b, off = r.take('I', 4)
        batches.append({'nsub': nsub, 'a': a, 'b': b, 'offset': off, 'subs': []})
    for bt in batches:
        bt['file_pos'] = r.o
        for _ in range(bt['nsub']):
            nstrip = r.u32()
            sub = {'material': r.u32(), 'nidx': r.u32()}
            nvert = r.u32()
            p = r.take('f', 3 * nvert)
            uv = r.take('f', 2 * nvert)
            sub['pos'] = [p[3 * i:3 * i + 3] for i in range(nvert)]
            sub['uv'] = [uv[2 * i:2 * i + 2] for i in range(nvert)]
            sub['colour'] = list(r.take('I', nvert))
            strips = []
            for _ in range(nstrip):
                n = r.u32()
                strips.append(list(r.take('I', n)))
            sub['strips'] = strips
            bt['subs'].append(sub)
    out['batches'] = batches
    out['consumed'] = r.o
    out['size'] = len(data)
    return out


def validate(s, gel=None, nmat=None, is_std=False):
    """Self checks; with the level's parsed .gel and its .mat count also the cross checks (docs/FORMAT_STS.md §4)."""
    bad = []
    if s['size_field'] != s['size']:
        bad.append('size field %d != file size %d' % (s['size_field'], s['size']))
    for bi, bt in enumerate(s['batches']):
        if bt['offset'] != bt['file_pos']:
            bad.append('batch %d: offset 0x%x != 0x%x' % (bi, bt['offset'], bt['file_pos']))
        if bt['a'] != sum(len(sub['strips']) for sub in bt['subs']):
            bad.append('batch %d: a != number of strips' % bi)
        if bt['b'] != sum(sub['nidx'] for sub in bt['subs']):
            bad.append('batch %d: b != number of strip indices' % bi)
        mats = [sub['material'] for sub in bt['subs']]
        if mats != sorted(set(mats)):
            bad.append('batch %d: sub materials not unique and ascending' % bi)
        if nmat is not None and any(m >= nmat for m in mats):
            bad.append('batch %d: material >= %d' % (bi, nmat))
        for si, sub in enumerate(bt['subs']):
            nv = len(sub['pos'])
            if sub['nidx'] != sum(len(t) for t in sub['strips']):
                bad.append('batch %d sub %d: nidx' % (bi, si))
            for t in sub['strips']:
                if len(t) < 3:
                    bad.append('batch %d sub %d: strip of %d' % (bi, si, len(t)))
                if any(i >= nv for i in t):
                    bad.append('batch %d sub %d: index >= nvert' % (bi, si))
    if gel is not None:
        ends = [g['end'] for g in gel['groups']]
        if len(ends) != len(s['batches']):
            bad.append('%d batches != %d .gel groups' % (len(s['batches']), len(ends)))
        elif is_std:
            # .std = the .gel polygons of each group as strips: one sub per batch, same triangle count per group
            starts = [0] + ends[:-1]
            for bi, (a, b) in enumerate(zip(starts, ends)):
                tg = sum(len(gel['polys'][i]['indices']) - 2 for i in range(a, b))
                ts = sum(len(t) - 2 for sub in s['batches'][bi]['subs'] for t in sub['strips'])
                if tg != ts or s['batches'][bi]['nsub'] != 1:
                    bad.append('std batch %d: %d triangles, .gel group has %d' % (bi, ts, tg))
    return bad


def stats(s):
    nsub = sum(bt['nsub'] for bt in s['batches'])
    nv = sum(len(sub['pos']) for bt in s['batches'] for sub in bt['subs'])
    nt = sum(len(t) - 2 for bt in s['batches'] for sub in bt['subs'] for t in sub['strips'])
    return nsub, nv, nt


def default_files():
    return sorted(glob.glob(os.path.join('game', 'StrawData', '*', '*.sts')) +
                  glob.glob(os.path.join('game', 'StrawData', '*', '*.std')))


def dump(path):
    s = parse_sts(open(path, 'rb').read())
    for bi, bt in enumerate(s['batches']):
        print('batch %2d: nsub %d a %d b %d offset 0x%x' % (bi, bt['nsub'], bt['a'], bt['b'], bt['offset']))
        for si, sub in enumerate(bt['subs']):
            print('   sub %2d: material %4d  verts %5d  strips %4d  tris %5d  colour[0] %08x' % (
                si, sub['material'], len(sub['pos']), len(sub['strips']),
                sum(len(t) - 2 for t in sub['strips']), sub['colour'][0] if sub['colour'] else 0))


def main(argv):
    args = argv[1:]
    if args and args[0] == '--dump':
        for f in args[1:]:
            dump(f)
        return 0
    files = args or default_files()
    ok = True
    for f in files:
        name = os.path.basename(f)
        try:
            s = parse_sts(open(f, 'rb').read())
        except Exception as e:  # noqa: BLE001
            ok = False
            print('%-14s FAILED: %s' % (name, e))
            continue
        bad = [] if s['consumed'] == s['size'] else ['consumed %d of %d' % (s['consumed'], s['size'])]
        gel = nmat = None
        base = os.path.splitext(f)[0]
        try:
            import gelparse
            import matparse
            gel = gelparse.parse_gel(open(base + '.gel', 'rb').read())
            nmat = len(matparse.parse_mat(open(base + '.mat', 'rb').read())['materials'])
        except (OSError, ImportError):
            pass
        bad += validate(s, gel, nmat, f.endswith('.std'))
        nsub, nv, nt = stats(s)
        print('%-14s batches=%3d subs=%4d verts=%7d tris=%7d%s' % (
            name, len(s['batches']), nsub, nv, nt, '' if not bad else '  CHECKS: ' + '; '.join(sorted(set(bad))[:4])))
        ok = ok and not bad
    print('ALL OK (%d files, every byte consumed, all checks hold)' % len(files) if ok else 'ERRORS')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
