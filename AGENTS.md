# Repo-Level Implementation Footguns & Build Invariants

Keep these repository-specific rules in mind when modifying native C code, decomp overrides, link/build scripts, or running verification in this checkout.

## 1. `tools/gen_stubs.py` and Optional Weak Hooks
- **Do not declare bare undefined `__attribute__((weak))` symbols** (`extern int foo(void) __attribute__((weak));` with no body) for optional native hooks. Historically `tools/gen_stubs.py` ran `nm -u --format=just-symbols`, which treated ELF weak undefineds (`w`) identically to strong undefineds (`U`) and generated strong `runtime_fatal("stub ... called")` tripwires in `build/stubs.c`. When triggered, those shadowed the expected `NULL` weak check and aborted at runtime (for example, `albw_camera_quake_level` and `albw_rumble_player_hp` crashing on first frame once a controller was connected).
- **`gen_stubs.py` (`strong_undefs`) now collects only strong (`U`) undefined symbols**, and `tools/link.sh` fails the link if any `ALBW_*` or `albw_*` symbol appears in `build/stubs.c`.
- **Still provide weak default bodies** (e.g. returning `0`, `-1`, or `-1.0f`) in optional hook owners (`native/platform/platform.c`, `native/render/h3d.c`, `native/platform/rumble_hooks.c`), so host tools and `link.sh` resolve cleanly without relying on NULL function pointers, while strong game-side implementations override them at link time.

## 2. Save States: Same-Build Required, Cross-Build Best-Effort (`native/runtime/savestate.c`, `ss_convert.c`)
- **Required:** a state saved by a build loads correctly in that same build, both in the same process and in a fresh process. Keep `sizeof` / layout checks on saved sections working so a mismatched state is refused rather than misread.
- **Best-effort, not a constraint (decided 2026-12-10):** loading a state saved by a *different* build goes through `ss_convert.c`, which may refuse it. That is acceptable and users are warned about it. Do **not** keep parked-function prologues or bodies (`plat_end_frame`, `wait_vblank`, `present_maybe`, `do_save`, `albw_ss_frame_point`, ...) byte-compatible, add `noinline` for save-state reasons, add helpers to `never_blocks[]`, or extend `ss_convert.c`'s code matching for a change you are making. Reviewers: cross-build save-state compatibility is out of scope; don't flag it.
- **The one limit:** don't make `ss_convert.c` *more* permissive. A refused state is fine; a converted state that resumes in different code is not.
- **Automatic checks stay green:** `tools/link.sh`'s `never_blocks[]` check (no duplicate or malformed entries, no listed name defined more than once in the ELF; `ALBW_NO_NEVER_BLOCKS_CHECK=1` skips it for debugging), and, if you edit `ss_convert.c`, `ss_convert_test` / `ss_romfs_test` in `tools/run_host_tests.sh` (keep `frame_point_tail()` before `same_code()`, and the RomFS table exclusion from PR #80).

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
- Runs **19 always-on suites** (`check_arm_ptrs`, `scripts_and_metadata` including `.gitattributes` LF/CR tripwire, `render_standalone`, `platform_standalone`, `linux_launch`, `layout`, `qt_c_compile`, `runtime_ss_compile`, `snapshot_hygiene`, `ghidra_alt`, `decomp_tools`, `ctor_sweep`, `indirect_args`, `native/core`, `native/framework`, `native/gameplay`, `native/hot`, `native/refs/lms`, `native/audio` (mixer non-finite gain guard, no SDL)) plus **2 optional differential suites** (`tools/tests/link_walk_test.sh`, `tools/tests/view_projection_test.sh` when `-m32`, `build/decomp/shared/include`, and commit `fed0c5f3` are present).

## 7. WSL, Windows & Multi-Remote Workflow Hygiene
- **Line endings (`.gitattributes`):** `.gitattributes` enforces `* text=auto eol=lf` across all tracked text files (and `binary` on assets/archives/binaries), and `tools/run_host_tests.sh` (`scripts_and_metadata`) fails if any tracked text file contains a `\r` (CR) byte. Windows editors (`edit_file`) may write `\r\n`, so always strip `\r` bytes before WSL builds and run `git diff --cached --check` before committing (`core.autocrlf=input`).
- **WSL environment:** Use `wsl -d mac-recomp -u root`; do not `rsync` the 30k-file checkout over `/mnt/c` (clone locally inside WSL and fetch commits over `/mnt/c`).
- **GPU & live user data isolation:** Verify `Get-Process -Name 'ALBW*' -ErrorAction SilentlyContinue` is empty before launching `ALBW.exe`; never run concurrent GPU instances; isolate smoke runs via `HOME`, `XDG_*`, `ALBW_ROM`, `ALBW_STATE_DIR`, `ALBW_SAVE_DIR`, `ALBW_LAYOUT_CFG`, `ALBW_TEXTURE_PACK`, `ALBW_PROGRAM_CACHE`, and `ALBW_PROGRAM_BIN` so live user saves (`~/.local/share/albw-port`) and configs (`~/.config/albw-port`) are never touched.
- **Remotes:**
  - `spacestate1/albw-native` is the canonical repo, and we are contributors on it (the repo owner granted write access). Push feature branches there and open PRs against its `master`. Change `master` only by merging a reviewed PR; never push to it directly.
  - `AbstractMonkey/albw-native-dev` is the private fork. It mirrors `spacestate1/albw-native` `master`: after merges, fast-forward it (never force-push), and use it for private experiments that should not be public.
  - `AbstractMonkey/albw-native` is the public fork. It's no longer needed for upstream PRs, because branches now go to `spacestate1/albw-native` directly.
  - Remote names differ between checkouts (a Windows checkout's `origin` may be `spacestate1/albw-native`). Check `git remote -v` before pushing, and go by the repo URL rather than the remote name.

## 8. Releases (`tools/release.sh`, `.claude/skills/release/`)
- Cut releases with the `release` skill. [docs/specs/SPEC-release-flow.md](docs/specs/SPEC-release-flow.md) explains the design.
- `tools/release.sh X.Y.Z` (WSL release checkout `/root/albw-release`, clean `origin/master`) builds with the pinned LLVM (`tools/llvm_version`, which CI also uses), runs the host tests, packages both builds and smoke-tests the shipped AppImage. Any failure stops the release.
- **The smoke test runs the unmodified shipped files.** `tools/smoke_release.sh` covers the x11, #81 wayland-fallback, #82 steam-overlay and gamescope scenarios under xvfb + llvmpipe. `tools/smoke_release_windows.ps1` runs the zip on the host GPU and refuses while any `ALBW*` process runs. Don't add game-code hooks for them; they use only existing switches (`ALBW_SHOT`, isolation variables).
- Draft releases only. Tagging, publishing and issue replies wait for Sean's go-ahead.
