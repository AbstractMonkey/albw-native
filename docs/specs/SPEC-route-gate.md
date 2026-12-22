# SPEC: Route gate (one-command real-game regression check) and game-save compare

Status: **1.0 disposition (2026-12-20, [STATUS.md](../../STATUS.md#road-to-10)): IMPLEMENTED (built 2026-12-20);
it must pass before every release.** `tools/route_gate.sh` (shim) and `tools/route_gate.py`,
`tools/save_compare.py`, `tools/routes/`, host suite `route_gate`, the `hp` / `waitdeath` / `waitalive` route
steps. Section 10 records where the build departs from this draft and the first real runs (it reproduced #175).
Sections 1 to 9 are the research draft of 2026-12-19, kept as written apart from the line references of
section 2.

Line references: section 2 at branch `route-gate` (`native/platform/platform.c` after the route steps of
section 10); elsewhere code at master `9d00a063` (the build used for the experiment); the three specs
`SPEC-frame-interpolation.md`, `SPEC-high-refresh.md` and `SPEC-perf-metrics.md` at `origin/master`
`090ecbd5` (the high-refresh spec is not on local master). World-across (MIT, read only, never run)
at `acfa406`.

## 1. Why

Every real-game gate since PR #96 is prose. The route-7000 gate is described in
`docs/specs/SPEC-frame-interpolation.md:641-645` (method: `tools/overnight/route_press.txt`, first 21
presses, `ALBW_SPEED=0`, `ALBW_INTERP_HASH`), `:720-726` (the `ALBW_SHOT` / `ALBW_INTERP_HASH`
identity gate), `:935-941` (frame_rate 120: "every 120 run's hash file equals an off run's of its
class") and `docs/specs/SPEC-high-refresh.md:950-956` (Route VERIFY: same route, same hash file
rule, same-process save 5600 / load 6000, fresh-process load). Each PR then re-implements it as
throwaway scripts in the WSL build host's home directory (a run script, a compare script and a
gates script for PR #147, and a serial high-refresh script, seen on the host 2026-12-19; none in
the repo). The outcome classes
(`SPEC-frame-interpolation.md:757-759`: "several timing-dependent outcome classes (they branch from
submission 2668 onwards ...) so off / on pairs are compared within a class"; `:800-801` the class
letters) live only in agents' memory notes. The consequence, recorded in that note: an off-vs-on
difference from line 2668 cost a diagnosis round in Wave 2D before anyone ran a second off run.

Two gaps follow:

1. No checked-in command runs the route with the isolation AGENTS.md section 7 requires and says
   PASS / FAIL with the outcome classes built in.
2. Every gate compares pixels (hashes of llvmpipe output). Nothing checks what the game itself
   recorded: its own save files. Those are independent of the GPU, the renderer and the
   interpolation path, so they are the only real-game check that can transfer between x86 Linux,
   Windows and Android.

## 2. What exists today

| Piece | Where | What it gives the gate |
|---|---|---|
| `ALBW_PRESS` | `native/platform/platform.c:2670-2702` | Open-loop button presses by presented frame. The route-7000 input (`tools/overnight/route_press.txt:1`, first 21 presses). |
| `ALBW_ROUTE` | `native/platform/platform.c:2704-2734` (doc), `:2765-2981` (`route_step`) | Closed-loop steps: `at`, `wait`, `press`, `goto` (steers by Link's real position, prints `route: reached` / `blocked` / `FAILED`, `:2898-2931`), `save`/`load` state (`:2932-2935`), `hp` / `waitdeath` / `waitalive` (`:2936-2955`, section 10), `log` (course / scene / position / hearts, `:2956-2969`), `quit` (`:2970-2973`). Setting it also skips name entry (`native/sdk/services.c:413`). |
| `ALBW_SHOT` | `native/platform/platform.c:3208-3254` | Both canonical screen targets as PPM at chosen frames. |
| `ALBW_INTERP_HASH` | `native/render/interp.h:446-452`, `native/render/interp.c:109-110`, `:2816-2830` (at `9d00a063`), summary `:4001` | One line per sealed frame, `<submission> <top hash> <bottom hash>` (FNV-1a over RGBA, `interp.c:2810-2813`), works without `ALBW_INTERP`; `hash-summary ... status=COMPLETE|INCOMPLETE`. |
| `tools/route_vane.sh` | `:1-17` (doc), `:31` walk, `:37-43` slow path from a new game | The only checked-in closed-loop route that reaches an **in-game save** (answers "Save" at the weather vane, `:43`). Not isolated: its fixture lives under `$HOME` (`:22`); an existing fixture is copied to a temp save folder (`:33-36`), and the fixture is created there only when absent (`:55-58`). It sets no `HOME` / `XDG_*` / `ALBW_STATE_DIR`, so the save state it makes lands in the user's own save-state folder (`~/.local/share/albw-port/states`). |
| `tools/robust_battery.sh` | `:10-21` | Crash battery from a fixture save. Reads `~/.config/albw-port/rom_path` (`:10`), no `HOME` / `XDG_*` isolation, prints crashes only; no reference. |
| `tools/item_save.py` | `:7-17` | `Save_0.bin` layout (5636 bytes; item offsets, rupees, block-1 CRC at `0xDFC`). A writer of test saves, not a reader / comparer. |
| `docs/research/save-layout-notes.md` | `:21-22` files and CRC blocks, `:34-52` field table, `:143-150` event-flag remap | The field map a save compare needs. |
| `SPEC-progress-tracker.md` 5.4 | `docs/specs/SPEC-progress-tracker.md:158-168` | Planned `tools/save_inspect.py` (read-only decoder, CRCs, `--rom` for the flag remap). |
| `SPEC-perf-metrics.md` 4.6 | `:346-366` (`tools/bench.sh`, fresh temp dir, cleared env), `:396-414` (in-game save fixtures under `tools/bench/`) | Planned benchmark runner and demanding-scene save **inputs**. |
| World-across `tools/routes_check.sh` | `:1-27` (doc), `:54-74` (route), `:87-117` (save / check) | Prior art: `save` / `check` modes, four routes chained from one route's save, frames **and** save files compared byte for byte (`diff -rq`, `:110`). It assumes a deterministic emulator (`:17-19`); albw is not deterministic under load, so it cannot be copied as is. |
| World-across `tools/routes/*.press`, `tools/contact_sheet.py` | `opening.press:1`, `gulley.press:1`, `items.press:1`, `quit.press:1`; `contact_sheet.py:1-6`, `:22-41` | Route-as-data files chained from one save; a contact sheet of dumped frames for a human look. |

## 3. Experiment (2026-12-19, the WSL build environment, a separate clone at `9d00a063`)

**Setup.** `./build.sh` with `ALBW_JOBS=6` (warm template, link only). Each run: `env -i`, its own
`HOME`, `XDG_*`, `ALBW_DATA_DIR`, `ALBW_SAVE_DIR` (empty), `ALBW_STATE_DIR`, `ALBW_LAYOUT_CFG`,
`ALBW_PROGRAM_CACHE` / `_BIN`, `ALBW_TEXTURE_PACK`, `ALBW_NO_UPDATE_CHECK=1`, `ALBW_NO_POPUP=1`,
`ALBW_AUDIO=0`, `ALBW_PLAYER_NAME=Link`, SDL offscreen, `LIBGL_ALWAYS_SOFTWARE=1`, `ALBW_SPEED=0`,
`ALBW_RENDER_SCALE=1`, `ALBW_INTERP_HASH`, `ALBW_SHOT=7000,11000,12900,13500,14000`. Input:
`route_vane.sh`'s slow path (`tools/route_vane.sh:39-43`) without its state save, plus three `log`
steps: `ALBW_PRESS` = the first 21 presses of `tools/overnight/route_press.txt`, and

```
ALBW_ROUTE='at 10300;press A;wait 244;<9 more press A;wait 244>;log;at 12950;goto 5.55 50.5 0.1;goto 5.55 48.6 0.1;press CUP 3;wait 20;press A;wait 240;log;press A;wait 200;press A;wait 400;press A;wait 200;log;quit'
```

(written out, ten `press A;wait 244` pairs; the two `goto` through `wait 240` are the vane walk,
`:31`; then close the vane message, answer Save, close the save message). The `log` steps are part
of the route and belong in `vane.route` (4.1): they print the course / scene / position lines the
`expect=` checks read. So the route contains the route-7000 route as its first 7001 frames and ends
in an in-game save of file 1.

Runs: r1 and r2 alone, one after the other; r3 and r4 at the same time as each other plus 8 busy
loops (host load average 15 to 30 during them).

| Run | Load | Wall time | Exit | Hash lines | First 7001 lines (md5, 10 hex) | Class | Whole file | Route log lines (`route:`) | Shots vs r1 |
|---|---|---|---|---|---|---|---|---|---|
| r1 | alone (load 1 to 10) | 546 s | 0 | 14,105, `status=COMPLETE` | `eb91ab3735` | A | `873c6dcef3` | reference | reference |
| r2 | alone | 467 s | 0 | 14,105 | `eb91ab3735` | A | `873c6dcef3` | = r1 | 10 / 10 identical |
| r3 | with r4 + 8 busy loops (load 15 to 30) | 1181 s | 0 | 14,105 | `eb91ab3735` | A | `873c6dcef3` | = r1 | 10 / 10 identical |
| r4 | with r3 + 8 busy loops | 1181 s | 0 | 14,105, `status=COMPLETE` | `72845cd582` | **B** | `7df9dfc994` | = r1 (same positions, same `quit at f=14105`) | 9 / 10; `shot_12900_bottom` differs |

- A and B are the known fingerprints of the agents' memory note on the route-7000 classes (A
  `eb91ab3735`, B `72845cd582`); the classes survived the mesa change noted there. r4 against r1:
  5973 of 14,105 lines differ, the first at line 2668, the last at 13,239; 2634 of the
  differences are after line 7001, so a class is a property of the whole route, not of its first
  7001 frames. Load alone made the split (r3 next to r4 stayed A).
- The closed-loop part (`goto`, `route: reached (5.55, 48.60) at f=13000 pos 5.519 3.000 48.690`)
  was identical in all four runs, B included: `ALBW_ROUTE` steering absorbs the intro timing class.

**Files written by the game** (every run): `savedata/SaveCommon.bin` (512), `savedata/Save_0..2.bin`
(5636 each), `savedata.format` (71, text), `backup/latest/` (a copy of the four `.bin` files,
`native/sdk/save_guard.h:6-9`), `sharedext/00000000_f000000b/gamecoin.dat` (20). `Save_0.bin`
after the route: course 0, scene `0x1A`, entry 6, area key `LocationNameUpper/loc_name_linkhouse`,
event-flag bytes `0x40..0x41` = `02 22`, hearts `0x0C 0x0C`, item slot `0xE7` = 2 (the new-file
default, `save-layout-notes.md:130`), player name `Link` at `0xD60`, `0x1600` = 1 (as the notes'
`:52` found on every file).

**Byte compare of the four runs' save folders** (every file, `savedata/` and `backup/latest/`;
all CRCs valid in every run):

| File | Bytes that vary across r1..r4 | Values r1 / r2 / r3 / r4 | Meaning | Mask |
|---|---|---|---|---|
| `Save_0.bin` | `0x0260..0x0261` | `6f07` / `85b6` / `d5b2` / `86f7` | u16 at the "slot id" offset (`save-layout-notes.md:47`, written via `func_00584740`, `decomp/src/ghidra_fallback/ghidra_analyzed5_v4/004/func_004C3BB8.c:47`). Random per slot creation: it varies in `Save_1` / `Save_2` too, which the route never touched. | yes |
| `Save_0.bin` | `0x0DFC..0x0DFF` | `55bcd35a` / `5f0ec2bf` / `9cf36c14` / `f97c6c7f` | block-1 CRC, follows `0x260` | validate, don't compare |
| `Save_1.bin`, `Save_2.bin` | the same two ranges | (random, as above) | as above | as above |
| `SaveCommon.bin` | none | | | validate CRC `0x1FC` |
| `savedata.format` | none | | | |
| `gamecoin.dat` | none (all four runs on the same day) | | Play Coin file: count + a date from host local time (`boot_extra.c:180-196`); bytes `0x10..0x13` were `86 07 0c 14` | skip the file |
| block 2 / block 3 CRCs `0x13FC`, `0x15FC` | none | | | validate |

So **6 bytes per `Save_N.bin` vary, 2 of them real** (`0x260..0x261`); play time, RNG state and
host time do not reach the save on this route (`ALBW_SPEED=0` counts frames, and the four runs
saved at the same frame). **The class-B run (r4) wrote the same save as the class-A runs**, byte
for byte after the mask, although 5973 of its 14,105 hash lines differ. A route that saves at a
frame that differs between runs (a `goto` blocked for longer, a later `at`) may bring a play-time
counter into the diff; candidates from the load clamps are `0x192` (u16, at most 5500) and `0x194`
/ `0x198` (u32, at most 99999), `save-layout-notes.md:136-137` (not confirmed: they did not vary
here). The mask therefore starts with `0x260..0x261` and grows only by observed, explained bytes.

## 4. Design

### 4.1 One command: `tools/route_gate.sh`

```
tools/route_gate.sh check [ROUTE ...] [--runs N] [--variant 'VAR=val ...'] [--strict-class]
tools/route_gate.sh save  [ROUTE ...] [--accept-class NAME]
```

- **Routes are data**, one file each in `tools/routes/` (the world-across layout,
  `tools/routes_check.sh:58`, but with both inputs): `NAME.route` holds `press=` (an `ALBW_PRESS`
  spec or `@tools/overnight/route_press.txt:21`, "its first 21 presses"), `route=` (an `ALBW_ROUTE`
  spec), `shots=`, `expect=` lines the log must contain (`route: reached (5.55, 48.60)`,
  `route: quit at f=14105`) and lines it must not (`route: FAILED`, `route: blocked`,
  `ALBW crash`, `interp-hash-fail:`, `stub .* called`). Day one: `r7000` (21 presses,
  `at 7000;quit`: the gate of `SPEC-frame-interpolation.md:641-645`), `vane` (section 3's route:
  r7000 plus an in-game save, 14,105 frames), `ss` (same-process `save 5600` / `load 6000`,
  `SPEC-high-refresh.md:953`) and `ssfresh` (fresh-process load of `ss`'s state at 300, to 1000).
- **Isolation is the script's, not the caller's**: `env -i` plus every AGENTS.md section 7
  variable, `HOME` and `XDG_*`, in a fresh `mktemp -d` under `build/route-gate/` (git-ignored,
  `.gitignore:2`), the way `SPEC-perf-metrics.md:350-356` specifies for `tools/bench.sh`. It refuses
  to run while an `ALBW*` process of the same build tree runs (`pgrep -f "$PWD/build/albw"`), and it
  never reads `~/.config/albw-port` except `rom_path` when `ALBW_ROM` is unset.
- **Per run it keeps** the `ALBW_INTERP_HASH` file, the shots, the save folder and the log.
- **Verdict per run**, in this order: process exit 0 and `route: quit` reached; every `expect=`
  line; `hash-summary ... status=COMPLETE` (`interp.c:4001`) with the route's line count; then the
  class (4.2) and the save compare (4.3). As built: `interp-verify-fail:` is a default forbid as well,
  and a run given `ALBW_INTERP_VERIFY` (by `env=` or `--variant`) needs a last `verify-summary ...
  status=PASS` line: a verification that never ran (no summary) or did not pass FAILs it.
- **`--variant`** runs the baseline and the variant at the same time (`SPEC-frame-interpolation`'s
  "run the off and on variants at the same time" practice) `N` times each (default 2): PASS when
  every run of both is in a known class; `--strict-class` also needs one baseline and one variant
  run in the same class with identical hash files (the "C unaffected by B" proof of
  `interp.h:450-452`).
- Output: one line per run (`vane r1 class=A save=OK 546 s`), a final `route-gate: PASS|FAIL|
  UNDECIDED`, exit 0 / 1 / 3.

### 4.2 Outcome classes instead of identical output

`tools/routes/NAME.classes`, committed. Its first line is the shared prefix every class has:
`prefix <lines> <md5 of hash-file lines 1..lines, first 10 hex>`, with `<lines>` = 2667 (the last
line before the classes branch). Then one line per class: `<name> <lines> <md5 of the whole hash
file, first 10 hex> <first line it differs from the previous class>`. The last column records the
series (each class holds the intro picture one tick later than the one before); measured against
A, every class B, C and D first differs at line 2668. Day one for `r7000`:

```
prefix 2667 b9ec047fed
A 7001 eb91ab3735 -
B 7001 72845cd582 2668
C 7001 12e5eacfff 2669
D 7001 d067df11f7 2670
```

(class fingerprints from the PR #147 / 2F.2 notes, A and B re-observed in section 3; the prefix
md5 measured on all four section 3 runs, class B included; those are vane runs, whose first 7001
lines are the r7000 route, so one prefix serves both). For `vane`, the same prefix line and the whole-file fingerprint
of each class (observed, 14,105 lines): `A 14105 873c6dcef3 -`, `B 14105 7df9dfc994 2668`. The
r7000 and vane classes are one series: r7000's fingerprint equals the md5 of the first 7001 lines
of a vane run (section 3), so a vane run also answers r7000. `vane` is therefore the gate and
`r7000` the quick check (section 5: about 330 s against about 8 to 9 minutes) for an agent
iterating on a change; a PR runs `vane`, and running both adds nothing.

The verdict needs only the committed md5s, never a reference hash file (those stay outside the
repo, 4.4):

- A run whose whole-file fingerprint is listed **passes**, whatever its class.
- A run whose prefix md5 differs from the `prefix` line is **FAIL**. That is the whole point: the
  classes only branch at the title / intro hold (memory note, `SPEC-frame-interpolation.md:758`),
  so any difference in lines 1..2667 is a real change.
- A run whose prefix matches and whose whole-file fingerprint is unlisted is **UNDECIDED** (a
  timing class not yet seen, like D was): the script reruns up to `--runs` times; one rerun in a
  listed class makes the route PASS with a warning that names the new fingerprint. Still
  undecided: exit 3, and `save --accept-class E` adds it after a human look (the contact sheet,
  4.5). When the local reference hash files are present, the script also prints the first line
  the run differs from each class, as a hint; the verdict does not depend on it.
- A hash file is a property of the GPU path: classes (prefix line included) are recorded per
  renderer string, the log's `GL:` line (`GL: Mesa | llvmpipe (LLVM 20.1.2, 256 bits) | 4.5 (Core
  Profile) Mesa 25.2.8-...` in section 3); llvmpipe classes are the reference, a Windows / Android
  run is compared only with its own recorded classes, never with llvmpipe's.

### 4.3 The game-save compare (GPU-independent)

`tools/save_compare.py REF_DIR NEW_DIR [--rom ROM]` (or a `--compare` mode of the planned
`tools/save_inspect.py`, `SPEC-progress-tracker.md:158-168`; same decoder, so one owner of the
layout):

1. **Validity first**: each `Save_N.bin` is 0x1604 bytes and its three block CRCs hold
   (`save-layout-notes.md:21-22`), `SaveCommon.bin` is 0x200 with its CRC; `backup/latest/` equals
   `savedata/` (`save_guard.h:6-7`). As built: `SaveCommon.bin`, `Save_0..2.bin` and `backup/latest/`
   must all be there (every committed save writes them; a folder missing one is invalid, not skipped).
2. **Masked byte compare** of `SaveCommon.bin` and every `Save_N.bin`. Masked: the bytes section
   3 found varying, and the CRC words (`0xDFC`, `0x13FC`, `0x15FC`, `0x1FC`), which are validated
   in step 1 instead, since they change with any masked byte. `gamecoin.dat` is not compared:
   it is the 3DS Play Coin file, dated by host local time (`native/sdk/boot_extra.c:180-196`),
   not game progress. `savedata.format` is compared as text.
3. **Field names on a difference**: the decoder prints, for each differing byte, its field from the
   notes' table (`save-layout-notes.md:34-52`): event-flag bit `b` (with `--rom`, the game flag id
   through `ro_0069BC52`, `:146`), course `c` local / shared flag, item slot, hearts, rupees, course /
   scene / entry, area key. A difference is a FAIL with that list, so "event flag 810 set" reads as
   a fissure flag (`save-layout-notes.md:147`, fissures 801..857) without anyone opening a hex dump.

The compare is **class-independent** (section 3: the class-B run r4 wrote the same masked save as the three class-A runs), so it runs on every run,
whatever its hash class, and it is the part of the gate that a Windows or Android run can be held
to against the Linux reference.

### 4.4 Where references live (and what is ROM-derived)

| Data | ROM-derived? | Where |
|---|---|---|
| `ALBW_SHOT` PPMs, window shots | Yes: rendered game assets (`.gitignore:10-11`: "captures of game frames (derived from the ROM)") | Outside the repo: `${ALBW_GATE_REF:-~/.local/share/albw-port/route-gate}/<route>/<renderer>/`. |
| `ALBW_INTERP_HASH` files | The full file is a per-frame digest of ROM-derived pixels; no picture can be recovered from a 64-bit FNV value | Full files outside the repo with the shots; only the 10-hex md5 fingerprints (whole file per class, and the shared 1..2667 prefix) are committed (`tools/routes/*.classes`). The verdict needs nothing else (4.2). |
| Game save files | Mixed. Mostly game *state* our run produced (flags, counters, positions), which is not ROM content. But they also carry bytes the game copies from its own data: the area key (`LocationNameUpper/loc_name_linkhouse` at `0x0C`, a message label of the ROM's message archive, `save-layout-notes.md:39`) and the block-2 default records (names such as `Reita`, `Shade` at `0xE04`, `0xE1C`, initialised by `func_00256810`, `save-layout-notes.md:31`). | **Decision: not committed.** Raw reference saves sit with the shots outside the repo; the repo gets `tools/routes/NAME.save` with the masked-save md5 per file and a short decoded expectation list (course / scene / entry, event-flag bits set, course flags set, hearts, item levels): facts we derived, the same category `SPEC-progress-tracker.md:213` already accepts; game text is "never committed", `:217`. Justification: the gate needs only to *detect* a change and *name* it; the decoded list names it, so shipping bytes buys nothing and the label strings are the ROM's. |

This is stricter than `SPEC-perf-metrics.md:409-410`, which plans to commit whole saves as
`binary` under `tools/bench/`. Those are inputs (a bench cannot start without them); the gate's
saves are outputs (any build regenerates them from the route). If the project owner accepts committing bench
saves, nothing changes here, but 4.6 should note the block-2 names and the area key and add a
`.gitignore` exception: `*.bin` is ignored repo-wide (`.gitignore:6`).

The reference is portable without the repo: `route_gate.sh save` on a known-good build writes it,
and a fresh machine regenerates it the same way (a missing reference is exit 2 with that hint,
as `tools/routes_check.sh:95-97` does).

### 4.5 Human look

On FAIL / UNDECIDED the script writes a contact sheet of the run's shots next to the reference's
(the world-across idea, `tools/contact_sheet.py:22-41`, re-implemented: the frame naming differs,
`shot_<frame>_top.ppm`, `platform.c:3243`). Pillow is optional; without it the script prints the
paths.

## 5. Runtime cost and where it runs

- Measured (section 3): the `vane` route, 14,105 frames, 467 to 546 s alone on WSL llvmpipe with
  `ALBW_INTERP_HASH` on (about 26 to 30 frames a second); 1181 s each for two concurrent runs under 8 busy loops (load 15 to 30), about 12 frames a second. `r7000` alone: 330 s in an
  earlier serial run on the same host ("run r7000: exit 0, 330s"). One `check vane` = about 8 to
  9 minutes and covers r7000 (4.2); `check r7000` is the 5-minute quick check while iterating. The
  `--variant` pair doubles the processes but not the wall time, at the risk of more class splits
  (r4 split under load).
- Build first: an incremental `./build.sh` (AGENTS.md section 9: 20 to 33 s with no change).
- **WSL only.** Not GitHub Actions: the project owner declined Actions offload for builds (runner minutes), and
  the gate needs the ROM, which never goes to CI. Windows: the save compare can read saves from a
  Windows run, but launching the game on Windows stays a manual step
  (`tools/smoke_release_windows.ps1` refuses while `ALBW*` runs; AGENTS.md section 7).
- Load: two concurrent albw processes took about 230 % CPU each (llvmpipe threads, `ps` during
  r3 / r4). Under `ALBW_JOBS=6` builds of other agents, expect class splits; the class list makes
  that a non-event instead of a false FAIL.

## 6. The Android "Lorule fissures too early" report (issue #70 neighbourhood)

What is known: issue #70 lists two fissure items, the missing stop-and-invert effect when merging
into a fissure and fissures missing from the map (`ISSUES_TRIAGE.md:15`). This week's report
(fissures visible too early in the story) was seen during ARM64 testing on a Pixel 8 Pro; it is not an
external user report and is not yet in a GitHub issue
(searched 2026-12-19). Fissures are stage objects whose collectible flag is event 801..857 (or 390 for
FieldLight1 UNQ 34), `save-layout-notes.md:174`.

**What the gate can catch**

- A progress flag **written** wrongly: if the Android build sets a story flag or a fissure flag
  early, it lands in `Save_N.bin` event-flag bytes `0x40..0xBF` (`save-layout-notes.md:40`) at the
  next save. The save compare names the bit. This works across architectures and GPUs, because the
  file is the game's format: the route can run on the device through `env.txt` in the Android
  data folder (`native/platform/android.c:173-182` at `origin/master`: `KEY=VALUE` debug switches,
  so `ALBW_PRESS` / `ALBW_ROUTE` apply), and the resulting `Save_0.bin` is compared with the
  Linux reference. Only if the route reaches the point; the `vane` route ends at Link's house
  (scene `0x1A`, frame 14,105), long before Lorule opens.
- A wrongly set flag in shared game code on **x86** too: then the Linux gate fails by itself.

**What it cannot catch**

- A flag that is saved right but **read** wrong (a visibility test that misfires on ARM, e.g.
  through the event-flag remap `ro_0069BC52`, `save-layout-notes.md:145-146`, or a bit test the
  ARM translation gets wrong): the save is correct, only the picture is wrong.
- The fissure **render effect** (the invert effect of #70, a shader or blend difference on a
  mobile GPU): pixels on a GPU the reference was not made on. Hash classes are per renderer
  (4.2), and nothing headless runs the Android GPU path. A shot compare on the device against
  the device's own earlier run is possible, not against llvmpipe.
- Anything on a route the gate does not play. A route to the first fissure (after Hyrule Castle)
  from a fixture save is a few-minute addition, but a fixture save at that story point is an
  input, which brings 4.4's commit question back.

**Recommendation for that report**: one diagnostic run, not gate work: copy `Save_N.bin`
off the device at the moment fissures show, and it is decoded against
a reference save at the same story point (`save_inspect.py` or 4.3's decoder). Flag set early =
written wrong (gate-catchable from then on with a route through that point); flags right =
read / render side (gate cannot catch, needs a device check).

## 7. Not duplicated

- **`SPEC-perf-metrics.md` 4.6** (`tools/bench.sh`, planned): shares the isolation recipe
  (`:350-356`) and the route-as-input idea. The gate should own the isolated-launch helper
  (`tools/lib/isolated_run.sh`, sourced by both), and `bench.sh` adds timing. The bench measures
  speed and needs determinism of a `ALBW_REPLAY` recording (`:404-408`); the gate measures
  identity and tolerates the classes. Bench save fixtures (inputs, `:396-414`) are a different
  thing from gate saves (outputs, 4.4).
- **`tools/item_save.py`**: writes test saves; the gate reads them. Its offsets (`:7-17`) and its
  CRC rule are the same facts the decoder uses; no second table: the decoder takes them from one
  Python module that `item_save.py` can import later.
- **`tools/save_inspect.py`** (planned, `SPEC-progress-tracker.md:158-168`): the compare is a mode
  of it if it lands first; otherwise `save_compare.py` is its first piece (read-only decoder + CRC
  checks) and `save_inspect.py` grows on it. SPEC-progress-tracker was retired on 2026-12-20
  ([STATUS.md](../../STATUS.md#road-to-10)), so `save_compare.py` comes first; the decoder may move into it.
- **`tools/route_vane.sh`**: its route becomes `tools/routes/vane.route`; the script keeps working
  and can read the route file.

## 8. Recommendation

1. Build it, small: `tools/route_gate.sh` + `tools/routes/{r7000,vane}.route` + `.classes` +
   `tools/save_compare.py` (masked compare + CRCs + field names), with a host test of the compare
   and the class logic on synthetic files (no ROM). About 300 lines; one PR.
2. Make `check vane` the documented real-game gate in AGENTS.md (replacing the prose recipes
   in the two specs by a pointer), run by agents in WSL before a PR that touches render, pacing,
   save or game code; `check r7000` is the quick check while iterating, not a second gate (a vane
   run answers it, 4.2).
3. Do not commit shots, hash files or saves; commit fingerprints, the mask and decoded expectations.
4. Treat the save compare as the cross-platform part: the same `save_compare.py` judges a Windows
   or Android save made by the same route.
5. Skip a contact-sheet dependency on Pillow if it is not installed in WSL; paths are enough.

Honest assessment: the hash-class half saves an agent a diagnosis round each time an off run
lands in class B, which happened on Wave 2D, 2E and frame_rate 120 (`SPEC-frame-interpolation.md:757-759`, `:800-801`, `:937-940`) and in this experiment. The save half is cheap
(one extra file compare per run), needs a 2-byte mask, is blind to the timing classes (r4, class B,
wrote the class-A save) and is the only real-game check that is not tied to llvmpipe, but on
today's routes it checks little: two event-flag bytes, hearts and the house. Its value grows
only with routes that go further into the story, and those need fixture saves (inputs). Worth
doing as one PR; not worth more until a route reaches a story point a bug depends on.

## 9. Open questions

1. Is a fixture save at a story point (e.g. after Hyrule Castle, for fissures) acceptable as a
   committed input, given 4.4's finding on block 2 and the area key? Same question as
   `SPEC-perf-metrics.md` 4.6 (3).
2. Should `--variant` default to `--strict-class` for interpolation PRs (identical hash files
   required), as the frame-interpolation gates did by hand?
3. What `Save_N.bin` `0x260..0x261` is (written by `func_00584740` from `func_004C3BB8`,
   `decomp/src/ghidra_fallback/ghidra_analyzed5_v4/004/func_004C3BB8.c:47`; varies in every slot,
   untouched slots included, so set when the slot is created). Masking it is safe either way.

## 10. As built (2026-12-20)

### 10.1 Where the build departs from the draft

1. **Python core.** `tools/route_gate.py` (standard library) does the work; `tools/route_gate.sh` is a
   three-line shim so the command of 4.1 works. "About 300 lines of bash" (section 8) was for less than
   class logic, save decoding and their tests.
2. **Renderer blocks can be rebuilt.** A renderer with no block is exit 2 (setup), not FAIL.
   `save NAME --rebaseline [--runs N]` writes a block from fresh runs (they must agree on the prefix; the
   distinct files become classes A, B, ...): the path for an intentional render change or a Mesa update,
   so a prefix that differs from the renderer's old block is no obstacle (runs that differ from each other
   before the prefix ends, or have another line count, are refused).
   `--accept-class` adds one class from the newest UNDECIDED run (or `--run DIR`).
3. **`expect=` / `forbid=` are regexes** (frame numbers vary on closed-loop routes), matched anywhere in the
   log. What a route must *end* with is checked in order: `end_after=REGEX` names the last line of the log
   the end starts after, `expect_end=` / `forbid_end=` are matched only in the lines after it (`death`:
   after the last `route: alive at`, one log block with course 2 scene 0 (Link's house), a position other
   than the title's and hearts above 0, and no `no player`).
4. **Hash checks are per route:** `hash=classes` (r7000, vane, ss, ssfresh), `record` (fingerprint kept,
   no verdict: death, death_quit) or `off` (ssstress); `prefix=` per route (ssfresh: 0, it is
   deterministic and compared whole).
5. **Isolation** adds the bundled SDL3 (`LD_LIBRARY_PATH=build/deps/sdl3-i686/lib`) and `--rom`, which
   section 3's runs used; a route's `env=` (or `--variant`) cannot set a variable the isolation owns (it
   owns `ALBW_INPUT_CFG` too). A path-valued game variable (`ALBW_PROFILE`, `ALBW_LOG_FILE`,
   `ALBW_CRASH_LOG`, `ALBW_RECORD`, `ALBW_INTERP_VERIFY_DUMP`, ...: `PATH_VARS`) names a path in the run
   folder (a relative one is taken from there); any other value with `/` or `~` must be an absolute path in
   the run folder; anything else is refused (exit 2). Only a Linux ELF
   binary is launched (`--bin` / `ALBW_GATE_BIN` naming a Windows `ALBW.exe` is refused: WSL interop would
   run it without the isolated folders, on the signed-in user's profile), with `WSLENV` empty. One check or
   save per tree at a time (`flock` on `build/route-gate/.lock`; a second one exits 2) and one save per
   reference store (`ALBW_GATE_REF/.lock`); each invocation creates its own `build/route-gate/<stamp>[-N]/`
   and never removes a folder it did not create.
6. **Reference store** default `${XDG_DATA_HOME:-~/.local/share}/albw-route-gate/`, a sibling of the
   game's `albw-port` folder, not inside it.
7. **`--variant`** runs one baseline / variant pair by default (`--pairs N`); four concurrent llvmpipe
   processes invite the class splits the gate manages.
8. **`route: blocked` is not a default forbid** (it is `goto`'s designed soft-continue); `vane` forbids it.
9. **Inputs between routes:** `from=ROUTE` (that route's save folder) and `state=ROUTE:SLOT` (its save
   state): a passing run of the same invocation (its own file or exit 2, never an older reference; with
   `--variant`, each run takes the file of the same run of the route before it: `ssfresh` `var2` loads the
   state of `ss` `var2`), else
   `ALBW_GATE_REF/ROUTE/`, else exit 2. Routes run in dependency order.
10. **A failed route step or a crash stops the run 10 s later** (the runner reads the log as it grows): the
    half of `SPEC-matched-coverage-scaling.md` L7 that needs no game change. `ALBW_SMOKE_EXIT` was not
    added.
11. **`save_compare.py` skips `backup/auto-NN/`**, the start-up copies a run that begins from a save makes.
12. **Sets:** `quick` = r7000, `states` = ss ssfresh, `bugs` = death death_quit ssstress, `all` = every
    route not marked `experimental=1`; default `vane`. A set never shares a route's name.
13. **`tools/route_vane.sh` is unchanged** (section 7's change to read `vane.route` is deferred: no gate
    value). `tools/contact_sheet.py` (standard library) draws the run's shots on FAIL / UNDECIDED, so 4.5's
    Pillow question is moot.
14. **New route steps** (debug, `native/platform/platform.c`): `hp N` (Link's live quarter-hearts),
    `waitdeath [T]` / `waitalive [T]` (FAILED after T frames), the lines `route: player death (action
    0x98 ...)` and `route: revive` (the fairy's `RESURGE` 0x9A) while a route runs, hearts and the action
    id in `log`; `mem` (`native/platform/memstat.h`): `route: f=N mem vm=<kB> rss=<kB> peak=<kB> fds=<n>`, the
    process's own `VmSize`, `VmRSS`, `VmPeak` and open files at that frame (`mem unavailable` on Windows).
    `albw_debug_player_hp` (`native/runtime/debug_spawn.c`) walks the pointers of
    `rumble_hooks.c`. Reads only, except `hp`.

### 10.2 Routes and the first runs

WSL (Ryzen 7 5800X3D), Mesa 25.2.8 llvmpipe (LLVM 20.1.2), branch `route-gate` built on master
`6515ba66`; runs under `/root/.albw-build.lock`, other agents' work on the host (load 2 to 9).

| Route | What | Runs | Result |
|---|---|---|---|
| `r7000` | 21 presses, `at 7000;quit` (quits on f=7001) | 2 | class A `eb91ab3735` (the route-7000 note's) both; the first FAILED on the draft's `quit at f=7000` expectation, since fixed |
| `vane` | section 3's route, in-game save | 3 | class A `873c6dcef3` every run; the save equals `vane.save` (section 3's facts: course 0, scene 0x1A, entry 6, `02 22`, hearts `0C 0C`) |
| `ss` | `ALBW_SS_AT=5600:save:1,6000:load:1`, to 6400 | 2 | class A `da042c1eeb` both (the note's) |
| `ssfresh` | fresh process loads ss's state at 300, to 1000 | 4 | `c7c6174120` every run: deterministic, recorded as its only class |
| `death` | vane save, `hp 0` at the vane, Game Over, Continue | 3 | **the same crash every run** (#175, 10.3); hash `71e1d80c3f` up to it in both gate runs. Since PR #190: PASS, hash `d05f81e7ab` |
| `death_quit` | the same, Quit game, OK | 2 | title reached, no crash, saves unchanged; hash `396a7cade2` both |
| `ssstress` | a save and a load, then 31 states to slot 1 with a load before the last | 1 | every save, load and reading in order, no temp file, address space and open files flat (10.4) |

No run landed in class B or later: the host load stayed at 2 to 9 (the SPEC's B run was at 15 to 30).

Wall time: vane 421 to 428 s, r7000 206 to 209 s, ss 196 to 198 s, ssfresh 39 s, death 153 s (to the
crash), death_quit 200 to 206 s, ssstress 214 to 295 s; `check all` about 25 minutes.

### 10.3 #175 reproduced on Linux: Continue after a Game Over crashed (fixed in PR #190)

**Since the fix (PR #190, BOOT_LOG 235) `death` passes:** Link comes back in his house (course 2 IndoorLight,
scene 0) with 12 of 12 quarter-hearts, as BOOT_LOG 159d describes. The route checks the course, the scene, that
he is not at the title's position and that he has hearts left (not how many). What follows is the record of the
runs before the fix.

Every `death` run (three: one experiment, two through the gate) crashes about 60 frames after
Continue, while the screen is black (Continue pressed at f=3604..3609, the Game Over screen fades out by
3660):

```
==== ALBW crash: SIGSEGV (invalid memory access)
  fault address 0x4654c5cc  pc 0x4654c5cc  sp 0x5900fa1c  frame 3668
  bad pc: jumped to memory that is not code
  return address [sp+0] (the caller): func_002FDCEC+0x33
  return address candidates on the stack: func_002FDCEC+0xc, func_0030C88C+0x6f, func_004CE004+0x131,
  func_004C77C8+0xc, func_004AD918+0x9, func_004EFCE8+0xd9, func_00518BCC+0x33, func_0049DA04+0x121,
  func_0049D774+0x7c, func_00556AE0+0x18, func_0048DD08+0xfa, func_0012ED94+0x97, func_0068AEE0+0x87
```

The same fault address and stack in every run: an indirect call from `func_002FDCEC` to a heap address
(not code), so the bug is in shared game code, not a Windows path. Not fixed here (the gate's job is to
catch it; the fix is PR #190). The death is made with `hp 0`; the game takes it as an
ordinary death (action 0x98 on the next frame, the normal Game Over menu), and the reporter's deaths were
in play, so the shortcut is unlikely to matter, but a death by damage was not tried (a spawned
`EnemySoldierGreen` next to Link did not attack within 2000 frames).

### 10.4 #163 and #68

- **#163 (save states stop being created, 32-bit Windows):** not reproduced on Linux i386: every save and
  load works, no failed or refused request, no temp file, no leak. `ssstress` reads the process's memory with
  the route step `mem`, taken by the game itself 10 frames after each save, when the save has freed its
  buffers, so every reading is like the others (a sampler outside the process could not tell a sample taken
  during a save from one after it; it is gone). The route warms up with one save, takes a baseline
  reading, loads, then saves 31 times (another load before the last) with one reading each. The run fails when the log's
  save, load and `mem` lines are not the route's steps in order (slots included), when any reading is more than
  `vm_growth_mb` over the lowest before it, when a quarter of the readings set a new high since the lowest (a slow leak that stays under
  the limit), or when one more file is open.
  - Seen (kB), a run without the warm-up: 1746988 before the first save, 1786792 after it, and exactly 1786792
    after each of the next 29. A load used to keep the state it read until the next load, +101 MB; since
    2026-12-22 it frees it before the loaded game goes on. The route itself: 1785628 at the baseline, 1786652
    after the load and each of 30 saves, 1792052 after the second load and the last save (+6.3 MB); 8 open files
    throughout. The build before that change fails the route: "address space grew 108 MB (limit 16 MB), from
    judged save 1 on".
  - The limit is 16 MB: above the 6 MB a clean run can add after a load, far below the two big buffers
    of a save (about 100 MB each). A leak that starts at any of the 31 saves is seen, also
    at the last. Not seen: one that stays under 16 MB in total and grows at fewer than 8 of the saves.
    A build with a deliberate leak (one compression buffer kept at the 11th judged save, one file at the 21st)
    fails: "address space grew 106 MB (limit 16 MB), from judged save 11 on", "open files grew from judged
    save 21 on".
  - While it saves, the game needs about 230 MB more for a moment (`VmPeak`: the uncompressed state and the
    `compressBound` buffer, about 100 MB each, and the picture). A
    32-bit process near its limit on Windows (2 GB of user space without `/3GB`, or a fragmented 4 GB one) can
    fail those allocations; `do_save` then says `Save state N failed: compression` or `cannot write state` in
    the log. The next step is the reporter's `albw.log`; `ssstress` prints `ALBW_PRESS` / `ALBW_ROUTE` to replay
    the stress by hand on Windows.
- **#68 (fairy revive / death wipe):** the death route's shots every 4 frames show the iris closing on
  Link from about f=3220 to a small circle at 3244 and to full black by 3252, 48 frames after the death,
  then GAME OVER from about 3460: it does not stop on Link, which matches the issue's comment ("goes too
  far and blanks out the whole screen"). A person has to judge it against the original game; the gate
  only provides the frames. The fairy revive itself could not be driven: a vane save patched with a fairy
  in bottle 1 (`0xC3` = 1, `0xDA` = 1, CRCs fixed) still went to Game Over with no `RESURGE`, so there is
  no `death_fairy` route yet (the bottle bytes, or the bottle owned flag, need checking first).
