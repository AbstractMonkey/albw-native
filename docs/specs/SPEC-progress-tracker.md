# SPEC: Progress Tracker and Save Inspector (Save Editing Later)

| | |
|---|---|
| Status | **1.0 disposition (2026-12-20, [STATUS.md](../../STATUS.md#road-to-10)): RETIRED.** Not built and not planned. Its read-only save decoder (`tools/save_inspect.py`, section 5.4) may later move into `tools/save_compare.py`, the save compare planned in [SPEC-route-gate.md](SPEC-route-gate.md). Earlier status: DRAFT rev 2 (2026-12-12): Gemini 4 Neon cross-family review applied (section 12). Waiting for Sean's decisions (section 9) |
| Base | `master` @ `e661675b` (v0.6.0); line numbers checked at `21d2ced6` |
| Related | [save-layout-notes.md](../research/save-layout-notes.md) (the facts this SPEC relies on), [AGENTS.md](../../AGENTS.md) sections 1–2 (weak symbols, save-state guardrails), PR #76 (save sets, atomic writes), [SPEC-update-flow.md](SPEC-update-flow.md) (house style) |
| Decision owner | Sean |

All paths are relative to the repository root. Line numbers may drift: when they disagree, go by
the named symbol.

## 1. Why

On 2026-12-12 Sean spent a session chasing a "missing" Maiamai.

- **What happened:** a game guide plus a web save inspector suggested the Maiamai was under the rock next to save state slot 6.
- **What was true:** both remaining Maiamai were somewhere else. The port was fine; the guide had been misread.
- **What it cost:** an hour of investigation, done by hand. The notes record the flag decode, the ROM placement and the warp-and-lift checks.

The port already has the save, the ROM and the live game state. It could answer three questions directly:

1. **Which collectibles does this file still miss?** (Maiamai, heart pieces, chests, weather vanes, fissures…)
2. **Where are they?** Area, and on request the position, without spoilers by default.
3. **Is this the game or the port?** If a check is missing, a debug action should take you there so you can see whether it spawns.

Save **editing** (fixing a file, setting up test saves) is a natural follow-on. It carries more risk, so it is a separate, later phase (section 6).

## 2. What exists today (audited at `e661675b`, lines at `21d2ced6`)

- **No progress UI.** The pause menu (`native/platform/menu.c`) has six sections: File, Display, Screens, Controls, Support, Advanced (`menu.c:109-111`, `ui_layout.h:18-24`). Warp and spawn debug rows sit at the end of Advanced (`menu.c:1362-1363`).
- **The right-hand inspector card** (`menu.c:2488-2500`) shows a save-state preview or the live preview. **It exists only in some layouts** (`native/platform/ui_layout.c`):
  - DESKTOP: always (`ui_layout.c:389`).
  - HANDHELD: only when the middle area is at least 620 dp wide and the viewport is not short (`ui_layout.c:411-417`).
  - COMPACT (phones, small windows): never (`ui_layout.c:419-453`); at most a 72 dp detail card.
- **The menu runs on the main game thread inside `plat_end_frame`** (`platform.c:3456`), after `albw_sched_block_begin()` (`platform.c:3438`) has released the app core.
  - `menu_run` loops until the menu closes (`menu.c:2622-2645`). So the main thread, and with it the game frame, is paused while the menu is open.
  - **But the game is not frozen.** With the app core released, other game threads can run, and core-1 threads run in parallel anyway (`native/sdk/os.md`). A course load, for example, copies table flags into the live course object (`func_004AC000` → `func_001BAD4C` → `func_001BBF3C`), probably on the prepare thread *(inferred)*. `perf_present_snap()` (`platform.c:3437`) reads the area *before* `albw_sched_block_begin()` for exactly this reason (`perf.c:189-192`).
  - **Writing** live game memory from the menu is not safe. Two existing patterns queue the work instead: the request queue and `dbg_tick()` (`debugtools.c:85-123`, called from `platform.c:2854`), and the save-state request at the top of `plat_end_frame`.
- **Guest pointer checks:** `dbg_guest_ptr()` (`native/runtime/debug_spawn.c:28-43`) is `static`. `native/platform/perf.c:84-100` already had to copy it. `albw_debug_player_pos()` (`debug_spawn.c:45-52`) reads the player-data root `data_0070FB60`, the same root as the save object `PD->m10`.
- **Save files** are `<ALBW_SAVE_DIR>/savedata/Save_{0,1,2}.bin` and `SaveCommon.bin` (`native/sdk/fs.c`). The game writes them in place.
  - Save sets (`menu.c:339-449`) are the only port code that edits these files. When the chosen set differs from the current files, they back up to `save-backup/<time>/` (`menu.c:424-430`), copy files with plain `copy_file` (no fsync, no rename), then call `plat_restart()`.
  - Durable temp + fsync + rename writes exist for configs and save states (`qol_fsync_file`, `qol.h:165`).
  - A zlib CRC-32 exists as `static qol_crc32` (`qol.c:756`).
- **RomFS, SARC and Yaz0 readers exist at runtime** (`native/assets/romfs.h`, `sarc.h`, `yaz0.h`). Every caller opens the ROM first with `romfs_open(albw_rom_path())` (`native/runtime/savestate.c:592-593`, `neighbour_terrain.c:171`).
  - There is **no BYAML reader** and **no MSBT (message) reader**. The game's own LibMessageStudio exists only as game code (`native/refs/lms.md`).
  - The stage BYAMLs (`World/Byaml/*_stage.byaml`) are loose, uncompressed, little-endian BYAML v1: 330 files, 5.8 MB.
  - New `native/assets/*.c` files are not picked up automatically: they are listed in `tools/link.sh`, `tools/link64.sh` and `tools/matched_abi.py`. `native/platform` builds `platform.c`, the `.c` files it `#include`s, and a few files named in `PLATFORM_SRC` (`tools/link.sh`), so a new file must be `#include`d or listed there.
- **Language:** the game's language comes from `cfg_language()` in `native/sdk/services.c`, which is `static`.
- **Tools:** `tools/item_save.py` writes test saves and fixes the block-1 CRC, which is all its edits need (notes, section 1). `tools/extract_code.py` extracts the game's `code.bin` from a decrypted ROM, and `tools/event_catalog.py` reads its RomFS.
- **Outside the repo** (section 8 covers what may be reused):
  - the albw.vitalya.me web inspector, with 452 checks derived from GPL-2.0 randomizer data;
  - the Brionjv editor (MIT): fixed bytes only, block-1 CRC only;
  - z17-randomizer (GPL-2.0).

## 3. Facts the design relies on

All are in [save-layout-notes.md](../research/save-layout-notes.md) with their decomp or ROM sources.

- **Save layout:** `Save_N.bin` is 0x1604 bytes in three CRC-32 blocks (CRCs at `0xDFC`, `0x13FC`, `0x15FC`).
  - Event flags are at `0x40` (1024 bits). Course flags are at `0x560 + course*0x40` (32 entries). Bytes `0x00..0x1F` are course-local, `0x20..0x2F` are shared flags 0x100+. Courses 0, 2, 4 and 0x16 keep their shared flags in entry 0; courses 1, 3, 5 and 0x17..0x1A in entry 1; dungeons keep their own.
  - All of these, the items and the Maiamai counters are in block 1.
  - Maiamai found / on hand are at `0x190` / `0x191`.
  - Byte `0x1600` (outside every CRC) is 1 on a slot that was never started **in memory**. On disk it is 1 in every file read so far, played slots included (open question 8): it can't mark an empty slot.
- **Every placed collectible carries its flag in the ROM** as a (scope, number) pair: scope 3 is a course flag of the stage's course, scope 4 an event flag. Derived from the ROM and checked against an external oracle:

  | Category | Scope | ROM count | Matches oracle |
  |---|---|---|---|
  | Maiamai | course (shared) | 100 | 100 |
  | Weather vanes | event | 22 | 22 |
  | Fissures | event | 55 | 54 |
  | Heart containers | course | 10 | 10 |
  | Heart pieces (placed) | event | 20 | 20 of 28 |
  | Chests (+ appearing keys) | course (3 chests use scope 0, 2 or 4) | 177 | — |

  Script prizes (8 heart pieces, minigames, story, NPC gifts) have no placed object.
- **Event-flag ids are remapped** to saved bits by `ro_0069BC52` (`func_00120B44`): a permutation of 0..1016 in the game's `code.bin`, identity only for ids 0..6, 38..40 and 741..1016. **Not every catalogue flag is above 741:** one counted fissure (FieldLight1 UNQ 34) uses id 390, which is saved as bit 353. So every event flag goes through the table, always. Course flags (scope 3) are not remapped.
- **Not all live state is in the file.** While Link is in a course, that course's flags live in the course object (`+0x11C` local, `+0x15C` shared). They are copied into the table only when the course is left or the game saves (`func_001BC07C`).
- **Live roots** (from the decomp; to be confirmed once live with a route `log` step, 10.2):
  - event flags: `*data_0070B728 + 0x48`, 1024 bits (`func_00584A80`; `func_004C3BB8` copies them to file `0x40`);
  - course table: `*data_00711DE8 + 0x18 + c*0x40` (`func_001BC07C`; `func_004C3BB8` copies 0x800 bytes to file `0x560`);
  - current course object: `*(*data_0070C8E0 + 0x40)` (`func_004AC000` passes it to `func_001BAD4C`; `func_0052A05C` reads its `+0x11C`). `native/GLOBALS.md` names `data_0070C8E0` only as the collision-grid owner; it is the same object;
  - the three slot images at the title: `*data_00711DE8 + 0x9CC + slot*0x1604` (`native/route/ROUTE.md`, TaskFileSelect).

## 4. Goals and non-goals

**Goals**

- G1 **Live progress.** Totals per category, current whenever the menu is opened, with no in-game save needed.
- G2 **No spoilers by default.** Counts first. The list of missing checks, their areas and positions appear one opt-in level deeper.
- G3 **Clean data.** The check catalogue is built from the user's own ROM at first use. No list taken from GPL or unlicensed sources ships in this MIT repo (section 8).
- G4 **Help with port-or-game questions.** Under Advanced, "Go to" a missing check: a debug-only, two-phase scene change then placement, with a warning (5.3).
- G5 **A host tool** that decodes a save file the same way. It doubles as the test oracle.

**Non-goals (for now)**

- Editing live memory.
- Randomizer or Archipelago integration.
- A PopTracker/UAT feed (section 9, Q6).
- Item and quest-log tracking beyond what is already in the save (items are already on the game's own screens).
- Checks given by scripts, until Q3 is decided.

## 5. Design

### 5.1 Check catalogue (`native/platform/progress_catalog.c`, new)

- **At first use** (the first time the panel opens, not at boot, to keep start-up time), it reads every `World/Byaml/*_stage.byaml` through `romfs_read`, after `romfs_open(albw_rom_path())`. It uses a minimal BYAML v1 reader (`native/assets/byaml.c`, new, about 200 lines, read-only, bounds-checked).
  - **Cost:** this runs on the main thread while the game is paused in the menu. Target: under 150 ms on a Steam Deck, under 200 KB, cached for the session. The panel draws `Building…` for the first frame so the menu never looks frozen. If a low-end measurement misses the target, the build moves to a worker thread with the same API.
- **Build wiring:** `byaml.c` (and `msbt.c`, if Q8 keeps region names in v1) are added to `tools/link.sh`, `tools/link64.sh` and `tools/matched_abi.py`. `progress_catalog.c` and `progress.c` are `#include`d from `platform.c`, like `debugtools.c`.
- **It keeps objects whose stage-object ID is in a small rule table**, the only hand-written data:

  | Category | ID | Flag |
  |---|---|---|
  | Maiamai | 308 | course flag `0x100 + ARG[0]`, shared entry of the stage's world |
  | Small chest | 35 | scope `ARG[5]`, flag `ARG[7]` |
  | Big chest | 34 | scope `ARG[5]`, flag `ARG[7]` |
  | Appearing key | 36 | scope `ARG[5]`, flag `ARG[7]` |
  | Heart piece | 99 | scope `ARG[5]`, flag `ARG[7]` |
  | Heart container | 50 | scope `ARG[5]`, flag `ARG[7]` |
  | Weather vane | 165, 464 | scope `ARG[4]`, flag `ARG[6]` |
  | Fissure | 8 with `ARG[4]==4` | scope `ARG[4]`, flag `ARG[6]` |

  - The flags are facts, written down from our own ROM analysis.
  - **Scope 4 (event) flags are always mapped through `ro_0069BC52`** before they are tested. `progress.c` reads the table as game data (`extern const uint16_t ro_0069BC52[]`), the same way game code does; no game function is called. Scope 3 (course) flags are used as they are.
  - Chests whose scope is not 3 or 4 are left out and logged. Chests in minigame courses (`Attraction*`) are left out, because they reset by design.
- **Each entry keeps:** category, course, scene, UNQ, world position (stage-local `SRT` plus the course `SET` offset), the flag (scope, course, number), and for chests the item code `ARG[0]`.
- **Region label:** v1 shows course-and-scene names ("FieldLight4") unless Q8 chooses ROM area names. Those need three things the port doesn't have yet:
  - a minimal MSBT reader (`LBL1` + `TXT2`, UTF-16, read-only), about 150 lines;
  - the game's language: `cfg_language()` (`native/sdk/services.c`) exposed under a non-`func_` name, so the matching `EU_<Language>` archive is read;
  - the mapping from a course and scene to its `loc_name_*` label, which is still unknown (10.6).

  No Nintendo text is committed.

### 5.2 Progress snapshot (`native/platform/progress.c`, new)

- **Where `progress_read(&snap)` reads from:**
  - **In game:** the live data, from the roots in section 3. Event flags come from the flag manager's array. Course flags come from the course table, overlaid with the current course object's live bytes. Maiamai counters come from `PD->m10+0x508/0x509`. Every guest pointer goes through one checker: `dbg_guest_ptr` is exported from `debug_spawn.c` as `albw_guest_ptr`, with a weak default in `platform.c` (AGENTS.md section 1), and `perf.c`'s copy can then use it.
  - **At the title or file select:** a slot picker (File 1/2/3). It defaults to the last file played, or the first valid one. A slot is shown as `empty` when `Save_N.bin` is missing or its byte `0x1600` is set. It is shown as `damaged` when the size is wrong or any CRC fails. Otherwise its counts are read from disk.
- **When it runs:** **once per menu opening.** `plat_end_frame` takes the snapshot when `g_menu_open` is set, **before** `albw_sched_block_begin()`, next to `perf_present_snap()`, while the app core is still held. The menu then draws from the snapshot. There is no periodic re-read: the main thread can't change anything while `menu_run` loops, and a re-read would only race the other threads. If a scene change is pending or the `{course, scene}` read is invalid, the panel shows `Loading…` instead of counts. (The pending-scene field is the scene manager's `+0x48` per `native/route/ROUTE.md`; not yet verified.)
- **Save-state rule:** the code lives in `native/platform/` (host side, not part of save states). It holds no pointers between calls. The catalogue depends only on the ROM. Loading a save state from the menu closes the menu (`menu.c:1607-1609`), so the next opening takes a new snapshot.
- **No writes.** No game function is called; only memory is read.

### 5.3 UI

- **Esc > File > Progress** row (ACTION). It switches the inspector card to the progress panel.
  - **Where the card doesn't exist** (COMPACT, and HANDHELD when narrow or short; section 2), `Progress` replaces the File row list in the body with the panel, and B returns to the rows. A host layout test checks that the panel rectangle is non-empty in COMPACT and in a 600 dp HANDHELD layout.
  - **Level 1:** a bar per category (found / total) plus an overall %. Maiamai also show on hand and handed in.
  - **Level 2:** opened with A on a category, behind a one-time "show spoilers?" confirm. It lists missing checks grouped by region, with the item for chests.
  - Filters: world (Hyrule / Lorule / dungeons), a fissure toggle, "hide found".
- **Advanced > Debug: go to missing check** (G4), for the selected Level-2 entry. Debug-only, arm then confirm, with the warning `Debug: don't save right after Go to - you may land somewhere the game doesn't expect`. Two phases:
  1. **Scene:** if the target course or scene differs from the current one, queue `dbg_warp(course, scene, 0, 0)` as `dbg_tick` does (entry point 0). Keep the target, and wait until `dbg_area()` reports it, `dbg_in_game()` is true, and 60 frames have passed. Drop the request if the area changes elsewhere or a save state loads, as the delayed spawn does (`debugtools.c:115-121`).
  2. **Place:** write Link's position on the main thread, as the route `warp` step does (`platform.c:2578-2584`), at the object's position **plus a stand-off** of about 2 units toward the scene's entry point, not on the object itself. The notes' repro used exactly such an offset (notes, section 5).

  The landing is not collision-checked: inside a wall or water is possible, and saving there is untested. That is why it is debug-only and warns.
- **No new top-level tab.** A seventh tab does not fit the compact layout's 3x2 tab grid (`ui_layout.c:419-444`).
- **Toast** on area change (optional, off by default; Q7): "Death Mountain: 1 Maiamai left". It keeps the last `{course, scene}` and count in host statics, and resets them when the area read jumps or `g_plat_frames` goes backwards (a save-state load), so a load never shows a stale toast.

### 5.4 Host tool `tools/save_inspect.py` (new)

```
save_inspect.py SAVE_DIR [--slot N] [--rom ROM.3ds] [--json] [--missing]
```

- Checks all three CRCs and byte `0x1600`. Prints the summary (hearts, rupees, Maiamai found / on hand, cleared flag from `SaveCommon.bin` `0x08`, external, unchecked).
- With `--rom` (a decrypted European ROM, as `tools/extract_code.py` takes), it reads the RomFS (as `tools/event_catalog.py` does) and the `code.bin` (as `extract_code.py` does). It builds the same catalogue with a Python BYAML reader, maps every event flag through `ro_0069BC52` from that `code.bin`, and lists missing checks.
- **No partial answers:** without `--rom`, it prints only the save summary and says that check lists need the ROM. An extracted RomFS alone is not enough, because the remap table lives in `code.bin` (ExeFS).
- Never writes.
- `tools/item_save.py` is unchanged: its edits are all in block 1, and it fixes that CRC.

## 6. Phase 3: save editing (later, separate approval)

- **Offline only:** title or file select, before a file is loaded. Live edits are out (the game holds course flags in course objects and saves field by field).
- **Writes:** to a temp file, fsync, rename. The old file goes to `save-backup/<time>/` first, as save sets do. The CRC of every changed block is recomputed (for flags and counters, block 1 only). Then `plat_restart()`.
- **Edits keep the save consistent:**
  - Maiamai found = number of set Maiamai flags; on hand ≤ found.
  - Heart pieces 0..3.
  - Every value inside the range the load check enforces (`func_002554A0`, `func_00149C2C`; the full list is in the notes, section 4), so nothing is zeroed silently.
  - Never on a slot whose `0x1600` byte is set.
- **Scope of the first editor:** set or clear one catalogue check, plus the counters it implies. Raw byte editing stays in `tools/item_save.py`.

## 7. Tests and gates

- **Host tests** (`tools/run_host_tests.sh`):
  - BYAML reader on a synthetic fixture.
  - Catalogue rule table on a synthetic stage, with an event flag below 741 that must be remapped through a synthetic table.
  - CRC check and the `0x1600` empty rule on a synthetic `Save_N.bin`, generated in the test.
  - Layout: the panel rectangle is non-empty in COMPACT and in a 600 dp HANDHELD layout.
  - **No ROM data and no player saves are committed.**
- **ROM-backed check** (local, not CI). On the EU ROM the catalogue must give:
  - 100 Maiamai, 22 weather vanes, 55 fissures (the oracle lists 54; the 55th, FieldLight1 UNQ 34 with flag 390 → bit 353, is probably a story fissure), 10 heart containers, 21 placed heart-piece objects with 20 distinct flags;
  - chest totals logged.

  The C catalogue and the Python tool must agree exactly.
- **Repro of this session's case:**
  - On a copy of a 98/100 save, Progress shows Maiamai 98/100.
  - The two missing checks are FieldLight4 UNQ 64 and FieldLight8 UNQ 29.
  - "Go to" lands next to each one (not on it).
  - Lifting the rock and catching it raises the count to 99 without saving, the next time the menu is opened.
- **Guardrails:**
  - `never_blocks[]` unchanged.
  - Same-build save states load.
  - 0 exported GL symbols.
  - Windows imports all provided (BYAML reading needs no new libc calls).
  - LF only.
- **Performance:** with the menu closed, no per-frame cost; checked with `ALBW_PERF`. The first catalogue build is timed on a Steam Deck (target in 5.1).

## 8. Data sources and licensing (not legal advice)

This repository is GPL-2.0-or-later (`LICENSE`; earlier contributions MIT, `LICENSE.MIT`).

| Source | Use |
|---|---|
| Our ROM and decomp analysis (stage BYAMLs, `code.bin`, decomp) | **Yes.** The rule table, offsets and flag numbers are facts we derived, and each has a decomp or ROM source in the notes. |
| Brionjv editor (MIT) | Offsets as facts, with attribution in the notes. No code. |
| vitalya inspector | No licence file, so no code and no data lists. Its save offsets and shared-flag rule were first seen there; each is now confirmed in the decomp. Its UX ideas (category %, hide found, world filter, fissure toggle). |
| `checks.js`, z17-randomizer, albw-archipelago (GPL-2.0) | **Not in the repo,** not even transliterated. Totals and location names were used privately as an oracle: to cross-check our ROM-derived counts and to sort the Maiamai hiding-place values into categories. The category descriptions in the notes are our own words. |
| Game text (area and item names) | Read at runtime from the user's ROM. Never committed. |

**Clean-room rule for hand-written data** (script prizes if Q3 is "yes", or anything else not in the ROM's placement data): it is found from the decomp and the game's own event flowcharts (`tools/event_catalog.py`) only. No randomizer or inspector list is open while it is written. It goes in its own file, written by us, with each entry's decomp source recorded.

## 9. Decisions for Sean

- **Q1 Placement:** File > Progress card (recommended), or a seventh tab, or a bottom-screen overlay in dual-screen mode?
- **Q2 Spoilers:** counts first, list behind a one-time confirm (recommended), or list shown directly?
- **Q3 Script prizes:** add a small hand-written MIT list under the clean-room rule (8 heart pieces, minigames, NPC gifts; flags from the decomp), or leave them out of v1 (recommended: leave out, say so in the UI)?
- **Q4 Go to:** debug-only under Advanced, with arm-confirm and the "don't save" warning (recommended), or a player feature (needs collision-checked landing first)?
- **Q5 Editor:** build phase 3 at all? If yes, offline only (recommended)?
- **Q6 PopTracker/UAT feed** for community trackers: later, or never?
- **Q7 Area toast:** off by default (recommended), on by default, or not built?
- **Q8 Region names:** course-and-scene names in v1 and ROM area names later (recommended; the MSBT reader and the scene → `loc_name_*` mapping are new work), or ROM area names in v1?
- **Q9 Compact layouts:** the panel replaces the row list (recommended), or Progress is hidden where there is no inspector card?
- **Q10 Title-screen slot:** a slot picker defaulting to the last file played (recommended), or only the last file played?

## 10. Open technical questions

1. **Chest scopes 0 and 2** (one chest each), and why IndoorLight12 UNQ 48 uses scope 2. Settle it from the flag-scope switch in the decomp.
2. **Confirm the live roots** of section 3 once, live (gdb or a route `log` step), before 5.2 overlays them. Open: whether the live shared bytes are read at `+0x15C` (where `func_001BC07C` copies them from) or at `+0x11C + 0x20` (`func_0052A05C`'s indexing).
3. **Whether the game re-reads `Save_N.bin` at file select.** If it does, phase 3 might not need a restart. Related: whether the in-memory slot images (`*data_00711DE8 + 0x9CC`) are a better title-screen source than the files.
4. **The `ARG[0]` item code → `item_name_*` table** in game code, so chest contents can be named.
5. **Second fissure flag `ARG[7]`, heart piece flag 990 placed twice, and which map region each `KST` group is.** None of these block v1.
6. **The course and scene → `loc_name_*` mapping**, for Q8.
7. **The pending-scene field** of the scene manager, for the `Loading…` state in 5.2.
8. **Byte `0x1600` on disk.** Checked 2026-12-14 (GitHub #135): it is 1 in all 30 `Save_N.bin` files read, played slots included, so the `0x1600` empty rule in 5.2, 5.3 and the tests is wrong and must be replaced before they are built. Candidates to check against a real never-started slot: a missing file, an all-zero block 1, or the empty player name at `0xD60`.

## 11. Plan

| PR | Content | Size |
|---|---|---|
| 1 | `byaml.c` + catalogue (with the `ro_0069BC52` mapping) + `save_inspect.py --rom` + host tests. No UI. | M |
| 2 | Progress snapshot (live, taken before `albw_sched_block_begin`, and file with the slot picker) + File > Progress Level 1, compact fallback included. | M |
| 3 | Level 2 list, filters, Advanced "Go to" (two-phase). | M |
| 4 | (optional, after Q8) MSBT reader and ROM area names. | S–M |
| 5 | (optional, after Q5) offline editor. | M |

Each PR gets a cross-family review before merge, as usual.

## 12. Review log

Cross-family review by Google Gemini 4 Neon (thought level high), 2026-12-12, on rev 1. The author (Claude Opus 5.5) checked each finding against the code, the decomp and the ROM, with an independent re-check of every verdict. Rev 2 applies them.

| # | Finding | Ruling | Change |
|---|---|---|---|
| T1 | "Every catalogue flag is ≥ 741" is unproven; the tool can't apply `ro_0069BC52` from an extracted RomFS | Confirmed, sharper than stated: chests, keys and heart containers are course flags (not remapped), but one counted fissure uses event id 390, which is remapped (to bit 353) | Section 3; 5.1 maps every event flag through the table; `save_inspect.py --rom` reads `code.bin`, and says so without it; test with an id below 741 |
| T2 | The concurrency claim is inverted; the 30-frame re-read is pointless | Partial: the main thread *is* parked in `menu_run`, so "inverted" overstates it. But the app core is released, other game threads can write (a course load copies flags), and a re-read gains nothing | Section 2 corrected; 5.2: one snapshot per opening, before `albw_sched_block_begin()`, next to `perf_present_snap()`; `Loading…` state |
| T3 | The inspector card has zero width in COMPACT and narrow or short HANDHELD layouts | Confirmed (`ui_layout.c:389, 411-453`) | 5.3 fallback into the body; layout test; Q9; the tab-grid citation fixed |
| T4 | "Go to" is underspecified: `dbg_tick` only warps to entry 0, no post-load teleport, raw coordinates are unsafe | Confirmed. The softlock and in-wall risks are plausible but untested | 5.3 two-phase procedure with a stand-off, arm-confirm and a warning; Q4 |
| T5 | No MSBT reader; mapping, language, `romfs_open`, build wiring and the main-thread stall are missing | Confirmed | 5.1: wiring, `romfs_open`, a time budget and `Building…`; region names behind Q8 |
| T6 | Live roots are derivable; `dbg_guest_ptr` is static; slot choice and `0x1600` missing; cache invalidation on save-state load | Roots, `static`: Confirmed. Slot choice: Partial (the title has no chosen slot yet). Cache invalidation: Refuted: the catalogue depends only on the ROM, and loading a state closes the menu | Section 3 roots; 10.2 narrowed; `albw_guest_ptr`; 5.2 slot picker with the `0x1600` rule; toast statics reset on a load |
| T7 | Licensing provenance contradicts section 8; add a clean-room rule and the missing decisions | Partial: the docs disagreed with each other (the notes cited vitalya for offsets and used randomizer names), but every offset is confirmable in the decomp, and the descriptions were ours. The repository is MIT | Section 8 rewritten; clean-room rule; Q7–Q10; the notes now cite the decomp |
| — | Line citations | Confirmed: `platform.c:3438/3456`, `ui_layout.c:419-444`, `debugtools.c:85-123`, `menu.c:1362-1363` | Fixed |

**Consistency pass on rev 2** (a Claude Opus 5.5 critic, same family as the author, read-only).
Applied: the backup citation is `menu.c:424-430`; the `native/platform` build includes
`PLATFORM_SRC` files; the 55th fissure is *probably* a story fissure; the `SaveCommon.bin`
cleared flag is marked external; section 10 item 8 (confirm byte `0x1600` on disk).
