# INSTALL: what the original setup does, and what StrawberryRE's installer does instead

Source: the install script of `Setup.exe` on the French/Nordic disc, decoded by `tools/discscan.py --script`. Everything
below is reproducible:

```
python tools/discscan.py <Shortcake.mds> --script out/setup_eng.nsi --lang eng      # the decoded script
python tools/discscan.py <Shortcake.mds> --extract extract                           # dev unpack (git-ignored)
```

Line numbers `[n]` are instruction indices in that script (356 instructions in all).

## 1. The disc

| Item | Value |
|---|---|
| Image | Alcohol 120% `.mds/.mdf`: one Mode 1 data track, 2448-byte sectors (2352 raw + 96 interleaved subchannel), 300,673 sectors, pregap 150 |
| Volume | ISO9660 `SHORTCAKE` + Joliet `Shortcake`, created 2007-08-16 13:38 |
| `Lanceur.exe` | autorun launcher (`Autorun.inf`: `open=Lanceur.exe`) |
| `Setup.exe` | NSIS installer, solid LZMA. The branding text reads **"Nullsoft Install System v2.24"** |
| `DATA1.CAB` | one MS Cabinet folder, LZX window 2^18, 521 files, 1,020,781,742 bytes unpacked |
| `DirectX\` | DirectX 9.0c redistributable, February 2006 |

Joliet names are mixed case (`Lanceur.exe`, `DirectX/Feb2006_d3dx9_29_x86.cab`). The 8.3 ISO9660 names are uppercase and
shortened (`FEB20064.CAB`). The installer must look names up case-insensitively, and through Joliet when it is present.

## 2. What `Setup.exe` does

NSIS 2.x with Modern UI: 4 language tables (`0x406` Danish, `0x414` Norwegian, `0x40c` French, `0x409` English),
3 sections and 6 pages (welcome, licence, directory, install, finish).

1. **`.onInit`** [231]: creates the mutex `Strawberry Shortcake PC Setup` (the installer runs only once at a time). It reads
   `HKLM\Software\Microsoft\Windows\CurrentVersion\Uninstall\Strawberry Shortcake : NSIS:Language` and, if that is set, uses
   that language. Otherwise it shows the LangDLL dialog (English / Français / Dansk / Norwegian).
2. **Install directory** [97]: `$PROGRAMFILES\The Game Factory\<localised title>`, for example
   `...\Strawberry Shortcake: The Sweet Dreams Game` or `...\Charlotte aux Fraises - Voyage au pays des fraisi-rêves`.
   This is why it needs admin rights.
3. **Section 0 "SectionPrincipale"** [271–323]:
   - into `$INSTDIR`: `Detect_{FRA,ENG,NOR,DAN}.exe`, `Print_{FRA,ENG,NOR,DAN}.exe`
   - into `$INSTDIR\Shaders`: all 14 `.vsh`, the 4 Xbox ones included. `2bones_skin_vs1_1.vsh` has the same content
     as `2bones_skin.vsh`: NSIS stored it once.
   - into `$INSTDIR`: `Strawberry.exe`, `dsetup.dll`, `Setup.dll`
   - **`CABSetup.dll::Extract /ALL /TARGET=$INSTDIR/StrawData /SOURCE=$EXEDIR\DATA1.CAB`** [304–309]: the *whole* CAB,
     **every language included**, goes to `StrawData\`
   - shortcuts in the Start menu and on the desktop
   - **language choice = renames** [313–322]: `Detect_<LANG>.exe` → `Detect.exe` and `Print_<LANG>.exe` → `Print.exe`
     (the file names are language strings, so `<LANG>` is the language picked in step 1). The other three of each are
     deleted
4. **Section 1** [324]: `The Game Factory.url` + Start-menu shortcuts (Uninstall, Configuration → `detect.exe`,
   Recipes → `print.exe`).
5. **Section 2** [331]: writes `uninst.exe` and these registry values (all HKLM):
   - `App Paths\Strawberry.exe` (default) = `$INSTDIR\Strawberry.exe`
   - `Uninstall\Strawberry Shortcake`: `ProgramDir` = *the title* (not a path), `DisplayName`, `UninstallString`,
     `DisplayIcon`, `DisplayVersion` (empty), `URLInfoAbout`, `Publisher` = `The Game Factory`
   - `Uninstall\Strawberry Shortcake : NSIS:Language` = `$LANGUAGE` (MUI's language memory, finish page [95])
6. **Finish page** [134, 265]: asks *"You need DirectX 9.0c or a more recent version to play. Do you want to install
   DirectX 9.0c?"*. Yes → runs `$EXEDIR\DirectX\dxsetup.exe`. The "Run" checkbox starts `$INSTDIR\Strawberry.exe` [99].

What it **does not** do:

- It never writes `general.cfg`. The game runs `Detect.exe` itself when the file is missing (ROADMAP §2.2).
- It never puts `d3dx9_29.dll` anywhere except through DXSETUP (which puts it in `System32`/`SysWOW64`).
- It writes no registry value that `Strawberry.exe` reads. The exe reads
  `HKLM\...\Uninstall\Garfield Saving Arlene : ProgramDir` (copied from another Eko game). No Strawberry install
  ever writes that key, and the `ProgramDir` NSIS does write holds a title, not a path. **So the game cannot depend on
  that value** and must find its data some other way, most likely relative to its folder or the working directory
  (confirmed in Phase 1: the working directory, ROADMAP Q3).
- It does not pick the game's language for the data: all four `common.<lang>`, all four `Voices\<Lang>\` and all four
  `Music\Title<Lang>.wav` are installed. The only per-language files are `Detect.exe` and `Print.exe`, and those differ
  only in their dialog text. **The game's language is chosen in the game itself**: it starts with `common.eng` and an
  in-game menu switches to FRA/DAN/NOR (docs/SETUP.md §3, ROADMAP Q1 and Q7).

## 3. Per-language files in `DATA1.CAB`

| Language | `common.<lang>` | `Music\Title<Lang>.wav` | `Voices\<Lang>\` |
|---|---|---|---|
| Danish | `common.dan` 15,545,082 | `TitleDan.wav` | 71 files, 40 MB |
| English | `common.eng` 15,626,162 | `TitleEng.wav` | **70** files, 69 MB: no `02\43.wav` |
| French | `common.fra` 15,564,518 | `TitleFra.wav` | 71 files, 72 MB |
| Norwegian | `common.nor` 15,504,312 | `TitleNor.wav` | 71 files, 71 MB |

`Voices\Free.wav` is shared. The exe also names `TITLEGER.WAV` and `TITLESPA.WAV`, from editions this disc does not
contain.

English lacks `Voices\Eng\02\43.wav`. Check whether the game asks for it in English (tracer, Phase 3) and how it behaves
when the file is missing. Until then, the installer must not count a missing English `02\43.wav` as a broken install.

## 4. Mapping to StrawberryRE's installer (ROADMAP Phase 1)

| Original | StrawberryRE installer |
|---|---|
| `$PROGRAMFILES\The Game Factory\...` (admin) | `%LOCALAPPDATA%\StrawberryRE` or any folder the user picks, no admin |
| NSIS payload (LZMA) | own NSIS reader (C port of `tools/disclib/nsis.py`): `Strawberry.exe`, `Setup.dll`, `dsetup.dll`, the 10 PC shaders, `Detect_<L>.exe` → `Detect.exe`, optional `Print_<L>.exe` → `Print.exe` |
| `CABSetup.dll` Extract /ALL | our own reader (`src/disc/cab.c`, `src/disc/lzx.c`; Windows' `cabinet.dll` until step 196). Everything except the other languages' `Voices\<Lang>\` (ROADMAP Q7 (b)) |
| DXSETUP → `d3dx9_29.dll` in System32 | `d3dx9_29.dll` copied app-local from `DirectX\Feb2006_d3dx9_29_x86.cab`. This cabinet is **MSZIP**, not LZX, so it decodes with plain zlib/inflate |
| Detect.exe at the first game start → `general.cfg` | our installer writes `general.cfg` when the folder has none (`src/gencfg.c`; fields in docs/SETUP.md) |
| Shortcuts, `uninst.exe`, HKLM values | none. Uninstall = delete the folder |
| `NSIS:Language` in HKLM | `install.json` records the language |

## 5. Hashes (this disc)

`tools/discscan.py --json` writes every size and SHA-1 (disc files, DATA1.CAB directory, Setup.exe payload). Key ones:

| File | Size | SHA-1 |
|---|---|---|
| `Strawberry.exe` | 1,073,152 | `91893096da02be870caa3ed69d6550775e8de36e` |
| `Setup.dll` | 86,016 | `80e83929a82c03520b658c5e8be80f1f4788b97d` |
| `dsetup.dll` | 44,544 | `bf9d6196d0ae47b3da87740a449edb31471a6ad1` |
| `Detect_ENG.exe` | 421,888 | `4d0b2062a5ceafcb555fd74925fbb2dfba258419` |
| `Detect_FRA.exe` | 421,888 | `f3933737c4cbe0f9bce33ddcb5dfacf364665d43` |
| `Detect_NOR.exe` | 421,888 | `2020af84d79c5d912ceac12dd1ce6922a51f72a8` |
| `Detect_DAN.exe` | 421,888 | `26adb2e5bbd3a4c6de17b1bcb1435a555a809082` |
| `d3dx9_29.dll` (x86) | 2,332,368 | `893e05e369c2388daec359ec550fee5b9122ed40` |
| `Setup.exe` | 1,796,426 | `cb6b54a253d50f570a0e65c6347481afa28cf182` |
| `DATA1.CAB` | 559,137,713 | `624d9b5d4b3c68a39396476963edc84c3e8b3516` |

## 6. NSIS 2.x notes for the C port

What `tools/disclib/nsis.py` had to get right, measured on this `Setup.exe`:

- The firstheader is at a 512-byte boundary (here `0xB800`), flags `4` (no CRC). The firstheader offset plus the length it
  gives equals the file size exactly.
- Solid LZMA: the 5 property bytes (`5D`, dictionary 8 MB) follow the firstheader directly, with no length word. The
  stream has no end marker: decode until the input ends. Decompressed: `u32 header length, header, { u32 len, data }*`.
  A `File` instruction's data offset counts from the end of the header.
- Header offsets: `install_reg_*` at 68. **Callbacks at 108**, not 104: there are 7 colour ints between them, one more
  than the 2.x headers suggest. `install_types[32]` (the "Custom" name) at 276, `install_directory_ptr` at 280.
- Opcode numbering is the release-build one (no `EW_LOG`). Checked by every instruction decoding to a sensible operation.
- Variables: 0–19 = `$0`–`$9`, `$R0`–`$R9`. 20 `$CMDLINE`, 21 `$INSTDIR`, 22 `$OUTDIR`, 23 `$EXEDIR`, 24 `$LANGUAGE`,
  25 `$TEMP`, 26 `$PLUGINSDIR`, 27 `$HWNDPARENT`, 28 `$_CLICK`, 29 `$_OUTDIR`, then the script's own variables.
- Strings: ANSI (cp1252) with the escape bytes 252–255. Shell folders are CSIDL pairs. A negative string parameter is a
  language string of the current language table.
