# image.py - sector readers for CD images.
# SPDX-License-Identifier: GPL-3.0-or-later
#
# A SectorReader gives the 2048-byte user data of logical sector n (LBA, 0 = first sector of the data track, the one at
# MSF 00:02:00). It hides the on-disk layout:
#   cooked 2048 (.iso)                                    user data at 0
#   raw 2352, Mode 1 (.bin, .img, .mdf)                   sync(12) header(4) data(2048) EDC/ECC(288)  -> data at 16
#   raw 2352, Mode 2 Form 1                               sync(12) header(4) subheader(8) data(2048)  -> data at 24
#   raw 2352 + 96 subchannel = 2448 (.mdf, some .img)     as raw, then 96 bytes of P-W subchannel
# The sector size and data offset come from the descriptor (.mds, .cue, .ccd, the trailer of a .nrg) when there is one, and are checked against
# the sync pattern of sector 16 (the primary volume descriptor), so a wrong or missing descriptor still works.
import os
import re
import struct

SYNC = b'\x00' + b'\xff' * 10 + b'\x00'


class ImageError(Exception):
    pass


class SectorReader:
    """2048-byte user data of LBA n from a file at `path`: sector n starts at start + n * sector_size, data at data_off."""

    def __init__(self, path, sector_size=2048, data_off=0, start=0, sectors=None, desc=''):
        self.path, self.sector_size, self.data_off, self.start = path, sector_size, data_off, start
        self.f = open(path, 'rb')
        size = os.path.getsize(path)
        self.sectors = sectors if sectors is not None else (size - start) // sector_size
        self.desc = desc or f'{os.path.basename(path)}: {sector_size}-byte sectors, data at +{data_off}'

    def read(self, lba, count=1):
        """user data of `count` sectors from `lba`, concatenated"""
        if self.sector_size == 2048 and self.data_off == 0:
            self.f.seek(self.start + lba * 2048)
            return self.f.read(count * 2048)
        out = bytearray()
        # read in runs of up to 256 raw sectors, then cut the user data out of each
        while count > 0:
            n = min(count, 256)
            self.f.seek(self.start + lba * self.sector_size)
            raw = self.f.read(n * self.sector_size)
            for i in range(len(raw) // self.sector_size):
                p = i * self.sector_size + self.data_off
                out += raw[p:p + 2048]
            if len(raw) < n * self.sector_size:
                break
            lba += n
            count -= n
        return bytes(out)

    def close(self):
        self.f.close()


def _sniff(f, start, sector_size):
    """data offset of a raw sector layout, from the sync pattern and mode byte of LBA 16 (the PVD); None if not raw"""
    f.seek(start + 16 * sector_size)
    head = f.read(24)
    if head[:12] != SYNC:
        return None
    mode = head[15]
    if mode == 1:
        return 16
    if mode == 2:
        return 24  # Mode 2 Form 1 (Form 2 sectors are not file-system data)
    raise ImageError(f'unsupported sector mode {mode}')


def _guess_raw(path, start=0):
    """sector size + data offset of a headerless image by trying the layouts"""
    with open(path, 'rb') as f:
        for ss in (2352, 2448, 2048):
            if ss == 2048:
                f.seek(start + 16 * 2048)
                if f.read(6)[1:6] == b'CD001':
                    return 2048, 0
                continue
            off = _sniff(f, start, ss)
            if off is not None:
                return ss, off
    raise ImageError(f'{path}: no ISO9660 volume found as 2048, 2352 or 2448-byte sectors')


# --- Alcohol 120% .mds -------------------------------------------------------------------------------------------------
# Layout (libmirage's image-mds notes, checked against this disc's .mds):
#   0x00 "MEDIA DESCRIPTOR", 0x10 version (u8 major, u8 minor), 0x50 u32 offset of the session blocks
#   session block (24 bytes): i32 start sector, i32 end sector, u16 number, u8 blocks, u8 lead-in blocks,
#                             u16 first track, u16 last track, u32 0, u32 offset of the data blocks
#   data block (80 bytes):    u8 mode, u8 subchannel, u8 adr/ctl, u8 tno, u8 point, msf, u8 0, pmsf,
#                             u32 extra offset, u16 sector size, 18 bytes, u32 start sector, u64 start offset (in .mdf),
#                             u32 file count, u32 footer offset, 24 bytes
#   point 0xA0..0xA2 = lead-in entries; point 1..99 = a track. Extra (8 bytes) = u32 pregap, u32 length in sectors.
def open_mds(mds_path):
    d = open(mds_path, 'rb').read()
    if d[:16] != b'MEDIA DESCRIPTOR':
        raise ImageError(f'{mds_path}: not an Alcohol .mds')
    sess_off = struct.unpack_from('<I', d, 0x50)[0]
    nblocks = d[sess_off + 10]
    blk_off = struct.unpack_from('<I', d, sess_off + 20)[0]
    for i in range(nblocks):
        b = blk_off + 80 * i
        mode, sub, adr, tno, point = d[b:b + 5]
        if not 1 <= point <= 99:
            continue
        extra, ss = struct.unpack_from('<IH', d, b + 12)
        start_sector, start_off, nfiles, footer = struct.unpack_from('<IQII', d, b + 36)
        pregap, length = struct.unpack_from('<II', d, extra) if extra else (0, None)
        if point != 1:
            continue
        mdf = os.path.splitext(mds_path)[0] + '.mdf'
        if footer:
            name_off, wide = struct.unpack_from('<IB', d, footer)
            if wide:
                e = name_off
                while d[e:e + 2] not in (b'\0\0', b''):
                    e += 2
                name = d[name_off:e].decode('utf-16-le')
            else:
                name = d[name_off:d.index(b'\0', name_off)].decode('latin-1')
            if name and not name.startswith('*'):
                mdf = os.path.join(os.path.dirname(mds_path), name)
        if not os.path.exists(mdf):
            raise ImageError(f'{mdf}: the .mdf of {mds_path} is missing')
        if ss == 2048:
            data_off = 0
        else:
            with open(mdf, 'rb') as f:
                data_off = _sniff(f, start_off, ss)
            if data_off is None:
                raise ImageError(f'{mdf}: sector 16 has no sync pattern at sector size {ss}')
        sub_txt = {0: 'no subchannel', 8: '96-byte interleaved subchannel'}.get(sub, f'subchannel type {sub:#x}')
        return SectorReader(mdf, ss, data_off, start_off, length,
                            f'{os.path.basename(mdf)} (Alcohol .mds): track 1 mode {mode:#04x}, {ss}-byte sectors '
                            f'({sub_txt}), data at +{data_off}, {length} sectors, pregap {pregap}')
    raise ImageError(f'{mds_path}: no data track 1')


# --- .cue (first data track of the first FILE) ------------------------------------------------------------------------
_CUE_MODES = {'MODE1/2048': (2048, 0), 'MODE1/2352': (2352, 16), 'MODE2/2352': (2352, 24), 'MODE2/2336': (2336, 8)}


def open_cue(cue_path):
    text = open(cue_path, 'r', encoding='latin-1').read()
    fname = None
    for line in text.splitlines():
        m = re.match(r'\s*FILE\s+"?(.+?)"?\s+\w+\s*$', line, re.I)
        if m:
            fname = m.group(1)
            continue
        m = re.match(r'\s*TRACK\s+(\d+)\s+(\S+)', line, re.I)
        if m and fname:
            mode = m.group(2).upper()
            if mode == 'AUDIO':
                continue
            if mode not in _CUE_MODES:
                raise ImageError(f'{cue_path}: unsupported track mode {mode}')
            ss, off = _CUE_MODES[mode]
            path = os.path.join(os.path.dirname(cue_path), fname)
            return SectorReader(path, ss, off, desc=f'{os.path.basename(path)} (.cue): {mode}')
    raise ImageError(f'{cue_path}: no data track')


# --- Nero .nrg (first data track; the layout is described in src/disc/image.c) ----------------------------------------
_NRG_SIZES = {3: 2336, 5: 2352, 6: 2352, 0xf: 2448, 0x11: 2448}


def open_nrg(path):
    name = os.path.basename(path)
    with open(path, 'rb') as f:
        n = f.seek(0, 2)
        f.seek(max(0, n - 12))
        t = f.read(12)
        if t[:4] == b'NER5':
            at, end = struct.unpack('>Q', t[4:])[0], n - 12
        elif t[4:8] == b'NERO':
            at, end = struct.unpack('>I', t[8:])[0], n - 8
        else:
            raise ImageError(f'{path}: not a Nero image (no NER5 or NERO at its end)')
        while at + 8 <= end:
            f.seek(at)
            kind, size = struct.unpack('>4sI', f.read(8))
            if kind == b'END!':
                break
            d = f.read(min(size, 22 + 99 * 42))
            at += 8 + size
            tracks = []     # mode, sector size (0 = from the mode), start, end
            if kind in (b'DAOX', b'DAOI'):
                fmt = '>12xHB3xQQQ' if kind == b'DAOX' else '>12xHB3xIII'
                each = struct.calcsize(fmt)
                for p in range(22, len(d) - each + 1, each):
                    ss, mode, _pre, start, stop = struct.unpack_from(fmt, d, p)
                    tracks.append((mode, ss, start, stop))
            elif kind in (b'ETN2', b'ETNF'):
                fmt = '>QQ3xB12x' if kind == b'ETN2' else '>II3xB8x'
                each = struct.calcsize(fmt)
                for p in range(0, len(d) - each + 1, each):
                    start, length, mode = struct.unpack_from(fmt, d, p)
                    tracks.append((mode, 0, start, start + length))
            for mode, ss, start, stop in tracks:
                if mode in (7, 0x10):
                    continue
                ss = ss or _NRG_SIZES.get(mode, 2048)
                off = {2048: 0, 2336: 8}.get(ss)
                if off is None:
                    off = _sniff(f, start, ss)
                if off is None:
                    raise ImageError(f'{path}: sector 16 has no sync pattern at sector size {ss}')
                how = 'disc at once' if kind[:3] == b'DAO' else 'track at once'
                return SectorReader(path, ss, off, start, (stop - start) // ss,
                                    f'{name} (Nero .nrg, {how}): mode {mode:#04x}, {ss}-byte sectors, data at +{off}, '
                                    f'{(stop - start) // ss} sectors')
    raise ImageError(f'{path}: no data track in the Nero image')


def open_image(path):
    """a SectorReader for any supported image file"""
    ext = os.path.splitext(path)[1].lower()
    if ext == '.mds':
        return open_mds(path)
    if ext == '.mdf':
        mds = os.path.splitext(path)[0] + '.mds'
        if os.path.exists(mds):
            return open_mds(mds)
    if ext == '.cue':
        return open_cue(path)
    if ext == '.ccd':
        for e in ('.img', '.IMG'):
            p = os.path.splitext(path)[0] + e
            if os.path.exists(p):
                path = p
                break
    if ext == '.nrg':
        return open_nrg(path)
    ss, off = _guess_raw(path)
    return SectorReader(path, ss, off, desc=f'{os.path.basename(path)}: {ss}-byte sectors, data at +{off} (sniffed)')
