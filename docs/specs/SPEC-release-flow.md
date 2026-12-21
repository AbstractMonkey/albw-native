# SPEC: Release Flow: One Script, Smoke-Tested Shipped Files

| | |
|---|---|
| Status | **1.0 disposition (2026-12-20, [STATUS.md](../../STATUS.md#road-to-10)): IMPLEMENTED for the AppImage and the Windows zip; one planned addition for 1.0:** `tools/release.sh` builds, checks and checksums only `ALBW-native-v<X.Y.Z>-x86_64.AppImage` and `ALBW-windows-v<X.Y.Z>.zip`, and smoke-tests the AppImage; the Windows zip is smoke-tested separately on Windows (`tools/smoke_release_windows.ps1`). **Planned:** the armv7 Android APK built by `tools/release.sh` (today `packaging/android/build_apk.sh`, run by hand) with its checksum in `SHA256SUMS`, and an armv7 device row in the release checklist. **IMPLEMENTED** in PR #111 (`948cf0dc`: `tools/release.sh`, `tools/smoke_release.sh`, `tools/smoke_release_windows.ps1`, `tools/pr_dump.py`, the `release` skill), with PR #128 (system clang of the pinned major). DRAFT rev 1 (2026-12-11), written after the v0.5.0 release |
| Base | `master` @ `1d29b8f8` (v0.5.0) |
| Related | PR #108 (v0.5.0 bump), PR #109 (LLVM pin), GitHub #81 / #82 (the v0.4.1 hotfix), [AGENTS.md](../../AGENTS.md) sections 3, 5, 6, 7 |
| Decision owner | Sean |

All paths are relative to the repository root; links are written relative to this file.

## 1. Why

The v0.5.0 release worked, but most of its time went into rebuilding the process, not running it:

- **No runbook.** The steps came from the v0.4.1 bump commit (`507a28c0`: `VERSION`, `STATUS.md`, `native/BOOT_LOG.md`), two packaging scripts and old session logs.
- **Environment surprises found mid-release:**
  - the release AppImage step needs podman or docker, and neither was usable in the WSL distro;
  - the host tests ran on clang 23 locally against clang 18 in CI, with one local failure (fixed by PR #109);
  - Windows-side shells mangled WSL paths.
- **Nobody started the files that ship before players did.** The host tests, the `.dynsym` check and the SDL backend check all run on build outputs or on test programs. v0.4.0 passed every check that existed then and still failed to start on Wayland desktops (#81) and under Steam's overlay (#82).
- **Release notes were assembled by hand:** PR descriptions and comments fetched with an ad-hoc script.

## 2. Goals and non-goals

Goals:

1. **One command builds a release candidate** from a clean `master`: build, host tests, packages, smoke tests and checksums, or a stop with the reason.
2. **The shipped files are started before upload.** The AppImage is started in the scenarios #81 and #82 broke; the Windows zip is started on the real GPU.
3. **Release notes are drafted from PR descriptions and comments only**, through a dump tool, so no per-PR release-note line is needed (Sean, 2026-12-11).
4. **Publishing stays a human decision.** Everything up to a draft release is automatic; tagging and publishing, and the issue replies that follow, wait for Sean.

Non-goals:

- **Building releases in GitHub Actions.** The build reads the game code from the user's own ROM, which can't go to CI. A self-hosted runner is more upkeep than the ~15-minute local build.
- **Gameplay testing.** The smoke test proves the shipped file starts, renders and reaches the title screen in each launch environment. It does not play the game.
- **Changing game code for testability.** The smoke test runs the unmodified shipped files, using existing switches only.

## 3. Feasibility (measured 2026-12-11 on the v0.5.0 AppImage)

- WSL (Ubuntu 24.04) has the 32-bit Mesa GL and EGL (`libgl1-mesa-dri:i386` 25.2.8). Under `xvfb-run` with `LIBGL_ALWAYS_SOFTWARE=1`, the shipped AppImage rendered with llvmpipe ("GL: Mesa | llvmpipe ... 4.5 Core").
- With isolated `HOME` / `XDG_*` / `ALBW_*` directories and `ALBW_SHOT=300,900`:
  - frame 900 came about **50 s** after start;
  - frame 300 is still black;
  - frame 900 shows the title screen (logo over Hyrule, 958 distinct colours sampled on the top screen).
- AppRun writes the game's whole log to `${XDG_STATE_HOME:-$HOME/.local/state}/albw-port/last-run.log`. The first line has the version, the video driver, `LD_PRELOAD`, and game-mode / Steam-container flags.
- The switches the smoke test needs already exist:
  - `ALBW_SHOT` / `ALBW_SHOT_DIR` (`platform.c` `shot_maybe`): PPM screenshots of both screens at given presented frames;
  - `ALBW_NO_UPDATE_CHECK=1` and `ALBW_NO_POPUP=1`: no network call, no dialogs;
  - `ALBW_AUDIO=0`;
  - the isolation variables listed in AGENTS.md section 7.
- There is no exit-after-N-frames switch. The harness waits for the frame's screenshots, then stops the process group.
- `native/platform/test/gl_interpose_probe.c` (#82's probe) builds as a 32-bit shared object. Preloaded with `ALBW_PROBE_LOADGL=1 ALBW_PROBE_CALL=1`, it resolves and calls `glGetString` the way Steam's `gameoverlayrenderer.so` does, and prints `probe: verdict: ...`.
- On Windows, `ALBW.exe` honours a preset `HOME` (`windows/loader.c`) and writes `albw.log` next to itself. An extracted copy in a temporary folder is therefore isolated.

## 4. Design

### 4.1 `tools/release.sh <version>` (Linux / WSL release checkout)

Stops at the first failure, with its log:

1. **Preflight:**
   - the tree is clean and `HEAD == origin/master`;
   - `VERSION` equals the argument;
   - the pinned LLVM (`tools/llvm_version`) is installed;
   - podman or docker can start a container;
   - the ROM path exists (`ALBW_ROM` or `~/.config/albw-port/rom_path`);
   - `xvfb-run` and `unzip` are present.
2. **Build:** `ALBW_LLVM=<pin> ./build.sh --no-deps`.
3. **Host tests:** `ALBW_LLVM=<pin> bash tools/run_host_tests.sh`. Any failed suite stops the release.
4. **Packages:** `tools/make_release_appimage.sh` (container; its SDL backend, `.dynsym` and glibc checks) and `bash windows/build_windows.sh` (its imports check). Both are copied as the release asset names into `build/release/v<version>/`.
5. **Package checks:** the `VERSION` inside the AppImage and inside the zip equals the argument.
6. **Smoke test:** `tools/smoke_release.sh` on the AppImage (4.2).
7. **`SHA256SUMS`** for both assets.

Upload, release notes and publishing are not in the script; they run from the Windows side with `gh` (4.5).

### 4.2 `tools/smoke_release.sh <AppImage>`: four launch scenarios

Each scenario starts the AppImage under `xvfb-run` with llvmpipe, with fresh isolated directories, `ALBW_SHOT=<frame>` (default 900), no update check, no pop-ups and no audio. It waits for the screenshots, up to 300 s, then stops the process group.

| Scenario | Environment | Proves |
|---|---|---|
| `x11` | `DISPLAY` only | the AppImage starts and renders |
| `wayland-fallback` | `WAYLAND_DISPLAY` names a socket that refuses connections; `DISPLAY` set | #81: AppRun picks `wayland,x11`, SDL's Wayland start fails, SDL falls back to X11 |
| `steam-overlay` | `LD_PRELOAD` = the 32-bit `gl_interpose_probe.so` (`ALBW_PROBE_LOADGL=1 ALBW_PROBE_CALL=1`) | #82: a preloaded library's `glGetString` resolves to libGL, not into the game, and the game still starts |
| `gamescope` | `GAMESCOPE_WAYLAND_DISPLAY` + `DISPLAY` + the probe in `LD_PRELOAD` | Steam Deck Game Mode: AppRun drops `LD_PRELOAD` and picks X11 |

Each scenario passes only if all of these hold:

- both screenshots of the frame exist;
- the top screen is not blank: at least 100 distinct colours in a 1-in-97-pixel sample (v0.5.0: 958);
- the log names `ALBW native <version>` and `OpenGL renderer ready`;
- the log has none of `stub ... called`, `runtime_fatal`, `Segmentation`, `SIGSEGV`, `SIGABRT`, `Aborted`, or the probe verdict `INTERPOSED`;
- the scenario's own marker is in the log:
  - `wayland-fallback`: the AppRun line shows `SDL_VIDEO_DRIVER=wayland` (else **not exercised**), with the `,x11` fallback;
  - `steam-overlay`: a `probe: verdict:` line without `INTERPOSED`;
  - `gamescope`: `game mode=1`, `SDL_VIDEO_DRIVER=x11`, and no `probe:` output (AppRun dropped the preload).

A scenario whose path the host can't take fails as **not exercised**, rather than passing. Example: AppRun didn't choose Wayland because the 32-bit `libxkbcommon` is missing.

The script writes `build/release/smoke/<scenario>/`: the log, the screenshots (PPM and PNG) and a one-line verdict.

### 4.3 `tools/smoke_release_windows.ps1 <zip>`

On the Windows host, with the real GPU:

1. Refuse if any `ALBW*` process is running (AGENTS.md section 7: never two GPU instances).
2. Extract the zip to a temporary folder.
3. Start `ALBW.exe` with the ROM, an isolated `HOME`, `ALBW_SHOT`, no update check, no pop-ups and no audio.
4. Wait for the screenshots, up to 180 s, then stop it.
5. Apply the same checks to `albw.log` next to the extracted exe.

### 4.4 `tools/pr_dump.py`

Lists the PRs merged since a tag:
- PR numbers come from the commit subjects between the tag and `origin/master`: `(#N)` for squash merges, `Merge pull request #N`.
- For each PR, it writes the title, merge time, body, issue comments, review bodies and review comments to one JSON file via `gh api`.

Release notes are drafted from that file alone.

### 4.5 The `release` skill (`.claude/skills/release/SKILL.md`)

The runbook, loaded only when a release is being made:

1. Version-bump PR (`VERSION`, `STATUS.md`, `BOOT_LOG.md`), with a Codex review at medium effort for docs-only diffs.
2. `pr_dump.py`, then a release-notes subagent that reads only that dump and leads with breaking changes.
3. `tools/release.sh` in WSL.
4. The Windows smoke test.
5. A draft release with assets and `SHA256SUMS`.
6. **Stop for Sean's go-ahead** before publishing.
7. Publish, then reply on the fixed issues.

Includes the environment notes that cost time on v0.5.0.

## 5. Risks

- **llvmpipe hides GPU-driver problems.** It proves startup, symbol binding and driver choice, not NVIDIA / AMD behaviour. The Windows smoke test runs on the real GPU, and real hardware remains Sean's playtest.
- **Timing:** ~50 s per scenario at 900 frames, so about 4 minutes for the AppImage. The frame count is a flag.
- **Host coverage of `wayland-fallback`:** it needs the 32-bit `libxkbcommon` and `libEGL` that AppRun checks for. The script reports **not exercised** rather than passing when they're missing.

## 6. Decisions

- **D1 (taken, Sean):** release notes come from PR descriptions and comments; no per-PR release-note field.
- **D2 (proposed, awaiting Sean):** one container runtime for releases: podman in the WSL distro. It needs no daemon and no Docker Desktop WSL integration, and v0.5.0 was built with it. Docker remains a fallback through `ALBW_CONTAINER`.
- **D3 (taken, Sean):** the LLVM major is pinned in `tools/llvm_version` and used by CI, host tests and releases (PR #109).
