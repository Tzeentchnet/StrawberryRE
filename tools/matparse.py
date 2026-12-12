#!/usr/bin/env python3
"""Parser for the .mat files (materials + textures) of Strawberry Shortcake: The Sweet Dreams Game (Eko Software, 2007).

Takes the place of Woody Woodpecker's .tex (WoodyRE docs/FORMAT_TEX_COL_VIS_LIT.md §1), with a new chunked layout.
Loader addresses (Strawberry.exe, see docs/FORMAT_MAT.md):
  0x431e00  material library ctor: reads <lvl>.mat (the extension is the pointer at 0x4cb348), sets 0x50c584
  0x4323b0  one texture frame into a D3D9 A8R8G8B8 MANAGED texture (format 5 = palette + indices, 4 = ARGB32)
  0x4322b0  post-pass: animated materials (+0x2c & 0x100) get a clock slot from the table at 0x50c418
  0x431a80  frame of an animated material at the current time (6 modes)

File order (all little-endian u32; chunk tags are ASCII on disk and the size does not count the 8-byte header):
  'MATF' 8, u32 nmat, u32 ntex
  nmat x MATERIAL
  MATERIAL = 'MAT ' size, u32 zero, u32 nlayers, nlayers x u32 nframes,
             u32 mode (+4), u32 flags (+0x2c), u32 tag (+0x18),
             u32[4] a (+0x08), u32[4] b (+0x30), u32[4] c (+0x1c),       (offsets in the 0x40-byte engine record)
             sum(nframes) x FRAME, layer by layer
  FRAME    = 'TEX ' size, u32 width, u32 height, u32 format, pixels
  pixels   = format 5: 256 x u32 palette (B,G,R,A bytes = D3DCOLOR) + width*height u8 indices
             format 4: width*height x u32 D3DCOLOR
             (other formats: 2 bytes a pixel, read and dropped)
             then, when flags & 0x10, the smaller levels down to 8x8 (read and dropped: the engine makes its own)

Use as a module:  parse_mat(data) -> dict, validate(mat, ins=None) -> list of problems, frame_argb(frame) -> bytes
Use as a script:  python tools/matparse.py [file.mat ...]   (no arguments: every game/StrawData/*/*.mat, with the
                  .ins / .hsm material ids checked against it when tools/insparse.py and tools/hsmparse.py can read them)
                  --dump FILE              one line per material
                  --png FILE MAT [FRAME] OUT.png   write one texture frame as a PNG (RGBA)
"""
import glob
import os
import struct
import sys
import zlib

# Material mode (+4). The low nibble is the blend mode both renderers read; 0x100/0x200 are special materials.
MODE_NAMES = {
    0: "opaque",
    1: "additive",       # ONE/ONE, drawn after the opaque pass, sorted by layer (+8)
    2: "blend",          # SRCALPHA/INVSRCALPHA, same pass
    3: "alphatest",      # opaque pass with D3DRS_ALPHATESTENABLE
    0x100: "backdrop",   # not drawn by the mesh passes; kept in 0x50c574 (when >1 frame) and drawn by 0x40a5c0
    0x200: "special",    # one per level (12 levels); reader not found yet
}

# Flags (+0x2c).
FLAG_MIPS = 0x10        # stored mip levels follow each frame (0x4323b0); not in the data
FLAG_TWOSIDED = 0x08    # the exporter doubled the faces into the .hsm (FORMAT_HSM.md §5): never read by the exe
FLAG_ANIMATED = 0x100   # frames animated by clock slot b[0], mode b[1], duration b[2] (0x4322b0 / 0x431a80)

NO_MATERIAL = 0x80000000   # a .ins/.hsm material id with bit 31 set has no material (0x41d935); 0xFFFFFFFF in the data

# Animation modes of 0x431a80 (b[1]); t = time since the slot started, d = duration, n = frames.
ANIM_MODES = {
    1: "once",              # frame t/d*n, then the last frame
    2: "once reversed",     # (1 - t/d)*n, then frame 0
    3: "once ping-pong",    # k = t/d*(2n-1); k < n ? k : 2n-1-k, then frame 0
    4: "loop",
    5: "loop reversed",
    6: "loop ping-pong",
}

TAG_NAMES = {0x400: "layered backdrop", 3000: "mouth", 3001: "eye", 3002: "eye"}   # 0x433430, face ctl 0x47c410


class Reader:
    def __init__(self, data):
        self.d = data
        self.o = 0

    def u32(self):
        if self.o + 4 > len(self.d):
            raise EOFError('read past EOF at 0x%x' % self.o)
        v = struct.unpack_from('<I', self.d, self.o)[0]
        self.o += 4
        return v

    def u32s(self, n):
        if self.o + 4 * n > len(self.d):
            raise EOFError('read past EOF at 0x%x' % self.o)
        v = list(struct.unpack_from('<%dI' % n, self.d, self.o))
        self.o += 4 * n
        return v

    def tag(self, want):
        t = self.d[self.o:self.o + 4]
        if t != want:
            raise ValueError('expected %r at 0x%x, found %r' % (want, self.o, t))
        self.o += 4
        return self.u32()

    def take(self, n):
        if self.o + n > len(self.d):
            raise EOFError('read past EOF at 0x%x' % self.o)
        b = self.d[self.o:self.o + n]
        self.o += n
        return b


def mip_tail(w, h, bpp):
    """0x4323b0 with flags & 0x10: the levels below the first, read while the previous width is above 8."""
    n = 0
    while w > 8:
        w //= 2
        h //= 2
        n += w * h * bpp
    return n


def _read_frame(r, flags):
    size = r.tag(b'TEX ')
    start = r.o
    w, h, fmt = r.u32s(3)
    bpp = 1 if fmt == 5 else 4 if fmt == 4 else 2
    palette = r.take(1024) if fmt == 5 else None
    pixels = r.take(w * h * bpp)
    mips = r.take(mip_tail(w, h, bpp)) if flags & FLAG_MIPS else b''
    return {"width": w, "height": h, "format": fmt, "palette": palette, "pixels": pixels, "mips": len(mips),
            "size": size, "read": r.o - start, "offset": start - 8}


def parse_mat(data):
    r = Reader(data)
    hsize = r.tag(b'MATF')
    nmat, ntex = r.u32s(2)
    mats = []
    for i in range(nmat):
        size = r.tag(b'MAT ')
        start = r.o
        zero = r.u32()
        nlayers = r.u32()
        nframes = r.u32s(nlayers)
        mode, flags, tag = r.u32s(3)
        a, b, c = r.u32s(4), r.u32s(4), r.u32s(4)
        m = {"index": i, "offset": start - 8, "size": size, "read": r.o - start, "zero": zero, "nframes": nframes,
             "mode": mode, "flags": flags, "tag": tag, "a": a, "b": b, "c": c, "layers": []}
        for n in nframes:
            m["layers"].append([_read_frame(r, flags) for _ in range(n)])
        mats.append(m)
    return {"header_size": hsize, "nmat": nmat, "ntex": ntex, "materials": mats, "consumed": r.o, "size": len(data)}


def f32(u):
    return struct.unpack('<f', struct.pack('<I', u))[0]


def frame_argb(frame):
    """The frame as D3DCOLOR u32s (B,G,R,A bytes), as 0x4323b0 writes level 0 of the texture."""
    if frame["format"] == 4:
        return frame["pixels"]
    if frame["format"] != 5:
        return b'\0' * (4 * frame["width"] * frame["height"])
    pal = [frame["palette"][4 * k:4 * k + 4] for k in range(256)]
    return b''.join(pal[i] for i in frame["pixels"])


def validate(mat, ins=None, hsm=None):
    """Every check of docs/FORMAT_MAT.md §6. Returns a list of problems (empty = all pass)."""
    bad = []
    if mat["consumed"] != mat["size"]:
        bad.append('stopped at 0x%x of 0x%x' % (mat["consumed"], mat["size"]))
    if mat["header_size"] != 8:
        bad.append('MATF size %d' % mat["header_size"])
    mats = mat["materials"]
    if sum(sum(m["nframes"]) for m in mats) != mat["ntex"]:
        bad.append('frames add up to %d, header says %d' % (sum(sum(m["nframes"]) for m in mats), mat["ntex"]))
    pow2 = {2 << k for k in range(12)}
    for m in mats:
        if m["read"] != m["size"]:
            bad.append('MAT %d: read %d, size %d' % (m["index"], m["read"], m["size"]))
        if m["zero"] != 0 or not 1 <= len(m["nframes"]) <= 4 or 0 in m["nframes"]:
            bad.append('MAT %d: header %d %s' % (m["index"], m["zero"], m["nframes"]))
        if m["flags"] & FLAG_ANIMATED and not (m["b"][0] < 20 and m["b"][1] in ANIM_MODES):
            bad.append('MAT %d: animated with slot %d mode %d' % (m["index"], m["b"][0], m["b"][1]))
        sizes = set()
        for layer in m["layers"]:
            for f in layer:
                if f["read"] != f["size"]:
                    bad.append('MAT %d TEX at 0x%x: read %d, size %d' % (m["index"], f["offset"], f["read"], f["size"]))
                if f["width"] != f["height"] or f["width"] not in pow2:
                    bad.append('MAT %d: %dx%d ("Problem with texture size")' % (m["index"], f["width"], f["height"]))
                if f["format"] not in (4, 5):
                    bad.append('MAT %d: format %d' % (m["index"], f["format"]))
                sizes.add((f["width"], f["height"], f["format"]))
        if len(sizes) != 1:
            bad.append('MAT %d: frames differ %s' % (m["index"], sorted(sizes)))
    nmat = len(mats)
    skips = {o["id"] for o in hsm["objects"] if o["skip"]} if hsm is not None else None
    if ins is not None:
        for mi, model in enumerate(ins["models"]):
            for g in model["uv_groups"]:
                if g["material"] & NO_MATERIAL:
                    # 0x41d935: bit 31 = no material. Only in one-group models, which the .hsm leaves out.
                    if len(model["uv_groups"]) != 1 or (skips is not None and mi not in skips):
                        bad.append('.ins model %d: no-material group in a drawn model' % mi)
                elif g["material"] >= nmat:
                    bad.append('.ins model %d: material %d of %d' % (mi, g["material"], nmat))
    if hsm is not None:
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        from hsmparse import merged_runs
        for o in hsm["objects"]:
            if o["skip"]:
                continue
            for p in o["packs"]:
                if p["material"] >= nmat:
                    bad.append('.hsm object %d: material %d of %d' % (o["id"], p["material"], nmat))
            if ins is None:
                continue
            for run, g in zip(merged_runs(o), ins["models"][o["id"]]["uv_groups"]):
                doubled = run["ntri"] == 2 * len(g["tris"]) != 0
                if doubled != bool(mats[run["material"]]["flags"] & FLAG_TWOSIDED):
                    bad.append('.hsm object %d material %d: doubled=%d, two-sided flag=%d' %
                               (o["id"], run["material"], doubled, not doubled))
    return bad


def stats(mat):
    mats = mat["materials"]
    s = {"bytes": 0, "modes": {}, "twosided": 0, "animated": 0}
    for m in mats:
        name = MODE_NAMES.get(m["mode"], hex(m["mode"]))
        s["modes"][name] = s["modes"].get(name, 0) + 1
        s["twosided"] += bool(m["flags"] & FLAG_TWOSIDED)
        s["animated"] += bool(m["flags"] & FLAG_ANIMATED)
    return s


def default_files():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'game', 'StrawData')
    return sorted(glob.glob(os.path.join(root, '*', '*.mat')))


def load_sibling(path, ext):
    p = path[:-4] + ext
    if not os.path.exists(p):
        return None
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    with open(p, 'rb') as f:
        data = f.read()
    if ext == '.ins':
        from insparse import parse_ins
        return parse_ins(data)
    from hsmparse import parse_hsm
    return parse_hsm(data)


def describe(m):
    s = '%4d  %-9s flags %-5s' % (m["index"], MODE_NAMES.get(m["mode"], hex(m["mode"])), hex(m["flags"]))
    f = m["layers"][0][0]
    s += ' %3dx%-3d fmt %d frames %-8s' % (f["width"], f["height"], f["format"], '+'.join(map(str, m["nframes"])))
    if m["mode"] in (1, 2):
        s += ' layer %d' % m["a"][0] + (' nozwrite' if m["a"][1] else '')
    if m["flags"] & FLAG_TWOSIDED:
        s += ' two-sided'
    if m["flags"] & FLAG_ANIMATED:
        s += ' anim slot %d %s %.2fs' % (m["b"][0], ANIM_MODES.get(m["b"][1], '?'), f32(m["b"][2]))
    if m["tag"]:
        s += ' tag %d (%s)' % (m["tag"], TAG_NAMES.get(m["tag"], '?'))
    if m["mode"] & 0x100 and m["tag"] == 0x400:
        s += ' layers a=%s b=%s c=%s' % (m["a"][:len(m["nframes"])],
                                         ['%g' % f32(x) for x in m["b"][:len(m["nframes"])]],
                                         ['%g' % f32(x) for x in m["c"][:len(m["nframes"])]])
    return s


def dump(path):
    with open(path, 'rb') as f:
        mat = parse_mat(f.read())
    print('%s: %d materials, %d frames' % (os.path.basename(path), mat["nmat"], mat["ntex"]))
    for m in mat["materials"]:
        print('  ' + describe(m))


def write_png(path, w, h, bgra):
    rows = b''.join(b'\0' + b''.join(bytes((bgra[i + 2], bgra[i + 1], bgra[i], bgra[i + 3]))
                                     for i in range(y * w * 4, (y + 1) * w * 4, 4)) for y in range(h))

    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
                chunk(b'IDAT', zlib.compress(rows, 9)) + chunk(b'IEND', b''))


def main(argv):
    if argv[:1] == ['--dump']:
        dump(argv[1])
        return 0
    if argv[:1] == ['--png']:
        with open(argv[1], 'rb') as f:
            mat = parse_mat(f.read())
        frames = [fr for layer in mat["materials"][int(argv[2])]["layers"] for fr in layer]
        fr = frames[int(argv[3]) if len(argv) > 4 else 0]
        write_png(argv[-1], fr["width"], fr["height"], frame_argb(fr))
        print('%s: %dx%d' % (argv[-1], fr["width"], fr["height"]))
        return 0
    files = argv or default_files()
    if not files:
        print('no .mat files (install the game into game/ first, see docs/BUILDING.md)')
        return 1
    failed = 0
    for path in files:
        name = os.path.splitext(os.path.basename(path))[0]
        with open(path, 'rb') as f:
            data = f.read()
        try:
            mat = parse_mat(data)
            ins = load_sibling(path, '.ins')
            hsm = load_sibling(path, '.hsm')
            bad = validate(mat, ins, hsm)
        except (ValueError, EOFError) as e:
            print('%-8s FAIL %s' % (name, e))
            failed += 1
            continue
        s = stats(mat)
        modes = ' '.join('%s=%d' % kv for kv in sorted(s["modes"].items()))
        print('%-4s %-8s materials=%3d frames=%3d two-sided=%2d animated=%2d  %s' %
              ('FAIL' if bad else 'ok', name, mat["nmat"], mat["ntex"], s["twosided"], s["animated"], modes))
        for b in bad[:10]:
            print('         ' + b)
        failed += bool(bad)
    print('%d/%d files byte-exact and every check passes' % (len(files) - failed, len(files)))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
