# SPEC: Matched Decompilation Coverage: Re-gate What Ships, Then Promote on Evidence

| | |
|---|---|
| Status | **1.0 disposition (2026-12-20, [STATUS.md](../../STATUS.md#road-to-10)): Waves 1-2 and W0.1 DROPPED** (a coverage percentage has no player value; D6 is closed with no promotion waves). **Kept: only the live-defect fixes L1, L5 and L7 (3.5); none is done yet** (`tools/export_snapshot.py` still runs `llvm-nm` without `-g`, the `ld.lld -r` step in `tools/link.sh` writes no map, and there is no `ALBW_SMOKE_EXIT`). DRAFT rev 5 (2026-12-09): audited against `c2ec2a95`; review waves 1 (GPT 6.2 Sol), 2 (Gemini 4 Neon) and 3 (Fable 5.2) adjudicated; decisions D1-D5 taken, **D6 open** (Section 6). Update 2026-12-19: the D5 branch merged as PR #93 (`2939443d`): F1-F3, F5 and F6 (3.4) fixed, and F4's own-live-in and dropped-parameter checks added (`matched_abi.py` still reads `livein2.json`); the rest of this text is as audited at `c2ec2a95` |
| Base | `master` @ `c2ec2a95` (PR #90 merged: gated snapshot refresh to upstream `10a229df`) |
| Upstream reference | [7akeem0/albw-decomp-ai](https://github.com/7akeem0/albw-decomp-ai) @ `10a229df` (2026-11-29) |
| Related | PR #78 (`00513400` primary symbol), PR #87 (`003AB344` stack arg, `ctor_sweep`), PR #88 (`ss_convert` #79, `pmf_call_fix` gate, `--ghidra-alt` #64), PR #89 (`tanf` #69, `00339B54` `sret`), PR #90 (Phase 4 refresh), PR #93 (D5 fix, branch `fix/matched-abi-livein-00521060`, merged) |
| Decision owner | Sean |

All paths are relative to the repository root; links are written relative to this file. Line numbers
were checked against `c2ec2a95` and drift: prefer the named function when they disagree. *(verified)*
facts were re-derived from this checkout; *(reported)* facts come from the PR #90 Phase 4
classification or the D5 investigation and have no reproducible report in the repository yet.

**Guiding rule (Sean, 2026-12-09): a stable, accurate, clean code base, reached as cheaply as
possible.** No churn, no busywork. Wave 0 repairs what already ships and is unconditional. Any
coverage push after it is a separate decision (D6), taken on a measurement, not on a target.

## 1. Where coverage stands

After PR #90 the snapshot ([decomp/jobs.json](../../decomp/jobs.json), [decomp/README.md](../../decomp/README.md)) has **26,219** rows: **8,522** matched sources (`decomp/src/src/`) and **17,697** Ghidra fallbacks (`decomp/src/ghidra_fallback/`), covering 26,558 address entries and 26,218 distinct addresses *(verified)*.

Coverage is measured over **distinct function addresses**, not rows, and is **reported, not targeted**:

- **Manifest coverage:** distinct addresses owned only by matched rows: **8,497 / 26,218 = 32.4%** *(verified; 25 addresses also sit in a Ghidra row, L1)*.
- **Effective-link coverage:** addresses whose final-link body is a matched object. Strong `native/` definitions override `84` of the `1,859` new matches and `163` of the kept ones (decomp/README.md), so roughly `31.6%`.

Upstream `10a229df` reports **18,667 `honest`** functions *(verified against upstream's README status)*. The PR #90 classification puts **10,249** of them still on Ghidra fallback here *(reported)*:

1. **3,232 functions in 122 files owning more than one address**, excluded by the `users[e["path"]] == 1` filter in `main()` of [tools/build_decomp.py](../../tools/build_decomp.py) (lines 1545, 1556, 1563) and in `matched_sources()` of [tools/matched_abi.py](../../tools/matched_abi.py) (lines 425-429). Most are **twins** (one shape-matched text reused for several addresses, comment at line 1531), which keep per-address Ghidra versions by design; the rest are true multi-function translation units. Neither is planned here (Section 7).
2. **7,017 single-file functions**, reported as `5,267` never re-evaluated under the PR #90 gates plus PR #90's rejects (`1,411` compile/bind failures: `1,006` unresolvable nested Itanium names, `285` `no_primary`, `120` compiler errors; `188` `matched_abi.py` rejections). These parts sum to `6,866`; **`151` are unaccounted for**, and some rejects were path upgrades of already-matched functions, not backlog.

**The 5,267 are probably earlier failures, not untried candidates.** `main()` already tries every single-file `honest`/`hack` source (lines 1559-1565) and falls back to Ghidra only on a compile, bind, layout or ABI failure (lines 1612-1638). An unchanged upstream source that is still on Ghidra here most likely failed that pipeline when `9b615ded` was exported. This is an inference: upstream's `functions.json` is not in the checkout. W0.1 settles it before anything else is sized.

## 2. Why promote at all

What a matched source buys over a working Ghidra fallback:

- readable code with real types and names, for debugging and for the rare hand fix;
- removal of Ghidra-specific bug classes this port has hit repeatedly: uninitialised register stand-ins and fall-through tails ([tools/link.sh](../../tools/link.sh) lines 323-331, BOOT_LOG 137), float results typed `void`/`int` (x87 leaks, BOOT_LOG 89f), mistyped prototypes ([tools/proto_mismatch_scan.py](../../tools/proto_mismatch_scan.py));
- upstream's later fixes arrive by refresh instead of by hand.

What it costs:

- new i386 ABI hazards the gates demonstrably miss (Section 3; PR #90 shipped a crash plus 18 broken forwarders);
- a wider 64-bit gap: `3,775` of `4,335` layout-critical addresses already have no `ghidra_alt` file (decomp/README.md, `#64`);
- refused save states across every promoting minor release (D3);
- upstream churn: one refresh rewrote `892` already-matched paths and withdrew `12` matches (decomp/README.md);
- a Ghidra body that has been playtested is replaced by one that has not (`decomp/README.md`: the gates "do not prove a match behaves like the game").

**Conclusion.** Re-gating and fixing the 8,522 rows that ship today is worth doing regardless (Wave 0). A broad coverage push is worth doing only if W0.1 shows a real, cheap candidate set; otherwise promotion is **on demand**: a fallback is promoted when a bug is traced to its Ghidra text and upstream has an `honest` match, or when a refresh is needed for another reason. Sean decides which (D6).

Goals:

1. Make the matched rows that ship today correct on 32-bit Linux, Windows and `armhf`/Android, and keep them gated in CI.
2. Fix the live defects this audit found (3.5).
3. Add closed-loop crash smokes, git-tracked under `tools/replays/` (D1).
4. Measure the real promotion backlog (W0.1) so D6 is decided on data.

Non-goals: coverage targets; importing upstream `hack` or `asm_semantic` matches without an ARM-verified `native/` override; promoting twins or multi-function TUs; retiring `native/` overrides; x86-64 gameplay bring-up; cross-build save-state compatibility across a promoting minor release (D3; `ss_convert.c` refuses a state whose parked-stack functions changed; battery saves `Save_*.bin` stay compatible); a self-hosted CI runner (D2).

## 3. Taxonomy of observed regression risks

### 3.1 ARM byte-match (`armcc`) vs. native x86 (`clang` i386 `cdecl` / x86-64)

1. **Implicit live ARM register arguments.** Matched code omits a value that sat in `r0`-`r3` / `s0`-`s15`. Call side (a caller passes fewer registers than the callee's live-ins) is checked (`call_args`, `172` of `189` flags). **Definition side** (a definition declares fewer parameters than its own live-ins: `func_00521060()` with live-in `r0`, `func_00496FEC(char*)` with `r0, r1`) is **not checked**: the PR #90 crash class.
2. **Stack-slot and register-class mismatches that survive arg-count checks:**
   - `003AB344 -> 0018EDF8` (fixed in PR #87): `lv[0]` in an outgoing stack slot behind dummy `float` parameters; [tools/tests/stack_arg_hazard.py](../../tools/tests/stack_arg_hazard.py) detects C cases.
   - **Live on `master`:** [002A52D8_1.cpp](../../decomp/src/src/work8/sol2/variants/002A52D8_1.cpp) declares `func_002917A4(void*, f32, void*, int)` (line 30) and calls it (line 36); the effective callee is the native override [native/gameplay/func_002917A4.c](../../native/gameplay/func_002917A4.c) `(uint32_t, float*, uint8_t, float)`. Same ARM bytes, different i386 stack order. `proto_mismatch_scan.py` targets exactly this class (float/int position mismatches against the linked definition, native overrides included) but is not run as a gate.
   - **Dropped parameters pass:** layout checks compare `set(mm) & set(gm)` / `set(mm) & set(cm)` (lines 343, 407), so `()` vs `(int)` has an empty intersection.
3. **`sret` and prototype drift:** `00339B54 -> 004A1B9C` (fixed in PR #89); `parse_ir()` sees direct `@symbol(...)` calls only (`RE_CALL`, line 79).
4. **ARM semantic idioms:** `returns_this`, `boolret` narrowing, computing `__asm {}` blocks (`asm_semantic()`, lines 134-157), strict aliasing at `-O1`, NaN compare polarity (`00514B30`), inlined `atan2Idx` decoded backwards (BOOT_LOG 160c/160d), fall-through tails (`tools/fallthrough_bin.py`). Float results typed `void` are repaired automatically on i386 (`tools/x87check.py --patch`, link.sh lines 297-304).
5. **Three float environments.** The original runs every thread with `FPSCR = 0x03000000` (`FZ` + `DN`; `func_00106314`). The port's `albw_fp_set_3ds_mode()` ([native/sdk/os.c](../../native/sdk/os.c) lines 44-57) sets `FTZ` without `DAZ` on i386/x86-64 (BOOT_LOG 149) and is deliberately a **no-op on ARM** (IEEE). Denormals and NaN payloads legitimately differ between all three.
6. **ARM-ABI pointer-to-member functions:** [tools/pmf_call_fix.py](../../tools/pmf_call_fix.py) rewrites translation units, deliberately not headers, because a header PMF may hold an x86-layout value built by host or compiled C++ code (docstring, lines 16-19).

### 3.2 Linker, symbol-binding and memory-identity hazards

1. **Wrong primary symbol (`pick_primary()`, lines 790-823):** PR #78's `Owner_00513400::count()`; the `min(named, key=len)` fallback (line 816) still guesses.
2. **Unowned extra globals and shadowing:** `001CB7F8` defining `func_001CB798`, `0054CDD4` defining `func_0054CE64`, 4 matches shadowed in link order (Phase 4).
3. **All decomp exports are weak** (`build_one()`, lines 987-1022), Ghidra objects too, so between two decomp objects **link order** decides; `tools/link.sh` later adds aliases, native overrides, `returns_this` thunks and `boolret` adapters. A symbol list cannot show which body binds.
4. **Private `.bss`/`.rodata` instead of `data_<ADDR>`:** `005582E8` (plus `003E2134`, `005B9CBC`). `build_one()` localizes every defined data symbol `canon_ref()` does not map (lines 975-986), including C++ `_ZTV`/`_ZTI`/`_ZTS`/`_ZGV` and class statics.
5. **`canon_ref()` (lines 740-756)** decides data vs code by address range; naive extension to `_ZN...`, `_ZTV..._<ADDR>` or `ct<ADDR>`/`dt<ADDR>` can bind a type-tag address. A game vtable pointer is the `_ZTV` symbol **+ 8** (the address point).
6. **Address-map conflicts (resolved in PR #93):** at `c2ec2a95`, `133` of the `309` EU addresses in [native/extra_functions.json](../../native/extra_functions.json) were already starts in [decomp/eu_usa_map.json](../../decomp/eu_usa_map.json) (`128` naming a different USA function), and `gen_data.load_fn_of()` let the extra file win. PR #93 (`2939443d`) removed those 133 entries, and `gen_data.load_fn_of()`, `build_decomp.py` and `returns_this.py` now keep the map's name on a collision (`setdefault`). The file now has `176` entries, none of them a map start *(verified at `090ecbd5`)*; `ExtraFunctionsNoMapCollision` in [tools/tests/decomp_tools_test.py](../../tools/tests/decomp_tools_test.py) (host suite `decomp_tools`) fails on a new collision, a duplicate EU start, or an extra USA name that is also a map name.

### 3.3 Platform and compatibility

1. **`layout64` gap (`#64`):** `560` of `4,335` layout-critical addresses have a `decomp/ghidra_alt/` file. `export_ghidra_alt()` ([tools/export_snapshot.py](../../tools/export_snapshot.py) line 91) **deletes and rebuilds** the directory from its input.
2. **Sanitizer reach:** `ALBW_SANITIZE=1` instruments the native layer only; "the decompiled objects stay uninstrumented" ([tools/link.sh](../../tools/link.sh) lines 36-39), and the fixed `.albw_*` section addresses are dropped (lines 270-276). A dropped argument inside decomp code is invisible to ASan, and `build/albw-san` is not the shipped layout.

### 3.4 PR #90 `DungeonEast3` post-mortem (D5)

Windows playtest of PR #90 crashed (`0xc0000005` in `_Z8f_521064P8S_521064+0x4`, read of `0x3a0`) via `func_00521064 <- func_00521060`. The fix lands on `fix/matched-abi-livein-00521060`.

| # | Finding | Gate |
|---|---|---|
| F1 | `00521060` is `mov r0, r0` falling through into `00521064: ldr r0, [r0, #0x39c]`; PR #90 promoted [00521060.cpp](../../decomp/src/src/work8/lead/matched_1020/00521060.cpp) as `extern "C" void func_00521060(){ func_00521064(); }`, dropping `r0`. *(verified)* PR #90 added exactly **18** such forwarders; **all 18** have own live-in `final: ["r0"]` and callee `final: []`. | own-live-in check; F3 |
| F2 | [00496FEC.c](../../decomp/src/src/work8/lead/matched_1020/00496FEC.c) passes an uninitialised `void* heap;` (standing in for live-in `r1`) to `func_0010CEE0(0x22, heap, 4)`. *(verified)* | own-live-in check |
| F3 | [livein.py](../../native/robust/tools/livein.py) trusts Capstone `regs_access()`, which drops the memory base register when it equals the destination. *(verified: Capstone 5.0.1 gives `ldr r0, [r0, #0x39c]` reads `[]`, writes `['r0']`; `livein3.json` records `00521064` as `final: []` with `proven` and `sure` both true)* `livein2.py` already patches other Capstone errors (`summarize_fixed()`, lines 61-112); add base/index reads for `ldr`/`str`/`ldrd`/`strd`/`vldr`/`vstr` (incl. writeback) there, unit-test it, regenerate `livein2.json` and `livein3.json`, publish the diff. | red test; diff report |
| F4 | `matched_abi.py` has no own-live-in check and no dropped-parameter check (`set(mm) & set(gm)`). It also reads `livein2.json` (line 50), missing `livein3.json`'s float-register fixes. | G1.2 |
| F5 | `RE_DEFINE` (line 78) is non-greedy, truncating at the first `)` (`dereferenceable(64)`) *(verified)*; **1,988** C++ definitions miscounted *(reported)*. | balanced parsing (existing `split_top()`, line 82) + tests |
| F6 | The `133` EU conflicts (3.2 item 6). | done in PR #93: entries removed, map name wins, `ExtraFunctionsNoMapCollision` asserts zero |
| F7 | `6` PR #90 functions (`004E25B8`, `00521100`, `00555CFC`, `0056F89C`, `00325004`, `00383DF8`) and `27` `9b615ded` functions (`00361774`, `00556A04`, `00112D6C`, ...) flagged by the corrected checks, under triage *(reported)*. | re-gate (W0.4) |

Lesson: two independent errors reinforced each other, and the live-in data's own confidence flags did not catch it. Every gate needs a **red test from a real past crash**, and must **fail closed** on inputs it could not analyse.

### 3.5 Live defects found by this audit (fix in Wave 0)

| # | Defect | Evidence | Fix |
|---|---|---|---|
| L1 | Snapshot export sweeps **local** `func_<ADDR>` helpers into `jobs.json` | `export_snapshot.py` lines 129-140 run `llvm-nm -A --defined-only` without `-g`. *(verified)* `jobs.json` has **11** multi-address matched rows (e.g. `0054CEC0.cpp` claims `0054CE64`), **33** duplicate addresses involving matched rows, and **25** addresses in both a matched and a Ghidra row | `-g`; rebuild those rows; host-test assertion: each address in exactly one row |
| L2 | `boolret.py` small-return adapters skip **3,419** of 8,522 matched rows | [tools/boolret.py](../../tools/boolret.py) line 168 takes the address from a `func_<ADDR>` object basename *(verified)* | take addresses from `jobs.json`; report how many adapters appear |
| L3 | Raw PMF calls in decomp headers used by matched TUs | e.g. `decomp/src/src/work7/gpt22/range.h` line 84 `(owner->*method)(p)` | triage each reachable site by where the PMF value comes from; fix the ARM-data ones |
| L4 | Keepalive presents advance every frame-counted step | [native/sdk/gfx.c](../../native/sdk/gfx.c) line 412 presents every 100 ms without a new game frame; `present_now()` -> `plat_end_frame()` -> `g_plat_frames++`. Replay consumes a step per change (qol_plat.c line 298); route `at`, `wait`, `press` count it too (platform.c lines 2599-2616) *(verified)* | **measure first:** log keepalive presents per smoke run on `build/albw`. Only if they occur during a smoke, add a game-frame counter for replay, route and `ALBW_SS_AT`, and re-time `tools/route_vane.sh` / `tools/robust_battery.sh` in the same change |
| L5 | The link map cannot say which object won a weak symbol | `tools/link.sh` lines 198/204 run `ld.lld -r` into `albw_game.o` without `-Map` | add `-Map=$B/albw_game.map` |
| L6 | 002A52D8 ABI mismatch (3.1 item 2) and the 18 forwarders (F1) | — | fall back or fix with the D5 branch |
| L7 | A failed route or replay never fails the process | `route: FAILED` clears the route and the game keeps running (platform.c lines 2624, 2634); a replay divergence quits through `_exit(0)` | `ALBW_SMOKE_EXIT=1` (G2.1) |

## 4. Prevention architecture

### 4.1 Static and link-time gates

**Rules for every gate.** (1) A committed fixture in `tools/tests/` shows it going red on its incident. (2) Fail closed: every expected address gets a disposition (`checked`, `flagged`, `allow-listed: <reason>`, `not analysed: <reason>`); any `flagged` or `not analysed` outside the reviewed allow-list exits non-zero. (3) Each gate is *CI* (ROM-free, in [host-ci.yml](../../.github/workflows/host-ci.yml) via `tools/run_host_tests.sh`) or *local* (needs a ROM or a full link).

**Wave 0 gates (protect what ships):**

- **G1.2 `tools/matched_abi.py` v2 (*CI*).**
  - D5 fixes, each with a red fixture (`00521060`, `00496FEC`, a `dereferenceable(64)` definition).
  - Input switched to `livein3.json`.
  - *Rule:* a definition or call fails when it has fewer argument slots (counting hidden `this`/`sret`) than **either** the effective callee's Ghidra prototype **or** its live-in argument registers `final[a] & ARG_REGS`. No automatic exemption: `livein3.json`'s `proven`/`sure` flags are true for nearly every entry (`proven` 26,214 of 26,221; `sure` false for 8) and were true for the mis-analysed `00521064`, so they discriminate nothing. Real exceptions (an input Ghidra invented) go on the hand-reviewed allow-list. An address missing from `livein3.json` is `not analysed`.
  - *Snapshot mode:* `matched_abi.py --snapshot decomp` reads `decomp/jobs.json`; stages committed sources and `decomp/include` with `build_one()`'s defines; caches IR by content hash + clang version (`actions/cache`). Ghidra prototypes come from a committed `decomp/ghidra_sigs.json` (prototype strings only) generated by `tools/export_snapshot.py` from the dump precedence and `SIG_OVERRIDES` the build uses (`tools/build_decomp.py` lines 330-337). Full sweep on `master`; on PRs, only rows whose sources, headers or callees changed.
  - Flags are attributed to the `caller` `parse_ir()` records, not to every owner of the file.
- **`tools/proto_mismatch_scan.py` (*local*, blocking for snapshot PRs).** It already compares every declared prototype with the linked definition, native overrides included. First confirm it flags `002A52D8` (L6), then require `0` unreviewed mismatches. This replaces any native-override IR extraction in CI.
- **Snapshot hygiene (*CI*):** each address in exactly one `jobs.json` row (L1); no `extra_functions.json` entry on a map start (F6, done in PR #93: `decomp_tools` suite).
- **Link map (*local*):** L5, plus `missing_primary` (computed by `build_one()`, line 1033) added to `report.json` and required empty.

**Wave 1 entry gates (only if D6 opens a promotion wave):**

- **G1.1 final-link binding** (`tools/check_decomp_link.py`): `objs.txt` -> `build/albw_game.map` -> `build/albw.map` proves the intended body bound `func_<A>`, `func_<A>__impl`, `func_<A>__bool` for every address; no new `build/stubs.c` entries; no new private named data from a matched object.
- **G1.4 `ghidra_alt/` by address set (`#64`):** a promotion that `layout_check()` (line 459) flags for x86-64 writes `ptr32_rewrite()` of the **retiring** fallback file to `decomp/ghidra_alt/<ADDR>.c`; `export_ghidra_alt()` merges by address instead of `rmtree`; a committed `decomp/ghidra_alt.txt` is asserted by [tools/tests/ghidra_alt_test.py](../../tools/tests/ghidra_alt_test.py).
- **`ALBW_STRICT_FALLTHROUGH=1`** for links that promote ([tools/link.sh](../../tools/link.sh) lines 323-331).

**Wave 2 gate:** **G1.3 nested Itanium names** in `canon_ref()` / `pick_primary()`: a new name pattern is accepted only with a name-to-address rule checked against the object's relocations (vtables via the `_ZTV` + 8 address point); `pick_primary()` returns `None` instead of `min(named, key=len)` when ambiguous; positive and adversarial negative tests in [tools/tests/decomp_tools_test.py](../../tools/tests/decomp_tools_test.py).

### 4.2 Crash smokes (`tools/replays/`, D1; *local*)

**What exists.** `ALBW_ROUTE='step;step;...'` ([native/platform/platform.c](../../native/platform/platform.c) lines 2445-2470, `route_step()` line 2498) is **closed-loop**: `goto X Z` steers by Link's real position, `scene COURSE SCENE POINT` warps (course names and room counts in `dbg_courses[]`, [native/platform/debugtools.c](../../native/platform/debugtools.c) line 20), plus `press`, `hold`, `wait`, `at`, `save`/`load` (host save states), `log`, `quit`. `tools/route_vane.sh` and `tools/robust_battery.sh` already drive it, with an outer `timeout`. `ALBW_RECORD`/`ALBW_REPLAY` (open-loop input scripts, [native/platform/qol.c](../../native/platform/qol.c)) drifted in practice (DIDNT_WORK iteration 17) and are **not used** for smokes.

**Design.** Every scenario is a route file `tools/replays/<scenario>.route` (one step per line, `#` header comments `# scenario:`, `# rom: sha256=`, `# recorded-at: <commit>`; joined with `;` by the runner). Routes need no save fixtures, tolerate timing, and are written by hand, never derived from game data.

| Scenario | Coverage |
|---|---|
| `S1_boot_newgame` | static constructors, title, file select, new game, first steps |
| `S4_dungeoneast3` | `scene DungeonEast 3 0`, then `goto` through the PR #90 crash area |
| `S6_menus_savestate` | bottom screens, pause menu, route `save`/`load` |
| `S_sweep` | generated by `tools/replay_smoke.sh` from `dbg_courses[]`: `scene <course> <room> 0; wait 300` for every room (about 220), then `quit`; catches load and actor-init crashes everywhere with no authoring |

- **Red proof:** S4 qualifies only after it reproduces the `DungeonEast3` crash on `c2ec2a95` (on `build/albw` or `ALBW.exe`) and passes on the D5 fix; if Linux cannot reproduce it, the PR says so and S4 runs on `ALBW.exe`.
- **Build:** smokes run on `build/albw` and, for gameplay changes, `ALBW.exe`. `build/albw-san` is used only for `native/` changes (3.3 item 2).
- **Pass/fail:** `ALBW_SMOKE_EXIT=1` (small Wave 0 code change) makes `route: FAILED`, an unknown route step, and a replay divergence, stop or unreadable file exit with status `4` through the shutdown path (`3` is `ALBW_EXIT_BAD_ROM`); route `quit` exits `0`. The runner wraps each run in `timeout` (as `tools/route_vane.sh` line 47 does) and also fails on `ERROR: AddressSanitizer`, `runtime error:` or `CRASH` in stderr. **A crash fails the run even if a re-run passes.**
- **Pinned environment:** `ALBW_NO_POPUP=1`, `ALBW_NO_UPDATE_CHECK=1`, `ALBW_PLAYER_NAME`, `ALBW_AUDIO=0`, `ALBW_NO_PREWARM=1`, `ALBW_NO_STARTUP_PREWARM=1`; `ALBW_ROMFS_DIR`, `ALBW_INPUT_CFG`, `ALBW_TEXTURE_PACK` unset; a pinned `layout.cfg`.
- **Isolation (`tools/replay_smoke.sh`):** a fresh temp dir for `HOME`, `XDG_CONFIG_HOME`, `XDG_DATA_HOME`, `XDG_STATE_HOME`, `XDG_CACHE_HOME`, `ALBW_DATA_DIR`, `ALBW_STATE_DIR`, `ALBW_SAVE_DIR`, `ALBW_LAYOUT_CFG`, `ALBW_PROGRAM_CACHE`, `ALBW_PROGRAM_BIN`, `ALBW_SHOT_DIR`; explicit `ALBW_ROM` (hash checked against the header); one instance at a time (on Windows, no running `ALBW*` process; AGENTS.md §7).
- **Files:** `.gitattributes`' `* text=auto eol=lf` already covers them; `run_host_tests.sh` adds `.route` to `TEXT_EXT` (line 98) for the CR tripwire.
- **Blind spots:** combat, bosses and the credits are not reachable by routes (no route step wins a fight); rumble needs a controller (AGENTS.md §4) and stays with host tests.

### 4.3 Rollout

| Wave | Scope | Exit |
|---|---|---|
| **Wave 0** (unconditional) | **W0.1** one measurement script: compile and bind the `5,267` and the PR #90 rejects with nothing promoted, tally by failure class (compile, bind, nested name, `no_primary`, layout, ABI, asm), reconcile the `151`. **W0.2** D5 branch: F1-F5 with red tests, `livein2/3.json` regenerated with diff. **W0.3** live defects L1-L7 (L4 measured first); AGENTS.md §6's "13 always-on suites" corrected to 17. **W0.4** G1.2 in CI over all 8,522 matched rows; `proto_mismatch_scan.py` clean; F6 and F7 triaged (flagged rows fall back). **W0.5** S1, S4, S6 and the sweep pass. | all CI gates green on `master`; smokes pass on `build/albw` and `ALBW.exe`; W0.1 report attached to D6 |
| **Wave 1** (only if D6) | single-file candidates W0.1 shows can pass, in batches of 500-1,000 by subsystem | Wave 1 entry gates met; per-batch yield reported |
| **Wave 2** (only if D6) | a reject class W0.1 shows is large and mechanically fixable (likely G1.3 nested names, `1,006`) | each class fix has a red fixture |

No coverage percentages are forecast: they are computed from W0.1 and after every batch, and Sean can stop a wave when its marginal yield drops.

**Bisection.** A failing promotion batch is split by coherent promotion groups (an address's source, its headers and metadata, its map entries), each step built in its own output directory. Preconditions: the baseline passes; the candidate fails 3 of 3 with one failure signature. This is a short script, written when the first batch fails.

**Release cadence (D3).** Promotions land on `release/v0.N` staging branches and ship only in minor releases (`VERSION` is `0.4.1`); `host-ci.yml` gains `release/*` push branches when the first one is created. Patch releases carry no promotions but may **demote** a bad one. Minor release notes say save states from the previous minor may be refused; battery saves carry over. Before a minor release: Linux and Windows smokes, an Android build, and an `armhf` build with S1 on ARM hardware (D4).

## 5. Acceptance matrix

*CI* rows run in GitHub Actions; *local* rows are recorded with the tested SHA in the PR body ([.github/pull_request_template.md](../../.github/pull_request_template.md)).

| Check | When | Where | Required result |
|---|---|---|---|
| `bash tools/run_host_tests.sh` (17 always-on + 2 conditional suites) incl. snapshot hygiene | every PR | CI | `0` failed |
| MinGW compile of `windows/loader.c` | every PR | CI | exit `0` |
| `matched_abi.py --snapshot decomp` | Wave 0+ | CI | `0` flagged / not analysed outside the allow-list |
| `git diff --check <base>...HEAD` | every PR | local | exit `0` |
| `build_decomp.py --snapshot decomp` + `tools/link.sh`; `proto_mismatch_scan.py` | snapshot or native PRs | local | clean link; `never_blocks`, `.dynsym`, `gen_ssmap` pass; `0` unreviewed mismatches; `0` missing primaries |
| `bash windows/build_windows.sh` | Windows-relevant PRs | local | `imports, all provided` |
| `tools/replay_smoke.sh` (S1, S4, S6, sweep) on `build/albw` and `ALBW.exe` | gameplay-affecting PRs (Wave 0+) | local | all pass as defined in 4.2 |
| `ALBW_SANITIZE=1 tools/link.sh` + smokes on `build/albw-san` | `native/` changes | local | no sanitizer report |
| G1.1, G1.4, `ALBW_STRICT_FALLTHROUGH=1`, `--arch x86_64` snapshot build | promotion PRs (Wave 1+) | local | intended binding everywhere; every `ghidra_alt.txt` address covered |
| Android build; `armhf` build + S1 on ARM hardware | minor releases | local | builds; S1 passes |

## 6. Decisions (Sean)

- **D1: smokes are git-tracked under `tools/replays/` (decided).** Route scripts only, zero ROM bytes; closed-loop `scene` routes remove the need for save fixtures.
- **D2: no self-hosted runner (decided).** GitHub Actions runs only ROM-free work: `tools/run_host_tests.sh` (incl. snapshot hygiene), the MinGW loader compile, and `matched_abi.py --snapshot`. Builds, links and smokes are developer-run and recorded through the PR template.
- **D3: batch promotions into minor releases (decided)**, when promotions happen at all (4.3).
- **D4: ARM hardware (decided: research and recommend).** 6.1.
- **D5: PR #90 merged (`c2ec2a95`); the crash fix lands on `fix/matched-abi-livein-00521060` (decided; merged as PR #93, `2939443d`).** No promotion merges before W0.2-W0.4 are green.
- **D6 (open, decide after W0.1): promotion policy.** (a) **On demand** (recommended unless W0.1 shows a large, cheap candidate set): a fallback is promoted only when a bug is traced to its Ghidra text and upstream has an `honest` match, or a refresh is needed anyway. (b) **Measured waves:** Waves 1-2 run in batches, stopped when marginal yield drops.

### 6.1 D4: ARM hardware recommendation

**Requirements.** The `armhf` build ([tools/link.sh](../../tools/link.sh) lines 10-18, [tools/build_decomp.py](../../tools/build_decomp.py) line 41) is ARMv8 AArch32 hard-float on a 64-bit kernel. It needs cores with **AArch32 at EL0** (`CONFIG_COMPAT`; mixed systems list capable cores in `/sys/devices/system/cpu/aarch32_el0`) and, for the full game, a **32-bit** Mesa driver offering **OpenGL 3.3 core or ES 3.2** ([native/platform/platform.c](../../native/platform/platform.c) lines 1063-1065). Float parity is not a reason to buy hardware: the `armhf` port runs IEEE on purpose (3.1 item 5); ARM11 float semantics, if ever needed, come from Unicorn with `FPSCR = 0x03000000` on x86.

**AArch32 at EL0:** yes on Cortex-A55, A72, A76, A77, A78, X1, A710, A510 r1p0+ and Neoverse N1, N2, V1; no on Cortex-A715, A520, X2 and later, Neoverse V2, V3, N3 and Apple M-series. The Raspberry Pi 5 (A76) runs AArch32; its blocker, like RK3588's, is the GPU (Mesa V3D and Panfrost expose GL 3.1 / ES 3.1).

| Option | AArch32 EL0 | GPU for the full game | Price (Dec 2026) |
|---|---|---|---|
| Unicorn / `qemu-arm` on x86 | emulated | none | free |
| GitHub `ubuntu-24.04-arm` runners | Neoverse N2 yes, newer hosts no (Halide #9752) | none | free for public repos |
| **Radxa Dragon Q6A** (QCS6490: A78 + A55; Adreno 643) | all cores | Freedreno GL 4.5 / ES 3.2; 32-bit accelerated SDL unverified | $149.99 (6 GB); sold out when checked |
| Raspberry Pi 5 (4x A76) | yes | V3D GL 3.1 / ES 3.1 | $110 (4 GB) |
| AYN Thor (Snapdragon 8 Gen 2) | some cores | Freedreno: works today | owned |

**Recommendation: buy nothing now.** Keep the AYN Thor as the `armhf` release reference. If an always-on headless `armhf` box becomes a bottleneck, buy a Radxa Dragon Q6A (6 GB) when in stock, after confirming on the chosen image that `aarch32_el0` lists all cores and a 32-bit SDL program gets a GL 3.3 core or ES 3.2 context on `FD643` (not `llvmpipe`). A Raspberry Pi 5 is the fallback for CPU-side `armhf` builds only.

Sources: Arm Cortex-A76/A78 TRMs; Arm KA006014; Linux kernel docs, *Asymmetric 32-bit SoCs*; M. Juszkiewicz, *AArch64 cpu cores information table*; GitHub discussion #127102 and halide/Halide#9752; Mesa docs (Freedreno, Panfrost, Zink); Igalia EOSS 2024 and Phoronix (Pi 5 V3D); Raspberry Pi 5 product brief; Radxa Q6A docs, Allnet store, CNX Software; Unicorn 2 ARM CPU models.

## 7. Deliberately not built, and risks

Not built unless a measured need appears (one line each, so nobody rebuilds the reasoning):

- **Multi-function TUs (formerly Wave 3).** If ever: an explicit per-address symbol map in `jobs.json`; vtables/RTTI/class statics covered by G1.3; TUs with more than one static constructor excluded (`static_init()`, lines 826-838, binds one); a TU with any flagged or missing primary falls back whole; an assertion that each aliased symbol's value is 0 (objects use `-ffunction-sections`, line 848). No per-function fallback.
- **`native/` override retirement (formerly Wave 4)** and the Unicorn ARM-vs-x86 differential harness it would need (formerly G2.2); the ROM-free `qemu-arm` same-source variant.
- **Open-loop replays** (`ALBW_REPLAY` scenarios, `replay_lint`, multi-run qualification) and a fixed-seed RNG switch: routes replace them.
- **Hand-written boss and endgame routes:** not writable with route steps; the sweep covers loading.
- **A general bisection tool** with delta debugging.
- **Native-override IR extraction in CI:** `proto_mismatch_scan.py` covers it locally.
- **New hardware** (D4).

Risks: gate false positives shrink yield (allow-lists carry reasons; growth reported); route upkeep after intended behaviour changes; `ghidra_sigs.json` is Ghidra output derived from the game, like the committed fallbacks (prototypes only); the *(reported)* counts are re-derived in W0.1 before D6.
