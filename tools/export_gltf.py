#!/usr/bin/env python3
"""Export a Strawberry Shortcake level (Eko Software, 2007) to glTF 2.0 for visual checks in Blender.

Uses the format parsers in tools/: the world from the .sts (docs/FORMAT_STS.md), the models from the .hsm
(docs/FORMAT_HSM.md) placed at their .ins instances (docs/FORMAT_INS.md §3), textures from the .mat
(docs/FORMAT_MAT.md, layer 0 frame 0 of each material) and node names from the .mb2.

Never write the output into the repository: it is game data. Default output folder: $STRAWBERRYRE_EXPORT/<LEVEL>/,
or ~/StrawberryRE-export/<LEVEL>/ when that is not set.

Conversions (open points; the Blender check is how they get confirmed):
  - axes: none changed. The game's camera is mirrored for D3D (right = forward x up, docs/RENDER_STATES.md §7): it
    reads the data as right-handed, y up, as glTF does, and its front faces (CULL_CW under that camera) are the
    counter-clockwise ones, as in glTF. Checked 2026-12-03 against a screenshot of the original
    (tools/shotcmp.py). Exports before that negated z and were the mirror image of the game;
  - units: the file units are taken as centimetres (scale 0.01 to metres, --scale to change);
  - instance rotation: the file quaternion (x, y, z, w) is applied as is (the engine negates x, y, z and builds a
    row-vector matrix, which is the same rotation);
  - .hsm vertices are in model space in the bind pose (no skinning is applied in the level export).

--anim writes instead one file per model bound to a Mocap*.ani (docs/FORMAT_ANI.md): every .ins node a joint (bind
pose = identity rotations at the node 'tail' positions), the .hsm mesh skinned by its pack palettes, and every clip
as a glTF animation sampled from the engine's pose walk (aniparse.pose, 0x43e730) at the clip's key times.

Use:  python tools/export_gltf.py LEVEL [LEVEL ...] [--out DIR] [--no-models] [--no-world] [--scale S]
      python tools/export_gltf.py LEVEL --anim [--model N ...]
      LEVEL = a folder name under game/StrawData (Garden, Level_01, ...) or all
Writes DIR/<LEVEL>.gltf + DIR/<LEVEL>.bin + DIR/tex/*.png; with --anim DIR/<LEVEL>/anim/<model>_<ani>.gltf.
"""
import argparse
import array
import json
import math
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aniparse   # noqa: E402
import hsmparse   # noqa: E402
import insparse   # noqa: E402
import matparse   # noqa: E402
import mb2parse   # noqa: E402
import stsparse   # noqa: E402

# Outside the repository (game data): $STRAWBERRYRE_EXPORT, else a folder in the user's home.
DEFAULT_OUT = os.environ.get('STRAWBERRYRE_EXPORT') or os.path.join(os.path.expanduser('~'), 'StrawberryRE-export')
FLOAT, USHORT, UINT, UBYTE = 5126, 5123, 5125, 5121
ARRAY_BUFFER, ELEMENT_ARRAY_BUFFER = 34962, 34963


def write_png_rgba(path, w, h, rgba):
    raw = b''.join(b'\0' + rgba[y * w * 4:(y + 1) * w * 4] for y in range(h))

    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
                chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))


def bgra_to_rgba(bgra):
    out = bytearray(bgra)
    out[0::4] = bgra[2::4]
    out[2::4] = bgra[0::4]
    return bytes(out)


class Gltf:
    def __init__(self):
        self.bin = bytearray()
        self.j = {'asset': {'version': '2.0', 'generator': 'StrawberryRE tools/export_gltf.py'},
                  'scene': 0, 'scenes': [{'nodes': []}], 'nodes': [], 'meshes': [], 'materials': [],
                  'textures': [], 'images': [], 'samplers': [{'wrapS': 10497, 'wrapT': 10497}],
                  'accessors': [], 'bufferViews': [], 'buffers': []}

    def _view(self, data, target):
        while len(self.bin) % 4:
            self.bin.append(0)
        view = {'buffer': 0, 'byteOffset': len(self.bin), 'byteLength': len(data)}
        if target is not None:
            view['target'] = target
        self.j['bufferViews'].append(view)
        self.bin += data
        return len(self.j['bufferViews']) - 1

    def accessor(self, values, ctype, atype, target, normalized=False, minmax=False):
        ncomp = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}[atype]
        code = {FLOAT: 'f', USHORT: 'H', UINT: 'I', UBYTE: 'B'}[ctype]
        arr = array.array(code, values)
        acc = {'bufferView': self._view(arr.tobytes(), target), 'componentType': ctype,
               'count': len(arr) // ncomp, 'type': atype}
        if normalized:
            acc['normalized'] = True
        if minmax:
            acc['min'] = [min(arr[i::ncomp]) for i in range(ncomp)]
            acc['max'] = [max(arr[i::ncomp]) for i in range(ncomp)]
        self.j['accessors'].append(acc)
        return len(self.j['accessors']) - 1

    def primitive(self, pos, tris, uv=None, colour=None, normal=None, material=None):
        """pos: flat floats (already converted), tris: flat indices (file winding), colour: flat RGBA bytes."""
        attrs = {'POSITION': self.accessor(pos, FLOAT, 'VEC3', ARRAY_BUFFER, minmax=True)}
        if normal is not None:
            attrs['NORMAL'] = self.accessor(normal, FLOAT, 'VEC3', ARRAY_BUFFER)
        if uv is not None:
            attrs['TEXCOORD_0'] = self.accessor(uv, FLOAT, 'VEC2', ARRAY_BUFFER)
        if colour is not None:
            attrs['COLOR_0'] = self.accessor(colour, UBYTE, 'VEC4', ARRAY_BUFFER, normalized=True)
        big = len(pos) // 3 > 65535
        p = {'attributes': attrs, 'mode': 4,
             'indices': self.accessor(tris, UINT if big else USHORT, 'SCALAR', ELEMENT_ARRAY_BUFFER)}
        if material is not None:
            p['material'] = material
        return p

    def node(self, **kw):
        self.j['nodes'].append(kw)
        return len(self.j['nodes']) - 1

    def save(self, path_gltf):
        base = os.path.splitext(os.path.basename(path_gltf))[0]
        with open(os.path.splitext(path_gltf)[0] + '.bin', 'wb') as f:
            f.write(self.bin)
        self.j['buffers'] = [{'uri': base + '.bin', 'byteLength': len(self.bin)}]
        for k in ('textures', 'images', 'materials', 'meshes'):
            if not self.j[k]:
                del self.j[k]
        with open(path_gltf, 'w', encoding='utf-8') as f:
            json.dump(self.j, f, indent=1)


class Materials:
    """glTF materials made on demand from the level's .mat, with layer 0 frame 0 as the base colour texture."""

    def __init__(self, g, mat, out_dir, level):
        self.g, self.mat, self.out, self.level = g, mat, out_dir, level
        self.map = {}
        os.makedirs(os.path.join(out_dir, 'tex'), exist_ok=True)

    def get(self, mid):
        if mid & 0x80000000 or mid >= len(self.mat['materials']):
            return None
        if mid in self.map:
            return self.map[mid]
        m = self.mat['materials'][mid]
        blend = m['mode'] & 0xF
        gm = {'name': 'm%d_%s' % (mid, matparse.MODE_NAMES.get(m['mode'], 'mode%x' % m['mode'])),
              'pbrMetallicRoughness': {'metallicFactor': 0.0, 'roughnessFactor': 1.0},
              'doubleSided': bool(m['flags'] & matparse.FLAG_TWOSIDED),
              'extras': {'mode': m['mode'], 'flags': m['flags'], 'tag': m['tag'], 'nframes': m['nframes']}}
        if blend == 3:
            gm['alphaMode'], gm['alphaCutoff'] = 'MASK', 0.5
        elif blend in (1, 2):
            gm['alphaMode'] = 'BLEND'
        if m['layers'] and m['layers'][0]:
            fr = m['layers'][0][0]
            name = '%s_m%03d.png' % (self.level, mid)
            path = os.path.join(self.out, 'tex', name)
            if not os.path.exists(path):
                write_png_rgba(path, fr['width'], fr['height'], bgra_to_rgba(matparse.frame_argb(fr)))
            self.g.j['images'].append({'uri': 'tex/' + name})
            self.g.j['textures'].append({'source': len(self.g.j['images']) - 1, 'sampler': 0})
            gm['pbrMetallicRoughness']['baseColorTexture'] = {'index': len(self.g.j['textures']) - 1}
        self.g.j['materials'].append(gm)
        self.map[mid] = len(self.g.j['materials']) - 1
        return self.map[mid]


def d3d_rgba(c):
    """D3DCOLOR (A, R, G, B from the high byte down) -> R, G, B, A bytes."""
    return ((c >> 16) & 255, (c >> 8) & 255, c & 255, (c >> 24) & 255)


def export_world(g, sts, mats, scale):
    root = g.node(name='world (.sts)', children=[])
    for bi, bt in enumerate(sts['batches']):
        prims = []
        for sub in bt['subs']:
            pos = [v for (x, y, z) in sub['pos'] for v in (x * scale, y * scale, z * scale)]
            uv = [v for t in sub['uv'] for v in t]
            col = [b for c in sub['colour'] for b in d3d_rgba(stsparse.d3dcolor(c))]
            tris = [i for s in sub['strips'] for t in stsparse.triangles(s) for i in t]
            if tris:
                prims.append(g.primitive(pos, tris, uv, col, material=mats.get(sub['material'])))
        if prims:
            g.j['meshes'].append({'name': 'group%d' % bi, 'primitives': prims})
            g.j['nodes'][root]['children'].append(g.node(name='group%d' % bi, mesh=len(g.j['meshes']) - 1))
    return root


def hsm_mesh(g, obj, mats, scale, name):
    v = hsmparse.stream_values
    P = v(hsmparse.stream(obj, 0x0001))
    N = v(hsmparse.stream(obj, 0x0004))
    UV = list(v(hsmparse.stream(obj, 0x0012)))
    C = hsmparse.stream(obj, 0x0010)['data']
    T = v(hsmparse.stream(obj, 0x1000))
    pos = [c * scale for c in P]
    nrm = list(N)
    col = bytearray(len(C))     # D3DCOLOR in memory is B, G, R, A
    col[0::4], col[1::4], col[2::4], col[3::4] = C[2::4], C[1::4], C[0::4], C[3::4]
    by_mat = {}
    for p in obj['packs']:
        t = T[3 * p['first_tri']:3 * (p['first_tri'] + p['ntri'])]
        lst = by_mat.setdefault(p['material'], [])
        for k in range(0, len(t), 3):
            lst += (t[k], t[k + 1], t[k + 2])
    prims = []
    for mid, tris in by_mat.items():
        # glTF wants each primitive's vertices to be referenced through its own accessors; sharing the full
        # streams keeps the export simple (Blender drops unused vertices on import).
        prims.append(g.primitive(pos, tris, UV, list(col), nrm, material=mats.get(mid)))
    g.j['meshes'].append({'name': name, 'primitives': prims})
    return len(g.j['meshes']) - 1


def export_models(g, ins, hsm, names, mats, scale):
    root = g.node(name='models (.hsm at .ins instances)', children=[])
    objs = hsm['objects']
    for mi, model in enumerate(ins['models']):
        obj = objs[mi] if mi < len(objs) else None
        if obj is None or obj['skip'] or not model['instances']:
            continue
        top = model['nodes'][0]['id'] if model['nodes'] else 0
        label = 'model%d_%s' % (mi, names[top] if top < len(names) else '')
        mesh = hsm_mesh(g, obj, mats, scale, label)
        for inst in model['instances']:
            x, y, z = inst['position']
            qx, qy, qz, qw = inst['quat']
            n = math.sqrt(qx * qx + qy * qy + qz * qz + qw * qw) or 1.0
            g.j['nodes'][root]['children'].append(g.node(
                name='%s_i%d' % (label, inst['index']), mesh=mesh,
                translation=[x * scale, y * scale, z * scale],
                rotation=[qx / n, qy / n, qz / n, qw / n],
                scale=list(inst['scale']), extras={'slot': inst['index']}))
    return root


def _quat_from_matrix(m):
    """3x3 column-vector rotation -> glTF quaternion (x, y, z, w)."""
    t = m[0][0] + m[1][1] + m[2][2]
    if t > 0:
        s = math.sqrt(t + 1.0) * 2
        q = ((m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s, 0.25 * s)
    elif m[0][0] > m[1][1] and m[0][0] > m[2][2]:
        s = math.sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2
        q = (0.25 * s, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s, (m[2][1] - m[1][2]) / s)
    elif m[1][1] > m[2][2]:
        s = math.sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2
        q = ((m[0][1] + m[1][0]) / s, 0.25 * s, (m[1][2] + m[2][1]) / s, (m[0][2] - m[2][0]) / s)
    else:
        s = math.sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2
        q = ((m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, 0.25 * s, (m[1][0] - m[0][1]) / s)
    n = math.sqrt(sum(c * c for c in q)) or 1.0
    return [c / n for c in q]


def _to_gltf(mat, scale):
    """Engine model-space matrix (row-vector R, t) -> glTF column-vector (A = R transposed, t): units scaled."""
    R, t = mat
    A = [[R[c][r] for c in range(3)] for r in range(3)]
    return A, [t[0] * scale, t[1] * scale, t[2] * scale]


def _local(parent, child):
    """glTF local transform of child under parent (both world, rotation orthonormal): (quat, translation)."""
    Ap, tp = parent
    Ac, tc = child
    A = [[sum(Ap[k][r] * Ac[k][c] for k in range(3)) for c in range(3)] for r in range(3)]   # Ap^T Ac
    d = [tc[k] - tp[k] for k in range(3)]
    t = [sum(Ap[k][r] * d[k] for k in range(3)) for r in range(3)]                           # Ap^T (tc - tp)
    return _quat_from_matrix(A), t


def pick_ani(model, names, anis):
    """The .ani a model binds to best: the highest share of the file's tracks found among the model's node names
    (ties: more tracks). None under 90 %. The engine picks per instance class (aniparse.LEVEL_FILES slots)."""
    nn = {names[nd['id']] for nd in model['nodes']}
    best = None
    for stem, a in anis.items():
        k = len(set(a['names']) & nn)
        key = (k / len(a['names']), len(a['names']))
        if key[0] >= 0.9 and (best is None or key > best[0]):
            best = (key, stem)
    return best and best[1]


def export_animated(g, model, obj, names, a, mats, scale, label):
    """One model at the origin with its skeleton (every .ins node a joint), the .hsm mesh skinned to it and every
    clip of the .ani as a glTF animation (docs/FORMAT_ANI.md 5). Bind pose: identity rotations, joints at the node
    'tail' positions; '~' nodes pass their parent's transform through."""
    nodes = model['nodes']
    nn = len(nodes)

    def nm(i):
        return names[nodes[i - 1]['id']]

    # bind (world) of every node: translate(tail), '~' and dummy nodes take their parent's
    ident = [[1.0, 0, 0], [0, 1.0, 0], [0, 0, 1.0]]
    bind = {0: (ident, (0.0, 0.0, 0.0))}

    def bwalk(i, parent):
        while i != -1:
            nd = nodes[i - 1]
            pas = nm(i).startswith('~') or nd['flags'] & 0x80
            bind[i] = parent if pas else (ident, aniparse.f32s(nd['tail']))
            bwalk(nd['first_child'], bind[i])
            i = nd['next_sibling']
    bwalk(model['first_top_node'], bind[0])
    for i in range(1, nn + 1):
        bind.setdefault(i, bind[0])
    gbind = {i: _to_gltf(m, scale) for i, m in bind.items()}
    parent = {i: (nodes[i - 1]['parent'] if nodes[i - 1]['parent'] not in (-1,) else 0) for i in range(1, nn + 1)}

    # joints: glTF node per .ins node, hierarchy as in the .ins, under a root that stands the Z-up model up
    # (-90 degrees about x: z -> y)
    s2 = math.sqrt(0.5)
    root = g.node(name=label, rotation=[-s2, 0.0, 0.0, s2], children=[])
    jnode = {0: g.node(name='%s_root' % label, children=[])}
    g.j['nodes'][root]['children'].append(jnode[0])
    for i in range(1, nn + 1):
        q, t = _local(gbind[parent[i]], gbind[i])
        jnode[i] = g.node(name=nm(i) or 'node%d' % i, translation=t, rotation=q)
    for i in range(1, nn + 1):
        g.j['nodes'][jnode[parent[i]]].setdefault('children', []).append(jnode[i])
    joints = [jnode[i] for i in range(nn + 1)]
    ibm = []
    for i in range(nn + 1):
        A, t = gbind[i]                       # rotation is identity in the bind pose
        ibm += [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -t[0], -t[1], -t[2], 1]
    g.j.setdefault('skins', []).append({'name': label, 'joints': joints, 'skeleton': jnode[0],
                                        'inverseBindMatrices': g.accessor(ibm, FLOAT, 'MAT4', None)})
    skin = len(g.j['skins']) - 1

    # skinned mesh: JOINTS_0 = palette node of each slot (D3DCOLOR byte order), WEIGHTS_0 from stream 0x20
    mesh = hsm_mesh(g, obj, mats, scale, label)
    W = hsmparse.stream_values(hsmparse.stream(obj, 0x0020))
    S = hsmparse.stream(obj, 0x0021)['data']
    nv = len(W) // 4
    J = [0] * (4 * nv)
    for p in obj['packs']:
        pal = p['palette']
        for v in range(p['first_vertex'], p['first_vertex'] + p['nvertex']):
            for k, b in enumerate((2, 1, 0, 3)):
                if W[4 * v + k]:
                    J[4 * v + k] = pal[S[4 * v + b]]
    ja = g.accessor(J, USHORT, 'VEC4', ARRAY_BUFFER)
    wa = g.accessor(list(W), FLOAT, 'VEC4', ARRAY_BUFFER)
    for prim in g.j['meshes'][mesh]['primitives']:
        prim['attributes']['JOINTS_0'] = ja
        prim['attributes']['WEIGHTS_0'] = wa
    g.j['nodes'][root]['children'].append(g.node(name=label + '_mesh', mesh=mesh, skin=skin))

    # clips: sample the engine's pose at each key time, store glTF local TRS of every joint that moves
    binding = aniparse.bind_tracks(a, model, names)
    anims = []
    for ci, c in enumerate(a['clips']):
        times = [k / a['fps'] for k in range(c['nframes'] - 1)]
        if c['last'] >= aniparse.LAST_MIN:
            times.append(c['duration'])
        poses = [aniparse.pose(a, ci, t, model, names, binding) for t in times]
        tacc = g.accessor(times, FLOAT, 'SCALAR', None, minmax=True)
        samplers, channels = [], []
        for i in range(1, nn + 1):
            loc = []
            for P in poses:
                w = {j: _to_gltf(P.get(j, bind[j]), scale) for j in (i, parent[i])}
                loc.append(_local(w[parent[i]], w[i]))
            rest = _local(gbind[parent[i]], gbind[i])
            moves = any(max(abs(u - v) for u, v in zip(q + t, rest[0] + rest[1])) > 1e-5 for q, t in loc)
            if not moves:
                continue
            for path, vals, typ in (('rotation', [x for q, _ in loc for x in q], 'VEC4'),
                                    ('translation', [x for _, t in loc for x in t], 'VEC3')):
                samplers.append({'input': tacc, 'output': g.accessor(vals, FLOAT, typ, None),
                                 'interpolation': 'LINEAR'})
                channels.append({'sampler': len(samplers) - 1, 'target': {'node': jnode[i], 'path': path}})
        anims.append({'name': 'clip%02d_anim%d' % (ci, aniparse.MOCAP_BASE + ci), 'samplers': samplers,
                      'channels': channels})
    g.j.setdefault('animations', []).extend(anims)
    return root


def export_level_anim(level, out_dir, scale, only=None):
    """Every model of LEVEL that binds to one of the level's .ani files: OUT/anim/<model>_<ani>.gltf."""
    d = os.path.join('game', 'StrawData', level)
    rd = lambda ext: open(os.path.join(d, level + ext), 'rb').read()   # noqa: E731
    ins = insparse.parse_ins(rd('.ins'))
    hsm = hsmparse.parse_hsm(rd('.hsm'))
    names = mb2parse.parse_mb2(rd('.mb2'))['names']
    mat = matparse.parse_mat(rd('.mat'))
    anis = {s: aniparse.parse_ani(open(aniparse.find_ani(s), 'rb').read())
            for s in set(aniparse.LEVEL_FILES.get(level, {}).values())}
    out = os.path.join(out_dir, 'anim')
    os.makedirs(out, exist_ok=True)
    paths = []
    for mi, model in enumerate(ins['models']):
        obj = hsm['objects'][mi] if mi < len(hsm['objects']) else None
        if obj is None or obj['skip'] or (only is not None and mi not in only):
            continue
        stem = pick_ani(model, names, anis)
        if stem is None:
            continue
        top = names[model['nodes'][0]['id']] if model['nodes'] else ''
        label = 'model%d_%s' % (mi, top)
        g = Gltf()
        mats = Materials(g, mat, out, level)
        g.j['scenes'][0]['nodes'].append(export_animated(g, model, obj, names, anis[stem], mats, scale, label))
        path = os.path.join(out, '%s_%s.gltf' % (label, stem))
        g.save(path)
        print('%s: %s + %s: %d joints, %d clips, %.1f MB -> %s' % (
            level, label, stem, len(model['nodes']) + 1, len(anis[stem]['clips']), len(g.bin) / 1e6, path))
        paths.append(path)
    return paths


def export_level(level, out_dir, scale, world=True, models=True):
    d = os.path.join('game', 'StrawData', level)
    rd = lambda ext: open(os.path.join(d, level + ext), 'rb').read()   # noqa: E731
    os.makedirs(out_dir, exist_ok=True)
    g = Gltf()
    mat = matparse.parse_mat(rd('.mat'))
    mats = Materials(g, mat, out_dir, level)
    scene = g.j['scenes'][0]['nodes']
    if world:
        scene.append(export_world(g, stsparse.parse_sts(rd('.sts')), mats, scale))
    if models:
        ins = insparse.parse_ins(rd('.ins'))
        hsm = hsmparse.parse_hsm(rd('.hsm'))
        names = mb2parse.parse_mb2(rd('.mb2'))['names']
        scene.append(export_models(g, ins, hsm, names, mats, scale))
    path = os.path.join(out_dir, level + '.gltf')
    g.save(path)
    print('%s: %d meshes, %d nodes, %d materials, %.1f MB -> %s' % (
        level, len(g.j.get('meshes', [])), len(g.j['nodes']), len(g.j.get('materials', [])),
        len(g.bin) / 1e6, path))
    return path


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('levels', nargs='+')
    ap.add_argument('--out', default=DEFAULT_OUT)
    ap.add_argument('--scale', type=float, default=0.01)
    ap.add_argument('--no-world', action='store_true')
    ap.add_argument('--no-models', action='store_true')
    ap.add_argument('--anim', action='store_true',
                    help='instead: every model bound to a Mocap*.ani, skinned with all its clips, to OUT/LEVEL/anim/')
    ap.add_argument('--model', type=int, action='append', help='with --anim: only these model indices')
    a = ap.parse_args(argv[1:])
    levels = a.levels
    if levels == ['all']:
        levels = sorted(n for n in os.listdir(os.path.join('game', 'StrawData'))
                        if os.path.exists(os.path.join('game', 'StrawData', n, n + '.sts')))
    for lv in levels:
        if a.anim:
            export_level_anim(lv, os.path.join(a.out, lv), a.scale, a.model)
            continue
        export_level(lv, os.path.join(a.out, lv), a.scale, not a.no_world, not a.no_models)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
