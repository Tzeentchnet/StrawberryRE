# The fade: how an object turns see-through

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe fades an object in and out (the
scripts' messages 320 and 321, the distance cut), and how it draws an object that is partly see-through. Ported in
`src/view.c` (`--view`): `clear_tick_all`, `obj_alpha`, `draw_obj`. Checked against the original's screenshot data
with `tools/skincmp.py --view` (§5). Written for ROADMAP Phase 5 (2026-12-05).

## 1. The fields

Two fields of the object give its alpha, a = (1 − `+0x78`)(1 − `+0x7c`):

| Offset | Meaning |
|---|---|
| `+0x78` | how far the object is faded out: 0 = opaque, 1 = gone. The base class moves it (§2) |
| `+0x7c` | the distance cut's fade (FORMAT_INS.md §9): how far into the last `cut2` (400) units before the cut |
| `+0x158` | the target of `+0x78` |
| `+0x15c` | the rate, per second: 100 by default (one or two frames), 4 for the hold of §2 |
| `+0x160`, `+0x161` | the hold's flags (§2) |
| `+8` bit `0x40` | set when `+0x78` goes above 0.9, cleared when it comes back below (§3) |

The base init `0x456800` (slot 1 of the instance vtable `0x4bbc0c`, called by 18 class inits) sets `+0x78` =
`+0x158` = 0 and `+0x15c` = 100. The base reset `0x456840` (slot 2) sets `+0x78` = `+0x158` = 0 and clears `+8`
bit `0x40`. SetTypeInstance's copy `0x4342e0` carries `+0x78` over to the new class object.

## 2. Who moves `+0x78`

The base handler `0x456a40` (messages 80, 306, 320 and 321, then `0x43a7d0`) answers two script messages:

- **320 [obj, n]** calls slot 29, `0x4568c0(n × 0.01, 0)`: the target `+0x158` = n / 100, without a snap (with a
  non-zero second argument `+0x78` takes the target at once). It also clears `+0x160` and `+0x161`.
- **321 [obj, n]** calls slot 28, `0x4065d0`: the rate `+0x15c` = n / 100 per second.

The scripts fade objects out and in this way on Level_02 (48 × `320 [obj, 0]`, 45 × 100), Level_03 (54, 45, and
three stars to 50), Level_07 (36 each way), MG_02, and a few on Level_04 (80, 70), Level_05 and Level_06. Most use the
default rate, which makes the fade a cut. Level_03 and Level_05 set 0.5 or 1 per second before some of them, and
Level_05 sets 6 per second for one object.

**The tick** `0x456920` (slot 6 of `0x4bbc0c`, and called from the classes' own ticks: the player `0x44a690`, the
sphere classes `0x466390`, types 11, 60, 130, 150, 200 and 270) runs after `0x4358f0`, unless the byte `0x545160` is
set:

1. If `+0x161` is clear and `+0x160` is set, the hold ends: rate 4, target 0 (`0x4568c0(0, 0)`).
2. `+0x160` = `+0x161`, `+0x161` = 0.
3. `+0x78` moves toward `+0x158` by dt × `+0x15c` (dt = `[0x50d174]+0x28`, the frame's) and stops there.
4. `+8` bit `0x40` (§3).

**The hold**, slot 31 `0x4568f0`: rate 4, target 0.75, `+0x160` = `+0x161` = 1. Whatever calls it every frame keeps
the object fading toward 0.75; the frame it stops, the tick sends it back to 0. Its one caller is the camera code at
`0x44c9f8`, at the end of the camera feed `0x44bc40`: after the cameras ran (`0x40c300`) it casts a ray (`0x416410`,
mask −1) from her camera's eye pushed back 50 units (`0x4bbdac`) to her `+0xc` plus 100 (`0x4bb258`) times her
`+0x4c` (her up), every frame while there is a player. When it hits an object (`[0x4ec1f0]` = 3), the object
`[0x4ec204]` names is held if its class word (slot 8, `+0x164`) has `0x1000`. Message 1201 [inst, flags]
(SetTypeInstance `0x404f44`) sets that bit for flag 4 (flags 1 and 8 set `0x800` and `0x2000`, flag 2 `+8` bit
`0x100`; 1202 clears them): the scripts send 423 of them, all with flag 4, on MG_01 (145), MG_03 (121), MG_05 (7),
MG_06 (145) and Level_06 (5). So the scenery between the camera and her fades to a quarter while it is in the way.
Ported in step 172 (`feed_ray`, `clear_step` in `src/view.c`). Checked: `out/b172/py/fray.py` logs the original's ray
(FRAY, FHIT, FHOLD); on MG_01 the port's rays (`--feed-log`) are the original's, and the objects it holds over 97 s
are the original's, in the same order and for the same spans a tick earlier (11, 53, 434, 82, 425, 419, 105, 113).
The byte `0x545160` that skips the whole tick is Game::Frame's copy of App+0x190 bit 3 (`0x403077`), cleared by
the base init `0x456800`.

Classes set `+0x78` on themselves or on the objects they carry: type 110's card holder (0 before it draws a card in
front of the camera, `0x45c920`, then 10), type 210's loss fade (the same on its three cones, `0x45c3b1`), type 310
(`0x4674a0`: 1 − its own fraction on the object of its list), type 60 (`0x46ca10`), types 24–26 (1 in their slot 34),
the player's object `+0xc10` (`0x483180`). Types 110 and 210 are ported (`dial_place`, `Obj.sgen`): their slot 3
with −1 draws the object at 0 in the frame it is placed, then 10 keeps the render loop from drawing it (§4), so a card
or a cone shows only in the frames its holder places it. The others are not ported.

## 3. `+8` bit `0x40`: gone for the queries

The end of the tick compares the new `+0x78` with 0.9 (`0x4bbd40`) and the old one. Going above 0.9 sets bit `0x40`
(`0x456a08`); going below clears it (`0x456a31`). Six queries of the base class skip an object with the bit, along
with detached ones: the floor `0x438bd0`, the walls `0x439950`, and `0x438520`, `0x439210`, `0x43c180`, `0x43ca80`
(each `and ecx, 0x40; cmp cl, 0x40`). An object faded out can no longer be stood on or bumped into. Message
**115 [obj, on]** of the base handler `0x43a7d0` (`0x43a7fa`) sets the bit to on ≠ 0 directly. The scripts send
[obj, 1] at the load to 184 plain instances (no message 1200, so no fade tick clears it): Level_01's 120 and Level_08's
63 bramble bushes (models 23 and 22, one press node each) and one of Level_03's model 17. So she falls through the
brambles into the pit rather than standing on them (step 139; `--anim-log` NOQUERY). The draw does not
test it: the render loop `0x402f4c` calls slot 3 with 4 for every listed object that passed its cull (`+8` bit
`0x80`).

## 4. The draw

`0x443320` (from slot 3, `0x434950`, when its argument has bit 4) builds the object's render blocks. Slot 3 calls it
only while `+0x78` is not above 0.98 (`0x434c67`, `[0x4bc2e8]`); past that it still poses the object but makes no
blocks (the port: `draw_obj`). It computes the alpha first:

- a ≥ 0.99216 (`0x4bc3bc`, 253/255): opaque, a = 1, render mode 0 (`0x4427a4`; the path without shaders, `0x443408`,
  does the same in 0..255 against 253).
- a < 0.99216: render mode 1 when `+0x7c` ≠ 0 (the distance cut), else 3.

`0x442790` then gives each pack the object's mode, unless its material says otherwise (`material+4 & 0x3f`, FORMAT_MAT.md
§3): material mode 1 (additive) → render mode 5, mode 2 (alpha blend) → 4, or 1 when its layer `a[0]` ≠ 0. Opaque
and alpha-tested materials keep the object's mode. The constants (FORMAT_VSH.md §4.4): `c6.w` = a for every pack, and
an additive pack (render mode 5) also gets `c6.rgb` × a (`0x442e73`).

The blocks go into the renderer's lists by render mode (`Renderer+0x464` + mode × 4, `0x442a15`). Slot 7 of the
renderer's vtable `0x4bbfa4`, `0x423960`, draws list 1 sorted (`0x4274b0`) with `SRCALPHA / INVSRCALPHA`. The instance
pass `0x425c00` sorts its lists into 256 depth bins (`0x4261b0`: the depth of each object's sphere `+0xb0`, one bin per
object) and walks them from the farthest. In each bin it draws its first list twice: depth and alpha only
(`ZWRITEENABLE` 1, `COLORWRITEENABLE` A), then the colour with `SRCALPHA / INVSRCALPHA` (`RGBA`). The object then
shows as one layer: its own back faces are hidden by its front ones. Render mode 3 is list 3 (`R+0x470`):
`0x425bd0` runs the instance pass on `R+0x470`, lists 3..6, after the second blended world; render mode 0 is drawn
by the renderer's slots 1 and 3, before the world or after the shadows by the object's `+0x128` bit 1
([RENDER_STATES.md](RENDER_STATES.md) §2.1, step 168).

What the port does (`draw_obj`):

- **Render mode 3** (`+0x78` only): in the instance pass's depth buckets, with the particles (PARTICLE.md §3); each one's opaque and
  alpha-tested packs first with `SKIN_BLEND_ALPHAONLY`, then with `SKIN_BLEND_ZWRITE_A`.
- **A cut-out keeps its alpha test** (the `*_AT` pipelines, step 189): the bind `0x423780` sets `ALPHATESTENABLE` from
  the material's mode alone, whatever the blend. So its clear texels write no depth, and below an alpha of 0x80 none
  of it is drawn. Checked with +0x78 = 0.3 forced on the Garden's trees in both; before, they had holes.
- **Render mode 1** (the distance cut): list 1, after lists 3..6 (`0x40b50d`), unsorted, the last made first; one draw with `SKIN_BLEND_ZWRITE`. That pipeline was logged on
  MG_05 and MG_06 only (RENDER_STATES.md §4), where the distance cut is used; not compared draw by draw.
- **SkinnedCartoon objects** keep the blend off (`CARTOON_A`): no blended cartoon draw was ever logged. Only their
  destination alpha fades. At alpha 0 the port draws none of their packs: the only such object, an NPC in the butterfly
  mode (its fade snapped to 1, [NPC.md](NPC.md) §5.5), does not show in the original's picture (step 167). Its pose and
  shadow are unchanged.
- Blended and additive packs stay in the blended pass, with the alpha in `c6.w` (and in `c6.rgb` for additive ones).

## 5. Checked

The d3d9 shim's shots list every skinned draw with its constants (src/shim/shot.c). Over the 15 levels, only Level_03
has draws with `c6.w` ≠ 1: six draws of the Star (model 39, 20 vertices, 36 triangles) with `c5` = (0.5, 0.5, 0.5, 1)
and `c6` = (1, 1, 1, 0.5). These are the three stars the script sends `320 [obj, 50]`, each drawn twice (§4). Level_03 is
also among the levels that logged `SKIN_BLEND_ALPHAONLY` and `SKIN_BLEND_ZWRITE_A`, and not `SKIN_BLEND_ZWRITE`.

`tools/skincmp.py Level_03 --view` (the viewer at the shot's camera and `--time`): the three stars have the original's
alpha (difference 0.00) as well as its mode, light, `c5` and `c6.rgb`. In the picture they are see-through as in the
original. They were solid before. On the other 14 levels the viewer has no faded object at the shot either. The
exception is Level_05's object 667 (`320` to 100 at 6 per second, alpha 0), whose `+8` in the original's table is
`0xc1` (drawn, bit `0x40`); the Level_05 shot has no skinned draws to compare. Player paths (`tools/movecmp.py`) are
the same as before on Garden, Level_01–08, MG_02, MG_03 and MG_05.

## 6. Open

1. ~~Which list of `0x425c00` render mode 3 goes into, and what fills `0x50c5bc` (`0x434280`).~~ List 3, drawn by
   `0x425bd0`; `0x50c5bc` holds the parallax's packets (`0x433c5b`, the only other caller of `0x434280`)
   ([RENDER_STATES.md](RENDER_STATES.md) §2.1).
2. Render mode 1 draw by draw: a shot on MG_05 or MG_06 with an object inside the distance cut's last 400 units.
3. ~~The hold (`0x4568f0`) and the camera mode 3 that calls it; the byte `0x545160`.~~ The camera feed's ray, ported
   in step 172 (§2).
4. The `*_2S` variants (`SKIN_BLEND_ALPHAONLY_2S`, MG_03 only) and `SKIN_BLEND_A` / `SKIN_ADD_A` (the other lists of
   `0x425c00`).
