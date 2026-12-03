# cab.py - Microsoft Cabinet (MSCF) directory, and data for stored/MSZIP folders.
# SPDX-License-Identifier: GPL-3.0-or-later
#
# CFHEADER: "MSCF", u32 0, u32 cabinet size, u32 0, u32 offset of the first CFFILE, u32 0, u8 minor, u8 major,
#           u16 folders, u16 files, u16 flags (1 prev cabinet, 2 next cabinet, 4 reserve fields present), u16 set id,
#           u16 index in set; [flags&4: u16 header reserve, u8 folder reserve, u8 data reserve, header reserve bytes];
#           [flags&1: prev cabinet + disk names]; [flags&2: next cabinet + disk names]
# CFFOLDER: u32 offset of its first CFDATA, u16 CFDATA count, u16 compression (low 4 bits: 0 stored, 1 MSZIP,
#           2 Quantum, 3 LZX with window 2^((t >> 8) & 0x1f)), folder reserve bytes
# CFFILE:   u32 size, u32 offset in the folder's uncompressed stream, u16 folder, u16 DOS date, u16 DOS time,
#           u16 attributes (0x80 = name is UTF-8), zero-terminated name ('\\'-separated)
# CFDATA:   u32 checksum, u16 compressed size, u16 uncompressed size (<= 32768), data reserve bytes, data
# MSZIP:    each CFDATA = "CK" + a raw deflate block whose window carries over from the previous CFDATA of the folder.
# LZX is not decoded here: discscan.py extracts LZX cabinets with Windows' expand.exe (cabinet.dll) or 7-Zip; the C
# installer uses cabinet.dll's FDI API (Windows) or libmspack (elsewhere).
import struct
import zlib

COMP = {0: 'stored', 1: 'MSZIP', 2: 'Quantum', 3: 'LZX'}


class CabError(Exception):
    pass


class CabFile:
    __slots__ = ('name', 'size', 'offset', 'folder', 'date', 'attrs')

    def __init__(self, name, size, offset, folder, date, attrs):
        self.name, self.size, self.offset, self.folder, self.date, self.attrs = name, size, offset, folder, date, attrs


class Cabinet:
    def __init__(self, stream):
        """stream: a seekable binary stream positioned anywhere; the cabinet starts at its offset 0"""
        self.f = stream
        f = stream
        f.seek(0)
        h = f.read(36)
        if h[:4] != b'MSCF':
            raise CabError('not a cabinet (no MSCF signature)')
        (self.size, coff_files, vmin, vmaj, nfold, nfiles, flags, self.set_id, self.index) = \
            struct.unpack_from('<8xI4xI4xBBHHHHH', h, 0)
        self.version = (vmaj, vmin)
        p = 36
        hres = fres = dres = 0
        if flags & 4:
            f.seek(p)
            hres, fres, dres = struct.unpack('<HBB', f.read(4))
            p += 4 + hres
        f.seek(p)
        tail = f.read(1024)
        q = 0
        for bit in (1, 2):
            if flags & bit:
                for _ in range(2):
                    q = tail.index(b'\0', q) + 1
        if flags & 3:
            raise CabError('multi-cabinet sets are not supported')
        p += q
        self.data_reserve = dres
        f.seek(p)
        self.folders = []
        for _ in range(nfold):
            off, ndata, comp = struct.unpack('<IHH', f.read(8))
            f.read(fres)
            self.folders.append((off, ndata, comp))
        f.seek(coff_files)
        raw = f.read(min(self.size - coff_files, nfiles * (16 + 260)))
        self.files = []
        q = 0
        for _ in range(nfiles):
            size, uoff, ifold, date, time, attrs = struct.unpack_from('<IIHHHH', raw, q)
            q += 16
            e = raw.index(b'\0', q)
            name = raw[q:e].decode('utf-8' if attrs & 0x80 else 'cp1252')
            q = e + 1
            y, mo, d = (date >> 9) + 1980, (date >> 5) & 15, date & 31
            hh, mi, ss = time >> 11, (time >> 5) & 63, (time & 31) * 2
            self.files.append(CabFile(name.replace('\\', '/'), size, uoff, ifold,
                                      f'{y:04d}-{mo:02d}-{d:02d} {hh:02d}:{mi:02d}:{ss:02d}', attrs))

    def compression(self, ifold):
        t = self.folders[ifold][2]
        name = COMP.get(t & 15, f'type {t & 15}')
        if t & 15 in (2, 3):
            name += f' (window 2^{(t >> 8) & 0x1f})'
        return name

    def decodable(self):
        """1 when every folder is stored or MSZIP, i.e. read_folder works without an external tool"""
        return all(t & 15 in (0, 1) for _, _, t in self.folders)

    def read_folder(self, ifold):
        """the uncompressed stream of a stored or MSZIP folder"""
        off, ndata, t = self.folders[ifold]
        kind = t & 15
        if kind not in (0, 1):
            raise CabError(f'folder {ifold} is {self.compression(ifold)}: extract it with expand.exe or 7-Zip')
        f = self.f
        f.seek(off)
        out = bytearray()
        zdict = b''
        for _ in range(ndata):
            _csum, cb, ucb = struct.unpack('<IHH', f.read(8))
            f.read(self.data_reserve)
            blk = f.read(cb)
            if kind == 0:
                out += blk
                continue
            if blk[:2] != b'CK':
                raise CabError('MSZIP block without CK signature')
            d = zlib.decompressobj(-15, zdict=zdict) if zdict else zlib.decompressobj(-15)
            u = d.decompress(blk[2:]) + d.flush()
            if len(u) != ucb:
                raise CabError(f'MSZIP block gave {len(u)} bytes, expected {ucb}')
            out += u
            zdict = bytes(out[-32768:])
        return bytes(out)

    def extract_all(self):
        """{name: bytes} for a cabinet read_folder can decode"""
        cache = {}
        res = {}
        for e in self.files:
            if e.folder not in cache:
                cache[e.folder] = self.read_folder(e.folder)
            res[e.name] = cache[e.folder][e.offset:e.offset + e.size]
        return res
