# The frame rate

Ours, not the original's: how the new engine (`--view`) draws at the screen's rate while the game steps every 0.01 s.
Code: `src/view.c` ("the draw between two ticks", `tick_input`, the window's loop), `src/level/anim.c` (`anim_keep`),
`src/particle.c` (the ids), `src/menu.c`.

## 1. The game's step and the window's frame

The original makes one step of the machine's dt a frame (at most 0.1 s, `[0x4bb240]`), so its jumps, cameras and rand()
stream differ a little with the frame rate ([VM.md](VM.md) §5). The port steps the game every 0.01 s, a *tick*, whatever
the screen does: a frame runs the ticks the clock has reached, then draws. At 60 Hz that is one tick or two, at 144 Hz
one or none. Before step 198 three things went wrong with that:

- **Lost and doubled presses.** The keys were read once a drawn frame, and a press is "pressed" in one frame. Above 100
  frames a second it was lost when no tick fell in that frame, below that it was seen by two ticks at times.
- **The draw changed the game.** The list of objects near the camera, whose clocks and NPCs step only while listed, was made by
  the draw, and drawing an object stepped its animation. So a run depended on the frame rate.
- **Uneven motion.** One tick or two (or none) a frame move the picture by uneven steps: at 60 Hz the change from one step
  to the next was 40 % of a step, at 144 Hz 90 %.

## 2. What a tick does alone

- **The input** (`tick_input`): every tick has its own input frame ([INPUT.md](INPUT.md) §1), from the keyboard and the
  controller as the window last saw them. A key that went down and up again between two ticks counts as down in the next
  one. The menus, the pause key and the cheats keep a table of their own, read once a drawn frame; while the game stands,
  the game's table follows it, so a key held as a page closes is held in the game, not pressed.
- **The lists**: every tick of the window makes its list, as `--time`'s ticks do.
- **The draw only reads** (`World.hold`, from the ticks to `draw_release`): an object's clock and blender are put back
  after its pose is made (`anim_keep`, `anim_put`), and what the draw's own culling writes in the objects is restored.
- **A stall** (a window being dragged, a slow disk) steps at most 0.1 s, as in the original; the game goes on from
  where it stood.

So the window's run of a level is the same as the run without a window, tick by tick, at any frame rate (§5).

## 3. The draw between two ticks

The picture shows the time one tick back: the last tick's state and that of the one before it, mixed by how far the
clock is into the next one. It comes at most 0.01 s later than it did.

| Mixed | How |
|---|---|
| the level's camera | its eye, direction and field of view |
| the objects, her and the NPCs, with their shadows and what they carry | each node's matrix |
| the particles | their quads' corners, each particle paired with itself by a number it gets when it is made |
| the glows, pickups' and hives' quads, sprites, flutters, clouds and swaying plants | their quads' corners; where a tick makes them anew, a quad's partner is the nearest one of the same picture within 60 units |

Not mixed, and drawn as the last tick left them: the HUD, the text, the menus (they step once a drawn frame, by its dt),
colours and fades, and what appeared in that tick. The free camera moves by the frame's dt and needs no mixing.

**What jumps stays a jump.** Units are centimetres.

- A camera that moved more than 30 units plus three times its move in the tick before, or turned more than 0.1 rad plus three
  times its turn before, was cut: that frame shows the last tick alone.
- An object or a quad that moved more than 200 units in a tick was put there: not mixed.
- A node that turned more than 60° in a tick has another clip's pose: not mixed, as a mix would squash it.

## 4. The menus at high frame rates

Two things in the menus depended on the number of frames:

- **The character page's slide** (page 0x20, [MENU.md](MENU.md) §7) moves by dt × 500 rounded to a whole number each frame: 14 %
  slow at 144 frames a second, and it never moved above 1,000. The port carries on what the rounding loses.
- **The panel's sparkles** take a step a frame. The port steps them 60 times a second at most.

## 5. Options and checks

| Option | |
|---|---|
| `--smooth`, `--no-smooth` | the draw between two ticks on (as it is without either, but for `--shot`) or off; `Smooth=0` under `[Graphics]` in `graphics.ini` turns it off for good |
| `--no-vsync` | as many frames as the machine makes |
| `--frame-rate N` | for tests: every frame is 1/N s after the last, however long it took |
| `--live S` | for tests, with `--anim-log FILE`: the window's frames run the level to S seconds, log as `--time S` does, and quit; the keyboard and the controller are ignored, `--press` and `--pad-press` are not |

`--view L --frame-rate N --live S --anim-log A` must write what `--view L --time S --anim-log B` writes, but for the
last number of the `SPLAY` lines (the mixer's channel, which follows the window's listener).

**Checked (step 198).**

- The window's log against the windowless one, 60 s of all 15 levels at 30, 60 and 144 frames a second: 45 of 45 the same.
  With 24 scripted key presses, 30 s of nine levels at 30, 60, 144 and 500: 36 of 36.
- The windowless logs (60 s, 15 levels) byte-equal to step 197's; still pictures of the 16 levels through D3D11 and
  Vulkan, 32 of 32 equal to its pictures.
- Ten taps of the jump key let go at once (messages posted to the window, Garden, with and without vertical sync): step 197's
  exe heard none, the new one all ten. Held for 0.08 s, both hear all ten.
- The unevenness of the camera's motion (the change from one step to the next, in parts of a step), on the simulated clock:

  | Frames a second | before | now |
  |---|---|---|
  | 60 | 40–44 % | 0.1–6 % |
  | 144 | 88–91 % | 0.1–4 % |
  | 240 | 200 % | 0–2 % |

- MG_01's five camera cuts stay hard cuts. Pictures half-way between two ticks (five levels) lie between the two, the same through D3D11
  and Vulkan.
- Pause, Quit to the main menu, New Adventure, Level_01 and pause again: the same pages and times as step 197's exe;
  Vulkan's validation layer: 0 messages. Windows of 720 × 960, 1024 × 768, 1280 × 1024, 1720 × 720 and 2560 × 720.
- The cost: about 0.01 ms a frame (3,450 frames a second in place of 3,480 to 3,650).

**Not tried:** a real controller, a whole play-through, real screens at other rates than 144 Hz.
