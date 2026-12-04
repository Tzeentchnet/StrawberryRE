#!/usr/bin/env python3
# vsconst.py - run the original Strawberry.exe under tools/dbglib.py (through tools/vmtrace.py, for its level warp)
# and record what its vertex-shader paths upload: every IDirect3DDevice9::SetVertexShaderConstantF call site, the
# vertex shader bound at each SetVertexShader site, per level. Written for docs/FORMAT_VSH.md.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/vsconst.py [GAME_DIR] [--level NAME] [--seconds N] [--out FILE] [--examples K]
  GAME_DIR defaults to game/. --level warps as in tools/vmtrace.py (Garden, Level_01..08, MG_01..06); without it
  the run stops in the menus. --seconds defaults to 45. The report (default: stdout) lists, per level code file
  loaded and per call site: the number of calls, the shader bound at the time (the last SetVertexShader before it), and for every constant register the
  minimum and maximum of each component over all calls, then the first K distinct uploads (default 1) in full.
"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vmtrace  # noqa: E402

# SetVertexShaderConstantF call sites (tools/comcalls.py --sites SetVertexShaderConstantF), with the function
SITES = {0x424ba3: 0x424810, 0x425371: 0x4250d0, 0x42573c: 0x4253c0, 0x42697c: 0x426650, 0x426aad: 0x426650,
         0x426f9a: 0x426bc0, 0x42706f: 0x426bc0, 0x427897: 0x4274b0, 0x4279b4: 0x4274b0}
# SetVertexShader sites with a non-constant argument (the others pass 0 = fixed function)
VS_SITES = (0x41ac5b, 0x41b07a, 0x42486b, 0x425400, 0x42707e, 0x42714e, 0x4279c4, 0x427df4)
SHADER_TABLE = 0x4caa28    # 5 records of 0x18 bytes; +0x10 = the IDirect3DVertexShader9* (docs/FORMAT_VSH.md)
SHADER_NAMES = ('straight', 'lightsource', '2bones_skin', '2bones_skin#2', 'SkinnedCartoon')
INLINE = {0x50aef8: 'inline_outline', 0x50aefc: 'inline_toon'}   # made by 0x427220
# 0x426bc0 and 0x4274b0 upload before they bind: their constants are for the inline pair (toon, then outline)
STATIC_VS = {0x426f9a: 'inline_toon+outline', 0x42706f: 'inline_toon+outline', 0x427897: 'inline_toon+outline',
             0x4279b4: 'inline_toon+outline'}


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser()
    ap.add_argument('gamedir', nargs='?', default=os.path.join(os.path.dirname(here), 'game'))
    ap.add_argument('--level')
    ap.add_argument('--seconds', type=float, default=45)
    ap.add_argument('--out', default='-')
    ap.add_argument('--examples', type=int, default=1)
    a = ap.parse_args()
    out = sys.stdout if a.out == '-' else open(a.out, 'w', encoding='utf-8')
    argv = [a.gamedir, '--seconds', str(a.seconds), '--quiet-ticks', '--out', os.devnull]
    if a.level:
        argv += ['--level', a.level]
    st = {'level': '(boot)', 'vs': 0}
    rec = {}                   # (level, site) -> {'n', 'vs', 'start', 'lo', 'hi', 'ex'}

    def shader_name(dbg, h):
        if h == 0:
            return 'none'
        for i, name in enumerate(SHADER_NAMES):
            if dbg.u32(SHADER_TABLE + i * 0x18 + 0x10) == h:
                return name
        for va, name in INLINE.items():
            if dbg.u32(va) == h:
                return name
        return '%08x' % h

    def make_const(site):
        def handler(ctx):
            dbg = handler.dbg
            start, ptr, count = dbg.u32(ctx.Esp + 4), dbg.u32(ctx.Esp + 8), dbg.u32(ctx.Esp + 12)
            vals = struct.unpack('<%df' % (4 * count), dbg.read(ptr, 16 * count))
            key = (st['level'], site, STATIC_VS.get(site) or shader_name(dbg, st['vs']))
            r = rec.setdefault(key, {'n': 0, 'start': set(), 'count': set(), 'lo': {}, 'hi': {}, 'ex': []})
            r['n'] += 1
            r['start'].add(start)
            r['count'].add(count)
            for i, v in enumerate(vals):
                k = (start + i // 4, i % 4)
                if v == v:     # NaN (uninitialised stack) is left out of the range
                    r['lo'][k] = min(r['lo'].get(k, v), v)
                    r['hi'][k] = max(r['hi'].get(k, v), v)
            if len(r['ex']) < a.examples and (start, vals) not in r['ex']:
                r['ex'].append((start, vals))
        return handler

    def make_vs(site):
        def handler(ctx):
            st['vs'] = handler.dbg.u32(ctx.Esp + 4)
        return handler

    def setup(dbg, args):
        for site in SITES:
            h = make_const(site)
            h.dbg = dbg
            dbg.pre_bps[site] = h
        for site in VS_SITES:
            h = make_vs(site)
            h.dbg = dbg
            dbg.pre_bps[site] = h
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def on_load(ctx):
            path = dbg.cstr(dbg.u32(ctx.Esp + 4))
            st['level'] = path.replace('/', '\\').split('\\')[-2] if '\\' in path or '/' in path else path
            return old_load(ctx)
        dbg.pre_bps[vmtrace.BP_LOAD] = on_load

    vmtrace.main(argv, setup)

    def f(x):
        return ('%.6g' % x) if abs(x) < 1e7 else '%.3e' % x
    for (level, site, vs), r in sorted(rec.items()):
        out.write('== %s  site %06x in %06x  vs=%s  calls=%d  start=%s  count=%s\n'
                  % (level, site, SITES[site], vs, r['n'],
                     ','.join(str(s) for s in sorted(r['start'])), ','.join(str(c) for c in sorted(r['count']))))
        regs = sorted({k[0] for k in r['lo']})
        for c in regs:
            lo = [r['lo'].get((c, j)) for j in range(4)]
            hi = [r['hi'].get((c, j)) for j in range(4)]
            cols = []
            for l, h in zip(lo, hi):
                cols.append('nan' if l is None else (f(l) if l == h else '%s..%s' % (f(l), f(h))))
            out.write('  c%-3d %s\n' % (c, '  '.join('%-22s' % s for s in cols)))
        for start, vals in r['ex']:
            out.write('  example (start c%d):\n' % start)
            for i in range(0, len(vals), 4):
                out.write('    c%-3d %s\n' % (start + i // 4, ' '.join('%11s' % f(v) for v in vals[i:i + 4])))
    out.flush()


if __name__ == '__main__':
    main()
