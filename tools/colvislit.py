#!/usr/bin/env python3
"""Parser for the .col, .vis and .lit files of Strawberry Shortcake: The Sweet Dreams Game (Eko Software, 2007).

Compared with Woody Woodpecker (WoodyRE docs/FORMAT_TEX_COL_VIS_LIT.md §2-4). See docs/FORMAT_COL_VIS_LIT.md.
Loader addresses (Strawberry.exe):
  0x41c560  .col (called from the model loader 0x41e500 after the .hsm): gel+0x1c cells x {u32 n, u32 ref[n]},
            ref = (phase mask << 16) | .ins object index; one pool the size of the file at gel+0x50
  0x414420  .vis (LoadLevel 0x406b20): gel+0x24 SECTORS (Woody: cells) x
            {u32 nentry, u32 npair_total, nentry x {u32 id, u32 npair, npair x (u32 sector, u32 group)}} -> gel+0x2c
  0x41f880  .lit (light system ctor, global 0x4efda8): u32 magic 0x20031126 (read, never checked), u32 nlight,
            nlight x {u32 id, u32 kind, f32 pos[3], f32 rgb[3], f32 range}, then one u32 that is never read.
            Woody's per-light face lists / shadow BSPs, probes and per-sector trailer are gone.

Use as a module:  parse_col(data, ncell), parse_vis(data, nsect), parse_lit(data), validate(...)
Use as a script:  python tools/colvislit.py [LEVEL ...]   (no arguments: every level in game/StrawData)
                  --dump LEVEL   the lights, the .vis entry stats and the .col reference stats of one level
"""
import glob
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gelparse   # noqa: E402
import insparse   # noqa: E402

LIT_MAGIC = 0x20031126     # date 26-11-2003 (Woody: 0x20010822)
RANGE_DEFAULT = 10000.0    # 0x41fa9f: a range below 1.0 (0x4bb250) becomes 10000.0 (0x461c4000)


class Reader:
    def __init__(self, data):
        self.d = data
        self.o = 0

    def u32s(self, n):
        if self.o + 4 * n > len(self.d):
            raise EOFError('read past EOF at 0x%x' % self.o)
        v = struct.unpack_from('<%dI' % n, self.d, self.o)
        self.o += 4 * n
        return list(v)

    def u32(self):
        return self.u32s(1)[0]

    def f32s(self, n):
        if self.o + 4 * n > len(self.d):
            raise EOFError('read past EOF at 0x%x' % self.o)
        v = struct.unpack_from('<%df' % n, self.d, self.o)
        self.o += 4 * n
        return list(v)


def parse_col(data, ncell):
    """One record per .gel cell (gel+0x1c), in cell order: cell+0x40 = n, cell+0x44 = refs (NULL when n == 0)."""
    r = Reader(data)
    cells = []
    for _ in range(ncell):
        n = r.u32()
        cells.append(r.u32s(n))
    return {'cells': cells, 'consumed': r.o, 'size': len(data)}


def parse_vis(data, nsect):
    """One record per .gel sector (gel+0x24). The engine record is {u32 nentry, entries} (8 * (A + B) + 4 bytes)."""
    r = Reader(data)
    sectors = []
    for _ in range(nsect):
        nentry = r.u32()
        total = r.u32()
        entries = []
        for _ in range(nentry):
            eid = r.u32()
            npair = r.u32()
            flat = r.u32s(2 * npair)
            entries.append({'id': eid, 'pairs': list(zip(flat[0::2], flat[1::2]))})
        sectors.append({'total': total, 'entries': entries})
    return {'sectors': sectors, 'consumed': r.o, 'size': len(data)}


def parse_lit(data):
    """Light records of 0x48 bytes in memory (vector ctor 0x41fc10): +4 id, +0x30 kind (overwritten with 3),
    +0xc pos, +0x38 rgb, +0x34 range, +0x18 = sector of pos (0x416d90), +8 flags = (0 & ~0x1d) | 2."""
    r = Reader(data)
    out = {'magic': r.u32()}
    lights = []
    for _ in range(r.u32()):
        lid = r.u32()
        kind = r.u32()
        pos = r.f32s(3)
        rgb = r.f32s(3)
        rng = r.f32s(1)[0]
        lights.append({'id': lid, 'index': lid & 0xFFFFFF, 'type': lid >> 24, 'kind': kind, 'pos': pos, 'rgb': rgb,
                       'range': rng, 'range_used': rng if rng >= 1.0 else RANGE_DEFAULT})
    out['lights'] = lights
    out['consumed_by_exe'] = r.o
    out['trailer'] = r.u32s((len(data) - r.o) // 4)
    out['consumed'] = r.o
    out['size'] = len(data)
    return out


def validate(gel, ins, col, vis, lit):
    bad = []
    nobj = ins['nslots']
    ngroup = len(gel['groups'])
    nsect = len(gel['sectors'])
    for i, refs in enumerate(col['cells']):
        seen = set()
        for v in refs:
            if (v & 0xFFFF) >= nobj:
                bad.append('col cell %d: object %d >= %d' % (i, v & 0xFFFF, nobj))
            if (v >> 16) == 0:
                bad.append('col cell %d: phase mask 0' % i)
            if v in seen:
                bad.append('col cell %d: duplicate ref' % i)
            seen.add(v)
    for i, s in enumerate(vis['sectors']):
        if s['total'] != sum(len(e['pairs']) for e in s['entries']):
            bad.append('vis sector %d: total %d != sum of pairs' % (i, s['total']))
        ids = [e['id'] for e in s['entries']]
        if len(set(ids)) != len(ids):
            bad.append('vis sector %d: duplicate entry id' % i)
        for e in s['entries']:
            if e['id'] >= ngroup:
                bad.append('vis sector %d: entry id %d >= %d groups' % (i, e['id'], ngroup))
            for sec, grp in e['pairs']:
                if sec >= nsect:
                    bad.append('vis sector %d: sector %d >= %d' % (i, sec, nsect))
                if grp >= ngroup:
                    bad.append('vis sector %d: group %d >= %d' % (i, grp, ngroup))
    if lit['magic'] != LIT_MAGIC:
        bad.append('lit magic 0x%08x' % lit['magic'])
    if lit['trailer'] != [0]:
        bad.append('lit trailer %r' % lit['trailer'])
    for L in lit['lights']:
        if L['index'] >= nobj:
            bad.append('lit light id 0x%x: index >= %d' % (L['id'], nobj))
    # The object table (gel+0x40, nslots entries) is filled by the .ins instances, the .ins cameras and the lights:
    # together they must use every slot exactly once.
    used = [i['index'] for m in ins['models'] for i in m['instances']] + [c['index'] for c in ins['cameras']] + \
           [L['index'] for L in lit['lights']]
    if sorted(used) != list(range(nobj)):
        bad.append('object slots: %d used (%d distinct) of %d' % (len(used), len(set(used)), nobj))
    return bad


def level_dirs():
    return sorted(d for d in glob.glob(os.path.join('game', 'StrawData', '*')) if os.path.isdir(d)
                  and os.path.exists(os.path.join(d, os.path.basename(d) + '.col')))


def load_level(d):
    name = os.path.basename(d)
    p = lambda ext: open(os.path.join(d, name + ext), 'rb').read()   # noqa: E731
    gel = gelparse.parse_gel(p('.gel'))
    ins = insparse.parse_ins(p('.ins'))
    col = parse_col(p('.col'), len(gel['cells']))
    vis = parse_vis(p('.vis'), len(gel['sectors']))
    lit = parse_lit(p('.lit'))
    return name, gel, ins, col, vis, lit


def dump(d):
    name, gel, ins, col, vis, lit = load_level(d)
    print('%s: magic 0x%08x, %d light(s)' % (name, lit['magic'], len(lit['lights'])))
    for L in lit['lights']:
        print('  light id 0x%08x (object %d, type %d) kind %d pos (%.1f, %.1f, %.1f) rgb (%g, %g, %g) range %g' % (
            L['id'], L['index'], L['type'], L['kind'], *L['pos'], *L['rgb'], L['range']))
    from collections import Counter
    ne = Counter(len(s['entries']) for s in vis['sectors'])
    ids = Counter(e['id'] for s in vis['sectors'] for e in s['entries'])
    grps = Counter(g for s in vis['sectors'] for e in s['entries'] for _, g in e['pairs'])
    selfs = sum(1 for i, s in enumerate(vis['sectors']) if any(sec == i for e in s['entries'] for sec, _ in e['pairs']))
    npairs = [sum(len(e['pairs']) for e in s['entries']) for s in vis['sectors']]
    print('  vis: %d sectors, entries/sector %s, entry ids %s, pair groups %s, %d list themselves, pairs min/avg/max '
          '%d/%.1f/%d' % (len(vis['sectors']), dict(ne), dict(ids), dict(sorted(grps.items())[:12]), selfs,
                          min(npairs), sum(npairs) / len(npairs), max(npairs)))
    refs = [v for c in col['cells'] for v in c]
    masks = Counter(v >> 16 for v in refs)
    print('  col: %d cells, %d refs, %d empty cells, %d distinct objects, full-mask %d, partial %d' % (
        len(col['cells']), len(refs), sum(1 for c in col['cells'] if not c), len({v & 0xFFFF for v in refs}),
        masks.get(0xFFFF, 0), len(refs) - masks.get(0xFFFF, 0)))


def main(argv):
    args = argv[1:]
    if args and args[0] == '--dump':
        for n in args[1:]:
            dump(os.path.join('game', 'StrawData', n))
        return 0
    dirs = [os.path.join('game', 'StrawData', a) for a in args] if args else level_dirs()
    ok = True
    for d in dirs:
        try:
            name, gel, ins, col, vis, lit = load_level(d)
        except Exception as e:  # noqa: BLE001
            ok = False
            print('%-8s FAILED: %s' % (os.path.basename(d), e))
            continue
        bad = []
        for tag, x in (('col', col), ('vis', vis), ('lit', lit)):
            if x['consumed'] != x['size']:
                bad.append('%s consumed %d of %d' % (tag, x['consumed'], x['size']))
        bad += validate(gel, ins, col, vis, lit)
        nref = sum(len(c) for c in col['cells'])
        npair = sum(len(e['pairs']) for s in vis['sectors'] for e in s['entries'])
        print('%-8s col: cells=%4d refs=%6d  vis: sectors=%3d pairs=%6d  lit: lights=%d%s' % (
            name, len(col['cells']), nref, len(vis['sectors']), npair, len(lit['lights']),
            '' if not bad else '  CHECKS: ' + '; '.join(sorted(set(bad))[:4])))
        ok = ok and not bad
    print('ALL OK (%d levels, every byte consumed, all checks hold)' % len(dirs) if ok else 'ERRORS')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
