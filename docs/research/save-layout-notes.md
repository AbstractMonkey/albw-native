# Save layout notes: Maiamai and collectible flags

Collected 2026-12-12 while checking Sean's report of a missing Maiamai under a rock (save state slot 6, v0.6.0 `e661675b`). The port was not at fault: both remaining Maiamai spawn and can be caught (section 5). These notes are input for [SPEC-progress-tracker.md](../specs/SPEC-progress-tracker.md).

Revised the same day after a cross-family review (Gemini 4 Neon). Section 7 lists what changed.

**Sources and tags.** Every fact carries its source:

- *(decomp)*: read in the game code (`decomp/src`). Function names use the decomp's USA numbering, as the rest of the repo does.
- *(ROM)*: read from the European ROM: the RomFS stage files, or the European `code.bin` for tables.
- *(save)*: seen in Sean's own saves (copies only).
- *(inferred)*: a conclusion that wasn't checked directly.
- *(external, unchecked)*: taken from an outside tool and not confirmed here.

Outside tools (section 6) were used only as an oracle to cross-check. Every `Save_N.bin` offset in sections 1 to 4 has a decomp source; the two that don't are tagged *(external, unchecked)*: `SaveCommon.bin` `0x08`, and `0x4E0` in section 6.

## 1. Files

| File | Size | Integrity |
|---|---|---|
| `save/savedata/Save_N.bin` (N = 0..2, file slots 1..3) | 0x1604 | three blocks, each followed by its CRC-32 (zlib, little-endian): `0x0000..0x0DFB` → CRC at `0x0DFC`, `0x0E00..0x13FB` → `0x13FC`, `0x1400..0x15FB` → `0x15FC`. Byte `0x1600` is outside every CRC |
| `save/savedata/SaveCommon.bin` | 0x200 | CRC-32 of `0x000..0x1FB` at `0x1FC` |

All four CRCs matched on Sean's `Save_0.bin` / `SaveCommon.bin` *(save)*. The game writes each block separately, and only when that block changed (`func_0025C5FC`, dirty bits 1/2/4) *(decomp)*.

**Which CRC an editor must fix.** The event flags, course flags, items, rupees and Maiamai counters are all in block 1, so edits to them need only the `0xDFC` CRC. That is why `tools/item_save.py`, which fixes only that CRC, works. An editor must fix the CRC of each block it changes, and only those *(decomp: `func_004C3BB8` writes all of these into block 1, then its CRC)*.

Block contents:

- **Block 1** (`0x0000..0x0DFB`), written by `func_004C3BB8`: section 2.
- **Block 2** (`0x0E00..0x13FB`), written by `func_0058450C`: 20 packed records of 0x38 bytes (packed by `func_00293C70`; id byte at +0x34, -1 = empty), then three u32 at `0x1260`, `0x1264` and `0x1268`. `func_00256810` initialises it *(decomp)*. What the records mean was not checked.
- **Block 3** (`0x1400..0x15FB`): zero-filled with its CRC when a slot is created (`func_0029386C`, `func_00293AE4`). No other writer was found *(decomp; inferred unused)*.

## 2. Save_N.bin fields used here

| Offset | Meaning | Source |
|---|---|---|
| `0x00` / `0x04` / `0x08` | course id, scene, entry point of the last save | `func_004C3BB8` *(decomp)* |
| `0x0C` | ASCII area key, at most 51 characters plus NUL, e.g. `LocationNameUpper/loc_name_MtHeb…` | `func_004C3BB8` *(decomp)*; seen in Sean's save |
| `0x40..0xBF` | **event flags**, 1024 bits: saved bit `b` at `0x40 + b/8`, bit `b%8`. Game flag ids become saved bits through `ro_0069BC52` (section 4) | `func_004C3BB8` copies 0x80 bytes from the flag manager's `+0x48` *(decomp)* |
| `0xC0..0x25F` | a 0x1A0-byte record: hearts, bottles, item levels, counters, rupees, Maiamai (below) | `func_0058D59C` → `func_001DB87C` *(decomp)* |
| `0xC0..0xC2` | current hearts, max hearts (quarter hearts), heart pieces | `func_00149C08` *(decomp)*; `tools/item_save.py` |
| `0xC3..0xC7` / `0xC8..0xF4` | bottle contents / item levels (45 slots) | `func_0025538C` *(decomp)*; `tools/item_save.py` |
| `0x18E` | rupees (u16) | `func_0025538C` *(decomp)*; `tools/item_save.py` |
| `0x190` | **Maiamai found** (u8, 0..100) | `func_00556A2C` returns live `PD->m10 + 0x508`, which `func_0025538C` writes to `0x190` *(decomp)*. Sean's save: 98 |
| `0x191` | **Maiamai on hand**, not yet given to Mother Maiamai (u8) | `func_00556A9C` returns live `+0x509` *(decomp)*. Sean's save: 0. Nothing stores the handed-in count: the game works it out as found − on hand, clamped to 0..100 (`func_0054B9D8`) |
| `0x260..0x55F` | other block-1 data (a slot id at `0x260`, a 0x200-byte area at `0x360`) | `func_00584740`, `func_0058E26C` *(decomp)*; not decoded |
| `0x560 + c*0x40` | **course flags**, one 64-byte entry per course `c` (32 entries, `0x560..0xD5F`). Bytes `0x00..0x1F`: local flags 0..255. Bytes `0x20..0x2F`: shared flags 0x100..0x17F. Bytes `0x30..0x3F`: not touched by the flag copiers | `func_004C3BB8` copies the 0x800-byte table; `func_001BC07C` / `func_001BBF3C` copy the flags *(decomp)*; matches the live block in the slot 6 state byte for byte *(save)* |
| `0xD60..0xD75` | player name, UTF-16LE, at most 10 characters plus NUL | `func_00320DB0` *(decomp)*: an empty name is filled at save time with a default text from the message data (`func_005278B4` → `func_005826A4`, MessageMgr::getText; the label is not resolved) |
| `0xD76` | a u8 flag the game reads in several places: `func_0025E01C` picks start scene 0x2B instead of 0x28 when it is set, and `func_0045D9A8` checks it across all three slots | *(decomp)*; "hero mode" per the vitalya inspector *(external, unchecked)* |
| `0xD80..0xDDF` | other data | `func_0010E3B0` *(decomp)*; not decoded |
| `0x1600` | **never-started flag** (u8): 1 on a slot that was created or erased (`func_0029386C`, `func_00293AE4`), 0 once a game is started on it (`func_0029CC88`). While it is 1, the commit path (`func_004C3E44`, `func_004C397C`) and the course-flag copiers skip the slot. No CRC covers it. A tracker treats such a slot as empty | *(decomp)*. On disk *(save, checked 2026-12-14, GitHub #135)*: **every** `Save_N.bin` read had `0x1600` = 1, played slots included (30 files: the port's own saves, the five save sets and the test fixtures, all 5636 = 0x1604 bytes). So the byte in the file does not tell a started slot from an empty one, and `tools/save_inspect.py` or a tracker must not use it for that; the file presumably holds the value from a different point than the live flag (the full-file write length, `DAT_0025c950` in `func_0025C5FC`, is still unresolved). `0x1601..0x1603`: 0 in every file read |

`SaveCommon.bin` `0x08`: a bitmask of file slots that have beaten the game *(external, unchecked)*.

**Course numbers** follow the game's course name table, built in `func_00120024` *(decomp; the strings are consecutive in `code.bin`, ROM)*: 0 FieldLight (Hyrule), 1 FieldDark (Lorule), 2 IndoorLight, 3 IndoorDark, 4 CaveLight, 5 CaveDark, 6 Dummy7, 7 CrossBattle, 8 Demo, 9..0x15 the dungeons (DungeonEast … DungeonBoss), 0x16 AttractionLight, 0x17 AttractionDark, 0x18 EnemyAttackS, 0x19 EnemyAttackM, 0x1A EnemyAttackL, then dummies up to 31. The port's `dbg_courses` (`native/platform/debugtools.c`) stops at 0x17, so it can't name 0x18..0x1A.

**Shared flags (0x100..0x17F).** `func_001BC07C` (live → table) and `func_001BBF3C` (table → live) redirect a course's shared bytes to entry 0 or entry 1 *(decomp)*:

- courses 0, 2, 4 and 0x16 (Hyrule field, indoors, caves, Hyrule minigames) keep them in **entry 0**;
- courses 1, 3, 5 and 0x17..0x1A (the Lorule ones and the three EnemyAttack courses) keep them in **entry 1**;
- every other course, the dungeons included, keeps its own shared bytes.

So a Hyrule shared flag is read from entry 0 alone, and a Lorule one from entry 1 alone. The vitalya inspector instead ORs entries 0/2/4 (and 1/3/5). That gives the same answer, because entries 2..5 never receive shared bytes: they were all zero in Sean's save. With either rule, 98 Maiamai flags are set in Sean's save, the same as the counter at `0x190` *(save)*.

## 3. Maiamai

### 3.1 Flag rule

Maiamai number `i` (1..50 per world) has the shared course flag `0x100 + i` (257..306) in entry 0 (Hyrule) or entry 1 (Lorule), as section 2 describes. `func_001BACF8` sets it on a catch *(decomp)*.

### 3.2 Placement data (ROM)

- The Maiamai are placed in `World/Byaml/<Course><N>_stage.byaml` → `Objs` as **stage-object ID 308** (`TYP` 4).
- Each placement has `ARG[0]` = Maiamai number `i`, `ARG[1]` = hiding place, `ARG[2]` = item (0 = the Maiamai itself; the randomizers patch this), and `FLG = [4, 0, 950, 0]`.
- There are exactly 100 such objects: 50 in Field/Cave/Indoor Light stages and 50 in Dark stages.
- The stage-object `ID` is **not** the actor profile number. ObjKinSta is profile 0x7F (`func_005A31C8` registers it, `func_0060B544` creates it, `func_00514DC0` constructs it), and its create parameter `+0x2a` is the hiding place (`this+0x548`) *(decomp)*.
- To get world coordinates, add the stage's `SET` position from `World/Byaml/FieldLight_course.byaml` to the object's local position (`SRT[6..8]`). Example: FieldLight4 sits at (-64, 0, -128), so its local (104, 0, 43.5) becomes world (40, 0, -84.5). That is exactly where the port's `actors` route step listed the live `ObjKinSta`.
- Every course file also has a `KST` table of 50 `[i, n]` pairs. `n` (0..8) is the Maiamai's **counter group**. When a course is set up, `func_001BB788` counts the uncaught Maiamai of each of the 9 groups (it tests shared bit `i`), and `func_001BACF8` decrements `i`'s group on a catch *(decomp)*. That each group is a map region is *(inferred)*.

**Hiding places (`ARG[1]`).** The values are from the ROM. The descriptions are our own words. We arrived at them by looking at each placement and by comparing with the location names of the GPL-2.0 randomizer, used privately as an oracle. No name list is copied here. Confirming each value in ObjKinSta's code (`this+0x548`) is open.

| ARG[1] | Where | Count |
|---|---|---|
| 0 | stuck on a wall or ledge, in view | 33 |
| 1 | bonk: dash into a tree or pillar | 7 |
| 2 | in a tree (dash) | 11 |
| 3 | **under a small liftable object** (rock, skull) | 11 |
| 4 | in water | 14 |
| 5 | buried in sand (Sand Rod) | 3 |
| 6 | in grass or a bush | 6 |
| 7 | under floor tiles | 3 |
| 8 | under a big rock (Power Glove, bombs) | 12 |

### 3.3 Sean's save, 2026-12-12

98 of 100 found, 0 on hand. The two missing ones:

| Maiamai | Flag | Stage / UNQ | World position | Hiding place |
|---|---|---|---|---|
| By the ore mine and the rope bridge | entry 0, 263 (`i` = 7) | FieldLight4 / 64 | (40, 0, -84.5): the ring of small rocks by the rope bridge, not the rock outside the mine door in slot 6 | 3 |
| On the path through the Lost Woods | entry 0, 267 (`i` = 11) | FieldLight8 / 29 | (-104.5, 3, -41) | 3 |

Slot 6 left Link at (82.5, 5, -101.3), next to a different rock, about 45 units from the first Maiamai.

## 4. Game functions

Function names use the decomp's USA numbering. Every entry here was read in the decomp unless it is tagged otherwise.

### Save file and live object

- **The live object is not a copy of the file image.** The player-data object is `*data_0070FB60`, and its save part is `PD->m10`.
- **Commit (save):** `func_004C3E44` → `func_004C3BB8` writes block 1 field by field and then its CRC. For the record at `0xC0` it calls `func_0058D59C` → `func_001DB87C`, which calls `func_0025538C` (items, counters, Maiamai) and `func_00149C08` (hearts), and writes `0x188..0x18A` itself. Examples:

  | File | Live (`PD->m10`) |
  |---|---|
  | `0xC0..0xC2` hearts / heart pieces | `+0x598..0x59A` |
  | `0xC8 + i` item levels | `+0x434 + 4i` (u32) |
  | `0x18E` rupees | `+0x4FC` |
  | `0x190` / `0x191` Maiamai | `+0x508` / `+0x509` |

- **Load:** `func_001DBC9C` → `func_002554A0` (the record) + `func_00149C2C` (hearts). Out-of-range values are **reset silently**, with no warning. The full list:

  | File | Rule |
  |---|---|
  | `0xC0` current hearts | clamped to 12..max |
  | `0xC1` max hearts | low 2 bits cleared, clamped to 12..80 |
  | `0xC2` heart pieces | over 3 → 0 |
  | `0xC3..0xC7` bottle contents | over 13 → 0 |
  | `0xC8..0xF4` item levels (45 slots) | over 5 → 0, except slot 0x1F (`0xE7`): anything outside 2..4 → 2 (a new file sets 2) |
  | `0x148..0x167`, `0x168..0x187` two 32-byte arrays | each byte over 16 → 0 |
  | `0x188..0x18A` (signed) | outside -2..23 → -1 (`func_001DBC9C`) |
  | `0x18B..0x18D` | over 99 → 0 |
  | `0x18E` rupees (u16) | over 9999 → 0 |
  | `0x190` / `0x191` Maiamai found / on hand | over 100 → 0 (both) |
  | `0x192` (u16) | over 5500 → 0 |
  | `0x194`, `0x198` (u32) | over 99999 → 0 |

  The 9999 / 5500 / 99999 limits are literal-pool constants (`DAT_00255724/28/2c`), read from the European `code.bin` *(ROM)*.
- **Block 1 CRC:** `func_004A143C(buf, 0xDFC)`, stored at `0xDFC`. The length comes from a literal pool; its value matches the zlib CRC over `0x000..0xDFB` on real saves *(save)*.

### Flags

- **Event flags** (live bit array at the flag manager's `+0x48`, 1024 bits, saved to file `0x40`):
  - `func_00584B94(obj, id)` tests a flag, `func_004CDF40(obj, id, on)` sets or clears one (and does nothing for an id that maps to bit 0), and `func_00584A80(obj, bit)` tests a raw bit.
  - **The ids the game uses are not the saved bit numbers.** `bit = func_00120B44(id) = ro_0069BC52[id]`. The table is in the game's `code.bin` .rodata, not in this repository. Read from the European `code.bin` at that address *(ROM)*, it is a permutation of 0..1016. Ids 0..6, 38..40 and 741..1016 map to themselves; the rest of 7..740 are shuffled (for example id 390 → bit 353).
  - Most flags in these notes are 741 or higher (866, 950, the weather vanes 920..944, the heart pieces 968..995, the fissures 801..857), so they read raw. **One is not:** the fissure at FieldLight1 UNQ 34 uses event flag 390 (section 4a). Any tool must map every event flag through the table, never assume it is raw.
- **Course flags.** Section 2 gives the layout and the shared-flag redirect. `func_001BC07C` copies the live course object's local bytes (`+0x11C`, 0x20 bytes) and shared bytes (`+0x15C`, 0x10 bytes) into the table, and `func_001BBF3C` copies them back. Both skip a slot whose `0x1600` byte is set.
- **Catching a Maiamai** runs two separate code paths:
  - `func_005136F4` (an ObjKinSta state) calls `func_001BACF8` only on the overworld courses (0..5, 0x16..0x1A) and for `i` ≥ 1. That sets flag `0x100 + i` (so it lands in the shared entries 0 and 1) and decrements `i`'s counter group.
  - Get-item `0x32` → `func_00344834` → `func_00255A4C` adds 1 to both found and on hand, with no upper bound (only the load clamp resets a value over 100).

  The per-group remaining counts are rebuilt from the flags on every course setup (`func_001BAD4C` → `func_001BBF3C`, then `func_001BB788`). An editor must keep the flags and the counters in step.

### Other functions

- **`func_00556A2C` / `func_00556A9C`:** Maiamai found / on hand.
- **`func_00426EFC`:** picks the `cl_instruction_*` description label (message file `Collect`) for an entry of the Collection screen (its caller `func_00438078` looks it up for a cursor index; the screen's identity is *(inferred)*). Its switch index is its own list (0 sword, 1..3 Master Sword Lv1..3, 0x15..0x18 heart piece, 0x19 rupee, 0x1A Maiamai, …), not a get-item id. Case 0x1A: if event flag `DAT_0042740c` (id unresolved) is not set, `cl_instruction_kinsta`; else, if found is 100 and none are on hand, `cl_instruction_kinstacomplete`; else, if none are on hand, `cl_instruction_kinstaFlagOn_00`; otherwise `cl_instruction_kinstaFlagOn_01`.
- **`func_0055696C(PD, i)`:** returns the item level in slot `i` (file `0xC8 + i`), not a flag bit. Slot 0x1A picks charm or courage.

## 4a. Other collectibles in the ROM

Every placed collectible carries its own flag as a (scope, number) pair *(ROM)*. Scope 3 is a course flag of the stage's course, not remapped. Scope 4 is an event flag, which goes through `ro_0069BC52`. Counts come from the ROM and were cross-checked against the inspector's totals, used only as an oracle:

| Category | Stage-object ID | Flag field | ROM count | Matches oracle |
|---|---|---|---|---|
| Maiamai | 308 | course (world) `0x100 + ARG[0]` | 100 | 100 |
| Small chest | 35 | scope `ARG[5]`, flag `ARG[7]`: scope 3 for 140; scope 0, 2 and 4 (flag 949) for one each | 143 objects / 142 flags | 138 |
| Big chest | 34 | same; all scope 3 | 20 | 16 (the inspector lists 4 fewer) |
| Small key that appears | 36 | same; all scope 3 | 15 | 15 |
| Heart piece (placed) | 99 | scope `ARG[5]` = 4, flag `ARG[7]` = event 968..995: 20 distinct flags; 990 is placed twice (CaveLight5 UNQ 2, FieldDark11 UNQ 79) | 21 objects / 20 flags | 20 of 28 |
| Heart container | 50 | scope `ARG[5]` = 3, flag `ARG[7]` | 10 | 10 |
| Weather vane | 165 (Hyrule), 464 (Lorule) | scope `ARG[4]` = 4, flag `ARG[6]` = event 920..928 (Hyrule), 932..944 (Lorule) | 22 | 22 |
| Fissure | 8 when `ARG[4] == 4` | flag `ARG[6]`: event 801..857 for 54; event **390** for FieldLight1 UNQ 34, a one-way fissure with `ARG[5]` = 0 | 55 | 54 (the extra one is probably the story fissure) |

Notes on the table:
- Silver and gold rupees are chest contents (`ARG[0]` 46 / 45), not separate objects.
- The 8 heart pieces not placed in the world, and the minigame, story and NPC prizes, are given by scripts. They have no placed object, so a tracker needs a hand-written list for them.
- Each course file's `ICN` table holds map icons using the same (scope, flag) pattern: type 22 fissure, 21 weather vane, 0 chest in dungeons.
- **Names:** the message archives `EU_<Language>/*.szs` are SARCs with hashed names. They include `loc_name_*` area names and `item_name_*` item names, but no names for individual checks. The port has no MSBT reader yet.

## 5. Repro

Each run used Sean's slot 6 on a copy, on the v0.6.0 `e661675b` Windows build copied to scratch, with an isolated `ALBW_DATA_DIR`:

- `ALBW_ROUTE='at 120;load 5;…'`. Route `load` and `save` count from 0, so `load 5` loads `slot6.state`.
- First Maiamai (FieldLight4): `warp 40 0 -82` faces the small rock ring. Lift the rock to the north, throw it, and press A at the Maiamai. The game shows "You caught a lost Maiamai."
- Second Maiamai (FieldLight8): `scene FieldLight 8 0`, then `warp -104.5 3 -39`. Lift the rock to the north. The same message appears.
- Both warps stood Link about 2 units off the object's position, not on it.
- Cross-scene `warp` alone snaps Link back to the old scene; use `scene` first.
- The Linux build at the same commit refuses this Windows state (`albw_os_ss_park_all was running and changed in this build`). Use the Windows build that wrote the state.

## 6. External references (read only; oracles, not sources)

- <https://albw.vitalya.me/> (`src/save.js`, `src/checks.js`): first showed us the block and CRC layout, the course-flag offset and the shared-flag rule. Each is now confirmed in the decomp (sections 1, 2 and 4). It has no licence file. Its check list says it is "derived from randomsalience/albw-archipelago and rickfay/z17-randomizer (GPL-2.0)". **Do not copy that list into this repository** (the site has no licence file). Derive the checks from the ROM instead (section 3.2 shows this works for the Maiamai).
- <https://github.com/Brionjv/TLOZ-A-Link-Between-Worlds-Save-Editor> (MIT; `Form1.vb`): the item offsets in `tools/item_save.py`; `0x190` lost Maiamai; `0x4E0` "dungeon Maiamai" *(external, unchecked)*.
- <https://github.com/rickfay/z17-randomizer> (GPL-2.0): `@Maiamai(scene[unq])` location names, used privately to sort the `ARG[1]` values into the categories of section 3.2; `Patch::Maiamai` rewrites `ARG[2]`. Nothing from it is in this repository.

## 7. Review log

Cross-family review by Google Gemini 4 Neon (thought level high), 2026-12-12, adjudicated by the author (Claude Opus 5.5) against the decomp, the ROM and the repository.

| # | Finding | Ruling | Change |
|---|---|---|---|
| N1 | Heart pieces: "event 978..992" holds only 15 ids; contradicts the tracker SPEC | Confirmed (range). Re-dumped all 21 placements: scope `ARG[5]` = 4, flags `ARG[7]` 968..995, 20 distinct, 990 twice. The "contradiction" was only wording: the SPEC's `ARG[5]`/`ARG[7]` is the same field | 4a row rewritten with the real range |
| N2 | Course-flag size and the shared-flag rule are wrong; `dbg_courses` omits 0x18..0x1A | Partial: section 4 already had the right layout, but section 2 called the entry 512 flag bits and stated the inspector's OR rule as fact | Section 2: entry layout, the redirect (courses 0..5, 0x16..0x1A), the full course list from `func_00120024`; the OR rule kept only as an equivalent oracle rule |
| N3 | "Fix all three CRCs" rests on a wrong reason | Confirmed: every flag is in block 1, and the game writes each block separately | Section 1: fix the CRC of each changed block; block 2 and 3 contents |
| N4 | Byte `0x1600` is undocumented | Confirmed: the never-started flag; set on slot create / erase, cleared on start; outside every CRC. The commit wrapper `func_004C3E44`, not `func_004C3BB8`, checks it | Section 2 row |
| N5 | `KST` `n` is called undecoded but used later | Confirmed | Section 3.2: counter group (region meaning inferred); rebuilt per course setup |
| N6 | Several inaccuracies | Confirmed: the clamp list was incomplete (slot 0x1F, bottles, arrays, hearts, 0x192..0x198), `func_00426EFC` picks `cl_instruction_*` labels, the read / inferred tags were missing, `0xD76` was unchecked, `0x0C` / `0xD60` had decomp sources. Partial on `ro_0069BC52`: already cited; ids 0..6 now checked | Full clamp table (limits read from `code.bin`); the remap table read from the ROM; tags on every fact; `0xD76` marked; sources added |
| N7 | Document the commit chain | Confirmed | Section 4 commit and load chains |
| — | Not raised by the review, found while checking: one fissure uses event flag 390 | — | Section 4 and 4a: event flags always go through `ro_0069BC52` |
| T7 (tracker) | The notes cite vitalya for offsets and the randomizer for names, against the SPEC's licensing section | Partial | Every offset now has a decomp source; hiding-place descriptions marked as ours; the two Maiamai renamed by place; section 6 says oracle only |

**Consistency pass** (a Claude Opus 5.5 critic, same family as the author, read-only). Applied:
the player-name default comes from the message data, not a profile name (N6f); `func_00426EFC`
is the Collection screen's description label, with its real case list (N6c); `0x1600` on disk is
marked inferred (N4); `func_005136F4`'s course and `i ≥ 1` condition (X4); the decomp-source
claim now names its two external exceptions.
