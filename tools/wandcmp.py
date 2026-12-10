#!/usr/bin/env python3
# wandcmp.py - tool 3's use (0x454fb0), its four-key sequence and the dream convertible objects (0x534d48) in the
# ORIGINAL Strawberry.exe and in StrawberryRE.exe --view, side by side, with the same keys.
# The original runs under tools/vmtrace.py (its level warp, --keys-vm) with a breakpoint just after the use returned
# (0x47de59, esi = the player): her tool index, +0xcf0 (state), +0xcf8 (its time), +0xd0c (keys given), +0xcf4 (in
# time), +0xcfc (the keys asked), gauge +0xbac, hold +0x278, the camera's fov (0x40c190(0)), her target +0xbe8, and
# of the entry she converts (+0xbf8 once a sequence has started, else +0xbe8): its object's cell +0x1c and fade +0x78, the spark's
# time +0xe0, the replacement's cell, fade and scale +0x58. StrawberryRE.exe --view LEVEL --time S --press-vm --press
# ... --anim-log FILE writes the same WAND lines (src/view.c). Written for ROADMAP Phase 5 (docs/TOOLS.md §9).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/wandcmp.py LEVEL [GAME_DIR] [--seconds N] [--keys "T:KEY[:D] ..."] [--out DIR]
                          [--exe PATH] [--view-only] [--tag NAME] [--set-pos T:X,Y,Z] [--tip] [-v]
  LEVEL: a level where she owns tool 3 (Level_04 on) with a dream convertible object in reach. N: seconds of level
  time (default 30). --keys as tools/plantcmp.py's (USE, NEXT, PREV, LEFT, ...) and SEQ: from T to T + D, the arrow
  the sequence asks for next is held (in the original, read from her +0xcfc / +0xd0c at each keyboard poll). Default
  "3:NEXT 7:USE 13:SEQ:5" with --set-pos 5:3250,-600,-260: Level_07's bush 1105 (replacement 933) is out of reach
  on foot, past press 12's big jumps (her path only meets it in the air), so both games move her feet (+0xc, +0x240)
  beside it at 5 s; she falls to the floor at y -755 there.
  Writes DIR/wand_orig_LEVEL.txt and DIR/wand_view_LEVEL.txt (default out/shots), then compares: the states' times,
  the keys asked and given, the fov over the zooms, the conversion, the object's fade and detach, the replacement's
  fade and growth.

Lines (t in 1/100 s of VM time):
  WAND t tool= st= wt= n= ok= seq=a,b,c,d g= hold= fov= near=SLOT obj=SLOT cell= clear= fl= other=SLOT ocell= oclear=
  oscale= pos=X,Y,Z (her feet +0x240). obj/other and their fields are the entry of the sequence (+0xbf8), else of the
  last direct use (+0xd14, kept after its reset), else her target +0xbe8.
  TABLE i obj other a simple: the original's table 0x534d48 at 4 s; the viewer's WANDADD lines hold the same.
  --tip (the original's side): TIP t x y z, the wand (her +0xc7c's object, +0xc) at her slot 4 0x451a60, which runs
  after her pose; LAYER t w t0 t1 a0 a1 bit n, her blender's 0x4423c0 (the direct use's layer of anim 1016). Compared
  with the viewer's TOOL lines of controller 1 (the tick before) and INFO lines' layer count."""
import argparse
import math
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402
import plantcmp  # noqa: E402

BP_USED = 0x47de59    # 0x47dc90 after its call of 0x454fb0 (esi = the player)
CAM_SEL = 0x4de6d0    # camera 0's selected holder
CAM_BASE = 0x4da4f0   # its holders: 0 the free one, +0x15d0 the scripts', +0x2c18 the cinematic one
SEQ_DIK = (vmtrace.DIK['DOWN'], vmtrace.DIK['RIGHT'], vmtrace.DIK['LEFT'], vmtrace.DIK['UP'])   # actions 3, 1, 0, 2


def split_keys(keys):
    """(the keys without SEQ, [(t0, t1) of SEQ])"""
    rest, seq = [], []
    for item in keys.split():
        p = item.split(':')
        if p[1].upper() == 'SEQ':
            seq.append((float(p[0]), float(p[0]) + (float(p[2]) if len(p) > 2 else 0.15)))
        else:
            rest.append(item)
    return ' '.join(rest), seq


def view_keys(keys):
    out = []
    for item in keys.split():
        p = item.split(':')
        k = 'seq' if p[1].upper() == 'SEQ' else plantcmp.KEYS[p[1].upper()][1]
        out.append('%s:%s:%s' % (p[0], k, p[2] if len(p) > 2 else '0.15'))
    return ','.join(out)


WAND_TABLE = 0x534d48         # the DreamConvertible table, 0xf4 bytes an entry
WAND_COUNT = 0x544148


def set_pos_t(a):
    return float(a.set_pos.split(':')[0])


def set_pos_xyz(a):
    return [float(v) for v in a.set_pos.split(':')[1].split(',')]


def run_original(a, path, extra=None):
    st = {'lvl': False, 'done': False, 'p': 0}
    out = open(path, 'w')
    keys, seq = split_keys(a.keys)

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]
        old_poll = dbg.pre_bps.get(vmtrace.BP_KEYPOLL)

        def f32(addr):
            b = dbg.read(addr, 4)
            return struct.unpack('<f', b)[0] if len(b) == 4 else float('nan')

        def i32(addr):
            b = dbg.read(addr, 4)
            return struct.unpack('<i', b)[0] if len(b) == 4 else 0

        def slot(obj):
            return (dbg.u32(obj + 4) & 0xffffff) if obj else -1

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            return old_load(ctx)

        def on_poll(ctx):
            if old_poll:
                old_poll(ctx)
            p = st['p']
            if not p or not st['lvl']:
                return
            t = dbg.u32(vmtrace.VAR_TIME) / 100.0
            if not any(t0 <= t < t1 for t0, t1 in seq):
                return
            n = i32(p + 0xd0c)
            if i32(p + 0xcf0) != 5 or not 0 <= n < 4:
                return
            dbg.write(ctx.Esp + vmtrace.KEYBUF_ESP + SEQ_DIK[i32(p + 0xcfc + 4 * n) & 3], bytes([0x80]))
            ctx.Eax = 0

        def on_used(ctx):
            if not st['lvl'] or st['done']:
                return
            t = dbg.u32(vmtrace.VAR_TIME)
            if t > a.seconds * 100:
                st['done'] = True
                out.flush()
                dbg.kill()
                return
            p = ctx.Esi
            st['p'] = p
            if not st.get('table') and t >= 400:
                # the table 0x534d48 once (its count 0x544148): TABLE i obj other a simple (entry +0xc, 0x456100(other))
                st['table'] = True
                for i in range(dbg.u32(WAND_COUNT)):
                    e = WAND_TABLE + i * 0xf4
                    out.write('TABLE %d %d %d %d %d\n' % (i, slot(dbg.u32(e)), slot(dbg.u32(e + 4)), i32(e + 8),
                                                         dbg.read(e + 0xc, 1)[0]))
            if a.set_pos and not st.get('moved') and t >= set_pos_t(a) * 100:
                # --set-pos: her drawn position +0xc and her feet +0x240, before her physics; the viewer the same
                xyz = struct.pack('<3f', *set_pos_xyz(a))
                dbg.write(p + 0xc, xyz)
                dbg.write(p + 0x240, xyz)
                st['moved'] = True
                out.write('SETPOS %d %s\n' % (t, a.set_pos))
            tool, state = i32(p + 0xba8), i32(p + 0xcf0)
            if tool != 3 and not state:
                return
            sel = dbg.u32(CAM_SEL)
            fov = f32(CAM_BASE + (0 if sel == 0 else 0x2c18 if sel == 2 else 0x15d0) + 4)
            near = dbg.u32(p + 0xbe8)
            st['spark'] = dbg.u32(p + 0xd14) or st.get('spark', 0)   # a direct use's entry, kept past its reset
            e = dbg.u32(p + 0xbf8) or st['spark'] or near
            obj = dbg.u32(e) if e else 0
            oth = dbg.u32(e + 4) if e else 0
            seqv = struct.unpack('<4i', dbg.read(p + 0xcfc, 16))
            out.write('WAND %d tool=%d st=%d wt=%.4f n=%d ok=%d seq=%d,%d,%d,%d g=%.4f hold=%.4f fov=%.4f near=%d '
                      'obj=%d cell=%d clear=%.4f fl=%.4f other=%d ocell=%d oclear=%.4f oscale=%.4f '
                      'pos=%.3f,%.3f,%.3f\n' % (
                          (t, tool, state, f32(p + 0xcf8), i32(p + 0xd0c), dbg.read(p + 0xcf4, 1)[0]) + seqv +
                          (f32(p + 0xbac), f32(p + 0x278), fov, slot(dbg.u32(near)) if near else -1, slot(obj),
                           i32(obj + 0x1c) if obj else -1, f32(obj + 0x78) if obj else 0, f32(e + 0xe0) if e else 0,
                           slot(oth), i32(oth + 0x1c) if oth else -1, f32(oth + 0x78) if oth else 0,
                           f32(oth + 0x58) if oth else 0) + struct.unpack('<3f', dbg.read(p + 0x240, 12))))

        def on_slot4(ctx):   # --tip
            t = dbg.u32(vmtrace.VAR_TIME)
            o = dbg.u32(ctx.Ecx + 0xc7c + 4)
            if st['lvl'] and not st['done'] and o:
                out.write('TIP %d %.3f %.3f %.3f\n' % ((t,) + struct.unpack('<3f', dbg.read(o + 0xc, 12))))

        def on_layer(ctx):   # --tip: 0x4423c0(record), ecx = the blender
            if st['lvl'] and not st['done']:
                w, t0, t1, a0, a1, bit = struct.unpack('<fffiii', dbg.read(dbg.u32(ctx.Esp + 4), 24))
                out.write('LAYER %d %g %g %.4f %d %d %d %d\n' % (dbg.u32(vmtrace.VAR_TIME), w, t0, t1, a0, a1, bit,
                                                                 dbg.u32(ctx.Ecx + 0x1ac)))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_USED] = on_used
        if getattr(a, 'tip', False):
            dbg.pre_bps[0x451a60] = on_slot4
            dbg.pre_bps[0x4423c0] = on_layer
        dbg.pre_bps[vmtrace.BP_KEYPOLL] = on_poll
        if extra:   # another tool's breakpoints on top (tools/wandhudcmp.py)
            extra(dbg, st)

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_wand_%s.txt' % a.level), '--keys-vm']
    if keys:
        argv += ['--keys', plantcmp.keys_for(keys, 0)]
    else:
        argv += ['--keys', '9999:ESCAPE']   # so vmtrace installs its keyboard poll hook
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    r = {}
    for ln in open(path):
        p = ln.split()
        if not p or p[0] != 'WAND':
            continue
        kv = dict(x.split('=') for x in p[2:])
        d = {k: (float(v) if '.' in v and ',' not in v else v) for k, v in kv.items()}
        for k in ('tool', 'st', 'n', 'ok', 'near', 'obj', 'cell', 'other', 'ocell'):
            d[k] = int(kv[k])
        r[int(p[1])] = d
    return r


def events(s):
    """(t, what) at each change"""
    ev, prev = [], None
    for t in sorted(s):
        x = s[t]
        if prev is None or x['tool'] != prev['tool']:
            ev.append((t, 'tool %d' % x['tool']))
        if prev is not None:
            if x['near'] != prev['near']:
                ev.append((t, 'target %d' % x['near']))
            if x['st'] != prev['st']:
                w = 'state %d' % x['st']
                if x['st'] == 1:
                    w += ' g=%.2f hold=%g' % (x['g'], x['hold'])
                if x['st'] == 5:
                    w += ' keys %s' % x['seq']
                if x['st'] == 6:
                    w += ' given %d in time %d' % (x['n'], x['ok'])
                ev.append((t, w))
            if x['n'] > prev['n'] and x['st'] == 5:
                ev.append((t, 'key %d' % x['n']))
            if x['obj'] == prev['obj'] and x['obj'] >= 0:
                if (x['cell'] >= 0) != (prev['cell'] >= 0):
                    ev.append((t, 'object %d %s' % (x['obj'], 'attached' if x['cell'] >= 0 else 'detached')))
                if x['clear'] > 0 and not prev['clear'] > 0:
                    ev.append((t, 'object %d fades' % x['obj']))
            if x['other'] == prev['other'] and x['other'] >= 0 and (x['ocell'] >= 0) != (prev['ocell'] >= 0):
                ev.append((t, 'replacement %d %s' % (x['other'], 'attached' if x['ocell'] >= 0 else 'detached')))
            if x['other'] == prev['other'] and x['other'] >= 0 and x['oscale'] >= 1 > prev['oscale']:
                ev.append((t, 'replacement %d grown' % x['other']))
        prev = x
    return ev


def tip_compare(orig, view):
    """--tip: the layer's ticks in both, and the wand's distance (the original's TIP at t against the viewer's TOOL 1
    at t - 1: the original's slot 4 runs before her slot 3 of the next frame) before, during and after it"""
    tip, lay, vt, vl = {}, [], {}, []
    for ln in open(orig):
        p = ln.split()
        if p and p[0] == 'TIP':
            tip[int(p[1])] = tuple(map(float, p[2:5]))
        elif p and p[0] == 'LAYER':
            lay.append(int(p[1]))
    for ln in open(view):
        p = ln.split()
        if p and p[0] == 'TOOL' and p[2] == '1':
            vt[int(p[1])] = tuple(map(float, p[7:10]))
        elif p and p[0] == 'INFO' and p[7] != '0':
            vl.append(int(p[1]))
    if not tip or not lay or not vl:
        print('  --tip: no TIP / LAYER lines in %s or layers in %s' % (orig, view))
        return
    print('  layer: original %.2f .. %.2f (%d frames), viewer %.2f .. %.2f (%d ticks)' % (
        lay[0] / 100, lay[-1] / 100, len(lay), vl[0] / 100, vl[-1] / 100, len(vl)))
    d = [(math.dist(tip[t], vt[t - 1]), t) for t in sorted(tip) if t - 1 in vt]
    for name, lo, hi in (('before', lay[0] - 50, lay[0]), ('first 0.2 s', lay[0], lay[0] + 20),
                         ('rest', lay[0] + 20, lay[-1] + 1), ('after', lay[-1] + 1, lay[-1] + 30)):
        s = sorted(x for x in d if lo <= x[1] < hi)
        if s:
            print('  the wand %s: %d frames, median %.2f, worst %.2f at %.2f' % (name, len(s), s[len(s) // 2][0],
                                                                                s[-1][0], s[-1][1] / 100))


def series(s, key, start):
    """the value of key from tick start on, by the ticks since it"""
    return {t - start: s[t][key] for t in sorted(s) if t >= start}


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=30)
    ap.add_argument('--keys', default='3:NEXT 7:USE 13:SEQ:5')
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('--tag')
    ap.add_argument('--set-pos', help='T:X,Y,Z: her feet moved there at VM time T s, in both (a test)')
    ap.add_argument('--tip', action='store_true', help="the wand's position and her blender's layers")
    ap.add_argument('-v', '--verbose', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    tag = a.level + ('_' + a.tag if a.tag else '')
    orig = os.path.join(a.out, 'wand_orig_%s.txt' % tag)
    view = os.path.join(a.out, 'wand_view_%s.txt' % tag)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    cmd = [exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
           '--dir', a.gamedir, '--time', str(a.seconds), '--press-vm',
           '--press', view_keys(a.keys), '--anim-log', view, '--mute']
    if a.set_pos:
        cmd += ['--set-pos', a.set_pos]
    rc = subprocess.call(cmd, stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    o, v = load(orig), load(view)
    if not o or not v:
        sys.exit('no WAND lines in %s' % (orig if not o else view))
    print('%s, keys %s: %d ticks of the original, %d of the viewer' % (a.level, a.keys, len(o), len(v)))
    eo, ev = events(o), events(v)
    print('  original: ' + '; '.join('%.2f %s' % (t / 100, w) for t, w in eo))
    print('  viewer:   ' + '; '.join('%.2f %s' % (t / 100, w) for t, w in ev))
    # the zooms and the growth, each side from its own start of state 1 and its own conversion
    so = next((t for t in sorted(o) if o[t]['st'] == 1), None)
    sv = next((t for t in sorted(v) if v[t]['st'] == 1), None)
    if so is not None and sv is not None:
        fo, fv = series(o, 'fov', so), series(v, 'fov', sv)
        d = [(abs(fo[k] - fv[k]), k) for k in fo if k in fv and k < 900]
        if d:
            print('  fov from state 1: %d ticks, largest gap %.4f at +%.2f s' % (len(d), max(d)[0], max(d)[1] / 100))
    co = next((t for t in sorted(o) if o[t]['other'] >= 0 and o[t]['ocell'] >= 0), None)
    cv = next((t for t in sorted(v) if v[t]['other'] >= 0 and v[t]['ocell'] >= 0), None)
    if co is not None and cv is not None:
        for key in ('oscale', 'oclear'):
            go, gv = series(o, key, co), series(v, key, cv)
            d = [(abs(go[k] - gv[k]), k) for k in go if k in gv and k <= 250]
            if d:
                print('  %s from the conversion: %d ticks, largest gap %.4f at +%.2f s' % (
                    key, len(d), max(d)[0], max(d)[1] / 100))
    if a.tip:
        tip_compare(orig, view)
    if a.verbose:
        for t in sorted(o):
            if t in v and (o[t]['st'] or v[t]['st']):
                print('   %d %s | %s' % (t, o[t], v[t]))


if __name__ == '__main__':
    main()
