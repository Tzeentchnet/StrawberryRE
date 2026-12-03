#!/usr/bin/env python3
"""Export a Strawberry Shortcake level (Eko Software, 2007) to glTF 2.0 for visual checks in Blender.

Uses the format parsers in tools/: the world from the .sts (docs/FORMAT_STS.md), the models from the .hsm
(docs/FORMAT_HSM.md) placed at their .ins instances (docs/FORMAT_INS.md §3), textures from the .mat
(docs/FORMAT_MAT.md, layer 0 frame 0 of each material) and node names from the .mb2.

Never write the output into the repository: it is game data. Default output folder: e:/tests/strawberry/<LEVEL>/.

Conversions (open points; the Blender check is how they get confirmed):
  - D3D left-handed, y up -> glTF right-handed, y up: z is negated and every triangle's winding is reversed;
  - units: the file units are taken as centimetres (scale 0.01 to metres, --scale to change);
  - instance rotation: the file quaternion (x, y, z, w) is applied as is (the engine negates x, y, z and builds a
    row-vector matrix, which is the same rotation), then mirrored with z: (-x, -y, z, w);
  - .hsm vertices are taken as being in model space in the bind pose (no skinning is applied).

Use:  python tools/export_gltf.py LEVEL [LEVEL ...] [--out DIR] [--no-models] [--no-world] [--scale S]
      LEVEL = a folder name under game/StrawData (Garden, Level_01, ...) or all
Writes DIR/<LEVEL>.gltf + DIR/<LEVEL>.bin + DIR/tex/*.png.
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
import hsmparse   # noqa: E402
import insparse   # noqa: E402
import matparse   # noqa: E402
import mb2parse   # noqa: E402
import stsparse   # noqa: E402

DEFAULT_OUT = 'e:/tests/strawberry'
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
        self.j['bufferViews'].append({'buffer': 0, 'byteOffset': len(self.bin), 'byteLength': len(data),
                                      'target': target})
        self.bin += data
        return len(self.j['bufferViews']) - 1

    def accessor(self, values, ctype, atype, target, normalized=False, minmax=False):
        ncomp = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}[atype]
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
        """pos: flat floats (already converted), tris: flat indices (already rewound), colour: flat RGBA bytes."""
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
            pos = [v for (x, y, z) in sub['pos'] for v in (x * scale, y * scale, -z * scale)]
            uv = [v for t in sub['uv'] for v in t]
            col = [b for c in sub['colour'] for b in d3d_rgba(stsparse.d3dcolor(c))]
            tris = [i for s in sub['strips'] for (a, b, c) in stsparse.triangles(s) for i in (a, c, b)]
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
    pos = [P[i] * scale * (-1 if i % 3 == 2 else 1) for i in range(len(P))]
    nrm = [N[i] * (-1 if i % 3 == 2 else 1) for i in range(len(N))]
    col = bytearray(len(C))     # D3DCOLOR in memory is B, G, R, A
    col[0::4], col[1::4], col[2::4], col[3::4] = C[2::4], C[1::4], C[0::4], C[3::4]
    by_mat = {}
    for p in obj['packs']:
        t = T[3 * p['first_tri']:3 * (p['first_tri'] + p['ntri'])]
        lst = by_mat.setdefault(p['material'], [])
        for k in range(0, len(t), 3):
            lst += (t[k], t[k + 2], t[k + 1])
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
                translation=[x * scale, y * scale, -z * scale],
                rotation=[-qx / n, -qy / n, qz / n, qw / n],
                scale=list(inst['scale']), extras={'slot': inst['index']}))
    return root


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
    a = ap.parse_args(argv[1:])
    levels = a.levels
    if levels == ['all']:
        levels = sorted(n for n in os.listdir(os.path.join('game', 'StrawData'))
                        if os.path.exists(os.path.join('game', 'StrawData', n, n + '.sts')))
    for lv in levels:
        export_level(lv, os.path.join(a.out, lv), a.scale, not a.no_world, not a.no_models)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
