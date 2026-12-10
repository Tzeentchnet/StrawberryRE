#!/usr/bin/env python3
# frametrace.py - the ORIGINAL Strawberry.exe's first frames of a level, one line a frame: App::UpdateTime's dt and
# clock and App's state, Game::Frame's entry, between tools/vmtrace.py's TICK lines (docs/VM.md 5, the second frame).
# Written for ROADMAP Phase 5.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/frametrace.py LEVEL [--out FILE] [--upto S] [--seconds N] [GAME_DIR]
  Warps to LEVEL (vmtrace.py --level) and writes vmtrace's trace with these lines added while the level's VM time is
  at most S (default 0.4 s):
    # FT UT vm=<VM time> dt=<+0x28> clock=<+0x20> c24=<+0x24> app0=<App+0> f190=<App+0x190>
        App::UpdateTime 0x402470 at 0x402562, after it stored the frame's dt and clocks (the clock +0x10 takes the dt
        only while App+0x190 bit 8 is clear); 'UTskip' at 0x402573, its early return (bits 2 set, 4 clear)
    # FT GameFrame vm=<VM time>   Game::Frame 0x403000's entry
    # FT DIR vm=<VM time> t=<App+0x60> dt=<[0x55a110]>   the music director 0x456c30's entry, in the sound step
        0x402b50 at Game::Frame's end (after its VMFrame set the next tick's time and 0x487a70 the game's dt)
    # FT MPLAY vm=<VM time> id=<music>   the music stream's play 0x42d300
  The TICK lines (VM::Tick) come at the end of each frame's Game::VMFrame."""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vmtrace  # noqa: E402

BP_UT = 0x402562        # App::UpdateTime 0x402470 after +0x20 / +0x24 are stored (esi = App)
BP_UT_SKIP = 0x402573   # its early return
BP_FRAME = 0x403000     # Game::Frame
BP_DIR = 0x456c30       # the music director's tick (ecx = App+0x5c {mode, t})
BP_MPLAY = 0x42d300     # the music stream's play (its first argument the music)
POOL_DT = 0x55a110      # the game's dt of the frame (0x487a70)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default='game')
    ap.add_argument('--out', default=None)
    ap.add_argument('--upto', type=float, default=0.4)
    ap.add_argument('--seconds', type=float, default=25)
    a = ap.parse_args()
    out = a.out or os.path.join('out', 'frametrace_%s.txt' % a.level)
    st = {'lvl': False}

    def f32(dbg, addr):
        b = dbg.read(addr, 4)
        return struct.unpack('<f', b)[0] if b and len(b) == 4 else float('nan')

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            return old_load(ctx)

        def on_ut(ctx, tag):
            t = dbg.u32(vmtrace.VAR_TIME)
            if not st['lvl'] or t > a.upto * 100:
                return
            c = dbg.u32(ctx.Esi + 0x68)
            dbg.log('# FT %s vm=%d dt=%.5f clock=%.5f c24=%.5f app0=%d f190=%#x' % (
                tag, t, f32(dbg, c + 0x28), f32(dbg, c + 0x20), f32(dbg, c + 0x24), dbg.u32(ctx.Esi),
                dbg.u32(ctx.Esi + 0x190) & 0xffff))

        def on_frame(ctx):
            t = dbg.u32(vmtrace.VAR_TIME)
            if st['lvl'] and t <= a.upto * 100:
                dbg.log('# FT GameFrame vm=%d' % t)

        def on_dir(ctx):
            t = dbg.u32(vmtrace.VAR_TIME)
            if st['lvl'] and t <= a.upto * 100:
                dbg.log('# FT DIR vm=%d t=%.6f dt=%.6f mode=%d' % (t, f32(dbg, ctx.Ecx + 4), f32(dbg, POOL_DT),
                                                                  dbg.u32(ctx.Ecx)))

        def on_mplay(ctx):
            t = dbg.u32(vmtrace.VAR_TIME)
            if st['lvl'] and t <= a.upto * 100:
                dbg.log('# FT MPLAY vm=%d id=%d' % (t, dbg.u32(ctx.Esp + 4)))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_DIR] = on_dir
        dbg.pre_bps[BP_MPLAY] = on_mplay
        dbg.pre_bps[BP_UT] = lambda ctx: on_ut(ctx, 'UT')
        dbg.pre_bps[BP_UT_SKIP] = lambda ctx: on_ut(ctx, 'UTskip')
        dbg.pre_bps[BP_FRAME] = on_frame

    vmtrace.main([a.gamedir, '--level', a.level, '--seconds', str(a.seconds), '--out', out], setup)
    print('wrote', out)


if __name__ == '__main__':
    main()
