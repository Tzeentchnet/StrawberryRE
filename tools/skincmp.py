#!/usr/bin/env python3
# skincmp.py - checks the skin palette of the .hsm packs against what the ORIGINAL Strawberry.exe uploads. The d3d9 shim
# lists the skinned draws of a shot frame ("skin" lines of orig_<LEVEL>.png.txt, src/shim/shot.c, taken by
# tools/shotcmp.py): draw arguments and the vertex shader constants c0..c64, the bone palette in c17... Each draw is
# matched to its .hsm pack (the mesh's vertex count, the pack's first index and triangle count) and to the .ins
# instance whose pose explains it best: every animation of the model at every quarter frame, posed by the walk of
# 0x43e1c0 (src/level/anim.c ins_pose) from the instance's world matrix, then each palette bone as
#   H1: pose . translate(-tail)       (what src/level/anim.c ins_skin uploads)
#   H0: pose                          (no inverse bind)
# The report gives the best fit per pack and instance, with the other candidate's error at the same pose.
# With --view FILE it checks the C port instead: FILE is StrawberryRE.exe --view LEVEL --skin-dump FILE, each
# instance's animation, frame and palette as src/level/anim.c computed them, and every palette is recomputed here
# (animation ids >= 1000 with the mocap walk 0x43e730 of the .ani the dump names, src/level/ani.c). Its "look" lines
# (c5, c6, c8, c12, c13 per object) are compared with the original's draw of the same object (FORMAT_VSH.md §4.4).
# With --mocap it fits the shot's draws of the models an .ani binds to: one world matrix per instance (solved from its
# largest pack), the clip and the time (in steps of a third of a frame, then halved down to 0.0001 s) that explain
# all its packs best, over the level's LoadMocap files and those --ani adds (FORMAT_ANI.md §4, §8).
# Written for ROADMAP Phase 5 (docs/FORMAT_INS.md §8). Needs numpy.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/skincmp.py LEVEL [--shots DIR] [--game DIR] [--model N] [--view FILE] [--mocap [--ani A,B]]
  LEVEL as in tools/shotcmp.py; the shot is DIR/orig_LEVEL.png.txt (default out/shots), the data GAME/StrawData
  (default game). Instances that the game moves (the player) do not fit; they are left out (model 0) unless --model
  names them."""
import argparse
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aniparse  # noqa: E402
import hsmparse  # noqa: E402
import insparse  # noqa: E402
import mb2parse  # noqa: E402


def conj_rot(q):
    """the column-vector matrix of a key quaternion with x, y, z negated (0x43e3fb)"""
    x, y, z, w = -q[0], -q[1], -q[2], q[3]
    n = x * x + y * y + z * z + w * w
    s = 2.0 / n if n else 1.0
    return np.array([[1 - s * (y * y + z * z), s * (x * y - z * w), s * (x * z + y * w)],
                     [s * (x * y + z * w), 1 - s * (x * x + z * z), s * (y * z - x * w)],
                     [s * (x * z - y * w), s * (y * z + x * w), 1 - s * (x * x + y * y)]])


def _pair(fr, t):
    i = 0
    while i < len(fr) and fr[i][0] < t:
        i += 1
    if i == len(fr):
        i = a = len(fr) - 1
    else:
        a = max(i - 1, 0)
    d = fr[i][0] - fr[a][0]
    return a, i, ((t - fr[a][0]) / d if d else 0.0)


def sample_pos(fr, t):   # 0x43ec80
    a, b, u = _pair(fr, t)
    return np.array([(1 - u) * fr[a][k] + u * fr[b][k] for k in (1, 2, 3)])


def sample_rot(fr, t):   # 0x43f1d0
    a, b, u = _pair(fr, t)
    return fr[a][1:] if a == b else aniparse._slerp(fr[a][1:], fr[b][1:], u)


def pose(m, names, anim, t, base):
    """0x43e1c0: {node: 4x4 column-vector matrix}, from base (the instance's world matrix)"""
    nodes = m['nodes']
    out = {}

    def nm(i):
        return names[nodes[i - 1]['id']]

    def walk(i, parent):
        while i != -1:
            nd = nodes[i - 1]
            out[i] = parent
            if nm(i).startswith('~'):
                walk(nd['first_child'], parent)
            elif not nd['flags'] & 0x80:
                q = p = None
                if nd['rot_tracks'] and nd['rot_tracks'][anim]:
                    q = sample_rot(nd['rot_tracks'][anim], t)
                if nd['pos_tracks'] and nd['pos_tracks'][anim]:
                    p = sample_pos(nd['pos_tracks'][anim], t)
                if p is None and not nm(i).startswith('\xa4'):
                    j = nd['parent']
                    while j not in (-1, 0) and nm(j).startswith('~'):
                        j = nodes[j - 1]['parent']
                    if j not in (-1, 0):
                        p = np.array(aniparse.f32s(nd['tail'])) - np.array(aniparse.f32s(nodes[j - 1]['tail']))
                if q is not None or p is not None:
                    loc = np.eye(4)
                    if q is not None:
                        loc[:3, :3] = conj_rot(q)
                    if p is not None:
                        loc[:3, 3] = p
                    out[i] = parent @ loc
                walk(nd['first_child'], out[i])
            i = nd['next_sibling']

    walk(m['first_top_node'], base)
    return out


def mocap_pose(a, bind, m, names, clip, t, base):
    """0x43de80 + 0x43e730: {node: 4x4 column-vector matrix}, the model-space walk from the identity, then base . that"""
    out = {}
    for k, (r, tr) in aniparse.pose(a, clip, t, m, names, bind).items():
        h = np.eye(4)
        h[:3, :3] = np.array(r).T
        h[:3, 3] = tr
        out[k] = base @ h
    return out


def mocap_fit(a, ins, hsm, names, draws, stems):
    """--mocap: per model and instance (draws grouped by bone 0 within 400 units), the best (file, clip, t)"""
    anis = {s: aniparse.parse_ani(open(aniparse.find_ani(s), 'rb').read()) for s in stems if aniparse.find_ani(s)}
    bymodel = {}
    for nv, start, n, c in draws:
        bones = [np.vstack([c[17 + 3 * b:20 + 3 * b], [0, 0, 0, 1]]) for b in range(16)]
        for mi, o in enumerate(hsm['objects']):
            if o['skip'] or o['nvert'] != nv:
                continue
            for k, pk in enumerate(o['packs']):
                if pk['first_tri'] * 3 == start and pk['ntri'] == n:
                    bymodel.setdefault(mi, []).append((k, bones))
    for mi, lst in sorted(bymodel.items()):
        if a.model is not None and mi != a.model:
            continue
        m = ins['models'][mi]
        binds = {s: aniparse.bind_tracks(x, m, names) for s, x in anis.items()}
        binds = {s: b for s, b in binds.items() if sum(1 for v in b[1:] if v != -1) >= 3}
        if not binds:
            continue
        groups = []
        for k, bones in lst:
            for g in groups:
                if np.linalg.norm(g[0][1][0][:3, 3] - bones[0][:3, 3]) < 400:
                    g.append((k, bones))
                    break
            else:
                groups.append([(k, bones)])
        for g in groups:
            big = max(g, key=lambda kb: len(hsm['objects'][mi]['packs'][kb[0]]['palette']))

            def err(x, bind, clip, t):
                posed = mocap_pose(x, bind, m, names, clip, t, np.eye(4))
                pal = hsm['objects'][mi]['packs'][big[0]]['palette']
                base = big[1][0] @ np.linalg.inv(skin(m, posed, pal[0], 1, np.eye(4)))
                return max(np.abs(base @ skin(m, posed, nd, 1, np.eye(4)) - bones[b]).max()
                           for k, bones in g for b, nd in enumerate(hsm['objects'][mi]['packs'][k]['palette'][:16]))
            res = []
            for s, bind in binds.items():
                x = anis[s]
                for clip, c in enumerate(x['clips']):
                    dur, step = c['duration'], 1.0 / x['fps'] / 3
                    e, t = min((err(x, bind, clip, t), t) for t in np.arange(0, dur - 1e-4, step))
                    h = step / 2
                    while h > 1e-4:
                        for tt in (t - h, t + h):
                            if 0 <= tt < dur - 1e-4:
                                ee = err(x, bind, clip, tt)
                                if ee < e:
                                    e, t = ee, tt
                        h /= 2
                    res.append((e, s, clip, t))
            res.sort()
            print('model %3d %-12s at %-24s %d packs: %s' % (
                mi, names[m['nodes'][0]['id']] if m['nodes'] else '', np.round(g[0][1][0][:3, 3]).tolist(), len(g),
                '  '.join('%s clip %d t %.4f err %.4f' % (s, c, t, e) for e, s, c, t in res[:3])))


def inst_world(i):
    """the instance's matrix as src/view.c instance_rows builds it"""
    x, y, z, w = i['quat']
    n = math.sqrt(x * x + y * y + z * z + w * w)
    x, y, z, w = x / n, y / n, z / n, w / n
    r = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                  [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                  [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
    out = np.eye(4)
    out[:3, :3] = r * np.array(i['scale'])
    out[:3, 3] = i['position']
    return out


def skin(m, posed, node, hyp, base):
    h = posed.get(node, base).copy()
    if hyp == 1 and node:
        h[:3, 3] -= h[:3, :3] @ np.array(aniparse.f32s(m['nodes'][node - 1]['tail']))
    return h


def shot_draws(path):
    """the original's skinned draws: (nvert, start index, triangles, c0..c64 as 65 x 4)"""
    draws = []
    with open(path, encoding='utf-8') as f:
        for line in f:
            if line.startswith('skin '):
                p = line.split()
                draws.append((int(p[4]), int(p[5]), int(p[6]), np.array([float(v) for v in p[7:]]).reshape(65, 4)))
    return draws


def draw_mode(c):
    """5 (SkinnedCartoon) or 7 (2bones_skin) from the constants: mode 5 writes the ramp's (1, 0) or (0, 1) over c13.xy
    and its c6 is the renderer's ambient x 0.5 (FORMAT_VSH.md §4.4)"""
    return 5 if tuple(c[13][:2]) in ((1, 0), (0, 1)) and c[13][3] == 0 and c[6][0] < 1 else 7


def look_check(a, ins, hsm, names):
    """the 'look' lines of --skin-dump (c5, c6, c8, c12, c13 of each object) against the original's draw of the same
    model whose bone 0 lies nearest: mode, light 0 present, and the largest register differences"""
    shot = os.path.join(a.shots, 'orig_%s.png.txt' % a.level)
    if not os.path.exists(shot):
        return
    draws = shot_draws(shot)
    looks, bone0 = [], {}
    with open(a.view, encoding='utf-8') as f:
        for line in f:
            p = line.split()
            if p and p[0] == 'look':
                looks.append((int(p[1]), int(p[2]), int(p[3]), int(p[4], 16),
                              np.array([float(v) for v in p[5:25]]).reshape(5, 4)))
            elif p and p[0] == 'skin':
                bone0.setdefault((int(p[1]), int(p[2])), []).append(
                    (int(p[3]), np.array([float(v) for v in p[6:18]]).reshape(3, 4)[:, 3]))
    same = bad = 0
    unmatched = []
    for mi, ii, mode, look, r in looks:
        o = hsm['objects'][mi]
        best = None
        for k, org in bone0.get((mi, ii), []):
            pk = o['packs'][k]
            for nv, st, n, c in draws:
                if nv == o['nvert'] and st == pk['first_tri'] * 3 and n == pk['ntri']:
                    e = np.linalg.norm(c[17:20, 3] - org)
                    if best is None or e < best[0]:
                        best = (e, c)
        c = best[1] if best and best[0] <= 50 else None
        if c is None:   # the original draws it elsewhere, or not at all
            unmatched.append('%d/%d' % (mi, ii))
            continue
        om, ol = draw_mode(c), c[8][0] < 1e9
        vl = r[2][0] < 1e9
        regs = np.array([c[5], c[6], c[8], c[12], c[13]])
        d = np.abs(regs - r)
        d[2] = 0 if not (vl and ol) else d[2]   # the light's position is compared only when both have it
        d[3] = np.where(np.abs(regs[3] - r[3]) < 1e-3 * np.maximum(1, np.abs(regs[3])), 0, d[3])
        nm = names[ins['models'][mi]['nodes'][0]['id']]
        alpha = d[1][3]   # the fade, not modelled
        d[1][3] = 0
        ok = om == mode and ol == vl and d[:2].max() < 1e-3 and d[4].max() < 1e-3
        same += ok
        bad += not ok
        print('look model %3d %-14s inst %4d: mode %d/%d light %s/%s  c5,c6.rgb %.4f  c13 %.4f  light pos %.1f  '
              '1/range %.2g/%.2g  alpha %.2f%s' % (mi, nm, ii, mode, om, 'yes' if vl else 'no', 'yes' if ol else 'no',
                                                  d[:2].max(), d[4].max(), d[2][:3].max(), r[3][0], c[12][0], alpha,
                                                  '' if ok else '  DIFFERS'))
    print('%s: %d objects lit as the original, %d differ (mode, light 0, c5, c6.rgb or c13); not in the shot at the '
          'same place: %s' % (a.level, same, bad, ' '.join(unmatched) or 'none'))


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('--shots', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--game', default=os.path.join(root, 'game'))
    ap.add_argument('--model', type=int)
    ap.add_argument('--view')
    ap.add_argument('--mocap', action='store_true')
    ap.add_argument('--ani', default='', help='more .ani files for --mocap (the type 190 ones), comma-separated')
    a = ap.parse_args()
    d = os.path.join(a.game, 'StrawData', a.level)

    def rd(ext):
        with open(os.path.join(d, a.level + ext), 'rb') as f:
            return f.read()
    ins = insparse.parse_ins(rd('.ins'))
    hsm = hsmparse.parse_hsm(rd('.hsm'))
    names = mb2parse.parse_mb2(rd('.mb2'))['names']
    if a.view:
        n = 0
        worst = (0.0, None)
        anifile, anis = {}, {}
        with open(a.view, encoding='utf-8') as f:
            for line in f:
                p = line.split()
                if p and p[0] == 'ani':   # the .ani of an instance on a mocap id
                    anifile[(int(p[1]), int(p[2]))] = p[3]
                    continue
                if not p or p[0] != 'skin':
                    continue
                mi, ii, k, an, fr = int(p[1]), int(p[2]), int(p[3]), int(p[4]), float(p[5])
                m = ins['models'][mi]
                base = inst_world(m['instances'][ii])
                if an >= 1000:
                    stem = anifile[(mi, ii)]
                    if stem not in anis:
                        anis[stem] = aniparse.parse_ani(open(aniparse.find_ani(stem), 'rb').read())
                    x = anis[stem]
                    posed = mocap_pose(x, aniparse.bind_tracks(x, m, names), m, names, an - 1000, fr, base)
                else:
                    posed = pose(m, names, an, fr, base) if 0 <= an < m['nanims'] else {}
                rows = np.array([float(v) for v in p[6:]]).reshape(-1, 3, 4)
                for b, nd in enumerate(hsm['objects'][mi]['packs'][k]['palette'][:16]):
                    e = np.abs(skin(m, posed, nd, 1, base)[:3] - rows[b]).max()
                    if e > worst[0]:
                        worst = (e, (mi, ii, k, an, fr, nd))
                n += 1
        print('%s: %d pack palettes of --view checked; largest difference %.4f %s' % (a.level, n, worst[0],
                                                                                       worst[1] or ''))
        look_check(a, ins, hsm, names)
        return
    draws = []
    with open(os.path.join(a.shots, 'orig_%s.png.txt' % a.level), encoding='utf-8') as f:
        for line in f:
            if line.startswith('skin '):
                p = line.split()
                c = np.array([float(v) for v in p[7:]]).reshape(65, 4)
                draws.append((int(p[4]), int(p[5]), int(p[6]), c))
    print('%s: %d skinned draws in the shot' % (a.level, len(draws)))
    if a.mocap:
        stems = sorted(set(aniparse.LEVEL_FILES.get(a.level, {}).values()) | {s for s in a.ani.split(',') if s})
        mocap_fit(a, ins, hsm, names, draws, stems)
        return
    cache, done, worst = {}, set(), 0.0
    for nv, start, n, c in draws:
        bones = [np.vstack([c[17 + 3 * b:20 + 3 * b], [0, 0, 0, 1]]) for b in range(16)]
        hits = [(mi, k) for mi, o in enumerate(hsm['objects']) if not o['skip'] and o['nvert'] == nv
                for k, pk in enumerate(o['packs']) if pk['first_tri'] * 3 == start and pk['ntri'] == n]
        best = None
        for mi, k in hits:
            if (a.model is None and mi == 0) or (a.model is not None and mi != a.model):
                continue
            m = ins['models'][mi]
            pal = hsm['objects'][mi]['packs'][k]['palette']
            for inst in m['instances']:
                base = inst_world(inst)
                if np.linalg.norm(base[:3, 3] - bones[0][:3, 3]) > 3000:
                    continue
                for an in range(max(1, m['nanims'])):
                    nf = m['anims'][an]['nframes'] if m['nanims'] else 0
                    for t in np.arange(0, nf + 0.001, 0.25):
                        key = (mi, inst['index'], an, t)
                        if key not in cache:
                            cache[key] = pose(m, names, an, t, base)
                        posed = cache[key]
                        e = [max(np.abs(skin(m, posed, nd, h, base) - bones[b]).max() for b, nd in enumerate(pal))
                             for h in (0, 1)]
                        if best is None or e[1] < best[0]:
                            best = (e[1], e[0], mi, k, inst['index'], an, t)
        if best is None:
            continue
        e1, e0, mi, k, ii, an, t = best
        if (mi, k, ii) in done:
            continue
        done.add((mi, k, ii))
        worst = max(worst, e1)
        m = ins['models'][mi]
        pal = hsm['objects'][mi]['packs'][k]['palette']
        nm = names[m['nodes'][pal[0] - 1]['id']] if pal[0] else 'root'
        print('model %3d %-16s pack %2d instance %4d: anim %d/%d frame %6.2f  pose.translate(-tail) %.3f  pose %.3f'
              % (mi, nm, k, ii, an, m['nanims'], t, e1, e0))
    print('%d packs x instances matched; largest error of pose.translate(-tail): %.3f' % (len(done), worst))


if __name__ == '__main__':
    main()
