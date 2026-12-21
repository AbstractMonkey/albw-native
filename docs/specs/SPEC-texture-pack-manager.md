# SPEC: Texture Pack Manager: Henriko Magnifico's HD Pack Without Unzipping by Hand

| | |
|---|---|
| Status | **1.0 disposition (2026-12-20, [STATUS.md](../../STATUS.md#road-to-10)): RETIRED.** Not built and not planned: an in-app HD pack download is a feature race with albs, and HD packs need VRAM that the low-end devices this port targets lack. Loading a pack by hand (README "Texture packs") is unchanged. Earlier status: DRAFT rev 3 (2026-12-12): Codex SPEC review applied in rev 2, Gemini review applied in rev 3 (section 11). Phase 1 trimmed to a lean core (5.1). **Blocked on D1:** the in-app download (Phase 2) waits for Henriko Magnifico's OK. Phase 1 needs no permission and is ready to implement once Sean approves it |
| Base | `master` @ `b08b34d3` (v0.6.0 + #130) |
| Related | README "Texture packs", GitHub #121 (texture-pack start-up log), [SPEC-update-flow.md](SPEC-update-flow.md) (#115: launcher-side networking, SHA-256, zip safety, atomic swap), [AGENTS.md](../../AGENTS.md) sections 1, 2, 3, 5, 6, 7 |
| Decision owner | Sean |

All paths are relative to the repository root; links are written relative to this file. Line numbers
were checked against `b08b34d3` and may drift: when they disagree, go by the named symbol.

## 1. Why

Players who want HD textures today have to:

1. find Henriko Magnifico's download page;
2. pick a version;
3. unzip a 192 MB or 526 MB archive;
4. find the right folder four levels down (`ALBW 4K 2.0b (1080p)/user/load/textures/00040000000EC300`);
5. copy it to a folder whose location depends on the platform.

The competing port, albs ("A Link Between Screens", `gminustwo/albs`), offers the pack from a menu
tab: one click for 4K or 1080p. Sean (2026-12-12) wants something that works roughly the same way.

This port's niche is low-end PCs and handhelds (Steam Deck), so the manager must also:

- pick a pack size that suits the hardware;
- check for disk space first;
- resume interrupted downloads;
- never stall the game.

## 2. Research (2026-12-12)

### 2.1 The packs

Henriko's download portal (`https://portal.henrikomagnifico.dev/`) is a static page. A table in its
script builds each link from `BASE_URL = "https://download.henrikomagnifico.dev"` plus a file name.
For *A Link Between Worlds 4K* it lists one version, **v2.0b** ("Nov 1 2025", changelog at
henrikomagnifico.com), in two files:

| Variant | URL | Size (HTTP `Content-Length`) | Title-folder content (unpacked) |
|---|---|---|---|
| 4K (8x native) | `https://download.henrikomagnifico.dev/ALBW_4K/ALBW%204K%202.0b%20(4K).zip` | 526,066,444 B | 539 files, 494.5 MB |
| 1080p (4x native) | `https://download.henrikomagnifico.dev/ALBW_4K/ALBW%204K%202.0b%20(1080p).zip` | 191,955,611 B | 539 files, 155.6 MB |

How these were measured: `HEAD` requests plus one 1 MiB `Range` read of each file's tail (its zip
central directory). Neither pack was downloaded in full.

- **Server:** Cloudflare (an R2-style public bucket). It answers `Accept-Ranges: bytes` and
  `206 Partial Content` to a `Range` request, so **resuming works**.
- **ETags** are multipart (`"75148de1…-37"`), so they are **not** content hashes.
- **`Last-Modified` is 2026-11-30** for both files, although the portal dates v2.0b to
  2025-11-01. The files were most likely re-uploaded under the same name. **The bytes behind a
  URL can change without the version changing** (this drives D8).
- **No checksums are published** anywhere: the portal, the info page, the setup FAQ
  (`TexturesGuide/ALBW_4K_Setup` wiki) or the Patreon posts. Any SHA-256 we pin is one we
  recorded ourselves.

**The zip layout** (from the central directory; the same in both variants):

- 793 entries: 772 files and 21 folders.
- ZIP32 (no ZIP64 record), methods 8 (deflate) and 0 (stored).
- No flags set: no encryption and no data descriptors.
- All names ASCII; the longest is 99 characters.
- No unsafe path in the current files.

Top-level contents:

- `ALBW 4K 2.0b (<variant>)/user/load/textures/00040000000EC300/`: `pack.json` plus 538 PNGs. This
  is the only part the game needs.
- `ALBW 4K 2.0b (<variant>)/…`: ReShade shaders and presets (`.fx`, `.fxh`, `.ini`) and readmes.
- `ALBW 4K 2.0b (<variant>)/user/load/textures/400 = PAL, 300 = NTSC, 200 = JAP`: a note file.
- `!INSTALL RESHADE HERE FOR IMPROVED VISUALS/`, `Extract the folder to your desktop!!`, and
  `INFO & F.A.Q.url`. The last is a Windows Internet Shortcut, which must never be extracted or
  opened.

The info page says the pack works with the NTSC and PAL games. Only the `…EC300` (US) folder ships;
`native/render/texpack.c` already looks up that folder name.

### 2.2 The terms (critical)

What Henriko publishes:

- **henrikomagnifico.com / texture-packs:** "The texture packs are completely free and
  non-commercial." Game files are not provided. Nothing about redistribution, direct links or
  third-party programs.
- **The ALBW 4K page** (`/zelda-a-link-between-worlds-4k`): installation notes, the ReShade key and
  region support. It links to the portal for the download, to the setup FAQ, to Patreon ("Support
  My Work") and to Discord. Nothing about redistribution, automated downloads or ports.
- **The Wind Waker 4K and Twilight Princess 4K pages (other packs):** "please refrain from
  distributing it outside of this website if possible and link to this page instead." This is a
  polite request about *re-hosting*. It shows his preference: people should come to his page.
- **The portal:**
  - It calls itself "Free public downloads of all Henriko Magnifico 4K HD texture packs".
  - Its HTML loads Google's AdSense script. Whether ads actually show, and what they earn, is
    unknown. A Patreon post the review cited as calling the portal ad-free could not be opened
    (HTTP 403).
  - When a download starts, it shows a "Your download has started! Support my work for free?"
    modal asking people to wishlist his Steam game *DR. MATBEN*.
  - A program that fetches the zip directly **skips the portal page and its support prompt**.
- **`download.henrikomagnifico.dev/robots.txt`:** Cloudflare's default content-signals file (search
  / ai-input / ai-train). It says nothing about downloads by apps.
- **The setup FAQ:** "No game assets, roms, keys, emulators or other associated files are
  distributed with this texture pack." Nothing on apps or ports.
- **Support channels:** Patreon (`patreon.com/henrikomagnifico`, early access for some packs),
  Ko-fi (`ko-fi.com/henrikomagnifico`), and the Steam wishlist request. Where each is linked
  (checked 2026-12-12; invites change): the ALBW 4K page links Patreon, Discord
  (`discord.gg/2vczVaX`) and the portal; the portal links Patreon, Ko-fi and Discord
  (`discord.gg/zk9Ypke`). Ko-fi is not on the ALBW 4K page.

**albs:**

- Its README credits the pack: "The ALBW 4K texture pack the TEXTURES tab downloads is Henriko
  Magnifico's; it comes from their server and is not part of A Link Between Screens."
- Its repository, issues, discussions and commit history (`4ffdeb85`, the commit that added the
  feature) show **no permission or arrangement**.
- It surfaces no donation link.
- Its code comment dates the feature to a user request on 2026-12-08.

**Conclusion: the terms are unclear.** Nothing forbids a program from fetching the public file.
But:

- nothing allows it;
- the one stated preference is "link to this page instead";
- an in-app download bypasses his download page and its support prompt (any revenue effect is
  unmeasured).

Following the brief, the automated download is **not built**. It goes to Sean as a blocking
decision (D1). Two things do not hotlink, and the SPEC recommends them for now:

- importing a zip the player downloaded in their own browser;
- opening Henriko's page.

### 2.3 What albs does (behaviour, in our words; albs is GPL, nothing copied)

- **Where:** a TEXTURES tab in both its launcher and its in-game overlay. The tab lists the
  installed packs (first listed wins; each can be toggled) and has a "Preload textures" switch.
  It also has two buttons: download 4K (526 MB) or 1080p (192 MB). A note recommends 4K for fast
  GPUs and 1080p for a Steam Deck or a slower GPU. Nothing is chosen for the player.
- **Source:** the two v2.0b URLs above, compiled in with their sizes, which serve as the progress
  total when the server sends none. There is no catalog, version check or update notice.
- **Download:**
  - It runs the system `curl` as a child process with a retry count, after a `HEAD` request for
    the size.
  - The zip goes into the user folder's `download/` folder. Any earlier partial file is deleted
    first: **no resume.**
  - There is **no disk-space check** and **no file hash**: integrity rests on TLS and each zip
    entry's CRC-32.
  - A progress bar with Cancel shows downloaded / total MB.
- **Unpack:**
  - Its own zip reader (zlib) extracts **only the US title folder's files**, into a staging folder
    next to the download.
  - It rejects names with `\`, `:`, empty, `.` or `..` segments, and any method other than stored
    and deflate.
  - It checks each file's size and CRC.
  - It writes a marker file naming the source URL. That marker also tells which variant is
    installed.
- **Install:**
  - It renames the staging folder to a fixed pack-folder name in its texture-packs folder. The
    other variant simply replaces it.
  - A same-name folder **without** its marker belongs to the player: the download refuses rather
    than overwrite it.
  - Its own earlier copy is moved aside and then deleted.
  - If the old folder cannot be moved while the game has it open (Windows), the new pack waits as
    a "pending" folder and is swapped in at the next start, before packs are read.
  - The zip and staging are deleted afterwards. Packs load when the game starts.
- **Platforms:**
  - Android, builds without zlib, and Windows without `curl`: the button opens the zip's URL in
    the browser, with a note telling the player which folder to unzip where.
- **Removal / off:** through the general pack list (toggle or delete the folder). There's no
  dedicated "remove download" path.

Where we do better: resume, a pinned hash, a disk check before anything is written, a catalog for
updates, a low-end default, a hand-installed pack never moved, and attribution with support links.
Where albs is simpler: no permission question asked, and a single-process launcher.

### 2.4 What this repo has (audited at `b08b34d3`)

**Pack loading** (`native/render/texpack.c`, `init()`):

- One base folder: `ALBW_TEXTURE_PACK`, else `$XDG_DATA_HOME/albw-port/texture-pack`, else
  `~/.local/share/albw-port/texture-pack`.
- It probes that folder, then `user/load/textures/<id>`, `load/textures/<id>`, `textures/<id>`
  and `<id>` under it, for `pack.json` (ids EC300, EC400, EBF00 and EC200; the first hit wins).
  This SPEC writes that set as `[user/][load/][textures/]<title id>`.
- With no `pack.json`, it uses the folder if `tex1_*` files are present (#121).
- When `pack.json` exists, `"use_new_hash": true` is required; a bare `tex1_` folder is taken as
  new-hash.
- `ALBW_TEXPACK_MAX` shrinks large replacements (2x box filters).
- Decoding is asynchronous off the render thread (`ALBW_NO_ASYNC_TEXPACK` turns that off).
- `init()` runs once: **a new pack takes effect at the next start.**

**Windows** (`windows/loader.c`, `main` → `find_pack_dir`):

- When `ALBW_TEXTURE_PACK` is unset and a `texture-pack` folder sits next to `ALBW.exe`, the loader
  searches it up to 6 levels deep (budget 4000 entries) for `pack.json` or `tex1_*`.
- It then exports the folder it found as `ALBW_TEXTURE_PACK`, because the game under the loader
  can't list folders.

**Android** (`native/platform/android.c`): creates `.local/share/albw-port/texture-pack` as a
group-writable (02775) folder, so a pack can be copied in over USB / adb.

**The #115 machinery that can be reused:**

- **Windows: `windows/update_install.h`, compiled into the outer `ALBW.exe`.**
  - WinHTTP download with an allow-listed redirect resolver (`albw_upd_resolve_redirect`) and
    stall and overall timeouts.
  - Streaming SHA-256 (`albw_sha256_*`).
  - Filesystem helpers: `albw_upd_fs_*` (mkdirs, rename, rm_rf, copy, size).
  - A hardened zip extractor, `albw_upd_zip_extract_ex`:
    - central directory only, CRC-32;
    - zip-slip, symlink and duplicate refusal;
    - an uncompressed budget;
    - zlib, statically linked into `ALBW.exe` by `windows/build_windows.sh`.
  - The per-folder mutex.
- **Pure helpers: `native/platform/update_ui.h`.** `albw_upd_zip_relpath_ok` refuses absolute
  paths, `..`, `.`, empty segments, backslashes, `:`, non-ASCII, trailing dots and spaces, and
  Windows reserved names, control characters, `* ? " < > | ~` and names of 240 characters or more.
  Also the cache and prefs `key=value` style.
- **`native/platform/update_ui.c`:** the temp file + rename write (`O_CREAT|O_EXCL`).
- **Linux AppImage: `packaging/appimage/albw-update.sh`.**
  - A `curl` / `wget` fetch with `--proto =https --proto-redir =https`, `-q` / `WGETRC=/dev/null`.
  - `sha256sum` or `shasum -a 256` verification.
  - `mktemp -d` staging on the target's filesystem, `flock` / `mkdir` locks, and signal cleanup.
- **The game:**
  - `update_ui.c`: a launcher-written cache read by the game, and a token-authenticated request
    file (`ALBW_UPD_REQ_FILE_ENV`).
  - The title toast (720 drawn frames, after the first picture), menu rows with arm-then-confirm,
    and `SDL_OpenURL`.

**Gaps:**

1. `ALBW_UPD_ZIP_MAX_BYTES` (256 MiB) caps the zip size, the hash loop **and** the uncompressed
   budget (`albw_upd_zip_extract_ex` clamps `max_total_bytes` to it). All three are below the 4K
   pack's 526 MB zip and 495 MB unpacked. The 4096-entry cap fits (793).
2. The extractor takes everything except protected paths, with an optional wrapper-dir strip. A
   pack install needs a *prefix filter* ("only the title folder, flattened") and an
   extension allowlist. It also creates each output with `fopen(path, "wb")` after a path-based
   `mkdirs`: that follows links and truncates, which the manager's staging rules (6.3) forbid.
3. The Windows game ELF gets only zlib's one-shot `compress2` / `compressBound` / `uncompress`
   from the loader (`windows/loader.c` import table), used by `qol_plat.c` (`-DALBW_PLAT_ZLIB`,
   `tools/link.sh`) and `savestate.c`. It has no streaming raw inflate (`inflateInit2_` /
   `inflate` / `inflateEnd`) and no `crc32`, which a zip extractor needs: `uncompress` wants a
   zlib-wrapped stream and the whole entry in memory. `ALBW.exe` links all of zlib statically. The
   Linux and Android game binaries link `-lz` (`tools/link.sh`).
4. The game has no network code, by design (SPEC-update-flow non-goal). On Linux, AppRun `exec`s
   the game unless self-update is possible (`packaging/appimage/AppRun`). On Windows the outer
   `ALBW.exe` normally waits for its child for the whole session (`launch_reserved`). It is
   absent when `ALBW_NO_LAUNCHER` is set or the suspended launch fails, and a Reset game replaces
   it with a new launcher (5.5.1).
5. No menu row touches texture packs today. `menu.c` sections are File, Display, Screens,
   Controls, Support and Advanced.

## 3. Goals and non-goals

Goals:

1. **No unzipping by hand.** The player picks HD textures in the menu. The pack ends up in place,
   verified, and is used from the next start.
2. **Low-end first:**
   - 1080p by default;
   - a size limit the player can set (`ALBW_TEXPACK_MAX` in the menu);
   - free space checked before any byte is written;
   - resumable downloads (Phase 2);
   - nothing runs on the game's main or render thread, and the install worker runs at low
     priority (5.6).
3. **A hand-installed pack is never touched:**
   - nothing is written into, moved out of, or deleted from a `texture-pack` folder the player
     made;
   - no symlink or junction is followed when deleting.
4. **Update, remove and switch off** from the menu.
5. **Henriko is credited.** His page and support links are one press away, and his stated
   preference (people come to his page) is respected.
6. **Reuse #115:** the launchers do the networking; the hash, zip safety and atomic install come
   from the shared code. No new dependency.

Non-goals:

- **Hosting, mirroring or bundling the pack.** We never redistribute it (licensing, section 7).
- **ReShade files.** The game has its own filters; the shaders are Citra / Azahar ReShade presets.
- **Hot-swapping a pack while playing.** `texpack.c` caches lookups and decoded textures. The
  pack changes at the next start, with a "Restart now" row (D11).
- **Any pack other than Henriko's ALBW 4K for download.** Import accepts any valid
  `use_new_hash` pack (D9).
- **Network code in the game.** The launchers download, as for updates.
- **Self-update of the catalog in Phase 2** (D8).

## 4. Concepts

- **Hand pack:** whatever `texpack.c` / `find_pack_dir` find today. That is `ALBW_TEXTURE_PACK`,
  the `texture-pack` folder (Linux and Android: `<data>/texture-pack`; Windows: next to
  `ALBW.exe`), or a junction or symlink there. Read-only to the manager, always.
- **Managed root:** `<data>/texture-packs/`. `<data>` is resolved exactly as the game resolves it
  (`native/runtime/entry.c` `albw_portable_dirs`, which sets `XDG_DATA_HOME` in portable mode):
  1. `$ALBW_DATA_DIR/share/albw-port` (portable mode, launchers such as RecompLauncher);
  2. else, if a folder `albw-data` exists next to the program (next to `$APPIMAGE` for the
     AppImage, next to `ALBW.exe` on Windows), `albw-data/share/albw-port`;
  3. else `$XDG_DATA_HOME/albw-port`;
  4. else `$HOME/.local/share/albw-port`;
  5. on Windows, when `HOME` is unset, `%USERPROFILE%\.local\share\albw-port`. The outer
     `ALBW.exe` runs `launch_reserved()` before the loader sets `HOME`, so it needs this step.

  On Android `android.c` sets `XDG_DATA_HOME` to the app's data folder. The launcher-side
  resolvers (a `albw_win_tpk_data_dir` beside `windows/update_check.h`'s
  `albw_win_update_cfg_dir`, and `tpk_data_dir` beside `albw-update.sh`'s `upd_cfg_dir`) follow
  the same order; a host test checks that the game and each launcher pick the same folder in
  portable mode. Its layout:

  ```
  texture-packs/
    .lock                          the root lock: held by whoever touches downloads/, staging or active (5.5.4)
    .session                       the session lock: shared by every running game, exclusive for the sweep (5.5.4)
    active                         one line: the folder name in use, or empty (temp + rename)
    albw4k-2.0b-1080p-<n>/         a managed pack ("generation"): pack.json + tex1_*.png, flat
      albw-pack.ini                marker, written last (id, variant, version, sha256, source, size, files)
    .staging-<random>/             an install in progress (deleted on any failure or at start)
    downloads/
      <id>.zip.part                partial download (resume)
      <id>.zip.part.meta           url, expected size and sha256, validator (ETag / Last-Modified)
      <id>.zip                     verified download, deleted after install (D10)
    incoming/                      drop folder: a zip put here is offered for import (Android, any OS)
  ```

  The `active` pointer selects the pack, so an install never renames a folder the game may have
  open. Windows' rename-in-use failure, which albs works around with a "pending" folder, never
  arises.

  `texpack.c` opens each PNG by path the first time the game uploads that texture. So a running
  game keeps needing the generation it resolved at start, until it exits. **No generation a
  game could have resolved is moved or deleted while any game is running** (the session lock,
  5.5.4). Update, switch and remove only change `active`; the start-up sweep unmarks the rest
  when no other copy of the game runs, and a background worker deletes the unmarked trees.

  **The two roots must not overlap.** Before any write or sweep, the manager resolves the managed
  root and every hand path (`ALBW_TEXTURE_PACK`, `texture-pack`) to their final paths:
  - POSIX: `realpath`;
  - Windows: `GetFinalPathNameByHandleW` on a handle opened with `FILE_FLAG_BACKUP_SEMANTICS`.
  If either contains the other (for example `texture-packs` is a junction into the hand pack, or
  the reverse), the manager refuses every operation. It says why: `texture-packs and your
  texture-pack folder are the same place - the manager is off`.
- **Catalog:** a compiled-in table of known downloads: id, label, version, variant, URL, exact
  size, SHA-256, title-folder unpacked size and file count (5.3).
- **Verified:** a zip whose size and SHA-256 equal a catalog entry. **Unverified:** an imported
  zip that passes the structural checks (6.3) but matches no entry.

**Resolution order at start** (`texpack.c init()`; the loader exports what it found):

1. `ALBW_TEXTURE_PACK` set by the player (tests and power users), as today.
2. Texture packs switched off (`texture_pack off` in `layout.cfg`): no pack at all (D6).
3. A hand pack in `texture-pack` holding a pack: used. The manager shows "Your own pack".
4. The managed pack named by `texture-packs/active`, if its marker is present and valid. It is
   read only after the game holds the shared session lock (5.5.4 step 9).
5. None.

So a hand pack always wins (D5). The Windows loader keeps searching `texture-pack` as today. It
exports what it finds as `ALBW_TEXPACK_HAND` instead of `ALBW_TEXTURE_PACK`, so that
`texpack.c` can tell an explicit override from a found folder, and so the off switch, which only
`texpack.c` reads, can apply to it.

**A hand pack must really hold a pack:**

- The loader exports `ALBW_TEXPACK_HAND` **only when `find_pack_dir` succeeds.** Today, on a failed
  search, it exports the bare `texture-pack` folder, and `count_tex_files`
  (`native/render/texpack.c`) returns `-1` ("can't tell") in the Windows build, which `init()`
  takes as "has files".
- On the hand path, `texpack.c` treats `-1` as "not a pack". The explicit `ALBW_TEXTURE_PACK` keeps
  today's behaviour.
- So a `texture-pack` folder holding only the downloaded zip (5.5.2 suggests that drop place)
  doesn't hide the managed pack.

## 5. Design

### 5.1 Phases

| Phase | What | Needs Henriko's OK |
|---|---|---|
| **1** | Catalog (sizes and file counts, no URLs), resolution order, off toggle, size-limit row, **Get HD textures** opening Henriko's page, **Install from downloaded zip** (Downloads / `incoming/` / `texture-pack` scan, then a file picker), verify, install, remove, first-run hint, credits | **No**: the player downloads in their own browser from his page (his page and its support prompt intact). We only unpack a file the player already has |
| **2** | **In-app download** of the catalog's variants from `download.henrikomagnifico.dev`: URLs in the catalog, the `Quality` row, resume, progress, cancel, update notice | **Yes (D1)** |
| **3** | Android in-app download, and a remote catalog with its text parser (D8), if Phase 2 lands and they prove needed | Yes |

Phase 1 alone removes the step players complain about: finding and copying the right folder out of
the zip.

**Rev 3 trimmed Phase 1** (review M10). Cut or deferred: the text catalog parser (Phase 3 only),
download URLs in the catalog (Phase 2), the `Quality` row and the GPU-memory / Steam Deck probe
(Phase 2, and now simply "1080p unless the player picks 4K", 5.4), the I/O throttle (a
low-priority worker instead, measured first, 5.6), per-generation lease files and `.trash-*`
folders (one session lock instead, 5.5.4), and `FileDispositionInfoEx` (6.4). Kept, each for one
reason:

- **Generations plus `active`:** `texpack.c` opens PNGs by path on demand, so a running game must
  keep its folder (rev 2, F3).
- **The session lock:** a second running copy of the game is the only thing that makes deleting
  an old generation unsafe; one lock file covers it.
- **Handle-anchored delete:** the manager deletes whole trees in the player's data folder; a
  path-based `rm -rf` that follows a planted link is the one bug here that destroys player data.
- **Central-directory zip checks:** the importer reads zips the player picked from anywhere.

### 5.2 UX

**Menu: `Display` section, a "HD textures" group** at its end (Display already holds the texture
filter row):

| Row | Value | Action |
|---|---|---|
| `HD textures` | `On` / `Off` | Off disables every pack, a hand pack included (D6). Help: "Takes effect when the game restarts." |
| `Texture pack` | `Henriko ALBW 4K 2.0b (1080p)` / `… (unverified)` / `Your own (texture-pack folder)` / `None` | Info. Press: opens the managed or hand folder (`SDL_OpenURL file://`; not on Android) |
| `Get HD textures` | `Henriko's page` (Phase 1) / `1080p, 192 MB` (Phase 2) | Phase 1: opens the ALBW 4K info page and sets a note: "Download the 1080p (or 4K) zip there, then choose Install from downloaded zip". Phase 2: arm, then confirm: "Download 192 MB from Henriko Magnifico's server?" |
| `Quality` | `1080p` / `4K` | Phase 2 only. Picks the variant for Get / Update; 1080p until the player picks 4K. Help text with each variant's sizes and "4K: 4 GB+ video memory; not for Steam Deck" (5.4) |
| `Install from downloaded zip` | `Find` | Lists candidates (5.5.2). One found: "Install ALBW 4K 2.0b (1080p).zip from Downloads?" (arm, confirm). None, or `Other file…`: a file picker filtered to `*.zip` (Windows: shown by `ALBW.exe`, `op=pick`; Linux: the SDL dialog). Android: "Copy the zip into texture-packs/incoming over USB" |
| progress (only while busy) | `Unpacking 312/539` / `Downloading 41% (79 of 192 MB)` | Press: Cancel (arm, confirm) |
| `Restart to use the new pack` | `Restart` | Shown after an install, and hidden while a job runs (a restart ends the Windows launcher, 5.5.1). The existing Reset game path (`MI_*` reset) |
| `Update to 2.1 (1080p)` | `Update` | Phase 2, when the catalog has a newer version of the installed managed variant. Never for a hand pack |
| `Remove downloaded pack` | `Remove` | Arm, confirm. Managed packs, downloads and staging only. Hidden when nothing is managed |
| `Texture size limit` | `Off` / `2048` / `1024` | Writes `texpack_max` to `layout.cfg` (the same knob as `ALBW_TEXPACK_MAX`; the env var wins). Next start |
| `HD textures by Henriko Magnifico` | `Support` | Opens his ALBW 4K page. Help: "Free and non-commercial. Support him on Patreon or Ko-fi" (D13) |

Rows that cannot work are not shown. On Linux without `curl` or `flock(1)` (5.5.3, 5.5.4), Phase 2
rows are replaced by the Phase 1 ones.

**First-run discovery** (D7):

- When:
  - no pack resolves;
  - `HD textures` is On;
  - `texpack.prefs` has no `hint_shown`.
- Then one title-screen toast, reusing the update toast's pill and its frame gate (720 drawn frames
  after the first picture, never during play): `HD textures available - open the menu (Esc / L3) >
  Display`.
- Opening the menu while it is up lands on the `Get HD textures` row.
- `hint_shown=1` is written as the toast starts. It never shows again.
- If the update toast is due on that launch, the hint waits for the next launch (one toast per
  launch).

**Status toasts:** an install, a failure, or a resumed partial download found at start each get the
existing 8 s OSD toast (`ui_osd_toast`). For example: `HD textures installed - restart to use
them` (green) or `HD textures: not enough disk space (need 720 MB, 410 MB free)` (red).

### 5.3 The catalog

A compiled-in table, `native/platform/texpack_catalog.h`: a C array, not a parsed file. It is our
own data: a URL and a hash are facts, the layout is ours.

```c
typedef struct {
    const char *id;            /* "albw4k-2.0b-1080p": folder-safe, unique */
    const char *label;         /* "ALBW 4K 2.0b (1080p)" */
    const char *version;       /* "2.0b" (ordered by albw_tpk_ver_cmp: numeric parts, then letters) */
    int variant;               /* TPK_1080P, TPK_4K */
    uint64_t size;             /* exact zip size */
    const char *sha256;        /* 64 lowercase hex, recorded by a maintainer (D1, D8) */
    uint64_t unpacked;         /* title-folder bytes: the disk check */
    uint32_t files;            /* title-folder files: a sanity bound */
    /* Phase 2 adds: const char *url;  https only; host must be on the allowlist (6.1) */
} TpkEntry;
```

There is no text form of the catalog: the host tests validate the C array directly. A parser
(`key=value`, as `update.cache`) comes only with a remote catalog, if D8 ever chooses one
(Phase 3).

**The Phase 1 catalog:**

- It has both v2.0b entries with their sizes and file counts. No URLs: Phase 1 never downloads.
- `sha256` stays **empty until D1 is settled**, so Phase 1 recognises them by size and structure
  only, as "unverified".
- With Henriko's OK, a maintainer downloads each variant **once**, records the SHA-256, and
  commits it.
- The next release then shows imported v2.0b zips as verified.

### 5.4 Pack choice for low-end hardware

- **Default variant: 1080p everywhere** (D3). It is 4x native. A Steam Deck screen (1280x800)
  can't show 8x detail. 4K quadruples the PNG decode work, the disk use (495 MB unpacked, against
  156 MB) and the GPU memory.
- **4K is offered** (Phase 2 `Quality` row) with the help text "for GPUs with 4 GB or more of
  video memory; not for Steam Deck". It is never preselected: rev 2's GPU-memory and Steam Deck
  probe was cut (review M10). It needed two vendor GL extensions, a DMI read and a GL-thread
  query, all to save players with big GPUs one press. A player's pick is saved in
  `texpack.prefs`. In Phase 1 the player picks the variant on Henriko's page, and the import
  accepts either.
- **Texture size limit:**
  - Off by default, as today.
  - The help text recommends `2048` for the 4K pack on GPUs with under 4 GB, and `1024` for
    integrated GPUs that stutter.
  - Without D12's go-ahead nothing is set automatically: shrinking costs CPU at load.

### 5.5 Download, verify and install

One portable engine, `native/platform/texpack_mgr.{h,c}`:

- **Pure and host-tested:** the catalog, the decisions (disk, resume, state), path safety, zip
  planning, the marker, and the `active` pointer.
- **Plus a small filesystem layer:**
  - `tpk_fs_*`: POSIX calls, with Win32 equivalents behind `#ifdef _WIN32` for `ALBW.exe`.
  - It refuses to follow links (6.4).
- **Plus the zip extractor,** moved out of `windows/update_install.h` into
  `native/platform/zip_extract.h` and shared:
  - The Windows updater keeps calling it with its current limits; its existing tests pin that
    behaviour.
  - New parameters: `max_zip_bytes`, `max_total_bytes` (no longer clamped to the updater's
    256 MiB), `max_entries`, a `prefix` filter (keep only the pack folder's own files, rebased to
    its root, 5.5.4 step 2) and an `allow_ext` list.
  - A new output mode for the manager: each file created with
    `open(O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC)` relative to the held staging folder
    (`openat`), or `CreateFileW(CREATE_NEW, FILE_FLAG_OPEN_REPARSE_POINT)` on Windows. That
    replaces today's `fopen(path, "wb")` and path-based `mkdirs`, which follow links and truncate.
    The updater keeps its current mode, pinned by its tests.

Who runs it:

| Step | Windows | Linux AppImage | Source build (Linux) | Android |
|---|---|---|---|---|
| Download (Phase 2) | outer `ALBW.exe`, worker thread, WinHTTP | AppRun background job, `curl` | `run.sh` background job (same script) | Phase 3 |
| Verify + install | outer `ALBW.exe` worker (has zlib) | game worker thread (`-lz`) | game worker thread | game worker thread |
| Import (Phase 1) | outer `ALBW.exe` worker, file picker included | game worker thread | game worker thread | game worker thread (`incoming/`) |
| Start-up sweep | outer `ALBW.exe` before it starts the game, or the loader's `main` when no launcher runs | the game, before `texpack.c` resolves | the game | the game |

The Windows game ELF can't stream raw deflate: the loader gives it only `compress2` /
`uncompress`, and `uncompress` needs a zlib-wrapped stream and the whole entry in memory (gap 3).
The outer `ALBW.exe` waits for the whole session anyway, so on Windows the launcher does both.
Exporting `inflateInit2_` / `inflate` / `inflateEnd` / `crc32` too would grow the ELF's import
surface for no gain. On Windows the game ELF never writes inside the managed root.

#### 5.5.1 The game ↔ launcher channel (Windows; Linux download)

The #115 pattern, extended:

- **The request:**
  - When it starts the game, the launcher sets `ALBW_TPK_REQ_FILE` and `ALBW_TPK_REQ_TOKEN`
    (fresh random), plus `ALBW_TPK_CAN_DOWNLOAD=1` and/or `ALBW_TPK_CAN_INSTALL=1`, according to
    what it can do.
  - On Windows these are handled exactly like `ALBW_UPD_REQ_*`. `launch_reserved()` sets them
    fresh on every launch. `main` clears them when no launcher runs (`ALBW_NO_LAUNCHER`, or all
    suspended launches failed). A Reset game (`lx_execv`) starts a new process that has no
    `ALBW_LAUNCHED` (the game clears it, `windows/loader.c` `main`), so it becomes a new outer
    launcher with a new token. A game with no launcher sees no `ALBW_TPK_*` and hides the Windows
    import and install rows.
  - The game writes `texpack.request` (temp + rename) holding the token, `op=scan|pick|download|
    import|remove|cancel`, `id=` (download) or `zip=` (import, an absolute path), and a request
    counter `req=`.
  - `op=scan` asks for the import candidates (5.5.2). It is Windows only: the Downloads known
    folder (`SHGetKnownFolderPath`) is not among the game ELF's imports, so `ALBW.exe` scans. On
    Linux and Android the game scans itself.
  - `op=pick` (Windows only) asks `ALBW.exe` to show a native file picker (`GetOpenFileNameW`;
    the loader's `pick_rom` already shows a `GetOpenFileNameA` picker for the ROM). It checks the chosen file like a scan candidate
    (absolute, a regular file and not a link, `.zip`, its central directory, 6.3), adds it to
    its candidate list and answers `state=scanned` with that one candidate. The game then sends
    `op=import` as usual, so the candidate-list rule below holds for picked files too. The picker
    has no owner window and can open behind a fullscreen game, so the game leaves exclusive
    fullscreen while it waits (a manual Windows check, 8.3). The game ELF never calls
    `SDL_ShowOpenFileDialog` on Windows: its callback would enter ELF code on an SDL thread
    without the loader's `call_elf` wrapper, and it would add an import (8.3).
- **The launcher's worker** polls the request file's mtime every 1 s (one `stat`).
  - It authenticates the token, deletes the file and acts.
  - **For a download, the URL comes from the launcher's own catalog by `id`**, never from the
    file.
  - Import paths must be absolute, must name a regular file (not a link), and must end in `.zip`.
- **Status:** the launcher writes `texture-packs/status`, `key=value`, via temp + rename, at most
  4 times a second:
  - `state=idle|scanned|downloading|downloaded|verifying|unpacking|installed|failed|canceled`;
  - `done=`, `total=`, `msg=`, `req=` (the counter it answers), `session=` (the launcher's token
    hash, so a status file left by another launch is ignored);
  - after `op=scan`: `state=scanned` and up to 8 candidates as `cand<N>.path=`, `cand<N>.size=`,
    `cand<N>.label=` and `cand<N>.kind=verified-size|unverified`. The game shows them, and the
    player's pick comes back as `op=import zip=<path>`. The launcher re-checks that path against
    its own last scan list; anything else is refused;
  - `state=downloaded` carries `id=`. It is the Linux handoff (below), and a game that sees it
    with a matching `session=` and `id=` starts the install.
  - The game reads it only while the menu's HD group is visible, or once per second while a job
    the game started is running. A failed read keeps the last value.
- **A restart ends the Windows launcher.** The old outer `ALBW.exe` exits when its game exits,
  and `ExitProcess` kills its worker mid-job. So the `Restart` row is hidden while a job runs,
  and a job cut short by a quit leaves `.staging-*` for a later sweep. A named-mutex root lock
  left by a killed launcher comes back `WAIT_ABANDONED`, which counts as acquired.
- **Linux AppImage:**
  - AppRun runs the game as a child whenever the manager is enabled (today it does so only when
    self-update is possible, 5.4.3 of the update SPEC). It also starts a background watcher job
    (`tpk_watch`, in a new `packaging/appimage/albw-texpack.sh`, sourced like `albw-update.sh`).
  - The watcher polls every 2 s while the child lives and only downloads. It runs `curl` as a
    background child in its own process group, so it can keep polling. On `op=cancel` it stops
    the group (TERM, then KILL, as `albw-update.sh` stops its fetch), keeps the `.part`, releases
    the root lock and writes `state=canceled`. When the zip is verified it renames
    `<id>.zip.part` → `<id>.zip` and writes `state=downloaded`.
  - Every descriptor the game opens for the manager (the session lock, the root lock, files) is
    `O_CLOEXEC`: Reset game on Linux is `execv` in the same process (`plat_restart`), and a
    leaked lock would outlive it.
  - The game's worker installs from the verified zip (the same code as import). It **hashes the
    zip again on the handle it extracts from** (the updater's `albw_upd_zip_extract_ex` already
    hashes on the same handle). The watcher's check doesn't count for the install, because the
    file could change between the two processes.
  - The watcher holds the root lock (5.5.4) for the whole download and verification. It releases
    the lock only after writing `downloaded`. The game takes the lock for the install.
  - The watcher exits with the game. An unfinished `.part` is resumed the next time the player
    asks (or at start, per D11's alternative).

#### 5.5.2 Import (Phase 1)

Candidates come from the managed `incoming/` folder, the user's Downloads folder, and the hand
`texture-pack` folder (players often drop the zip there). Downloads is `XDG_DOWNLOAD_DIR` from
`user-dirs.dirs`, else `~/Downloads`; on Windows, `SHGetKnownFolderPath(FOLDERID_Downloads)` in
`ALBW.exe`.

- **Scan:** top level only. File names matching `ALBW*4K*.zip`, or any `.zip` up to 1 GiB. Each
  candidate's central directory (not its data) is read to confirm the structure (6.3); that is a
  few hundred KB per zip.
- **A catalog match** (exact size, then a SHA-256 over the whole file once the player confirms) →
  verified.
- **No match but a valid structure** → install as unverified (D9), after a confirm row:
  `Unverified pack (not a known Henriko release) - install anyway?`.
- **Nothing found, or `Other file…`:** a file picker.
  - Windows: `op=pick`, shown by `ALBW.exe` (5.5.1). The picked file joins the launcher's
    candidate list, so the import allowlist accepts it (review M1).
  - Linux: `SDL_ShowOpenFileDialog` in the game (the portal or zenity, as SDL does it). Its
    callback can run on another thread, so it only stores the path for the menu to pick up.
  - Android: none; `incoming/` only.
- **The zip itself is never moved or deleted** by import. It is the player's file.

#### 5.5.3 Download (Phase 2, blocked on D1)

1. **Lock first:** take the root lock (5.5.4) **before** looking at anything in `downloads/`. Keep
   it through the download, the verification and the handoff. A second launch asking for a
   download while the lock is held is told `Another copy of the game is downloading the pack`.
   Remove and the start-up sweep also need the lock, so they can't delete a transfer that is
   running. They take it without waiting: Remove says `A download is running - cancel it
   first`, and the sweep is skipped for that start (5.5.4 step 9).
2. **Preconditions:** the catalog entry has a SHA-256; the host is allow-listed; the disk check
   passes (5.5.5).
3. **Resume decision** (`albw_tpk_resume_plan`, pure). Resume only if all of these hold:
   - `<id>.zip.part` plus `.meta` exist;
   - `.meta`'s url, size and sha256 equal the catalog's;
   - the part is shorter than `size`;
   - `.meta` holds a **strong** ETag: quoted, without `W/`. RFC 9110 13.1.5 allows only a strong
     validator in `If-Range`. Henriko's server sends strong ETags today. `Last-Modified` is never
     used for resume.
   - **The part is safe to write.** It is opened without following links (`O_NOFOLLOW`;
     `FILE_FLAG_OPEN_REPARSE_POINT`), and `fstat` on that handle shows a regular file with **one
     link** (`st_nlink == 1`; `nNumberOfLinks == 1`). That way a hard link to a file elsewhere
     can't be appended to or truncated.

   Then request `Range: bytes=<part>-` with `If-Range: <etag>`. Otherwise start over: **unlink**
   the part and meta (never truncate in place), then create a new part with `O_CREAT|O_EXCL`.
4. **Fetch:**
   - Windows: WinHTTP, following the update downloader's rules. Its automatic redirects are off
     (`WINHTTP_OPTION_REDIRECT_POLICY_NEVER`), each `Location` is checked against the allowlist
     by `albw_upd_resolve_redirect` (at most 3), and there are a 30 s stall timeout and other
     timeouts. The overall cap is 60 min instead of 15, because 526 MB over a slow link needs it.
     It writes to the handle opened in step 3.
   - **Linux:** `curl` only, **no automatic redirects.**
     - `curl -q --proto =https --max-redirs 0 --connect-timeout 10 --speed-limit 1 --speed-time 30
       --max-time 3600 -A 'albw-native/<ver>' -D <headers> --max-filesize <bytes expected>`
       (`--max-time`: the same 60 min overall cap as Windows, so a trickling transfer can't hold
       the root lock forever), with `-H 'Range: …'
       -H 'If-Range: …'` when resuming. Not `-L`, and not curl's `-C`. `<bytes expected>` is the
       remaining length on a resume, so a `200` carrying the whole file is refused from its
       `Content-Length` before its body is written.
     - wget is not supported (rev 3, review M8): it has no per-file byte cap (`-Q` never limits
       a single file) and its headers would need parsing from `-S` output. SteamOS and the
       desktop distributions ship `curl`; without it the Phase 2 rows fall back to Phase 1.
     - On a 3xx the script reads `Location`, checks it with the same rule as the Windows
       resolver (https, a host on the allowlist, default port), and asks again, at most 3 times.
       A host off the list gets **no request**, and the download fails.
     - It runs under `nice -n 10` and `ionice -c 3` where available, as a background child the
       watcher can stop (5.5.1).
   - **A ranged answer is checked before its bytes are kept.**
     - Accepted: exactly one `206` with `Content-Range: bytes <part>-<size-1>/<size>`.
     - A `200` (the file changed) → restart from 0, once.
     - Anything else → fail.
     - On Linux the ranged body goes to its own new file (`<id>.zip.range`, `O_EXCL`). It is
       appended to the part only after the headers are checked. That costs one extra copy of the
       remaining bytes, which is cheap next to a wrong 500 MB download, but the disk check counts
       it (5.5.5).
     - On Windows the headers are read before the body, so the check comes first.
   - Progress is the part's size plus the `.range` file's size, against `.meta`'s total.
5. **Verify:** the size is exact, then the SHA-256 over the whole file (streamed; about 2 to 5 s
   for 526 MB on a low-end CPU, in the worker). On a mismatch, delete the part, the meta and the
   zip:
   - first time: restart from 0 once;
   - second time: fail with "The file on Henriko's server doesn't match the one this version
     knows. Update the game, or download it in your browser and use Install from downloaded zip"
     (the re-upload case, 2.1).
6. **Hand over:** rename it to `<id>.zip`, then install (5.5.4). The install hashes the zip again
   on its own handle.

**Rate and politeness:**

- Only on the player's request; never automatically; never in the background without the menu
  having started it.
- Only one connection, with no parallel ranges.
- At most one automatic retry per request. Phase 2 also never auto-retries more than once a
  minute.
- It identifies as `albw-native/<version>`.

#### 5.5.4 Install (atomic)

1. Lock: the root lock, **one protocol per platform** (review M7):
   - Linux and Android: `flock` on `texture-packs/.lock`: `flock(2)` in C, `flock(1)` in the
     bash watcher. The two exclude each other. There is no `mkdir` fallback: on Linux without
     `flock(1)` the Phase 2 download is not offered (the game's own import still works).
   - Windows: a named mutex keyed to the root's final path, held only by `ALBW.exe` (the game ELF
     never writes inside the managed root on Windows).
   It is taken by every download (5.5.3), install, remove and sweep. Install and download give up
   when it is held; remove and the sweep take it without waiting (5.5.3 step 1). The overlap check
   (section 4) runs under it first.
2. Plan the zip with `albw_tpk_zip_plan` (pure, over the central directory):
   - find the one `pack.json` at any place `texpack.c` probes (review M9): the zip's root (after
     an optional single wrapper folder), or `[user/][load/][textures/]<title id>/` for the title
     ids `texpack.c` knows (EC300, EC400, EBF00, EC200). That folder is the pack folder;
   - keep only the files **directly** in the pack folder; skip everything else (subfolders,
     ReShade, `.url`, readmes). `texpack.c` loads `<folder>/tex1_*.png` and never recurses, so
     a file in a subfolder would be installed but never used;
   - apply the extension allowlist (`.png` and `pack.json`) and the caps (6.3).
   It yields a file count and byte total. A catalog entry's `files` and `unpacked` must match
   within 0 (verified) or merely be bounded (unverified). A zip with `tex1_*` files but no
   `pack.json` is refused: `texpack.c` would take such a hand folder, but the manager installs
   only packs it can check (`use_new_hash`, step 5).
3. Disk check against the plan (5.5.5).
4. Extract into a fresh `texture-packs/.staging-<random>/`, created with `mkdir` 0700 (a new
   child of the root, opened with `O_NOFOLLOW` and checked not to be a link, 6.4). Every file is
   created with `O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC` relative to that folder (`CREATE_NEW` on
   Windows). Rules:
   - CRC-32 per file and the exact size;
   - cancel checked between files and every 4 MiB.
5. Check `pack.json` parses and has `"use_new_hash": true`, the same rule as `texpack.c`
   (`json_flag`), so a pack the game would reject is refused here.
6. Write `albw-pack.ini` (id, label, version, variant, sha256 or `unverified`, source
   `download|import:<file name>`, files, bytes, installed epoch), then fsync the files and the
   folder (POSIX).
7. Rename staging → `albw4k-2.0b-1080p-<n>/`. `n` is a counter that avoids any existing name; the
   rename is on the same filesystem. Then fsync the managed root, so the new generation's
   directory entry is durable. On Windows every handle inside staging is closed first, the held
   staging-folder handle included, because NTFS refuses to rename a folder with an open handle
   inside it. Scanners such as Defender briefly open new files, so the rename is retried on
   `ERROR_ACCESS_DENIED` / `ERROR_SHARING_VIOLATION` in 50 ms steps for up to 5 s, as
   `albw_upd_fs_rename` does (with fewer tries). If it still fails, the install fails and staging
   is left for the sweep.
8. Commit `active`. It goes in this order, so a power loss leaves either the old or the new
   pointer, never neither:
   - Write `active.tmp.<pid>` (`O_CREAT|O_EXCL`) and fsync it.
   - Rename it over `active`.
   - fsync the managed root.
   - On Windows: `FlushFileBuffers` on the temp file, then `MoveFileExW(…, MOVEFILE_REPLACE_EXISTING
     | MOVEFILE_WRITE_THROUGH)`. Windows offers no directory fsync, and the old generation is kept
     until a later start in any case (step 9), so a lost rename falls back to a complete pack.
9. **The old generation is not touched now.** The running game, and any other running copy, may
   still open its PNGs (section 4). It is retired by the **start-up sweep**, guarded by one
   **session lock** on `texture-packs/.session` (rev 3; it replaces rev 2's per-generation
   `.lease` files, review M3):
   - **Every running game holds `.session` shared**, from before it reads `active` until it
     exits. On Linux and Android the game takes `flock(LOCK_SH)` (`O_CLOEXEC`) before
     `texpack.c` resolves. On Windows the loader's native code takes `LockFileEx` (shared) in the
     process that runs the ELF, before the ELF starts. `.session` is opened with
     `FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE` and lives at the root, never inside a
     generation. The game's request **waits** (`LOCK_SH` without `LOCK_NB`; `LockFileEx` without
     `LOCKFILE_FAIL_IMMEDIATELY`), so a running sweep's short locked part finishes first. If
     `.session` can't be opened or locked (an open error, `ENOLCK` on some FUSE or network
     mounts), the game resolves no managed pack this run, logs it, and goes on to the next
     source (section 4); it never reads `active` unlocked.
   - **The sweep** runs at start, before that process takes its own shared lock: in the game on
     Linux and Android; on Windows in the outer `ALBW.exe` before it starts the game, or in the
     loader's `main` when no launcher runs. It takes the root lock and `.session` **exclusive,
     both without waiting** (`LOCK_EX|LOCK_NB`;
     `LockFileEx` with `LOCKFILE_FAIL_IMMEDIATELY`). It goes on only when both requests
     succeed. Any other result (held: another copy of the game or a job is running; or any
     error) skips the sweep for this start. It also skips when `active` exists but can't be
     read; junk in `active` counts as no pack. Otherwise no game can hold a generation, so it
     **unmarks** every generation that `active` doesn't name (deletes its `albw-pack.ini`), and
     deletes stale `active.tmp.*` and `downloads/*.range`. That is one small file per
     generation, so the start doesn't wait for a tree delete. Then it drops both
     locks; the process that runs the game (the same process on Linux and Android and without a
     launcher, the child on Windows) takes `.session` shared.
   - **The trees are deleted afterwards, in the background:** a low-priority worker (the game's
     install worker; on Windows the `ALBW.exe` worker, or a loader thread when no launcher runs)
     takes the root lock without waiting and deletes the unmarked folders and any `.staging-*`
     (6.4). This is safe
     while games run: an unmarked folder is never resolved (section 4), `active` never names
     it, and step 7 never reuses an existing name. If the root lock is held, the worker
     retries at a later start.
   - **Delete in place, marker first.** The sweep deletes a generation's `albw-pack.ini` first,
     so a half-deleted folder is never a valid pack, then the worker deletes the rest of the
     tree (6.4). There is
     no rename to a `.trash-*` folder: NTFS refuses to rename a folder while any handle inside it
     is open (checked on Windows 11 NTFS during the review), which made rev 2's Windows sweep
     unable to retire anything.
   - **Why this closes the race:** a game takes `.session` before it reads `active`, and the
     sweep needs `.session` exclusive. So a sweep never runs between a game's read of `active`
     and its first PNG. The cost: while two copies of the game run, old generations wait for a
     later start. That is rare, and only disk space is lost meanwhile.
   - A Reset game on Linux is `execv` in the same process: the `O_CLOEXEC` lock is dropped and
     taken again, so the restarted game may sweep. On Windows the restarted process may start
     before the old one has exited; then its sweep is skipped and a later start does it.
10. Delete `<id>.zip` (download) per D10. Status `installed`.

**Crash and power-loss safety:**

- Before step 8, `active` still names the old pack (or nothing). The next sweep and its worker
  delete the `.staging-*`, or the finished-but-unpointed generation from step 7 (not `active`).
- After step 8, the new pack is complete, because its marker was synced before the rename. The
  old one is still on disk.
- At start, the game ignores an `active` whose folder lacks a valid marker, and logs it.

#### 5.5.5 Disk space

`albw_tpk_space_check(need, free)`, pure:

- `need = download + Σ round_up(file_size, cluster) + files × 4 KiB (metadata) + 64 MiB margin`,
  where `download` is 0 for an import, `zip_size - part_size` for a fresh download or a Windows
  resume, and `2 × (zip_size - part_size)` for a Linux resume (the `.range` file plus the bytes
  appended to the part, both on disk until `.range` is deleted; review M8).
  - The sum is in checked 64-bit arithmetic over the plan's files. Before the zip is local, it
    uses the catalog's `files` and `unpacked`, with each file assumed to waste one cluster.
  - `cluster` is the volume's allocation unit: `statvfs` `f_frsize`, or
    `GetDiskFreeSpaceW`'s sectors per cluster × bytes per sector.
  - An exFAT SD card with 128 KiB clusters makes a pack of many small files much bigger than its
    byte total.
- The old managed pack is not counted as free space. It is deleted only after the new one is
  active.
- `free` comes from `statvfs` (`f_bavail * f_frsize`) or `GetDiskFreeSpaceExW` on the managed
  root.
- It is checked before the download, again before the extraction (the disk may have filled
  meanwhile), and the plan's exact total is used once the zip is local.
- Message: `Not enough disk space: needs 720 MB, 410 MB free on <volume>`.

| Case | Needs |
|---|---|
| 1080p, download + install | 192 + 156 + 64 = 412 MB |
| 4K, download + install | 526 + 495 + 64 = 1085 MB |
| 1080p, import (zip stays where it is) | 156 + 64 = 220 MB |
| 4K, import | 495 + 64 = 559 MB |

### 5.6 Never stalling the game

- **Threads and processes:**
  - Downloads run in the launcher process: a Windows worker thread at
    `THREAD_PRIORITY_BELOW_NORMAL`, or a Linux background job under `nice`/`ionice`.
  - The game's install worker is a detached low-priority thread (`SCHED_IDLE` on Linux where
    permitted, else `nice` +10 via `setpriority` on the thread id). It never takes the GL context
    or a game lock.
- **No I/O throttle in Phase 1** (rev 3, review M10). The install worker's low priority is the
  only pacing. Before Phase 1 ships, an install of the 1080p pack is run on a Steam Deck microSD
  while playing, with `ALBW_PERF` on. A throttle (a constant MB/s cap on the writes) is added
  only if that run shows frame-time spikes the idle run doesn't.
- **The start-up sweep** only unmarks old generations under its locks; their trees are deleted
  later by the low-priority worker (5.5.4 step 9), so a start after an update or a removal
  doesn't wait for a 500 MB delete on a microSD card.
- **The game's side** reads the status file at most once a second and only touches small files.
  No pack file is opened by the manager while `texpack.c` could be reading the active pack: a new
  pack goes into a new folder.
- **Shutdown:**
  - The game quitting mid-download stops the Linux watcher (its parent exits) and the Windows
    worker (the process exits). The `.part` stays for a resume.
  - Quitting mid-install leaves a `.staging-*` folder for the next start's sweep.

### 5.7 Updates, removal, off, and the hand pack

- **Updates (Phase 2):** the catalog is compiled in, so a game release that adds `2.1` makes the
  menu show `Update to 2.1 (<variant>)` for an installed managed pack of an older version of the
  same variant. There is no toast (D8): HD textures are optional, and the update toast already
  carries the game update. The update is a normal download and install. The old generation stays
  on disk until a start-up sweep runs with no other copy of the game open (5.5.4 step 9).
- **Switching variant:** the same as an update. The other variant becomes `active`, and the old
  one is swept later.
- **Removal:** under the lock:
  - write an empty `active` (the 5.5.4 step 8 order);
  - delete `downloads/*`.
  Every generation is then unpointed, and a later start's sweep deletes them, so the running game
  keeps its textures until it quits. `incoming/` is the player's, so it is left. A hand pack is
  never touched. The "Restart" row is offered. The menu says `Removed - the files are deleted at
  a later start` (not necessarily the next one: on Windows a Reset game may skip the sweep,
  5.5.4 step 9).
- **Off:**
  - `texture_pack off` in `layout.cfg` (menu row). Only `texpack.c init()` reads it: with it off,
    `ALBW_TEXPACK_HAND` and `active` are ignored. The Windows loader does not read it (rev 2 had
    it skip the hand search; that duplicated `texpack.c`'s rule for a small start-up saving,
    review M11).
  - Nothing is deleted.
  - `ALBW_TEXTURE_PACK` set explicitly still wins (tests).
- **Hand pack present:**
  - The manager still allows a download or import (into the managed root). The note says
    `Your own pack in texture-pack is used first - move or rename it to use this one`.
  - It never renames the hand folder for the player.

### 5.8 Logging

`texpack:` lines exist today (#121). New lines use the prefix `texpack-mgr:`:

- the resolution chosen at start (`hand`, `managed albw4k-2.0b-1080p-1 (verified)`, `off`,
  `none`);
- every job's start and end (bytes, seconds, outcome);
- sweeps;
- refusals with the reason.

No URL query strings and no user paths beyond the data root are logged.

## 6. Security model

### 6.1 Transport

- **HTTPS only:**
  - WinHTTP with default certificate validation and `WINHTTP_FLAG_SECURE`;
  - curl `--proto =https --proto-redir =https -q` (Linux uses curl only, 5.5.3).
  A user `.curlrc` cannot add `--insecure` (the update-flow C1 lesson).
- **Host allowlist:** `download.henrikomagnifico.dev`. Redirects are only followed to allow-listed
  hosts (`albw_upd_resolve_redirect`'s rule, with its own list). Today the server doesn't redirect.
- **The URL is never taken from the request file**: the launcher looks it up by catalog id.
- **Integrity comes from the pinned SHA-256 and the exact size**, not from TLS or the host. No
  download is installed without a pinned hash (Phase 2 refuses entries with an empty `sha256`).

### 6.2 What a tampered local file can do

These files are all in the player's own folders, at the same trust level as the game:

- `texture-packs/status`, `active`, `albw-pack.ini`, `layout.cfg`, `texpack.prefs`, the request
  file.
- Parsers: size-capped, `key=value`, unknown keys ignored.
- `active` must be a single path segment that passes `albw_upd_zip_relpath_ok` and has no `/`.
  Otherwise it is ignored.
- The request file is token-authenticated. Its `zip=` path is only read, never executed, and its
  `id=` is looked up.

### 6.3 Zip safety (shared extractor, pack limits)

**Refused** (the whole zip):

- ZIP64 records, multi-disk archives, encryption (flag bit 0), or methods other than 0 and 8;
- more than **8192** entries;
- a central directory over 8 MiB;
- a zip over **1 GiB**;
- a planned total over **1.5 GiB**, or any one file over **64 MiB**;
- a compression ratio above **200:1** on any entry (a zip bomb; PNG barely compresses);
- symlink entries (Unix mode `S_IFLNK` in the external attributes);
- duplicate names after case folding and the Windows rules (Windows and the Deck's exFAT SD cards
  are case-insensitive);
- a local header that disagrees with the central directory (name length, method, sizes);
- data overlapping another entry or the central directory;
- CRC-32 or size mismatches;
- not exactly one `pack.json` at the places `texpack.c` probes (5.5.4 step 2), or a `pack.json`
  without `"use_new_hash": true`.

**Skipped** (logged, not extracted):

- anything not directly inside the pack folder, subfolders included;
- extensions other than `.png`, plus the file `pack.json`. In particular `.url`, `.exe`, `.dll`,
  `.bat`, `.fx` and `.ini` are never written.

**Path rules:**

- Every kept name, after the prefix is stripped, must pass `albw_upd_zip_relpath_ok`.
- It is a single segment: the generation is flat, because `texpack.c` loads only
  `<folder>/tex1_*.png` and never recurses (rev 2 allowed two segments, which would have
  installed files the game never reads; review M9).
- Each name must be under 100 characters.
- The final path is built only by joining the staging root with checked segments. No
  `realpath` / `..` is ever resolved from zip data.

**Files are only ever created inside a fresh staging folder**, with `O_EXCL`, so a planted file or
link at a destination name can't be followed.

### 6.4 Links, junctions and the player's folders

- The manager never writes through, renames or deletes anything under a hand pack path. Players who
  link `texture-pack` to a pack elsewhere (a junction or symlink) get it treated as read only.
- **Deletion is anchored to open handles** (`tpk_fs_rm_tree`), not to paths checked and then
  reused. Then a folder replaced by a link between the check and the descent can't redirect it.
  - **POSIX:**
    - Open each folder with `openat(parent_fd, name, O_DIRECTORY | O_NOFOLLOW)`, and check it
      with `fstat` on that descriptor.
    - Read it with `fdopendir`.
    - Look at each child with `fstatat(…, AT_SYMLINK_NOFOLLOW)` and remove it with
      `unlinkat(parent_fd, …)`. A link is unlinked itself.
  - **Windows** (rev 3, review M4):
    - Open each folder with `DELETE | FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES |
      SYNCHRONIZE`, `FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT` and
      **without `FILE_SHARE_DELETE`**, check its attributes on the handle
      (`GetFileInformationByHandleEx`, `FileAttributeTagInfo`), and **keep that handle open**
      while its children are processed. Windows refuses to rename a folder while such a handle
      is open, or while any handle inside it is open (checked on Windows 11 NTFS during the
      review). So the path used to open each child can't be redirected by renaming the folder
      or one of its ancestors.
    - Enumerate it through the handle (`FileIdBothDirectoryInfo`).
    - Open each child with `FILE_FLAG_OPEN_REPARSE_POINT` and check it on that handle. A
      junction or symlink child is deleted as the link itself and never entered.
    - Delete by handle with the classic `FileDispositionInfo` (delete on close). It works on
      every Windows 10 build and on FAT32 / exFAT; `FileDispositionInfoEx` with POSIX semantics
      needs Windows 10 1709 or later, and this port supports all of Windows 10. A read-only file
      first has `FILE_ATTRIBUTE_READONLY` cleared on its handle (`FileBasicInfo`), as the updater
      already does. Each child handle is closed before its parent folder is deleted. A folder
      is enumerated and finally deleted through its own held handle, because a second open
      asking for `DELETE` would fail with a sharing violation against it. A folder
      that is still not empty (`ERROR_DIR_NOT_EMPTY`) is left for a later sweep.
    - **What this does not cover:** Win32 has no parent-relative open (`CreateFileW` takes a
      path; only the native `NtCreateFile` takes a root handle). The held handles stop renames,
      but this is weaker than POSIX `openat`. On FAT32 / exFAT, which have no links and no
      share-mode semantics on folders, it is unverified. Breaking it needs a process of the same
      user racing the sweep, and that process can already delete the player's files (6.2). The
      design closes the realistic case: a link left at a name inside the managed root.
  - The existing `albw_upd_fs_rm_rf` checks then reuses the path (`lstat` then `opendir`, and
    `GetFileAttributesA` then `FindFirstFileA`). The manager does not reuse it. Hardening the
    updater's copy is logged as a follow-up, outside this SPEC.
- The managed root itself may be a link the player made (for example to another drive): it is
  used as is, **provided it doesn't overlap a hand path** (section 4: both resolved, either inside
  the other → refuse). Only its *children* are created by us and must not be links.
- `active` and the marker are read with `O_NOFOLLOW` where available.

### 6.5 Decoder exposure

`stb_image` already decodes whatever PNGs a hand pack holds. Downloaded packs are hash-pinned, so
they add no new decoder input. Imported unverified packs are the same exposure as a hand pack.
Nothing new is decoded by the manager itself: it never opens the PNGs.

### 6.6 Privacy

A download is one HTTPS connection to `download.henrikomagnifico.dev` (Cloudflare). It sees the
player's IP address, the User-Agent `albw-native/<ver>`, and which file is requested. Nothing else
is sent. It happens only when the player starts it. The README and HOW TO PLAY privacy paragraph
from #115 get one sentence about this.

## 7. Licensing and attribution

- **albs** (its README: `native/` GPL-3.0-or-later; `src/` and `tools/` GPL-2.0-or-later; a few
  MIT parts) was read only for its behaviour (2.3). No code, strings, tables or file layouts
  were copied. The clone stayed in a scratch folder and was not built or run.
  - Facts it shares with this SPEC are Henriko's public URLs and file sizes, measured
    independently here.
  - Our layout, catalog format, channel, names and messages are our own.
- **Henriko's pack:**
  - It is never committed, hosted, mirrored or bundled.
  - Downloads (Phase 2, if allowed) come from his server, initiated by the player. Imports use the
    player's own copy.
  - "Free and non-commercial" is respected: nothing about it is sold, and nothing is gated.
- **Attribution:**
  - The menu's credit row and the `Texture pack` row name Henriko Magnifico.
  - The README "Texture packs" section and `windows/HOW_TO_PLAY.txt` say the pack is his, link his
    page, and say it is not part of albw-native.
  - `albw-pack.ini` records the source.
- **Giving back** (D13): the credit row opens his ALBW 4K page, which carries his Patreon,
  Discord and the portal (the portal adds Ko-fi and the wishlist prompt for his game; 2.2).
  Phase 1's `Get HD textures` also
  sends players to his page. Phase 2 bypasses his portal, so it is part of the D1 conversation
  whether he wants something shown in our UI instead, such as his Steam game or a support line.
- **The 3DS game itself:** unchanged, bring your own copy. The pack contains no game files.

## 8. Test plan

### 8.1 Host, red-first (`platform_standalone`)

The tests go in a new `native/platform/test/texpack_mgr_test.c`, plus `zip_extract_test.c` for the
shared extractor. Zips are generated by the test (a tiny writer in the test file), so no fixture
binaries are needed.

- **Catalog:**
  - The compiled-in table validates: `id` safe and unique, size > 0, sha256 empty or 64 hex,
    and (Phase 2) an https URL on the allowlist.
  - Version order: `2.0b < 2.1 < 2.1a`; the same version is not "newer".
- **Data root:** the managed root resolves the same in the game and in each launcher resolver,
  for `ALBW_DATA_DIR`, an `albw-data` folder next to the program, `XDG_DATA_HOME`, `HOME`, and
  (Windows) `USERPROFILE` with `HOME` unset (M6).
- **Resolution order:** env > off > hand > managed > none. An `active` naming a folder without a
  valid marker is ignored; an `active` with `/`, `..` or junk is ignored.
- **Variant choice (Phase 2):** 1080p with no saved choice; a choice the player saved always
  wins.
- **Disk-space decision:** the table in 5.5.5, the boundary at exactly `need`, the resume
  credit, and the doubled remainder of a Linux resume (M8). **Refusal before any file is created** (the staging root's listing is empty after a
  refusal, through an injected `free_bytes` function). Many small files on a 128 KiB-cluster
  volume: refused, although their byte total fits (review F10).
- **Resume plan:**
  - no part → start;
  - part + matching meta → range from part size;
  - meta for another sha / url / size → restart;
  - part ≥ size → restart;
  - a server answering 200 to a range → restart once, then fail;
  - a weak (`W/`) or missing ETag → restart, never a ranged request (F11);
  - a `206` whose `Content-Range` starts elsewhere, or has another total → its bytes are
    discarded, and the part is unchanged (F11);
  - a part that is a hard link (`nlink` 2) or a symlink → restart by unlink + `O_EXCL`, and the
    other name's bytes are unchanged (F5).
- **Hash verification:** a correct file passes; one flipped byte fails; a wrong size fails before
  hashing; an empty catalog hash refuses a download, and import yields "unverified".
- **Zip extraction safety (zip-slip and friends):** one test per refusal in 6.3:
  - `../x.png`, `/abs.png`, `C:x.png`, `a\..\b.png`, `a/./b.png`;
  - a trailing dot or space, a reserved name (`CON.png`);
  - non-ASCII;
  - a symlink entry;
  - an encrypted flag;
  - ZIP64;
  - entries over 8192;
  - a ratio bomb;
  - a case-colliding pair;
  - a local / central header mismatch;
  - overlapping data;
  - a CRC mismatch;
  - truncation;
  - missing or multiple `pack.json`;
  - `use_new_hash` false;
  - `tex1_*` files with no `pack.json`.
  Plus skips: `.url`, `.fx`, files outside the pack folder, and PNGs in a subfolder of it (M9).
  Plus accepts: `pack.json` at the zip root, under a single wrapper folder, and under each
  `[user/][load/][textures/]<title id>` form `texpack.c` probes, each installed flat. And a planted symlink at a
  destination name inside a pre-existing folder is not followed. That one is impossible by
  construction, since staging is fresh, and the test proves it.
- **Install atomicity:** fault injection after each of steps 4 to 9 (a hook that fails the Nth
  `tpk_fs_*` call), then a "restart" (the sweep and resolution):
  - `active` names either the old complete pack or the new complete pack, never a partial one;
  - no `.staging-*` survives the sweep's worker, and a generation whose deletion was cut short has no
    marker, so it is never resolved;
  - the old pack's bytes are unchanged until `active` switches.
  - The fs layer records the order of its sync and rename calls. The test asserts step 8's order:
    temp synced → rename → root synced, and the new generation's entry synced before. Real power
    loss can't be simulated on a host, so the order is what is pinned (F4).
- **Generations and the session lock (F3, M3):**
  - A "game" holding `.session` shared while B is installed and `active` → generation A's
    files all stay readable at their old paths, and a second start's sweep is skipped.
  - Remove while a game holds `.session` → A stays until no game holds it.
  - With no game running, the sweep unmarks, and its worker deletes, every generation `active`
    doesn't name, including
    one finished but never pointed at (a crash between steps 7 and 8).
  - Race: a sweep attempted between a game's lock and its read of `active` is skipped, so the
    game always resolves a complete generation or none.
  - The lock descriptors are `O_CLOEXEC`: after an `execv` in a test child, a sweep in the new
    image gets the lock (M2).
  - Lock errors (injected in the fs layer): an error on the game's shared request → no managed
    pack, `active` not read; an error on either of the sweep's requests, or an unreadable
    `active` → nothing deleted.
  - An unmarked generation whose tree deletion is pending (root lock held) is never resolved,
    and the next worker run deletes it.
- **Locking (F6, M7):** two "launchers" on one root:
  - the second download is refused while the first holds the lock;
  - Remove and the sweep refuse at once during a download (never wait), and the `.part` is
    intact;
  - the C `flock(2)` and the bash `flock(1)` exclude each other on `.lock`.
- **The hand pack is untouched:**
  - A tree hash of a hand `texture-pack` folder (with a symlink inside) is identical after
    install, update, remove and a failed install.
  - Removal with a symlink and a junction-like link inside the managed root removes the link, not
    its target.
  - **Roots aliased both ways (F1):** `texture-packs` as a link into the hand pack, and
    `texture-pack` as a link into the managed root (and `ALBW_TEXTURE_PACK` pointing inside it) →
    every manager operation refuses, and the hand tree hash is unchanged.
  - **Race (F2):** a test hook swaps a folder for a link to an outside folder between the parent's
    enumeration and the descent → the outside folder survives.
  - **Zip-only hand folder (F8):** a `texture-pack` holding only the zip (the Windows resolution:
    `find_pack_dir` fails and `count_tex_files` returns -1) → the managed pack is the one
    resolved.
- **Status and request files:**
  - the token is checked; a stale request counter is ignored;
  - `zip=` must be absolute and a regular file, and on Windows it must be one of the last scan's
    candidates;
  - an `id=` not in the catalog is refused;
  - the status parse caps.
  - **Each producer is run against its real consumer (F9):**
    - `op=scan` → `scanned` with candidates → the game's list → `op=import`;
    - `op=pick` (with the picker stubbed) → `scanned` with the one picked file → `op=import` is
      accepted; a path never offered is refused (M1);
    - the watcher's `downloaded` → the game starts the install, and rehashes the zip;
    - a `downloaded` from another `session=` is ignored.

### 8.2 Bash (`linux_launch` suite)

`tools/tests/appimage_texpack_test.sh` sources `albw-texpack.sh`, with `curl` replaced by a
local-file server stub:

- a resume issues `Range` and `If-Range` (strong ETag only), and the body goes to `.range` until
  `Content-Range` is checked; progress counts `.range`;
- a `200` answering a ranged request is refused by `--max-filesize` before its body is written;
- `op=cancel` stops the background `curl` group, keeps the `.part` and writes `canceled`;
- `--max-time 3600` is passed; a stub that stalls past the cap makes the watcher fail, keep the
  `.part` and release the root lock;
- without `flock(1)` on `PATH`, the watcher refuses to download;
- **redirects (F7):** a 3xx to an allow-listed host is followed (at most 3); a 3xx to any other host
  fails, and the stub records **zero requests** to it; `-L` is never passed;
- a 200 to a range restarts;
- a wrong hash deletes and fails;
- the `.curlrc` is ignored;
- the watcher stops when the game's pid exits;
- a request with a bad token is refused;
- the URL comes from the catalog, never from the file;
- the disk check refuses before `curl` runs (a stubbed `df`).

### 8.3 Windows

- `update_install_test.c` keeps passing against the moved extractor (no behaviour change for the
  updater).
- The new launcher worker's pure parts are covered by 8.1.
- `bash windows/build_windows.sh`: `imports, all provided`, 0 GL exports. The game ELF gains no
  imports (the worker and the file picker are in `ALBW.exe`).
- Manual, on Windows 11 NTFS and on an exFAT USB drive as the managed root (M4): the sweep
  retires an old generation; a read-only file inside one is deleted; the `op=pick` picker comes
  to the front over a fullscreen game; a Reset game during an idle session starts a fresh
  launcher with a working channel; with Defender real-time protection on, ten installs in a
  row each rename staging to a generation without failing.

### 8.4 Headless (xvfb + llvmpipe, isolated `HOME` / `XDG_*` / `ALBW_*`, offline)

- The first-run hint shows once over the title, never again, and waits a launch when the update
  toast is due.
- `ALBW_QOL_SCRIPT` walks the HD group:
  - Off, then a restart: no pack is resolved (log).
  - Import a generated synthetic pack zip from a fake Downloads folder: installed, then active
    after a restart (the `texpack: replacement textures from …/texture-packs/…` log).
  - Remove.
  - The size limit writes `texpack_max`.
- With a hand `texture-pack` folder present: the managed install leaves it identical, and the log
  shows `hand` wins.

### 8.5 Manual, once, after D1

A maintainer downloads each variant once into a scratch folder through the Phase 2 path. They
record the SHA-256 in the catalog, and check that the installed folder matches a hand install file
for file (names and bytes). One run per variant; no repeated downloads.

## 9. Risks

- **Henriko says no, or doesn't answer.** Phase 1 stands on its own. Phase 2 is then not built.
- **Henriko re-uploads a file under the same name** (it looks like this already happened once: section 2.1). The pinned hash
  then fails. The player is sent to the import path, and the next release updates the hash. A
  remote catalog (D8) would shorten that gap at the cost of another network call.
- **Cloudflare bot protection** could start challenging non-browser clients. The download fails
  cleanly with "Download it in your browser and use Install from downloaded zip".
- **Low disk on a Deck's internal 64 GB model:** the check refuses up front, and the message names
  the amount needed.
- **AppRun supervising the game in more cases** (terminal mode, 5.5.1): the same signal-forwarding
  rules as the update flow. It only applies when the manager is enabled (D2).
- **SDL file dialog availability on Linux** needs an xdg-desktop-portal or zenity. Without one, the
  `incoming/` folder is the fallback, and the row's help text says so. (Windows uses `ALBW.exe`'s
  native picker, 5.5.1.)
- **Two copies of the game open for a long time** keep old generations on disk, because the sweep
  waits for a start with no other copy running (5.5.4 step 9). Disk only; nothing breaks.

## 10. Decisions for Sean

Each has a recommendation. Phase 1 can be built on these defaults; Sean can overrule any of them.

- **D1 (BLOCKING): may the game download the pack from Henriko's server?**
  - Options:
    - (a) Ask Henriko first (Discord: `discord.gg/2vczVaX` on the ALBW 4K page or
      `discord.gg/zk9Ypke` on the portal, checked 2026-12-12; or Patreon / Ko-fi messages). Offer
      to:
      - credit him in the menu and README;
      - link his page and support channels;
      - send the User-Agent `albw-native/<ver>` so he can see or block the traffic;
      - download only on request, with no mirror;
      - show his game or a support line where his portal would have;
      - pin hashes he can update by telling us.
    - (b) Ship Phase 1 only (his page plus import), indefinitely.
    - (c) Do as albs does without asking.
  - **Recommendation: (a), and ship Phase 1 meanwhile.** (c) contradicts his "link to this page
    instead" preference and skips his download page and its support prompt. Contacting him is Sean's
    call.
- **D2: build Phase 1 now?** It needs no permission and removes the manual unzip. **Recommendation:
  yes.**
- **D3: default variant (Phase 2).** **Recommendation: 1080p everywhere; the player picks 4K
  in one press, and the pick is remembered.** Rev 3 dropped the GPU-memory / Steam Deck probe
  that preselected 4K (review M10). *Alternative:* restore the probe, or ask every time (albs).
- **D4: managed location.** **Recommendation: the game's data folder**
  (`<data>/texture-packs/`, section 4). It follows portable mode (`ALBW_DATA_DIR`, `albw-data`),
  so a portable install keeps its packs next to the game, inside `albw-data/`, which the updater
  already protects. It survives game updates. *Alternative:* a fixed folder next to `ALBW.exe` on
  Windows even outside portable mode; that needs the updater's protected-path list to grow, and
  fails under `Program Files`.
- **D5: a hand pack wins over a managed one.** **Recommendation: yes.** It is never touched, and the
  menu says which is in use. *Alternative:* managed wins (surprising for existing users).
- **D6: what "Off" covers.** **Recommendation: all packs, hand included** (the player means "no HD
  textures"); the explicit `ALBW_TEXTURE_PACK` still wins. *Alternative:* managed only.
- **D7: first-run discovery.** **Recommendation:** one title toast, once ever, never during play,
  and deferred when the update toast is due. *Alternative:* no toast, menu only.
- **D8: the catalog's source.** **Recommendation:** compiled in, refreshed with releases; no
  update toast for packs. *Alternative:* a remote `texpacks.json` in this repo, fetched with the
  update check. That is faster to fix after a re-upload, but adds one request per launch.
- **D9: unverified imports.** **Recommendation:** allowed after a confirm, with the full structural
  checks. *Alternative:* verified only, which refuses other people's `use_new_hash` packs and
  every import before D1 brings hashes.
- **D10: keep the zip after install?** **Recommendation:** delete a downloaded zip (saves 192 to
  526 MB on a Deck), and never touch an imported one. *Alternative:* keep it for reinstalls.
- **D11: when a new pack takes effect.** **Recommendation:** next start, with a `Restart` row.
  *Alternative:* live reload (needs a texpack cache flush and GPU texture invalidation; not worth
  it).
- **D12: an automatic size limit.** **Recommendation:** no; a menu row with advice in the help
  text. *Alternative:* auto `2048` for 4K on GPUs under 4 GiB.
- **D13: what "Support" opens.** **Recommendation:** his ALBW 4K info page (it carries Patreon,
  Discord and the portal; Ko-fi is on the portal), with Patreon and Ko-fi named in the help text.
  *Alternative:* the portal, which links all three, or Patreon directly.
- **D14: Android in Phase 1.** **Recommendation:** import from `texture-packs/incoming/` (copied
  over USB, like save sets), installed at start or from the menu. *Alternative:* nothing on Android
  until Phase 3.
- **D15: Linux tools for Phase 2 (new in rev 3).** **Recommendation:** the in-app download on
  Linux needs `curl` and `flock(1)` (util-linux). Without either, the Phase 1 rows are shown. This
  drops wget and the `mkdir` lock fallback (review M7, M8). *Alternative:* support wget (header
  parsing from `-S`, a `head -c` byte cap) and teach the C side the `mkdir` lock.

## 11. Review log

**Cross-family review.** Codex `gpt-6.2-astra`, high effort, web search on (codex-review
`-Critical`), 2026-12-12, on rev 1. The author (Claude Opus 5.5) checked each finding against the
code and the cited sources. Rev 2 applies them.

| # | Finding | Ruling | Change |
|---|---|---|---|
| F1 | A managed root linked into the hand pack (or the reverse) makes installs and removes write inside the player's pack | Confirmed: rev 1 allowed a linked root and checked only links *inside* it | Both roots resolved and refused when either contains the other (section 4, 6.4); tests both ways |
| F2 | Recursive delete checks a path, then reuses it; a folder swapped for a link in between is entered | Confirmed (`albw_upd_fs_rm_rf`, `windows/update_install.h`: `lstat`→`opendir`, `GetFileAttributesA`→`FindFirstFileA`). Needs a concurrent same-user writer, so medium rather than high | Handle-anchored deletion (`openat`/`unlinkat`; Windows handle checks and delete by handle), 6.4; race test. The updater's copy is a logged follow-up |
| F3 | Moving the old pack away during the session breaks textures not yet loaded, because `texpack.c` opens PNGs by path on demand | Confirmed (`lookup_hashed` builds the path from `g_dir`; misses are cached) | Generations with session leases; update and remove only change `active`; a start-up sweep retires unleased generations (section 4, 5.5.4 step 9, 5.7); tests |
| F4 | The `active` switch isn't durable before the old pack is deleted | Confirmed | A synced temp file, then rename, then the root synced; the old generation always kept until a later start (5.5.4 steps 7 and 8); sync order pinned by test |
| F5 | Resuming can append to or truncate a hard-linked `.part` | Partial: the folder is ours, so it needs a planted link, but the update flow already guards the same case (its finding 1) | `O_NOFOLLOW`, plus one link checked on the handle; restart by unlink + `O_EXCL` (5.5.3 step 3); tests |
| F6 | The lock starts at install, after concurrent downloads or a Remove could damage a transfer | Confirmed | The root lock is taken before `downloads/` is touched and held to the handoff; Remove and the sweep need it (5.5.3 step 1, 5.5.4 step 1); tests |
| F7 | `curl -L` follows redirects to hosts off the allowlist before any check | Confirmed: `--proto-redir` limits only the scheme; the Windows downloader already sets `REDIRECT_POLICY_NEVER` | No automatic redirects on Linux (`--max-redirs 0` / `--max-redirect=0`); each `Location` is checked by the script (5.5.3 step 4); a test with zero requests to the bad host |
| F8 | A `texture-pack` folder holding only the zip would win as a hand pack on Windows | Confirmed: on a failed search `loader.c` exports the bare folder, and `count_tex_files` returns -1 there, which `texpack.c` treats as "has files" | `ALBW_TEXPACK_HAND` only when the search succeeds; -1 is not a pack on the hand path (section 4); test |
| F9 | The channel can't carry Windows import candidates, and `downloaded` wasn't a state | Confirmed | `op=scan` with a `scanned` candidate reply (re-checked on import), the `downloaded` state with `id=` and `session=`, and a rehash on the extracting handle (5.5.1); producer/consumer tests |
| F10 | The space check ignores cluster rounding (exFAT 128 KiB) | Confirmed | Per-file rounding to the allocation unit, plus metadata (5.5.5); test |
| F11 | Resume trusted weak validators and didn't check `Content-Range` | Confirmed (RFC 9110 13.1.5: `If-Range` needs a strong validator) | Strong ETag only; exactly one `206` with the right `Content-Range`, checked before its bytes are kept (5.5.3 steps 3 and 4); tests |
| F12 | D1 stated lost ad revenue as fact | Partial: the portal does load Google's AdSense script (verified in its HTML), but nothing shows whether ads display or what they earn. The Patreon post Codex cited as saying "no ads" returned HTTP 403 and couldn't be checked | Reworded (2.2, 5.1, D1) to: an app bypasses his download page and support prompt; any revenue effect is unmeasured. D1 stays blocking |

**Follow-up outside this SPEC:** harden `albw_upd_fs_rm_rf` in `windows/update_install.h` the
same way (F2). It is the updater's own code.

**Second cross-family review.** Google Gemini 4 Neon, thought level high, 2026-12-12, on rev 2 (as
part of the whole-PR docs review). The author (Claude Opus 5.5) checked each finding against the
code and the cited sources, with an independent re-check of every verdict and one scratch test on
Windows 11 NTFS (folder renames with open handles). Rev 3 applies them.

| # | Finding | Ruling | Change |
|---|---|---|---|
| M1 | A zip picked in the file dialog is never in `ALBW.exe`'s scan list, so the import allowlist refuses it; an SDL dialog callback would enter the ELF on an SDL thread without the loader's wrapper | Confirmed, medium: only the Windows "nothing found" path broke; scanned candidates still worked. The callback needed a `call_elf` wrapper (as the audio callback has) and a new import | `op=pick`: `ALBW.exe` shows a native picker (as `pick_rom` does) and adds the file to its candidate list (5.5.1, 5.5.2); test |
| M2 | A restart (`lx_execv`) inherits `ALBW_TPK_*` and talks to a dead launcher; a Linux `.lease` fd without `O_CLOEXEC` leaks across `execv` | Partial, low. Windows: refuted. The game clears `ALBW_LAUNCHED` at start, so the restarted process runs `launch_reserved()` again and becomes a new launcher with a new token, as the update channel already does. Linux: confirmed, but it only delays the sweep | 5.5.1: the variables follow `ALBW_UPD_REQ_*`'s rules; `Restart` hidden while a job runs (`ExitProcess` kills the worker); `WAIT_ABANDONED` counts as acquired; every descriptor `O_CLOEXEC` |
| M3 | The `.lease` protocol races between resolving `active` and the sweep; a Windows folder rename fails while `.lease` is open; proposed fix: the root lock around resolution | Partial, high on Windows, for another reason: NTFS refuses to rename a folder while **any** handle inside it is open, the sweep's own probe included, so rev 2's Windows sweep could never retire a generation. The resolve-then-lease race was real but narrow. The proposed fix was wrong: a download holds the root lock for up to an hour | Per-generation leases and `.trash-*` replaced by one `.session` lock at the root: shared by every running game from before it reads `active`, exclusive (non-blocking) for the sweep; delete in place, marker first (section 4, 5.5.4 step 9); tests. This replaces the lease part of rev 2's F3 change |
| M4 | `FileDispositionInfoEx` POSIX semantics need a recent Windows 10 and NTFS; `CreateFileW` has no parent-relative open, so F2 isn't closed on Windows | Partial, medium. Microsoft Learn gives Windows 10 1709 for `FileDispositionInformationEx`; the port supports all of Windows 10, and the root may be on exFAT. "Not closed" was overstated: held directory handles without `FILE_SHARE_DELETE` block renames of the folder and its ancestors (checked on NTFS) | 6.4: hold handles, classic `FileDispositionInfo`, clear read-only first, the residual risk stated; manual exFAT check (8.3) |
| M5 | The Windows game ELF does have zlib | Confirmed, low: the loader exports `compress2` / `compressBound` / `uncompress`. The conclusion stands: no streaming raw inflate or `crc32`, so `ALBW.exe` still extracts | Gap 3 and 5.5 reworded |
| M6 | Portable mode is missing from the managed root; `launch_reserved()` runs before `HOME` is set | Confirmed, medium: in portable mode the launcher would install where the game doesn't look | Section 4: the game's full order (`ALBW_DATA_DIR`, `albw-data`, `XDG_DATA_HOME`, `HOME`, `USERPROFILE`); launcher resolvers follow it; test |
| M7 | A bash `mkdir` lock and a C `flock` don't exclude each other; `curl` can't be cancelled; the sweep could wait up to an hour | Partial, medium: `albw-update.sh` uses `flock(1)` and falls back to `mkdir` only without it; the SPEC left the protocol, the cancel and the sweep's waiting open. "60 minutes" applied only to Windows; on Linux there was no bound at all | One `flock` protocol, no `mkdir` fallback (D15); curl as a background group stopped on cancel; Remove and the sweep never wait (5.5.1, 5.5.3, 5.5.4) |
| M8 | A Linux resume undercounts disk space; progress ignores `.range`; wget has no byte cap or `Content-Range` parsing | Partial, low: the undercount is one extra copy of the remainder (not "about 1.5x") | Disk need doubles the remainder on a Linux resume; progress counts `.range`; a ranged `200` is refused by `--max-filesize`; curl only (D15) |
| M9 | Zip folder matching contradicts `texpack.c`'s probe paths, and PNGs in subfolders never load | Partial, medium: `texpack.c` loads only `<folder>/tex1_*.png`, so rev 2's "two segments deep" rule installed files the game never reads. The folder rule was narrower than `texpack.c`, not contradictory | Pack folder found at any place `texpack.c` probes; only its direct files kept; flat generations (5.5.4 step 2, 6.3); tests |
| M10 | Over-engineered for a low-end port; trim Phase 1 | Partial. Cut: the text catalog parser, URLs in Phase 1, the GPU-memory and Deck probe, the I/O throttle, per-generation leases and `.trash-*`, `FileDispositionInfoEx`. Kept, each with a reason in 5.1: generations plus `active`, the session lock, handle-anchored deletion, the zip checks | 5.1 trim note; 5.3, 5.4, 5.6, D3 |
| M11 | Nits: albs licence; Ko-fi and Discord links; the loader's redundant `texture_pack off` read; the extractor's `fopen` and hard-coded cap | Licence: confirmed (`native/` GPL-3.0-or-later, `src/` and `tools/` GPL-2.0-or-later, per its README). Links: partial: Ko-fi is only on the portal, but the ALBW 4K page does link a Discord (another invite). Loader read: confirmed. Extractor: confirmed, and its cap also clamps the uncompressed budget | 2.2, 2.3, 7, D1, D13; 5.7 Off; gap 1, gap 2 and the extractor's new output mode (5.5) |
| — | Citations in 2.4 (`count_tex_files`, the probe list, the temp-file write, the launcher's presence) | Confirmed nits | 2.4 and section 4 reworded |

**Consistency pass on rev 3** (same family as the author, so not a review of record: a Claude
Opus 5.5 critic, read-only, checked rev 3 against the code and the rulings above). Applied: curl
`--max-time 3600` (M7's missing overall cap); the Windows folder handle's access rights, with
enumeration and delete through the held handle (M4); step 7's Windows rename closes every handle
inside staging and retries for scanners; the session lock's error rules (the game's shared
request waits, any lock error means no managed pack or no sweep, an unreadable `active` means
no sweep); the sweep only unmarks under its locks and a low-priority worker deletes the trees, so
a start doesn't wait for a tree delete; the Windows sweep wording (a Reset game *may* skip it,
who sweeps without a launcher); tests for each.
