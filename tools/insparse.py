#!/usr/bin/env python3
"""Parser for the .ins files (level models and instances) of
Strawberry Shortcake: The Sweet Dreams Game (Eko Software, 2007).

Ported from WoodyRE's tools/insparse.py (Woody Woodpecker, 2001, same engine family) and changed where
Strawberry.exe's loader differs. Loader addresses (Strawberry.exe, see docs/FORMAT_INS.md):
  0x41e500  level geometry ctor: opens <lvl>.mb2, <lvl>.ins (-> 0x41c700), <lvl>.hsm, <lvl>.col
  0x41c700  LoadIns(stream, hsmPath): models, nodes, points, polygons, UV triangles, instances, cameras
  0x41c610  trajectory reader
  0x43f8e0  rotation frame {t, qx, qy, qz, qw} -> 12-byte runtime frame
  0x41eae0 / 0x41eea0  .hsm reader, run after the .ins when the .hsm option is on

Use as a module:  parse_ins(data: bytes) -> dict
Use as a script:  python tools/insparse.py [file.ins ...]
                  (no arguments: checks every game/StrawData/*/*.ins, byte-exact to EOF)
                  --nodes FILE   prints the per-node fields (the ones Woody has not got, too)

No dependencies outside the standard library.
"""
import glob
import os
import struct
import sys

# Low byte of the node flag word (N+0). Each value maps 1:1 onto one node list in the model header.
NODE_MESH = 0x00        # mesh node                         -> list S+0x2c/0x30
NODE_PRESS = 0x01       # collision ("press") node          -> list S+0x58 (max 63 points, 16 per face)
NODE_BBOX = 0x02        # bounding-box node                 -> S+0x20
NODE_HULL = 0x04        # mesh node with a hull index list  -> list S+0x34/0x38
NODE_VOLUME = 0x08      # trigger volume (convex)           -> list S+0x44/0x48
NODE_HELPER = 0x10      # renderer helper (2 scales + mode) -> list S+0x3c/0x40
NODE_MARKER = 0x20      # marker / attachment point         -> list S+0x4c/0x50
NODE_LIGHT = 0x40       # light                             -> list S+0x24/0x28, copied per instance
NODE_DUMMY = 0x80       # dummy / group node
NODE_NONMESH_MASK = 0x70

# Event record sizes in dwords, from WoodyRE (0x43a7b0 there). Strawberry's are not checked yet: unknown types stop
# the event decode for that track and keep the bytes raw.
EVENT_SIZES = {3: 15, 4: 9, 5: 6}

POS_FRAME_DWORDS = 4    # {f32 t, x, y, z}
ROT_FRAME_DWORDS = 5    # {f32 t, qx, qy, qz, qw}; the loader packs each into 12 bytes (0x43f8e0)
UV_TRI_BYTES = 36       # {u32 i0, i1, i2; 6 x f32 uv}


class Reader:
    __slots__ = ("data", "pos")

    def __init__(self, data, pos=0):
        self.data = data
        self.pos = pos

    def _need(self, n):
        if self.pos + n > len(self.data):
            raise EOFError("read past end of file at 0x%x (+%d)" % (self.pos, n))

    def u32(self):
        self._need(4)
        (v,) = struct.unpack_from("<I", self.data, self.pos)
        self.pos += 4
        return v

    def i32(self):
        self._need(4)
        (v,) = struct.unpack_from("<i", self.data, self.pos)
        self.pos += 4
        return v

    def f32(self):
        self._need(4)
        (v,) = struct.unpack_from("<f", self.data, self.pos)
        self.pos += 4
        return v

    def fs(self, n):
        self._need(4 * n)
        v = struct.unpack_from("<%df" % n, self.data, self.pos)
        self.pos += 4 * n
        return v

    def vec3(self):
        return self.fs(3)

    def u32s(self, n):
        self._need(4 * n)
        v = list(struct.unpack_from("<%dI" % n, self.data, self.pos))
        self.pos += 4 * n
        return v

    def raw(self, n):
        self._need(n)
        v = self.data[self.pos:self.pos + n]
        self.pos += n
        return v


def _f(u):
    return struct.unpack("<f", struct.pack("<I", u))[0]


def _read_anims(r, nanims):
    """Animation table (S+0xc): nanims x {u32 nframes, u32 duration in 1/4096 s}."""
    out = []
    for _ in range(nanims):
        nframes = r.u32()
        dur = r.u32()
        out.append({"nframes": nframes, "duration_4096": dur, "duration_s": dur / 4096.0})
    return out


def _read_track_refs(r, nanims):
    """Per animation, a reference into the track pool: {u32 offset, u32 count}."""
    return [(r.u32(), r.u32()) for _ in range(nanims)]


def _decode_pos(pool, refs):
    out = []
    for off, cnt in refs:
        out.append([struct.unpack_from("<4f", pool, (off + i * POS_FRAME_DWORDS) * 4) for i in range(cnt)])
    return out


def _decode_rot(pool, base, refs):
    out = []
    for off, cnt in refs:
        out.append([struct.unpack_from("<5f", pool, (base + off + i * ROT_FRAME_DWORDS) * 4) for i in range(cnt)])
    return out


def _decode_events(pool, base, refs):
    out = []
    for off, cnt in refs:
        recs = []
        p = (base + off) * 4
        for _ in range(cnt):
            kind = struct.unpack_from("<I", pool, p)[0]
            size = EVENT_SIZES.get(kind)
            if size is None:
                recs.append({"type": kind, "time": None, "raw": pool[p:]})
                break
            words = struct.unpack_from("<%dI" % size, pool, p)
            recs.append({"type": kind, "time": _f(words[1]), "raw": words})
            p += size * 4
        out.append(recs)
    return out


def _read_trajectory(r):
    """0x41c610: None when the point count is 0. Point = {u32 unk, f32 x, y, z}, then u32 closed."""
    npts = r.u32()
    if npts == 0:
        return None
    pts = []
    for _ in range(npts):
        unk = r.u32()
        pts.append({"unk": unk, "pos": r.vec3()})
    return {"points": pts, "closed": r.u32()}


def _read_node(r, nanims):
    """One node record (engine node 0x90 bytes, array at S+0x60)."""
    n = {}
    n["id"] = r.u32()                               # N+0x24 (new in Strawberry)
    n["flags"] = flags = r.u32()                    # N+0
    n["kind"] = flags & 0xff
    n["type_code"] = (flags >> 8) & 0xff
    n["sub_index"] = flags >> 16
    n["head"] = r.u32s(4)                           # N+4..0x10 (new: 16 bytes; N+0x14..0x20 zeroed)
    n["light"] = None
    n["helper"] = None
    n["npolys"] = 0
    if flags & NODE_MARKER:
        n["marker_value"] = _f(r.u32())             # N+0x34, read like npolys (no polygons follow)
    elif flags & NODE_LIGHT:
        intensity = r.f32()                         # engine: x const 0x4bb288
        color = r.u32()                             # 0x00RRGGBB
        extra = r.u32()
        n["light"] = {"intensity": intensity, "color": color,
                      "rgb": ((color >> 16) & 0xff, (color >> 8) & 0xff, color & 0xff), "extra": extra}
    elif flags & NODE_HELPER:
        v_3c = r.f32()                              # N+0x3c (stored as 1/x)
        v_38 = r.f32()                              # N+0x38 (stored as 1/x)
        mode = r.u32()                              # N+0x34
        n["helper"] = {"scale_3c": v_3c, "scale_38": v_38, "mode": mode}
    else:
        n["npolys"] = r.u32()                       # N+0x34
    n["npoints"] = r.u32()                          # N+0x44
    n["pivot"] = r.vec3()                           # loader subtracts it from the node's points
    n["tail"] = r.u32s(3)                           # N+0x50..0x58 (new: 3 dwords)
    a, b, c = r.u32(), r.u32(), r.u32()
    n["track_sizes"] = (a, b, c)                    # a, b in dwords; c in bytes
    n["pos_tracks"] = n["rot_tracks"] = n["event_tracks"] = None
    if a + b + c:
        if b % ROT_FRAME_DWORDS:
            raise ValueError("rotation pool size %d is not a multiple of 5" % b)
        pool = r.raw((a + b + c // 4) * 4)          # N+0x7c (rotations packed to 12 B at load)
        if a:
            n["pos_tracks"] = _decode_pos(pool, _read_track_refs(r, nanims))         # N+0x70
        if b:
            n["rot_tracks"] = _decode_rot(pool, a, _read_track_refs(r, nanims))      # N+0x74
        if c:
            n["event_tracks"] = _decode_events(pool, a + b, _read_track_refs(r, nanims))  # N+0x78
    n["first_child"] = r.i32()                      # N+0x80 (1-based, -1 = none)
    n["next_sibling"] = r.i32()                     # N+0x84
    n["parent"] = -1
    n["polys"] = []
    n["point_base"] = 0
    n["hull_list"] = None
    return n


def _read_model(r):
    m = {}
    nnodes_total = r.u32()             # B: nodes including the root (root = node 0, not stored)
    nanims = r.u32()                   # S+8
    m["nnodes_total"] = nnodes_total
    m["nanims"] = nanims
    m["npolys_hdr"] = r.u32()          # S+0x10
    m["npoints_hdr"] = r.u32()         # S+0x18 (the largest of the level is kept in 0x4efd84)
    m["anims"] = _read_anims(r, nanims)
    m["first_top_node"] = r.u32()      # S+0x68
    m["bbox_node"] = r.u32()           # S+0x20 (B when there is none)
    m["marker_nodes"] = r.u32s(r.u32())   # S+0x4c/0x50
    m["light_nodes"] = r.u32s(r.u32())    # S+0x24/0x28
    m["volume_nodes"] = r.u32s(r.u32())   # S+0x44/0x48
    m["hull_nodes"] = r.u32s(r.u32())     # S+0x34/0x38
    m["helper_nodes"] = r.u32s(r.u32())   # S+0x3c/0x40
    npress = r.u32()                   # S+0x54
    m["ncollision_ids"] = r.u32()      # S+0x5c
    m["press_nodes"] = r.u32s(npress)  # S+0x58
    m["mesh_nodes"] = r.u32s(r.u32())  # S+0x2c/0x30

    nodes = [_read_node(r, nanims) for _ in range(nnodes_total - 1)]
    m["nodes"] = nodes

    # Extra index lists ("optimisation/shadow mesh" in the loader's error): one per hull node, plus one if the model
    # has mesh, hull or press nodes. Each: u32 node (1-based), u32 count, count x u32.
    nextra = len(m["hull_nodes"]) + (1 if (m["hull_nodes"] or m["mesh_nodes"] or m["press_nodes"]) else 0)
    hulls = []
    for _ in range(nextra):
        idx = r.u32()
        vals = r.u32s(r.u32())
        if not (1 <= idx <= len(nodes)):
            raise ValueError("hull-list node index %d out of range" % idx)
        nodes[idx - 1]["hull_list"] = vals
        hulls.append((idx, vals))
    m["hull_lists"] = hulls

    npoints = r.u32()                  # S+0x18, points 0x24 bytes each in the engine (S+0x1c)
    m["npoints"] = npoints
    pos = [r.vec3() for _ in range(npoints)]
    nrm = [r.vec3() for _ in range(npoints)]   # normalised by the loader
    col = [r.vec3() for _ in range(npoints)]
    m["points"] = [{"pos": pos[i], "normal": nrm[i], "color": col[i]} for i in range(npoints)]

    m["npolys_total"] = r.u32()
    m["nindices_total"] = r.u32()
    point_base = sum_polys = sum_idx = 0
    for j, n in enumerate(nodes):
        n["point_base"] = point_base
        if not (n["flags"] & NODE_NONMESH_MASK):
            polys = []
            for _ in range(n["npolys"]):
                mat = r.u32()
                pflags = r.u32()
                nverts = r.u32()
                polys.append({"material": mat, "flags": pflags, "indices": r.u32s(nverts)})
                sum_idx += nverts
            n["polys"] = polys
            sum_polys += n["npolys"]
        point_base += n["npoints"]
        c = n["first_child"]
        while c != -1:
            if not (1 <= c <= len(nodes)):
                raise ValueError("child index %d out of range" % c)
            nodes[c - 1]["parent"] = j + 1
            c = nodes[c - 1]["next_sibling"]
    if point_base != npoints:
        raise ValueError("sum of node points %d != npoints %d" % (point_base, npoints))
    if (sum_polys, sum_idx) != (m["npolys_total"], m["nindices_total"]):
        raise ValueError("polygon totals %d/%d vs %d/%d" % (sum_polys, sum_idx, m["npolys_total"],
                                                             m["nindices_total"]))
    if m["npolys_hdr"] != m["npolys_total"] or m["npoints_hdr"] != npoints:
        raise ValueError("header counts mismatch")

    # UV triangle groups (replaces Woody's 16-byte triangle list). Header: groups, triangles, and the same two
    # counts for the subset kept when the .hsm option is on (group field +8 != 0). 36 bytes per triangle on disk
    # whichever branch the loader takes.
    ngroups, ntris, nkept_groups, nkept_tris = r.u32s(4)
    groups = []
    for _ in range(ngroups):
        mat, g4, keep, cnt = r.u32s(4)
        tris = []
        for _ in range(cnt):
            i0, i1, i2 = r.u32s(3)
            tris.append({"indices": (i0, i1, i2), "uv": r.fs(6)})
        groups.append({"material": mat, "field4": g4, "keep": keep, "tris": tris})
    if sum(len(g["tris"]) for g in groups) != ntris:
        raise ValueError("UV triangle total mismatch")
    kept = [g for g in groups if g["keep"]]
    if (len(kept), sum(len(g["tris"]) for g in kept)) != (nkept_groups, nkept_tris):
        raise ValueError("kept UV group totals mismatch: %d/%d vs %d/%d" % (
            len(kept), sum(len(g["tris"]) for g in kept), nkept_groups, nkept_tris))
    m["uv_groups"] = groups
    m["uv_kept"] = (nkept_groups, nkept_tris)

    ninst = r.u32()                    # S+0
    nvol = len(m["volume_nodes"])
    per_inst_ids = m["ncollision_ids"] + nvol
    insts = []
    for _ in range(ninst):
        inst = {"unk0": r.u32(), "trajectory": _read_trajectory(r)}   # inst+0x8c
        inst["position"] = r.vec3()                                   # inst+0xc
        inst["quat"] = r.fs(4)                                        # negated, -> 3x3 at inst+0x34
        inst["scale"] = r.fs(3)                                       # inst+0x58..0x60
        raw_id = r.u32()
        inst["id"] = raw_id & 0x0fffffff                              # inst+4
        inst["id_hi"] = raw_id >> 28                                  # inst+0xe8 (new: top nibble)
        inst["index"] = raw_id & 0xffffff
        inst["type_tag"] = (raw_id >> 24) & 0xf
        ids = r.u32s(per_inst_ids) if per_inst_ids else []           # inst+0x84
        inst["volume_ids"] = ids[:nvol]
        inst["collision_ids"] = ids[nvol:]
        insts.append(inst)
    m["instances"] = insts
    return m


def parse_ins(data: bytes) -> dict:
    r = Reader(data)
    out = {"nslots": r.u32()}          # -> 0x414a70 (object table size)
    nmodels = r.u32()
    out["models"] = [_read_model(r) for _ in range(nmodels)]
    cams = []
    for _ in range(r.u32()):
        cam = {"position": r.vec3()}
        cam["id"] = r.u32()
        cam["index"] = cam["id"] & 0xffffff
        cam["type_tag"] = cam["id"] >> 24
        cam["trajectory"] = _read_trajectory(r)  # read and dropped ("Polyligne non utilisee sur Camera")
        cams.append(cam)
    out["cameras"] = cams
    out["trailer"] = r.u32()           # read by 0x41e408, unused
    out["consumed"] = r.pos
    out["size"] = len(data)
    return out


def summary(name, p):
    models = p["models"]
    nodes = [n for m in models for n in m["nodes"]]
    ninst = sum(len(m["instances"]) for m in models)
    kinds = {}
    for n in nodes:
        kinds[n["kind"]] = kinds.get(n["kind"], 0) + 1
    nanims = sum(m["nanims"] for m in models)
    nframes = sum(len(f) for n in nodes for t in (n["pos_tracks"], n["rot_tracks"]) if t for f in t)
    nevents = sum(len(e) for n in nodes if n["event_tracks"] for e in n["event_tracks"])
    nvol = sum(len(i["volume_ids"]) for m in models for i in m["instances"])
    ncol = sum(len(i["collision_ids"]) for m in models for i in m["instances"])
    npts = sum(m["npoints"] for m in models)
    npoly = sum(m["npolys_total"] for m in models)
    ntris = sum(len(g["tris"]) for m in models for g in m["uv_groups"])
    kstr = " ".join("%02x:%d" % (k, v) for k, v in sorted(kinds.items()))
    return ("%-8s slots=%4d models=%3d inst=%4d cams=%2d nodes=%5d [%s] anims=%4d keyframes=%6d events=%5d "
            "points=%6d polys=%5d uvtris=%5d volumes=%3d collisions=%3d" %
            (name, p["nslots"], len(models), ninst, len(p["cameras"]), len(nodes), kstr, nanims, nframes, nevents,
             npts, npoly, ntris, nvol, ncol))


def default_files():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "game", "StrawData")
    return sorted(glob.glob(os.path.join(root, "*", "*.ins")))


def dump_nodes(path):
    p = parse_ins(open(path, "rb").read())
    for mi, m in enumerate(p["models"]):
        print("model %d: %d nodes, %d anims, %d instances" % (mi, len(m["nodes"]), m["nanims"],
                                                               len(m["instances"])))
        for k, n in enumerate(m["nodes"], 1):
            print("  %3d id=%08x flags=%08x head=%s tail=%s npts=%d npolys=%d parent=%d" % (
                k, n["id"], n["flags"], " ".join("%08x" % v for v in n["head"]),
                " ".join("%08x" % v for v in n["tail"]), n["npoints"], n["npolys"], n["parent"]))


def main(argv):
    if argv[1:2] == ["--nodes"]:
        dump_nodes(argv[2])
        return 0
    files = argv[1:] or default_files()
    ok = True
    for f in files:
        name = os.path.splitext(os.path.basename(f))[0]
        try:
            p = parse_ins(open(f, "rb").read())
        except Exception as e:  # noqa: BLE001
            ok = False
            print("%-8s FAILED: %s" % (name, e))
            continue
        if p["consumed"] != p["size"]:
            ok = False
            print("%-8s FAILED: consumed %d of %d bytes" % (name, p["consumed"], p["size"]))
            continue
        print(summary(name, p))
    print("ALL OK (%d files, every byte consumed)" % len(files) if ok else "ERRORS")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
