# SPEC: Android Translation Import: Portuguese and Chinese Without a PC

| | |
|---|---|
| Status | **1.0 disposition (2026-12-20, [STATUS.md](../../STATUS.md#road-to-10)): PARKED until after 1.0.** Not implemented. DRAFT rev 1 (2026-12-18). Not reviewed. Recommendation (section 11): build it as its own PR **after** #152 merges, not as a #152 blocker. Decisions D1-D6 are open (section 10). #152 merged on 2026-12-19 (`090ecbd5`); this import is **not implemented** |
| Base | `pr152-own` @ `ccc12b90` (#152 + `origin/master` @ `d29988a7`, so #176 and #177 are in) |
| Related | [SPEC-texture-pack-manager.md](SPEC-texture-pack-manager.md) (atomic install, staging, disk-space rules), PR #152 (Android ARM64), #169 / #176 (translation packs and their hardening), #165 (the Chinese pack), README "Language" and "Texture packs", [AGENTS.md](../../AGENTS.md) |
| Decision owner | Sean |

All paths are relative to the repository root; links are written relative to this file. Line numbers were checked
against `ccc12b90` and drift: when they disagree, go by the named symbol. *(verified)* facts were re-read in this
checkout. Platform facts carry a confidence: **H** (developer.android.com or our own source), **M** (a single
measurement or a community source), **L** (inference).

**Guiding rule.** The fix is small and lives at the edge. It does not touch how #176 finds, checks or mounts a
translation; it only puts the player's files where #176 already looks, through the same checks.

## 1. Why

To play in Portuguese or Chinese on Android today, a player must put the fan translation in
`Android/data/io.github.spacestate1.albwnative/files/.local/share/albw-port/portuguese` (or `chinese`).

- On Android 11 and later the phone's own Files app can't open `Android/data` (H, 4.1). The only routes are a PC over
  USB (MTP) or `adb push`. #152 now documents both (README:324-332, commit `ccc12b90`) and names the folder in the menu
  (menu.c:869-875, commit `5ae835c9`), and android.c makes both folders at start-up (android.c:201-212, `f8e77452`).
- `.local` is a hidden folder. Some MTP clients hide it.
- When the app has no external files folder, `g_base` falls back to internal storage (android.c:167-169). There, no
  PC can reach the folder at all.
- The ROM (SDL file picker, copied once, android.c:102-160) and the texture pack (SAF folder picker,
  `TextureFolder.java`) both have in-app routes. Translations are the only add-on without one.

The users this is for are phone-only players. How many there are is unmeasured (section 11). The Chinese pack came
from a player (#165).

## 2. Research (2026-12-18)

### 2.1 What the game needs *(verified, H)*

`files_lang_root` (native/sdk/fs.c:836-881) looks in `$XDG_DATA_HOME/albw-port/<dir>`. On Android that is
`<g_base>/.local/share/albw-port/<dir>` (android.c:187-197). It tries four layouts, this ROM's release first, then
the other one (converted, `*convert`):

| Sub-path under `<dir>` | Typical source |
|---|---|
| `` (the folder itself holds `US_English` / `EU_English`) | a hand copy of a `romfs` folder's contents |
| `/romfs` | the Chinese zip (#165) |
| `/luma/titles/00040000000EC300/romfs` | the Portuguese download (Luma LayeredFS, USA title) |
| `/luma/titles/00040000000EC400/romfs` | a LayeredFS pack for the EU title |

A layout is used only when it has every file of `files_langs[].need[]` (fs.c:817-822) for that release, each a
non-empty regular file reached without links:

| Language | Required (after `US` or `EU`) |
|---|---|
| Portuguese | `_English/LanguageBoot.szs` |
| Chinese | `_English/LanguageBoot.szs`, `/RegionBoot.szs` (its font) |

The walk (`vrom_walk_locked`, fs.c:716-808) mounts only host files whose path matches an entry in the ROM's own
RomFS. Anything else in the folder is ignored. Every file is opened with `lstat` + `O_NOFOLLOW` + an
`st_dev`/`st_ino` match (`vrom_try_override_file`, fs.c:512-591). Region `.szs` files are fully decoded and SARC-checked
(`check_file` / `convert_file`).

### 2.2 The packs

- **Chinese** (#165, `romfs.zip`, measured 2026-12-18; M): 2,825,241 bytes zipped, 33 entries, 4,328,440 bytes
  unpacked. Layout `romfs/Archive/Lyt_Menu.arc`, `romfs/EU/RegionBoot.szs` (2.1 MB),
  `romfs/EU_English/*.szs` (29 files). ASCII names, no UTF-8 flag.
- **Portuguese** (JumpManClub Brasil v1.0; L): "Format: LayeredFS, Region: USA", per the group's page and the João13
  mirror. The archive format (zip, rar or 7z) and its size were not checked. Text and graphics archives of this kind
  are typically tens of MB at most.

Both are small. Storage and copy time are not real constraints (5.6).

### 2.3 Why the files have to be copied *(verified, H)*

The texture pack is read **in place** through SAF: Java opens each PNG and hands a detached fd to native code
(`TextureFolder.open`, android.c:28-52). The translation can't work that way:

1. `vrom_read` reopens the host file **by path** for every read during play (fs.c:1045-1100, `open(ext->path,
   O_NOFOLLOW)`). A content URI has no path.
2. `/proc/self/fd/<n>` is a symlink. #176 refuses it on purpose (`lstat` sees `S_IFLNK`; `O_NOFOLLOW` fails).
3. Raw paths to shared storage on Android 11+ give access to **media files** only, and only with a permission
   (H, 4.1). `.szs` and `.arc` files are not media.
4. "All files access" (`MANAGE_EXTERNAL_STORAGE`) would grant paths, but it is a special access meant for file
   managers. It is heavy for this, and it would affect a Google Play listing (H, 4.1).

A SAF-backed reader inside fs.c would mean a second I/O path through the hardened walk, the fingerprint read and
`vrom_read`. That re-opens #176's review surface for a 4 MB pack. **Copy into app storage**, then let #176 read real
files exactly as on desktop.

### 2.4 What the repo has *(verified, H)*

- `TextureFolder.java`: an `AlertDialog` ("Choose folder" / "Use default" / "Cancel"), then
  `ACTION_OPEN_DOCUMENT_TREE`, then a worker thread that walks the tree through `DocumentsContract` and descends only
  through known names (depth 4), with a generation counter so a late result can't overwrite a newer choice. Toasts
  report the result.
- `ALBWActivity.onActivityResult` routes on `TextureFolder.REQUEST` (ALBWActivity.java:29-37).
- Native → Java calls: `texture_call` (android.c:28-49), `CallIntMethod` on the activity. Java → native:
  `RegisterNatives` (screen2.c:57-66).
- Menu: `MI_TEXTURE_FOLDER` in Display, Android only (menu.c:1140-1143, 1462-1464, 1619-1625).
- The copy-then-rename pattern: `copy_rom` writes `rom.3ds.part`, then `rename` (android.c:117-137).
- Recursive delete that doesn't follow links: `rm_entry` + `nftw(FTW_DEPTH | FTW_PHYS)` (fs.c:1377-1390).
- Build: `javac -source 1.8`, `d8 --min-api 24` (build_apk.sh:78-80). minSdk 24, targetSdk 34 (AndroidManifest.xml).
  No AndroidX and no Gradle, so no `DocumentFile`: raw `DocumentsContract`, as `TextureFolder` does.
- Both ABIs ship the same `classes.dex`. armv7 links `native/platform/android.c` through `tools/link.sh:175`; arm64
  lists platform files by name in `tools/arm64/link.py:74-78` and globs `native/sdk/*.c`.

## 3. Goals and non-goals

Goals:

1. A phone-only player installs the Portuguese or Chinese pack from the menu, from a folder the phone's Files app can
   see (for example `Download/<extracted folder>`).
2. Any layout `files_lang_root` accepts is accepted, plus one wrapper folder and the in-between Luma folders
   (`luma`, `luma/titles`, `luma/titles/<id>`), so the player can pick any of the obvious folders.
3. **The checks are #176's own.** The required-file rule runs in C on the copied files, with the same `lstat` rules
   the game uses at start-up. Nothing is duplicated in Java.
4. **Never a half pack.** Copy to a staging folder; the live folder changes only by `rename`, and only at start-up,
   before the RomFS is mounted.
5. Replace and remove from the menu.
6. `adb push` / USB keep working, and an imported pack can still be replaced by hand.

Non-goals:

- **Reading the pack in place through SAF** (2.3).
- **Swapping a pack while the game runs.** `vrom_read` reopens files by path, so a mounted pack must not change under
  it (README:336-337). Every change takes effect at the next start, which is needed anyway to change language.
- **Downloading** the packs. We have no permission to redistribute them (#169).
- **Detecting which language a folder holds.** The player says which.
- **rar / 7z.** The phone's Files app or another app extracts them; the player then picks the folder.
- **A general importer for save sets.** Possible later on the same code (section 9).

## 4. Platform facts

### 4.1 Storage Access Framework and scoped storage (all H, developer.android.com)

- `ACTION_OPEN_DOCUMENT_TREE` is "available on Android 5.0 (API level 21) and higher" and needs no permission: "this
  mechanism doesn't require any system permissions"
  ([Access documents and other files](https://developer.android.com/training/data-storage/shared/documents-files)).
- On Android 11+ (target 30+), `ACTION_OPEN_DOCUMENT_TREE` can't grant "the root directory of the internal storage
  volume", the root of a reliable SD card, or "the `Download` directory". Subfolders of `Download` are allowed.
  Neither `ACTION_OPEN_DOCUMENT` nor `ACTION_OPEN_DOCUMENT_TREE` can select files under `Android/data/` or
  `Android/obb/` (same page;
  [Android 11 storage changes](https://developer.android.com/about/versions/11/privacy/storage)).
  Our targetSdk is 34, so all of this applies.
- "If you iterate through a large number of files within the directory that's accessed using
  `ACTION_OPEN_DOCUMENT_TREE`, your app's performance might be reduced" (documents-files). The packs have 33 to a few
  hundred files.
- A grant from the picker lasts "until the user's device restarts" unless the app calls `takePersistableUriPermission`.
  An import reads once, so it **takes no persistable grant** (unlike `TextureFolder`).
- Virtual documents (cloud providers) can't be opened as streams. Check `Document.FLAG_VIRTUAL_DOCUMENT` and refuse
  them (documents-files, "Open a virtual file").
- App-specific external storage needs no permission from API 19. Its files are removed on uninstall. On Android 11+
  "apps can no longer access files in any other app's dedicated, app-specific directory within external storage"
  ([App-specific storage](https://developer.android.com/training/data-storage/app-specific);
  [Android 11 storage changes](https://developer.android.com/about/versions/11/privacy/storage)).
- Free space: `StorageManager.getAllocatableBytes(getUuidForPath(dir))` (API 26+), else `StatFs` (app-specific).
  The docs also allow simply catching the `IOException` from a write.
- Raw paths on shared storage (Android 11+) work through the `File` API and `fopen()` for **media** files
  ([Media](https://developer.android.com/training/data-storage/shared/media#direct-file-paths)). Non-media documents
  go through SAF. "All files access" is a special permission that "can affect your ability to publish and update your
  app on Google Play" (Android 11 storage changes).

### 4.2 Not verified (L; device checks in 8.3)

- Whether `/storage/emulated/0` is case-insensitive on every target device. It doesn't matter here: the import
  checks names in C on the copied files, exactly as the game will look them up.
- Whether MTP shows `Android/data/.../.local` on a given phone (the reason for this SPEC).
- File modes in app-specific storage: whether adb can still replace files the app created (umask 077 plus the FUSE
  mount). android.c gives the folder 02775; files may need it too (8.3 check 6).

## 5. Design

### 5.1 Phases

- **Phase 0 (done in #152):** folders made at start-up, the Android path in the menu help, README steps for USB and
  adb (`f8e77452`, `5ae835c9`, `ccc12b90`).
- **Phase 1 (this SPEC):** folder import, replace, remove.
- **Phase 2 (D2, optional):** import from a `.zip` file (`ACTION_OPEN_DOCUMENT`, `java.util.zip`), to skip the
  extraction step for the Chinese pack.

### 5.2 UX

A new row on Android only, in **File** right after **Game language**: `Translation files` → value `Add or remove`.
Its help text: `Copy the Portuguese or Chinese files into the game from a folder on this phone. Restart to apply.`

Pressing it opens a Java `AlertDialog` (as `TextureFolder.choose`), title `Translation files`:

```
Portuguese: installed (USA files, 41 files)        <- or "not installed"
Chinese: not installed

[ Add Portuguese… ]  [ Add Chinese… ]  [ Remove… ]  [ Cancel ]
```

`Remove…` lists only the installed ones. Plain `setItems` rows keep it within an `AlertDialog` on small phones.

`Add X…` shows a one-line hint first: `Choose the folder you extracted: the one with "romfs" or "luma" in it, or the
romfs folder itself.` Then `ACTION_OPEN_DOCUMENT_TREE`.

Messages (Toasts, `LENGTH_LONG`, as `TextureFolder`):

| Case | Text |
|---|---|
| copying (more than 1 s) | `Copying the Portuguese files…` |
| success, language already Portuguese | `Portuguese files ready. Restart to use them.` |
| success, another language | `Portuguese files ready. Choose Portuguese in Game language, then restart.` |
| required file missing | `Not the Portuguese files: US_English/LanguageBoot.szs is missing or empty.` (the C reason) |
| too big or too many files | `That folder is too big for a translation (over 256 MB). Choose the extracted pack folder.` |
| no space | `Not enough space: needs 12 MB, 3 MB free.` |
| cloud or unreadable file | `Cannot read <name>. Copy the pack to this phone first.` |
| removed | `Portuguese files will be removed when the game restarts.` |

The menu also shows the last result through `menu_set_note`, so a player who missed the Toast still sees it.
**Restart** stays where it is today: the Game language row's armed Restart, or File > Reset game.

The `MI_LANG` help on Android (menu.c:869-875) changes to:
`Needs the translation files: File > Translation files, or copy them over USB (see README). Restart to apply.`

### 5.3 Folder layout

All under `A = $XDG_DATA_HOME/albw-port` (Android: `<g_base>/.local/share/albw-port`), on one filesystem:

| Path | Meaning |
|---|---|
| `A/<lang>/` | the live pack (as today). The game reads it. |
| `A/.import-<lang>-<n>/` | a copy in progress, from Java. Never read by the game. |
| `A/.ready-<lang>/` | a checked pack root, waiting for the next start |
| `A/.old-<lang>/` | the previous live pack, being deleted |
| `A/.remove-<lang>` | an empty marker: delete the live pack at the next start |

`<lang>` is `portuguese` or `chinese` (`files_langs[].dir`). Names starting with `.` never match a `files_langs`
folder, and nothing else enumerates `albw-port/`.

### 5.4 Import: copy (Java)

`TranslationImport.java`, next to `TextureFolder.java`, with the same structure: one worker thread at a time, and a
generation counter.

1. Native calls `albwImportTranslation(int lang, String dataDir)` through `texture_call`'s pattern. `dataDir` is `A`
   from native (Java can't see the native `setenv`; `System.getenv` is cached at VM start). It shows the dialog.
2. On `onActivityResult` (new `REQUEST`, routed in `ALBWActivity`), on a worker thread:
   1. **Pre-scan** the picked tree through `DocumentsContract` (no file reads). It follows directories only, to depth
      8, and stops at **4096 entries** or **256 MiB** (D3). It refuses virtual documents and names that are empty,
      `.`, `..`, or contain `/` or NUL. It sums `COLUMN_SIZE`; a null size counts as unknown, and the copy enforces
      the cap instead.
   2. **Space:** needs `sum + 16 MiB`. The old pack stays on disk until the next start, so its space isn't counted
      as free.
   3. **Copy** into a fresh `A/.import-<lang>-<n>/` (`mkdir`; `n` avoids existing names). Each file is created with
      `FileOutputStream` on a new name (`File.createNewFile` first, failing if it exists) and copied through a 1 MiB
      buffer from `openInputStream`, with a byte count. The copy stops if the running total passes the cap or the
      provider returns more bytes than `COLUMN_SIZE`. Each file is `getFD().sync()`'d. Names are kept as the provider
      gives them (case included).
   4. On any error: delete the staging folder (Java `File` walk without following links; there are none, since we
      made it) and report the error.
3. Java sets its status to `COPIED` with the staging path. It never decides whether the files are a valid pack.

### 5.5 Import: check and stage (C, game thread)

While an import is running, the menu polls `albwImportStatus()` once a frame (one JNI call; none when idle). On
`COPIED`, the game thread calls the new `albw_lang_import_stage(lang, staging, usa, why, whylen)`:

1. **Find the root** with #176's own rule. `files_lang_root` is split into a pure
   `files_lang_find(lang, base, usa, root, cap, *convert)` that takes the base folder and release instead of reading
   `XDG_DATA_HOME`, `albw_files_lang` and `rom.usa`. `files_lang_root` calls it unchanged, so the start-up behaviour
   and its tests stay as they are. The import tries `files_lang_find` on these bases, in order:
   - `staging` (picked: `romfs`, the pack root, `luma/titles/<id>` via `/romfs`, or the download root via `/romfs` or
     `/luma/...`);
   - `staging/titles/<id>/romfs` and `staging/<id>/romfs` for both title ids, matched case-insensitively with
     `readdir` (picked: `luma` or `luma/titles`);
   - when `staging` holds exactly one folder and nothing else: that folder as a new base, once (a wrapper such as
     `ALBW PT-BR v1.0/`).
2. On failure, the reason is `files_lang_find`'s (for example `US_English/LanguageBoot.szs is missing, empty or a
   link`) and the staging folder is deleted (`nftw` + `FTW_PHYS`, as fs.c:1386).
3. On success: `rename(root, A/.ready-<lang>)` (if a `.ready-<lang>` is already there from an earlier import this
   session, delete it first), `fsync` `A`, then delete what is left of the staging folder. Remove any
   `A/.remove-<lang>` marker. Report success and which release the files are for (`*convert` tells whether they are
   the other release's).
4. This runs on the game thread while the menu is open (the game is paused). 4 MB of `lstat` is instant. The full
   Yaz0/SARC check still happens at the next start in `check_file`, as for any hand copy, so the import adds no
   second decoder pass.

### 5.6 Apply at start-up (C)

`albw_lang_import_apply(A)` runs in `albw_android_setup` after the `shared[]` folders are made (android.c:212), so
before the RomFS is mounted. It is plain POSIX and lives in `native/sdk/` (globbed by both link scripts). For each
`<lang>`:

1. `.remove-<lang>` exists → `rename(<lang>, .old-<lang>)`, `mkdir(<lang>, 02775)`, `unlink` the marker.
2. `.ready-<lang>` exists → if `<lang>` exists, `rename(<lang>, .old-<lang>)`; then `rename(.ready-<lang>, <lang>)`,
   `chmod 02775`, `fsync(A)`.
3. `.old-<lang>` exists → delete it (`nftw`, `FTW_PHYS`).
4. Any `.import-<lang>-*` → delete it (a copy cut short by a crash or kill).

**Crash safety.** Each step is a single `rename` or an idempotent delete. Cut anywhere, the next start finishes the
job:

| State at the next start | Result |
|---|---|
| `.ready` + `<lang>` | step 2 swaps them |
| `.ready`, no `<lang>` (cut between the two renames) | step 2 renames `.ready` into place |
| `.old` + `<lang>` | step 3 deletes `.old` |
| `.import-*` | step 4 deletes it; the live pack was never touched |

If any rename fails (EXDEV can't happen, since everything is in `A`; EACCES or EIO might), the step logs
`translation import: ...` and leaves the files as they are. The game then mounts whatever `<lang>` holds, as today.

**Why not swap at once when the language isn't mounted?** It would save nothing: using the files needs a restart
anyway. One path is easier to test.

### 5.7 Replace and remove

- **Replace** = import again. Step 2 of 5.6 moves the old one out. The player's hand-copied `<lang>` (adb) is
  replaced too, after the dialog says so: `This replaces the Portuguese files already there.` (shown only when
  `<lang>` has files).
- **Remove** writes `.remove-<lang>`. The running game, which may have the files mounted, keeps reading them until
  it exits.
- **Uninstalling the app** removes everything (H, 4.1). The README already says the folder is the app's.

### 5.8 Save states

The FRTF fingerprint (`vrom_files_mix`, fs.c:502-508) hashes each mounted file's path **relative to the root**, its
size and its contents. The import renames the found root to `<lang>/`, so the relative paths are the same as in a
`luma/.../romfs` hand copy. Byte-identical files give the same fingerprint, so states made with an adb copy load after
importing the same pack, and the other way round. Files the walk doesn't mount (extras in the folder) aren't hashed.

A different version of a pack correctly refuses older states, with #176's message `the Portuguese translation files
changed since this state was saved` (fs.c:2468-2471). The import changes nothing here. Its success Toast doesn't
mention it; the README line about save states already covers it.

### 5.9 armv7 and arm64

- Java is shared (one dex). The C code is plain POSIX plus `jni.h`, with no pointer-size assumptions. Paths use
  `PATH_MAX` as fs.c does.
- `native/sdk/lang_import.c` is picked up by the arm64 glob (`tools/arm64/link.py:76-77`) and by the armv7/desktop
  sdk build. Gate: both APKs link, and `nm` shows `albw_lang_import_apply` in both `libmain.so` files.
- The import works the same on both. **The Portuguese pack on arm64 still depends on USA→EU conversion (or a USA ROM),
  which is untested on arm64** (earlier investigation). The import doesn't change that, but the success Toast for a
  release mismatch should not promise more than the game does.

### 5.10 Desktop

Nothing changes. `files_lang_find` is also used by `files_lang_root` on desktop, with identical results (8.1 test
2). The menu row and Java exist only under `ALBW_ANDROID`.

## 6. Security

- Input is the player's own folder, read through SAF. The threats are malformed names, huge trees and links.
- **Names:** refused as in 5.4.2.1. Java builds paths with `new File(parent, name)` from components only, and checks
  `getCanonicalPath()` stays under the staging folder.
- **Size:** 4096 files, 256 MiB, depth 8, enforced during the copy as well as the pre-scan.
- **Links:** SAF has none. The C check runs on our own copy with `lstat`, and the walk refuses links anyway.
- **Content:** the game's existing checks (#176: required files, Yaz0 bounds, SARC checks, the fingerprint) run at
  the next start, as for a hand copy. No new parser.
- No new permission in the manifest, and no persistable grant.

## 7. Cost

| Part | Size (estimate) |
|---|---|
| `TranslationImport.java` (dialog, pre-scan, copy, status) | ~220 lines |
| `ALBWActivity` routing and accessors | ~15 lines |
| `native/sdk/lang_import.c` (`stage`, `apply`) + `files_lang_find` split in fs.c | ~200 lines |
| android.c JNI glue, menu row, help text, poll | ~60 lines |
| host tests (8.1) | ~300 lines |
| README (Language: one paragraph; the adb text stays) | ~8 lines |

About 1.5 to 2 days including a cross-family review and the device pass. Ongoing cost: one more Android-only menu
row and Java class to keep working. No new dependency.

## 8. Test plan

### 8.1 Host, red-first (`tools/run_host_tests.sh`, both arches)

New `native/sdk/test/lang_import_test.c`, on the `files_lang_test.c` harness (a made-up RomFS, a scratch folder):

1. **Root finding**, each made in staging, both languages: the pack root (`US_English` at the top); `romfs/`;
   `luma/titles/00040000000EC300/romfs`; `luma/titles/00040000000EC400/romfs`; `titles/<id>/romfs` (picked `luma`);
   `<id>/romfs` (picked `titles`); a lower-case title id; one wrapper folder over each. All found, with the expected
   `*convert` for both `usa` values.
2. **The split doesn't change start-up:** `files_lang_root` gives the same root, `*convert` and reason as before for
   every `files_lang_test` case (that test runs unchanged and must stay green).
3. **Refusals:** Chinese without `EU/RegionBoot.szs`; an empty `LanguageBoot.szs`; `US_English` as a symlink; two
   wrapper levels; a wrapper next to a stray file. Each gives `files_lang_find`'s reason, and the staging folder is
   gone.
4. **Both releases present:** this ROM's release wins, as at start-up.
5. **Apply state machine:** every row of the 5.6 crash table, plus `.remove` alone, `.remove` + `.ready` (the import
   wins: stage deletes the marker), and an unwritable `A` (the files are left alone, a log line, no crash).
6. **Fingerprint unchanged:** mount a `luma/.../romfs` hand copy and the imported `<lang>/` of the same bytes. The
   `vrom.files` values are equal. Changing one byte makes them differ.
7. **`android_dirs_test`** stays green: `<lang>` is 02775 after an apply.

`ui_menu_check.py`: the new row is present on Android only and has help text. The `MI_LANG` help fits the compact
portrait card (the same measurement as `5ae835c9`).

Java: no host JVM test harness exists. Keep the Java logic dumb (pre-scan caps, copy, status), and test the limits on
the device (8.3). D5 asks whether to add a plain-`javac` host test for the name and cap rules.

### 8.2 Builds (WSL, `ALBW_JOBS=6`, `setsid -f`)

`tools/run_host_tests.sh`; `./build.sh` (desktop unaffected; never_blocks and stubs checks as in GATES.md);
`windows/build_windows.sh`; armv7 `build_decomp --arch android` + `build_apk.sh`; arm64 `build_decomp --arch
android-arm64` + `ALBW_ANDROID_ABI=arm64-v8a build_apk.sh`. Both APKs: `nm -D` / `nm` shows the new symbols, and
`classes.dex` has `TranslationImport`.

### 8.3 Device (both APKs; a phone with Android 11+, and one with Android 7-10 if available)

1. Chinese zip extracted by Files by Google into `Download/romfs`: pick `Download/romfs`, then the parent of `romfs`
   (a `Download` subfolder). Both import; restart; Chinese text and font. Picking `Download` itself is greyed out
   (H, 4.1): the hint must say to pick the extracted folder.
2. Portuguese: pick `luma`, `luma/titles`, the title-id folder and `romfs`. All import. With a USA ROM, Portuguese
   text after restart. With the EU ROM (conversion), note the result on each ABI.
3. Wrong folder (`DCIM`, or the Portuguese files under Add Chinese): the right refusal, nothing left in `albw-port`
   (check with adb), and the live pack untouched.
4. Kill the app during a copy (adb `am force-stop`): the next start deletes `.import-*`, and the live pack is intact.
5. Replace while Portuguese is mounted: play on; the old files are still used until restart, with no read errors in
   the log; after restart, the new files. Remove: the same, then English and an empty folder.
6. adb after an import: `adb push` over the imported folder works (file modes, 4.2).
7. Save states: a state made with the adb copy loads after importing the same pack; a state from a different pack
   version is refused with #176's message.
8. Google Drive as the picked provider: a virtual or not-downloaded file gives the "copy the pack to this phone
   first" message.

## 9. Risks

| Risk | Likelihood | Mitigation |
|---|---|---|
| Players pick `Download` itself, which Android 11+ refuses | High | the hint text; README says "the extracted folder" |
| The Portuguese download is rar/7z; Files by Google can't extract it | Medium (format unchecked, L) | README: extract with any app first; D2 zip import doesn't help rar |
| `files_lang_root` refactor changes start-up results | Low | 8.1 test 2 keeps `files_lang_test` unchanged and green |
| Forgetting the arm64 link list | Low (`native/sdk` is globbed) | 8.2 `nm` check on both APKs |
| A copy into `A` fills internal storage | Low (packs are MBs) | the space check and caps |
| Java ↔ C status poll races (two imports at once) | Low | one import at a time; generation counter as `TextureFolder`; the dialog is refused while one runs |
| Scope creep into a general add-on manager | Medium | non-goals; save sets only as a later, separate PR |

## 10. Decisions for Sean

- **D1. Ship timing.** (a) Separate PR after #152 merges, *recommended*; (b) inside #152. #152 is already large,
  co-owned and needs device passes; this would widen its review range and its device checklist.
- **D2. Zip import (Phase 2).** (a) Not now, *recommended*: the folder picker covers zip after one extract step, and
  rar/7z anyway; (b) also accept a `.zip` file (`ACTION_OPEN_DOCUMENT`, `java.util.zip.ZipInputStream`, entry-name
  and size rules as 6, about +120 lines).
- **D3. Caps.** 4096 files / 256 MiB / depth 8, *recommended* (the Chinese pack is 33 files / 4 MB; Portuguese
  unmeasured). Revisit once the Portuguese download is measured.
- **D4. Menu placement.** (a) Its own row under Game language, *recommended*; (b) an `Add files…` button on the
  armed Portuguese/Chinese choice (fewer rows, more state in the language row's armed UI, which #177 just reworked).
- **D5. Java host test.** (a) None; keep Java dumb and test it on the device, *recommended*; (b) add a
  `javac`-only test for the pre-scan rules (new test infrastructure for ~40 lines of logic).
- **D6. Do it at all.** See 11.

## 11. Is it worth doing?

**For:**
- It removes the only add-on that needs a PC on Android, for players who may have no PC.
- On devices where `g_base` falls back to internal storage, it is the only way in.
- It is small (7), reuses #176's checks and the `TextureFolder` / `copy_rom` patterns, and adds no permission or
  dependency.

**Against:**
- The Android build is experimental. #152's ARM64 port is owned as experimental and never blocks master. Demand for
  Portuguese or Chinese **on Android** is unmeasured: one Chinese request (#165, platform not stated), none from an Android player yet.
- Phase 0 already gives a working route (USB or adb, documented and named in the menu) at zero code cost.
- It adds an Android-only menu row, a Java class and a start-up step, all of which need a device to test. Device time
  is the scarce resource for #152 (the Pixel 8 Pro and Shield passes are still open).
- The Portuguese pack on arm64 rests on an untested conversion. Easier installs could bring reports we can't verify
  yet.

**Verdict:** worth doing, but not now and not in #152. Phase 0 is enough for #152 to merge. Build Phase 1 as a
follow-up PR when an Android player asks for it, or once #152's device passes are done and a device is on hand for
8.3. If the device pass keeps slipping, leave it: the README route works. Don't build Phase 2 (zip) unless players
report trouble extracting.

## 12. Review log

- rev 1 (2026-12-18): first draft, Claude Opus 5.5. Not yet reviewed. It needs a cross-family review (GPT) before
  implementation, per the repo's rules.
