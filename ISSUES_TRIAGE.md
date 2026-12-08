# Issue triage

What each GitHub issue is, what the evidence says, and where it stands as of **v0.4.1**
(2026-12-08). Issue numbers are those of `github.com/spacestate1/albw-native`.

## Open issues

| # | Title | Kind | Status / notes |
|---|---|---|---|
| 84 | [Feature request] Hide mouse cursor when controller is used | request | open: auto-hide cursor on gamepad input (especially useful for streaming setups) |
| 79 | savestate: unsized `--defsym` aliases (e.g. `sead_Framework_Run`) block cross-build loads on padding shifts | bug | open: `tools/gen_names.py` exports unsized `--defsym` aliases from `native/names.txt`; padding shifts change effective symbol size and cause false refusal on cross-build state load |
| 75 | render/lyt: dungeon map floor selector labels (`5F`, `4F`, `3F`, …) are blank on bottom screen | bug | open: button frames and Link's head icon render, floor number labels missing (verified vs Azahar 2127.1 in Lorule Castle 5F) |
| 74 | render: PICA fog follow-ups from #73 (`003CBF44` default `gr` block & multi-LUT save-state registry) | bug | open: deferred follow-ups from PR #73 (`BOOT_LOG` 225) |
| 72 | Unable to switch between Hyrule and Lorule maps | bug / UI | open: in single-screen mode with a controller on the map screen, the Hyrule/Lorule map toggle cannot be selected |
| 70 | Misc graphical bugs | bug | open: Buzz Blobs visible underground before pop-out; cut signs/scarecrow vanish abruptly; intermittent Item/Gear buttons replaced by rupee digits; corner merge split; Lorule fissure colour-invert effect; cracks not shown on the map |
| 69 | Crashes in the final cutscenes | crash | open: two crashes in the cutscenes after beating the final boss (the credits and post-credits scene still play); known remaining endgame crash |
| 68 | Fairy revive black screen | bug | open: death / fairy-revive blackout circle closes too far and blanks out the entire screen instead of leaving Link visible |
| 67 | Can't scroll map floors with controller | bug / UI | open: on dungeon maps, controller highlight skips the up/down scroll arrows beyond immediately adjacent floors |
| 65 | Request: Option to hide hearts and energy meter | request | open: OLED burn-in mitigation request |
| 64 | Request: Ghidra versions of the 64-bit layout-critical matched functions in the snapshot (for an arm64 / iOS build) | request | open: community arm64/XNU guest-base port request |
| 63 | Splash sound effects | bug / audio | open: sound effects for entering and leaving water are cut off short |
| 61 | Wrong collision detection ? (Turtle Rock Ice Rod lava platforms) | bug | **fixed in v0.3.0** (PR #49: Ice Rod lava platform collider fix & legacy state repair; reporter confirmed resolved in comments; issue still open on tracker) |
| 40 | Washed out color - Saturation option? | request / visual | open: Brightness and Contrast sliders added in v0.2.29 (`Esc > Display`); saturation option still requested |
| 38 | [request] auto update | request | **partially done in v0.3.0** (PR #49: launch update notifications on Windows & AppImage, plus opt-in Windows one-click updater with SHA-256 verification & rollback in `Esc > Support`; issue still open on tracker) |
| 32 | Support for compressed roms | request | open: not started |
| 28 | Can cheats be added? | request | open: not started (debug warp / spawn tools exist under `Esc > Advanced`) |
| 22 | 21:9 32:9 support? | request | open: widescreen (`F10`) is 16:9 only; wider aspect ratios need culling / edge checks |
| 19 | Suggestions & Feedback: FPS Issues in Cutscenes and Dialogues | perf / UI | **FPS confirmed resolved** by reporter (stable 60 FPS with VSync/perf updates); pause UI overhaul & fullscreen hotkey (`F11` / `Alt+Enter`) shipped in v0.4.0 (PR #71); issue still open on tracker |
| 11 | Linux AppImage Will Not Open After Failure to Import `.3ds` | Linux | **fixed in v0.2.16 / v0.2.26**: invalid / wrong-region / encrypted `.3ds` is reported clearly and forgotten (`rom_forget`) so the next launch asks again; awaiting reporter / still open on tracker |
| 6 | Launcher and portable installation | request | portable mode done (v0.2.7, `albw-data` / `ALBW_DATA_DIR`; Windows fixes in v0.2.17) and RecompLauncher supported (v0.2.26, #20); standalone launcher window not planned |
| 3 | Support for 120+ FPS (even if through Interpolation) | request | open: not started (60 Hz single-clock pacing with high-refresh/VRR support shipped in v0.3.0) |
| 2 | Would you make an ARM64 build for Linux plz | request | open: 32-bit ARM (`armhf`) source build (first commit of #16) and AYN Thor panel (#18) merged; native 64-bit ARM not done |
| 1 | [Request] Stereoscopic 3D and compatibility with texture packs | request | open: Citra/Azahar new-hash texture packs done (v0.2.13, async decode in v0.3.0); stereoscopic 3D not started |

## Closed issues

| # | Title | Resolution |
|---|---|---|
| 82 | 0.4.0 won't launch on steam deck | **fixed in v0.4.1** (PR #83, BOOT_LOG 227): `GL_HIDDEN` keeps `gl.h` pointers out of `.dynsym` so Steam's `gameoverlayrenderer.so` no longer crashes; enforced by `tools/link.sh` and `tools/make_release_appimage.sh` |
| 81 | `SDL_Init (retry): wayland not available` | **fixed in v0.4.1** (PR #83, BOOT_LOG 227): release AppImage SDL3 rebuilt with verified Wayland + X11 drivers and working automatic Wayland -> X11 retry fallback |
| 62 | Boulder Maimais | **fixed in v0.4.0** (PR #78): primary-symbol binding fix for `func_00513400` |
| 56 | Crash when upgrading weapons with Mother Maiamai's | **fixed in v0.2.32** (PR #59, BOOT_LOG 223) |
| 55 | Unable to select Bell with controller, on overworld as well, using 0.2.29 | **fixed in v0.2.31** (BOOT_LOG 220): bell selectable with HD texture packs |
| 54 | Crash: access violation after 4883 s (Windows) | closed |
| 53 | Crash at Desert Palace boss | **fixed in v0.2.31** (BOOT_LOG 221): boss hit crash & boss death sounds |
| 52 | Crash when using the Sand Rod on buried chests | **fixed in v0.2.30** (PR #48) |
| 50 | Fullscreen option missing | **fixed in v0.2.30** (BOOT_LOG 219) and rebuilt menu (`Esc > Display > Fullscreen`, `F11` / `Alt+Enter`) |
| 44 | Add USA rom | closed (not planned: decompiled code & addresses are tied to the European release) |
| 43 | Can't select bell on map screen with controller | **fixed in v0.2.29 / v0.2.31** (BOOT_LOG 216, 220) |
| 39 | Cannot rename Link at profile selection | **fixed in v0.2.28** (native Name Entry overlay, upgraded in v0.4.0) |
| 37 | Crash when exiting the Swamp Palace | **fixed in v0.2.28** (PR #41: crash leaving a sage's room after rescue) |
| 34 | Crash on Visiting Hyrule Castle | **fixed in v0.2.27** (Hyrule Castle sound crash) |
| 33 | Could not load EGL library | **fixed in v0.2.29** (X11 fallback when 32-bit `libEGL` is missing) |
| 31 | Game is crashing after File Select (Ayn Thor) | **fixed in v0.2.27 / v0.2.28** (BOOT_LOG 214, 215: VRAM address no longer hard-coded) |
| 29 | Hyrule Castle 4F softlock after Yuga turns Zelda into a painting | closed |
| 27 | Crash after 12 s (Windows, RecompLauncher) | user error (USA ROM `CTR-P-BZLE`); clear popup + exit code 3 since v0.2.26 |
| 26 | Crash after 2 s (Windows, RecompLauncher) | user error (USA ROM `CTR-P-BZLE`); same as #21 |
| 25 | Option to remove touch controller | **done in v0.2.26** (`Esc > Screens > On-screen controls`: On / Auto / Off) |
| 24 | App crashed right after importing the game (Android) | **fixed in v0.2.26**: bad file explained in popup and copied `rom.3ds` deleted |
| 23 | AYN Thor (two-screen layout, auto-hide touch controls) | **done in v0.2.26** (`Second display` Auto/On/Off & `On-screen controls` Auto; PR #18 for Linux ARM) |
| 21 | Crash after 3 s (Windows, RecompLauncher) | user error (USA ROM `CTR-P-BZLE`); clear popup since v0.2.26 |
| 20 | RecompLauncher support | **done in v0.2.26** (`packaging/recomplauncher.json`, `ALBW.exe --rom`) |
| 14 | No user-visible way to choose game language | **done in v0.2.15** (`Esc > File > Language`, `layout.cfg`, system locale default) |
| 13 | Game won't start (Windows hang / crash) | closed: thread-exit freeze fixed in v0.2.15, atomic `pread` fix in v0.2.16 |
| 12 | Crash after file selection screen (Windows hang) | **fixed in v0.2.15** (FLS thread-exit destructor fix; confirmed by reporter) |
| 10 | Black screen after file select (Windows) | **fixed in v0.2.15** (and `launch_reserved` for `apphelp.dll` clash); closed |
| 9 | Add version number to the `.appimage` | **done in v0.2.7** |
| 8 | Can't start from Game Mode (SteamOS) | **fixed in v0.2.10 / v0.2.19** (AppImage SDL3 X11 backend + no-FUSE runtime fallback) |
| 7 | Can't start the game (Windows boot freeze) | **fixed in v0.2.11 / v0.2.15** (WaitOnAddress locks + FLS destructors; confirmed by reporter) |
| 5 | Port doesn't use dGPU on Linux | closed (NVIDIA hybrid GPU selection + `ALBW_GPU=integrated`) |
| 4 | Support for Texture Pack | **done in v0.2.13** (Citra/Azahar new-hash format; async decode in v0.3.0) |

## Historical technical notes (resolved Windows & packaging milestones)

- **Windows freeze family (#7, #10, #12, #13 — fixed v0.2.11 / v0.2.15 / v0.2.16):**
  1. `__cxa_guard_release` unlocked a static-init lock from a non-owning thread, corrupting Windows
     SRWLOCKs; replaced with WaitOnAddress mutexes/condvars (`windows/loader.c`, v0.2.11).
  2. `pthread_key_create` (`FlsAlloc(NULL)`) ignored the `thread_finished` key destructor, so ended
     game threads never returned their app-core scheduler token; fixed via FLS destructor callbacks
     (`lx_key_create`, v0.2.15, verified with `ALBW_SELFTEST_THREAD=1` and on real hardware).
  3. Non-atomic `lseek` + `read` in `pread` corrupted concurrent multi-thread ROM reads; fixed in
     v0.2.16 (`ALBW_SELFTEST_PREAD=1`: 0/16000 errors).
  4. `apphelp.dll` memory clash resolved via suspended-child `VirtualAllocEx` reservation
     (`launch_reserved`).
- **Windows save states & portable mode (#6 — fixed v0.2.17):**
  - Pinned emulated TLS slots (`slot_pin_tls` in `native/sdk/os.c`) so save states reload cleanly
    across restarts on Windows.
  - `lx_mkdir` in `windows/loader.c` handles drive-root permission errors when launched from a root
    working directory.
- **Steam Deck / Linux AppImage launch (#8, #81, #82 — fixed v0.2.10 / v0.2.19 / v0.4.1):**
  - v0.2.10 bundled X11 in AppImage SDL3; v0.2.19 added the no-FUSE extract-and-run runtime stub for
    Steam's `pressure-vessel` container; v0.4.1 restored verified Wayland + X11 drivers with working
    fallback (#81) and hid `gl.h` function pointers from `.dynsym` to stop crashing Steam's overlay
    (#82).
- **RecompLauncher, wrong-ROM popup, Android second screen & touch controls (#20, #21, #23–#27 —
  shipped v0.2.26):**
  - `packaging/recomplauncher.json` shipped at the root of both the Windows zip and Linux AppImage;
    `ALBW.exe --rom <file>` supported.
  - Invalid / wrong-region / encrypted ROMs show a clear popup, forget the path (and delete Android's
    copied `rom.3ds`), and exit with code 3.
  - Android supports `second_screen auto|on|off` (Presentation SurfaceView + EGL context in
    `native/platform/screen2.c`) and `touch_controls on|off|auto`.
- **Save-state compatibility across builds (v0.2.30–v0.4.0, PR #80):**
  - Cross-build conversion (`native/runtime/ss_convert.c`) relocates code/static pointers, routes
    `do_save`/`do_load` through `albw_ss_fp_tail`, skips non-blocking helpers in `never_blocks[]`,
    and protects/repairs cached RomFS metadata tables (`SS_ROMFS_NTABLES`, PR #80). Remaining alias
    size-mismatch edge case is tracked in #79.
