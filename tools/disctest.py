#!/usr/bin/env python3
# disctest.py - checks the disc reader (src/disc, through tools/disctool.c) without the game: every file it reads here is
# made here. CI runs it on Windows and Linux.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   python tools/disctest.py DISCTOOL [--disc IMAGE] [--seed N] [--fuzz N]
#
# 1. Images: one ISO9660 + Joliet volume in every layout image.c knows (.iso, .bin/.cue, .img/.ccd, .mdf/.mds with and
#    without subchannel, .nrg of both versions, disc at once and track at once), read by disctool and by tools/disclib.
# 2. Cabinets: stored, MSZIP and LZX folders. The LZX ones come from Windows' makecab.exe (every window size, 2^15 to
#    2^21) and, on every system, from tools/disctest_lzx.cab, which makecab made (2^15) from vector_files() below.
# 3. Damaged cabinets: bytes changed, with the blocks' checksums taken out so that the decoders see them, and files cut
#    short. disctool must fail or finish, never crash or hang.
# 4. --disc: the known game disc. All its cabinets against Windows' expand.exe and src/datafiles.h (Windows only).
import argparse
import concurrent.futures as cf
import hashlib
import os
import random
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from disclib import image, iso9660  # noqa: E402

LZX_VECTOR = os.path.join(HERE, 'disctest_lzx.cab')


def sha(b):
    return hashlib.sha1(b).hexdigest()


def make_text(n, seed=1):
    """n bytes that compress like a program: words, runs, repeats far apart, x86 calls (0xE8), and noise"""
    r = random.Random(seed)
    words = [bytes(r.randrange(97, 123) for _ in range(r.randrange(2, 11))) for _ in range(400)]
    out = bytearray()
    while len(out) < n:
        k = r.randrange(12)
        if k < 6:
            out += b' '.join(words[int(r.random() ** 3 * 400)] for _ in range(r.randrange(5, 60))) + b'\r\n'
        elif k < 8:
            out += b'\xe8' + struct.pack('<i', r.randrange(16) * 4096 - len(out)) + b'\x8b\x45\x08'
        elif k == 8:
            out += bytes([r.randrange(256)]) * r.randrange(1, 900)
        elif k == 9:
            out += bytes(r.getrandbits(8) for _ in range(r.randrange(1, 700)))
        elif len(out) > 100:
            at = r.randrange(len(out))
            out += out[at:at + r.randrange(3, 3000)]
    return bytes(out[:n])


# --- 1. images -------------------------------------------------------------------------------------------------------
def both(n, fmt):
    return struct.pack('<' + fmt, n) + struct.pack('>' + fmt, n)


def record(name, lba, size, flags):
    n = 33 + len(name)
    n += n & 1
    return (struct.pack('<BB', n, 0) + both(lba, 'I') + both(size, 'I') + bytes(7) + struct.pack('<BBB', flags, 0, 0) +
            both(1, 'H') + bytes([len(name)]) + name).ljust(n, b'\0')


def make_iso(files):
    """files: {path of at most one folder: bytes} -> the volume's 2048-byte sectors, ISO9660 and Joliet names"""
    dirs = sorted({p.rsplit('/', 1)[0] for p in files if '/' in p})
    lba = 20
    where = {}
    for tree in 'iso', 'joliet':
        for d in [''] + dirs:
            where[tree, d] = lba
            lba += 4                        # room for each folder
    data = {}
    for p, b in files.items():
        data[p] = lba
        lba += (len(b) + 2047) // 2048
    img = bytearray(lba * 2048)
    for tree in 'iso', 'joliet':
        def enc(s, folder=False):
            if tree == 'joliet':
                return s.encode('utf-16-be')
            s = re.sub(r'[^A-Z0-9_./]', '_', s.upper())
            return s.encode('ascii') if folder else s.encode('ascii') + b';1'
        for d in [''] + dirs:
            at = where[tree, d]
            recs = [record(b'\0', at, 4 * 2048, 2), record(b'\1', where[tree, ''], 4 * 2048, 2)]
            if not d:
                recs += [record(enc(s, True), where[tree, s], 4 * 2048, 2) for s in dirs]
            for p, b in files.items():
                if (p.rsplit('/', 1)[0] if '/' in p else '') == d:
                    recs.append(record(enc(p.rsplit('/', 1)[-1]), data[p], len(b), 0))
            out = bytearray()
            for q in recs:                  # a record never crosses a sector
                if len(out) % 2048 + len(q) > 2048:
                    out += bytes(-len(out) % 2048)
                out += q
            assert len(out) <= 4 * 2048
            img[at * 2048:at * 2048 + len(out)] = out
    for p, b in files.items():
        img[data[p] * 2048:data[p] * 2048 + len(b)] = b
    for sec, kind, tree in (16, 1, 'iso'), (17, 2, 'joliet'):
        vd = bytearray(2048)
        vd[0:7] = bytes([kind]) + b'CD001\1'
        vd[40:72] = 'DISCTEST'.encode('utf-16-be').ljust(32, b'\0') if kind == 2 else b'DISCTEST'.ljust(32)
        vd[80:88] = both(lba, 'I')
        if kind == 2:
            vd[88:91] = b'%/E'
        vd[156:190] = record(b'\0', where[tree, ''], 4 * 2048, 2)
        img[sec * 2048:sec * 2048 + 2048] = vd
    img[18 * 2048:18 * 2048 + 7] = b'\xffCD001\1'
    return bytes(img)


def raw_sectors(iso, size, mode=1, first=150):
    """2048-byte sectors as raw ones of 2352 (or 2448) bytes; the checksums stay 0, nothing here reads them"""
    out = bytearray()
    for i in range(0, len(iso), 2048):
        f = i // 2048 + first
        msf = bytes(int(str(v), 16) for v in (f // 4500, f // 75 % 60, f % 75))
        head = image.SYNC + msf + bytes([mode]) + (bytes(8) if mode == 2 else b'')
        out += (head + iso[i:i + 2048]).ljust(size, b'\0')
    return bytes(out)


def make_mds(sectors, size, sub):
    b = bytearray(0x58 + 24 + 80 + 8 + 16 + 12)
    b[:16] = b'MEDIA DESCRIPTOR'
    sess, blk, extra, foot, name = 0x58, 0x70, 0xc0, 0xc8, 0xd8
    struct.pack_into('<I', b, 0x50, sess)
    struct.pack_into('<iiHBBHHII', b, sess, -150, sectors, 1, 1, 0, 1, 1, 0, blk)
    b[blk:blk + 5] = bytes([0xaa, sub, 0x14, 0, 1])
    struct.pack_into('<IH', b, blk + 12, extra, size)
    struct.pack_into('<IQII', b, blk + 36, 0, 0, 1, foot)
    struct.pack_into('<II', b, extra, 150, sectors)
    struct.pack_into('<IB', b, foot, name, 0)
    b[name:name + 6] = b'*.mdf\0'
    return bytes(b)


def make_nrg(body, sectors, size, mode, new, dao, pregap):
    """an audio track, then the data track (its pregap in the file when dao), then the chunks"""
    audio = b'\x11' * (2352 * 20)
    pre = bytes(size * pregap)
    start = len(audio) + len(pre)
    out = audio + pre + body
    w = 'Q' if new else 'I'
    if dao:
        tr = [(2352, 7, 0, 0, len(audio)), (size, mode, len(audio), start, len(out))]
        d = bytes(18) + b'\1\1\1\2' + b''.join(struct.pack('>12xHB3x3' + w, *t) for t in tr)
        name = b'DAOX' if new else b'DAOI'
    else:
        tr = [(0, len(audio), 7, 0), (start, len(body), mode, 150)]
        d = b''.join(struct.pack('>2' + w + ('II8x' if new else 'II4x'), *t) for t in tr)
        name = b'ETN2' if new else b'ETNF'
    at = len(out)
    out += (b'CUEX' if new else b'CUES') + struct.pack('>I', 16) + bytes(16)
    out += name + struct.pack('>I', len(d)) + d
    out += b'SINF' + struct.pack('>II', 4, 1) + b'END!' + bytes(4)
    return out + (b'NER5' + struct.pack('>Q', at) if new else b'NERO' + struct.pack('>I', at))


def write_images(d, iso):
    """every layout below d -> [(what, path to open)]"""
    n = len(iso) // 2048
    r2352, r2448, m2 = raw_sectors(iso, 2352), raw_sectors(iso, 2448), raw_sectors(iso, 2352, 2)
    res = []

    def add(what, name, files):
        os.makedirs(os.path.join(d, what))
        for k, b in files.items():
            with open(os.path.join(d, what, k), 'wb') as f:
                f.write(b)
        res.append((what, os.path.join(d, what, name)))

    def cue(mode):
        return f'FILE "d\u00efsc.bin" BINARY\r\n  TRACK 01 {mode}\r\n    INDEX 01 00:00:00\r\n'.encode('latin-1')
    add('iso', 'd.iso', {'d.iso': iso})
    add('bin2352', 'd.bin', {'d.bin': r2352})
    add('img2448', 'd.img', {'d.img': r2448})
    add('ccd', 'd.ccd', {'d.ccd': b'[CloneCD]\r\n', 'd.img': m2})
    for mode, body in (('MODE1/2048', iso), ('MODE1/2352', r2352), ('MODE2/2352', m2)):
        add('cue-' + mode.replace('/', '-'), 'd.cue', {'d.cue': cue(mode).replace(b'\xef', b'i'), 'disc.bin': body})
    add('mds2352', 'd.mds', {'d.mds': make_mds(n, 2352, 0), 'd.mdf': r2352})
    add('mds2448', 'd.mdf', {'d.mds': make_mds(n, 2448, 8), 'd.mdf': r2448})
    for new in (0, 1):
        for dao in (0, 1):
            for size, mode, body in ((2048, 0, iso), (2352, 5, r2352), (2352, 6, m2), (2448, 0xf, r2448)):
                name = f'nrg{"5" if new else "1"}-{"dao" if dao else "tao"}-{size}-{mode}'
                add(name, 'd.nrg', {'d.nrg': make_nrg(body, n, size, mode, new, dao, 150 if dao else 0)})
    return res


# --- 2. cabinets -----------------------------------------------------------------------------------------------------
def csum(b, v=0):
    n = len(b) & ~3
    for w in struct.unpack(f'<{n // 4}I', b[:n]):
        v ^= w
    return v ^ int.from_bytes(b[n:], 'big')


def make_cab(folders, reserve=0):
    """folders: [(MSZIP?, {name: bytes})] -> a cabinet"""
    heads, files, datas = [], b'', []
    for i, (zipped, fs) in enumerate(folders):
        whole, off, blocks = b''.join(fs.values()), 0, []
        for name, b in fs.items():
            utf8 = not name.isascii()
            files += struct.pack('<IIHHHH', len(b), off, i, 0x3700, 0, 0x80 if utf8 else 0x20)
            files += name.replace('/', '\\').encode('utf-8') + b'\0'
            off += len(b)
        for p in range(0, len(whole), 32768):
            u = blk = whole[p:p + 32768]
            if zipped:
                c = zlib.compressobj(9, zlib.DEFLATED, -15, zdict=whole[max(0, p - 32768):p]) if p else \
                    zlib.compressobj(9, zlib.DEFLATED, -15)
                blk = b'CK' + c.compress(u) + c.flush()
            tail = struct.pack('<HH', len(blk), len(u)) + b'r' * reserve
            blocks.append(struct.pack('<I', csum(tail, csum(blk))) + tail + blk)
        heads.append((len(blocks), zipped))
        datas.append(b''.join(blocks))
    flags = 4 if reserve else 0
    extra = struct.pack('<HBB', 5, 3, reserve) + b'h' * 5 if reserve else b''
    fres = b'f' * 3 if reserve else b''
    at = 36 + len(extra) + len(heads) * (8 + len(fres))
    pos = at + len(files)
    fold = b''
    for (n, z), d in zip(heads, datas):
        fold += struct.pack('<IHH', pos, n, z) + fres
        pos += len(d)
    head = b'MSCF' + struct.pack('<IIIIIBBHHHHH', 0, pos, 0, at, 0, 3, 1, len(folders),
                                 sum(len(f) for _, f in folders), flags, 7, 0)
    return head + extra + fold + files + b''.join(datas)


def makecab(d, files, comp, mem=None):
    """a cabinet of files made by Windows' own makecab.exe"""
    os.makedirs(d)
    ddf = ['.OPTION EXPLICIT', '.Set Cabinet=on', '.Set Compress=on', f'.Set CompressionType={comp}',
           f'.Set DiskDirectoryTemplate="{d}"', '.Set CabinetNameTemplate=out.cab', '.Set MaxDiskSize=0',
           '.Set RptFileName=nul', '.Set InfFileName=nul', '.Set UniqueFiles=off']
    if mem:
        ddf.append(f'.Set CompressionMemory={mem}')
    for i, (name, b) in enumerate(files.items()):
        p = os.path.join(d, f'f{i}')
        with open(p, 'wb') as f:
            f.write(b)
        ddf.append(f'"{p}" "{name.replace("/", chr(92))}"')
    with open(os.path.join(d, 'x.ddf'), 'w') as f:
        f.write('\n'.join(ddf) + '\n')
    exe = os.path.join(os.environ['SystemRoot'], 'System32', 'makecab.exe')
    subprocess.run([exe, '/F', os.path.join(d, 'x.ddf')], cwd=d, check=True, capture_output=True)
    with open(os.path.join(d, 'out.cab'), 'rb') as f:
        return f.read()


def make_far():
    """noise that comes again just less than 32 KB later: in the smallest window such a match overlaps its own source"""
    r = random.Random(9)
    out = b''
    for back in (32765, 32760, 32700, 32600):
        out += bytes(r.getrandbits(8) for _ in range(back)) * 2
    return out


def vector_files():
    return {'text.txt': make_text(150001, 7), 'sub/more.bin': make_text(70000, 8), 'empty': b'', 'far.bin': make_far()}


# --- running ---------------------------------------------------------------------------------------------------------
class Checks:
    def __init__(self, tool):
        self.tool, self.ok, self.bad = os.path.abspath(tool), 0, []

    def run(self, *a, timeout=600):
        r = subprocess.run([self.tool, *a], capture_output=True, timeout=timeout)
        got = {}
        for ln in r.stdout.decode('utf-8').splitlines():
            size, h, name = ln.split(' ', 2)
            got[name] = (int(size), h)
        return r.returncode, got, r.stderr.decode('utf-8', 'replace').strip()

    def same(self, what, res, want):
        rc, got, err = res
        want = {k: (len(b), sha(b)) for k, b in want.items()}
        if rc == 0 and got == want:
            self.ok += 1
        else:
            miss = [k for k in want if got.get(k) != want[k]]
            self.bad.append(f'{what}: exit code {rc}, {len(miss)} files wrong {miss[:3]}, {err[-200:]}')


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('disctool')
    ap.add_argument('--disc')
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--fuzz', type=int, default=300)
    a = ap.parse_args()
    c = Checks(a.disctool)
    tmp = tempfile.mkdtemp(prefix='disctest-')
    pool = cf.ThreadPoolExecutor(min(8, os.cpu_count() or 2))
    try:
        files = {'Readme.txt': b'hello\r\n', 'empty.bin': b'', 'Fran\u00e7ais/\u00c9t\u00e9 long name.wav': make_text(5000, 2),
                 'Data/one.bin': make_text(300000, 3), 'Data/two.bin': make_text(2048, 4), 'exact.bin': make_text(65536, 5)}
        files.update({f'Data/file {i:03d}.dat': make_text(10 + i, i) for i in range(60)})   # a folder of several sectors
        images = write_images(os.path.join(tmp, 'img'), make_iso(files))
        print(f'{len(images)} images')
        for (what, p), res in zip(images, pool.map(lambda t: c.run('list', t[1]), images)):
            c.same(what, res, files)
            got = {}
            try:
                fs, _ = iso9660.open_source(p)
            except image.ImageError as e:
                c.bad.append(f'{what} (disclib): {e}')
                continue
            for e in fs.files():
                with fs.open(e) as f:
                    got[e.path] = f.read()
            c.same(what + ' (disclib)', (0, {k: (len(b), sha(b)) for k, b in got.items()}, ''), files)
        # out to a folder, and the folder read back
        c.same('extract', c.run('extract', images[0][1], os.path.join(tmp, 'x')), files)
        c.same('folder', c.run('list', os.path.join(tmp, 'x')), files)

        # cabinets, in a folder source
        d = os.path.join(tmp, 'cabs')
        os.makedirs(d)
        big = {'a/b/big.bin': make_text(200000, 11), 'small.txt': b'x', 'empty': b'', 'c\u00e9d\u00e9.bin': make_text(40000, 12)}
        two = {'second.bin': make_text(98304, 13), 'last.bin': make_text(33333, 14)}
        cabs = {'stored': (make_cab([(0, big)]), big), 'mszip': (make_cab([(1, big)]), big),
                'reserve': (make_cab([(1, big), (0, two)], 9), {**big, **two})}
        with open(LZX_VECTOR, 'rb') as f:
            cabs['lzx-vector'] = (f.read(), vector_files())
        if os.name == 'nt':
            mf = {**two, 'prog.bin': make_text(3000000, 15), 'tail.bin': make_text(70001, 16)}
            kinds = [('mszip', None)] + [('LZX', m) for m in range(15, 22)]
            made = pool.map(lambda k: makecab(os.path.join(tmp, f'mk{k[0]}{k[1]}'), mf, *k), kinds)
            cabs.update({f'makecab-{k[0]}-{k[1]}': (b, mf) for k, b in zip(kinds, made)})
        for k, (b, _) in cabs.items():
            with open(os.path.join(d, k + '.cab'), 'wb') as f:
                f.write(b)
        print(f'{len(cabs)} cabinets')
        for k, res in zip(cabs, pool.map(lambda k: c.run('cab', d, k + '.cab', os.path.join(tmp, 'o', k)), cabs)):
            c.same(k, res, cabs[k][1])

        # damaged ones
        r = random.Random(a.seed)
        fz = os.path.join(tmp, 'fuzz')
        os.makedirs(fz)
        src = [bytearray(cabs[k][0]) for k in ('lzx-vector', 'mszip', 'reserve')]
        for b in src:                   # take the checksums out: 0 = none
            nf, res = struct.unpack_from('<H', b, 26)[0], b[39] if b[30] & 4 else 0
            p, fres = (40 + struct.unpack_from('<H', b, 36)[0], b[38]) if b[30] & 4 else (36, 0)
            for i in range(nf):
                at, n = struct.unpack_from('<IH', b, p + i * (8 + fres))
                for _ in range(n):
                    b[at:at + 4] = bytes(4)
                    at += 8 + res + struct.unpack_from('<H', b, at + 4)[0]

        def damaged(job):
            i, b = job
            name = f'{i}.cab'
            with open(os.path.join(fz, name), 'wb') as f:
                f.write(b)
            try:
                rc, _, err = c.run('cab', fz, name, os.path.join(tmp, 'fo', str(i)), timeout=30)
            except subprocess.TimeoutExpired:
                rc, err = 'hang', ''
            shutil.rmtree(os.path.join(tmp, 'fo', str(i)), ignore_errors=True)
            return i, rc, err
        jobs = []
        for i in range(a.fuzz):
            b = bytearray(src[i % len(src)])
            if i % 10 == 9:
                b = b[:r.randrange(len(b))]
            else:
                for _ in range(r.choice((1, 1, 3, 20))):
                    b[r.randrange(36 if i % 4 else 0, len(b))] = r.randrange(256)
            jobs.append((i, b))
        codes = {}
        for i, rc, err in pool.map(damaged, jobs):
            codes[rc] = codes.get(rc, 0) + 1
            if rc not in (0, 1):
                c.bad.append(f'damaged cabinet {i} (seed {a.seed}): {rc} {err[-200:]}')
            else:
                c.ok += 1
        print(f'{a.fuzz} damaged cabinets, exit codes {codes}')

        if a.disc:
            _, got, err = c.run('list', a.disc)
            print(err)
            with open(os.path.join(HERE, '..', 'src', 'datafiles.h'), encoding='utf-8') as f:
                known = {m[1]: (int(m[2]), m[3]) for m in
                         re.finditer(r'\{"([^"]+)", (\d+)ull, "([0-9a-f]{40})"\}', f.read())}
            for k, v in got.items():
                if known.get('disc/' + k) == v:
                    c.ok += 1
                else:
                    c.bad.append(f'{k}: not as in datafiles.h')

            def one(name):
                out = os.path.join(tmp, 'disc', name)
                rc, res, err = c.run('cab', a.disc, name, out)
                if name == 'DATA1.CAB':
                    return name, rc, res, {k[10:]: v for k, v in known.items() if k.startswith('StrawData/')}, err
                shutil.rmtree(out, ignore_errors=True)
                raw = os.path.join(tmp, 'disc', name + '.src')
                fs, _ = iso9660.open_source(a.disc)
                with fs.open(next(e for e in fs.files() if e.path == name)) as f, open(raw, 'wb') as o:
                    shutil.copyfileobj(f, o)
                exp = os.path.join(tmp, 'disc', name + '.exp')
                os.makedirs(exp)
                subprocess.run([os.path.join(os.environ['SystemRoot'], 'System32', 'expand.exe'), raw, '-F:*', exp],
                               check=True, capture_output=True)
                want = {}
                for base, _, names in os.walk(exp):
                    for n in names:
                        with open(os.path.join(base, n), 'rb') as f:
                            b = f.read()
                        want[os.path.relpath(os.path.join(base, n), exp).replace(os.sep, '/').lower()] = (len(b), sha(b))
                return name, rc, {k.lower(): v for k, v in res.items()}, want, err
            for name, rc, res, want, err in pool.map(one, [k for k in got if k.lower().endswith('.cab')]):
                if rc == 0 and res == want:
                    c.ok += 1
                    print(f'  {name}: {len(res)} files equal')
                else:
                    c.bad.append(f'{name}: exit code {rc}, {len(res)} files against {len(want)}: {err[-200:]}')
    finally:
        pool.shutdown()
        shutil.rmtree(tmp, ignore_errors=True)
    print(f'{c.ok} checks passed, {len(c.bad)} failed')
    for b in c.bad:
        print('  FAILED', b)
    return 1 if c.bad else 0


if __name__ == '__main__':
    sys.exit(main())
