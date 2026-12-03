# nsis.py - NSIS 2.x installers (ANSI): payload, header, install script, files.
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Layout (NSIS 2.x source, fileform.h / exec.c; checked against this disc's Setup.exe, NSIS 2.25):
#   the exe stub, then at a 512-byte aligned offset the firstheader (28 bytes):
#     u32 flags (1 uninstaller, 2 silent, 4 no CRC, 8 force CRC), u32 0xDEADBEEF, "NullsoftInst",
#     u32 header length (uncompressed), u32 length of everything from the firstheader on
#   then the compressed data. Solid: ONE stream (LZMA = 5 props bytes + raw LZMA; zlib = raw deflate; bzip2) holding
#     u32 header length, header, then each file as u32 length + bytes. Non-solid: the header and each file are separate
#     blocks, each u32 (length | 0x80000000 if compressed) + data.
#   header: u32 flags, 8 blocks (u32 offset, u32 count) = pages, sections, entries, strings, lang tables, ctl colors,
#     bg font, data; u32 install_reg_rootkey, key ptr, value ptr (68); 7 colour ints (80, the last = license_bg);
#     10 callbacks at 108 (.onInit .onInstSuccess .onInstFailed .onUserAbort .onGUIInit .onGUIEnd .onMouseOverSection
#     .onVerifyInstDir .onSelChange .onRebootFailed: entry index, -1 = none); 33 install types (148, the last = the
#     "Custom" name); install_directory_ptr (280), install_directory_auto_append, str_uninstchild, str_uninstcmd,
#     str_wininit. Offsets measured on Setup.exe (2.25): the colour block has one int more than the 2.x headers suggest.
#   entry (28 bytes): u32 opcode, 6 x u32 parameters. A jump parameter is an entry index + 1 (0 = fall through).
#   section (1048 bytes): name ptr, install types, flags, code (entry index), code size, size in KB, name[1024]
#   strings: zero-terminated, with escape bytes 252 (next byte literal), 253 variable, 254 shell folder,
#     255 language string; each escape followed by 2 bytes, value = (b0 & 0x7f) | ((b1 & 0x7f) << 7)
#     (for the shell folder: b0 = CSIDL for all users, b1 = CSIDL for the current user)
#   a negative string parameter = language string -(p + 1) of the current language table.
#   lang table: u16 LANGID, u32 dialog offset, u32 RTL, then one i32 string pointer per language string.
import lzma
import struct
import zlib

FH_SIG = b'\xef\xbe\xad\xdeNullsoftInst'

# opcode names and parameter roles, NSIS 2.x numbering (NSIS_CONFIG_LOG off, as in release builds: no EW_LOG)
# roles: s string, i integer, j jump, v variable, r root key, - unused
OPS = [
    ('Invalid', ''), ('Return', ''), ('Nop/Goto', 'j'), ('Abort', 's'), ('Quit', ''), ('Call', 'j'),
    ('DetailPrint', 'si'), ('Sleep', 's'), ('BringToFront', ''), ('SetDetailsView', 'ii'),
    ('SetFileAttributes', 'si'), ('CreateDirectory/SetOutPath', 'si'), ('IfFileExists', 'sjj'),
    ('SetFlag', 'is'), ('IfFlag', 'jjii'), ('GetFlag', 'vi'), ('Rename', 'ssi'), ('GetFullPathName', 'vsi'),
    ('SearchPath', 'vs'), ('GetTempFileName', 'vs'), ('File', 'isiiii'), ('Delete', 'si'),
    ('MessageBox', 'isijij'), ('RMDir', 'si'), ('StrLen', 'vs'), ('StrCpy', 'vsss'), ('StrCmp', 'ssjji'),
    ('ReadEnvStr', 'vsi'), ('IntCmp', 'ssjjji'), ('IntOp', 'vssi'), ('IntFmt', 'vss'), ('Push/Pop/Exch', 'sii'),
    ('FindWindow', 'vssss'), ('SendMessage', 'vsssss'), ('IsWindow', 'sjj'), ('GetDlgItem', 'vss'),
    ('SetCtlColors', 'si'), ('SetBrandingImage', 'sii'), ('CreateFont', 'vsss'), ('ShowWindow', 'ss'),
    ('ExecShell', 'sssi'), ('Exec', 'siv'), ('GetFileTime', 'vvs'), ('GetDLLVersion', 'vvs'),
    ('RegisterDLL/CallPlugin', 'ssss'), ('CreateShortCut', 'ssssi'), ('CopyFiles', 'ssis'), ('Reboot', ''),
    ('WriteINIStr', 'ssss'), ('ReadINIStr', 'vsss'), ('DeleteReg', 'irss'), ('WriteReg', 'rsssi'),
    ('ReadReg', 'vrssi'), ('EnumReg', 'vrssi'), ('FileClose', 's'), ('FileOpen', 'vsii'), ('FileWrite', 'ssi'),
    ('FileRead', 'svsi'), ('FileSeek', 'ssvi'), ('FindClose', 's'), ('FindNext', 'vs'), ('FindFirst', 'vvs'),
    ('WriteUninstaller', 'sii'), ('SectionSet', 'svi'), ('InstTypeSet', 'vi'), ('GetLabelAddr', 'vj'),
    ('GetFunctionAddr', 'vj'), ('LockWindow', 'i'),
]
OP = {n.split('/')[0]: i for i, (n, _) in enumerate(OPS)}

VARS = [str(i) for i in range(10)] + [f'R{i}' for i in range(10)] + \
    ['CMDLINE', 'INSTDIR', 'OUTDIR', 'EXEDIR', 'LANGUAGE', 'TEMP', 'PLUGINSDIR', 'HWNDPARENT', '_CLICK', '_OUTDIR']

CSIDL = {0x00: 'DESKTOP', 0x02: 'SMPROGRAMS', 0x05: 'DOCUMENTS', 0x06: 'FAVORITES', 0x07: 'SMSTARTUP',
         0x08: 'RECENT', 0x09: 'SENDTO', 0x0b: 'STARTMENU', 0x0d: 'MUSIC', 0x0e: 'VIDEOS', 0x10: 'DESKTOP',
         0x13: 'NETHOOD', 0x14: 'FONTS', 0x15: 'TEMPLATES', 0x16: 'STARTMENU', 0x17: 'SMPROGRAMS',
         0x18: 'SMSTARTUP', 0x19: 'DESKTOP', 0x1a: 'APPDATA', 0x1b: 'PRINTHOOD', 0x1c: 'LOCALAPPDATA',
         0x1d: 'ALTSTARTUP', 0x20: 'INTERNET_CACHE', 0x21: 'COOKIES', 0x22: 'HISTORY', 0x23: 'APPDATA',
         0x24: 'WINDIR', 0x25: 'SYSDIR', 0x26: 'PROGRAMFILES', 0x27: 'PICTURES', 0x2b: 'COMMONFILES',
         0x2e: 'DOCUMENTS', 0x2f: 'ADMINTOOLS', 0x30: 'ADMINTOOLS', 0x35: 'MUSIC', 0x36: 'PICTURES',
         0x37: 'VIDEOS', 0x38: 'RESOURCES', 0x39: 'RESOURCES_LOCALIZED', 0x3b: 'CDBURN_AREA', 0x04: 'QUICKLAUNCH'}

ROOTS = {0: 'SHCTX', 0x80000000: 'HKCR', 0x80000001: 'HKCU', 0x80000002: 'HKLM', 0x80000003: 'HKU',
         0x80000004: 'HKPD', 0x80000005: 'HKCC', 0x80000006: 'HKDD'}
CALLBACKS = ['.onInit', '.onInstSuccess', '.onInstFailed', '.onUserAbort', '.onGUIInit', '.onGUIEnd',
             '.onMouseOverSection', '.onVerifyInstDir', '.onSelChange', '.onRebootFailed']


class NsisError(Exception):
    pass


def _i32(v):
    return v - (1 << 32) if v & 0x80000000 else v


class Installer:
    def __init__(self, data):
        """data: the whole installer exe as bytes"""
        self.data = data
        for p in range(0, len(data) - 28, 512):
            if data[p + 4:p + 20] == FH_SIG:
                break
        else:
            raise NsisError('no NSIS firstheader (not an NSIS 2.x installer?)')
        self.fh_off = p
        self.fh_flags, _, _, self.hdr_len, self.all_len = struct.unpack_from('<II12sII', data, p)
        body = data[p + 28:p + self.all_len]
        self.solid, self.method, self.stream = self._open_body(body)
        if self.solid:
            n = struct.unpack_from('<I', self.stream, 0)[0]
            self.header = self.stream[4:4 + n]
            self.data_base = 4 + n
        else:
            self.header = self._block(body, 0)
            self.body = body
            self.data_base = 4 + (struct.unpack_from('<I', body, 0)[0] & 0x7fffffff)
        if len(self.header) != self.hdr_len:
            raise NsisError(f'header is {len(self.header)} bytes, firstheader says {self.hdr_len}')
        self._parse_header()

    # --- compression ---------------------------------------------------------------------------------------------------
    @staticmethod
    def _lzma(buf):
        props = buf[0]
        dict_size = struct.unpack_from('<I', buf, 1)[0]
        f = {'id': lzma.FILTER_LZMA1, 'dict_size': dict_size, 'lc': props % 9, 'lp': (props // 9) % 5, 'pb': props // 45}
        d = lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=[f])
        out = bytearray()
        data = buf[5:]
        # NSIS writes no end marker: decode until the input runs out
        try:
            out += d.decompress(data)
        except lzma.LZMAError:
            if not out:
                raise
        return bytes(out)

    def _open_body(self, body):
        if body[0] == 0x5d and body[1:5] != b'\0\0\0\0':
            return True, 'LZMA', self._lzma(body)
        if body[:3] == b'BZh':
            raise NsisError('bzip2 NSIS installers are not supported yet')
        w = struct.unpack_from('<I', body, 0)[0]
        if w & 0x80000000:
            c = body[4]
            return False, 'LZMA' if c == 0x5d else 'zlib', None
        try:
            return True, 'zlib', zlib.decompressobj(-15).decompress(body)
        except zlib.error:
            return False, 'stored', None

    def _block(self, body, off):
        w = struct.unpack_from('<I', body, off)[0]
        n = w & 0x7fffffff
        raw = body[off + 4:off + 4 + n]
        if not w & 0x80000000:
            return raw
        if raw[0] == 0x5d:
            return self._lzma(raw)
        return zlib.decompressobj(-15).decompress(raw)

    def file_data(self, offset):
        """bytes of the file at data offset `offset` (an EW_EXTRACTFILE parameter)"""
        if self.solid:
            p = self.data_base + offset
            n = struct.unpack_from('<I', self.stream, p)[0]
            return self.stream[p + 4:p + 4 + n]
        return self._block(self.body, self.data_base + offset)

    # --- header --------------------------------------------------------------------------------------------------------
    def _parse_header(self):
        h = self.header
        self.flags = struct.unpack_from('<I', h, 0)[0]
        self.blocks = [struct.unpack_from('<II', h, 4 + 8 * i) for i in range(8)]
        (self.reg_root, self.reg_key, self.reg_value) = struct.unpack_from('<Iii', h, 68)
        self.callbacks = struct.unpack_from('<10i', h, 108)
        self.install_types_custom = struct.unpack_from('<i', h, 276)[0]
        self.install_dir_ptr, self.install_dir_append = struct.unpack_from('<ii', h, 280)
        pages, sections, entries, strings, langs, ctl, bgfont, _ = self.blocks
        self.entries = [struct.unpack_from('<I6i', h, entries[0] + 28 * i) for i in range(entries[1])]
        self.strtab = h[strings[0]:langs[0]]
        nlang = langs[1]
        lsize = (ctl[0] - langs[0]) // nlang if nlang else 0
        self.langtables = []
        for i in range(nlang):
            o = langs[0] + i * lsize
            lid = struct.unpack_from('<H', h, o)[0]
            ptrs = struct.unpack_from(f'<{(lsize - 10) // 4}i', h, o + 10)
            self.langtables.append((lid, ptrs))
        self.lang = 0
        self.sections = []
        for i in range(sections[1]):
            o = sections[0] + 1048 * i
            name_ptr, itypes, flags, code, code_size, size_kb = struct.unpack_from('<iiiiii', h, o)
            self.sections.append(dict(name=self.string(name_ptr), flags=flags, code=code, code_size=code_size,
                                      size_kb=size_kb))

    # --- strings -------------------------------------------------------------------------------------------------------
    def raw_string(self, off):
        e = self.strtab.index(b'\0', off)
        return self.strtab[off:e]

    def string(self, p, depth=0):
        """decoded string of parameter p (negative = language string)"""
        if p < 0:
            if not self.langtables:
                return f'$(LSTR_{-(p + 1)})'
            ptrs = self.langtables[self.lang][1]
            idx = -(p + 1)
            if idx >= len(ptrs) or depth > 2:
                return f'$(LSTR_{idx})'
            return self.string(ptrs[idx], depth + 1)
        s = self.raw_string(p)
        out = []
        i = 0
        while i < len(s):
            c = s[i]
            if c >= 252 and i + 2 < len(s) + 1:
                if c == 252:
                    out.append(chr(s[i + 1]))
                    i += 2
                    continue
                b0, b1 = s[i + 1], s[i + 2]
                v = (b0 & 0x7f) | ((b1 & 0x7f) << 7)
                if c == 253:
                    out.append('$' + (VARS[v] if v < len(VARS) else f'_v{v}'))
                elif c == 254:
                    name = CSIDL.get(b0 & 0x7f) or CSIDL.get(b1 & 0x7f)
                    out.append('$' + (name or f'SHELL({b0:#x},{b1:#x})'))
                else:
                    if depth > 2:
                        out.append(f'$(LSTR_{v})')
                    else:
                        out.append(self.string(-(v + 1), depth + 1))
                i += 3
                continue
            out.append(bytes([c]).decode('cp1252', 'replace'))
            i += 1
        return ''.join(out)

    # --- script --------------------------------------------------------------------------------------------------------
    def labels(self):
        """entry index -> label name: functions, sections, jump targets"""
        lab = {}
        for i, cb in enumerate(self.callbacks):
            if cb >= 0:
                lab[cb] = f'Function {CALLBACKS[i]}'
        for i, s in enumerate(self.sections):
            if s['code_size']:
                lab.setdefault(s['code'], f'Section {i} "{s["name"]}"')
        for i, (op, *p) in enumerate(self.entries):
            if op < len(OPS):
                for role, v in zip(OPS[op][1], p):
                    if role == 'j' and v > 0:
                        if op == OP['Call'] or op == OP['GetFunctionAddr']:
                            lab.setdefault(v - 1, f'Function func_{v - 1}')
                        else:
                            lab.setdefault(v - 1, f'label_{v - 1}')
        return lab

    def fmt_param(self, op, role, v):
        if role == 's':
            return repr(self.string(v)) if v else "''"
        if role == 'v':
            return '$' + (VARS[v] if 0 <= v < len(VARS) else f'_v{v}')
        if role == 'j':
            return f'->{v - 1}' if v > 0 else ('next' if v == 0 else f'->[${VARS[-v - 1] if -v - 1 < len(VARS) else -v}]')
        if role == 'r':
            return ROOTS.get(v & 0xffffffff, f'{v:#x}')
        return str(v)

    def disassemble(self):
        lab = self.labels()
        out = []
        for i, (op, *p) in enumerate(self.entries):
            if i in lab:
                out.append('')
                out.append(f'{lab[i]}:')
            if op >= len(OPS):
                out.append(f'  {i:4d}  op{op} {p}')
                continue
            name, roles = OPS[op]
            if op == OP['Push']:
                if p[2]:
                    name, args = 'Exch', [str(p[2])]
                elif p[1]:
                    name, args = 'Pop', [self.fmt_param(op, 'v', p[0])]
                else:
                    name, args = 'Push', [self.fmt_param(op, 's', p[0])]
            elif op == OP['SendMessage']:
                args = [self.fmt_param(op, r, v) for r, v in zip('vssss', p)] + [str(p[5])]
                if p[0] < 0:
                    args[0] = '-'
            elif op == OP['WriteReg']:
                args = [self.fmt_param(op, r, v) for r, v in zip('rsss', p)]
                args.append({1: 'REG_EXPAND_SZ' if p[5] == 2 else 'REG_SZ', 3: 'REG_BINARY', 4: 'REG_DWORD'}.get(p[4], str(p[4])))
            elif op == OP['File']:
                args = [f'overwrite={p[0] & 7}', self.fmt_param(op, 's', p[1]), f'data@{p[2]}']
            else:
                args = [self.fmt_param(op, r, v) for r, v in zip(roles, p)]
            out.append(f'  {i:4d}  {name:<26} ' + ', '.join(args))
        return out

    def files(self):
        """[(entry index, outdir, name, data offset)] of every File instruction, $OUTDIR tracked linearly"""
        res = []
        outdir = '$INSTDIR'
        for i, (op, *p) in enumerate(self.entries):
            if op == OP['CreateDirectory'] and p[1]:
                outdir = self.string(p[0])
            elif op == OP['File']:
                res.append((i, outdir, self.string(p[1]), p[2]))
        return res
