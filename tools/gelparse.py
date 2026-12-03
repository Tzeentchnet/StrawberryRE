#!/usr/bin/env python3
"""Parser for the .gel files (static level geometry, kd-tree, sectors) of
Strawberry Shortcake: The Sweet Dreams Game (Eko Software, 2007).

Ported from WoodyRE's tools/gelparse.py and changed where Strawberry.exe's loader differs
(loader 0x413d50, called from LoadLevel 0x406b20; reads with fread through 0x447160).
See docs/FORMAT_GEL.md.

File order:
  [1] u32 npoly, u32 nidx, npoly x { u32 n, u32 material, f32 plane[4], u32 idx[n] }
  [2] u32 ngroup, ngroup x u32 end                       (Woody: portals, then groups with portal lists)
  [3] u32 nvert, nvert x { f32 x, y, z, u32 colour }     (colour 0x00RRGGBB, kept as RGB555)
  [4] u32 ncell, ncell x { u32 np, u32 poly[np], f32 bbox[6], i32 link[6], u32 nn, node[nn] }
  [5] u32 nnode, nnode x { i32 type, f32 d, i32 child_le, i32 child_gt }   (Woody: count not stored)
  [6] u32 nsect, nsect x { same record as [4] }

Use as a module:  parse_gel(data) -> dict, kd_lookup, kd_sector, neighbour_cell
Use as a script:  python tools/gelparse.py [file.gel ...]   (no arguments: every game/StrawData/*/*.gel)
"""
import glob
import os
import struct
import sys

INT_MIN = -0x80000000


class Reader:
    def __init__(self, data):
        self.data = data
        self.pos = 0

    def _take(self, fmt, n):
        size = struct.calcsize('<%d%s' % (n, fmt))
        if self.pos + size > len(self.data):
            raise EOFError('read past end of file at 0x%x (+%d)' % (self.pos, size))
        v = struct.unpack_from('<%d%s' % (n, fmt), self.data, self.pos)
        self.pos += size
        return v

    def u32(self):
        return self._take('I', 1)[0]

    def i32(self):
        return self._take('i', 1)[0]

    def u32s(self, n):
        return list(self._take('I', n))

    def i32s(self, n):
        return list(self._take('i', n))

    def f32s(self, n):
        return list(self._take('f', n))


def _read_polygons(r):
    """Section 1 (gel+0x10 count, +0x14 ptr[]): engine record 0x1c + 4n bytes, +4 = frame stamp (-1, 0x4177e0)."""
    count = r.u32()
    total = r.u32()
    polys = []
    got = 0
    for _ in range(count):
        n = r.u32()
        mat = r.u32()
        plane = r.f32s(4)
        polys.append({'material': mat, 'plane': plane, 'indices': r.u32s(n)})
        got += n
    if got != total:
        raise ValueError('index total mismatch: header %d, sum %d' % (total, got))
    return polys


def _read_kd_node(r):
    t = r.i32()
    d = r.f32s(1)[0]
    c0, c1 = r.i32s(2)
    axis = struct.unpack('<h', struct.pack('<H', t & 0xFFFF))[0]
    return {'axis': axis, 'sector': t >> 16, 'raw_type': t, 'd': d, 'split': -d, 'child_le': c0, 'child_gt': c1}


def _read_cell(r):
    """Cell / sector record (engine object 0x4c bytes, vtable 0x4bbe90).

    u32 np, np x u32 poly (+8/+0xc), f32 bbox[6] xmin,xmax,ymin,ymax,zmin,zmax (+0x28), i32 link[6] for the faces
    -x,+x,-y,+y,-z,+z (+0x10), u32 nn, nn x 16-byte node (+0x48). Link: INT_MIN none, < 0 cell ~link, >= 0 root
    of a local subtree whose child indices are relative to the root.
    """
    polys = r.u32s(r.u32())
    bbox = r.f32s(6)
    links = r.i32s(6)
    nodes = [_read_kd_node(r) for _ in range(r.u32())]
    return {'polys': polys, 'bbox': bbox, 'links': links, 'nodes': nodes}


def parse_gel(data):
    r = Reader(data)
    gel = {'polys': _read_polygons(r)}
    ngroup = r.u32()                                   # gel+0x30, 0x1c-byte records at +0x34
    gel['groups'] = [{'end': e} for e in r.u32s(ngroup)]
    verts = []
    for _ in range(r.u32()):                           # gel+4: xyz at +8, RGB555 at +0xc
        x, y, z = r.f32s(3)
        c = r.u32()
        rgb555 = ((c >> 19) & 31) << 10 | ((c >> 11) & 31) << 5 | ((c >> 3) & 31)
        verts.append({'pos': (x, y, z), 'colour': c, 'rgb555': rgb555})
    gel['verts'] = verts
    gel['cells'] = [_read_cell(r) for _ in range(r.u32())]         # gel+0x1c / +0x20
    gel['kdtree'] = [_read_kd_node(r) for _ in range(r.u32())]     # gel+0x18
    gel['sectors'] = [_read_cell(r) for _ in range(r.u32())]       # gel+0x24 / +0x28
    gel['consumed'] = r.pos
    gel['size'] = len(data)
    return gel


def kd_lookup(gel, point):
    """Leaf cell (index into gel['cells']) holding the point."""
    nodes = gel['kdtree']
    i = 0
    while True:
        n = nodes[i]
        c = n['child_le'] if point[n['axis']] + n['d'] <= 0 else n['child_gt']
        if c < 0:
            return ~c
        i = c


def kd_sector(gel, point):
    """Sector (index into gel['sectors']) of a point: the first node on the way down with a sector number."""
    nodes = gel['kdtree']
    n = nodes[0]
    while n['sector'] == -1:
        n = nodes[n['child_le'] if point[n['axis']] + n['d'] <= 0 else n['child_gt']]
    return n['sector']


def neighbour_cell(cells, cell_index, face, point):
    v = cells[cell_index]['links'][face]
    if v == INT_MIN:
        return None
    if v < 0:
        return ~v
    nodes = cells[cell_index]['nodes']
    k = 0
    while True:
        n = nodes[v + k]
        c = n['child_le'] if point[n['axis']] + n['d'] <= 0 else n['child_gt']
        if c < 0:
            return ~c
        k = c


def validate(gel):
    """The invariants WoodyRE checks on Woody's files. Returns a list of problems (empty = all hold)."""
    bad = []
    nv = len(gel['verts'])
    npoly = len(gel['polys'])
    if any(i >= nv for p in gel['polys'] for i in p['indices']):
        bad.append('vertex index out of range')
    ends = [g['end'] for g in gel['groups']]
    if ends and (ends[-1] != npoly or ends != sorted(ends)):
        bad.append('group ends do not cover the polygons in order (last %d, npoly %d)' % (ends[-1], npoly))
    ncells = len(gel['cells'])
    if len(gel['kdtree']) != ncells - 1:
        bad.append('kd nodes %d != cells - 1 (%d)' % (len(gel['kdtree']), ncells - 1))
    for n in gel['kdtree']:
        for c in (n['child_le'], n['child_gt']):
            if not ((0 <= c < len(gel['kdtree'])) or (c < 0 and ~c < ncells)):
                bad.append('kd child out of range')
                break
    roots = [n['sector'] for n in gel['kdtree'] if n['sector'] != -1]
    if sorted(roots) != list(range(len(gel['sectors']))):
        bad.append('sector roots are not exactly 0..nsect-1')
    for i, c in enumerate(gel['cells']):
        lo, hi = c['bbox'][0::2], c['bbox'][1::2]
        centre = [(a + b) / 2 for a, b in zip(lo, hi)]
        if kd_lookup(gel, centre) != i:
            bad.append('cell %d: centre does not descend into itself' % i)
            break
    opposite = (1, 0, 3, 2, 5, 4)
    for arr, name in ((gel['cells'], 'cells'), (gel['sectors'], 'sectors')):
        for ci, c in enumerate(arr):
            if any(i >= npoly for i in c['polys']):
                bad.append('%s %d: polygon index out of range' % (name, ci))
            covered = set()
            for face, v in enumerate(c['links']):
                if v == INT_MIN:
                    continue
                if v < 0:
                    leaves = [~v]
                else:
                    stack, seen, leaves = [0], set(), []
                    while stack:
                        k = stack.pop()
                        if k in seen or v + k >= len(c['nodes']):
                            bad.append('%s %d: bad neighbour subtree' % (name, ci))
                            stack = []
                            break
                        seen.add(k)
                        n = c['nodes'][v + k]
                        for ch in (n['child_le'], n['child_gt']):
                            (leaves.append(~ch) if ch < 0 else stack.append(ch))
                    covered |= {v + k for k in seen}
                for L in leaves:
                    if L >= len(arr) or abs(arr[L]['bbox'][opposite[face]] - c['bbox'][face]) >= 1e-2:
                        bad.append('%s %d: neighbour %d does not border face %d' % (name, ci, L, face))
            if len(covered) != len(c['nodes']):
                bad.append('%s %d: unused neighbour-tree nodes' % (name, ci))
    return bad


def default_files():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'game', 'StrawData')
    return sorted(glob.glob(os.path.join(root, '*', '*.gel')))


def main(argv):
    files = argv[1:] or default_files()
    ok = True
    for f in files:
        name = os.path.splitext(os.path.basename(f))[0]
        try:
            g = parse_gel(open(f, 'rb').read())
        except Exception as e:  # noqa: BLE001
            ok = False
            print('%-8s FAILED: %s' % (name, e))
            continue
        if g['consumed'] != g['size']:
            ok = False
            print('%-8s FAILED: consumed %d of %d bytes' % (name, g['consumed'], g['size']))
            continue
        bad = validate(g)
        mats = sorted({p['material'] for p in g['polys']})
        print('%-8s polys=%6d groups=%4d verts=%6d cells=%4d kd=%4d sectors=%3d materials=%d (max 0x%x)%s' % (
            name, len(g['polys']), len(g['groups']), len(g['verts']), len(g['cells']), len(g['kdtree']),
            len(g['sectors']), len(mats), mats[-1] if mats else 0,
            '' if not bad else '  CHECKS: ' + '; '.join(sorted(set(bad))[:4])))
        ok = ok and not bad
    print('ALL OK (%d files, every byte consumed, all checks hold)' % len(files) if ok else 'ERRORS')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
