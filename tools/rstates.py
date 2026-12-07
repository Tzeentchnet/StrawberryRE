#!/usr/bin/env python3
# rstates.py - what the original Strawberry.exe draws with: run it per level with the d3d9 shim's render-state logger
# (src/shim/renderlog.c) and reduce the logs to the closed list of pipeline states for the Phase 5 renderer.
# Written for docs/RENDER_STATES.md.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage:
  python tools/rstates.py run [GAME_DIR] [--levels Garden,Level_01,...|all|menu] [--seconds N] [--logdir DIR]
      Runs GAME_DIR/Strawberry.exe once per level through tools/vmtrace.py (its --level warp), with
      STRAWBERRYRE_RENDERLOG=<logdir>/<level>.log, so the shim (game/d3d9.dll, build.bat shim) writes the table.
      'menu' = no warp: boot, language screen and menus. --logdir defaults to out/rstates (not committed).
  python tools/rstates.py report [LOG...] [--logdir DIR] [--out FILE] [--check RHI_PIPELINES_H]
      Reads the logs (default: every *.log in --logdir) and prints
        1. the fields that never change over all draws (the fixed part of every pipeline),
        2. the fields that do change, with every value and its draw count,
        3. the pipelines: the distinct combinations of the varying pipeline fields, with draws, levels and call sites,
        4. with --check src/render/rhi_pipelines.h: every draw as the RhiPipelineDesc it needs, the list entry that
           has it (or MISSING), entries never seen, and draws the interface cannot express; exit status 1 if any.
      Sampler and texture fields are reported apart from the pipelines (they are bound per draw, not baked).
"""
import argparse
import collections
import glob
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
LEVELS = ['Garden'] + ['Level_%02d' % i for i in range(1, 9)] + ['MG_%02d' % i for i in range(1, 7)]

# --- D3D9 enum names ---------------------------------------------------------
BLEND = {1: 'ZERO', 2: 'ONE', 3: 'SRCCOLOR', 4: 'INVSRCCOLOR', 5: 'SRCALPHA', 6: 'INVSRCALPHA', 7: 'DESTALPHA',
         8: 'INVDESTALPHA', 9: 'DESTCOLOR', 10: 'INVDESTCOLOR', 11: 'SRCALPHASAT', 14: 'BLENDFACTOR',
         15: 'INVBLENDFACTOR'}
CMP = {1: 'NEVER', 2: 'LESS', 3: 'EQUAL', 4: 'LESSEQUAL', 5: 'GREATER', 6: 'NOTEQUAL', 7: 'GREATEREQUAL', 8: 'ALWAYS'}
STENCILOP = {1: 'KEEP', 2: 'ZERO', 3: 'REPLACE', 4: 'INCRSAT', 5: 'DECRSAT', 6: 'INVERT', 7: 'INCR', 8: 'DECR'}
CULL = {1: 'NONE', 2: 'CW', 3: 'CCW'}
BLENDOP = {1: 'ADD', 2: 'SUBTRACT', 3: 'REVSUBTRACT', 4: 'MIN', 5: 'MAX'}
ZB = {0: 'FALSE', 1: 'TRUE', 2: 'USEW'}
TOP = {1: 'DISABLE', 2: 'SELECTARG1', 3: 'SELECTARG2', 4: 'MODULATE', 5: 'MODULATE2X', 6: 'MODULATE4X', 7: 'ADD',
       8: 'ADDSIGNED', 9: 'ADDSIGNED2X', 10: 'SUBTRACT', 11: 'ADDSMOOTH', 12: 'BLENDDIFFUSEALPHA',
       13: 'BLENDTEXTUREALPHA', 14: 'BLENDFACTORALPHA', 15: 'BLENDTEXTUREALPHAPM', 16: 'BLENDCURRENTALPHA',
       24: 'DOTPRODUCT3', 25: 'MULTIPLYADD', 26: 'LERP'}
TA = {0: 'DIFFUSE', 1: 'CURRENT', 2: 'TEXTURE', 3: 'TFACTOR', 4: 'SPECULAR', 5: 'TEMP', 6: 'CONSTANT'}
TADDR = {1: 'WRAP', 2: 'MIRROR', 3: 'CLAMP', 4: 'BORDER', 5: 'MIRRORONCE'}
TFILT = {0: 'NONE', 1: 'POINT', 2: 'LINEAR', 3: 'ANISOTROPIC'}
PRIM = {1: 'POINTLIST', 2: 'LINELIST', 3: 'LINESTRIP', 4: 'TRIANGLELIST', 5: 'TRIANGLESTRIP', 6: 'TRIANGLEFAN'}
FMT = {0: '-', 21: 'A8R8G8B8', 22: 'X8R8G8B8', 23: 'R5G6B5', 25: 'A1R5G5B5', 26: 'A4R4G4B4', 28: 'A8',
       41: 'P8', 50: 'L8', 0x31545844: 'DXT1', 0x33545844: 'DXT3', 0x35545844: 'DXT5', 0xFFFFFFFF: 'RAMP'}
VS = {0: 'fixed', 1: 'straight', 2: 'lightsource', 3: '2bones_skin', 4: '2bones_skin#2', 5: 'SkinnedCartoon',
      6: 'inline_toon', 7: 'inline_outline'}
FVF_BITS = [(0x2, 'XYZ'), (0x4, 'XYZRHW'), (0x10, 'NORMAL'), (0x40, 'DIFFUSE'), (0x80, 'SPECULAR')]


DECL_TABLE = (0x4caaa0, 0x4cab38)   # the D3DVERTEXELEMENT9 array InitVertexDeclarations 0x427b70 cuts (FORMAT_VSH.md §2)
_DECLS = None


def decl_name(h):
    """the logger's declaration id (FNV-1a of the elements, renderlog.c decl_id) -> 'decl N' of the exe's table"""
    global _DECLS
    if _DECLS is None:
        _DECLS = {'80': 'decl inline (0x50af04)'}
        try:
            sys.path.insert(0, HERE)
            from exelib import Exe
            e = Exe()
            b = e.mem[DECL_TABLE[0] - e.img:DECL_TABLE[1] - e.img]
            cur, i = b'', 0
            for o in range(0, len(b), 8):
                cur += b[o:o + 8]
                if b[o] == 0xff and b[o + 1] == 0:      # D3DDECL_END
                    hv = 2166136261
                    for x in cur:
                        hv = ((hv ^ x) * 16777619) & 0xffffffff
                    n = len(cur) // 8
                    _DECLS['%x' % ((hv & 0x7ffffff0) | (n & 0xf) | 0x80000000)] = 'decl %d' % i
                    cur, i = b'', i + 1
        except Exception:      # no exe or no pefile: keep the hashes
            pass
    return _DECLS.get(h, 'decl ' + h)


def fvf_name(v):
    if v == 0:
        return '-'
    pos = v & 0xe
    parts = [n for b, n in FVF_BITS if (b & 0xe and pos == b) or (not b & 0xe and v & b)]
    tex = (v >> 8) & 0xf
    if tex:
        parts.append('TEX%d' % tex)
    return '%x=%s' % (v, '|'.join(parts))


def tex_name(t):
    fmt, w, h, rt = t
    if fmt == 0:
        return 'none'
    s = FMT.get(fmt, 'fmt%x' % fmt)
    if rt:
        s += ' RT %dx%d' % (w, h)
    return s


def colorwrite(v):
    return ''.join(c for b, c in ((1, 'R'), (2, 'G'), (4, 'B'), (8, 'A')) if v & b) or '0'


# what decodes each render state; anything not here prints as hex
RS_DEC = {'ZENABLE': ZB, 'SRCBLEND': BLEND, 'DESTBLEND': BLEND, 'SRCBLENDALPHA': BLEND, 'DESTBLENDALPHA': BLEND,
          'CULLMODE': CULL, 'ZFUNC': CMP, 'ALPHAFUNC': CMP, 'STENCILFUNC': CMP, 'STENCILFAIL': STENCILOP,
          'STENCILZFAIL': STENCILOP, 'STENCILPASS': STENCILOP, 'BLENDOP': BLENDOP, 'BLENDOPALPHA': BLENDOP,
          'FILLMODE': {1: 'POINT', 2: 'WIREFRAME', 3: 'SOLID'}, 'SHADEMODE': {1: 'FLAT', 2: 'GOURAUD'}}
TSS_DEC = {'COLOROP': TOP, 'ALPHAOP': TOP, 'COLORARG1': TA, 'COLORARG2': TA, 'ALPHAARG1': TA, 'ALPHAARG2': TA,
           'COLORARG0': TA, 'ALPHAARG0': TA, 'RESULTARG': TA}
SS_DEC = {'ADDRESSU': TADDR, 'ADDRESSV': TADDR, 'MAGFILTER': TFILT, 'MINFILTER': TFILT, 'MIPFILTER': TFILT}
BOOL_RS = {'ZWRITEENABLE', 'ALPHATESTENABLE', 'ALPHABLENDENABLE', 'FOGENABLE', 'STENCILENABLE', 'LIGHTING',
           'SEPARATEALPHABLENDENABLE', 'SPECULARENABLE', 'DITHERENABLE', 'CLIPPING', 'COLORVERTEX',
           'NORMALIZENORMALS', 'LOCALVIEWER', 'SCISSORTESTENABLE', 'TWOSIDEDSTENCILMODE', 'SRGBWRITEENABLE',
           'MULTISAMPLEANTIALIAS', 'POINTSPRITEENABLE', 'RANGEFOGENABLE'}


def dec(table, v):
    return table.get(v, '%x' % v)


# --- reading the logs --------------------------------------------------------
def tssarg(v):
    """a texture argument with its modifier flags (0x10 complement, 0x20 alpha replicate)"""
    s = TA.get(v & 0xf, '%x' % (v & 0xf))
    if v & 0x10:
        s = '1-' + s
    if v & 0x20:
        s += '.a'
    return s


def read_log(path):
    rs_names, tss_names, ss_names = [], [], []
    recs = []
    cur = None
    level = os.path.splitext(os.path.basename(path))[0]
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            line = line.rstrip('\n')
            if line.startswith('# names RS'):
                rs_names = [t.split('=')[0] for t in line.split()[3:]]
            elif line.startswith('# names TSS'):
                tss_names = line.split()[3:]
            elif line.startswith('# names SS'):
                ss_names = line.split()[3:]
            elif line.startswith('REC '):
                cur = {'level': level}
                toks = line.split()
                cur['call'] = toks[4]
                for t in toks[1:]:
                    if '=' in t:
                        k, v = t.split('=', 1)
                        cur[k] = v
                cur['draws'] = int(cur['draws'])
                cur['prims'] = int(cur['prims'])
                recs.append(cur)
            elif cur is not None and line.startswith(' '):
                toks = line.split()
                tag, vals = toks[0], toks[1:]
                if tag == 'RS':
                    cur['rs'] = {n: int(v, 16) for n, v in zip(rs_names, vals)}
                elif tag.startswith('TSS'):
                    cur.setdefault('tss', {})[int(tag[3:])] = {n: int(v, 16) for n, v in zip(tss_names, vals)}
                elif tag.startswith('SS'):
                    cur.setdefault('ss', {})[int(tag[2:])] = {n: int(v, 16) for n, v in zip(ss_names, vals)}
                elif tag.startswith('TEX'):
                    cur.setdefault('tex', {})[int(tag[3:])] = (int(vals[0], 16), int(vals[1]), int(vals[2]),
                                                               int(vals[3]))
                elif tag == 'SITES':
                    cur['sites'] = {}
                    for t in vals:
                        a, n = t.rsplit(':', 1)
                        cur['sites'][a] = int(n)
    return recs


def stage_desc(t, tex):
    """a texture stage as one readable term; None when the stage is off"""
    if t['COLOROP'] == 1:
        return None
    def op(o, a1, a2):
        name = TOP.get(o, '%x' % o)
        if o == 2:
            return tssarg(a1)
        if o == 3:
            return tssarg(a2)
        return '%s(%s,%s)' % (name, tssarg(a1), tssarg(a2))
    c = op(t['COLOROP'], t['COLORARG1'], t['COLORARG2'])
    a = 'off' if t['ALPHAOP'] == 1 else op(t['ALPHAOP'], t['ALPHAARG1'], t['ALPHAARG2'])
    s = 'rgb=%s a=%s' % (c, a)
    if t['TEXCOORDINDEX'] & 0xffff:
        s += ' uv%d' % (t['TEXCOORDINDEX'] & 0xffff)
    if t['TEXCOORDINDEX'] >> 16:
        s += ' tci=%x' % (t['TEXCOORDINDEX'] >> 16)
    if t['TEXTURETRANSFORMFLAGS']:
        s += ' ttf=%x' % t['TEXTURETRANSFORMFLAGS']
    if t['RESULTARG'] != 1:
        s += ' ->%s' % tssarg(t['RESULTARG'])
    return s


def flat(r):
    """every field of a record as name -> printable value"""
    d = collections.OrderedDict()
    d['call'] = r['call']
    d['prim'] = PRIM.get(int(r['prim']), r['prim'])
    d['fvf'] = fvf_name(int(r['fvf'], 16))
    d['decl'] = decl_name(r['decl']) if r['decl'] != '0' else '-'
    d['vs'] = VS.get(int(r['vs'], 16), 'vs' + r['vs'])
    d['ps'] = r['ps']
    rt = r['rt'].split(',')
    d['rt'] = 'backbuffer' if rt[0] == '1' else 'RT %sx%s %s' % (rt[1], rt[2], FMT.get(int(rt[3]), rt[3]))
    d['depth'] = r['depth']
    for n, v in r['rs'].items():
        if n in RS_DEC:
            d[n] = dec(RS_DEC[n], v)
        elif n in BOOL_RS:
            d[n] = 'TRUE' if v else 'FALSE'
        elif n in ('COLORWRITEENABLE',):
            d[n] = colorwrite(v)
        else:
            d[n] = '%x' % v
    for s, t in sorted(r['tss'].items()):
        for n, v in t.items():
            d['ts%d.%s' % (s, n)] = dec(TSS_DEC[n], v) if n in TSS_DEC else '%x' % v
    for s, t in sorted(r['ss'].items()):
        for n, v in t.items():
            d['s%d.%s' % (s, n)] = dec(SS_DEC[n], v) if n in SS_DEC else '%x' % v
    for s, t in sorted(r['tex'].items()):
        d['tex%d' % s] = tex_name(t)
    return d


# the pipeline: what a D3D11 state object / Vulkan pipeline bakes, plus the shader program and the stage combiner
def pipeline_key(r):
    rs = r['rs']
    parts = []
    vs = VS.get(int(r['vs'], 16), 'vs' + r['vs'])
    fvf = int(r['fvf'], 16)
    parts.append(('program', vs + ' ' + (fvf_name(fvf) if fvf else decl_name(r['decl']))))
    if rs['ALPHABLENDENABLE']:
        b = '%s*src %s %s*dst' % (BLEND.get(rs['SRCBLEND']), '+' if rs['BLENDOP'] == 1 else dec(BLENDOP, rs['BLENDOP']),
                                   BLEND.get(rs['DESTBLEND']))
        if rs['SEPARATEALPHABLENDENABLE']:
            b += ' | alpha %s,%s,%s' % (dec(BLEND, rs['SRCBLENDALPHA']), dec(BLEND, rs['DESTBLENDALPHA']),
                                        dec(BLENDOP, rs['BLENDOPALPHA']))
        if 14 in (rs['SRCBLEND'], rs['DESTBLEND']):
            b += ' factor=%x' % rs['BLENDFACTOR']
    else:
        b = 'off'
    parts.append(('blend', b))
    parts.append(('alphatest', '%s %x' % (CMP.get(rs['ALPHAFUNC']), rs['ALPHAREF']) if rs['ALPHATESTENABLE'] else 'off'))
    z = 'off' if not rs['ZENABLE'] or not int(r['depth']) else '%s%s %s' % (
        ZB[rs['ZENABLE']], '' if rs['ZWRITEENABLE'] else ' nowrite', CMP.get(rs['ZFUNC']))
    if rs['DEPTHBIAS'] or rs['SLOPESCALEDEPTHBIAS']:
        z += ' bias=%x/%x' % (rs['DEPTHBIAS'], rs['SLOPESCALEDEPTHBIAS'])
    parts.append(('depth', z))
    if rs['STENCILENABLE']:
        st = '%s ref=%x mask=%x/%x pass=%s fail=%s zfail=%s' % (
            CMP.get(rs['STENCILFUNC']), rs['STENCILREF'], rs['STENCILMASK'], rs['STENCILWRITEMASK'],
            STENCILOP.get(rs['STENCILPASS']), STENCILOP.get(rs['STENCILFAIL']), STENCILOP.get(rs['STENCILZFAIL']))
    else:
        st = 'off'
    parts.append(('stencil', st))
    parts.append(('cull', CULL.get(rs['CULLMODE'])))
    parts.append(('colorwrite', colorwrite(rs['COLORWRITEENABLE'])))
    stages = []
    for s in sorted(r['tss']):
        d = stage_desc(r['tss'][s], r['tex'].get(s))
        if d is None:
            break
        t = r['tex'].get(s, (0, 0, 0, 0))
        stages.append('%d:[%s] %s' % (s, tex_name(t), d))
    parts.append(('stages', ' ; '.join(stages) or 'none'))
    extra = []
    if rs['FOGENABLE']:
        extra.append('fog')
    if rs['LIGHTING'] and not int(r['vs'], 16):
        extra.append('lighting')
    if rs['FILLMODE'] != 3:
        extra.append('fill=%s' % dec(RS_DEC['FILLMODE'], rs['FILLMODE']))
    parts.append(('ff', ' '.join(extra) or '-'))
    rt = r['rt'].split(',')
    parts.append(('target', 'backbuffer' if rt[0] == '1' else 'RT %sx%s %s' % (rt[1], rt[2],
                                                                                 FMT.get(int(rt[3]), rt[3]))))
    return tuple(parts)


# --- the render interface's closed list (src/render/rhi_pipelines.h) -----------
RHI_BLEND = {(0, 0, 0): 'OFF', (1, 5, 6): 'ALPHA', (1, 2, 2): 'ADD', (1, 5, 2): 'ALPHA_ADD', (1, 7, 8): 'DESTALPHA'}
RHI_STENCIL_PASS = {7: 'SHADOW_INCR', 8: 'SHADOW_DECR', 2: 'SHADOW_FILL'}


def rhi_desc(r):
    """a logged record as the RhiPipelineDesc it needs: (vs, ps, layout, blend, depth, stencil, cull, color), or a
    string saying what does not fit"""
    rs, vs, fvf = r['rs'], int(r['vs'], 16), int(r['fvf'], 16)
    if vs in (3, 4, 5):
        vsn, layout = ('CARTOON' if vs == 5 else 'SKIN2'), 'SKIN'
    elif vs in (1, 2, 6, 7):   # the node programs: declaration 0 or the inline one, both FVF 0x152's layout
        vsn, layout = {1: 'STRAIGHT', 2: 'LIGHTSOURCE', 6: 'TOON', 7: 'OUTLINE'}[vs], 'XYZ_N_C_T'
    elif vs == 0 and fvf in (0x142, 0x152, 0x144):
        vsn = 'RHW' if fvf == 0x144 else 'XYZ'
        layout = {0x142: 'XYZ_C_T', 0x152: 'XYZ_N_C_T', 0x144: 'RHW_C_T'}[fvf]
    else:
        return 'program vs=%x fvf=%x' % (vs, fvf)
    t0, t1 = r['tss'][0], r['tss'][1]
    tex0 = r['tex'][0][0]
    if t0['COLOROP'] != 5 or t0['COLORARG1'] != 2 or t0['COLORARG2'] not in (0, 1) or t0['ALPHAOP'] != 4 \
            or (t0['ALPHAARG1'], t0['ALPHAARG2']) != (2, 0):
        return 'stage 0 ' + (stage_desc(t0, None) or 'off')
    if t1['COLOROP'] == 1:
        ps = 'WHITE' if tex0 == 0 else ('STAGE0_AT' if rs['ALPHATESTENABLE'] else 'STAGE0')
    # the ramp (logs before 2026-12-03 22:40 show it as a plain A8R8G8B8: the logger looked at [0x50c580] itself)
    elif t1['COLOROP'] == 5 and r['tex'][1][0] in (0xFFFFFFFF, 21) and not rs['ALPHATESTENABLE']:
        ps = 'CARTOON'
    elif t1['COLOROP'] == 4 and r['tex'][1][0] in (0xFFFFFFFF, 21) and not rs['ALPHATESTENABLE']:
        ps = 'TOON'   # 0x426bc0's inline toon: stage 1 MODULATE
    else:
        return 'stage 1 ' + (stage_desc(t1, None) or 'off')
    if rs['ALPHATESTENABLE'] and (rs['ALPHAFUNC'], rs['ALPHAREF']) != (7, 0x80):
        return 'alpha test %s %x' % (CMP.get(rs['ALPHAFUNC']), rs['ALPHAREF'])
    if ps == 'WHITE' and rs['ALPHATESTENABLE']:
        return 'alpha test without a texture'
    bk = (1, rs['SRCBLEND'], rs['DESTBLEND']) if rs['ALPHABLENDENABLE'] else (0, 0, 0)
    if bk not in RHI_BLEND or (rs['ALPHABLENDENABLE'] and (rs['BLENDOP'] != 1 or rs['SEPARATEALPHABLENDENABLE'])):
        return 'blend %s,%s' % (BLEND.get(rs['SRCBLEND']), BLEND.get(rs['DESTBLEND']))
    if not rs['ZENABLE'] or not int(r['depth']):
        depth = 'OFF'
    elif rs['ZENABLE'] == 1 and rs['ZFUNC'] == 4 and not rs['DEPTHBIAS'] and not rs['SLOPESCALEDEPTHBIAS']:
        depth = 'WRITE' if rs['ZWRITEENABLE'] else 'TEST'
    else:
        return 'depth %s func %s' % (ZB.get(rs['ZENABLE']), CMP.get(rs['ZFUNC']))
    if not rs['STENCILENABLE']:
        stencil = 'OFF'
    else:
        # (pass op) -> the entry, with the compare function it must have (the reference only matters for FILL)
        stencil, func = {7: ('SHADOW_INCR', 8), 8: ('SHADOW_DECR', 8), 2: ('SHADOW_FILL', 4)}.get(
            rs['STENCILPASS'], (None, None))
        if stencil is None or rs['STENCILFUNC'] != func or (rs['STENCILFAIL'], rs['STENCILZFAIL']) != (1, 1)                 or (rs['STENCILMASK'] & 0xff, rs['STENCILWRITEMASK'] & 0xff) != (0xff, 0xff)                 or (stencil == 'SHADOW_FILL' and rs['STENCILREF'] != 0x80):
            return 'stencil %s ref %x pass %s' % (CMP.get(rs['STENCILFUNC']), rs['STENCILREF'],
                                                  STENCILOP.get(rs['STENCILPASS']))
    cull = CULL.get(rs['CULLMODE'])
    color = {7: 'RGB', 15: 'RGBA', 8: 'A'}.get(rs['COLORWRITEENABLE'] & 15)
    if color is None:
        return 'colorwrite %x' % rs['COLORWRITEENABLE']
    return (vsn, ps, layout, bk and RHI_BLEND[bk], depth, stencil, cull, color)


def read_rhi_list(path):
    import re
    out = {}
    with open(path, encoding='utf-8') as f:
        for m in re.finditer(r'X\(\s*(\w+)\s*,\s*(\w+)\s*,\s*(\w+)\s*,\s*(\w+)\s*,\s*(\w+)\s*,\s*(\w+)\s*,'
                             r'\s*(\w+)\s*,\s*(\w+)\s*,\s*(\w+)\s*\)', f.read()):
            if m.group(1) != 'name':
                out[tuple(m.groups()[1:])] = m.group(1)
    return out


# --- commands ----------------------------------------------------------------
def cmd_run(a):
    os.makedirs(a.logdir, exist_ok=True)
    levels = LEVELS if a.levels == 'all' else a.levels.split(',')
    for lv in levels:
        log = os.path.abspath(os.path.join(a.logdir, lv + '.log'))
        if os.path.exists(log):
            os.remove(log)
        env = dict(os.environ, STRAWBERRYRE_RENDERLOG=log)
        argv = [sys.executable, os.path.join(HERE, 'vmtrace.py'), a.gamedir, '--seconds', str(a.seconds),
                '--quiet-ticks', '--out', os.devnull]
        if lv != 'menu':
            argv += ['--level', lv]
        print('== %s -> %s' % (lv, log), flush=True)
        subprocess.run(argv, env=env)
        if os.path.exists(log):
            with open(log, encoding='utf-8') as f:
                print('   ' + f.readline().strip())
        else:
            print('   no log written (is game/d3d9.dll the current shim? build.bat shim)')


def cmd_report(a):
    paths = a.logs or sorted(glob.glob(os.path.join(a.logdir, '*.log')))
    recs = []
    for p in paths:
        recs += read_log(p)
    out = sys.stdout if a.out == '-' else open(a.out, 'w', encoding='utf-8')
    total = sum(r['draws'] for r in recs)
    out.write('%d logs, %d records, %d draws\n\n' % (len(paths), len(recs), total))

    # 1 + 2: fields
    vals = collections.defaultdict(collections.Counter)
    for r in recs:
        for k, v in flat(r).items():
            vals[k][v] += r['draws']
    fixed = [(k, next(iter(c))) for k, c in vals.items() if len(c) == 1]
    out.write('== fixed over all draws (%d fields)\n' % len(fixed))
    line = ''
    for k, v in fixed:
        t = '%s=%s' % (k, v)
        if len(line) + len(t) > 116:
            out.write('  ' + line + '\n')
            line = ''
        line += t + '  '
    out.write('  ' + line + '\n\n== varying\n')
    for k, c in vals.items():
        if len(c) > 1:
            out.write('  %-28s %s\n' % (k, ', '.join('%s (%d)' % (v, n) for v, n in c.most_common())))

    # 3: pipelines
    pipes = collections.OrderedDict()
    for r in recs:
        k = pipeline_key(r)
        p = pipes.setdefault(k, {'draws': 0, 'prims': 0, 'levels': set(), 'sites': collections.Counter(),
                                 'calls': collections.Counter()})
        p['draws'] += r['draws']
        p['prims'] += r['prims']
        p['levels'].add(r['level'])
        p['calls']['%s %s' % (r['call'], PRIM.get(int(r['prim']), r['prim']))] += r['draws']
        for s, n in r.get('sites', {}).items():
            p['sites'][s] += n
    out.write('\n== pipelines: %d\n' % len(pipes))
    for i, (k, p) in enumerate(sorted(pipes.items(), key=lambda kv: -kv[1]['draws'])):
        lv = sorted(p['levels'])
        out.write('\nP%02d  draws=%d prims=%d  levels=%s\n' % (
            i, p['draws'], p['prims'], 'all %d' % len(lv) if len(lv) == len(paths) and len(lv) > 1 else ','.join(lv)))
        for name, v in k:
            out.write('     %-10s %s\n' % (name, v))
        out.write('     %-10s %s\n' % ('calls', ', '.join('%s (%d)' % kv for kv in p['calls'].most_common())))
        out.write('     %-10s %s\n' % ('sites', ' '.join('%s:%d' % kv for kv in p['sites'].most_common(12))))
    if a.check:
        rhi = read_rhi_list(a.check)
        need = collections.OrderedDict()
        bad = collections.Counter()
        for r in recs:
            d = rhi_desc(r)
            if isinstance(d, str):
                bad[d + '  [' + ' '.join(sorted(r.get('sites', {}))) + ']'] += r['draws']
                continue
            n = need.setdefault(d, {'draws': 0, 'levels': set(), 'sites': collections.Counter()})
            n['draws'] += r['draws']
            n['levels'].add(r['level'])
            for st, c in r.get('sites', {}).items():
                n['sites'][st] += c
        out.write('\n== check against %s: %d entries, %d needed\n' % (a.check, len(rhi), len(need)))
        missing = 0
        for d, n in sorted(need.items(), key=lambda kv: -kv[1]['draws']):
            name = rhi.get(d)
            if name is None:
                missing += 1
            out.write('  %-22s %-62s %9d  %s\n' % (name or 'MISSING', ' '.join(d), n['draws'],
                                                   ' '.join(s for s, _ in n['sites'].most_common(4))))
        unused = [nm for d, nm in rhi.items() if d not in need]
        if unused:
            out.write('  not seen: %s\n' % ' '.join(unused))
        for k, n in bad.most_common():
            out.write('  NOT EXPRESSIBLE (%d draws): %s\n' % (n, k))
        out.write('  %s\n' % ('OK: every draw has its pipeline' if not missing and not bad else
                              '%d missing, %d not expressible' % (missing, len(bad))))
        if missing or bad:
            out.flush()
            sys.exit(1)
    out.flush()


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest='cmd', required=True)
    r = sub.add_parser('run')
    r.add_argument('gamedir', nargs='?', default=os.path.join(ROOT, 'game'))
    r.add_argument('--levels', default='all')
    r.add_argument('--seconds', type=float, default=45)
    r.add_argument('--logdir', default=os.path.join(ROOT, 'out', 'rstates'))
    p = sub.add_parser('report')
    p.add_argument('logs', nargs='*')
    p.add_argument('--logdir', default=os.path.join(ROOT, 'out', 'rstates'))
    p.add_argument('--out', default='-')
    p.add_argument('--check', metavar='RHI_PIPELINES_H',
                   help='map every draw to an entry of the closed list (src/render/rhi_pipelines.h); exit 1 if one has none')
    a = ap.parse_args()
    {'run': cmd_run, 'report': cmd_report}[a.cmd](a)


if __name__ == '__main__':
    main()
