#!/usr/bin/env python3
# shotcmp.py - the same view from the original Strawberry.exe and from StrawberryRE.exe --view, side by side.
# Runs the original under tools/vmtrace.py (its level warp), asks the d3d9 shim for a screenshot (src/shim/shot.c,
# STRAWBERRYRE_SHOT) once the level has run for a while, reads the camera the shim wrote next to it, and runs
# StrawberryRE.exe --view LEVEL --shot with that camera, size and field of view. Written for ROADMAP Phase 5
# (docs/RENDER_STATES.md §7: the mirrored camera).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/shotcmp.py [GAME_DIR] --level NAME [--wait S] [--seconds N] [--out DIR] [--exe PATH]
                               [--view-only] [--keys "T:KEY[:D] ..."]
  GAME_DIR defaults to game/; it needs the shim (build.bat shim, then build/original/d3d9.dll copied there).
  --level: Garden, Level_01..08, MG_01..06 (the warp of tools/vmtrace.py).
  --wait: seconds after the level's code is loaded before the shot (default 8: the warp's "confirm to start" page
  and the fade-in come first). --seconds: give up after this long (default 120).
  --out: where the pictures go (default out/shots): orig_<LEVEL>.png (+ .txt, the camera), view_<LEVEL>.png and,
  with Pillow installed, cmp_<LEVEL>.png (original left, --view right).
  --exe: the recomp to run (default out/strawberryre.exe, else StrawberryRE.exe).
  --view-only: skip the original, use the orig_<LEVEL>.png.txt already there.
  --keys: passed to vmtrace.py (synthetic keyboard from the first INIT), to move before the shot.
It also reads the original's visibility of the frame (orig_<LEVEL>.png.vis: the position 0x4145f0 looked up, the
floor group, the .vis entry and the .sts batches 0x40b1ff collected) and compares them with --view --vis-pos at the same
position (view_<LEVEL>.png.vis).
On the tag-0x400 levels it also reads the parallax scrolls of the original at the shot (orig_<LEVEL>.png.parallax,
passed on as --parallax) and compares the original's parallax packets ("px" lines of the .txt) with those of
--view --px-dump (view_<LEVEL>.png.px.txt): texture, vertex count, largest position and uv difference.
"""
import argparse
import os
import struct
import subprocess
import sys
import time

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402


def read_camera(path):
    cam = {}
    with open(path, encoding='utf-8') as f:
        for line in f:
            if line.startswith('#') or not line.strip():
                continue
            k, _, v = line.rstrip('\n').partition(' ')
            cam[k] = v
    return cam


PX_STATE = 0x50c5e0   # 0x4334f0's state blocks, 0x1c0 a layer, 0x64 a camera slot (src/parallax.c)
SKY_PTR = 0x50c574    # the backdrop material's runtime record: +8 layers, +0x10 the 0x40-byte material record
SLOT_ON = 0x4ec300    # 0x419f10: byte, 24 bytes a camera slot


def read_parallax(dbg):
    """the scrolls (turn +0x60, move +0x5c of the first active slot) of each layer of the tag-0x400 backdrop"""
    rec = dbg.u32(SKY_PTR)
    if not rec:
        return None
    mat = dbg.u32(rec + 0x10)
    if not mat or dbg.u32(mat + 0x18) != 0x400 or not dbg.u32(mat + 4) & 0x100:
        return None
    slot = next((i for i in range(4) if dbg.read(SLOT_ON + 24 * i, 1)[0]), 0)
    out = []
    for l in range(min(dbg.u32(rec + 8), 4)):
        b = PX_STATE + 0x1c0 * l + 0x64 * slot
        s2, s1 = struct.unpack('<2f', dbg.read(b + 0x5c, 8))
        yaw, fov = struct.unpack('<f', dbg.read(b + 0x40, 4))[0], struct.unpack('<f', dbg.read(b + 0x30, 4))[0]
        dbg.log('# shotcmp: parallax layer %d slot %d scroll1 %.6f scroll2 %.6f yaw %.4f fov %.4f'
                % (l, slot, s1, s2, yaw, fov))
        out.append((s1, s2))
    return out


GEL_PTR = 0x4eb1b8    # the .gel object: +0x34 groups (0x1c bytes: +4 viewport bits, +8 index, +0x14 next), +0x38 list
VIS_FLOOR = 0x4eb194  # 0x4143c0: the floor group under each viewport's position (0x416d90)
VIS_ENTRY = 0x4eb1a4  # 0x4145f0: each viewport's .vis entry (&npair), NULL = none
CAM_PLAYER = 0x4da4e8 # 0x40c280: the player whose viewport uses the camera object 0x4d6300 (position at +0x30)
CAM_OBJ = 0x4d6300
CAM_BLOCKS = 0x4da4f0 # 0x40c070: otherwise the viewport's own camera block


def read_vis(dbg):
    """the original's visibility of the last frame (0x4145f0, 0x4147b0, 0x40b1ff) for the first active viewport:
    the position looked up, the floor group, whether there was an entry and the .sts batches in drawing order"""
    gel = dbg.u32(GEL_PTR)
    if not gel:
        return None
    slot = next((i for i in range(4) if dbg.read(SLOT_ON + 24 * i, 1)[0]), 0)
    if dbg.u32(CAM_PLAYER) == slot:
        obj = CAM_OBJ
    else:   # 0x40c070: the viewport's camera block, 0x41e8 bytes each; its mode at +0x41e0 picks the camera in it
        base = CAM_BLOCKS + 0x41e8 * slot
        mode = dbg.u32(base + 0x41e0)
        obj = base if mode == 0 else base + 0x2c18 if mode == 2 else base + 0x15d0
        dbg.log('# shotcmp: vis viewport %d camera mode %d' % (slot, mode))
    pos = struct.unpack('<3f', dbg.read(obj + 0x30, 12))
    floor = struct.unpack('<i', dbg.read(VIS_FLOOR + 4 * slot, 4))[0]
    entry = dbg.u32(VIS_ENTRY + 4 * slot)
    ng, garr = dbg.u32(gel + 0x30), dbg.u32(gel + 0x34)
    if 0 <= floor < ng:   # the group x group table (0x414710/50/90): may group g be seen from this floor group
        dbg.log('# shotcmp: vis table from floor group %d: %s; bits %s' % (floor, ''.join(
            '%d' % (dbg.read(dbg.u32(garr + 0x1c * k + 0x18) + floor, 1)[0] != 0) for k in range(ng)),
            ' '.join('%x' % dbg.u32(garr + 0x1c * k + 4) for k in range(ng))))
    groups = []
    g = dbg.u32(gel + 0x38)
    while g and len(groups) < 4096:
        if dbg.u32(g + 4) & (1 << slot):
            groups.append(dbg.u32(g + 8))
        g = dbg.u32(g + 0x14)
    return {'vispos': pos, 'floor': floor, 'entry': 1 if entry else 0, 'groups': groups if entry else []}


LEVEL_GEO = 0x4efd80  # the level geometry object (0x41e500): +0xc8 far, +0xcc far per radius/100, +0xd0 fade length
RENDERER = 0x4efea8   # +0x40c viewports; per viewport +0x1ac {sx, sy, sz} (0x423210), +0x20c the scaled view matrix
GAME_PTR = 0x534cf0   # +0x3f0 the level index, +0x3f4 the difficulty 0..4


def read_insts(dbg, nslots, tick):
    """the original's objects of the frame: the list 0x4147b0 filled at gel+0x44 (link +0x2c) with each one's +8 flags
    (0x80 = passed the cull of its vtable slot 7 this frame), and every slot's cell (+0x1c, -1 = detached); "look" lines
    give how each listed object is lit (+0x128, +0x134, the light record +0x130: FORMAT_VSH.md §4.4)"""
    gel = dbg.u32(GEL_PTR)
    if not gel:
        return None
    lines = []
    geo = dbg.u32(LEVEL_GEO)
    if geo:
        lines.append('cut %.6g %.6g %.6g' % struct.unpack('<3f', dbg.read(geo + 0xc8, 12)))
    rnd = dbg.u32(RENDERER)
    if rnd:
        lines.append('frustum %d %.6g %.6g %.6g' % ((dbg.u32(rnd + 0x40c),) + struct.unpack('<3f', dbg.read(rnd + 0x1ac, 12))))
    tab = dbg.u32(gel + 0x40)
    i = dbg.u32(gel + 0x44)
    listed = []
    while i and len(listed) < 8192:
        listed.append(i)
        i = dbg.u32(i + 0x2c)
    lines.append('tick %d' % tick)   # the VM's time (1/100 s) at the read
    game = dbg.u32(GAME_PTR)
    if game:   # message 1180 and SENDNOW 1181 read it
        lines.append('difficulty %d' % dbg.u32(game + 0x3f4))
    for i in listed:   # id, +8, +0x24 viewport mask, +0x18 floor, +0x80 second floor, +0x118 cut, vtable, +0x7c fade,
        b = dbg.read(i, 0x120)   # then the sphere of the cull 0x435590 (+0xb0 centre, +0xbc radius)
        u = lambda o: struct.unpack_from('<I', b, o)[0]
        s = lambda o: struct.unpack_from('<i', b, o)[0]
        lines.append('inst %d %x %x %d %d %d %x %.4g %.3f %.3f %.3f %.3f'
                     % ((u(4) & 0xffffff, u(8), u(0x24), s(0x18), s(0x80), b[0x118], u(0))
                        + struct.unpack_from('<f', b, 0x7c) + struct.unpack_from('<4f', b, 0xb0)))
    for i in listed:   # how 0x442790 lights it: +0x128 flags (0x20 = SkinnedCartoon), +0x134 colour (c5), and the light
        b = dbg.read(i + 0x128, 0x10)   # query 0x434950 left at +0x130 (count +0x28, ids +0x14 for mode 5)
        q = struct.unpack_from('<I', b, 8)[0]
        try:
            rec = struct.unpack('<11i', dbg.read(q, 0x2c)) if q else None
        except Exception as e:   # noqa: BLE001
            lines.append('# look %d: +0x130 = %x unreadable (%s)' % (dbg.u32(i + 4) & 0xffffff, q, e))
            rec = None
        own = (dbg.u32(rec[0] + 4) or 0) & 0xffffff if rec and rec[0] else -1   # the object that filled the record
        lines.append('look %d %x %x %s' % (dbg.u32(i + 4) & 0xffffff, struct.unpack_from('<I', b, 0)[0],
                                           struct.unpack_from('<I', b, 0xc)[0],
                                           ' '.join(str(v) for v in (own,) + rec[9:11] + rec[5:9]) if rec else '-'))
    for k in range(nslots if tab else 0):   # every slot: its object, vtable, cell, floor group
        o = dbg.u32(tab + 4 * k)
        if o:
            b = dbg.read(o, 0x20)   # then its position +0xc
            lines.append('slot %d %x %d %d %x %.3f %.3f %.3f'
                         % ((k, struct.unpack_from('<I', b, 0)[0], struct.unpack_from('<i', b, 0x1c)[0],
                             struct.unpack_from('<i', b, 0x18)[0], struct.unpack_from('<I', b, 8)[0])
                            + struct.unpack_from('<3f', b, 0xc)))
    return lines


BASE_VTABLES = ('4bc270', '4bbc0c')   # an .ins instance, and the base class (types 0 and 220): cull 0x435590
CAMERA_VTABLE = '4bbeb8'


def load_insts(path):
    """the .insts of read_insts or of --view --obj-dump: the list in order (slot, drawn, class, sphere) and every slot's
    (class, sector, floor). The original names the class by vtable, --view by the last message 1200's type"""
    if not os.path.exists(path):
        return None
    d = {'list': [], 'slots': {}, 'cut': None, 'tick': None}
    with open(path) as f:
        for line in f:
            w = line.split()
            if not w:
                continue
            if w[0] == 'inst':
                d['list'].append({'slot': int(w[1]), 'drawn': int(w[2], 16) & 0x80 != 0, 'cls': w[7],
                                  'fade': float(w[8]), 'sphere': tuple(map(float, w[9:13]))})
            elif w[0] == 'slot':
                d['slots'][int(w[1])] = (w[2], int(w[3]), int(w[4]))
            elif w[0] == 'cut':
                d['cut'] = w[1:]
            elif w[0] == 'tick':
                d['tick'] = int(w[1])
            elif w[0] == 'difficulty':
                d['difficulty'] = int(w[1])
    return d


def compare_insts(orig, view):
    """the objects attached (+0x1c), the list 0x4147b0 made (in order) and the cull of the base class (bit 0x80)"""
    if not orig or not view:
        return
    known = set(view['slots'])
    common = sorted(known & set(orig['slots']))
    att = [k for k in common if (orig['slots'][k][1] == -1) != (view['slots'][k][1] == -1)]
    sect = [k for k in common if orig['slots'][k][1:] != view['slots'][k][1:]]
    print('objects: %d slots in both; attached differently: %d %s; sector or floor group differs: %d %s'
          % (len(common), len(att), att[:12], len(sect), sect[:12]))
    if orig['cut'] and orig['cut'] != view['cut']:
        print('  distance cut: original %s, --view %s' % (' '.join(orig['cut']), ' '.join(view['cut'])))
    ol = [e for e in orig['list'] if e['slot'] in known]
    vl = view['list']
    os_, vs = [e['slot'] for e in ol], [e['slot'] for e in vl]
    extra = sorted(set(os_) - set(vs)), sorted(set(vs) - set(os_))
    print('  list: original %d (+%d not .ins instances), --view %d; %s'
          % (len(ol), len(orig['list']) - len(ol), len(vl),
             'same objects in the same order' if os_ == vs else
             'same objects, another order' if not extra[0] and not extra[1] else
             'only in the original %s, only in --view %s' % (extra[0][:16], extra[1][:16])))
    vd = {e['slot']: e for e in vl}
    base = [e for e in ol if e['cls'] in BASE_VTABLES and e['slot'] in vd]
    bad = [e['slot'] for e in base if e['drawn'] != vd[e['slot']]['drawn']]
    worst = max([max(abs(a - b) for a, b in zip(e['sphere'], vd[e['slot']]['sphere'])) for e in base
                 if e['sphere'][3] > 0] or [0])
    print('  cull of the base class: %d listed, %d drawn in the original; drawn differently: %d %s; worst sphere '
          'difference %.3f' % (len(base), sum(e['drawn'] for e in base), len(bad), bad[:12], worst))
    cls = [e for e in ol if e['cls'] not in BASE_VTABLES and e['slot'] in vd]
    if cls:
        bad = ['%d(%s)' % (e['slot'], e['cls']) for e in cls if e['drawn'] != vd[e['slot']]['drawn']]
        print('  class objects (the 0x466430 sphere, or a cull of their own): %d listed, drawn differently: %d %s'
              % (len(cls), len(bad), bad[:12]))


def write_vis(path, v):
    with open(path, 'w') as f:
        f.write('vispos %.3f %.3f %.3f\nsector -\nfloor %d\nentry %d\ngroups%s\n'
                % (v['vispos'] + (v['floor'], v['entry'], ''.join(' %d' % g for g in v['groups']))))


def load_vis(path):
    v = {}
    if not os.path.exists(path):
        return None
    with open(path) as f:
        for line in f:
            k, _, rest = line.strip().partition(' ')
            v[k] = rest.split()
    return v


def compare_vis(orig, view):
    if not orig or not view:
        return
    print('vis: original at %s floor %s entry %s, %d batches; --view sector %s floor %s entry %s, %d batches'
          % (' '.join(orig['vispos']), orig['floor'][0], orig['entry'][0], len(orig['groups']),
             view['sector'][0], view['floor'][0], view['entry'][0], len(view['groups'])))
    same = orig['floor'] == view['floor'] and orig['entry'] == view['entry'] and orig['groups'] == view['groups']
    print('  %s' % ('same floor group, entry and batch list (in order)' if same else
                    'DIFFERENT: original %s / --view %s' % (' '.join(orig['groups']), ' '.join(view['groups']))))


def read_px(path):
    """the 'px' lines of the shim's .txt or of --view --px-dump: [(texture as layer*4+frame, [(x,y,z,u,v)...])]"""
    out = []
    if not os.path.exists(path):
        return out
    with open(path, encoding='utf-8') as f:
        for line in f:
            if not line.startswith('px '):
                continue
            head, _, rest = line.partition('  (')
            w = head.split()
            verts = [tuple(map(float, t.strip(' ()\n').split())) for t in ('(' + rest).split('  ') if t.strip()]
            out.append((int(w[3]), verts))
    return out


def compare_px(orig, view):
    """packet by packet, in order: texture, vertex count, the largest position and uv differences"""
    orig = [p for p in orig if p[0] >= 0]   # the other FVF 0x142 lists of the pass (texture not a backdrop frame)
    if not orig:
        return
    print('parallax: original %d packets, --view %d' % (len(orig), len(view)))
    worst_p = worst_uv = 0.0
    bad = 0
    for i in range(max(len(orig), len(view))):
        if i >= len(orig) or i >= len(view):
            bad += 1
            continue
        (to, vo), (tv, vv) = orig[i], view[i]
        if to != tv or len(vo) != len(vv):
            bad += 1
            if bad <= 5:
                print('  packet %d: texture %d / %d, %d / %d vertices' % (i, to, tv, len(vo), len(vv)))
            continue
        for a, b in zip(vo, vv):
            worst_p = max(worst_p, max(abs(a[k] - b[k]) for k in range(3)))
            worst_uv = max(worst_uv, max(abs(a[k] - b[k]) for k in (3, 4)))
    print('  %d packets differ in texture or size; worst position difference %.2f, worst uv difference %.5f'
          % (bad, worst_p, worst_uv))


def shoot_original(a, png):
    for p in (png, png + '.txt', png + '.req', png + '.parallax', png + '.vis', png + '.insts'):
        if os.path.exists(p):
            os.remove(p)
    os.environ['STRAWBERRYRE_SHOT'] = png
    st = {'loaded': None, 'asked': False, 'done': False}

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]
        old_tick = dbg.pre_bps[vmtrace.BP_TICK]

        def on_load(ctx):
            path = dbg.cstr(dbg.u32(ctx.Esp + 4))
            if st['loaded'] is None and ('\\%s\\' % a.level).lower() in path.replace('/', '\\').lower():
                st['loaded'] = time.perf_counter()
            return old_load(ctx)

        def on_tick(ctx):
            r = old_tick(ctx)
            if st['loaded'] is not None and not st['asked'] and time.perf_counter() - st['loaded'] >= a.wait:
                open(png + '.req', 'w').close()
                st['asked'] = True
                dbg.log('# shotcmp: screenshot asked at tick %d' % dbg.ntick)
            if st['asked'] and not st['done'] and not os.path.exists(png + '.req') and os.path.exists(png):
                st['done'] = True
                dbg.log('# shotcmp: %s written' % png)
                v = read_vis(dbg)
                if v:
                    write_vis(png + '.vis', v)
                il = read_insts(dbg, a.nslots, dbg.u32(vmtrace.VAR_TIME))
                if il:
                    with open(png + '.insts', 'w') as f:
                        f.write('\n'.join(il) + '\n')
                px = read_parallax(dbg)
                if px:
                    with open(png + '.parallax', 'w') as f:
                        f.write('--parallax %s\n' % ','.join('%.6f:%.6f' % x for x in px))
                dbg.kill()
            return r

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[vmtrace.BP_TICK] = on_tick

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_%s.txt' % a.level)]
    if a.keys:
        argv += ['--keys', a.keys]
    vmtrace.main(argv, setup)
    del os.environ['STRAWBERRYRE_SHOT']
    if not st['done']:
        sys.exit('no screenshot from the original (is the shim in %s? see out/shots/trace_%s.txt)'
                 % (a.gamedir, a.level))


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--level', required=True)
    ap.add_argument('--wait', type=float, default=8)
    ap.add_argument('--seconds', type=float, default=120)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    ap.add_argument('--keys', default='')
    a = ap.parse_args()
    a.gamedir = os.path.abspath(a.gamedir)
    a.out = os.path.abspath(a.out)
    os.makedirs(a.out, exist_ok=True)
    with open(os.path.join(a.gamedir, 'StrawData', a.level, a.level + '.ins'), 'rb') as f:
        a.nslots = struct.unpack('<I', f.read(4))[0]   # the object table's size (FORMAT_INS.md §1)
    orig = os.path.join(a.out, 'orig_%s.png' % a.level)
    view = os.path.join(a.out, 'view_%s.png' % a.level)
    if not a.view_only:
        shoot_original(a, orig)
    cam = read_camera(orig + '.txt')
    if 'view_args' not in cam:
        sys.exit('%s.txt has no camera (camera %s): the frame had no world draw' % (orig, cam.get('camera', '?')))
    print('original: eye %s  yaw %s  pitch %s  roll %s  mirrored %s  fovy %s  near %s  far %s'
          % (cam['eye'], cam['yaw'], cam['pitch'], cam['roll'], cam['mirrored'], cam['fovy'], cam['znear'],
             cam['zfar']))
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'), os.path.join(root, 'StrawberryRE.exe'))
                         if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    pxdump, visdump, objdump = view + '.px.txt', view + '.vis', view + '.insts'
    cmd = [exe, '--view', a.level, '--dir', a.gamedir] + cam['view_args'].split() + ['--shot', view,
                                                                                      '--px-dump', pxdump,
                                                                                      '--vis-dump', visdump,
                                                                                      '--obj-dump', objdump]
    oi = load_insts(orig + '.insts')
    if oi and oi['tick'] is not None:   # run the level's code as long as the original had run it
        cmd += ['--time', '%.2f' % (oi['tick'] / 100.0)]
    if oi and oi.get('difficulty') is not None:
        cmd += ['--difficulty', str(oi['difficulty'])]
    ov = load_vis(orig + '.vis')
    if ov:   # look visibility up where the original did (the camera object's +0x30)
        cmd += ['--vis-pos', ','.join(ov['vispos'])]
    if os.path.exists(orig + '.parallax'):   # the backdrop's scroll at the shot (tag-0x400 levels)
        with open(orig + '.parallax') as f:
            cmd += f.read().split()
    print(' '.join('"%s"' % c if ' ' in c else c for c in cmd))
    rc = subprocess.call(cmd)
    if rc:
        sys.exit('--view failed (%d)' % rc)
    compare_px(read_px(orig + '.txt'), read_px(pxdump))
    compare_vis(ov, load_vis(visdump))
    compare_insts(oi, load_insts(objdump))
    try:
        from PIL import Image
    except ImportError:
        print('%s\n%s\n(Pillow not installed: no side-by-side picture)' % (orig, view))
        return
    o, v = Image.open(orig).convert('RGB'), Image.open(view).convert('RGB')
    if v.size != o.size:
        v = v.resize(o.size)
    c = Image.new('RGB', (o.width * 2, o.height))
    c.paste(o, (0, 0))
    c.paste(v, (o.width, 0))
    cmp_path = os.path.join(a.out, 'cmp_%s.png' % a.level)
    c.save(cmp_path)
    print(cmp_path)


if __name__ == '__main__':
    main()
