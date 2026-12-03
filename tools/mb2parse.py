#!/usr/bin/env python3
"""Parser for the .mb2 files (node name table) of Strawberry Shortcake: The Sweet Dreams Game (Eko Software, 2007).

Read by the model library ctor 0x41e500 (global 0x4efd80) before the .ins. See docs/FORMAT_MB2.md.
  'BNAM', u32 size (file size - 8), u32 count (-> lib+0xf0), count x {u32 len, len bytes}  (-> lib+0xf4[i])
Each name ends with its NUL, which len counts. Name 0 is empty. The .ins node id (node+0x24) indexes this table.
The engine only looks at a name's first character: '~' (0x436381, 0x436bd1, 0x43e228, 0x43e769, 0x443d9a,
0x443f70) and 0xa4 '¤' (0x43e2e5).

Use as a module:  parse_mb2(data) -> dict, validate(mb2, ins=None) -> list of problems
Use as a script:  python tools/mb2parse.py [file.mb2 ...]   (no arguments: every game/StrawData/*/*.mb2, checked
                  against the level's .ins node ids)
                  --dump FILE   the names, with the .ins nodes that use them
"""
import glob
import os
import struct
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))


def parse_mb2(data):
    if len(data) < 12:
        raise EOFError('file too short')
    tag, size, count = struct.unpack_from('<4sII', data, 0)
    o = 12
    names = []
    for _ in range(count):
        if o + 4 > len(data):
            raise EOFError('read past EOF at 0x%x' % o)
        n = struct.unpack_from('<I', data, o)[0]
        o += 4
        if o + n > len(data):
            raise EOFError('read past EOF at 0x%x' % o)
        names.append(data[o:o + n])
        o += n
    return {'tag': tag, 'size_field': size, 'raw': names,
            'names': [x.rstrip(b'\0').decode('latin-1') for x in names], 'consumed': o, 'size': len(data)}


def validate(m, ins=None):
    bad = []
    if m['tag'] != b'BNAM':
        bad.append('tag %r' % m['tag'])
    if m['size_field'] != m['size'] - 8:
        bad.append('size field %d != file size - 8' % m['size_field'])
    for i, raw in enumerate(m['raw']):
        if not raw.endswith(b'\0') or b'\0' in raw[:-1]:
            bad.append('name %d not one NUL-terminated string' % i)
    if m['names'] and m['names'][0] != '':
        bad.append('name 0 is not empty')
    if ins is not None:
        ids = {nd['id'] for mdl in ins['models'] for nd in mdl['nodes']}
        if ids != set(range(1, len(m['names']))):
            bad.append('.ins node ids are not exactly 1..%d (%d ids, max %d)' % (
                len(m['names']) - 1, len(ids), max(ids) if ids else -1))
    return bad


def prefix(name):
    return name[0] if name and name[0] in '~@\xa4' else ''


def main(argv):
    import insparse
    args = argv[1:]
    if args and args[0] == '--dump':
        for f in args[1:]:
            m = parse_mb2(open(f, 'rb').read())
            ins = insparse.parse_ins(open(f[:-4] + '.ins', 'rb').read())
            users = {}
            for mi, mdl in enumerate(ins['models']):
                for ni, nd in enumerate(mdl['nodes']):
                    users.setdefault(nd['id'], []).append('m%d.n%d(k%d)' % (mi, ni, nd['kind']))
            for i, n in enumerate(m['names']):
                print('%4d %-32s %s' % (i, n, ' '.join(users.get(i, []))))
        return 0
    files = args or sorted(glob.glob(os.path.join('game', 'StrawData', '*', '*.mb2')))
    ok = True
    for f in files:
        name = os.path.basename(f)
        try:
            m = parse_mb2(open(f, 'rb').read())
        except Exception as e:  # noqa: BLE001
            ok = False
            print('%-14s FAILED: %s' % (name, e))
            continue
        ins = None
        try:
            ins = insparse.parse_ins(open(f[:-4] + '.ins', 'rb').read())
        except OSError:
            pass
        bad = [] if m['consumed'] == m['size'] else ['consumed %d of %d' % (m['consumed'], m['size'])]
        bad += validate(m, ins)
        pre = Counter(prefix(n) for n in m['names'][1:])
        print('%-14s names=%4d  ~:%3d  @:%3d  \xa4:%2d  plain:%3d%s' % (
            name, len(m['names']), pre['~'], pre['@'], pre['\xa4'], pre[''],
            '' if not bad else '  CHECKS: ' + '; '.join(bad[:4])))
        ok = ok and not bad
    print('ALL OK (%d files, every byte consumed, all checks hold)' % len(files) if ok else 'ERRORS')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
