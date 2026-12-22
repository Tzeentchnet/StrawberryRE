# MG_02's game: types 70 and 71, and the sprite module

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This page covers the game on MG_02: type 70 (the class's
string calls it a "bonus Town") and type 71, the game that runs it. It also covers the sprite module
`0x491a20..0x492250`, which draws the bonuses. The port is in `src/town.c` and `src/sprite.c`, with the hooks in
`src/view.c`, `src/particle.c` and `src/hud.c`. Written for ROADMAP Phase 5 (step 125, 2026-12-12). The roadmap
listed type 70's slot 33 among the hurt's other callers (GASJET.md §10). Before this step the port ran none of the
two classes, so MG_02's rounds never ended.

## 1. The game in short

MG_02's script makes 91 objects of type 70 and one of type 71 (object 55). A bonus is a model with markers. Each
marker is either an icon to take or a trap; the traps circle their icon. A round lists up to ten bonuses and shows
them. She takes a bonus when she walks over all of its icons. After more than 3 traps the screen fades out and she
starts again from the last save. When every bonus of the round is taken, the round sets its variable. The HUD shows
the bonuses left and the traps she has left.

With no input, round 1 starts at VM time 2010 (20.10 s): seven 371s (bonuses 63..69, variables 4..10), then 370 with
variable 1.

## 2. Type 70, the bonus

Type 70 is SetTypeInstance's case `0x405483`: 0x18c bytes, ctor `0x46bec0`, vtable `0x4be394` (36 slots). The ctor
appends it to the list at `0x5595f8` (at most 128: "Trop de bonus Town !!!").

| slot | function | what |
|---|---|---|
| 1 | `0x46c370` | the init: the markers' flags and their sprite states, `0x491de0` once a marker (5 rand() each) |
| 2 | `0x46c4c0` | the reset: every flag back to its kind; the fade and its target at 1 |
| 6 | `0x46c040` | the tick (below) |
| 33 | `0x46c210` | the test against her feet (below) |
| 34 | `0x46c460` | 1 when every icon is taken |
| 35 | `0x46c490` | the count of traps trodden on |

Its fields:

| field | what |
|---|---|
| `+0x16c` | the markers, 0x1c bytes each: a flags byte (bit 0 taken, bit 1 icon), then the sprite state (§4.2) |
| `+0x170` | their count |
| `+0x174` | its place in the game's list (message 371); the icons' picture |
| `+0x178`, `+0x17c` | its fade and the fade's target; the fade moves 2 a second toward the target |
| `+0x180` | hidden: the tick detaches it, until `0x46c550(0)` |

A marker is an icon when its node's `head1` bit 0 is clear (`0x46c520`). On MG_02 the 91 bonuses hold 1,848 markers.
The init also stores the floor's height under the object into `[0x5597fc]`; every bonus draws at that height plus
120, so the last one made sets it for all of them (250.224 on MG_02).

**The test `0x46c210(her)`.** Each marker not yet taken is compared with her feet in x and z only. A trap is hit
within 2500 (`0x4be434`, a radius of 50), an icon within 3750 (`0x4be430`, about 61). A hit marker gets bit 0. A
trap then hurts her through her slot 36 with kind 1 and object −1. Kind 1 has no push direction (`0x4475f0(0, 0,
0)`), so she is pushed straight down. An icon plays sound 0x13.

**The tick `0x46c040`.** It reads the pool's dt (`[0x55a110]`). A hidden bonus sets its fade to 0 and detaches
itself. Otherwise the fade moves toward its target. While the fade is above 0, it draws its markers not taken, each at
(x, `[0x5597fc]` + 120, z), with the size 200 and the colour (0x80, 0x80, 0x80, fistp(fade × 255)):

- an icon: picture `+0x174` (`0x491c00`), drawn (`0x491b00`) with its glows (`0x4921a0`);
- a trap: picture 8, drawn turned and pulsing with its flash (`0x491e60`).

## 3. Type 71, the game

Type 71 is SetTypeInstance's case `0x405550`: 0x20c bytes, the base ctor `0x4345b0`, vtable `0x4bbb84` (34 slots).
Its slots: init `0x45f1b0`, tick `0x45f320` (slot 6), handler `0x45f1d0` (slot 15). The HUD is `0x45f650`.

| field | what |
|---|---|
| `+0x16c` | ten entries of 0xc bytes: {bonus, variable, done} |
| `+0x1e4` | their count |
| `+0x1e8` | the state: 0 idle, 1 a round, 2 its fail, 3 its end |
| `+0x1ec` | the round's variable, −1 for none |
| `+0x1f0` | the fade |
| `+0x1f4`, `+0x1f8` | the pulses: a count changed, so its digits swell for a second |
| `+0x1fc`, `+0x200` | the traps trodden on, the bonuses taken |

**Its messages.**

- 371 [obj, bonus, var] lists a bonus: the entry, and the bonus's `+0x174` = its place.
- 370 [obj, var] starts a round:
  - the state goes to 1 and the variable is kept;
  - she is saved (`0x450fa0(0, 0, 0)`);
  - every entry is not done (`0x45f620`), and every bonus gets the target 1 and is shown (`0x46c550(0)`);
  - the fade, counts and pulses go to 0.

`0x450fa0` does nothing in her state 2. Otherwise it sets `+0x408` to her feet and `+0x414` to her facing
(`0x44caf0`), snaps both to a Way (`0x451690`), and writes SavePos.bin only when its third argument is set.

**The tick.**

- State 1:
  - the fade rises by the pool's dt up to 1;
  - each entry not done is tested (slot 33 on her feet);
  - an entry whose bonus has all its icons taken (slot 34) becomes done: its bonus gets the target 0, she is saved
    again, and the entry's variable is set (`0x4493e0(var, 1)`);
  - the counts are summed, and a pulse starts when a count rises;
  - more than 3 traps: the fade at 1, the screen fades out (`0x401e70(1, 0)`), state 2;
  - all entries done: the fade at 1, state 3.
- State 2: the fade falls by the game's dt (`[0x50d174]+0x28`). At 0 the screen fades in (`0x401e20(1, 0)`), state
  1, she starts again from `+0x408` (`0x450cb0(0)`), and every bonus not done is reset (slot 2).
- State 3: the fade falls by the pool's dt. At 0 every bonus is hidden, the list is emptied, state 0, and the
  round's variable is set.

**The HUD `0x45f650(a)`.** Two counts at the right of the screen, each by its icon: the bonuses left (sprite 16,
image 34, at y 160) and the traps left, 3 minus those trodden on (sprite 17, image 35, at y 240). The alpha is
fistp(a × 254) << 24. The digits' base sizes are 40 and 45, in the colour 0x80487a. While a pulse runs it falls by
the pool's dt; the size is sin((1 − p) π) × 20 more and the colour is 0x437532 (icons) or 0x802d2d (traps). Each
count is drawn with a shadow at 0.05 × its size down and right, in the colour 0x330033.

## 4. The sprite module `0x491a20..0x492250`

The module keeps three quads in the exe's statics and draws them where a class asks:

- the icon, a list-B billboard (`0x5cdc78`);
- its shadow, a flat quad on the ground (`0x5cdb50`), built by `0x485880` like a list-M quad;
- a flash, a billboard (`0x5cdbe0`).

It has a clock of its own, `[0x5cdd20]`. The pool's frame steps it at its end (`0x492130`): clock += dt × 0.3,
wrapped at 1, and `[0x5cdd24]` = fistp(clock × 512).

### 4.1 Drawing

| function | what |
|---|---|
| `0x491a20` | the three quads' defaults |
| `0x491bf0` | the icon's turn 0 |
| `0x491b80(size, pulse)` | the size; with a pulse it is size × (sin[(phase + step) & 511] × 0.2 + 1). The shadow is 0.7 of it |
| `0x491ad0(rgba)` | the icon's colour; the shadow's alpha is a / 4 |
| `0x491c00(k)` | the icon's picture: k 0..3 image 19, 4..6 image 20, 7 image 39, 8 image 38, each a uv rectangle |
| `0x491b00(pos)` | the icon at pos, and its shadow on the ground (ground + 1) below it |

### 4.2 A mark's state

`0x491de0` sets up 0x18 bytes with 5 rand(): a turn a = rand % 512, a pulse phase b = rand % 512, a clock =
rand01 × 14, flip = rand % 2 > 0, the period 14, and the glows' clock = rand01 × 0.2.

**The glows `0x4921a0(pos, size)`.** The glows' clock falls by dt. At 0 or below it gains 0.2 and takes a list-B
particle: image 16, kind 5, life 0.7, alpha 0xff, turn rand % 512. Its update `0x492250` makes it grey 50 × 2t up to
t = 0.5, then 50 × (1 − 2(t − 0.5)).

**The flash `0x491e60(pos)`.** It draws the icon turned by a and pulsing with phase b, then puts the turn and phase
back. The mark's clock then falls by dt; at 0 or below it gains the period and nothing more is drawn.

- t ≤ 0.4: v = 2.5t, the flash's uvs 2 if flipped, else 0.
- 0.4 < t ≤ 0.65: on the frame the clock crosses 0.65, one in 4 (one in 8 on MG_02, level index 3) takes one of the
  32 ripples (`0x45b8f0`) and plays event 0x60's sample there. Then v = (t − 0.4) × 4, the uvs 0 if flipped, else 2.
- t > 0.65: no flash.

The flash's centre is pos moved down by half the icon's size along camera 0's up axis, then 200 toward the eye. Its
grey is fistp(v × 128).

### 4.3 The ripples

`[0x5585e8]` holds 32 timers, made at load (`0x406afd`) and ticked by `0x45b940` from Game::Frame. The flash only
starts them. Nothing else reads them, so the port keeps only their timers.

### 4.4 Its other users

Three other types use the module. Types 360 and 130 are ported (step 131), type 120 in step 158.

- **Type 120**, MG_04's game ([DREAMTANK.md](DREAMTANK.md); vtable `0x4be2f0`, one instance). Its init `0x46ab60`
  sets the module up (picture turn 0, grey 0x80, side 200 pulsing). Each item gets a mark from the spawn `0x46b3f0`.
  The tick `0x46aca0` sets the icon to picture 8 and flashes each bad dream's mark 200 towards the eye.
- **Type 360**, a lightning mark (vtable `0x4bb328`, 66 instances: Level_02 27, Level_03 27, Level_07 12).
  - Its init (slot 1, `0x466600`) makes one mark `+0x178` (`0x491de0`) and sets its period to 1 (`0x491e40`): 6
    rand() each.
  - Its tick (slot 6, `0x466640`) runs the sphere tick `0x466390` (radius 100). While the mark is seen and not faded
    out, it draws "Lightning": picture 8, side 400 pulsing, alpha `fistp((1 − +0x78) × 255)`. It leaves the shadow's
    alpha 0 and the flash's side 400 in the module's statics, then calls the flash `0x491e60` with its mark.
- **Type 130**, a bag of icons (vtable `0x4bbaf4`, 11 instances: Level_02 3, Level_03 3, Level_07 4, MG_02 1).
  - Its init (`0x45fd90`) sets `+8` bit `0x20`, which puts it on the frame's dynamic list, and makes seven marks
    `+0x194` (35 rand()).
  - Its handler `0x460260`:
    - message 400 [bag, obj] keeps it where it is in obj's frame. The offset `+0x170` is obj's matrix inverted by
      cofactors at `0x4602b4`, applied to `+0xc`. The state becomes 1, and `+0x18c` = 1 (the one icon).
    - message 401 [bag, var] drops it: state 2, `+0x190` = var, way 0.
  - Its tick `0x45fdf0`:
    - state 1 carries it by obj's matrix (`0x45ff25`);
    - state 2 lets it fall (way y −= dt × 900, the ray `0x416410`). On a hit it rests on the floor + 1, sets the
      variable to 1 and clears `+0x18c`. Then it calls the burst `0x492420` 50 above (20 list-T flashes, list T's
      update `0x492560`: [PARTICLE.md](PARTICLE.md) §21) and plays sample 0x13.
  - Its render, slot 3 (`0x460620` → `0x460000`), runs for each listed bag.
    - With `+0x18c` set, it draws picture 7 at side 130, 50 above and 100 toward the eye. Then come glows that follow
      it (`0x4922b0`: list B, image 16, one every 0.2 s, life 0.7, update `0x492360`).
    - Otherwise each of its seven markers k (mask `1 << (k + 1)`) gets picture k at side 100, with a still glow
      (`0x4921a0`) by the first mark.
  - Bit `0x20` has the list's walk `0x414963` mark a bag drawn without its cull, so the original's shot dump shows
    the bag drawn (`0xa1`) where the port's dump, which reads its model pass, does not. The bags themselves are
    drawn in both.

## 5. The port

- `src/town.c`: the bonus's slots and tick, the game's handler, tick and HUD; the world is asked through `TownHost`.
- `src/sprite.c`: the module, with `SprFrame` holding a frame's icons and flashes (billboards) and shadows (flat
  quads); the flash asks the world through `SprHost`.
- `src/particle.c`: `PART_SPR_GLOW`, the glows' update.
- `src/hud.c`: sprites 16 and 17, and `hud_town_draw`.
- `src/view.c`:
  - the 1200 case makes a type 70 with a model (`town_make`: the markers' kinds, the init, the floor height, the
    reset);
  - 370 and 371 go to the game before the handler's argument filter;
  - both types tick in the walk for the frame's listed objects, as the gas jets do;
  - the sprite clock runs after the pool's frame, and the ripples after the loss fade's tick;
  - the bonus quads are drawn with the particles, and the HUD after tool 3's sprites;
  - her restart uses the saved position once a save was made (`save_set`).
- `--anim-log`: TOWNINIT (a bonus made, its markers), TOWNMSG, TOWNHIT, TOWNSAVE, TOWNSPLASH, and TOWN when the
  game's state, taken count or trap count changes.

## 6. Checks (2026-12-12)

- `out/b125/ttr.py` traces the original on MG_02 (bonus hits at `0x46c2be`, the save, the game's fields each tick,
  the markers' points at `0x46c266`) with her feet set at 21 s:
  - on bonus 63's icon (529.2, 253.1, −62.9): the hit at 2100 on marker 2, then the save at (437.066, 688.445,
    −158.557) facing (−0.72590, 0, 0.68780), taken 1: equal in the port to the printed digits;
  - on its trap 1 at that time (435.8, 253.1, 112.7): the hit at 2100 on marker 1, traps 1 and the pulse: equal in
    the port, with the hurt of kind 1 (straight down);
  - the round starts at 2010 in both.
- `out/b125/mc.py`: the original makes 1,848 marks for type 70 at load, the port 1,848. randcount (25 s): the
  glows draw 264, the flashes' crossings 8.
- The 60 s logs against step 124: the 14 other levels byte-equal. MG_02 gains the TOWN lines and the glows' PART lines,
  and its rand() stream moves, so its FACE, FRAND and idle fidget lines change.
- shotcmp on MG_02 at 23 s: the HUD's two counts (7 and 3) in the original's places, with its fade in.

## 7. Not ported

- Type 360's slot 33 `0x466410`, which no ported message calls. (Type 120: step 158, [DREAMTANK.md](DREAMTANK.md).)
- The ripples' look: nothing in the exe draws them (§4.3).
