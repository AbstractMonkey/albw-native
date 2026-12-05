# Contributor & Agent Guidelines (`albw-native`)

Key repository invariants and subtle footguns to keep in mind before modifying native code, decompiled overrides, or build/link tooling.

## 1. Linker Tripwire Stubs & Optional Weak Hooks (`tools/gen_stubs.py`, `tools/link.sh`)
- **Do not rely on bare undefined `__attribute__((weak))` declarations** (`extern int foo(void) __attribute__((weak));` with no body) for optional native hooks unless `tools/gen_stubs.py` explicitly filters weak symbols. Historically `llvm-nm -u --format=just-symbols` treated ELF weak undefined references (`w`) identically to strong undefineds (`U`), causing `build/stubs.c` to emit a fatal `runtime_fatal("stub ... called")` tripwire that shadowed the expected `NULL` check once the runtime path became active (e.g., when a controller connected).
- **Prefer weak default definitions** returning a safe sentinel (`0`, `-1`, `-1.0f`) alongside any hook declaration—matching the pattern in `native/platform/platform.c` and `native/render/h3d.c`—and check `build/stubs.c` after `tools/link.sh` to ensure no native port helper or `ALBW_*`/`albw_*` symbol became a tripwire stub.

## 2. Save-State Compatibility (`native/runtime/ss_convert.c`) & Prologues
- **Keep frame prologues stable** for `albw_ss_frame_point`, `do_save`, and `plat_end_frame`; verify with `llvm-objdump -d` / `objdump -d` when modifying runtime or platform frame boundaries.
- **Mark out-of-line hot/menu helpers `__attribute__((noinline))`** when called from `plat_end_frame`, `menu_event`, or `menu_activate` so cross-build `callsite_map` matching and `never_blocks[]` names stay predictable.
- **Verify `never_blocks[]` symbols with `nm` on both Linux (`build/albw`) and Windows (`build/win/albw`) binaries:** Static helpers without `noinline` are often inlined under `-O2` (`nm` count `0`); only list helpers that actually emit symbols (`count == 1`).

## 3. Game Pointers & Decomp Hygiene (`native/` & `tools/check_arm_ptrs.py`)
- **Never hardcode raw 3DS EU addresses** in native or decompiled override C sources; always go through symbol tables/aliases (`native/symbol_aliases*.txt`) or literal-pool relocations. Run `tools/check_arm_ptrs.py` if available in the branch.
- Respect `-msse2 -mfpmath=sse -ffp-contract=off` float rules (no x87 excess precision / no FMA contraction) documented in `native/gameplay/AUDIT.md` when touching game math or physics overrides.

## 4. Windows Cross-Build & Loader Invariants (`windows/build_windows.sh`, `windows/loader.c`)
- Invoke `bash windows/build_windows.sh` (stored mode `100644`).
- Every non-weak `UND` dynamic symbol in `build/win/albw` must exist in `windows/loader.c`'s `I("name", ...)` table or be exported by `SDL3.dll` (`build_windows.sh` enforces `imports, all provided`).
- Preserve `--image-base,0x02000000 --dynamicbase --nxcompat --large-address-aware` on `ALBW.exe` so ASLR placement clears the `0x00100000..0x007FFFFF` 3DS code address space.

## 5. Host Tests, Controller Coverage & Runtime Isolation
- Compile and test portable C modules cleanly under both `-m32` and `-m64` with `-Wall -Wextra -Werror` (for example `native/core/test/run_tests.sh`, `native/framework/test`, `native/gameplay/test`, `native/hot`, `native/refs/lms/test/run_tests.sh`, and `tools/run_host_tests.sh` where present).
- **Controller-only paths:** Headless runs without an attached controller skip gamepad-active callbacks. Whenever modifying `input.c` or rumble/haptic code, double-check `build/stubs.c` and exercise active-target paths in unit tests and on hardware when possible.
- **Line endings:** Keep pure LF (`\n`, no `\r`) across C sources and shell scripts; strip CR bytes if editing on Windows before committing.
- **Automated run isolation:** Isolate automated test runs with `HOME`, `XDG_CONFIG_HOME`, `XDG_DATA_HOME`, `XDG_STATE_HOME`, `ALBW_ROM`, `ALBW_STATE_DIR`, `ALBW_SAVE_DIR`, and `ALBW_LAYOUT_CFG` so live user saves and configs are never modified, and avoid concurrent GPU instances.
