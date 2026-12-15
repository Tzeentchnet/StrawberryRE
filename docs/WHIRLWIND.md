# Type 102: the whirlwind

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe runs type 102: a whirlwind that
travels along an NPC path and spins Strawberry away when it catches her. It is an NPC (types 100 and 101's base, [NPC.md](NPC.md))
with no mesh and no mocap. Its whole look is particle FX: strips that climb in a spiral, a swirl of billboards, and
a ring that rolls out along the ground. Ported in `src/npc.c` (the class), `src/particle.c` (the FX,
[PARTICLE.md](PARTICLE.md) §35) and `src/view.c` (messages, tick, contact, her hurt and spin). Checked against the
original with `out/b159/wtr.py` (§8). Written for ROADMAP Phase 5, step 159 (2026-12-15).

## 1. The class

| | address | notes |
|---|---|---|
| vtable | `0x4bb830` | 64 slots; the NPCs' base `0x462100`, 0x438 bytes |
| init | `0x4631a0` | `0x463690` as for types 100 and 101 (lifted, one rand() `0x420010`), but home stays the .ins point; radius `+0x1b0` = 200; `+0x428` = 2000, `+0x420` = 200, `+0x424` = 1000 |
| reset | `0x4632b0` | `0x463730` (home, face, lifted), `+0x2fa` = 0, `+0x418` = 0, `+0x41c` = 2; then hidden (`0x4638f0`), or with `+0x42d` put home again unlifted and shown (`0x413b10`, `0x463910`) |
| step | `0x4634c0` | slot 6 `0x463a90` from the walk over the frame's list (`0x402990`); below |
| handler | `0x463600` | message 436, 302 sub-id 100, then the NPCs' `0x4626e0` |
| slot 58 | `0x4635e0` | the speed its follower takes: `+0x1c8`, or `+0x414` once it has caught her |
| slot 62 | `0x463310` | the contact (§4) |
| slot 51 | bare `ret` | so no mocap requests |

Its class word's sub-kind 4 (bit 0x80) makes the base step skip the loop sound 0x34 and the chatter (`0x4625fb`).
The model is the 8-point script box, which has no mesh.

| Message | Arguments | What it does |
|---|---|---|
| 436 | [obj, h, r, c] | `+0x428` = h, `+0x420` = r, `+0x424` = c: the whirlwind's height, its radius at the foot and at the top |
| 302 sub-id 100 | [obj, 100, b] | `+0x42d` = (b == 1): the reset shows it at home instead of hiding it |
| 30 | [obj, on] | the base's show (`0x463910`) or hide (`0x4638f0`): `+0x2e3` |

The NPCs' other sub-ids (40 its path, 41 its height, 42 its speed, 43 flying, 45 the path from its start, 47 hidden
at the path's end) work as for types 100 and 101.

## 2. The levels' whirlwinds

| Level | Object | The script |
|---|---|---|
| Level_01 | 1709, 1712 | speed 520 and 550 on paths 1711 and 1713, hidden at the end; object 1710 sends 302 sub-id 45 and 30 [1709, 1] when she is in volume 500 with var 0 > 2 (the difficulty, 1181), var 66 = 0 and var 67 = 0 (1712 likewise) |
| Level_05 | 240, 794 | 436 [1000, 100, 300]; 240 flying on path 239, shown by volumes 87 and 88; 794 at home from the start (sub-id 100 [1]) |
| Level_06 | 615 | 436 [500, 50, 300] |
| Level_08 | 1122, 1174, 1357, 1610, 1628 | 1610 and 1628 at home (sub-id 100 [1]) |

Level_01's two appear only above difficulty 2. Its object 1 sends 1181 [var 0] with SEND, not SENDNOW, and
`0x44ad40` answers it either way. Until this step the port answered only the SENDNOW, so var 0 stayed 0 on Level_01
at every difficulty.

## 3. The step

`0x4634c0`, before the base step:

1. The first time (`+0x42c` = 0): `+0x42c` = 1, `+0x3fc` = its `+0xc`, `+0x408` = (0, 1, 0), the whirlwind
   `0x493000(+0x3fc, +0x408, +0x428, +0x420, +0x424, it)` (§5) and the 3D sound 0x1f `0x456200(0x1f, it)`.
2. Once it has caught her (`+0x418`): `+0x414` −= dt × 500 (`0x4bd4f4`), not below 0.

Then the base step `0x462480`: its follower (at slot 58's speed), the hide at the path's end, the contact (slot 62,
when the camera sees it with twice its radius) and the volumes. After it (`0x46356b`): `+0x3fc` = `+0xc`, and
`+0x41c` counted down to 0. While `+0x41c` is above 0 every strip and billboard of its FX ends at its next update,
so a reset clears the old FX within two frames.

## 4. The contact and her hurt (kind 4)

`0x463310` runs once (`+0x418`). When her xz distance from it is under its radius plus 50 × 0.8 (her `+0x1b0` ×
`0x4bd3a8`), it hurts her with kind 4 (`0x453c70`, her slot 36). Then `+0x418` = 1, `+0x414` = `+0x1c8`, and its
follower slows by 500 a second to a halt.

The hurt's kind 4 (`0x4540fc`) is not refused when she is being pushed or locked, nor in tool 3's state. It stores
the whirlwind at `+0xc74`, with no push, no stars and no seeds lost. It ends a ride, locks her, sets `+0x7f4` = −1,
cuts tool 1, stops sound 0x5c and plays 0x42 + rand() % 6. Then the loss is called with kind 4 (slot 50).

## 5. The loss (kind 4) and the spin

The loss `0x453890` kind 4 (`0x453a83`):

| Field | Value |
|---|---|
| `+0x300` | 3 |
| `+0xc5c` | the heading of her facing (`0x4474e0`) |
| `+0xc60` | 3, the spin's speed |
| `+0xc64` | 0, her climb's speed |
| `+0xc68` | `0x447450(whirlwind, her)`: her angle about it |
| `+0xc6c` | 1, the orbit's speed |
| `+0xc70` | her xz distance from it |

The loss also sends camera message 560 [0, 3, 1, 1, 0] and plays sounds 0x17 and 0x6e.

In her update's state 2 the clip is 47 for kind 4 (`0x47d3a0` instead of `0x47d320`). The steering `0x453370` is
skipped, and the spin `0x47dac0` runs before her physics:

- `c60` += 2 dt, `c5c` += `c60` × dt; `c6c` += 2 dt, `c68` += `c6c` × dt;
- her facing and move direction = (cos `c5c`, 0, sin `c5c`), normalized (x = 1 when its length is under 0.01);
- `c64` += 50 dt, y += `c64` × dt;
- `c70` −= 150 dt while above 100;
- x, z = `c70` × (cos `c68`, sin `c68`) + the whirlwind's point.

Her physics `0x478f50` runs after it and keeps her on the ground, so she spins and spirals in to the whirlwind's
middle. The loss's fade then respawns her as for the other kinds.

## 6. The port

- `src/npc.c`: `npc_init_twister`, `npc_reset_twister`, `npc_speed` (slot 58, used by the follower);
  the `Npc` fields `hidden`, `twister`, `radius`, `slow`, `hit`, `kill`, `fx_r`, `fx_c`, `fx_h`, `fx_on`, `back`,
  `fx_pos`, `fx_up`.
- `src/particle.c`: `part_twister`, the emitter `twist_t`, the strips `twist_strip` and `part_twist_verts`, the
  billboards `twist_swirl` and `twist_ring` (§35 of PARTICLE.md); the host's `twist` callback gives the NPC's
  `+0x3fc`, `+0x408`, `+0x41c` and `+0x2e3`, and the pool's `fdt` is the frame's own dt.
- `src/view.c`: the creation and reset, messages 30, 436 and 302 sub-id 100, the step (`npc_tick`; type 102 has no
  controller, so the class walk ticks it apart), `twister_contact`, her hurt and loss kind 4, `twister_spin`, the
  strips drawn in list 4 with image 53, and 1181 answered when sent.
- `--anim-log`: TW (each step), TWFX, TWC, TWRESET, HURT, TWLOSS, TWSPIN. `--set-pos` takes several points
  (`T:X,Y,Z;T:X,Y,Z`).

## 7. Not ported

- The emitter's pause test (`[0x55a11c]`).
- The hurt's conversion by the wand's table while `+0xd2c` runs (TOOLS.md §6.2), as for the other kinds.
- Level_05's whirlwind 240 (flying, shown by volumes 87 and 88) and Level_06's and Level_08's were not traced; they
  run the same code with the scripts' settings.

## 8. Checked

`python -I out/b159/wtr.py LEVEL S DIR [--diff N] [--setpos "T:X,Y,Z;..."]` traces the original raw: the steps,
contact, hurt, loss, spin, emitter, strips (with their points and vertices), swirl, ring, sounds and camera
messages. `out/b159/cmp.py ORIG VIEW` pairs the steps and the spin with the port's on `--vm-frames`. `sh
out/b159/run.sh TRACE` replays the FX through `out/b159/chk.c`.

Level_01 at difficulty 3, she at (-9664.6, 606.3, 24586.5) at 70 s and (-10100, 200, 25060) at 70.5 s, 77 s (the
port: `--difficulty 3 --vm-frames DIR/frames_plant_Level_01.txt --set-pos
"70.01:-9664.6,606.3,24586.5;70.51:-10100,200,25060"`):

- 1709 shown and its FX made at 70.39 s in both;
- all 130 steps bit-exact;
- the hurt and the loss at 71.67 s in both;
- all 75 frames of her spin bit-exact, with her point;
- the respawn's reset at 74.75 s;
- shots at 71.2 s alike: the swirl's grey haze at the left edge, the white strips above it;
- the FX replayed bit-exact: 334 emitter runs (22 strips, 250 billboards, their seeds), 924 strip updates (12,187
  points with their two vertices), 1,600 swirl and 4,200 ring updates.

The 60 s logs against step 158: byte-equal on 11 levels. Level_01, Level_06 and Level_08 differ only by the new
TWRESET lines. Level_05's 794 at home is not stepped in
the first 60 s, as in the original's 12 s trace (no step, no FX): before the port's first list type 102 is not
stepped (NPC.md §8, item 1).
