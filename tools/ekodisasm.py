#!/usr/bin/env python3
# ekodisasm.py - disassembler for the "EKO CODE" script bytecode of Strawberry Shortcake (StrawData/<level>/code).
# Ported from jjmhalew/WoodyRE tools/ekodisasm.py (GPL-3.0-or-later). Changes: the 65-slot opcode table of
# Strawberry.exe (VM::InitOpcodes 0x4480f0, docs/VM.md), op 64 SENDNOW, stricter checks (operand index ranges, the
# 0xFADEFADE marker, the watcher lists ending where the next table starts), --stats.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: ekodisasm.py [CODE_FILE | DATA_DIR] [OUT_DIR] [--stats]
  default DATA_DIR: game/StrawData. With OUT_DIR, writes <level>.ekoasm there (keep it under out/: it is game code).
  --stats: opcode counts and the SEND/SENDNOW message ids over all files.

File format (little-endian uint32 words; word indices from the start of the file; docs/VM.md §1):
  0-1   "EKO CODE"
  2,3   nobj, object table offset (always 12); each entry is the object's start relative to the code base
  4,5   nvars, vars_off   8-byte entries (value, runtime pointer), then per variable a watcher list [count][obj...]
  6,7   nvol, vol_off     16-byte entries, then per volume a watcher list
  8,9   nstr, str_off     nstr pointers (filled at load time), then the C strings
  10,11 ncol, col_off     12-byte entries, then per collision a watcher list
  code base = 12 + nobj; the code runs up to vars_off. Word col_off-1 is 0xFADEFADE, the last word the compiler
  version (6, checked by VM::LoadCode 0x447b20 against the emulator's 6).
"""
import os
import struct
import sys
from collections import Counter

# opcode: (mnemonic, operand words, description). Handlers: docs/VM.md §3.
OPS = {
    0:  ("NOP", 0, ""),
    1:  ("HANG", 0, "returns the same pc (unused)"),
    2:  ("END", 0, "stop this run"),
    3:  ("PUSH", 1, "push immediate"),
    4:  ("PUSHSTR", 1, "push string[n]"),
    5:  ("PUSHVAR", 1, "push var[n]"),
    6:  ("STOREVAR", 1, "var[n] = pop (wakes watchers)"),
    7:  ("ADD", 0, ""),
    8:  ("SUB", 0, ""),
    9:  ("MUL", 0, ""),
    10: ("DIV", 0, ""),
    11: ("NEG", 0, ""),
    12: ("TOBOOL", 0, "bpush(pop != 0)"),
    13: ("EQ", 0, "bpush(a == b)"),
    14: ("NE", 0, ""),
    15: ("GT", 0, ""),
    16: ("GE", 0, ""),
    17: ("LT", 0, ""),
    18: ("LE", 0, ""),
    19: ("OR", 0, "bool or"),
    20: ("AND", 0, "bool and"),
    21: ("NOT", 0, "bool not"),
    22: ("JMP", 1, "pc = base + n"),
    23: ("JF", 1, "if !bpop: pc = base + n"),
    24: ("DELAY", 2, "run base+b after a hundredths of a second"),
    25: ("SKIP1", 1, "nop with one operand"),
    26: ("DURING", 2, "run base+b every tick for a hundredths of a second"),
    27: ("PUSHTIME", 0, "push the current time"),
    28: ("SEND", 1, "pop n values; queue message {id=first, args=rest}"),
    29: ("VOL_FLAG5", 1, "bpush(volume[n].flags bit 5)"),
    30: ("VOL_STATE", 1, "bpush(volume[n].flags == 0 || flags & 9)"),
    31: ("VOL_FLAG4", 1, ""),
    32: ("VOL_FLAG3", 1, ""),
    33: ("VOL_COUNT", 1, "push volume[n].count"),
    34: ("FOREACH", 2, "for each actor in volume[a]: this = actor; run body; end at base+b"),
    35: ("PUSHGLOBAL", 1, "push global[n] (0 = this)"),
    36: ("STOREGLOBAL", 1, ""),
    37: ("VOL_HAS", 2, "bpush(actor b in volume[a], flags&4/0x24)"),
    38: ("VOL_HASNOT", 2, "bpush(actor b not in volume[a])"),
    39: ("COL_FLAG5", 1, "collision[n] flags bit 5"),
    40: ("COL_FLAG4", 1, ""),
    41: ("COL_FLAG6", 1, ""),
    42: ("COL_FLAG3", 1, ""),
    43: ("JMPPOP", 0, "pc = base + pop"),
    44: ("VOL_SEQ", 2, "bpush(volume[b].time - volume[a].time == 1)"),
    45: ("VOL_ACTOR_F2", 2, "bpush(actor b in volume[a] with flag 2)"),
    46: ("VOL_ACTOR_F1", 2, "bpush(actor b in volume[a] with flag 1)"),
    47: ("INVALID", 0, "default handler: stop"),
    48: ("VOL_FLAG6", 1, ""),
    49: ("VOL_FLAG2", 1, ""),
    50: ("VOL_ALL_F1", 1, "bpush(all actors in volume[n] have flag 1)"),
    51: ("COL_B3_BIT0", 1, ""),
    52: ("COL_B2_BIT0", 1, ""),
    53: ("COL_ALL_F4", 1, ""),
    54: ("COL_ACTOR_F2", 2, ""),
    55: ("COL_ACTOR_F4", 2, ""),
    56: ("COL_ACTOR_F1", 2, ""),
    57: ("CUT", 1, "keyword 'cut' (unimplemented): bpush(0)"),
    58: ("MSGTEST", 1, "bpush(pop & msgmask[obj n])"),
    59: ("MSGCLEAR", 1, "msgmask[obj n] = 0"),
    60: ("VOL_PAIR", 3, "bpush(actor c in volume[a] f1 and in volume[b] f4)"),
    61: ("DELAYPOP", 1, "run base+n after pop hundredths of a second"),
    62: ("RANDOM", 0, "push rand() % pop"),
    63: ("INVALID63", 0, "default handler: stop"),
    64: ("SENDNOW", 1, "pop n values; hand message {id=first, args=rest} to the game at once (new in Strawberry)"),
}
NAME2OP = {v[0]: k for k, v in OPS.items()}

# which table an operand indexes, per opcode: v = volume, c = collision, s = string, var = variable, t = code target
OPERAND_KIND = {
    "PUSHSTR": ("s",), "PUSHVAR": ("var",), "STOREVAR": ("var",),
    "JMP": ("t",), "JF": ("t",), "DELAY": (None, "t"), "DURING": (None, "t"), "DELAYPOP": ("t",),
    "FOREACH": ("v", "t"), "VOL_FLAG5": ("v",), "VOL_STATE": ("v",), "VOL_FLAG4": ("v",), "VOL_FLAG3": ("v",),
    "VOL_COUNT": ("v",), "VOL_HAS": ("v", None), "VOL_HASNOT": ("v", None), "VOL_SEQ": ("v", "v"),
    "VOL_ACTOR_F2": ("v", None), "VOL_ACTOR_F1": ("v", None), "VOL_FLAG6": ("v",), "VOL_FLAG2": ("v",),
    "VOL_ALL_F1": ("v",), "VOL_PAIR": ("v", "v", None),
    "COL_FLAG5": ("c",), "COL_FLAG4": ("c",), "COL_FLAG6": ("c",), "COL_FLAG3": ("c",), "COL_B3_BIT0": ("c",),
    "COL_B2_BIT0": ("c",), "COL_ALL_F4": ("c",), "COL_ACTOR_F2": ("c", None), "COL_ACTOR_F4": ("c", None),
    "COL_ACTOR_F1": ("c", None), "MSGTEST": ("o",), "MSGCLEAR": ("o",),
}


class Code:
    """A parsed code file: header, tables, watcher lists, strings."""

    def __init__(self, path):
        d = open(path, 'rb').read()
        if d[:8] != b'EKO CODE':
            raise ValueError("%s: not an EKO CODE file" % path)
        self.path = path
        self.level = os.path.basename(os.path.dirname(os.path.abspath(path)))
        n = len(d) // 4
        self.w = w = list(struct.unpack('<%dI' % n, d[:n * 4]))
        self.problems = []
        if len(d) % 4:
            self.problems.append("file size %d is not a multiple of 4" % len(d))
        self.nobj, tab = w[2], w[3]
        self.nvars, self.vars_off = w[4], w[5]
        self.nvol, self.vol_off = w[6], w[7]
        self.nstr, self.str_off = w[8], w[9]
        self.ncol, self.col_off = w[10], w[11]
        self.version = w[-1]
        if tab != 12:
            self.problems.append("object table at word %d, not 12" % tab)
        self.base = tab + self.nobj
        self.objs = [w[tab + i] for i in range(self.nobj)]
        self.code_len = self.vars_off - self.base
        if w[self.col_off - 1] != 0xFADEFADE:
            self.problems.append("word col_off-1 = 0x%x, not 0xFADEFADE" % w[self.col_off - 1])
        self.var_watch = self._watchers(self.vars_off + 2 * self.nvars, self.nvars, self.vol_off, "vars")
        self.vol_watch = self._watchers(self.vol_off + 4 * self.nvol, self.nvol, self.str_off, "volumes")
        self.col_watch = self._watchers(self.col_off + 3 * self.ncol, self.ncol, len(w) - 1, "collisions")
        self.strings = []
        if self.nstr:
            raw = d[(self.str_off + self.nstr) * 4:(self.col_off - 1) * 4]
            # 0x447d8c: each string ends at its NUL, and the NULs that pad it to a word are skipped
            self.strings = [p.decode('latin1') for p in raw.split(b'\0') if p][:self.nstr]
            if len(self.strings) < self.nstr:
                self.problems.append("only %d of %d strings" % (len(self.strings), self.nstr))

    def _watchers(self, pos, count, limit, what):
        out = []
        for i in range(count):
            cnt = self.w[pos]
            lst = self.w[pos + 1:pos + 1 + cnt]
            pos += 1 + cnt
            bad = [o for o in lst if o >= self.nobj]
            if bad:
                self.problems.append("%s[%d] watcher ids out of range: %s" % (what, i, bad))
            out.append(lst)
        # the vars and volumes lists end where the next table starts; the string block and the collision lists
        # are followed by padding/marker words, so only overruns count there
        if pos > limit or (what in ("vars", "volumes") and pos != limit):
            self.problems.append("%s watcher lists end at word %d, next table at %d" % (what, pos, limit))
        return out

    def object_bounds(self):
        starts = sorted(set(self.objs)) + [self.code_len]
        return {s: starts[i + 1] for i, s in enumerate(starts[:-1])}

    def decode(self, start, end):
        """Yield (pc, op, name, args) from start to end (relative to the code base)."""
        w, b = self.w, self.base
        pc = start
        while pc < end:
            op = w[b + pc]
            if op not in OPS:
                yield pc, op, None, []
                pc += 1
                continue
            name, nargs, _ = OPS[op]
            yield pc, op, name, w[b + pc + 1:b + pc + 1 + nargs]
            pc += 1 + nargs


def fmt_val(v):
    return "0x%x" % v if v >= 0x01000000 else str(v)


def check_operands(c, name, args):
    """Return a list of problems with this instruction's operands."""
    lim = {"v": c.nvol, "c": c.ncol, "s": c.nstr, "var": c.nvars, "t": c.code_len + 1, "o": c.nobj}
    out = []
    for kind, a in zip(OPERAND_KIND.get(name, ()), args):
        if kind and not (0 <= a < lim[kind]):
            out.append("%s operand %d out of range (< %d)" % (kind, a, lim[kind]))
    return out


def disasm(path, out, stats=None):
    c = Code(path)
    errors = list(c.problems)
    if c.version != 6:
        errors.append("compiler version %d (the exe wants 6)" % c.version)
    if out:
        out.write("; %s\n; objects=%d vars=%d volumes=%d strings=%d collisions=%d code_base=word %d code_len=%d "
                  "compiler v%d\n" % (c.level, c.nobj, c.nvars, c.nvol, c.nstr, c.ncol, c.base, c.code_len, c.version))
        for i, lst in enumerate(c.var_watch):
            out.write("; var[%d] watchers(%d): %s\n" % (i, len(lst), " ".join(map(str, lst))))
        for i, s in enumerate(c.strings):
            out.write("; str[%d] = %r\n" % (i, s))
    bounds = c.object_bounds()
    for oi, start in enumerate(c.objs):
        end = bounds.get(start, c.code_len)
        if out:
            out.write("\n; ---- object %d  (words %d..%d, abs %d..%d) ----\n"
                      % (oi, start, end - 1, c.base + start, c.base + end - 1))
        first = True
        last_end = start
        for pc, op, name, args in c.decode(start, end):
            last_end = pc + 1 + len(args)
            if name is None:
                errors.append("object %d pc %d: unknown opcode %d" % (oi, pc, op))
                if out:
                    out.write("%6d: ??? %d\n" % (pc, op))
                continue
            if first and name != "JMP":
                errors.append("object %d does not start with JMP" % oi)
            first = False
            txt = "%6d: %-12s %s" % (pc, name, " ".join(fmt_val(a) for a in args))
            probs = check_operands(c, name, args)
            if probs:
                txt += "   ; " + "; ".join(probs)
                errors += ["object %d pc %d %s: %s" % (oi, pc, name, p) for p in probs]
            elif name == "PUSHSTR":
                txt += "   ; %r" % c.strings[args[0]]
            if out:
                out.write(txt + "\n")
            if stats is not None:
                stats['ops'][name] += 1
        if last_end != end:
            errors.append("object %d overran its end by %d words" % (oi, last_end - end))
    if stats is not None:
        collect_messages(c, stats)
    return c, errors


def collect_messages(c, stats):
    """Message ids of SEND/SENDNOW: the PUSH n words before the send that the send pops first (the id is pushed
    first, so it is the deepest of the n values). Only straight-line PUSH runs are resolved."""
    bounds = c.object_bounds()
    for start in sorted(bounds):
        ins = list(c.decode(start, bounds[start]))
        for i, (pc, op, name, args) in enumerate(ins):
            if name not in ("SEND", "SENDNOW"):
                continue
            n = args[0]
            # walk back over n pushes; each value-producing instruction counts once
            j, depth, idv = i - 1, 0, None
            while j >= 0 and depth < n:
                nm, a = ins[j][2], ins[j][3]
                if nm in ("PUSH", "PUSHVAR", "PUSHSTR", "PUSHGLOBAL", "PUSHTIME", "VOL_COUNT"):
                    depth += 1
                    if depth == n and nm == "PUSH":
                        idv = a[0]
                else:
                    break
                j -= 1
            stats[name][idv if depth == n else None] += 1


def default_data_dir():
    here = os.path.dirname(os.path.abspath(__file__))
    return os.path.join(os.path.dirname(here), "game", "StrawData")


def code_paths(src):
    if os.path.isdir(src):
        return [os.path.join(src, lvl, 'code') for lvl in sorted(os.listdir(src))
                if os.path.exists(os.path.join(src, lvl, 'code'))]
    return [src]


def main(argv):
    if any(a in ("-h", "--help") for a in argv):
        print(__doc__)
        return 0
    want_stats = "--stats" in argv
    argv = [a for a in argv if a != "--stats"]
    src = argv[0] if argv else default_data_dir()
    outdir = argv[1] if len(argv) > 1 else None
    stats = {'ops': Counter(), 'SEND': Counter(), 'SENDNOW': Counter()} if want_stats else None
    total = 0
    for p in code_paths(src):
        lvl = os.path.basename(os.path.dirname(os.path.abspath(p)))
        f = None
        if outdir:
            os.makedirs(outdir, exist_ok=True)
            f = open(os.path.join(outdir, lvl + '.ekoasm'), 'w', encoding='utf-8', newline='\n')
        elif len(code_paths(src)) == 1 and not want_stats:
            f = sys.stdout
        c, errs = disasm(p, f, stats)
        if f and f is not sys.stdout:
            f.close()
        total += len(errs)
        if f is not sys.stdout:
            print("%-10s objects=%-5d vars=%-4d volumes=%-5d strings=%-3d collisions=%-3d errors=%d"
                  % (lvl, c.nobj, c.nvars, c.nvol, c.nstr, c.ncol, len(errs)))
        for e in errs[:20]:
            print("   ", e, file=sys.stderr)
    if stats:
        print("\nopcodes:")
        for k, v in sorted(stats['ops'].items(), key=lambda kv: NAME2OP[kv[0]]):
            print("  %2d %-13s %7d" % (NAME2OP[k], k, v))
        unused = [OPS[o][0] for o in OPS if OPS[o][0] not in stats['ops']]
        print("  unused:", " ".join(unused))
        for kind in ("SEND", "SENDNOW"):
            print("\n%s message ids (id: count; None = not a constant):" % kind)
            items = sorted(stats[kind].items(), key=lambda kv: (kv[0] is None, kv[0] or 0))
            print("  " + "  ".join("%s:%d" % kv for kv in items))
    print("total errors", total)
    return 1 if total else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
