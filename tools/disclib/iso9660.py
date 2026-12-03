# iso9660.py - the disc's file system, and a folder/drive behind the same interface.
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Volume descriptors from LBA 16: type 1 = primary (8.3 names, ";1" version suffix), type 2 = supplementary; a type-2
# descriptor with escape sequence %/@, %/C or %/E is Joliet (UCS-2 big-endian names, long and mixed case). Joliet is
# preferred when present. Directory record: u8 length, u8 ext attr length, u32le+be extent LBA, u32le+be size, 7 bytes
# date, u8 flags (2 = directory, 0x80 = more extents follow), u8 unit, u8 gap, u16le+be volume seq, u8 name length, name.
# Records never cross a sector: a 0 length byte means "skip to the next sector".
#
# Both file-system classes give: .label, .files() -> [Entry] (directories walked, '/'-separated paths without ';1'),
# .find(path) case-insensitive, .open(entry) -> a read-only binary stream (read/seek/tell).
import io
import os
import struct
import time

from .image import SectorReader, open_image, ImageError


class Entry:
    __slots__ = ('path', 'size', 'extents', 'date', 'fspath')

    def __init__(self, path, size, extents=None, date=None, fspath=None):
        self.path, self.size, self.extents, self.date, self.fspath = path, size, extents or [], date, fspath

    def __repr__(self):
        return f'Entry({self.path!r}, {self.size})'


class ExtentStream(io.RawIOBase):
    """a file of the image: one or more (lba, size) extents, read through the SectorReader"""

    def __init__(self, reader, extents):
        self.r, self.extents = reader, extents
        self.size = sum(s for _, s in extents)
        self.pos = 0

    def readable(self):
        return True

    def seekable(self):
        return True

    def seek(self, off, whence=0):
        self.pos = {0: off, 1: self.pos + off, 2: self.size + off}[whence]
        return self.pos

    def tell(self):
        return self.pos

    def readinto(self, b):
        n = min(len(b), self.size - self.pos)
        if n <= 0:
            return 0
        out = bytearray()
        pos, want = self.pos, n
        base = 0
        for lba, size in self.extents:
            if want and pos < base + size:
                rel = pos - base
                take = min(want, size - rel)
                first = lba + rel // 2048
                skip = rel % 2048
                count = (skip + take + 2047) // 2048
                out += self.r.read(first, count)[skip:skip + take]
                pos += take
                want -= take
            base += size
        b[:len(out)] = out
        self.pos += len(out)
        return len(out)


class IsoFS:
    def __init__(self, reader: SectorReader):
        self.r = reader
        pvd = joliet = None
        for lba in range(16, 64):
            d = reader.read(lba)
            if d[1:6] != b'CD001':
                raise ImageError(f'LBA {lba}: not an ISO9660 volume descriptor')
            t = d[0]
            if t == 255:
                break
            if t == 1 and pvd is None:
                pvd = d
            if t == 2 and d[88:91] in (b'%/@', b'%/C', b'%/E'):
                joliet = d
        if pvd is None:
            raise ImageError('no primary volume descriptor')
        self.joliet = joliet is not None
        vd = joliet or pvd
        self.label = (vd[40:72].decode('utf-16-be') if self.joliet else vd[40:72].decode('latin-1')).strip(' \0')
        self.pvd_label = pvd[40:72].decode('latin-1').strip()
        self.created = pvd[813:829].decode('latin-1')
        self.volume_sectors = struct.unpack_from('<I', pvd, 80)[0]
        root = vd[156:190]
        self._files = []
        self._walk(struct.unpack_from('<I', root, 2)[0], struct.unpack_from('<I', root, 10)[0], '')
        self._index = {e.path.lower(): e for e in self._files}

    def _name(self, raw):
        if self.joliet:
            n = raw.decode('utf-16-be')
        else:
            n = raw.decode('latin-1')
        if ';' in n:
            n = n[:n.index(';')]
        if n.endswith('.') and not self.joliet:
            n = n[:-1]  # "NAME." = a file without extension
        return n

    def _walk(self, lba, size, prefix, depth=0):
        if depth > 32:
            raise ImageError('directory tree deeper than 32: corrupt image?')
        data = self.r.read(lba, (size + 2047) // 2048)[:size]
        p = 0
        pending = None  # multi-extent file being collected
        while p < len(data):
            ln = data[p]
            if ln == 0:
                p = (p // 2048 + 1) * 2048
                continue
            ext, sz = struct.unpack_from('<I', data, p + 2)[0], struct.unpack_from('<I', data, p + 10)[0]
            y, mo, dd, hh, mi, ss = data[p + 18:p + 24]
            flags, nl = data[p + 25], data[p + 32]
            raw = data[p + 33:p + 33 + nl]
            p += ln
            if raw in (b'\0', b'\1'):
                continue
            name = self._name(raw)
            date = f'{1900 + y:04d}-{mo:02d}-{dd:02d} {hh:02d}:{mi:02d}:{ss:02d}'
            path = prefix + name
            if flags & 2:
                self._walk(ext, sz, path + '/', depth + 1)
                continue
            if pending and pending.path == path:
                pending.extents.append((ext, sz))
                pending.size += sz
            else:
                pending = Entry(path, sz, [(ext, sz)], date)
                self._files.append(pending)
            if not flags & 0x80:
                pending = None

    def files(self):
        return list(self._files)

    def find(self, path):
        return self._index.get(path.replace('\\', '/').strip('/').lower())

    def open(self, entry):
        return io.BufferedReader(ExtentStream(self.r, entry.extents), 1 << 20)


class FolderFS:
    """a mounted drive or a folder copy of the disc"""

    def __init__(self, root):
        self.root = os.path.abspath(root)
        self.label = os.path.basename(self.root.rstrip('\\/')) or self.root
        self.joliet = None
        self._files = []
        for d, dirs, fs in os.walk(self.root):
            dirs.sort(key=str.lower)
            for f in sorted(fs, key=str.lower):
                full = os.path.join(d, f)
                rel = os.path.relpath(full, self.root).replace(os.sep, '/')
                st = os.stat(full)
                date = time.strftime('%Y-%m-%d %H:%M:%S', time.localtime(st.st_mtime))
                self._files.append(Entry(rel, st.st_size, None, date, full))
        self._index = {e.path.lower(): e for e in self._files}

    def files(self):
        return list(self._files)

    def find(self, path):
        return self._index.get(path.replace('\\', '/').strip('/').lower())

    def open(self, entry):
        return open(entry.fspath, 'rb')


def open_source(path):
    """a file system for an image file, a drive ("E:" or "E:\\") or a folder"""
    if os.path.isdir(path) or (len(path) <= 3 and path[1:2] == ':'):
        return FolderFS(path if path.endswith(('\\', '/')) or len(path) > 2 else path + '\\'), None
    reader = open_image(path)
    return IsoFS(reader), reader
