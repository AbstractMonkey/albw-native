# SPEC: Update Flow: a Notice Players Can Dismiss, a Check on Every Launch, One-Click Updates

| | |
|---|---|
| Status | **1.0 disposition (2026-12-20, [STATUS.md](../../STATUS.md#road-to-10)): IMPLEMENTED** (PR #115, shipped in v0.6.1; tests `update_ui_test`, `update_flow_test`, `appimage_update_test` in `tools/run_host_tests.sh`). Covers the Windows zip and the Linux AppImage; source builds, armhf and Android do not check, by design (section 4). IMPLEMENTED rev 3 (2026-12-11): Codex SPEC review applied (section 8); implementation notes in section 9 |
| Base | `master` @ `1ad40974` (v0.5.0 + #109..#112) |
| Related | GitHub #38 (update notifier, phases 1 and 2), PR #71 (menu overhaul), [SPEC-release-flow.md](SPEC-release-flow.md), [AGENTS.md](../../AGENTS.md) sections 2, 5, 7, 8 |
| Decision owner | Sean |

All paths are relative to the repository root; links are written relative to this file.

## 1. Why

Sean's complaints, 2026-12-11:

1. **The update notice can't be cleared.** It stays on the title screen until the player updates.
2. **The check runs about once a day.** It should run on every launch.
3. **Updating should be one click,** if that's feasible.

The audit (section 2) also found that the notice sends players to a menu page that no longer exists.

## 2. What exists today (audited at `1ad40974`)

### 2.1 The check

The game has no network code, by design. A launcher asks GitHub and writes `<config dir>/update.cache`, which the game reads (`native/platform/update_ui.h`, shared schema):

- **Windows:** `ALBW.exe` (`windows/update_check.h`) starts a low-priority thread. It sleeps 3 s, then uses WinHTTP (loaded from System32) to call `GET https://api.github.com/repos/spacestate1/albw-native/releases/latest` with an ETag and 3 s / 4 s timeouts. Besides the tag and release URL, it stores the Windows zip asset's URL, size and SHA-256. The SHA-256 is GitHub's server-computed `digest` field.
- **Linux AppImage:** `packaging/appimage/AppRun` runs the same request from a double-forked background job with the host's `curl` or `wget`. It reads the JSON with grep and sed, and writes only five keys (no asset fields).
- **Not covered:** builds from source (`run.sh`), the armhf bundle and Android don't check at all.
- **Frequency:** `albw_upd_due` asks when it never asked before, when the running version changed, or when **86400 s** have passed (`ALBW_UPD_COOLDOWN`). Every HTTP answer (200, 304, 403, 5xx) restarts that clock. The bash copy in AppRun applies the same rule.
- **Opt-out:** `ALBW_NO_UPDATE_CHECK=1`, or `update_check 0` / `off` in `layout.cfg`. The menu toggle is **Esc > Support > Auto check for updates**, and its value reads "Daily". The smoke tests rely on the variable (`tools/smoke_release.sh`, `tools/smoke_release_windows.ps1`).

### 2.2 The notice

- `menu_update_banner` (`native/platform/menu.c`) draws a gold pill reading `Update available: vX  (Esc > About)` on every frame while the title screen or file select is showing (`at_title()`).
- There's no dismiss, snooze or skip state anywhere. The only ways to get rid of it are turning checks off or updating.
- **"Esc > About" doesn't exist.** PR #71 reorganised the menu into File / Display / Screens / Controls / Support / Advanced. Every update row is under **Support**.
- The launcher's post-update message (`ALBW_UPDATE_STATUS`: "Updated to vX…" or "Rolled back to vX") is captured by `update_ui_startup_status()`, but its only caller discards it. The player never sees it.

### 2.3 Windows one-click install: it exists

`windows/README.md` is right that a one-click download and install exists:

1. `launch_reserved` (`windows/loader.c`) sets `ALBW_CAN_SELF_UPDATE=1` and a one-shot request token.
2. When the cache holds a valid tag-bound zip URL, SHA-256 and size, **Esc > Support** shows **Download & install vX** as its first row. A second press within 8 s confirms.
3. The game writes the token and exits with code 42.
4. The outer `ALBW.exe` (`windows/update_install.h`, about 2000 lines, hardened over F1..F14) then:
   - takes a per-folder mutex and checks that the folder is writable;
   - downloads over WinHTTP, following at most 3 redirects to allow-listed hosts, with a stall timeout and an overall cap;
   - verifies the SHA-256 on the same handle;
   - extracts the zip, refusing zip-slip, symlinks and zip bombs, and never touching protected user paths;
   - checks the payload (`ALBW.exe`, `albw`, `albw.ssmap`, `SDL3.dll`, and a `VERSION` that equals the tag);
   - swaps the files, keeping a `backup-<old>/` folder;
   - starts the new build inside a Job object and waits up to 60 s for its first-frame boot marker;
   - on failure, rolls back and offers to relaunch the old version.

**Why players don't experience it as one click:**

1. The notice points to a page that doesn't exist, and nothing on it says the update can be installed.
2. The install row sits in the Support tab, which most players never open.
3. It doesn't say the game will quit (unsaved progress is lost).
4. The "Updated to vX" confirmation is never shown, so a working update looks like nothing happened.
5. A read-only folder (`Program Files`) is found only *after* the player confirms: the installer stops with a message box, having already closed the game.
6. The check runs only once a day, so a release can take up to 24 h to show up.

### 2.4 Linux AppImage install: missing

- `update_ui_can_install()` is compiled to return 0 outside Windows.
- AppRun ignores exit code 42.
- With a terminal attached, AppRun `exec`s the game, so nothing is left to supervise it.

### 2.5 Release assets

`tools/release.sh` writes `SHA256SUMS` (GNU format: `<hex>  <name>`). However, the v0.5.0 GitHub release has only two assets: `ALBW-native-v0.5.0-x86_64.AppImage` (17.4 MB) and `ALBW-windows-v0.5.0-experimental.zip`. **`SHA256SUMS` was not uploaded,** even though `.claude/skills/release/SKILL.md` says it is. Both assets carry a GitHub `digest` (`sha256:...`), which GitHub computes at upload time.

## 3. Prior art (research, 2026-12-11; sources in the PR)

- **Dismissal:** PCSX2, DuckStation, RPCS3 and Sparkle all offer **Skip this version**, which stores one version string; a newer version prompts again. Their **Remind me later** saves nothing, so the prompt returns on the next launch. A manual check ignores the skip. Nobody prompts during gameplay; PCSX2 and RPCS3 refuse while a game is running.
- **Frequency:** PCSX2, DuckStation, RPCS3, Dolphin and Azahar check on **every launch**, asynchronously, with an off switch. Sparkle defaults to daily.
- **GitHub limits:** unauthenticated calls get **60 requests per hour per IP**. GitHub only promises that a 304 is free for *authorized* requests, so an anonymous client must not count on ETags to save quota. PCSX2 and RPCS3 run their own update APIs partly for this reason.
- **AppImage self-replace:** PCSX2, DuckStation and RPCS3 all gate on `$APPIMAGE` (set by the runtime, symlinks resolved). PCSX2 and DuckStation write `$APPIMAGE.new` next to the file, copy its mode, rename the old file to `.backup` and the new one over it, then relaunch. None of them handles read-only folders or rolls back a half-done swap. AppImageLauncher watches `~/Applications` for `*.AppImage`, so a staging file should not end in `.AppImage`. RPCS3 had to unset `APPDIR` before relaunching (rpcs3#7414). The AppImage docs' first rule: never download an update without the user's explicit consent.
- **Verification:** RPCS3 checks the size and SHA-256 from its API; PCSX2 and DuckStation check nothing beyond TLS; Dolphin signs its manifests with Ed25519.

## 4. Goals and non-goals

Goals:

1. **The notice never sits on screen.** It's a short toast at the title screen with an obvious way to act on it. The player can skip a version (stored, until a newer version comes out) or snooze it.
2. **Check on every launch.** The check stays asynchronous and time-limited and never delays the start. It backs off after rate limits, and offline it falls back silently to the last answer.
3. **Updating from the notice takes one menu action plus a confirm,** on Windows (already implemented) and on the Linux AppImage (new). Both verify the SHA-256 before anything changes and roll back if the new build doesn't start.
4. **Every menu path players are told is correct** (Sean, 2026-12-11).
5. **The opt-out keeps working:** the menu toggle, `layout.cfg` and `ALBW_NO_UPDATE_CHECK`.

Non-goals:

- **Network code in the game.** The launchers keep doing the networking.
- **Self-update for source builds, armhf or Android.** Source builds update with `git pull` and `./build.sh`; Android updates through its APK.
- **UAC elevation on Windows.** A read-only folder gets "Get vX from GitHub" instead.
- **Signed releases (Ed25519).** We trust TLS and GitHub, as RPCS3 does (D8).
- **Delta updates (zsync / AppImageUpdate).** The AppImage is 17 MB.

## 5. Design

### 5.1 The check: every launch, with a back-off

The shared schema gets one new cache key, `retry_after_epoch`. `albw_upd_due(c, now, ver)` becomes:

- **Due** when there's no previous answer, or the version that asked differs from the running one.
- **Not due** while `now < retry_after_epoch`. This is a back-off after an error answer. A value more than 1 h in the future counts as a broken clock and is ignored.
- **Not due** within **60 s** of the last answer (`ALBW_UPD_MIN_INTERVAL`). This guards launch/quit loops only (D3).
- **Due** otherwise: every launch.

`albw_upd_apply_response` sets the back-off:

| Status | Back-off |
|---|---|
| 403, 429 (rate limit or abuse) | `now + 3600` |
| 5xx and other non-200/304 statuses | `now + 600` |
| 200, 304 | cleared |
| no answer (offline, timeout) | cache untouched: the next launch tries again, and the game keeps showing the last good answer |

Both writers implement this: C on Windows (`update_check.h` uses the shared functions) and bash in the AppImage (5.4.1). The host tests pin the bash and C rules to the same cases.

**Privacy (README, HOW TO PLAY):**
- Each check is one HTTPS GET to `api.github.com`, carrying the User-Agent `albw-native/<version>` and, when cached, `If-None-Match`.
- GitHub sees your IP address and the game version. Nothing else is sent: no identifier, no settings, no hardware data.
- To turn it off: **Esc > Support > Auto check for updates**.

### 5.2 The notice

**Dismissal state.** The game writes it to its own file, `<config dir>/update.prefs`. It can't go in `update.cache`, which the launchers rewrite (AppRun drops unknown keys), and it isn't a setting that "Reset to defaults" should clear. The format is the cache's (`key=value`, size-capped):

```
skip_ver=v0.6.0        # Skip this version: no toast while latest <= v0.6.0
later_ver=v0.6.0       # Remind me later: no toast for this version ...
later_until=1765500000 # ... until this time (now + 24 h; D2)
```

The pure functions in `update_ui.h` (`albw_upd_prefs_parse`, `albw_upd_prefs_format`, `albw_upd_notice_state`) decide the state:

- **NONE:** no newer version, or the running version doesn't parse (dev build).
- **SKIPPED:** `latest <= skip_ver`. A newer release (`latest > skip_ver`) shows again.
- **LATER:** `latest <= later_ver` and `now < later_until`, where `later_until - now` is at most 24 h. A further-future value counts as a broken clock and is ignored.
- **SHOW:** otherwise.

The file is written to a temporary file of the process's own (`update.prefs.tmp.<pid>.<n>`, created with `open(O_CREAT | O_EXCL)`, so a file or link already at the name is never opened; the `layout.c` pattern, code review C4) and then renamed, using only C library calls `windows/loader.c` already imports (`open`, `fdopen`, `fwrite`, `rename`). A save that fails returns an error and leaves the choice in memory as it was.

**The toast:**

- It shows only when the state is SHOW, at the title screen or file select (as today), with the menu closed.
- It lasts **12 s per launch, per version** (D1). After that it is gone until the next launch, so it never sits there. The 12 s are counted as 720 drawn frames (60 Hz), not wall-clock time, and they start only once the top screen shows a picture: the game samples three rows of the top screen through its asynchronous readback ring (no frame stall), only while a toast is due, until it finds one lit. So the black boot (about 550 frames) doesn't use them up, and the toast is on screen over the intro and the title. They also don't start while the 8 s startup-status toast (below) is on screen. Without a stall-free readback (`ALBW_NO_ASYNC_READBACK`, or a GL without fences) the toast doesn't wait for a picture; if no picture is found in 1800 frames it starts anyway.
- Text: `Update v0.6.0 is out - open the menu (Esc / L3) > Support`, keeping the existing pill style.
- **Shortcut:** opening the menu while the toast is up lands on **Support**, on its first update row, instead of File. Esc / L3 then Enter is the whole path to the update.

**Support rows when a newer version exists**, in this order at the top of the section:

| Row | Value | Action |
|---|---|---|
| `Update to v0.6.0 now` | `Install` | **Install possible** (5.3, 5.4). First press arms it: `Quit & update to v0.6.0?`, and the footer warns that unsaved progress will be lost. Second press within 8 s confirms (D4). |
| `Get v0.6.0 from GitHub` | `Open` | **Install not possible** (source build, read-only folder, no `curl`/`wget`, asset metadata missing). Opens the release page. |
| `Remind me later` | `24 h` | Stores `later_ver` / `later_until`, hides the toast. Shown only in state SHOW. |
| `Skip v0.6.0` | `Skip` | Stores `skip_ver`, hides the toast. Shown in states SHOW and LATER. In state SKIPPED the row reads `Skipped v0.6.0 (no notice)` with value `Undo`, which clears it. After Later or Skip the cursor stays on the Skip row (else the first update row). |
| `Update status` | e.g. `v0.6.0 available` / `Up to date (v0.5.0)` / `Not checked yet` | Opens the release page (the release notes). |
| `Auto check for updates` | `Every launch` / `Off` / `Env Off` | The opt-out (unchanged key, new label). |

The update rows stay available in the menu whatever the dismissal state: Skip and Later only hide the toast. This matches "a manual check ignores the skip" in section 3.

**Startup status.** After an update or rollback, `ALBW_UPDATE_STATUS` is shown with the existing OSD toast (`ui_osd_toast`) for 8 s: `Updated to v0.6.0` in green, or `Update failed: <reason>` / `Rolled back to v0.5.0` in red. It is shown whether or not checks are on, because it reports something the player just did.

### 5.3 Windows

The installer stays as it is. The changes go around it:

1. The toast, the Support rows, the shortcut and the startup status (5.2).
2. **Writability first:** `launch_reserved` runs the existing `albw_win_upd_check_writable(exe_dir)` before it sets `ALBW_CAN_SELF_UPDATE=1`. A `Program Files` install then gets "Get vX from GitHub" instead of an install that fails after closing the game.
3. Every launch (5.1): the 86400 s cooldown goes away.
4. Comment and doc menu paths are corrected (5.6).

### 5.4 Linux AppImage

#### 5.4.1 Code layout

AppRun's update code moves into `packaging/appimage/albw-update.sh`, which AppRun sources. `tools/make_appimage.sh` copies it into the AppDir. The functions are small and testable on their own:

- **Check:** `upd_ver_cmp` (the shared ordering), `upd_cfg_dir`, `upd_enabled`, `upd_due`, `upd_api_get` (the one network call), `upd_check` / `upd_check_with`.
- **Install:** `upd_install_possible`, `upd_req_parse`, `upd_fetch` (`upd_fetch_now` plus the progress dialog), `upd_verify`, `upd_save_env` / `upd_env_cmd`, `upd_lock`, `upd_supervise`, `upd_install_file` (steps 0 to 7 below, with `upd_install_steps`, `upd_mv` and `upd_rollback_mv`).
- **AppRun** keeps only the glue: `upd_after_exit42` (authenticate, install, then start the new, restored or old game) and `upd_start_old`.

The test (5.7) sources the file with `upd_fetch` (or `upd_api_get`) replaced by a local-file copy or a stub, so it never touches the network.

#### 5.4.2 Getting the AppImage's digest

Bash can't safely pick the right asset's `digest` out of the JSON, and the C parser already does this for Windows. So:

- On a 200 with a usable release, `upd_check` also saves the response body as `<config dir>/update.release.json` (at most 512 KiB, temp file + rename).
- On a 304 it keeps the file. On a pre-release or unreadable answer it deletes it.
- `If-None-Match` is sent only when that file exists and its `tag_name` equals the cached `latest_ver`; otherwise the request is unconditional, so a lost or stale body is fetched again instead of being pinned by 304s (review finding 7).
- The game parses it with the shared `albw_upd_parse_github_json`. That function is extended to also find the asset named exactly `ALBW-native-<tag>-x86_64.AppImage`, with a `browser_download_url` bound to that tag, a `sha256:` digest and a size of at most 256 MiB. The game uses it only if its tag equals the cache's `latest_ver`.

#### 5.4.3 When the game offers "Update now"

AppRun sets `ALBW_CAN_SELF_UPDATE=1`, plus a fresh request token and request-file path (as on Windows), only if all of these hold:

- update checks are on;
- `$APPIMAGE` is set, is absolute and resolves to a regular file;
- the folder containing it (after `readlink -f`) is writable;
- `curl` or `wget` exists, and `sha256sum` (or `shasum -a 256`) exists;
- AppRun is supervising the game: when self-update is possible, AppRun runs the game as a child in terminal mode too, instead of `exec`.

`update_ui_can_install()` on Linux then also needs the parsed AppImage asset (5.4.2). Running from an extracted folder (no `$APPIMAGE`) or from a read-only location gets "Get vX from GitHub".

#### 5.4.4 The install (AppRun, after the game exits with 42)

0. **Lock:** take an exclusive lock keyed to the installed file (`flock` on `.<name>.update-lock` next to `T`, so two copies with different config folders still share it; else a `mkdir` lock), held until the boot check or the rollback is over. Under the lock, check that `T` is still the file this AppRun was started from (device and inode recorded at AppRun start). A second installer on the same AppImage gives up with "Another update is in progress" (review finding 2; Windows has the per-folder mutex).
1. **Authenticate:** read the request file once. Its first line must equal the token AppRun generated. Delete the file right away. On a mismatch, exit 42 as today.
2. **Parse:** the request file also carries `ver=`, `sha256=` and `size=`, written by the game from 5.4.2.
   - `ver` must match the version regex and be **strictly newer** than the running version (the shared ordering, ported to bash and pinned to the C cases by the tests; review finding 3).
   - `sha256` must be 64 lowercase hex digits; `size` must be numeric and at most 256 MiB.
   - The URL is **constructed** by AppRun, never read from the file: `https://github.com/spacestate1/albw-native/releases/download/<ver>/ALBW-native-<ver>-x86_64.AppImage`.
3. **Re-check** the target `T=$(readlink -f "$APPIMAGE")`: it is a regular file and its folder is writable.
4. **Download** into a fresh private staging folder `S=$(mktemp -d "<dir of T>/.albw-update.XXXXXX")`, on the same filesystem as `T`, as `S/new` (no name ending in `.AppImage`: the AppImageLauncher lesson). A stale or planted `T.new` symlink or hard link can't redirect the write (review finding 1).
   - curl: `--proto =https --proto-redir =https -fL --max-redirs 5 --connect-timeout 10 --speed-limit 1 --speed-time 30 --max-time 900 --max-filesize <size>`; wget equivalents.
   - Redirects go to GitHub's CDN; integrity comes from the hash, not the host.
   - When `zenity` exists and this isn't Game Mode, a pulsating "Downloading vX…" dialog is shown, and Cancel stops the download.
5. **Verify:**
   - the size is exact;
   - the SHA-256 equals the digest;
   - the ELF magic and the AppImage type-2 magic (`AI\x02` at offset 8) are present.
   - Then `chmod 755`.
   - On any failure, delete `S`; nothing has changed.
6. **Swap:**
   - Make the backup inside `S` (a hard link to `T`, else a copy), then rename it to `T.backup`. The rename replaces a stale `T.backup`, including a symlink, without following it.
   - Then `mv -f S/new T`. This is one `rename(2)` in the same folder, so atomic. The running old image keeps its inode and FUSE mount, so the running AppRun is unaffected.
   - If the `mv` fails, put nothing back (T was never touched) and delete `S`.
7. **Start the new version and wait for it to confirm:**
   - Run `T` with the original arguments, under `setsid`, as a child.
   - It gets the **original environment**: AppRun saves `LD_LIBRARY_PATH`, `LD_PRELOAD`, `SDL_VIDEO_DRIVER` and `SDL_VIDEODRIVER` at its top, and unsets `APPDIR`, `APPIMAGE`, `ARGV0`, `OWD` and the `ALBW_*` values it set itself.
   - Its own environment adds `ALBW_UPD_BOOT_TOKEN`, `ALBW_UPD_BOOT_MARKER` and `ALBW_UPDATE_STATUS=Updated to vX`.
   - The boot marker lives in a private `mktemp -d` folder. The game already writes it on its first frame (`update_ui_confirm_boot`).
   - Wait up to 60 s for the marker:
     - **Marker written:** success. AppRun waits for the child and exits with its code. `T.backup` is kept (D6).
     - **The child exits before writing the marker (whatever its exit code), or 60 s pass:** kill its process group, then `mv -f T.backup T` and **check the result** (review finding 4):
       - restored: start the restored `T` through its own AppRun (it rebuilds its library paths; the trial run has rebuilt the shared fallback-library folder with links into its own, now unmounted, image, so starting `$HERE/usr/bin/albw` directly could fail: review finding 5) with `ALBW_UPDATE_STATUS=Update to vX failed to start - went back to vY`;
       - not restored: show a dialog naming the exact backup path to copy back by hand, keep the backup, start nothing. (`S` is already gone: it is removed right after the swap.)
8. **Any failure in steps 1 to 6** (before anything ran from the new file, so the fallback-library folder is still this AppRun's): start the old game from the still-mounted image (`$HERE/usr/bin/albw`) with `ALBW_UPDATE_STATUS=Update failed: <reason>`, so the player sees why and keeps playing.

**Read-only location:** the game never offers the install (5.4.3), and step 3 catches a folder that became read-only meanwhile. **Path:** the update replaces the file at the same path, which keeps Steam shortcuts and desktop entries working, even though the file name then still carries the old version (D5).

### 5.5 What "one click" costs per platform

| Platform | Effort | Notes |
|---|---|---|
| Windows | Small: the installer exists | Toast, rows, shortcut, startup status, writability pre-check. `Program Files` stays manual (no UAC). |
| Linux AppImage | Medium | About 250 lines of bash plus the C asset parse and tests. Atomic rename, rollback via the existing boot handshake. |
| Source build / armhf / Android | Not attempted | No checker today; source builds update with `git pull` + `./build.sh`. |

### 5.6 Menu-path corrections (Sean, 2026-12-11)

| Where | Today | Corrected |
|---|---|---|
| title notice (`update_ui.c`) | `(Esc > About)` | `open the menu (Esc / L3) > Support` |
| `update_ui.h` header, `windows/update_check.h`, `AppRun`, `layout.h` | `Esc > About`, `Esc > About > Check for updates` | `Esc > Support > Auto check for updates` |
| Support help text | "Check GitHub Releases once daily on launcher startup." | "Ask GitHub for a newer release each time the game starts." |
| `windows/HOW_TO_PLAY.txt` (ships in the zip) | `Esc in the game > Help > "Copy log to clipboard"` | `Esc > Support > Copy diagnostic log`, plus the update and privacy paragraph |
| `windows/README.md`, `README.md` | opt-out "in `Esc > Support`" | `Esc > Support > Auto check for updates`; the Linux AppImage now installs too |
| `run.sh` banner, `render.c` prewarm log | `Esc > Video` | `Esc > Display > Camera zoom out`, `Esc > Advanced > Prewarm shaders` |
| `layout.h` (the `layout.cfg` reference) | `Esc > Video` for touch controls, brightness, contrast, VSync, fullscreen, shader loading | `Esc > Screens`, `Esc > Display`, `Esc > Display > Fullscreen`, `Esc > Advanced > Prewarm shaders` |
| `AppRun`, `make_armhf_bundle.sh`, `windows/loader.c` comments | "the game's Help menu (Esc) copies the log" | `Esc > Support > Copy diagnostic log` |
| game log on an available update (`menu.c`) | `update: vX is available (Esc > Support)` | unchanged (already right) |

Historical records (STATUS.md entries, BOOT_LOG.md, PLAN.md) describe the menu as it was at the time and stay as they are. Code comments that name old non-update menu paths (`Esc > Video` in `platform.c`, `vpad.c`, `view_projection.c`, `neighbour_terrain.c`; `Esc > Debug` in `debugtools.c`, `tools/gen_debug_enemies.py`, `tools/data/enemy_skip.txt`) are listed in the PR as a follow-up, to keep this diff about updates.

### 5.7 Tests

**Host, red-first, in `platform_standalone`** (the shared schema in `native/platform/test/update_ui_test.c`; the new flow in `native/platform/test/update_flow_test.c`):

- **Version compare:** the existing semver table, plus `v`-prefixed tag against plain `VERSION`, and `latest == current`.
- **`albw_upd_due`:** every launch, the 60 s floor, a version change, the back-off window, a far-future back-off ignored, a clock gone backwards.
- **`albw_upd_apply_response`:** 403 and 429 back off 1 h, 503 backs off 10 min, 200 and 304 clear it, no answer leaves the cache alone. The cache round trip includes `retry_after_epoch`.
- **Dismissal:** prefs parse and format (round trip, junk, oversize); `albw_upd_notice_state` for skip (same version hidden, newer shown), later (inside and after the window, a newer version shown, a far-future value ignored), and dev builds.
- **Toast timing:** shown for 720 drawn frames then gone, whatever the clock does meanwhile; once per launch; a new version mid-session gets a new toast.
- **Game side:** a skip or later written through the menu actions and read back after a fresh `update_ui_init`; a save that fails returns -1 and changes nothing; a link planted at the old fixed temp name is not followed; startup status text.
- **The AppImage asset parse:** exact name, tag binding, digest, size cap, and a tag mismatch with the cache refused. `can_install` on the AppImage platform requires the asset plus `ALBW_CAN_SELF_UPDATE`.

**Host, bash, `linux_launch` suite** (`tools/tests/appimage_update_test.sh`; sources `albw-update.sh` with `upd_fetch` replaced by a local-file copy):

- **The check:** `upd_due` gives the same answers as the C cases; the back-off; `update.release.json` saved, kept on 304 and dropped on a pre-release (the request function `upd_api_get` replaced by a stub that also records the `If-None-Match` it was given).
- **The request:** a token mismatch is refused; a bad `ver` / `sha256` / `size` is refused; the URL is constructed, never read.
- **Verify:** a wrong hash, a wrong size, or a missing ELF or AppImage magic is refused and `T` is left untouched.
- **Review-driven cases:** a planted `T.new` / `T.backup` symlink leaves its target untouched; a second installer under the lock gives up; a request naming an older or equal version is refused; a failed restore is reported as such; `If-None-Match` is not sent without a matching `update.release.json`.
- **Swap and rollback:** a good file replaces `T` and keeps `T.backup`; a fake "new AppImage" that exits 1, or never writes the marker within a shortened timeout, is rolled back byte for byte; a read-only folder is refused before downloading.

**Headless (xvfb + llvmpipe, isolated `HOME` / `XDG_*` / `ALBW_*`), no network:**

- Run the game from the build with an `update.cache` written by hand (`latest_ver=v99.0.0`, fresh `last_check_epoch`).
- Use `ALBW_WIN_SHOT` to check the toast is absent over the black boot, shows over the intro and the title, and is gone after its 720 frames; with `ALBW_NO_ASYNC_READBACK=1` it shows on the boot (it doesn't wait).
- `ALBW_QOL_SCRIPT` opens the menu while the toast is up (it lands on Support), picks Remind me later then Skip (both stored; the cursor stays on the Skip row), and arms and confirms the install (exit 42, the offline download fails, the old game restarts with the reason, the AppImage file unchanged).
- With `skip_ver=v99.0.0` in `update.prefs`, no toast. With `v99.0.1` in the cache, the toast is back.
- Under the release AppImage with `ALBW_NO_UPDATE_CHECK=1` (the smoke tests' setting), no check runs and no notice shows.

## 6. Risks

- **Every launch costs one request per launch,** against 60 per hour per IP when unauthenticated. One player stays far below that. A shared IP (CGNAT, a LAN party) that hits the limit backs off for 1 h, and the notice keeps the last answer.
- **AppRun's supervision change in terminal mode.** When self-update is possible the game runs as a child instead of being `exec`'d, so a terminal Ctrl+C reaches both, as before. The no-terminal path (Steam, desktop launchers) already ran the game as a child. The updated game runs in its own process group (`setsid`, so a hung start can be stopped whole), which a terminal Ctrl+C no longer reaches directly: AppRun forwards INT / TERM / HUP to it as TERM, during the boot check (which then rolls back) and after it.
- **The new AppImage's AppRun sees an environment the old AppRun touched.** Mitigation: the saved originals are restored, and the variables AppRun sets are unset (rpcs3#7414).
- **The release JSON is game-parsed and the request file is game-written.** That file is in the user's own config folder, the same trust as the AppImage itself. AppRun builds the URL itself and checks the hash, so the worst a tampered file can do is fail the download.
- **A release published between the player's confirm and the install.** On Windows the installer re-reads the cache, so it installs the newest verified release, which can be newer than the one the confirm named; the startup toast names the version actually installed. That is the player's intent ("update"), so it is kept (review finding 6, ruled by design). The AppImage installs the version the request names.
- **GitHub's `digest` is the only checksum.** If a future release lacks it, the game falls back to "Get vX from GitHub" (no install), on both platforms.

## 7. Decisions

Each one is implemented as recommended; Sean can change any of them.

- **D1: toast duration and placement.** The toast shows for 12 s per launch, at the title or file select. Opening the menu while it's up lands on Support. *Alternative:* keep the pill until dismissed (the antipattern Sean flagged), or show it in game too (it would interrupt play).
- **D2: Remind me later.** It hides the toast for that version for 24 h, persisted. *Alternatives:* session only (PCSX2 / DuckStation; but the toast already ends after 12 s), or 7 days.
- **D3: frequency.** The check runs on every launch, with a 60 s floor against launch loops, a 1 h back-off after 403/429 and 10 min after 5xx. *Alternative:* no floor.
- **D4: keep the confirm press on "Update now".** It quits the game and loses unsaved progress. *Alternative:* a single press, truly one click.
- **D5: Linux replaces the AppImage at its current path.** Shortcuts survive, but the name keeps the old version number. *Alternative:* save under the new name and delete the old file, which breaks Steam shortcuts and `.desktop` entries.
- **D6: keep one previous AppImage as `<name>.backup`** (about 17 MB) for going back by hand. The next update replaces it. *Alternative:* delete it once the new version boots.
- **D7: upload `SHA256SUMS` with releases,** as the release skill already says, but v0.5.0 didn't. The updater doesn't need it (it uses GitHub's `digest`); it's for players checking by hand. This is a release-process fix, not part of this PR.
- **D8: no signing.** We trust TLS and GitHub's digest. *Alternative:* Ed25519-signed `SHA256SUMS` with a key embedded in the launchers (Dolphin / Sparkle), which protects against a compromised GitHub account.
- **D9: checks stay on by default** (since v0.3.0), with the privacy note and the opt-out. *Alternative:* ask on first launch (Sparkle, the AppImage docs).
- **D10: what counts as a good boot.** The marker is written on the first presented frame *or* during the first-run shader prewarm, as the Windows installer already does (`platform.c`), so a long prewarm isn't mistaken for a failed update. A crash after prewarm but before the first game frame is then not rolled back. *Alternative:* prewarm only extends the 60 s watchdog and the marker waits for the first game frame (review finding 8).

## 8. Review log

Cross-family review: Codex `gpt-6.2-astra`, medium effort, web search on (codex-review `-Critical`), 2026-12-11, on rev 1. Each finding checked against the code by the author (Claude Opus 5.5):

| # | Finding | Ruling | Change |
|---|---|---|---|
| 1 | Downloading to `T.new` can follow a planted symlink or hard link | Confirmed | Private `mktemp -d` staging folder next to `T`; backup made inside it and renamed into place (5.4.4 steps 4, 6); test with a planted link |
| 2 | Two installers on the same AppImage can back up an unconfirmed build | Confirmed (Windows has a mutex, Linux had none) | Lock + "still the file we started from" check, held through boot check / rollback (step 0); test |
| 3 | A tampered request can name an older release (downgrade) | Confirmed | Strictly-newer check with the shared ordering (step 2); test |
| 4 | A failed restore is reported as a rollback | Confirmed | Restore result checked; failure keeps the backup and names its path (step 7) |
| 5 | Relaunching `$HERE/usr/bin/albw` after the trial run can hit a fallback-library folder rebuilt by the trial | Confirmed (`AppRun` rebuilds `albw-port-fallback-$UID`) | After a swap, roll back by starting the restored AppImage through its own AppRun; the direct start is used only before anything ran from the new file (steps 7, 8) |
| 6 | Windows can install a newer release than the one confirmed | By design | Documented in section 6: the newest verified release is installed and named in the startup toast |
| 7 | A lost `update.release.json` stays lost behind 304s | Confirmed | `If-None-Match` only with a matching body (5.4.2); test |
| 8 | The prewarm boot marker comes before the first game frame | Partly: existing, deliberate Windows behaviour | Made an explicit decision, D10 |

## 9. Implementation notes

Where the code differs from, or adds to, the design above (all reflected in the sections above too):

- **Toast in frames, from the first picture.** The 12 s are 720 drawn frames (`ALBW_UPD_TOAST_FRAMES`), counted from the game's first picture and after the startup-status toast (5.2). Found by the headless runs, in two steps: the wall-clock toast ran out during the boot under llvmpipe and overlapped the status toast; then a frame trace showed that frames counted from the first presented frame still ran out over the black boot (frames 1 to ~550, the intro from ~600, the title after ~700), so the title showed no toast. `update_ui_banner_due()` tells the game a toast is due without using up a frame, and `menu_upd_top_picture()` (a new readback ring, `RB_UPD`) finds the picture. The readback is asynchronous only (code review N2).
- **The menu after Later / Skip.** The cursor is put back on the Skip row (else the first update row), and clicks wait for the next draw, since the rows moved (code review R7, N5).
- **The menu shortcut in scripts.** The `ALBW_QOL_SCRIPT` step `menu` opens the menu as Esc does (so it lands on Support while the toast is up), and `row upd_later` / `row upd_skip` select those rows, for the headless tests.
- **The AppImage's identity** (device and inode for step 0) is taken by `upd_save_env` at the very top of AppRun, before the ROM dialog, from `$APPIMAGE`.
- **The original environment** is rebuilt as `env -u APPDIR -u APPIMAGE -u ARGV0 -u OWD <every -u> <every NAME=VALUE>`: GNU `env` stops reading options at the first assignment, so the order matters (code review C5).
- **Signals while installing.** INT / TERM / HUP during the download, the swap or the boot check stop the trial, put the old file back, remove the staging folder and release the lock; a `mkdir` lock (no `flock`) records its owner's pid and is taken over when that process is gone.
- **Downloads ignore the user's tool config** (`curl -q`; `WGETRC=/dev/null SYSTEM_WGETRC=/dev/null`), so a `.curlrc` with `--insecure` can't weaken the download (code review C1); wget's output is cut one byte past the expected size.
- **The check's temp files** come from `mktemp` next to the cache; a running version of 64 or more characters is stored as `""`, as in C.

### 9.1 Code review (cross-family)

Codex `gpt-6.2-sol` (high, web search on) reviewed the branch, 12 findings (C1 to C12); two Claude workflows reviewed it independently (4 dimensions, R1 to R12) and traced every Codex finding against the code. A second Codex `gpt-6.2-sol` round reviewed the fixes and the toast gate, 7 findings (N1 to N7). Rulings are in the PR's adjudication comment. Confirmed findings were fixed red-first except where no host test can reach the code (C3 and N4, Windows API: inspection and the cross-build; R7, N2 and N5, the menu and the GL path: inspection and the headless run; R10 to R12, N6, N7: text).

Follow-ups logged, not done here: N1 (the Windows loader's `open(O_EXCL)` maps to the CRT, which follows a dangling symlink; harden `lx_open` for every caller, `layout.c` included) and the comment-only old menu paths (5.6).

### 9.2 Test evidence (`2026-12-12`, WSL, `ALBW_LLVM=23`)

- `tools/run_host_tests.sh`: `host tests summary: 21 passed, 0 failed (arches: 32 64)`, including `update_ui_test` 435/0, `update_flow_test` 140/0 (32 and 64 bit), `readback_test` all passed and `appimage_update_test` 143/0 as root (145/0 as an unprivileged user, where the read-only-folder cases also run).
- `./build.sh`: `never_blocks: 582 entries (539 defined, 43 inlined/platform, 0 dups, 0 collisions)`. `bash windows/build_windows.sh`: `270 imports, all provided`.
- Headless (xvfb + llvmpipe, the v0.5.0 AppImage's AppDir with this branch's game and launcher, isolated `HOME` / `XDG_*` / `ALBW_*`, fake `curl` / `wget` / `xdg-open`, so offline). Shots of the composed window at the given frames; "toast" = the pill is on screen:

  | Scenario | Result |
  |---|---|
  | `toast` (v99.0.0 cached) | frames 30, 400 (the black boot): none; 700 (intro), 1000, 1200 (title): toast; 1400, 1900: gone. Log: `the title toast starts (the game shows a picture)` |
  | `skipped` (`skip_ver=v99.0.0`) | frames 30 to 1200: none |
  | `newer` (v99.0.1 cached, v99.0.0 skipped) | 700, 1000: toast |
  | `later` (reminder running) | frames 30 to 1000: none |
  | `optout` (`ALBW_NO_UPDATE_CHECK=1`) | none; no check runs |
  | `syncrb` (`ALBW_NO_ASYNC_READBACK=1`) | toast from frame 30; log: `no stall-free readback: not waiting for a picture` |
  | `menu` (script: menu at frame 800, Later, Skip) | the menu lands on Support; after Later the cursor is on `Skip v99.0.0`, after Skip on `Skipped v99.0.0 (no notice)`; `update.prefs` holds `later_ver` and `skip_ver` |
  | `install` (script: Update now, confirm) | `handoff to the launcher for install (exit 42)`, AppRun's offline download fails, the old game restarts with `Update failed: the download of v99.0.0 failed` and offers `Get v99.0.0 from GitHub`; the AppImage file is byte for byte the same (the empty `flock` file `.<name>.update-lock` stays next to it, by design: removing a lock file races a second installer) |
  | `status` (`ALBW_UPDATE_STATUS=Updated to v0.5.0`) | the green status toast; no update toast |
