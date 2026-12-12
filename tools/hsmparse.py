#!/usr/bin/env python3
"""Parser for the .hsm files (hardware-skinned meshes, one per .ins model) of
Strawberry Shortcake: The Sweet Dreams Game (Eko Software, 2007).

New in Strawberry (Woody Woodpecker has no .hsm). Loader addresses (Strawberry.exe, see docs/FORMAT_HSM.md):
  0x41e500  level geometry ctor: after the .ins, when Renderer+0x494 ("use .hsm") is set and <lvl>.hsm exists
  0x41eae0  file header (BML1) and the first object header
  0x41eea0  one object per .ins model (MSH1 or SKIP), checked against the model index ("Object ID is bad")
  0x41edc0 / 0x41ee50 / 0x41ec90 / 0x41ebc0 / 0x41ed10   stream type -> format, element size, buffer kind, slots

File order (all little-endian u32 unless noted; tags are the FourCCs read as u32, so 'BML1' is "1LMB" on disk):
  'BML1' 8, u32 nobjects, u32 exporter_version          (version 0x8f or 0x99; read, unused)
  nobjects x OBJECT, in model order, id = model index
  'EML1' u32 (0x0040ebbd in every file: the end tag is the last thing read)
  OBJECT = 'SKIP' 0, u32 id
         | 'MSH1' 28, u32 id, nvert, nvstream, ntri, nistream, npack, max_palette,
           (nvstream + nistream) x STREAM, npack x PACK
  STREAM = 'STR1' 16+n, u32 type, u32 not_native, u32 format, u32 components, n bytes
  PACK   = 'PCK1' 28+4k, u32 field4, material, first_vertex, nvertex, first_tri, ntri, k, k x u32 node

Use as a module:  parse_hsm(data) -> dict, validate(hsm, ins=None) -> list of problems
Use as a script:  python tools/hsmparse.py [file.hsm ...]   (no arguments: every game/StrawData/*/*.hsm, checked
                  against its .ins when tools/insparse.py can read it)
                  --dump FILE [MODEL]   print the packs of one file (or one model)
"""
import glob
import os
import struct
import sys

TAG_BML1 = 0x424d4c31   # begin
TAG_EML1 = 0x454d4c31   # end
TAG_MSH1 = 0x48534d31   # mesh
TAG_SKIP = 0x534b4950   # no mesh for this model
TAG_STR1 = 0x53545231   # stream
TAG_PCK1 = 0x50434b31   # pack (draw batch + bone palette)

# Stream types seen in the data, with the slot of the 0xa4-byte mesh object (model+0x6c) they go to.
STREAM_NAMES = {
    0x0001: "position",     # f32 x3, VB at +0x10, stride +0x14
    0x0004: "normal",       # f32 x3, +0x18 / +0x1c
    0x0010: "colour",       # u8 x4 (D3DCOLOR), +0x30 / +0x34
    0x0012: "uv",           # f32 x2, +0x44 / +0x48
    0x0020: "weights",      # f32 x4, +0x50 / +0x54
    0x0021: "bones",        # u8 x4 palette slots, D3DCOLOR order (bone 0 in byte 2), +0x58 / +0x5c
    0x1000: "triangles",    # u16 x3 per triangle, index buffer at +0x64 / +0x68
}

# 0x41ee50: element size of a format code.
FORMAT_SIZE = {1: 4, 2: 8, 3: 4, 4: 2, 5: 1, 6: 4, 7: 2, 8: 1, 9: 1}


def native_format(t):
    """0x41edc0: the format code the PC build expects for stream type t (0 = not loaded)."""
    if t == 0x21:
        return 5
    if t > 0x21:
        return 4 if t in (0x1000, 0x1001) else 3 if t in (0xf00, 0x1f00) else 0
    if 1 <= t <= 6 or t in (18, 32):
        return 1
    if t in (16, 17):
        return 5
    return 0


def buffer_kind(t):
    """0x41ec90: 0 = vertex buffer, 1 = index buffer (INDEX16), 2 = plain memory, -1 = skipped."""
    if t in (0xf00, 0x1f00):
        return 2
    if t in (0x1000, 0x1001):
        return 1
    if 1 <= t <= 6 or t in (16, 17, 18, 32, 33):
        return 0
    return -1


def tagname(t):
    return struct.pack('>I', t).decode('latin-1')


class Reader:
    def __init__(self, data):
        self.data = data
        self.pos = 0

    def u32s(self, n):
        if self.pos + 4 * n > len(self.data):
            raise EOFError('read past end of file at 0x%x (+%d)' % (self.pos, 4 * n))
        v = struct.unpack_from('<%dI' % n, self.data, self.pos)
        self.pos += 4 * n
        return list(v)

    def u32(self):
        return self.u32s(1)[0]

    def take(self, n):
        if self.pos + n > len(self.data):
            raise EOFError('read past end of file at 0x%x (+%d)' % (self.pos, n))
        b = self.data[self.pos:self.pos + n]
        self.pos += n
        return b


def _read_stream(r):
    tag, size = r.u32s(2)
    if tag != TAG_STR1:
        raise ValueError('expected STR1 at 0x%x, got %r' % (r.pos - 8, tagname(tag)))
    stype, not_native, fmt, comps = r.u32s(4)
    return {"type": stype, "not_native": not_native, "format": fmt, "components": comps,
            "offset": r.pos, "data": r.take(size - 16)}


def _read_pack(r):
    tag, size = r.u32s(2)
    if tag != TAG_PCK1:
        raise ValueError('expected PCK1 at 0x%x, got %r' % (r.pos - 8, tagname(tag)))
    field4, material, v0, nv, t0, nt, k = r.u32s(7)
    if size != 28 + 4 * k:
        raise ValueError('PCK1 size %d != 28 + 4 x %d' % (size, k))
    return {"field4": field4, "material": material, "first_vertex": v0, "nvertex": nv,
            "first_tri": t0, "ntri": nt, "palette": r.u32s(k)}


def parse_hsm(data):
    r = Reader(data)
    tag, size = r.u32s(2)
    if tag != TAG_BML1 or size != 8:
        raise ValueError('not a .hsm file (header %r, %d)' % (tagname(tag), size))
    nobj, version = r.u32s(2)
    objs = []
    while True:
        tag, size = r.u32s(2)
        if tag == TAG_EML1:
            end_size = size    # 0x0040ebbd in all 16 files, never read by the game
            break
        if tag == TAG_SKIP:
            if size != 0:
                raise ValueError('SKIP size %d' % size)
            objs.append({"id": r.u32(), "skip": True})
            continue
        if tag != TAG_MSH1 or size != 28:
            raise ValueError('expected MSH1/SKIP/EML1 at 0x%x, got %r %d' % (r.pos - 8, tagname(tag), size))
        oid, nvert, nvs, ntri, nis, npack, maxpal = r.u32s(7)
        streams = [_read_stream(r) for _ in range(nvs + nis)]
        packs = [_read_pack(r) for _ in range(npack)]
        objs.append({"id": oid, "skip": False, "nvert": nvert, "ntri": ntri, "nvstream": nvs, "nistream": nis,
                     "max_palette": maxpal, "streams": streams, "packs": packs})
    return {"nobjects": nobj, "version": version, "end_size": end_size, "objects": objs, "consumed": r.pos, "size": len(data)}


def stream(obj, stype):
    for s in obj["streams"]:
        if s["type"] == stype:
            return s
    return None


def stream_values(s):
    """The stream's elements as a flat tuple (floats, bytes or u16 by format)."""
    code = {1: 'f', 4: 'H', 5: 'B', 3: 'I'}[s["format"]]
    n = len(s["data"]) // FORMAT_SIZE[s["format"]]
    return struct.unpack('<%d%s' % (n, code), s["data"])


def vertex_bones(data, v):
    """Palette slots of vertex v: the 0x21 stream is D3DCOLOR-ordered (B, G, R, A), so bone k is byte (2,1,0,3)[k]."""
    b = data[4 * v:4 * v + 4]
    return (b[2], b[1], b[0], b[3])


def _winding(t):
    """(sorted vertex set, +1/-1 for the cyclic order of t relative to the sorted one)."""
    k = tuple(sorted(t))
    cyc = (t, (t[1], t[2], t[0]), (t[2], t[0], t[1]))
    return k, 1 if k in cyc else -1


def front_back_pairs(idx):
    """A doubled group: every triangle has its back face (same three vertices, opposite winding) in the same run.
    The order is not kept (the exporter reorders the triangles)."""
    count = {}
    for j in range(0, len(idx), 3):
        t = tuple(idx[j:j + 3])
        if len(set(t)) != 3:
            return False
        k, w = _winding(t)
        count[k] = count.get(k, 0) + w
    return all(v == 0 for v in count.values())


def merged_runs(obj):
    """Consecutive packs with the same (field4, material) joined: one run per .ins UV group."""
    runs = []
    for p in obj["packs"]:
        if runs and runs[-1]["field4"] == p["field4"] and runs[-1]["material"] == p["material"]:
            runs[-1]["ntri"] += p["ntri"]
        else:
            runs.append({"field4": p["field4"], "material": p["material"], "first_tri": p["first_tri"],
                         "ntri": p["ntri"]})
    return runs


def validate(hsm, ins=None):
    """Every check of docs/FORMAT_HSM.md §6. Returns a list of problems (empty = all pass)."""
    bad = []
    if hsm["consumed"] != hsm["size"]:
        bad.append('stopped at 0x%x of 0x%x' % (hsm["consumed"], hsm["size"]))
    objs = hsm["objects"]
    if len(objs) != hsm["nobjects"]:
        bad.append('%d objects, header says %d' % (len(objs), hsm["nobjects"]))
    if [o["id"] for o in objs] != list(range(len(objs))):
        bad.append('object ids are not 0..n-1')
    models = ins["models"] if ins else None
    if models is not None and len(models) != hsm["nobjects"]:
        bad.append('%d objects, .ins has %d models' % (hsm["nobjects"], len(models)))
    for o in objs:
        if o["skip"]:
            continue
        where = 'object %d' % o["id"]
        nv, nt = o["nvert"], o["ntri"]
        # streams: native format, size = element size x components x count
        for s in o["streams"]:
            want = native_format(s["type"])
            if s["not_native"] or s["format"] != want or buffer_kind(s["type"]) < 0:
                bad.append('%s: stream 0x%x not loaded (flag %d, format %d, want %d)' %
                           (where, s["type"], s["not_native"], s["format"], want))
                continue
            count = nv if s["type"] < 0x1000 else nt
            if len(s["data"]) != FORMAT_SIZE[want] * s["components"] * count:
                bad.append('%s: stream 0x%x is %d bytes' % (where, s["type"], len(s["data"])))
        if sum(s["type"] < 0x1000 for s in o["streams"]) != o["nvstream"]:
            bad.append('%s: vertex stream count' % where)
        if sorted(s["type"] for s in o["streams"]) != sorted(STREAM_NAMES):
            bad.append('%s: stream set %s' % (where, [hex(s["type"]) for s in o["streams"]]))
            continue
        # packs: contiguous, cover every vertex and triangle; palette within max_palette (<= 16)
        v = t = 0
        for p in o["packs"]:
            if p["first_vertex"] != v or p["first_tri"] != t:
                bad.append('%s: packs not contiguous' % where)
                break
            v += p["nvertex"]
            t += p["ntri"]
            if not 1 <= len(p["palette"]) <= o["max_palette"] <= 16:
                bad.append('%s: palette size %d (max %d)' % (where, len(p["palette"]), o["max_palette"]))
        if (v, t) != (nv, nt):
            bad.append('%s: packs cover %d/%d, object has %d/%d' % (where, v, t, nv, nt))
        idx = stream_values(stream(o, 0x1000))
        wts = stream_values(stream(o, 0x20))
        bones = stream(o, 0x21)["data"]
        for p in o["packs"]:
            lo, hi = p["first_vertex"], p["first_vertex"] + p["nvertex"]
            tri = idx[3 * p["first_tri"]:3 * (p["first_tri"] + p["ntri"])]
            if any(not lo <= x < hi for x in tri):
                bad.append('%s: index outside its pack\'s vertex range' % where)
                break
            npal = len(p["palette"])
            for vv in range(lo, hi):
                w = wts[4 * vv:4 * vv + 4]
                if abs(sum(w) - 1.0) > 1e-3:
                    bad.append('%s: vertex %d weights sum to %f' % (where, vv, sum(w)))
                    break
                b = vertex_bones(bones, vv)
                if any(x >= npal for x in b) or any(x for x, y in zip(b, w) if y == 0):
                    bad.append('%s: vertex %d bones %s weights %s, palette %d' % (where, vv, b, w, npal))
                    break
        if models is None:
            continue
        m = models[o["id"]]
        if any(x >= m["nnodes_total"] for p in o["packs"] for x in p["palette"]):
            bad.append('%s: palette node out of range (%d nodes)' % (where, m["nnodes_total"]))
        # runs = the model's UV groups in order (kept ones too); a run has the group's triangles, or twice as many
        # each triangle also as its back face (same vertices, opposite winding; the order is not kept)
        runs = merged_runs(o)
        groups = m["uv_groups"]
        if [(r["field4"], r["material"]) for r in runs] != [(g["field4"], g["material"]) for g in groups]:
            bad.append('%s: packs do not follow the .ins UV groups' % where)
            continue
        for r_, g in zip(runs, groups):
            n = len(g["tris"])
            if r_["ntri"] == 2 * n:
                tri = idx[3 * r_["first_tri"]:3 * (r_["first_tri"] + r_["ntri"])]
                if not front_back_pairs(tri):
                    bad.append('%s: doubled group material %d is not front/back pairs' % (where, g["material"]))
            elif r_["ntri"] != n:
                bad.append('%s: group material %d has %d triangles, pack run %d' %
                           (where, g["material"], n, r_["ntri"]))
    return bad


def stats(hsm, ins=None):
    objs = [o for o in hsm["objects"] if not o["skip"]]
    s = {"meshes": len(objs), "skips": len(hsm["objects"]) - len(objs),
         "verts": sum(o["nvert"] for o in objs), "tris": sum(o["ntri"] for o in objs),
         "packs": sum(len(o["packs"]) for o in objs), "doubled": 0}
    if ins:
        for o in objs:
            for r_, g in zip(merged_runs(o), ins["models"][o["id"]]["uv_groups"]):
                s["doubled"] += r_["ntri"] == 2 * len(g["tris"]) != 0
    return s


def default_files():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'game', 'StrawData')
    return sorted(glob.glob(os.path.join(root, '*', '*.hsm')))


def load_ins(path):
    ins_path = path[:-4] + '.ins'
    if not os.path.exists(ins_path):
        return None
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from insparse import parse_ins
    with open(ins_path, 'rb') as f:
        return parse_ins(f.read())


def dump(path, model=None):
    with open(path, 'rb') as f:
        hsm = parse_hsm(f.read())
    print('%s: %d objects, exporter version 0x%x' % (os.path.basename(path), hsm["nobjects"], hsm["version"]))
    for o in hsm["objects"]:
        if model is not None and o["id"] != model:
            continue
        if o["skip"]:
            print('  %3d  SKIP' % o["id"])
            continue
        print('  %3d  %5d vertices %5d triangles %2d packs (palette max %d)' %
              (o["id"], o["nvert"], o["ntri"], len(o["packs"]), o["max_palette"]))
        if model is not None:
            for s in o["streams"]:
                print('       stream 0x%04x %-9s format %d x%d  %d bytes at 0x%x' %
                      (s["type"], STREAM_NAMES.get(s["type"], '?'), s["format"], s["components"],
                       len(s["data"]), s["offset"]))
        for p in o["packs"]:
            print('       mat %4d f4 %-10s v %5d+%-5d t %5d+%-5d nodes %s' %
                  (p["material"], hex(p["field4"]), p["first_vertex"], p["nvertex"], p["first_tri"], p["ntri"],
                   p["palette"]))


def main(argv):
    if argv[:1] == ['--dump']:
        dump(argv[1], int(argv[2]) if len(argv) > 2 else None)
        return 0
    files = argv or default_files()
    if not files:
        print('no .hsm files (install the game into game/ first, see docs/BUILDING.md)')
        return 1
    failed = 0
    for path in files:
        name = os.path.splitext(os.path.basename(path))[0]
        with open(path, 'rb') as f:
            data = f.read()
        try:
            hsm = parse_hsm(data)
            ins = load_ins(path)
            bad = validate(hsm, ins)
        except (ValueError, EOFError) as e:
            print('%-8s FAIL %s' % (name, e))
            failed += 1
            continue
        s = stats(hsm, ins)
        print('%-8s %s objects=%3d meshes=%3d skip=%2d packs=%4d verts=%6d tris=%6d doubled=%2d ver=0x%x%s' %
              ('FAIL' if bad else 'ok  ', name, hsm["nobjects"], s["meshes"], s["skips"], s["packs"], s["verts"],
               s["tris"], s["doubled"], hsm["version"], '' if ins else ' (no .ins)'))
        for b in bad[:10]:
            print('         ' + b)
        failed += bool(bad)
    print('%d/%d files byte-exact and every check passes' % (len(files) - failed, len(files)))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
