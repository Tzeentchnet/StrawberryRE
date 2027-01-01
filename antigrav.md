# StrawberryRE — Codebase Audit (`antigrav.md`)

- **Branch:** `audit` (branched from `main` at `6b2613a`, version `0.10.2`)
- **Date:** 2027-01-01
- **Scope:** Static audit of core C sources (`src/`), build scripts (`build.bat`, `build.sh`), CI workflow (`.github/workflows/build.yml`), repo hygiene, and docs (`README.md`, `ROADMAP.md`, `docs/USAGE.md`, `docs/BUILDING.md`).
- **Status:** Safe, high-confidence fixes applied and verified on `audit`. Higher-risk UX changes and architectural refactors are marked **Deferred** below with rationale.
- **Prior audit context:** Step 203 (`c612f76`) already audited CLI help truncation, two damaged-file crashes in `src/avi.c`/`src/level/gel.c`, OOM/unset issues in `src/level/ins.c`/`src/level/hsm.c`, stale `view.c` comments, and unused Python imports. Findings below avoid duplicating those fixes.

---

## 1. Change Tracking Summary

| ID | Severity | Area | File(s) | Status | Summary |
|---|---|---|---|---|---|
| AUD-01 | High | Memory safety / OOB | [install.c](src/install.c) | **Fixed** | Checked `fseek()`/`ftell()` bounds and 40-byte SHA-1 length before copying/advancing in `install_verify()` |
| AUD-02 | High | Security / Path traversal | [disc.h](src/disc/disc.h), [iso9660.c](src/disc/iso9660.c), [cab.c](src/disc/cab.c), [install.c](src/install.c) | **Fixed** | Added shared `disc_safe_relpath()` and `safe_component()`; enforced in ISO9660, CAB, NSIS, `write_file()`, and `install_verify()`; guarded `wcsrchr(dir, L'\\')` |
| AUD-03 | High | Data integrity | [save.c](src/save.c) | **Fixed** | Zero-init + exact-size `fread()` in `save_read()`; atomic `.partial` + rename + write/close checks + `/` & `\` mkdir in `save_write()` |
| AUD-04 | High | Graphics / Reliability | [render_d3d11.c](src/render/render_d3d11.c) | **Fixed** | Guarded minimized window (`win_w <= 0 || win_h <= 0`) and checked `IDXGISwapChain1_Present()` for `DXGI_ERROR_DEVICE_REMOVED`/`DXGI_ERROR_DEVICE_RESET` |
| AUD-05 | Medium | Memory safety | [ekorun.c](src/ekorun.c) | **Fixed** | Checked `fseek()`/`ftell()` bounds and closed `FILE *` / freed `buf`/`vm` on error paths |
| AUD-06 | Medium | Memory safety / Leaks | [install.c](src/install.c), [setupui.c](src/setupui.c) | **Fixed** | Checked `_wcsdup()` return values in `install.c`; freed `_wcsdup()` copy in `setupui.c` if `PostMessageW()` fails |
| AUD-07 | Medium | Audio / Safety | [audio.c](src/audio.c) | **Partial** | Fixed rate/pos guard, `A.rec` locking, handle leak on `CreateThread()` failure, and double `audio_record()` leak. *Deferred:* `AUDCLNT_E_DEVICE_INVALIDATED` hot-reopen |
| AUD-08 | Medium | Correctness / Bounds | [ekovm.c](src/ekovm.c) | **Partial** | Fixed `(uint64_t)b + pc` wrap check, `list_add()` return value so `o->count` cannot drift, and recursion depth cap (32) in `FOREACH`. *Deferred:* `msgmask` `>` vs `>=` (matches `nobj + 1` alloc) and per-VM PRNG state |
| AUD-09 | Medium | UX / Readiness | [view.c](src/view.c), [USAGE.md](docs/USAGE.md), [ROADMAP.md](ROADMAP.md) | **Fixed** | Esc pauses/goes back (never quits in play/menus), focus loss pauses sim & sound in interactive runs, `G`/`C` gated behind `--cam`/`--debug`/`--dev-keys`, and offers to copy valid original `game.sav` into `saves\game.sav` |
| AUD-10 | Medium | CLI parsing | [main.c](src/main.c) | **Partial** | Strict trailing-char checks on `--mode` and `--scale`, explicit `<flag> needs a value` errors, checked `.pcm` write/close in `avi_dump()`. *Deferred:* `_wtoi`/`_wtof` cleanup in `view.c` |
| AUD-11 | Medium | Architecture / Maintainability | [view.c](src/view.c), [particle.c](src/particle.c), [menu.c](src/menu.c), [render_vk.c](src/render/render_vk.c) | **Deferred** | `src/view.c` decomposition (16,161 lines) should be done in its own dedicated PR |
| AUD-12 | Medium | Build & CI | [build.yml](.github/workflows/build.yml) | **Partial** | Added `push` (`main`) and `pull_request` triggers and `py_compile` check for `tools/*.py`. *Deferred:* `build.bat` incremental/sanitize targets |
| AUD-13 | Low | Graphics / Edge cases | [render_d3d11.c](src/render/render_d3d11.c), [render_vk.c](src/render/render_vk.c), [rhi.c](src/render/rhi.c) | **Fixed** | Checked `remake()` recovery result, fixed stale error text, validated `rhi_texture_create()` args, used `$XDG_CACHE_HOME`/`$HOME/.cache` on POSIX for Vulkan cache, added `default:` in `rhi_create()` |
| AUD-14 | Low | Disc / Installer hygiene | [osfile.h](src/disc/osfile.h), [osfile.c](src/disc/osfile.c), [cab.c](src/disc/cab.c), [install.c](src/install.c), [nsis.c](src/disc/nsis.c) | **Partial** | Added `osf_remove()` and cleaned up `.partial` on errors, dynamic UTF-8 buffer in `json_str()`, doubling realloc and overflow-safe offset check in `nsis.c`. *Deferred:* streaming CAB directory parsing |
| AUD-15 | Low | Shim & Texpack | [d3d9_shim.c](src/shim/d3d9_shim.c), [texpack.c](src/texpack.c) | **Partial** | Checked `GetModuleFileNameA()` return in `d3d9_shim.c`; guarded `w <= 0 || h <= 0` in `texpack_texture()`. *Deferred:* POSIX `level_read_file()` (Phase 8) |
| AUD-16 | Low | Docs drift | [ROADMAP.md](ROADMAP.md) | **Fixed** | Updated line 336 from `"Steps 1–203 are done"` to `"Steps 1–205 are done"` |

---

## 2. Changes Applied on `audit`

### Batch 1 — Installer, Disc Reader, Save Integrity
- **`src/disc/disc.h`, `src/disc/osfile.h`, `src/disc/osfile.c`:** Declared `disc_safe_relpath()` and added cross-platform `osf_remove()` (`DeleteFileW` / `unlink`).
- **`src/disc/iso9660.c`:** Implemented `disc_safe_relpath()` (rejects empty, leading `/` or `\`, `:`, control chars `< 0x20`, and `..` segments) and `safe_component()` (additionally rejects `/` or `\` inside ISO9660/Joliet directory record names and `.`/`..`).
- **`src/disc/cab.c`:** Replaced local `safe_name()` with shared `disc_safe_relpath()`; removed `.partial` files on write/close/rename failure.
- **`src/disc/nsis.c`:** Switched `n->files` growth from `+1` per entry to doubling capacity; replaced `n->data_base + off` addition with subtraction-based overflow-safe bounds checks in `nsis_file_data()`.
- **`src/install.c`:**
  - Checked `_wcsdup()` return values in `record()` and `install_setup()`.
  - Validated `disc_safe_relpath()` in `write_file()`, `install_setup()`, and `install_verify()`.
  - Guarded `wcsrchr(dir, L'\\')` against `NULL`, rejected `size > 0xFFFFFFFFu`, and deleted `.partial` files on write/rename error in `write_file()`.
  - Updated `json_str()` to dynamically allocate the UTF-8 buffer when > 2048 bytes and check `WideCharToMultiByte()` return value.
  - Checked `fseek()`/`ftell()` (`len > 0 && len <= 16 MiB`) and verified `end - (ph + 1) >= 41 && ph[41] == '"'` before copying SHA-1 hashes in `install_verify()`.
- **`src/save.c`:** Zero-initialized `*s` and required `fread()` to read the full `sizeof *s` bytes in `save_read()`. Made `save_write()` write to `<path>.partial`, check `fwrite()`/`fclose()`, remove `.partial` on error, atomically replace the destination (`MoveFileExW` / `_wrename`), handle `/` as well as `\`, and only update `s->version` on success. Added `#include <windows.h>` under `#ifdef _WIN32`.
- **`src/setupui.c`:** Stored `_wcsdup(text)` and freed it if `PostMessageW()` fails in `hook_say()`.

### Batch 2 — Renderer, Audio, Script VM, Shim, Texpack
- **`src/render/render_d3d11.c`:** Added `device_lost` flag; guarded `rhi_present()` against minimized windows or lost device; captured `IDXGISwapChain1_Present()` return value and reported `DXGI_ERROR_DEVICE_REMOVED`/`DXGI_ERROR_DEVICE_RESET` with `GetDeviceRemovedReason()`; checked `remake()` recovery return value in `rhi_set_options()`; updated stale `"only the D3D11 backend is built so far"` message; validated `w > 0 && h > 0 && levels && levels[i]` in `rhi_texture_create()`.
- **`src/render/rhi.c`:** Added `default:` case in `rhi_create()` reporting unknown backend ID.
- **`src/render/render_vk.c`:** On POSIX, resolved `StrawberryRE.vkcache` under `$XDG_CACHE_HOME` or `$HOME/.cache` instead of CWD fallback alone.
- **`src/audio.c`:** Guarded `!(step > 0.0) || !(pos >= 0.0)` in `mix()`; locked `A.rec` updates in `run()`; closed `A.ready`/`A.stop` handles on `CreateThread()` failure; finalized and closed any prior recording if `audio_record()` is called twice.
- **`src/ekovm.c`:** Changed `list_add()` to return `int` so `o->count` only increments when an entry is allocated; widened `b + pc` bounds checks to `uint64_t`; added recursion depth guard (`depth > 32`) via `eko_run_depth()` in `FOREACH`.
- **`src/ekorun.c`:** Checked `fseek()`/`ftell()` bounds (`0 < sz <= 64 MiB`) and closed `f` / freed `buf`/`vm` on error paths.
- **`src/shim/d3d9_shim.c`:** Checked `GetModuleFileNameA()` return value before using `g_dir`.
- **`src/texpack.c`:** Guarded `!bgra || w <= 0 || h <= 0` in `texpack_texture()`.

### Batch 3 — CLI, CI, Documentation
- **`src/main.c`:** Rejected trailing characters on `--mode` (`%lc`) and `--scale` (`wcstol` with `*end` check); reported explicit `<flag> needs a value` errors for `--dest`, `--lang`, `--scale`, `--key`, `--button`, and `--dir`; checked `fwrite()` and `fclose()` on the `.pcm` output in `avi_dump()`.
- **`.github/workflows/build.yml`:** Added `push` (`main`) and `pull_request` triggers (keeping releases tag-only) and added a `py_compile` syntax check step over `tools/*.py`.
- **`ROADMAP.md`:** Updated line 336 from `"Steps 1–203 are done"` to `"Steps 1–205 are done"`.

### Batch 4 — Desktop Readiness (`AUD-09`)
- **`src/view.c`:**
  - Replaced instant `VK_ESCAPE` quit with `ui.esc_hit`: in gameplay opens pause menu (`MENU_KEY(0xb)`), in menus/pause triggers Back (`MENU_KEY(7)`), in boot videos skips the video, and in bare viewer mode (`!w.have_text`) still exits; respects player keybindings.
  - Added `ui.focused` tracking (`WM_SETFOCUS` / `WM_KILLFOCUS`): in interactive runs, pauses simulation/boot clock, calls `snd_mode(0)` + `snd_music_pause(0)` (when music volume > 0), and sleeps 16 ms until refocused, resetting `last` on resume to avoid a dt spike.
  - Added `--dev-keys` option and gated `G`/`C` camera toggles behind `dev_keys || debug || cam != NULL`.
  - When `--save` is omitted in interactive runs and `saves\game.sav` is missing, checks for a valid `<game>\game.sav` (via `save_check`/`save_read`) and offers a non-destructive `MessageBoxW` copy into `saves\game.sav` (via atomic `save_write`).
- **`docs/USAGE.md`:** Documented `--dev-keys` / `--debug` / `--cam` gating for `G` and `C`.
- **`ROADMAP.md`:** Ticked all five completed items in Phase 7 §7.6 (including `AUD-04`'s D3D11 device-lost detection).

---

## 3. Verification Run

All builds succeeded with **0 warnings and 0 errors**:
- `cmd /c build.bat disctool` → `out\disctool.exe` (exit 0)
- `cmd /c build.bat ekorun` → `out\ekorun.exe` (exit 0)
- `cmd /c build.bat` → `build\original\d3d9.dll`, shaders (28 DXBC, 15 SPIR-V), `StrawberryRE.exe` (exit 0)
- `cmd /c build.bat dev` → `out\strawberryre.exe` (exit 0)
- `cmd /c build.bat rhitest` → `build\rhitest.exe` (exit 0)

All automated and targeted checks passed:
- `python tools/disctest.py out/disctool.exe`: **25 images, 12 cabinets, 300 damaged cabinets — 364 checks passed, 0 failed** (exit 0)
- `build\rhitest.exe --need 0`: **49 cases on 3 backends (`D3D11 (feature level 11_0)`, `Vulkan 1.4`, `D3D9`), 98 comparisons, 0 failed** (exit 0)
- `py_compile` across all `tools/*.py`: **ok** (exit 0)
- CLI smoke checks on `out\strawberryre.exe`: `--version` (0), `--install --dest` (1, `--dest needs a value`), `--install foo --scale 2abc` (1), `--config --mode 1024x768foo` (1), `--view LvlMenu --dir` (1, `--dir needs a value`)
- Edge-case checks: `ekorun.exe` on empty file (1, `invalid file size`); `strawberryre.exe --verify` on `../evil` path (1, `INVALID ../evil`); `strawberryre.exe --verify` on truncated SHA-1 `"1234"` (1, `install.json lists no files`)

---

## 4. What Was Not Verified / Deferred

- **Not verified at runtime:** full game playback with game disc data, `d3d9.dll` shim inside original `Strawberry.exe`, WASAPI audio by ear, Linux/POSIX build (`build.sh`), ASan/UBSan run.
- **Deferred items:**
  - `AUD-07` (remaining): `AUDCLNT_E_DEVICE_INVALIDATED` audio endpoint hot-reopen.
  - `AUD-08` (remaining): `msgmask` `>` vs `>=` check against shipped scripts; per-VM `g_holdrand`.
  - `AUD-10` (remaining): strict `_wtoi`/`_wtof` parsing in `view.c`.
  - `AUD-11`: incremental split of `src/view.c` (16,161 lines).
  - `AUD-12` (remaining): incremental/skip flags and `sanitize` target in `build.bat`.
  - `AUD-14` (remaining): streaming CAB directory parse instead of upfront allocation.
  - `AUD-15` (remaining): POSIX `level_read_file()` in `src/level/mat.c` (Phase 8).
