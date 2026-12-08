# Repo-Level Implementation Footguns & Build Invariants

Keep these repository-specific rules in mind when modifying native C code, decomp overrides, link/build scripts, or running verification in this checkout.

## 1. `tools/gen_stubs.py` and Optional Weak Hooks
- **Do not declare bare undefined `__attribute__((weak))` symbols** (`extern int foo(void) __attribute__((weak));` with no body) for optional native hooks. Historically `tools/gen_stubs.py` ran `nm -u --format=just-symbols`, which treated ELF weak undefineds (`w`) identically to strong undefineds (`U`) and generated strong `runtime_fatal("stub ... called")` tripwires in `build/stubs.c`. When triggered, those shadowed the expected `NULL` weak check and aborted at runtime (for example, `albw_camera_quake_level` and `albw_rumble_player_hp` crashing on first frame once a controller was connected).
- **`gen_stubs.py` (`strong_undefs`) now collects only strong (`U`) undefined symbols**, and `tools/link.sh` fails the link if any `ALBW_*` or `albw_*` symbol appears in `build/stubs.c`.
- **Still provide weak default bodies** (e.g. returning `0`, `-1`, or `-1.0f`) in optional hook owners (`native/platform/platform.c`, `native/render/h3d.c`, `native/platform/rumble_hooks.c`), so host tools and `link.sh` resolve cleanly without relying on NULL function pointers, while strong game-side implementations override them at link time.

## 2. Save-State Compatibility (`native/runtime/ss_convert.c`) & Prologues
- **Preserve parked-thread frame prologues & bodies:** keep `albw_ss_frame_point`, `do_save` (`native/runtime/savestate.c`), `plat_end_frame` (`native/platform/platform.c`), and `wait_vblank` / `present_maybe` (`native/sdk/gfx.c`; active 60 Hz pacing routes through `wait_vblank_paced` so `wait_vblank` stays byte-compatible for older states). Check with `llvm-objdump -d` / `objdump -d` in `build/win/albw` when touching runtime or platform frame code.
- **Keep `noinline`** on helpers called across save/restore or inside hot platform paths (`plat_end_frame`, `wait_vblank`, `wait_vblank_paced`, `menu_event`, `menu_activate`, `sel_composite`, `plat_window_geom_event`, `plat_fullscreen_set`).
- **`never_blocks[]` link-time check (`tools/link.sh`):** `tools/link.sh` parses `never_blocks[]` in `native/runtime/ss_convert.c` and fails the link on duplicate entries, malformed literals, or any name defined more than once (`T`/`t`/`W`/`w` count `> 1`) in the output ELF (skip only for debugging with `ALBW_NO_NEVER_BLOCKS_CHECK=1`). Older, inlined, or other-platform names intentionally stay listed so save states from earlier builds continue converting; when adding a *new* active non-blocking helper, verify it appears with `nm` symbol count `== 1` in both `build/albw` and `build/win/albw` (or mark it `noinline` if `-O2` inlined it).
- **`frame_point_tail()` ordering:** Keep `frame_point_tail()` before `same_code()` in `ss_convert.c` so `do_save`/`do_load` returns always route through `albw_ss_fp_tail` (`ret-fp-tail`) even when register allocation (`%ebp`/`%edi`) swaps across builds with identical prologues.
- **RomFS metadata protection (PR #80):** `ss_convert.c` excludes the game's cached RomFS tables (`SS_ROMFS_NTABLES` at `albw_data + 0x5940`) from cross-build pointer relocation and repairs legacy states corrupted by earlier builds. Verify any changes with `runtime_ss_compile` (`ss_romfs_test`) in `tools/run_host_tests.sh`.

## 3. Linux Exported-GL `.dynsym` Check & AppImage Packaging (`v0.4.1`, #81 / #82)
- **Keep GL function pointers hidden (`GL_HIDDEN`):** `-rdynamic` exports global variables into `.dynsym`. Exporting `native/platform/gl.h`'s GL function-pointer variables interposes `libGL` for preloaded libraries such as Steam's `gameoverlayrenderer.so`, causing immediate crashes in Steam Desktop Mode (GitHub #82). Keep hidden visibility (`GL_HIDDEN`) on `GL_DECLARE` in `native/platform/gl.h` and on every `GL_DEFINE` (`native/platform/platform.c`, `native/frontend/qt/fe_gl.c`).
- **Automated `.dynsym` enforcement:** Both `tools/link.sh` and `tools/make_release_appimage.sh` run `readelf -W --dyn-syms` and fail the build if any non-`UND` `gl*`, `egl*`, or `glX*` symbol is exported.
- **Release AppImage (`tools/make_release_appimage.sh`):** Builds inside an Ubuntu 22.04 container (`podman` or `docker`; override with `ALBW_CONTAINER=<path>`), fails loudly on any package/CMake/build error, verifies the bundled 32-bit SDL3 carries both `wayland` and `x11` video drivers plus PulseAudio (GitHub #81), checks zero exported GL symbols (#82), and enforces glibc ceilings (`<= 2.34` on `build/albw`, `<= 2.35` on `libSDL3.so.0`).
- **Video-driver fallback (`native/platform/video_driver.h`):** SDL3 reads its own environment copy and env vars outrank normal hints; when retrying across drivers (Wayland -> X11), clear `SDL_VIDEO_DRIVER` / `SDL_VIDEODRIVER` in both copies and set the hint at `SDL_HINT_OVERRIDE` priority.

## 4. Controller & Rumble Testing Blind Spot
- **Headless smoke tests without an attached controller keep `rumble_is_active_target() == 0`**, which short-circuits `plat_rumble_frame()` before `rumble_hooks_tick()` / `rumble_hooks_read_game()` ever runs.
- Always inspect `build/stubs.c` to verify zero `albw_*`, `ALBW_*`, or `rumble_*` symbols are stubbed, and exercise `rumble_hooks_read_game()` with an active rumble target (`rumble_is_active_target() == 1`) and a spawned player (`o->valid == 1`) — both in host tests and on hardware with a controller attached when possible.

## 5. Windows Cross-Build & Loader Invariants (`windows/build_windows.sh`, `windows/loader.c`)
- Invoke `bash windows/build_windows.sh` (it is stored mode `100644` in git).
- Every non-weak `UND` dynamic symbol in `build/win/albw` must be provided by `windows/loader.c` (`I("name", ...)`) or exported by `SDL3.dll`; `build_windows.sh` enforces `imports, all provided`.
- Keep `--image-base,0x02000000 --dynamicbase --nxcompat --large-address-aware` and `--stack=0x200000,0x20000` on `ALBW.exe` so ASLR placement stays clear of the `0x00100000..0x007FFFFF` 3DS code address range and large Linux stack frames do not trip Windows stack-guard commits.
- Packages `ALBW.exe`, `albw`, `albw.ssmap`, `SDL3.dll` (3.4.20), `mesa/` (Mesa 26.2.1 fallback), `HOW TO PLAY.txt`, `VERSION`, `recomplauncher.json`, and `roms/` into `build/windows-release/` and `build/ALBW-windows.zip`.

## 6. Host Test Suite (`tools/run_host_tests.sh`)
- Run `bash tools/run_host_tests.sh` (no ROM or full decomp build required). On hosts without 32-bit multilib, set `ALBW_HOST_TESTS_NO_32BIT=1`. To run `video_driver_test` against a custom SDL3 prefix, set `ALBW_HOST_TESTS_SDL3_PREFIX_32` / `ALBW_HOST_TESTS_SDL3_PREFIX_64`.
- Runs **13 always-on suites** (`check_arm_ptrs`, `scripts_and_metadata` including `.gitattributes` LF/CR tripwire, `render_standalone`, `platform_standalone`, `linux_launch`, `layout`, `qt_c_compile`, `runtime_ss_compile`, `native/core`, `native/framework`, `native/gameplay`, `native/hot`, `native/refs/lms`) plus **2 optional differential suites** (`tools/tests/link_walk_test.sh`, `tools/tests/view_projection_test.sh` when `-m32`, `build/decomp/shared/include`, and commit `fed0c5f3` are present).

## 7. WSL, Windows & Multi-Remote Workflow Hygiene
- **Line endings (`.gitattributes`):** `.gitattributes` enforces `* text=auto eol=lf` across all tracked text files (and `binary` on assets/archives/binaries), and `tools/run_host_tests.sh` (`scripts_and_metadata`) fails if any tracked text file contains a `\r` (CR) byte. Windows editors (`edit_file`) may write `\r\n`, so always strip `\r` bytes before WSL builds and run `git diff --cached --check` before committing (`core.autocrlf=input`).
- **WSL environment:** Use `wsl -d mac-recomp -u root`; do not `rsync` the 30k-file checkout over `/mnt/c` (clone locally inside WSL and fetch commits over `/mnt/c`).
- **GPU & live user data isolation:** Verify `Get-Process -Name 'ALBW*' -ErrorAction SilentlyContinue` is empty before launching `ALBW.exe`; never run concurrent GPU instances; isolate smoke runs via `HOME`, `XDG_*`, `ALBW_ROM`, `ALBW_STATE_DIR`, `ALBW_SAVE_DIR`, `ALBW_LAYOUT_CFG`, `ALBW_TEXTURE_PACK`, `ALBW_PROGRAM_CACHE`, and `ALBW_PROGRAM_BIN` so live user saves (`~/.local/share/albw-port`) and configs (`~/.config/albw-port`) are never touched.
- **Remotes (`origin` vs `upstream` vs `public-pr`):**
  - `origin`: Private fork `AbstractMonkey/albw-native-dev` (active unified `master` and day-to-day pushes/builds).
  - `upstream`: `spacestate1/albw-native` (read-only upstream sync source; **never** push directly).
  - `public-pr`: `AbstractMonkey/albw-native` (public PR bridge holding open upstream PRs; **only** push clean release/PR branches here when intentionally bundling changes for upstream).
