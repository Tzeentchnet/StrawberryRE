# ANALYSE.md: Strawberry.exe, static analysis baseline (Phase 2)

What the analysis of the original `Strawberry.exe` (SHA-1 `91893096da02be870caa3ed69d6550775e8de36e`, the FR/Nordic
disc; ROADMAP §2.2) starts from: the layout of the image, where the game code ends and the MSVC runtime begins, the boot
and main loop, how a frame's time step is made, which functions talk to Windows and DirectX, and the leads for the
script VM (Phase 3). All addresses are virtual addresses in `Strawberry.exe` (imagebase `0x400000`, no relocations).

Names such as `App::Frame` are ours (they are in `tools/exelib.py`, `GAME_NAMES`), except the `CCactus*` classes, whose
names come from the game's own strings.

## 1. Tools

All of them read `game/Strawberry.exe` (or `--exe PATH`, or `STRAWBERRY_EXE`) and need `pip install capstone pefile`.
Anything they write goes to `out/`, which stays out of the repository because it holds code and strings of the
original.

| Tool | What it does | Ported from WoodyRE |
|---|---|---|
| `tools/exelib.py` | Shared module: PE loading, the whole-program analysis (functions, switch tables, call graph, EH funclets), the regions of §2 and the names of §4 and `GAME_NAMES`. Cached in `out/analysis_<sha1>.json` | new (replaces each tool's own PE loading) |
| `tools/disasm.py` | Annotated disassembly, whole (`out/disasm_full.txt`, about 1 s) or `START END`. Function markers keep WoodyRE's format, with kind, callers, region and name added; switch tables appear as `.dd`/`.db` data; imports, strings, CRT names and resolved COM calls are annotated | `disasm.py` |
| `tools/funcinfo.py` | For an address: its function, kind, size, callers, pointers to it, callees, strings (`--com`: COM calls) | `funcinfo.py` |
| `tools/string_refs.py` | Every string containing a needle and every instruction that references it (also into a string's tail) | `string_refs.py` |
| `tools/exe_strings.py` | The strings worth reading (keyword list, `--all`, `--grep`), with the number of code references and the functions; the CRT's own strings are left out | `exe_strings.py` |
| `tools/exe_tables.py` | The subsystem map (each import and the game functions that call it), GUIDs, switch tables, code-pointer dispatch tables, most-called functions | `exe_tables.py` |
| `tools/classmap.py` | Every vtable, its slots, ctors/dtors, base class and a name guess; writes `out/classes.json` | replaces `classmap.py` (§8) |
| `tools/comcalls.py` + `tools/comtables.py` | Names the COM method calls (`call [vtbl+off]`) of D3D9, D3DX, DirectInput8, DirectSound and DirectShow, and lists the D3D9 render/texture-stage/sampler states set with constants (`--states`) | new |
| `tools/coverage.py` | Which game functions no doc, source or tool names yet; `--html` writes the coverage map `out/coverage.html` | `coverage.py` |

## 2. Memory map

| Section | Start | End | Raw size | What |
|---|---|---|---|---|
| `.text` | `0x401000` | `0x4ba0a2` | 0xba000 | code (layout below) |
| `.rdata` | `0x4bb000` | `0x4c2fcc` | 0x8000 | the IAT from `0x4bb000`, float constants, vtables `0x4bb298..`, GUIDs `0x4bc0c0..0x4bc25c`, C++ EH `FuncInfo` tables, the CRT's strings |
| `.data` | `0x4c3000` | `0x5d42f8` | 0x13000 | initialised data `0x4c3000..0x4d6000` (the game's string literals are here, not in `.rdata`), then **1.06 MB of zero-initialised data** (bss) |
| `.rsrc` | `0x5d5000` | `0x604058` | 0x30000 | icon, dialogs (dialog `0x82` is the one of §5.1) |

`.text` holds, in this order:

| Range | Region | What |
|---|---|---|
| `0x401000..0x49dc20` | game | the game and Cactus engine objects, 16-byte aligned, NOP padding |
| `0x49dc20..0x4a9a90` | crt | the statically linked **MSVC 6 runtime (LIBCMT)**, not aligned. Starts with the floating-point init (`0x49dc20`), holds `WinMainCRTStartup` (`0x49e613`, the entry point) and ends with the `RtlUnwind` thunk (`0x4a9a80`) |
| `0x4a9a90..0x4b5740` | game | a second run of game objects (small helpers that use an `"Arial"` font descriptor at `0x4a9a90`.., large vtable methods called only through pointers) |
| `0x4b5740` | game | the `DirectInput8Create` import thunk (`dinput8.lib`) |
| `0x4b5750..0x4b6a80` | data | the `DIOBJECTDATAFORMAT` arrays that `dinput8.lib` puts in `.text`: `c_dfDIKeyboard` (256 objects, `0x4b5750`), `c_dfDIJoystick` (44, `0x4b6750`), `c_dfDIMouse` (7, `0x4b6a10`); their `DIDATAFORMAT` headers are in `.rdata` at `0x4bfa24`, `0x4bfc2c`, `0x4bfe34` |
| `0x4b6a80..0x4b7e70` | game | more game code |
| `0x4b7e70..0x4ba0a2` | eh | the C++ EH funclets (`.text$x`): 183 handler stubs (`mov eax, FuncInfo; jmp __CxxFrameHandler`) and 462 unwind actions. `exelib` gives each to the function that installs its stub (`push offset stub` in the prologue; the unwind actions through the `FuncInfo` unwind map) |

**How the CRT was found.** Game code refers to its string literals in `.data`, the CRT to its own in `.rdata`; the
first function after the last game function (`0x49da20`, an FX callback) is `0x49dc20`, not aligned, and from there on
every function is runtime code (`exit`, `system`, `_spawnl`, `sprintf`, `_ftol`, `malloc`, the `1#SNAN`/`1#IND` float
formatter, the locale functions…) up to the `RtlUnwind` thunk. The functions after it are 16-byte aligned again and use
DirectInput, the D3DX font and the game's float constants.

**Counts.** 3,842 functions: 2,856 game functions (about 198,000 instructions, 7 import thunks), 341 runtime functions
(17,490 instructions) and 645 EH funclets. 172 switch jump tables (29 with a byte index table), 12 KB of data in `.text`
in all. How starts were found: 1,862 direct call targets, 708 pointers from `.rdata`/`.data` (vtables, callback tables),
152 immediates (`push offset fn`, `mov [x], offset fn`: WndProc, thread procs, FX callbacks), 127 after padding (dead
code or reached only through a computed table, such as the VM handlers of §8).

## 3. The MSVC 6 runtime functions the game calls

`exelib.CRT_NAMES`. The game calls 54 runtime functions; these are the ones with a known role. The others are what the
math helpers call inside the runtime.

| Address | Function | Notes |
|---|---|---|
| `0x49e2b2` / `0x49e2a7` | `operator new` / `operator delete` | 88 and 294 callers; `new` = `_nh_malloc(n, 1)` (`0x49ed5d`) |
| `0x49ed4b` / `0x49ece2` | `malloc` / `free` | |
| `0x49e280` | `_ftol` | 81 callers: every float→int cast |
| `0x49e110` | `_chkstk` | frames over 4 KB (WinMain's is 0x40088 bytes) |
| `0x49e22e` / `0x49eb2e` | `sprintf` / `vsprintf` | |
| `0x49e531` (`_fsopen` `0x49e511`), `0x49e2c9`, `0x49e407`, `0x49e3b1`, `0x49ef0a`, `0x49ef96`, `0x49edfd` | `fopen`, `fread`, `fwrite`, `fclose`, `fseek`, `ftell`, `fflush` | **all game file I/O goes through stdio** (wrapped by a file class at `0x447060`…`0x447210`); only the runtime calls `CreateFileA`/`ReadFile` |
| `0x49e960` | `qsort` | |
| `0x49ec7e` / `0x49ec88` | `srand` / `rand` | the MSVC LCG (`x * 0x343fd + 0x269ec3`, `>> 16 & 0x7fff`), state at `0x4d2470` |
| `0x49e544`, `0x49ecba`, `0x49f1c0`, `0x49f0f0` | `floor`, `_CIfmod`, `_CIpow`, `_CIacos` | |
| `0x49eb80` | `strncpy` | other string functions are inlined (`rep movs`/`scas`) |
| `0x49e752` / `0x49e882` | `` `eh vector constructor iterator' `` / `` `eh vector destructor iterator' `` | arrays of objects |
| `0x49e841` | `atexit` | static destructors |
| `0x49dd72` / `0x49de08` | `system` / `_spawnl` | used only by `ReadGeneralCfg` (`0x401880`) to run `Detect.exe` |
| `0x49dc9d` | `exit` | |
| `0x49deb1` | `__CxxFrameHandler` | target of every EH stub |

## 4. Boot and main loop

`WinMainCRTStartup` (`0x49e613`) → **`WinMain` (`0x4094d0`)**:

1. `CoInitializeEx(NULL, 0)`; `CreateMutexA(NULL, TRUE, "EKO_GAME")`, and if it already existed (`ERROR_ALREADY_EXISTS`)
   return 0. One game instance only.
2. `GetVersionExA` into `0x4d5670`.
3. `ReadGeneralCfg` (`0x401880`): reads `general.cfg` into `0x4d53e8` (SETUP.md); when it is missing it runs
   `Detect.exe` (`_spawnl`, `system`). Its other messages: "Configuration file is Obsolete...", "Cfg not found !!!".
   A failure returns 0.
4. `CreateMainWindow` (`0x409730`): class name from `HKLM\…\Uninstall\Garfield Saving Arlene : ProgramDir` or
   `"Strawberry"` (ROADMAP Q3), `RegisterClassA` with `WndProc` (`0x409e30`), `CreateWindowExA` → `hWnd` in `0x4d62d4`.
5. `SetFocus`, `ShowWindow`, `UpdateWindow`; `CreateApp` (`0x4098e0`): `new App` (`App::App` `0x403360`, also stored at
   `0x4d554c`) → `0x4d62d0`, `App` init (`0x403710`), DirectInput (`0x4845f0`), cursor hidden. Failure → return 0.
6. `SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL)` (−1).
7. The message loop:
   - `PeekMessageA(PM_REMOVE)`. `WM_QUIT` → restore the screensaver setting if it was changed
     (`SystemParametersInfoA(0x61)` when `[0x4d5680] == 1`), `CoUninitialize`, return. `WM_ACTIVATEAPP` while not
     active → `Renderer::Reset` (`0x41b110`); if that fails, `exit(1)`. Then `TranslateMessage`/`DispatchMessageA`.
   - No message and the app is **active** (`[0x4d62dc]`, set by `WndProc` on `WM_ACTIVATEAPP`) → `Sleep(0)` and
     **`App::Frame` (`0x402190`)**. If it returns 1, `WriteGeneralCfg` (`0x4019e0`) and `PostMessageA(hWnd, WM_CLOSE)`.
     When `App+0x191` is set, it opens dialog `0x82` (`DialogBoxParamA`, proc `0x450270`, §5.1) and clears the flag.
   - No message and **not active** → `WaitMessage`. This is why the game freezes, videos included, while its window is
     not in the foreground (ROADMAP Phase 1 item 4): it is by design, not a Win11 problem.

### 4.1 `App::Frame` (`0x402190`)

The App object (`[0x4d62d0]`, class of `0x403360`) has `+0x00` state, `+0x08` the return value (1 = quit),
`+0x0c` the input object (a vtable call `[+0x1c](key)` tests a key), `+0x68` the clock object, `+0x9c` the game-speed
object, `+0xb0` the `Renderer`, `+0xb8` the capture settings, `+0xbc` a settings block (capture state `+0x3d8`, capture
rate `+0x3dc`), `+0xc8` the frame counter, `+0x190` flags.

1. `++frame` (`+0xc8`), flag bit 0; then `0x403e90`, which reads the input (it calls the DirectInput class at
   `0x484090..0x484210`) and does more per-frame work (it is also the other caller of `App::UpdateTime`).
2. `App::UpdateTime` (`0x402470`), unless capture mode is on (`[App+0xb8]+4 == 1`, which also prints
   `"Save bitmap %05d"` every frame: a frame dumper for making videos).
3. If flag 2 is set without flag 4: present only (`Renderer::Present` `0x41a440`) and return.
4. By state `[App]`: **0** → `0x408000` (a 44-case switch; it holds the language screen at `0x408e5c`, SETUP.md §3,
   so it is the front end), **1** → the game update `0x402fd0` and
   four calls of `0x44d1c0(dt)` on the records at `App+0x100` (stride 0x14), **2** → `App::BootStep` (`0x401f20`, the
   logo videos and the language screen; ROADMAP Phase 1 item 4).
5. Key `0x3b` (`DIK_F1`) toggles `[App+0xbc]+0x3d8` between 2 and 3.
6. Then, unless the boot step asked to skip it: a fade timer `App+0x154` (when `App+0x150` is set) is decremented by
   `dt`, and `0x401ec0` runs once it is at or below `0.08`; `Renderer::Present` (`0x41a440`) shows the frame drawn last
   time; `0x40adf0` draws the next one (it sets most of the fixed-function states of §6.2); `0x41b7e0` draws the object
   at `0x4ec398`.

### 4.2 Frame timing (`App::UpdateTime`, `0x402470`)

The game runs a **variable time step**, one update per rendered frame; there is no fixed-rate loop.

```
dt = Clock::Delta()                         // 0x435ef0: (QPC now - QPC last) / QPC frequency, as a double
if App+0xac > 1:  dt *= 1.15                // [0x4bb254]
if [0x534d01]:    dt = 1.0 / [0x4ccec4]     // debug "fixed step" from dialog 0x82, default 200 (frames per second)
if [App+0xbc]+0x3d8 == 1 and [App+0xbc]+0x3dc != 0: dt = 1.0 / [App+0xbc]+0x3dc
if dt > 0.1 or dt <= 0: dt = 0.1            // [0x4bb240]: at most 100 ms per frame, so below 10 fps the game slows down
if App+0x9c and state != 0: dt *= [[App+0x9c]+0x808]   // game speed / slow motion
if capture mode ([App+0xb8]+4 == 1): dt = 0x40a0a0()
clock+0x00 += 1; clock+0x28 = (float)dt
if flag 2 is set without flag 4: stop here
clock+0x18 += dt (double, real time); unless flag 8 (a pause?): clock+0x10 += dt (double, game time)
clock+0x24 / +0x20 = float copies; [0x4efea8]+4 = game time    // the render/shader side reads it there
```

`Clock::Init` (`0x435ec0`) keeps the QPC frequency at `0x50d158` and the last count at `0x50d150`/`0x50d148`.
WoodyRE warns that several of its formulas are per frame and not per second; with this `dt` the same check has to be
made for each system here (a `*dt` or not), because the recomp will run other frame rates.

### 4.3 Threads

Besides the main thread there is **one worker thread**, made by `0x430480` (`CreateThread`, proc `0x430460`, a stop
event at `+4`), which the DirectSound init (`0x42fc40`) calls. The sound manager (`0x42ad60`, singleton `0x50ba54`)
also owns a waitable timer (`CreateWaitableTimerA` in `0x42f980`, from `0x42f650`; `SetWaitableTimer` `0x430500`,
`CancelWaitableTimer` `0x430530`). `0x4304c0` stops the thread (set the event, wait for it, close, `Sleep(20)`). It is
most likely the sound streaming; Phase 6 will confirm. There is also a mutex object (`0x447300`, wait `0x447320`,
`ReleaseMutex` `0x447340`) whose users are not known yet.

## 5. Subsystems

`python tools/exe_tables.py imports` lists every import with the game functions that call it. In short:

| Subsystem | Entry points |
|---|---|
| Window, messages | `WinMain` `0x4094d0`, `CreateMainWindow` `0x409730`, `WndProc` `0x409e30`, the developer level picker `0x409980` (`GetOpenFileNameA`); dialog procs `0x409ae0` and `0x450270`, opened by `0x409e00` and by the main loop |
| Direct3D 9 | `Direct3DCreate9` in `Renderer::Init` (`0x419ff0`); every other call is through COM (§6) |
| D3DX 9 (`d3dx9_29.dll`) | **only three functions**: `D3DXCreateFontA` (`Renderer::Init`, the debug/HUD font, `Renderer+0x24`), `D3DXAssembleShaderFromFileA` (`CCactusPCShaders::InitVertexShaders` `0x427c20`, `InitPixelShaders` `0x427ce0`), `D3DXAssembleShader` (`0x427220`, two inline shader sources, §6.3) |
| DirectInput 8 | `Input::CreateDirectInput` (`0x4845f0`): `DirectInput8Create(…, 0x800, IID_IDirectInput8A, 0x55a024)`; devices in the class of `0x484660` (`+0x304`) |
| DirectSound | `Sound::InitDirectSound` (`0x42fc40`): `DirectSoundCreate8` (ordinal 11) → class of `0x42fc40` `+0x110`; `CreateSoundBuffer` ×5, `DuplicateSoundBuffer`, `GetCaps`. The 3D buffer and listener IIDs and the `DS3DALG_*` GUIDs are in `.rdata` |
| WAV files | `NWaveIO` (WinMM mmio): `Open` `0x431700`, `0x431900` (descend/seek), `0x431960` (read), `0x4319f0` (close) |
| Videos | `Video::Play` (`0x432fb0`): `CoCreateInstance(CLSID_FilterGraph, IID_IGraphBuilder)` → `0x50c594`, `IGraphBuilder::RenderFile`, then QueryInterface for `IMediaControl` `0x50c598`, `IMediaEventEx` `0x50c59c`, `IVideoWindow` `0x50c5a0`, `IBasicAudio` `0x50c5a4`, `IBasicVideo` `0x50c5a8`, `IMediaSeeking` `0x50c5ac`; the player object is `[0x50c590]` |
| Registry | `CreateMainWindow` only (the window class name) |
| Time | `QueryPerformanceCounter`/`Frequency` (`Clock`, §4.2); no `timeGetTime`, no `GetTickCount` |

### 5.1 Developer leftovers

- Dialog `0x82` (proc `0x450270`, opened from the main loop when `App+0x191` is set) has the fixed-step switch
  `[0x534d01]` and its rate `[0x4ccec4]` (`SetDlgItemInt`/`GetDlgItemInt`).
- `0x409980` opens a level with `GetOpenFileNameA` (ROADMAP §2.2, "developer level picker").
- Capture mode (`[App+0xb8]+4`, `[App+0xbc]+0x3d8`/`+0x3dc`): a frame dumper with a fixed frame rate, toggled by key
  `0x3b`.
- `DebugPrint` (`0x42de10`, 141 callers) is an empty function in this build: every debug and error message passed to it
  is dropped. The strings remain, and they are the main naming source.

## 6. The renderer

### 6.1 The `Renderer` object

One instance, `[0x4ec378]`, made by `App` init (`0x4039d0`: `new` 0x498 bytes, `Renderer::Renderer` `0x419f20`,
`Renderer::Init` `0x419ff0`), also `App+0xb0`.

| Offset | What |
|---|---|
| `+0x00..+0x2c` | `Init`'s arguments (the mode from the cfg); `+0x14` is the `HWND` that `CreateDevice` uses |
| `+0x18` | `IDirect3D9*` (`Direct3DCreate9(D3D_SDK_VERSION = 0x20)`) |
| `+0x1c` | `IDirect3DDevice9*` |
| `+0x24` | `ID3DXFont*` |

`Renderer::CreateDevice` (`0x41a4e0`): `CreateDevice(adapter 0, D3DDEVTYPE_HAL, hwnd,
D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED (0x44), …)`, and if that fails, the same with
`D3DCREATE_SOFTWARE_VERTEXPROCESSING (0x24)`. `Renderer::Reset` (`0x41b110`) handles a lost device ("Unable to reset
D3DDevice! Verify that every "persistent" surfaces … using the D3DPOOL_DEFAULT…"). `Renderer::Present` is `0x41a440`;
`0x41a400` clears (`D3DCLEAR_TARGET|ZBUFFER`, with `STENCIL` when there is a stencil buffer).

### 6.2 What the device is asked to do

`tools/comcalls.py` resolves **524 device calls in 48 functions**. By count: `SetRenderState` 196,
`SetTextureStageState` 67, `SetTexture` 29, `SetVertexShader` 29, `SetFVF` 29, `DrawPrimitiveUP` 25,
`SetSamplerState` 24, `SetStreamSource` 12, `CreateTexture` 11, `SetPixelShader` 9, `SetVertexShaderConstantF` 9,
`GetRenderState` 8, `SetRenderTarget` 7, `CreateVertexBuffer` 5, `SetVertexDeclaration` 5, then `Present`, `Reset`,
`TestCooperativeLevel`, `Clear`, `DrawPrimitive`, `DrawIndexedPrimitive`, `SetTransform` and a few more.
`python tools/comcalls.py --states` lists the constant states. They are few, so a closed pipeline list (ROADMAP
Phase 5) is realistic:

- **Blending** (source/destination pairs as they occur in the same functions): `SRCALPHA/INVSRCALPHA` (alpha),
  `ONE/ONE` and `SRCALPHA/ONE` (additive), `ONE/ZERO`, `DESTALPHA/INVDESTALPHA`, `BLENDFACTOR/ONE` (`0x4208b0`), and
  `SEPARATEALPHABLENDENABLE` in `0x423d00`.
- **Alpha test**: `ALPHAREF 0x80`, `ALPHAFUNC GREATEREQUAL` (set once in `Renderer::Init`), switched on and off.
- **Depth**: `ZFUNC LESSEQUAL`; `ZENABLE` TRUE/FALSE and once `USEW` (`0x425c00`); `ZWRITEENABLE` on/off;
  `DEPTHBIAS`/`SLOPESCALEDEPTHBIAS` reset to 0.
- **Culling**: `CW` (default), `CCW` and `NONE`.
- **Stencil** (`0x429b90`): `INCR`/`DECR`/`ZERO`/`KEEP` pass ops, `ALWAYS`/`LESSEQUAL`, ref `1`/`0x80`, with
  `COLORWRITEENABLE` `A` and back to `RGBA`, and a `TRIANGLESTRIP` draw. This looks like stencil shadows (Phase 5 to
  confirm). `0x40adf0` also sets `COLORWRITEENABLE` `RGB`.
- **Texture stages**: stage 0 `MODULATE`, mostly **`MODULATE2X`** and sometimes `MODULATE4X` of `TEXTURE` × `DIFFUSE`
  or `CURRENT`; stage 1 `DISABLE`, or `MODULATE`/`MODULATE2X` of a second texture (`0x426650`, `0x426bc0`, `0x4274b0`).
  The 2× and 4× matter: on D3D11/Vulkan the pixel shaders have to reproduce them.
- **Samplers**: `LINEAR` min/mag/mip, `WRAP`; one path `MAXANISOTROPY 8` (`0x423780`).
- **Fixed function**: `LIGHTING FALSE` (set once), `FOGENABLE FALSE`. None of the resolved calls sets a material, a
  light or fog parameters, so the lighting is most likely in the vertex shaders or baked into the vertex colours.
- **Vertex formats** (`SetFVF`): `0x142` = `XYZ|DIFFUSE|TEX1`, `0x144` = `XYZRHW|DIFFUSE|TEX1` (2D), `0x152` =
  `XYZ|NORMAL|DIFFUSE|TEX1`; plus vertex declarations (`CCactusPCShaders`, "Too many Vertex declarations").
- **Primitives**: `DrawPrimitiveUP` (user pointers) for 2D, particles, lines and fans; `DrawIndexedPrimitive`
  `TRIANGLELIST` from buffers for meshes; `TRIANGLESTRIP` in the stencil pass.
- **Transforms**: `SetTransform(WORLD/VIEW/PROJECTION)` only in `0x423ba0`; the shader paths pass matrices as
  constants instead.

### 6.3 Shaders (`CCactusPCShaders`, `[0x50af08]`, `Init` `0x427b00`)

The shader table at `0x4caa28` has 5 records of 0x18 bytes, `{vsh file, psh file, id, +0x0c, …}`:

| id | Vertex shader file | `+0x0c` |
|---|---|---|
| 0 | `Shaders/straight.vsh` | 0 |
| 1 | `shaders/lightsource.vsh` | 0 |
| 2 | `shaders/2bones_skin.vsh` | 1 |
| 3 | `shaders/2bones_skin.vsh` (the same file again) | 1 |
| 4 | `shaders/SkinnedCartoon.vsh` | 1 |

Every pixel shader slot is empty, so `InitPixelShaders` creates nothing from files. Two more `vs.1.1` programs are
**inline strings** (`0x4ca778`, `0x4ca8c0`), assembled at run time by `0x427220` (`D3DXAssembleShader`) for
`0x426bc0` and `0x4274b0`. This answers the ROADMAP §2.1 question: the PC build loads 4 `.vsh` files plus 2 inline
programs, and `Skinned`, `billboard`, `deform`, `modifuv` and `2bones_skin_vs1_1` on the disc are never loaded.

Constant registers (`SetVertexShaderConstantF`): every path sets `c0..c11`, then per shader from `c12` (2 or 9
registers) or `c17` (the skinned path in `0x426650` sets `c0..c16` and then the bones from `c17`). The layouts, the
vertex declarations and what each program computes are in [FORMAT_VSH.md](FORMAT_VSH.md) (Phase 4): only the
skinned path draws with shaders in the scenes probed.

## 7. Globals

| Address | What |
|---|---|
| `0x4d53e8` | the `general.cfg` block (0x150 bytes; SETUP.md) |
| `0x4d5670` | `OSVERSIONINFOA` |
| `0x4d5680` | 1 = the screensaver setting was changed and is restored at exit |
| `0x4d62d0`, `0x4d554c` | `App*` |
| `0x4d62d4` | main `HWND` |
| `0x4d62dc` | the app is active (foreground) |
| `0x4ec378` | `Renderer*` |
| `0x4ec398` | an object drawn last each frame (`0x41b7e0`) |
| `0x4efea8` | an object whose `+4` receives the game time each frame (made by `0x424000`) |
| `0x50af08` | `CCactusPCShaders*` |
| `0x50c590` | the video player; `0x50c594..0x50c5ac` its DirectShow interfaces (§5) |
| `0x50d148..0x50d158` | `Clock`: last and current QPC count, frequency |
| `0x51d368`, `[0x51f5dc]` | script VM integer stack and its index (§8) |
| `0x51d504`, `[0x51f5e0]` | script VM boolean stack and its index |
| `0x51f4d0` | script VM opcode table (62 handlers) |
| `0x534d01`, `0x4ccec4` | debug fixed step: on/off, frames per second (200) |
| `0x55a024` | `IDirectInput8A*` |
| `0x4eb1b8` | the instance table `SetTypeInstance` indexes (`[[0x4eb1b8]+0x40][id & 0xffffff]`) |

`python tools/comcalls.py` also lists about 40 more singleton pointers by the class of the method that fills them
(`class_<ctor>`). They are not named yet.

## 8. Leads for Phase 3 (script VM and messages)

*Phase 3 is done: [VM.md](VM.md) supersedes this section. It corrects the slot count to 65 (op 64 `SENDNOW`), the
`0x52b670` table (the engine → VM callbacks 100–103, not the delays) and the type → class map. The section is kept as
written at the end of Phase 2.*

- **The VM is the same design as Woody's.** `VM::Step` (`0x4480b0`) dispatches with `call [opcode*4 + 0x51f4d0]`;
  `VM::InitOpcodes` (`0x4480f0`) fills **62 handler slots** (Woody: 61 handlers, 63 opcodes; VM.md). A handler is
  `uint32 *handler(uint32 *pc)` and returns the next pc (`EQ` `0x448550` and `NE` `0x448590` pop two ints, push a
  bool and return the next word, `pc + 4` bytes). The handlers are `0x448380..0x449310`; `exelib` finds them only "after padding" because
  the table is filled at run time.
- A second dispatch table at `0x52b670` (`call` at `0x449869`; `0x449a80` fills 4 entries). It may belong to the
  delays ("Trop de delais simultanés. Maximum MAX_DELAY =%d", from `0x4487e0`/`0x448810`).
- `VM::LoadCode` (`0x447b20`, called from `LoadLevel` `0x406b20`) reads the `code` file and checks the compiler
  version ("Conflit: La version du compilateur est %d…").
- **`SetTypeInstance` is `0x404ea0`** ("SetTypeInstance dans un delay INTERDIT !!!"; "Only one Strawberry instance is
  allowed!!!"). It handles message ids `0x4b0`..`0x4b2` (1200–1202) and creates the instance classes inline. Its
  switches (`0x406284`: 20 cases over 161 keys; `0x406378`: 19 over 131 keys; `0x406238`: 12 cases) are the type → class
  map that WoodyRE's `classmap.py` walked for Woody. About 18 of the classes have 33–35-slot vtables with the common base
  `0x4bbc0c` (`python tools/classmap.py 4bbc0c`).
- The largest switch (`0x44aab0`: 47 cases over 198 keys, class of `0x44b550`, singleton `0x5349b4`) looks like a
  message handler.
- `LoadLevel` (`0x406b20`) loads `.gel` (`0x413d50`), `.mb2/.ins/.hsm/.col` (`0x41e500`), `.sts/.std` (`0x4200c0`) and
  the VM code; `LoadMocap` (`0x406ff0`) picks the level's `mocap*.ani` (Phase 4).

## 9. Coverage baseline

`python tools/coverage.py`, 2026-12-03: 2,856 game functions, about 198,000 instructions. Before this document 2.0 %
of the instructions were in named functions (only the Phase 1 addresses in SETUP.md and the shim); with it, 8.1 %
(110 functions). `--html` draws the map (`out/coverage.html`). WoodyRE reached 95 % after 34 rounds; the per-system
docs of Phases 3–7 are what moves this number.

## 10. Open points

- `comcalls.py` follows interface pointers held in globals and in fields of objects whose `this` it can trace. It does
  not follow DirectSound buffers or DirectInput devices kept in arrays, or the D3D resources (textures, vertex buffers).
  The planned D3D9 call logger in the shim (ROADMAP Phase 1 item 4) gives the dynamic side.
- The "this-class" groups of `comcalls.py` merge classes that share a base method (`class_497540` takes in many
  sibling classes). They are good for finding interface fields and poor as a class list; `classmap.py` is the class list.
- Most engine classes are not virtual, and few strings name their class, so `classmap.py` names only 2 of its 158
  vtables. Naming will come from the per-system analysis.
