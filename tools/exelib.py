#!/usr/bin/env python3
# exelib.py - shared PE + disassembly analysis of Strawberry.exe (MSVC 6, PE32, no relocations) for the Phase 2 tools.
# Ported and extended from jjmhalew/WoodyRE tools/disasm.py, exe_tables.py and classmap.py (GPL-3.0-or-later), where each
# tool loaded the PE and found functions on its own (after ret + padding). Here one pass finds:
#   - switch jump tables and their byte index tables inside .text (data, not code),
#   - function starts from the entry point, direct call targets, code pointers in .rdata/.data (vtables, callbacks),
#     code addresses pushed or moved as immediates (WndProc, thread and atexit callbacks) and code after padding,
#   - the end of the game code and the start of the statically linked MSVC 6 runtime (CRT_START, see docs/ANALYSE.md).
# The result is cached in out/ (it holds addresses of the original, never its bytes), keyed by the exe's SHA-1.
# SPDX-License-Identifier: GPL-3.0-or-later
import bisect
import collections
import hashlib
import json
import os
import re
import struct
import sys

import pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_32

try:                                    # the original's strings are latin-1 (French accents): never fail on output
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
except (AttributeError, ValueError):
    pass

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_EXE = os.path.join(ROOT, 'game', 'Strawberry.exe')
OUT = os.path.join(ROOT, 'out')
KNOWN_SHA1 = '91893096da02be870caa3ed69d6550775e8de36e'   # FR/Nordic disc (ROADMAP §2.2)
CACHE_VERSION = 5

# Layout of .text (docs/ANALYSE.md §2). The statically linked MSVC 6 runtime (LIBCMT) sits in the middle: the game and
# Cactus engine objects come before it, and a second run of game objects after it, then the DirectInput data formats
# that dinput8.lib puts in .text, then the C++ EH unwind funclets (.text$x) of the whole program.
CRT_START, CRT_END = 0x49dc20, 0x4a9a90
EH_START = 0x4b7e70          # first unwind funclet; to the end of .text
REGIONS = [  # (start, end, name); end None = end of .text
    (0x401000, CRT_START, 'game'),
    (CRT_START, CRT_END, 'crt'),
    (CRT_END, EH_START, 'game'),
    (EH_START, None, 'eh'),
]

# MSVC 6 runtime functions the game calls (identified by their code; ANALYSE.md §4). Names as in the CRT sources.
CRT_NAMES = {
    0x49dc9d: 'exit', 0x49dd72: 'system', 0x49de08: '_spawnl', 0x49deb1: '__CxxFrameHandler',
    0x49e110: '_chkstk', 0x49e22e: 'sprintf', 0x49e280: '_ftol', 0x49e2a7: 'operator delete',
    0x49e2b2: 'operator new', 0x49e2c9: 'fread', 0x49e3b1: 'fclose', 0x49e407: 'fwrite', 0x49e511: '_fsopen',
    0x49e531: 'fopen', 0x49e544: 'floor', 0x49e613: 'WinMainCRTStartup',
    0x49e752: "`eh vector constructor iterator'", 0x49e841: 'atexit', 0x49e882: "`eh vector destructor iterator'",
    0x49e960: 'qsort', 0x49eb2e: 'vsprintf', 0x49eb80: 'strncpy', 0x49ec7e: 'srand', 0x49ec88: 'rand',
    0x49ecba: '_CIfmod', 0x49ece2: 'free', 0x49ed4b: 'malloc', 0x49ed5d: '_nh_malloc', 0x49edfd: 'fflush',
    0x49ef0a: 'fseek', 0x49ef96: 'ftell', 0x49f0f0: '_CIacos', 0x49f1c0: '_CIpow',
}

_HEX = re.compile(r'0x([0-9a-f]+)')


# game functions with an established role (docs/ANALYSE.md). Names are ours, not Eko's, except where a string gives
# the class (CCactus*).
GAME_NAMES = {
    0x401880: 'ReadGeneralCfg', 0x4019e0: 'WriteGeneralCfg', 0x401b20: 'Game::DeferMessage',
    0x401b70: 'Game::RetryDeferredMessages', 0x401bc0: 'Game::CancelDeferred(msg 6)', 0x401c40: 'Game::RouteMessage',
    0x401f20: 'App::BootStep', 0x402190: 'App::Frame', 0x402470: 'App::UpdateTime', 0x402600: 'Game::VMFrame',
    0x402640: 'Game::DrainMessages', 0x403000: 'Game::Frame', 0x403360: 'App::App', 0x4036f0: 'Game::OnSendNow',
    0x403ca0: 'MainInit', 0x404ea0: 'SetTypeInstance', 0x406b20: 'LoadLevel', 0x406e30: 'MainLoad',
    0x406ff0: 'LoadMocap', 0x4066e0: 'App::ChangeLevel', 0x406760: 'App::EnterLevel',
    0x407910: 'App::RequestLevel', 0x407c70: 'App::NextLevel', 0x409980: 'LevelDialog::Browse (dev)',
    0x409a50: 'LevelDialog::Fill (dev)', 0x409ae0: 'LevelDialog::Proc (dev)', 0x409e00: 'LevelDialog (dev)',
    0x44dc60: 'Menu::CurrentPage', 0x44dca0: 'Menu::GoToPage', 0x44fce0: 'Settings::Defaults',
    0x44fdf0: 'Settings::Load', 0x408000: 'App::StateMachine', 0x4094d0: 'WinMain', 0x409730: 'CreateMainWindow',
    0x4098e0: 'CreateApp', 0x409e30: 'WndProc', 0x419f20: 'Renderer::Renderer', 0x419ff0: 'Renderer::Init',
    0x41a4e0: 'Renderer::CreateDevice', 0x41b110: 'Renderer::Reset', 0x41ffb0: 'Rand::Seed',
    0x421020: 'MessageHub::ToInstance', 0x421030: 'MessageHub::ProcessMessage', 0x427b00: 'CCactusPCShaders::Init',
    0x427b70: 'CCactusPCShaders::InitVertexDeclarations', 0x427c20: 'CCactusPCShaders::InitVertexShaders',
    0x427ce0: 'CCactusPCShaders::InitPixelShaders', 0x427da0: 'CCactusPCShaders::SetShader',
    0x42de10: 'DebugPrint (empty)', 0x42fc40: 'Sound::InitDirectSound', 0x432fb0: 'Video::Play',
    0x435ec0: 'Clock::Init', 0x435ef0: 'Clock::Delta', 0x447850: 'VM::Wake', 0x447880: 'VM::Tick',
    0x447980: 'VM::SwapWakeLists', 0x4479b0: 'VM::CompareObj (qsort)', 0x4479c0: 'VM::RunDelays',
    0x447a10: 'VM::RunDurings', 0x447a60: 'VM::ClearChangedVolumes', 0x447ac0: 'VM::ClearChangedCollisions',
    0x447b20: 'VM::LoadCode', 0x447bf0: 'VM::BuildTables', 0x447e60: 'VM::InitPass1', 0x447fa0: 'VM::InitNext',
    0x4480b0: 'VM::Step', 0x4480f0: 'VM::InitOpcodes', 0x448380: 'VM::Op_PUSH', 0x4483a0: 'VM::Op_PUSHSTR',
    0x4483d0: 'VM::Op_PUSHVAR', 0x448400: 'VM::Op_STOREVAR', 0x448430: 'VM::Op_ADD', 0x448460: 'VM::Op_SUB',
    0x448490: 'VM::Op_MUL', 0x4484c0: 'VM::Op_DIV', 0x4484f0: 'VM::Op_NEG', 0x448510: 'VM::Op_TOBOOL',
    0x448550: 'VM::Op_EQ', 0x448590: 'VM::Op_NE', 0x4485d0: 'VM::Op_GT', 0x448610: 'VM::Op_GE', 0x448650: 'VM::Op_LT',
    0x448690: 'VM::Op_LE', 0x4486d0: 'VM::Op_OR', 0x448720: 'VM::Op_AND', 0x448770: 'VM::Op_NOT',
    0x448790: 'VM::Op_JF', 0x4487c0: 'VM::Op_JMP', 0x4487e0: 'VM::Op_DELAY', 0x448810: 'VM::Op_DELAYPOP',
    0x448850: 'VM::Op_DURING', 0x448880: 'VM::Op_PUSHTIME', 0x4488a0: 'VM::Op_SKIP1',
    0x4488b0: 'VM::Op_Default (END, INVALID)', 0x4488d0: 'VM::Op_HANG', 0x4488e0: 'VM::Op_NOP',
    0x4488f0: 'VM::Op_SEND', 0x448970: 'VM::Op_SENDNOW', 0x4489e0: 'VM::Op_VOL_FLAG5', 0x448a20: 'VM::Op_VOL_HAS',
    0x448aa0: 'VM::Op_VOL_STATE', 0x448b00: 'VM::Op_VOL_HASNOT', 0x448b70: 'VM::Op_VOL_ACTOR_F2',
    0x448be0: 'VM::Op_VOL_ACTOR_F1', 0x448c50: 'VM::Op_VOL_FLAG4', 0x448c90: 'VM::Op_VOL_FLAG3',
    0x448cd0: 'VM::Op_VOL_COUNT', 0x448d10: 'VM::Op_PUSHGLOBAL', 0x448d40: 'VM::Op_STOREGLOBAL',
    0x448d70: 'VM::Op_FOREACH', 0x448dd0: 'VM::Op_COL_FLAG5', 0x448e10: 'VM::Op_COL_FLAG6',
    0x448e50: 'VM::Op_COL_FLAG4', 0x448e90: 'VM::Op_COL_ACTOR_F2', 0x448f00: 'VM::Op_COL_ACTOR_F4',
    0x448f70: 'VM::Op_COL_ACTOR_F1', 0x448fe0: 'VM::Op_COL_FLAG3', 0x449020: 'VM::Op_JMPPOP',
    0x449040: 'VM::Op_VOL_SEQ', 0x4490a0: 'VM::Op_VOL_PAIR', 0x449140: 'VM::Op_VOL_FLAG6',
    0x449180: 'VM::Op_VOL_FLAG2', 0x4491c0: 'VM::Op_VOL_ALL_F1', 0x449210: 'VM::Op_COL_B3_BIT0',
    0x449250: 'VM::Op_COL_B2_BIT0', 0x449280: 'VM::Op_COL_ALL_F4', 0x4492d0: 'VM::Op_CUT', 0x449310: 'VM::Op_MSGTEST',
    0x449360: 'VM::Op_MSGCLEAR', 0x449390: 'VM::Op_RANDOM', 0x4493e0: 'VM::SetVar', 0x449410: 'VM::VarEntry',
    0x449430: 'VM::WakeVarWatchers', 0x449460: 'VM::Volume', 0x449470: 'VM::VolumeChanged', 0x4494e0: 'VM::Collision',
    0x449500: 'VM::CollisionChanged', 0x449570: 'VM::VolumeHasActor', 0x4495a0: 'VM::MsgMaskSet',
    0x4495e0: 'VM::MsgMaskClear', 0x449620: 'VM::TickStats', 0x449730: 'VM::ActorLeaveAll', 0x449790: 'VM::SetTime',
    0x4497a0: 'VM::ObjectOf', 0x4497d0: 'VM::ObjectCount', 0x4497e0: 'VM::RemarkPersoVolumes',
    0x449820: 'VM::SetSendNow', 0x449830: 'VM::SendNow', 0x449840: 'VM::EngineCallback', 0x449880: 'VM::QueueAlloc',
    0x4498d0: 'VM::QueueCount', 0x4498e0: 'VM::QueueGet', 0x4498f0: 'VM::QueueReset', 0x449900: 'VM::CbSetVar(100)',
    0x449950: 'VM::CbVolEnter(101)', 0x4499c0: 'VM::CbVolIn(103)', 0x449a20: 'VM::CbVolLeave(102)',
    0x449a80: 'VM::InitCallbacks', 0x449ab0: 'VM::PersoVolEnter', 0x449af0: 'VM::PersoVolIn',
    0x449b30: 'VM::PersoVolLeave', 0x449b70: 'VM::PersoColPress', 0x449bb0: 'VM::PersoColIn',
    0x449bf0: 'VM::PersoColUnpress', 0x449c30: 'VM::ColPress', 0x449c70: 'VM::ColIn', 0x449cb0: 'VM::ColUnpress',
    0x449cf0: 'VM::ResetDelays', 0x449d40: 'VM::DelayAdd', 0x449d90: 'VM::DelayInsertSorted',
    0x449dd0: 'VM::DelayPopExpired', 0x449e40: 'VM::CancelDelays', 0x449f30: 'VM::ActorListAdd',
    0x449f50: 'VM::ActorListRemoveFlagged', 0x44a010: 'VM::ResetDurings', 0x44a060: 'VM::DuringAdd',
    0x44a0a0: 'VM::DuringInsertHead', 0x44a0c0: 'VM::DuringRewind', 0x44a0d0: 'VM::DuringNext',
    0x44a150: 'Volume::Enter', 0x44a190: 'Volume::In', 0x44a1d0: 'Volume::Leave', 0x44a210: 'Volume::HasActorF1',
    0x44a240: 'Volume::PersoEnter', 0x44a290: 'Volume::PersoIn', 0x44a2b0: 'Volume::PersoLeave',
    0x44a2f0: 'Volume::ClearFlags', 0x44a320: 'Volume::RemoveLeft', 0x44a350: 'Collision::Press',
    0x44a380: 'Collision::In', 0x44a3c0: 'Collision::Unpress', 0x44a400: 'Collision::PersoPress',
    0x44a440: 'Collision::PersoIn', 0x44a460: 'Collision::PersoUnpress', 0x44a4a0: 'Collision::ClearFlags',
    0x44a4d0: 'Collision::RemoveReleased', 0x44ddc0: 'MenuWidget::Input', 0x484210: 'Input::Pressed',
    0x484260: 'Input::Held', 0x4845f0: 'Input::CreateDirectInput', 0x4847e0: 'Keyboard::Poll',
}


def find_exe(path=None):
    p = path or os.environ.get('STRAWBERRY_EXE') or DEFAULT_EXE
    if not os.path.isfile(p):
        raise SystemExit('Strawberry.exe not found at %s (install the game into game/ with tools/devinstall.py or '
                         'StrawberryRE.exe --install, or pass the path / set STRAWBERRY_EXE)' % p)
    return p


class Exe:
    def __init__(self, path=None):
        self.path = find_exe(path)
        raw = open(self.path, 'rb').read()
        self.sha1 = hashlib.sha1(raw).hexdigest()
        self.pe = pe = pefile.PE(data=raw)
        self.img = pe.OPTIONAL_HEADER.ImageBase
        self.mem = pe.get_memory_mapped_image()
        self.end = self.img + pe.OPTIONAL_HEADER.SizeOfImage
        self.entry = self.img + pe.OPTIONAL_HEADER.AddressOfEntryPoint
        self.sec = {}
        for s in pe.sections:
            n = s.Name.rstrip(b'\0').decode()
            self.sec[n] = (self.img + s.VirtualAddress, self.img + s.VirtualAddress + s.Misc_VirtualSize)
        self.tstart, self.tend = self.sec['.text']
        self.code = self.mem[self.tstart - self.img:self.tend - self.img]
        self.iat = {}
        for imp in pe.DIRECTORY_ENTRY_IMPORT:
            dll = imp.dll.decode().split('.')[0]
            for i in imp.imports:
                self.iat[i.address] = '%s!%s' % (dll, i.name.decode() if i.name else 'ord%d' % i.ordinal)
        self.md = Cs(CS_ARCH_X86, CS_MODE_32)
        self.md.skipdata = True

    # --- memory
    def ok(self, va):
        return self.img <= va < self.end

    def in_text(self, va):
        return self.tstart <= va < self.tend

    def section_of(self, va):
        for n, (a, b) in self.sec.items():
            if a <= va < b:
                return n
        return None

    def u8(self, va):
        return self.mem[va - self.img]

    def u32(self, va):
        return struct.unpack_from('<I', self.mem, va - self.img)[0]

    def f32(self, va):
        return struct.unpack_from('<f', self.mem, va - self.img)[0]

    def bytes_at(self, va, n):
        return self.mem[va - self.img:va - self.img + n]

    def str_at(self, va, minlen=4, maxlen=200):
        """A NUL-terminated printable string at va (latin-1), else None. The file's own bytes only: .data past the raw
        size is zero in the mapped image."""
        if not self.ok(va) or self.in_text(va):
            return None
        s = self.mem[va - self.img:va - self.img + maxlen]
        m = re.match(rb'[\x20-\x7e\r\n\t\xa0-\xff]+', s)
        if not m or len(m.group(0)) < minlen:
            return None
        e = len(m.group(0))
        if e < len(s) and s[e] != 0:
            return None
        t = m.group(0)
        # floats and other constants also look like short latin-1 runs ('\xcd\xcc\xcc=' = 0.1f): ask for mostly
        # ASCII text that starts like text
        if t[0] >= 0x80 or sum(1 for c in t if chr(c).isalnum() and c < 0x80 or c == 0x20) < max(3, len(t) // 2):
            return None
        return t.decode('latin1')

    def note(self, op_str, mnemonic=''):
        """Annotation for an operand string: imports and strings it references."""
        out = []
        for m in _HEX.findall(op_str):
            v = int(m, 16)
            if v < 0x10000:
                continue
            if v in self.iat:
                out.append(self.iat[v])
            elif self.ok(v) and not self.in_text(v):
                s = self.str_at(v)
                if s:
                    out.append(repr(s if len(s) <= 90 else s[:87] + '...'))
        return out

    def disasm(self, va, n):
        a = va - self.tstart
        return list(self.md.disasm(self.code[a:a + n], va))


class Analysis:
    """Functions, jump tables and call graph of the whole .text. Build with Analysis.load(exe)."""

    def __init__(self, exe):
        self.exe = exe

    # ------------------------------------------------------------------ build
    def _sweep(self, data):
        """Linear sweep of .text that steps over the data ranges (sorted list of (start, end))."""
        exe = self.exe
        ins = []
        pos = exe.tstart
        for s, e in list(data) + [(exe.tend, exe.tend)]:
            if s > pos:
                for i in exe.md.disasm(exe.code[pos - exe.tstart:s - exe.tstart], pos):
                    ins.append((i.address, i.size, i.mnemonic, i.op_str))
            pos = max(pos, e)
        return ins

    def _tables(self, ins):
        """Switch jump tables (jmp dword ptr [r*4 + T]) and byte index tables (mov r8, byte ptr [r + B]) in .text."""
        exe = self.exe
        jt = {}
        bt = {}
        for k, (a, sz, mn, op) in enumerate(ins):
            if mn != 'jmp':
                continue
            m = re.match(r'dword ptr \[(e\w\w)\*4 \+ 0x([0-9a-f]+)\]$', op)
            if not m:
                continue
            t = int(m.group(2), 16)
            if not exe.in_text(t):
                continue
            n = 0
            # how many cases: cmp reg, N before (ja default) when there is no byte table, else max index + 1
            bound = None
            btab = None
            for j in range(k - 1, max(-1, k - 10), -1):
                a2, _, mn2, op2 = ins[j]
                mb = re.match(r'(\w+), byte ptr \[(e\w\w) \+ 0x([0-9a-f]+)\]$', op2)
                if mn2 in ('mov', 'movzx') and mb and btab is None:
                    btab = int(mb.group(3), 16)
                mc = re.match(r'e\w\w, (0x[0-9a-f]+|\d+)$', op2)
                if mn2 == 'cmp' and mc and bound is None:
                    bound = int(mc.group(1), 0) + 1
                    break
            if btab is not None and exe.in_text(btab) and bound:
                idx = exe.bytes_at(btab, bound)
                n = max(idx) + 1
                bt[btab] = (btab + bound, a)
            elif bound:
                n = bound
            else:
                while n < 512 and exe.in_text(exe.u32(t + 4 * n)) and abs(exe.u32(t + 4 * n) - a) < 0x8000:
                    n += 1
            jt[t] = (t + 4 * n, a)
        return jt, bt

    def _didata(self):
        """DIDATAFORMAT {24, 16, flags, size, nobjs, rgodf} structures whose object arrays lie in .text (dinput8.lib's
        c_dfDIKeyboard / c_dfDIJoystick / c_dfDIMouse): data, not code."""
        exe = self.exe
        out = {}
        for m in re.finditer(rb'\x18\x00\x00\x00\x10\x00\x00\x00', exe.mem):
            sz, osz, fl, ds, n, rg = struct.unpack_from('<6I', exe.mem, m.start())
            if exe.in_text(rg) and 0 < n <= 256:
                out[rg] = (rg + 16 * n, exe.img + m.start())
        return out

    def build(self):
        exe = self.exe
        self.di = di = self._didata()
        # pass 1: plain sweep, find tables; pass 2: sweep again around them (until stable)
        data = sorted((s, e) for s, (e, _) in di.items())
        for _ in range(4):
            ins = self._sweep(data)
            jt, bt = self._tables(ins)
            nd = sorted([(s, e) for s, (e, _) in jt.items()] + [(s, e) for s, (e, _) in bt.items()] +
                        [(s, e) for s, (e, _) in di.items()])
            merged = []
            for s, e in nd:
                if merged and s <= merged[-1][1]:
                    merged[-1] = (merged[-1][0], max(e, merged[-1][1]))
                else:
                    merged.append((s, e))
            if merged == data:
                break
            data = merged
        self.jt = {t: list(v) for t, v in jt.items()}
        self.bt = {t: list(v) for t, v in bt.items()}
        self.data = data
        starts = {exe.entry: 'entry'}
        jt_slots = set()
        case_labels = set()
        for t, (e, _) in jt.items():
            for p in range(t, e, 4):
                jt_slots.add(p)
                case_labels.add(exe.u32(p))
        addrs = [i[0] for i in ins]
        aset = set(addrs)
        # import thunks: jmp dword ptr [IAT]
        self.thunks = {}
        for a, sz, mn, op in ins:
            mi = re.match(r'dword ptr \[0x([0-9a-f]+)\]$', op)
            if mn == 'jmp' and mi and int(mi.group(1), 16) in exe.iat:
                self.thunks[a] = int(mi.group(1), 16)
                starts[a] = 'thunk'
        # direct call targets
        for a, sz, mn, op in ins:
            if mn == 'call' and op.startswith('0x'):
                v = int(op, 16)
                if v in aset:
                    starts.setdefault(v, 'call')
        # code pointers in the data sections (vtables, function tables, callbacks)
        ptr_from = collections.defaultdict(list)
        for n in ('.rdata', '.data'):
            s, e = exe.sec[n]
            e = min(e, s + len(exe.mem) - (s - exe.img))
            raw = exe.mem[s - exe.img:e - exe.img]
            for o in range(0, len(raw) - 3, 4):
                v = struct.unpack_from('<I', raw, o)[0]
                if v in aset and v not in case_labels:
                    ptr_from[v].append(s + o)
        for v in ptr_from:
            starts.setdefault(v, 'ptr')
        # code addresses as immediates (push offset fn / mov [x], offset fn)
        for a, sz, mn, op in ins:
            if mn in ('push', 'mov'):
                for m in _HEX.findall(op):
                    v = int(m, 16)
                    if v in aset and v not in case_labels and v != a and exe.in_text(v) and not op.startswith('dword ptr [0x'):
                        if mn == 'mov' and 'ptr' not in op.split(', ')[-1] and op.split(', ')[-1] == '0x%x' % v:
                            starts.setdefault(v, 'imm')
                        elif mn == 'push' and op == '0x%x' % v:
                            starts.setdefault(v, 'imm')
        # code after padding: ret / jmp, then nop or int3 filler, then the next instruction
        pad = False
        after_end = False
        for a, sz, mn, op in ins:
            if mn in ('nop', 'int3'):
                pad = after_end or pad
                continue
            if pad and a not in case_labels:
                starts.setdefault(a, 'pad')
            pad = False
            after_end = mn in ('ret', 'retf') or (mn == 'jmp' and not op.startswith('dword ptr [e'))
        # functions: from each start to the next one
        S = sorted(s for s in starts if s in aset)
        F = {}
        k = 0
        for fi, s in enumerate(S):
            nxt = S[fi + 1] if fi + 1 < len(S) else exe.tend
            while k < len(addrs) and addrs[k] < s:
                k += 1
            j = k
            calls = []
            last = s
            n = 0
            while j < len(addrs) and addrs[j] < nxt:
                a, sz, mn, op = ins[j]
                if mn not in ('nop', 'int3'):
                    n += 1
                    last = a + sz
                if mn == 'call':
                    if op.startswith('0x'):
                        calls.append(int(op, 16))
                    else:
                        mi = re.match(r'dword ptr \[0x([0-9a-f]+)\]$', op)
                        if mi and int(mi.group(1), 16) in exe.iat:
                            calls.append(int(mi.group(1), 16))
                elif mn == 'jmp' and op.startswith('0x'):
                    v = int(op, 16)
                    if v in starts and v != s:      # tail call
                        calls.append(v)
                j += 1
            F[s] = dict(kind=starts[s], n=n, end=last, calls=sorted(set(calls)), ptr=ptr_from.get(s, [])[:8])
        # C++ EH: a function with a try or with locals that have destructors installs a handler stub
        # "mov eax, FuncInfo; jmp __CxxFrameHandler" (push offset stub in its prologue). FuncInfo = {0x19930520,
        # maxState, pUnwindMap{toState, action}[], ...}; the actions are the unwind funclets. Both belong to the
        # function that pushes the stub.
        pushes = collections.defaultdict(set)
        for a, sz, mn, op in ins:
            if mn == 'push' and op.startswith('0x'):
                pushes[int(op, 16)].add(a)
        k_of = {i[0]: k for k, i in enumerate(ins)}
        for s in S:
            k = k_of.get(s)
            if k is None or k + 1 >= len(ins):
                continue
            i0, i1 = ins[k], ins[k + 1]
            m = re.match(r'eax, 0x([0-9a-f]+)$', i0[3])
            if not (i0[2] == 'mov' and m and i1[2] == 'jmp' and i1[3].startswith('0x')):
                continue
            fi = int(m.group(1), 16)
            if not exe.ok(fi) or exe.in_text(fi) or exe.u32(fi) != 0x19930520:
                continue
            parents = {self._owner(S, p) for p in pushes.get(s, ())}
            if len(parents) != 1:
                continue
            parent = parents.pop()
            F[s]['parent'] = parent
            F[s]['kind'] = 'ehstub'
            nstate, umap = exe.u32(fi + 4), exe.u32(fi + 8)
            for j in range(nstate if exe.ok(umap) else 0):
                act = exe.u32(umap + 8 * j + 4)
                if act in F and act != parent:
                    F[act]['parent'] = parent
                    F[act]['kind'] = 'unwind'
        for t, iat in self.thunks.items():
            F[t]['calls'] = [iat]
        self.F = F
        self.addrs = S
        return self

    @staticmethod
    def _owner(S, va):
        k = bisect.bisect_right(S, va) - 1
        return S[k] if k >= 0 else None

    # ------------------------------------------------------------------ cache
    @classmethod
    def load(cls, exe=None, rebuild=False):
        exe = exe or Exe()
        os.makedirs(OUT, exist_ok=True)
        cache = os.path.join(OUT, 'analysis_%s.json' % exe.sha1[:12])
        an = cls(exe)
        if not rebuild and os.path.isfile(cache):
            try:
                j = json.load(open(cache, encoding='utf-8'))
                if j.get('version') == CACHE_VERSION:
                    an.F = {int(k, 16): v for k, v in j['F'].items()}
                    an.jt = {int(k, 16): v for k, v in j['jt'].items()}
                    an.bt = {int(k, 16): v for k, v in j['bt'].items()}
                    an.data = [tuple(x) for x in j['data']]
                    an.thunks = {int(k, 16): v for k, v in j['thunks'].items()}
                    an.addrs = sorted(an.F)
                    an._post()
                    return an
            except (ValueError, KeyError):
                pass
        an.build()
        json.dump(dict(version=CACHE_VERSION, sha1=exe.sha1, F={'%x' % k: v for k, v in an.F.items()},
                       jt={'%x' % k: v for k, v in an.jt.items()}, bt={'%x' % k: v for k, v in an.bt.items()},
                       data=an.data, thunks={'%x' % k: v for k, v in an.thunks.items()}), open(cache, 'w', encoding='utf-8'), separators=(',', ':'))
        an._post()
        return an

    def _post(self):
        self.callers = collections.defaultdict(set)
        for a, f in self.F.items():
            for c in f['calls']:
                self.callers[c].add(a)

    # ------------------------------------------------------------------ queries
    def func_of(self, va):
        k = bisect.bisect_right(self.addrs, va) - 1
        return self.addrs[k] if k >= 0 else None

    def is_crt(self, va):
        return CRT_START <= va < CRT_END

    def region(self, va):
        if va is None:
            return None
        for s, e, n in REGIONS:
            if s <= va < (e or self.exe.tend):
                return n
        return None

    def home(self, f):
        """The function a funclet belongs to (an EH stub or unwind action -> the function that installs it), else f."""
        seen = 0
        if f is None:
            return None
        while 'parent' in self.F.get(f, {}) and seen < 4:
            f = self.F[f]['parent']
            seen += 1
        return f

    def name(self, va):
        if va in CRT_NAMES:
            return CRT_NAMES[va]
        if va in GAME_NAMES:
            return GAME_NAMES[va]
        if va in self.exe.iat:
            return self.exe.iat[va]
        if va in self.thunks:
            return self.exe.iat[self.thunks[va]]
        return 'sub_%x' % va

    def instructions(self, f):
        """capstone instructions of function f (skipping the data ranges)."""
        k = self.addrs.index(f)
        nxt = self.addrs[k + 1] if k + 1 < len(self.addrs) else self.exe.tend
        out = []
        pos = f
        for s, e in self.data:
            if e <= pos or s >= nxt:
                continue
            if s > pos:
                out += self.exe.disasm(pos, s - pos)
            pos = max(pos, e)
        if pos < nxt:
            out += self.exe.disasm(pos, nxt - pos)
        return out

    def data_range_at(self, va):
        for s, e in self.data:
            if s <= va < e:
                return s, e
        return None


def hexarg(s):
    return int(s, 16)
