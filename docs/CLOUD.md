# Types 230, 231 and 232: the clouds

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This page covers the clouds: the platforms that float
over the levels, often in a row up to a key. It says how Strawberry.exe builds a cloud out of puffs, how it draws
them, and why she can stand on a cloud yet jump up through it. The port is in `src/cloud.c`, with the hooks in
`src/view.c`. Written for ROADMAP Phase 5 (step 126, 2026-12-12). A playtester reported that the clouds before
Level_01's first locked gate were missing. Before this step the port ran none of the class, and drew the cloud
model's own mesh instead, as hard-edged shards.

## 1. The class

The three types share SetTypeInstance's case `0x405a74`: 0x63c bytes, the base ctor `0x4345b0`, vtable `0x4bb7a0`
(33 slots). The case then calls `0x488900(type)` (§2). The scripts make 176 clouds: Level_01 83 of type 230;
Level_03 1 of type 230; Level_07 1 of type 230 and 2 of type 231; Level_08 2 of type 230 and 87 of type 232. Its
own slots:

| slot | function | what |
|---|---|---|
| 1 | `0x488090` | the init (§3) |
| 3 | `0x487f00` | the pose, and with bit 4 the batch (§4) |
| 15 | `0x488570` | the handler: everything to the base's `0x456a40` |

Every cloud's model is a group node, a mesh node with 60 points and no polygon, a bbox node and one press node: a
box of 8 points and 6 faces. Its one UV group's material has three 128 × 128 frames, the cloud pictures (Level_01's
material 67), so each instance has a texture list (`+0x120`, `+0x124`; [FACE.md](FACE.md)).

## 2. The type `0x488900`

| type | width `+0x3c` | height `+0x40` | lift `+0x44` | picture `+0x61c` |
|---|---|---|---|---|
| 230 | 300 | 250 | 80 | 0 |
| 231 | 150 | 150 | −30 | 1 |
| 232 | 300 | 250 | 60 | 2 |

The width, height and lift go into each of the 15 puffs; `+0x620` and `+0x624` keep the width and the height. Any
other type would get 100, 100, 0 (no script reaches it).

## 3. The init `0x488090`

1. `+0x628` = 5 (§5), the base init `0x456800`, the attach `0x413a50(0)`, then its own slot 3 with 1, which poses it.
2. The face: of the first press node's polygons (`S+0x58`), the last with 4 points whose normal, turned by the
   node's posed matrix, has y above 0.5 (`0x4bbd50`): the box's top. Its points P0..P3 are the model's points
   (`S+0x1c`, minus their node's pivot), not turned.
3. When the width is above 150, each corner moves in by h = (width − 150) / 2 along both edges: with e1, e3 the
   unit edges P0→P1 and P0→P3 (`0x40e8a0`), P0 += h e1 + h e3, P1 += −h e1 + h e3, P2 −= h e1 + h e3,
   P3 += h e1 − h e3. A 300-wide cloud's puffs cover the middle 150 of the top.
4. The puffs (`0x488890`, 0x50 bytes each from `+0x16c`): puffs 0..3 at the middles of the edges P0P1, P1P2,
   P2P3, P3P0; puffs 4..14 at P0 + r1 d1 + r2 d3, where d1 = P1 − P0, d3 = P3 − P0 and r1, r2 are
   `0x41fff0` (rand() / 32767), r1 first. Each puff then takes rand() % 2 == 0 as its flip `+0x4c`, and four
   rand() / 32767 as its corners' phases (`+4`, `+0x10`, `+0x1c`, `+0x28`).
5. The texture list's first entry: mode 7 (`+4`), frame = `+0x61c` (`+8`).

So a cloud draws 97 rand() at its init: 4 × 5 + 11 × 7. Every cloud of the scripts is made at the level's load.

## 4. Slot 3 `0x487f00(flags)`: the pose and the batch

Each call first counts (§5), then runs the base pose `0x434950` with the flags less bit 4. So the model's own
blocks (`0x443320`) are never made, and its mesh is never drawn. With bit 4, the cloud makes a batch in the
renderer's list 4 (blended) instead (`[0x4efea8]+0x450`):

- the texture: `0x4a9bc0` on the texture list's first entry (the picture), or the white 32 × 32 `[0x50c570]`
  without a list;
- 0x18-byte vertices (xyz, colour, uv), 6 for each of the 15 puffs (`0x4888e0`).

For each puff, in order:

- `0x488580`: each corner's phase += dt × 0.4 (`0x4bd2bc`; dt = the pool's `[0x55a110]`), less 1 past 1; its
  wobble = sin(phase × 6.28) (`fsin`);
- `0x4885d0`: the centre C = the puff's point through the press node's posed matrix (`0x438490(pt, out, 0)`), then
  C.y += lift. With the camera's right R and up U (`0x55a0dc`, `0x55a0e8`), the corners are
  v0 = C + U·H/2 − R·W/2, v1 = v0 + R·W, v2 = v1 − U·H, v5 = v2 − R·W (in that order of sums). Each then moves
  along U by W × 0.08 × its wobble (v0 by wobble 0, v1 by 1, v2 by 2, v5 by 3). The triangles are (v0, v1, v2) and
  (v0, v2, v5), colour `0xff808080`. The uv are (0.01, 0.99), (0.99, 0.99), (0.99, 0.01), (0.01, 0.01), with u
  mirrored when the flip is set. The batch's sort point `+0x18` is the last puff's centre.

The render loop `0x402df0` (Game::Frame `0x40314a`, after the walk) calls slot 3 with 4 for each listed object
whose cull passed (`+8` bit 0x80), but her own. The base cull `0x435590` and the walk's second loop call it with 1.

## 5. The no-collide list

`+0x628` counts slot 3's calls down from 5 (the init's own call makes it 4). The call that finds it at 0 sets it to
−1 and adds the cloud to player 0's no-collide list (`0x44cab0(0)`, then `0x4799d0`: `+0x860` entries at `+0x864`,
at most 128, else "Too many no collide instance!!!"). Message 328 [inst] to the player (`0x454273`) adds an
instance the same way; no script sends it.

Her physics (`0x478f50`) sets `+8` bit 0x40 on every listed instance before her sweep (`0x479292`) and clears it
after (`0x47930c`), whatever it was. The floor and the walls skip an object with that bit ([FADE.md](FADE.md) §3),
so the sweep does not see the clouds. The ground test that follows does. So she lands on a cloud and stands on it,
but walks through its side and jumps up through it from below.

## 6. The port

`src/cloud.c` has the type (`cloud_setup`), the init (`cloud_init`), the count (`cloud_count`), the wobble and the
quad, in floats in the original's order. `src/view.c`:

- message 1200 with 230..232 makes the cloud (`cloud_make`): the type, its pose (`obj_clock`), the init on the first
  press node's pose, the texture list's entry;
- the count (`cloud_tap`) at the base cull's and the walk's slot 3 calls, and in `clouds_render`. The volume
  queries' slot 3 calls (her `0x437fd0` when the pose is stale, the NPCs' slot 19) are not counted, so a cloud
  may join the list a frame later than in the original;
- `clouds_render` after the walk: the render loop's slot 3 with 4, the wobble by the pool's dt (`w->vip_dt`) and
  each puff's centre. `draw_particles` makes the quads with the frame's camera and draws each cloud's 90 vertices
  as one entry of list 4, sorted with the particles by its sort point;
- `draw_obj` skips the clouds' model;
- `player_move` sets `gone` on the no-collide list around `player_sweep`;
- `world_upload` uploads the models' texture-list materials, as the clouds' model has no polygon of its own.

## 7. Checked

- `tools/randcount.py`: the original draws 8,051 rand() in the cloud init on Level_01 (1,245 flips, 4,980 phases,
  913 + 913 points) and 145 on Level_07, in the first tick. The port draws the same.
- `--anim-log` logs CLOUDINIT (the puffs' points and the seed after) and NOCOL. All 83 of Level_01's clouds find
  their top (z = 50 in the model).
- Shots of Level_01 before the first gate (lock 1769): puffy clouds under the key and beside the gate, as in the
  retail picture; the step-125 build drew the model's mesh as shards. Level_07 and Level_08 (the night picture,
  frame 2) too. Vulkan agrees with D3D11.
- Her feet set 450 above Level_01's cloud at (6870, 954, 137) at 60 s: she lands and stands on it at about 1012.
- The 60 s logs against step 125: the 11 levels without clouds are byte-equal. Level_01, 03, 07 and 08 gain the
  CLOUDINIT and NOCOL lines, and their rand() stream moves. Level_07's stream was already off the original's by
  the 1,800 draws of `0x498e80` at its load (not ported then; step 127, [WIND.md](WIND.md)), so its NPC animations'
  picks move with it.

Not traced: the puffs' points and quads against the original's memory, and her jump up through a cloud.

Her jump up through a cloud (step 182): a jump that just reaches the lift's top leaves her feet inside its box, and
the ground test's ray starts inside the press node. The original keeps the last plane a query wrote then
([RAY.md](RAY.md) §3) and lifts her out onto the top; the port had a zero plane there, so her normal was 0 and the
slide started with no direction and never stopped, and she kept the fall's animation on the ground. Under the lift
(`--set-pos 65.5:8050,250,-90`, a jump at 67.00..68.75 s) she now lands on it and stands after walking off.

The clouds with a trajectory move along it ([FORMAT_INS.md](FORMAT_INS.md) §4.1, step 136): Level_01's 27 of
them, among them the lift before the first gate (0x6e6: 4 s down and up, there and back). Their puffs follow their
press node. Set on the lift at 60.5 s, she rides it between y 326 and 605.
