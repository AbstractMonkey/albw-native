# Repo-Level Implementation Footguns & Build Invariants

Keep these repository-specific rules in mind when modifying native C code, decomp overrides, link/build scripts, or running verification in this checkout.

## 1. `tools/gen_stubs.py` and Optional Weak Hooks
- **Do not declare bare undefined `__attribute__((weak))` symbols** (`extern int foo(void) __attribute__((weak));` with no body) for optional native hooks. Historically `tools/gen_stubs.py` ran `nm -u --format=just-symbols`, which treated ELF weak undefineds (`w`) identically to strong undefineds (`U`) and generated strong `runtime_fatal("stub ... called")` tripwires in `build/stubs.c`. When triggered, those shadowed the expected `NULL` weak check and aborted at runtime (for example, `albw_camera_quake_level` and `albw_rumble_player_hp` crashing on first frame once a controller was connected).
- **`gen_stubs.py` (`strong_undefs`) now collects only strong (`U`) undefined symbols**, and `tools/link.sh` fails the link if any `ALBW_*` or `albw_*` symbol appears in `build/stubs.c`.
- **Still provide weak default bodies** (e.g. returning `0`, `-1`, or `-1.0f`) in optional hook owners (`native/platform/platform.c`, `native/render/h3d.c`, `native/platform/rumble_hooks.c`), so host tools and `link.sh` resolve cleanly without relying on NULL function pointers, while strong game-side implementations override them at link time.

## 2. Save-State Compatibility (`native/runtime/ss_convert.c`) & Prologues
- **Preserve `albw_ss_frame_point`, `do_save`, and `plat_end_frame` prologues.** Check with `llvm-objdump -d` / `objdump -d` in `build/win/albw` when touching runtime or platform frame code.
- **Keep `noinline`** on helpers called across save/restore or inside hot platform paths (`plat_end_frame`, `menu_event`, `menu_activate`, `sel_composite`, `plat_window_geom_event`, `plat_fullscreen_set`).
- **Audit `never_blocks[]` against both `build/albw` and `build/win/albw`:** Every newly added helper in `never_blocks[]` must appear with `nm` symbol count `== 1` in **both** ELFs. Clang `-O2` inlines static helpers without `noinline` (causing count `0`); prune any inlined entry rather than keeping dead names.
- **`frame_point_tail()` ordering:** Keep `frame_point_tail()` before `same_code()` in `ss_convert.c` so `do_save`/`do_load` returns always route through `albw_ss_fp_tail` (`ret-fp-tail`) even when register allocation (`%ebp`/`%edi`) swaps across builds with identical prologues.

## 3. Controller & Rumble Testing Blind Spot
- **Headless smoke tests without an attached controller keep `rumble_is_active_target() == 0`**, which short-circuits `plat_rumble_frame()` before `rumble_hooks_tick()` / `rumble_hooks_read_game()` ever runs.
- Always inspect `build/stubs.c` to verify zero `albw_*`, `ALBW_*`, or `rumble_*` symbols are stubbed, and exercise `rumble_hooks_read_game()` with an active rumble target (`rumble_is_active_target() == 1`) and a spawned player (`o->valid == 1`) — both in host tests and on hardware with a controller attached when possible.

## 4. Windows Cross-Build & Loader Invariants (`windows/build_windows.sh`, `windows/loader.c`)
- Invoke `bash windows/build_windows.sh` (it is stored mode `100644` in git).
- Every non-weak `UND` dynamic symbol in `build/win/albw` must be provided by `windows/loader.c` (`I("name", ...)`) or exported by `SDL3.dll`; `build_windows.sh` enforces `imports, all provided`.
- Keep `--image-base,0x02000000 --dynamicbase --nxcompat --large-address-aware` on `ALBW.exe` so ASLR placement stays clear of the `0x00100000..0x007FFFFF` 3DS code address range.

## 5. WSL, Windows & Multi-Remote Workflow Hygiene
- **Line endings:** Keep pure LF (`\n`, zero `\r`) across source and shell scripts; Windows editors (`edit_file`) write `\r\n`, so always strip `\r` bytes before WSL builds and run `git diff --cached --check` before committing (`core.autocrlf=input`).
- **WSL environment:** Use `wsl -d mac-recomp -u root`; do not `rsync` the 30k-file checkout over `/mnt/c` (clone locally inside WSL and fetch commits over `/mnt/c`).
- **GPU & live user data isolation:** Verify `Get-Process -Name 'ALBW*' -ErrorAction SilentlyContinue` is empty before launching `ALBW.exe`; never run concurrent GPU instances; isolate smoke runs via `HOME`, `XDG_*`, `ALBW_ROM`, `ALBW_STATE_DIR`, `ALBW_SAVE_DIR`, `ALBW_LAYOUT_CFG`, `ALBW_TEXTURE_PACK`, `ALBW_PROGRAM_CACHE`, and `ALBW_PROGRAM_BIN` so live user saves (`~/.local/share/albw-port`) and configs (`~/.config/albw-port`) are never touched.
- **Remotes (`origin` vs `upstream` vs `public-pr`):**
  - `origin`: Private fork `AbstractMonkey/albw-native-dev` (active unified `master` and day-to-day pushes/builds).
  - `upstream`: `spacestate1/albw-native` (read-only upstream sync source; **never** push directly).
  - `public-pr`: `AbstractMonkey/albw-native` (public PR bridge holding open upstream PRs; **only** push clean release/PR branches here when intentionally bundling changes for upstream).
