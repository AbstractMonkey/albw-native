# SPEC: 120 / 144 FPS & VRR Frame Interpolation

| | |
|---|---|
| Status | DRAFT rev 2 (2026-12-10): audited against `origin/master` @ `2939443d`; wave 1 adversarial review (Claude Fable 5.2 Max) adjudicated (all 5 Critical, 10 Major, and Minor findings resolved); awaiting wave 2 review (GPT 6.2 Sol xhigh) |
| Base | `origin/master` @ `2939443d` |
| Related | [ISSUES_TRIAGE.md](../../ISSUES_TRIAGE.md) Issue #3 ("120+ FPS"), PR #49 (unified 60 Hz pacing & dual-motor rumble), PR #71 (MTSDF pause UI & OSD), PR #80/#88 (`ss_convert` & RomFS protection), v0.4.1 (`GL_HIDDEN` `.dynsym` & `video_driver.h`), `qol_plat.c` (`ALBW_RECORD` / `ALBW_REPLAY`) |
| Decision owner | Sean |

All paths are relative to the repository root; links are written relative to this file. Line numbers
were verified against `2939443d` and may drift: prefer the named symbol when they disagree.
*(verified)* facts were checked directly in source; *(unmeasured)* timings/budgets require Linux /
Windows / Android runtime instrumentation in the Pre-Phase and Phase 0 PRs before locking shipping
refresh ceilings.

**North Star Goal:** Buttery-smooth, responsive high-refresh gameplay (**120 Hz, 144 Hz, 165/240 Hz,
and VRR**) with **minimal input-to-photon latency** (equal to or *lower* than today's 60 Hz port!)
and **microscopic, rock-steady frame times**, while keeping ALBW's fixed **60 Hz** simulation
determinism, audio sync, input record/replay, and cross-version save-state compatibility 100%
intact.

---

## 1. Executive Summary & Revised Architecture

**Two-Stage Strategy:**

1. **Pre-Phase Prerequisite (Independent Latency Win): Render-then-Present at 60 Hz.**
   Today's `func_00322460` frame loop sleeps and presents frame `k - 1` *before* running
   `nngxRunCmdlist` (`kick`) for frame `k`, baking a full 16.67 ms 3DS GPU pipeline delay into
   every tick (`~21-23 ms` input-to-swap today). Executing list `k`'s render-only commands at the
   first `render_scanout(0)` call (leaving `present_maybe`, `wait_vblank`, and `plat_end_frame`
   byte-identical, and leaving completion callbacks/bookkeeping to the real `nngxRunCmdlist`)
   eliminates ~16.67 ms of latency even at **60 Hz (`~6.5 ms` input-to-swap)** and makes
   `curr_frame == frame k` at present time so 120/144 Hz interpolation delivers **~7.5 ms first
   visible / ~16 ms full response** — strictly faster than today's 60 Hz!
2. **Phases 0–3: Sandboxed Op-Stream Capture & In-Stream-Tagged Interpolated Replay.**
   Implemented in host-only `native/render/interp.{h,c}` + `render_replay_begin()/end()` sandbox
   in [native/render/render.c](../../native/render/render.c) + minimal in-stream `ROP_EXT` owner
   tags across just 6 native producers + Locked / Free dual-clock pacing in
   [native/platform/pacing.h](../../native/platform/pacing.h) and
   [native/platform/platform.c](../../native/platform/platform.c).

Key architectural shifts from rev 1 (incorporating Wave 1 Fable 5.2 Max review):

- **Sandboxed, zero-side-effect replay (C1):** Replay renders exclusively into **twin surfaces /
  scratch display images** with full `R` + `h3d` + `fraglight` state snapshot/restore. Real
  display buffers remain untouched: `alpha == 1.0` scans out the real buffer with **zero replay**
  (120 Hz costs 1 replay/tick, not 2!), and `ALBW_SHOT` / PBO readers are 100% phase-independent.
- **Strict no-validate / no-upload replay (C2):** Replay never hashes or reads live 3DS RAM
  (`bind_unit`, `vtx_upload`, `ibuf_upload` disabled in replay mode); transient `R.attr` and
  `H3dVtx.dynamic` bytes are uploaded **once at capture** into a frame-owned GL buffer and drawn
  `n` times.
- **Zero save-state regressions by construction (C3):** `native/sdk/gfx.c`'s parked-stack
  functions (`present_maybe`, `wait_vblank`) stay **byte-identical**. Capture hooks live inside
  `render.c` (`render_exec_cmds`, `render_fill`, `render_transfer`, `render_block_copy`,
  `render_scanout` — all already in `never_blocks[]`). Every modified producer is added to
  `never_blocks[]` in the same PR, and **every phase** is gated on loading a previous-release
  busy-3D save state.
- **In-stream `ROP_EXT` owner tags + register classification + root-relative skinning (M1/M2/M3/M8/M10):**
  Replaces fragile `cmd_addr` sidecars and 14 producer hooks with a 2-word ignored `ROP_EXT` tag
  that survives `memcpy`, `ROP_CALL`, caching, and save states; eliminates all hooks in
  `func_005683D0`, `func_00568224`, `func_00565204`, `func_00170378`, `sdk/light.c`, and
  `sdk/eft.c`.
- **Two clean pacing modes + mid-tick housekeeping deferral (C5/M4/M5):** Splits pacing into
  **Locked** (display-driven integer `n` or locked `5:12` at 144 Hz, zero drift on 143.855 Hz
  panels) and **Free** (VRR / VSync-off integer multiple of 60 Hz inside the panel's VRR range),
  keeps the entire sub-frame loop inside `albw_sched_block_begin/end`, defers prewarm/GC/title
  housekeeping to mid-tick idle slots, and drops sub-frames before slipping a 60 Hz tick.

---

## 2. Non-Negotiable Repository Invariants

Every PR must preserve all verified repository invariants ([AGENTS.md](../../AGENTS.md)):

1. **Save-State Static Exclusion ([tools/gen_ssmap.py](../../tools/gen_ssmap.py) lines 23–31):**
   - Excluded (host-side): `/native/platform/*`, `/native/render/*`,
     `/native/audio/(output|fx|mixer)\.o$`,
     `/native/runtime/(prof|crash|fatal|entry|lowmem|savestate|ss_ctx|ss_convert|pmem)\.o$`,
     `/native/sdk/(os|gfx|fs|memory|snd|light)\.o$`, `/native/assets/*`.
   - Saved in save states: `/native/sdk/{h3d,eft,lyt,prim,gr,h3d_fog}.o`, `/native/game/*`,
     `/native/gameplay/*`, all decompiled objects (`MAX_STATIC_RANGES = 248`).
   - **Rule:** Zero new static variables (not even cached `getenv` statics, per
     [native/SAVESTATES.md](../../native/SAVESTATES.md) line 54) in saved modules. All
     interpolation caches/tables/arenas live in `native/render/interp.c` and `native/platform/`.
2. **Save-State Binary Serialization Stability:**
   - `render_pool_export()` ([native/render/render.c](../../native/render/render.c) line 4676)
     serializes `ROp` via `op_len()`; `h3d_ss_state()` ([native/render/h3d.c](../../native/render/h3d.c)
     line 435) saves blob/vertex registry pointers (index buffers are dropped on load);
     `light_ss_export()` ([native/sdk/light.c](../../native/sdk/light.c) line 97) serializes
     `sizeof(Side)` (`LSD1`); `albw_gfx_ss_write()` serializes `sizeof(G)`.
   - **Rule:** Never alter `sizeof(ROp)`, `H3dVtx`, `struct Side`, or `struct G`.
3. **Parked-Thread Byte-Identity & `never_blocks[]` ([AGENTS.md](../../AGENTS.md) §2):**
   - `albw_ss_frame_point`, `do_save`, `plat_end_frame` ([platform.c:3325](../../native/platform/platform.c)),
     `present_maybe` ([gfx.c:398](../../native/sdk/gfx.c), which inlines `static present_now` at
     line 352), and `wait_vblank` ([gfx.c:1650](../../native/sdk/gfx.c); active pacing uses
     `wait_vblank_paced` at line 1677) MUST remain **byte-identical** on Linux and Windows builds
     (verified via `llvm-objdump -d` / hash check, not just prologues!).
   - Every newly added or modified non-blocking helper/producer must be added to `never_blocks[]`
     ([ss_convert.c:759](../../native/runtime/ss_convert.c)) in the **same PR** that edits it and
     verified `nm` count `== 1` in both `build/albw` and `build/win/albw`.
   - Every PR from Pre-Phase onward must pass a **legacy save-state load gate** using a state
     saved by the previous release in a busy 3D scene.
4. **Weak-Hook & Exported-GL `.dynsym` Hygiene ([AGENTS.md](../../AGENTS.md) §1, §3):**
   - Never declare bare undefined `__attribute__((weak))` symbols; always supply weak default
     bodies where optional. Add `render/interp.c` to [native/render/test/build.sh](../../native/render/test/build.sh)
     (auto-picked up by [tools/link.sh:126](../../tools/link.sh)). Zero `albw_*`/`interp_*` stubs
     in `build/stubs.c`.
   - All GL function pointers in `interp.c` remain `static` / `GL_HIDDEN` (zero exported
     `gl*`/`egl*`/`glX*` symbols in `.dynsym`, enforced by `tools/link.sh`).
5. **Cross-Platform & Windows Loader Invariants ([AGENTS.md](../../AGENTS.md) §4):**
   - Pure OpenGL 3.3 Core + OpenGL ES 3.2 (Linux x86/armhf, Windows `ALBW.exe` + `SDL3.dll`,
     macOS, Android). All non-weak `UND` symbols in `build/win/albw` verified against
     [windows/loader.c](../../windows/loader.c) and `SDL3.dll`.
6. **Once-Per-Tick Side Effects & Cooperative Scheduling:**
   - `albw_ss_frame_point()`, `shot_maybe()`, `prof_frame()`, `plat_rumble_frame()`,
     `plat_qol_input()` ([qol_plat.c:295](../../native/platform/qol_plat.c), `ALBW_RECORD`/
     `ALBW_REPLAY`), `plat_qol_frame()`, and bottom-screen PBO readers (`title_composite`,
     `items_composite`, `skip_composite`) run **strictly once per 60 Hz sim tick**.
   - Hotkeys and save-state requests arriving during sub-frames are queued to the tick boundary.

---

## 3. Architectural Alternatives & Disqualified Paths

| Criterion | **Recommended: Render-then-Present + Sandboxed In-Stream-Tagged Replay** | Re-invoke Game Draw Phase (SoH / Zelda64Recomp) | Pure Untagged `render.c` Replay | Screen-Space Motion-Vector / Depth Warp | Native 120/144 Hz Simulation (`dt`) |
|---|---|---|---|---|---|
| **Feasibility in `albw-native`** | **Very High** — native `ROp` stream + 6 thin owner tags | **Unsafe** — draw phase mutates particle sim, capture ring, double-buffered sub-lists | High technically, fragile matching | Medium (extra MRT/MV + disocclusion pass) | **Infeasible** (~26k fixed-60Hz decomp funcs) |
| **Input-to-Photon Latency** | **~7.5 ms first / ~16 ms full at 120 Hz** (faster than today's ~23 ms 60 Hz!) | Comparable if draw-order fixed | Comparable only with Pre-Phase | Worse (+1 full rendered frame) | Lowest (infeasible) |
| **Visual Fidelity (3D, Skinning, Lights, Painting)** | **Excellent** (root-relative closed joints, pointer-keyed cams, RTT-twin painting) | Risky (re-entry breaks RTT/capture ring) | Broken on frustum-cull order shifts & skinning root rotation | Ghosting/disocclusion halos on Link, water, shadows, HUD | N/A |
| **120 / 144 / 240 Hz & VRR** | **Exact Locked (`n` / `5:12`) + Free VRR integer multiples** | Arbitrary `alpha` | Arbitrary `alpha` | Artifacts worsen at non-0.5 `alpha` | Full `dt` rewrite |
| **Sub-Frame Cost** | **Low** (`n - 1` replays/tick on `alpha < 1`, zero guest RAM reads) | Higher (re-runs game C++ trees) | Low | High on GLES 3.2 / iGPUs | Higher CPU |
| **Save-State Safety** | **Very High** (`gfx.c` parked stack untouched; in-stream ignored `ROP_EXT`) | **High Risk** (mutates 3DS RAM mid-tick) | Very High | High | Destroys determinism |

*Verified disqualifications:* `func_002E3DF4` -> `func_003F8250` ([native/sdk/eft.c:145](../../native/sdk/eft.c))
fuses particle stepping with draw emission and emitter reaping; `func_0014C108` destructively pops
a framebuffer capture ring; `func_002FE9CC`/`002FEA3C` toggle double-buffered sub-lists;
[native/gameplay/link_walk.c:18](../../native/gameplay/link_walk.c) hardcodes per-frame timestep-1
integration (`SPEED_ON_GROUND = 0.095f`) alongside hundreds of decompiled integer `StateMgr` frame
counters.

---

## 4. Pre-Phase Prerequisite PR: Render-then-Present at 60 Hz (Latency Foundation)

### 4.1 Verified Root Cause of Today's 1-Frame Pipeline Delay
In [func_00322460.c](../../decomp/src/ghidra_fallback/ghidra_analyzed5_v4/003/func_00322460.c)
(lines 32–56) *(verified)*:
1. Lock display CS (`*DAT_00322570`), bind `cmdlist[cur]` (list `k`).
2. `VCALL(self, 0x6C)` (Calc) + `VCALL(self, 0x68)` (Draw) -> queues **all** GPU requests for
   frame `k` into `cmdlist[cur]`.
3. `VCALL(self, 0x78)` ([func_0032259C.c](../../decomp/src/ghidra_fallback/ghidra_analyzed5_v4/003/func_0032259C.c)):
   clears `cmdlist[1 - cur]`, calls `nngxSwapBuffers` on frame `k - 1`'s display buffers, and
   **re-binds `cmdlist[cur]` (list `k`)** at line 112.
4. Unlock display CS (`*DAT_00322570`).
5. `VCALL(self, 0x7C)` ([func_00322880.c](../../decomp/src/ghidra_fallback/ghidra_analyzed5_v4/003/func_00322880.c)):
   calls `nngxCheckVSync` -> `present_maybe()` -> `present_now()` -> `plat_end_frame()` **(sleeps
   ~16.67 ms showing frame `k - 1`)** + `pump(true)`.
6. Re-lock display CS, re-bind `cmdlist[cur]`, call `func_003E35DC` (`gsp_FlushDataCache` — a
   verified no-op at [sdk/gfx.c:822](../../native/sdk/gfx.c) unless `ALBW_FLUSH_INVAL=1`), then
   call `func_00601390` (`nngxRunCmdlist` -> `kick(list k)`).

Because the 16.67 ms wait sits **before** `kick(k)`, frame `k` is rendered *after* the sleep and
sits unshown for an entire additional tick. Interpolating `(k - 2 -> k - 1)` in place would raise
input-to-swap latency to **25–33 ms** (strictly worse than today's **~21–23 ms** 60 Hz!).

### 4.2 Latency Comparison (Illustrated with `W = 4 ms`, `2.5 ms` Headroom) *(derived from call order; verify on hardware in Pre-Phase PR)*

| Pipeline | First visible response | Full response |
|---|---|---|
| Today: 60 Hz VSync lock + late start | ≈ 23 ms | ≈ 23 ms |
| Today: 60 Hz software pacing | ≈ 21 ms | ≈ 21 ms |
| Rev 1 (rejected): in-place 120 Hz | 25 ms | 33 ms |
| Rev 1 (rejected): in-place 240 Hz | 21 ms | 33 ms |
| **Pre-Phase: Render-then-present, 60 Hz (lock + late start)** | **≈ 6.5 ms** | **≈ 6.5 ms** |
| **Pre-Phase + Interp: Render-then-present, 120 Hz** | **≈ 7.5 ms** | **≈ 16 ms** |

### 4.3 Concrete Mechanism (Byte-Identical `present_maybe` & Save-State Safe)
To execute list `k`'s GPU commands at present time **without modifying `present_maybe`,
`present_now`, `func_005FF6E4`, or `wait_vblank` by a single byte**:

1. **Hook point:** Inside `render_scanout(int screen, const void *mem)`
   ([render.c:2494](../../native/render/render.c), already in `never_blocks[]`), when `screen == 0`,
   call a weak-defaulted hook `const void *albw_gfx_early_render(int screen, const void *mem)`
   (weak default returns `mem`; strong `noinline` implementation in `native/sdk/gfx.c`, added to
   `never_blocks[]`).
2. **Preconditions & `RQ_DMA` safety guard:** Under `g_lock`, inspect `CmdList *l = G.bound`.
   Proceed ONLY if:
   - `ALBW_RENDER_EARLY` is enabled (default on once verified; `=0` A/B toggle for latency tests),
   - `l && l->req_run < l->req_used` and `l` has not already been early-rendered for this `req_used`,
   - `l` contains at least one `RQ_B2L` targeting a registered `DisplayBuffer`, AND
   - **`l` contains ZERO `RQ_DMA` requests** (if any `RQ_DMA` is present in `[req_run .. req_used)`,
     bail out cleanly and return `mem` so guest RAM is never mutated early before display CS is
     re-acquired!).
3. **Render-only execution:** Copy the pending `Request` slice `[req_run .. req_used)` onto a
   scratch array, release `g_lock`, and execute ONLY the GL-side calls in order:
   - `RQ_FILL` -> `render_fill(...)` (NOT `fill_record`)
   - `RQ_CMD3D` -> `render_exec_cmds(...)`
   - `RQ_COPY` -> `render_block_copy(...)` (NOT `texture_copy`)
   - `RQ_B2L` -> `render_transfer(...)` (NOT `frame_into`), recording `early_dst[s]` (classified via
     `display_at` / `dbuf_at` width/height: top `240x400`/`240x427`, bottom `240x320`).
   - Do **NOT** advance `l->req_run`, do **NOT** fire completion callbacks ([gfx.c:638](../../native/sdk/gfx.c)),
     and do **NOT** touch `struct G`. Record `{l, l->req_used, early_dst[0], early_dst[1]}` in a
     host-side static struct outside `struct G` (`GFX1` save-state size untouched).
4. **Scanout substitution:**
   - `screen == 0`: return `early_dst[0]` if transferred, else `mem`.
   - `screen == 1`: return `early_dst[1]` if transferred, else `mem` (automatically preserving the
     bottom screen's 30 Hz alternating cadence when `*(char*)(self + 0x18a) != 0`!).
5. **Real `func_00601390()` (`nngxRunCmdlist`) deduplication:** Add a `noinline` check inside
   `func_00601390()` (added to `never_blocks[]`; `kick()` itself stays unchanged if checked before
   calling `kick()`, or split `kick_bookkeeping()` `noinline` + in `never_blocks[]`):
   - If `G.bound == early.list && G.bound->req_used == early.req_used && G.bound->req_run == 0`:
     run ONLY the non-render bookkeeping (`fill_record`, `frame_into`, `texture_copy`, `run_bytes`,
     `req_run++`, and `cb` callback firing) and clear `early.list = NULL`. **Zero double rendering.**
   - **Save-state safety:** If a save state is taken inside `plat_end_frame()` (between early-render
     and `func_00601390()`), on reload host-side `early.list` is `NULL`, so the resumed
     `func_00601390()` runs the full `kick()` normally.
6. **Pre-Phase Verification Gates:**
   - Measure input-to-photon / input-to-swap latency with `ALBW_RENDER_EARLY=0` vs `=1` at 60 Hz
     (expected ~16.67 ms reduction).
   - Verify byte-identity of `present_maybe`, `wait_vblank`, `plat_end_frame` (`llvm-objdump -d`),
     `never_blocks[]` `nm` count `== 1` in `build/albw` and `build/win/albw`, and loading a legacy
     release save state in a busy 3D scene.
   - Verify bottom-screen 30 Hz cadence, `RQ_DMA` fallback ticks, `texture_copy` / `func_0014C108`
     captures, `albw_gfx_screens_shown()` ([gfx.c:1760](../../native/sdk/gfx.c)), and document the
     expected 1-frame shift in `ALBW_SHOT` baselines.

---

## 5. Sandboxed Capture & Zero-Guest-RAM Replay (`native/render/interp.{h,c}` & `render.c`)

### 5.1 Frame Boundaries & Variable-Length Capture (C3, M6, M9)
- **Zero capture hooks in `native/sdk/gfx.c`:** Capture runs directly inside `render.c`'s four
  public GL entry points — `render_exec_cmds` ([render.c:5002](../../native/render/render.c)),
  `render_fill`, `render_transfer` ([render.c:2362](../../native/render/render.c)), and
  `render_block_copy` ([render.c:2467](../../native/render/render.c)) — plus `render_draw` /
  `render_draw_indexed` ([render.c:4301](../../native/render/render.c)) and `render/h3d.c`'s
  `draw()` ([render/h3d.c:789](../../native/render/h3d.c)). All of these are already in
  `never_blocks[]`.
- **Clean frame boundary (M6):** One captured `InterpFrame` = everything executed in `render.c`
  between two real presents (`render_scanout(0, ...)` — ignoring keepalive presents where zero
  display transfers occurred since the previous present!). Display targets are classified via
  `display_at()` ([render.c:2320](../../native/render/render.c)), separating top (`h >= 400` or
  first registered top display) from bottom (`h == 320`). Replay is only enabled between two
  **consecutive complete ticks** (`curr.complete && prev.complete && curr.frame_seq == prev.frame_seq + 1`).
- **Compact variable-length stream (M9):** Instead of storing fixed 264-byte `ROp` copies per `ICmd`,
  append packed records into a grow-only byte arena (`uint8_t *stream`) using `op_len(op)`
  ([render.c:4386](../../native/render/render.c)), cutting capture copy bandwidth and memory
  footprint by ~4–8×.
- **`ROP_CALL` flattened inline:** `render_exec_cmds` captures only leaf ops executed through
  `render_exec_op` (never `ROP_CALL`), so replay never walks mutable 3DS command buffers or
  double-buffered sub-lists.

### 5.2 Strict No-Validate / No-Upload Replay & Frame-Owned GL Buffers (C2)
During capture (once per 60 Hz tick, when `interp_is_enabled()`):
- **Transient `ROP_DRAW` (`RPROG_FONT_RECT`, `RPROG_PRIMITIVE`, ribbons):** Inside
  `render_draw` / `render_draw_indexed` ([render.c:4301](../../native/render/render.c), where
  `vmin`/`vmax` and `ia` are computed), copy active `R.attr[0..11]` byte ranges and index bytes
  into a host staging buffer, and upload them **once per captured tick** into a **frame-owned GL
  VBO + IBO** (`curr_frame.vbo`, `curr_frame.ibo`). At replay, draw directly from those GL offsets
  with **zero `stream()` uploads** and **zero guest RAM reads** (fixes font-quad streaming too!).
- **Dynamic `H3D_DRAW` (`h3d_vtx_ext(v) && v->dynamic`, e.g., wall-merge strip):** Copy `*v`'s
  attribute layout, `baddr[0..nbuffers-1]` vertex ranges (`max_index + 1` verts), and index bytes
  into `curr_frame.dyn_vtx` (host arena for Phase 1 vertex blending) and upload once into
  `curr_frame.vbo`/`ibo`.
- **Textures & static BCH meshes (`!v->dynamic`):** During replay (`R.replaying == 1`):
  - `bind_unit()` ([render.c:3222](../../native/render/render.c)) enters **strict no-validate /
    no-upload mode**: never hashes `t->addr`, never calls `tex_upload()`, binds the already-resident
    `R.tex[i].gl` directly (skipping the draw cleanly if no GL texture exists yet).
  - `render/h3d.c` `draw()` ([render/h3d.c:848](../../native/render/h3d.c)) skips `ibuf_upload()`
    and `vtx_upload()` completely during `R.replaying`, binding the already-uploaded `v->vao` and
    `ib->ibo` directly (skipping cleanly if `!v->vao || !ib->ibo`).
  - **Unload / eviction safety:** Call `interp_reset()` from `h3d_forget_range()`
    ([render/h3d.c:409](../../native/render/h3d.c)), `render_display_unregister()`
    ([render.c:2338](../../native/render/render.c)), `render_ss_loaded()`
    ([render.c:5075](../../native/render/render.c)), and `render_set_scale()`, ensuring replay
    never binds a deleted or invalidated GL resource after a room unload or rescale.

### 5.3 Sandboxed Replay Twins (`render_replay_begin()` / `render_replay_end()`, C1)
To guarantee **zero side effects** on real game surfaces, real display buffers, captures, and
renderer state:

1. **`render_replay_begin()`:**
   - Snapshots complete mutable GL-side pipeline state: `R` (`cur_fbo`, `cur_c`, `cur_d`, `vp`,
     `sc`, `frag`, `unit[3]`, `texcfg`, `tev`, `prog`, `variant`, `vsf[96*4]`, `vsb`, `attr[12]`,
     `fog`), `h3d` state (`g_cur`, `g_mat_variant`), and `fraglight` state (`FLState`).
   - Sets `R.replaying = 1` and clears the per-replay twin mapping table (`real_addr -> twin_surface`).
2. **Twin surface & RTT redirection during `R.replaying == 1`:**
   - Every `ROP_TARGET` (`render_set_target`), `render_fill`, `render_block_copy`, and
     `render_transfer` maps any written `Surface` (`color` / `depth` VRAM address, including the
     shared `0x1F000080` buffer and the 128×128 wall-merge RTT!) to a lazily-allocated, cached
     **replay twin `Surface`** (separate GL texture + depth/stencil RBO + FBO of matching size,
     format, and `R.scale`).
   - Any `render_transfer` to a `Display` writes into a dedicated **scratch display image**
     `R.replay_disp[screen]` (never touching the real `Display.img`!).
   - **Intra-frame RTT texture redirection:** When `bind_unit()` binds a texture whose `t->addr`
     matches a surface written to a **replay twin** earlier in this replay pass (e.g., the 128×128
     flat-Link RTT bound on the wall-painting strip!), `bind_unit()` binds the **replay twin's
     `tex`**, not the real RTT's `tex`.
   - **Shared-buffer clear parity:** Because `render_transfer` clears the transferred region of
     `0x1F000080` after a display copy ([render.c:2443](../../native/render/render.c)), the replay
     twin reproduces that exact scissor clear on the twin surface; persistent non-cleared RTTs
     (never cleared by `render_fill` OR display-copy clear in `curr_frame`) are skipped during
     sub-frame replay to avoid double-blending.
   - **Bottom-screen skip (Decision D4):** When `skip_bottom == 1` (all sub-frames in Phases 0–2,
     both single-screen and dual-screen!), commands belonging to the bottom-screen pass (after top
     display transfer / targeting rows `+80` of `0x1F000080` or bottom `Display`) are skipped
     during replay, saving ~20–30% GPU work and leaving the real bottom screen untouched.
3. **`render_replay_end()`:**
   - Restores exact snapshotted `R`, `h3d`, and `fraglight` state; marks GL shadows dirty; clears
     `R.replaying = 0`.
4. **Zero-cost `alpha == 1.0` & phase-independent `ALBW_SHOT`:**
   - For `alpha < 1.0`: `render_scanout(0, ...)` scans out `R.replay_disp[0]`.
   - For `alpha >= 0.9999f` (including cut ticks, 120 Hz's 2nd refresh, and 144 Hz Tick 4's 3rd
     refresh): **skip replay completely** and scan out the untouched real `DisplayBuffer`!
   - When `ALBW_SHOT` is due on the current tick (`shot_maybe()`), read/scanout from the untouched
     real `DisplayBuffer` so screenshots are **100% pixel-identical to interpolation OFF** at any
     refresh rate or phase.

---

## 6. In-Stream Semantic Tagging, Simplified Math & Discontinuity Guards (Phase 1)

### 6.1 In-Stream `ROP_EXT` Owner Tags + Register Classification (M1, M3, M8, M10)
Replace Phase 1's fragile `cmd_addr` sidecar table with **two ignored `ROP_EXT` kinds** added to
[native/render/h3d.h](../../native/render/h3d.h) (`ext_op` hits `default: break;` at
[render/h3d.c:1145](../../native/render/h3d.c), zero `sizeof(ROp)` change, automatically handled
by `op_len()` and `render_pool_export/import`, survives `memcpy`, `ROP_CALL`, caching, and save
states):

```c
enum {
    H3D_INTERP_OWNER = 10, /* a = owner_ptr, b = res_ptr, c = kind | (sub_id << 16) */
    H3D_INTERP_ROOT0 = 11, /* f[0..7]: first 8 floats of skinned model+0x104 root Mtx34 */
    H3D_INTERP_ROOT1 = 12, /* f[0..3]: last 4 floats of skinned model+0x104 root Mtx34 */
};
/* kind values in H3D_INTERP_OWNER.c & 0xFFFF */
enum {
    IOWN_CAMERA   = 1, /* a = guest view ptr (cam + 4), b = rnd */
    IOWN_RIGID    = 2, /* a = model/obj ptr, b = res_model ptr */
    IOWN_SKINNED  = 3, /* a = model ptr, b = res_model ptr (preceded by ROOT0 + ROOT1) */
    IOWN_MATERIAL = 4, /* a = mat_state ptr, b = mat ptr */
    IOWN_WALL     = 5, /* a = painting model ptr, b = 0x57414C4C */
};
```

**Only 6 native producers touched (down from 14 in rev 1; every touched function added to
`never_blocks[]` in the Phase 1 PR):**

| Producer | Emitted In-Stream Tag | Notes |
|---|---|---|
| [sdk/h3d.c:1674](../../native/sdk/h3d.c) `camera_rec()` (`00131244`, `00130C1C`) | `H3D_INTERP_OWNER(IOWN_CAMERA, a=GPTR_OF(view), b=rnd)` | **Pointer-keyed camera (M3):** avoids 30 Hz judder when RTT/bottom passes shift ordinal pass counts. *(Phase 1 assertion/fallback: if any caller passes a stack `view` ptr outside heap/data, fall back to `(rnd, is_ortho, vp_w, vp_h)`.)* |
| [sdk/h3d.c:2028](../../native/sdk/h3d.c) `func_00170558()` | Before the `prev`-element check (or whenever `!prev || prev_model != model`): if skinned (`G8(model, 0x16B)`), emit `H3D_INTERP_ROOT0/1` with `model + 0x104` *(verified always updated in [func_004CEAF0.c:47,76](../../native/gameplay/func_004CEAF0.c))* + `H3D_INTERP_OWNER(IOWN_SKINNED, model, res)`; else emit `H3D_INTERP_OWNER(IOWN_RIGID, model, res)`. | **Zero hooks in `func_005683D0` or `func_00568224`!** |
| [sdk/h3d.c:2102](../../native/sdk/h3d.c) `func_00387E58()` | Same `IOWN_SKINNED` (+ `ROOT0/1`) or `IOWN_RIGID` tag. | Covers stencil shadow volumes & single-model draws. |
| [sdk/h3d.c:2145](../../native/sdk/h3d.c) `func_002C3870()` | `H3D_INTERP_OWNER(IOWN_RIGID, obj, res)`. | Covers simple object-owned models. |
| [game/func_00171510.c:42](../../native/game/func_00171510.c) | `H3D_INTERP_OWNER(IOWN_WALL, model, 0x57414C4C)`. | Tags both wall matrix and dynamic strip draw. |
| [sdk/h3d_fog.c:25](../../native/sdk/h3d_fog.c) `func_001708A0()` *(already in `never_blocks[]`!)* | Emit `H3D_INTERP_OWNER(IOWN_MATERIAL, elem, mat_state)` before `func_001708A0__decomp`. | Covers `TexMtx0..2` / `TexTran` and `FL_POS` ownership with **zero hooks in `func_00565204` or `sdk/light.c`**! |
| [game/func_00120FBC.c](../../native/game/func_00120FBC.c) | Call `interp_note_camera_cut()` (sets host latch in `interp.c`) when blend frames `== 0`. | Explicit instant-cut hint. |

**Automatic register classification at capture/replay (based on [render/h3d.c:9–26](../../native/render/h3d.c) & [render/effects.c:16](../../native/render/effects.c)):**
- `RPROG_H3D_DEFAULT` (or active `IOWN_CAMERA`/`IOWN_RIGID`/`IOWN_SKINNED`/`IOWN_MATERIAL`/`IOWN_WALL`):
  - `c86..c89` (4 regs): `ProjMtx` (keyed by active `IOWN_CAMERA` `view` ptr).
  - `c90..c92` (3 regs): `ViewMtx` (keyed by active `IOWN_CAMERA` `view` ptr).
  - `c3..c5` (3 regs): `NormMtx` — at capture, compare upper 3×3 against current `ViewMtx` upper
    3×3; if equal within `1e-4`, mark `norm_tracks_view = 1` (derive from `View(α)` at replay),
    else rigid-interpolate on its own key.
  - `c11..c19`: `TexMtx0..2` / `TexTran` (keyed by active `IOWN_MATERIAL`).
  - `c25..c84` (`UnivReg`):
    - Under `IOWN_RIGID` / `IOWN_WALL` (`reg == 25`, `count == 3`): rigid `WrldMtx`.
    - Under `IOWN_SKINNED`: contiguous bone-palette writes starting at `reg == 25` (coalescing
      consecutive 16-reg chunks `25`, `41`, `57`, `73` up to the submesh's `nb * 3` regs, **never**
      touching downward vertex-light writes at `c79` down when `b12` is active!). Keyed by
      `(model, res, submesh_ordinal_within_model)`.
- `RPROG_EFT` particle pass camera `c85..c92` (M10): matched by value at capture against the
  frame's captured 3D `ViewMtx`/`ProjMtx` (**zero hooks in `sdk/eft.c`**). Note explicitly:
  individual particles step at 60 Hz while staying 100% camera-locked until Phase 3.
- `ROP_FL(FL_POS)` (M8): keyed by `(active_owner_ptr, light_id)` ([sdk/light.c:190](../../native/sdk/light.c)) —
  **zero hooks in `sdk/light.c`**.

### 6.2 Simplified, Hierarchy-Consistent Math & Discontinuity Guards
All math runs in IEEE-754 single precision (`-msse2 -mfpmath=sse -ffp-contract=off`), unit-tested
in `native/render/test/interp_test.c`:

1. **Bit-identity fast path (~80–90% of poses):** `memcmp(prev, curr, bytes) == 0` emits `curr`
   verbatim with zero decomposition.
2. **Camera `ViewMtx` (`3x4` `[R | t]`):**
   - Extract orthonormal $R$ and world eye $E = -R^T t$; convert $R \to q$ (Shepperd's method).
   - **Pending-cut latch & cut behavior:** `interp_note_camera_cut()` sets a host flag latched into
     the next sealed `InterpFrame` (`curr.cut_detected = 1`) and cleared on seal. Also set
     `curr.cut_detected = 1` if $\|E_1 - E_0\|_2 > 3.5$ units, forward dot $F_0 \cdot F_1 < 0.82$
     ($\sim 35^\circ$), `ProjMtx` perspective/ortho flip or $>25\%$ focal jump, or non-consecutive
     ticks. **When `curr.cut_detected == 1`, show untouched `curr` (`alpha = 1.0`) at every sub-frame**
     (zero replay cost, instant crisp cut).
   - Shortest-arc align ($\text{dot}(q_0, q_1) < 0 \Rightarrow q_1 = -q_1$),
     $q(\alpha) = \text{slerp}(q_0, q_1, \alpha)$ (`nlerp` when $\text{dot} > 0.9995$),
     $E(\alpha) = \text{lerp}(E_0, E_1, \alpha)$, rebuild $t(\alpha) = -R(q(\alpha)) E(\alpha)$.
3. **Rigid `WrldMtx` & Skinned Root `M = model + 0x104` (`3x4` `[A | T]`):**
   - Snap to `M1` if $\|T_1 - T_0\|_2 > 4.0$ units, any column scale $s_j < 10^{-5}$, scale ratio
     $> 2.5\times$, or $\text{sign}(\det(A_0)) \neq \text{sign}(\det(A_1))$.
   - Handle mirrored props ($\det(A) < 0$) by negating $s_0$ and column 0; normalize columns (with
     Gram-Schmidt guard for mild shear) -> $q$; SLERP $q$, LERP $T$ and $S$; rebuild
     $M(\alpha) = [R(q(\alpha)) \cdot \text{diag}(S(\alpha)) \mid T(\alpha)]$.
4. **Root-Relative Skinned Bone Palettes (M2 — Watertight Joints, Zero `inv_bind`):**
   - Given root transforms $M_0, M_1$ (`model + 0x104`) and recorded palette matrices
     $P_0[i], P_1[i]$ (`c[25 + 3i .. 27 + 3i]`):
     - Guard $|\det(M_{0,3\times 3})| < 10^{-6}$ or $|\det(M_{1,3\times 3})| < 10^{-6}$ or bone count
       mismatch -> snap submesh to $P_1$.
     - Compute $M(\alpha)$ via rigid TRS + SLERP (§6.2.3).
     - Transform each palette entry to root-local space, linearly blend, and re-apply $M(\alpha)$:
       $$P_i(\alpha) = M(\alpha) \cdot \Big((1 - \alpha)\, M_0^{-1} P_{0,i} + \alpha\, M_1^{-1} P_{1,i}\Big)$$
     - **Why this beats per-bone world-space SLERP:** When a character turns or runs, the entire
       rigid body rotates cleanly via $M(\alpha)$ while intra-skeleton joints stay **100% closed**
       (no joint separation gap!) without ever touching `inverse_bind` or `func_005683D0`.
5. **View-Space Fragment Lights (M8):**
   - For each light `id` in `FL_POS` keyed by `(active_owner_ptr, light_id)`: if directional flags
     match, normalize-lerp `pos` (directional) or LERP `pos` (point/spot) and normalize-lerp `spot`
     in view space directly. Snap on directional-flag flip or jump $> 4.0$ units.
6. **Texture-Matrix UV Wrap (M7):**
   - Apply wrap unwrap `d = b - a; d -= roundf(d);` **only** to the translation slot (`m[3]` of each
     `TexMtx` row, [render/h3d.c:30](../../native/render/h3d.c)) AND **only** when the bound texture
     unit's wrap mode is Repeat (`wrap_s == 2` / `wrap_t == 2`); snap on non-repeat wrap jumps and
     LERP linear 2×2 terms directly.
7. **Wall-Merge Dynamic Strip (`IOWN_WALL`):**
   - Match `prev_frame`'s snapshotted dynamic strip by `model` ptr; if vertex count, buffer count,
     layout, and indices match and max vertex delta `< 0.75` units, linearly blend `v0` (pos) and
     `v2` (UV) into a scratch upload buffer; otherwise snap for 1 tick when rounding a wall corner.
   - *(Env blocks note: audit the blocks CALLed at [sdk/h3d.c:2244](../../native/sdk/h3d.c) during
     Phase 1 for any view-space vertex-light writes; if present, classify via `c79`-down rules.)*

---

## 7. Pacing Architecture, Tick-Budget Engineering & Platform Integration (Phase 2)

### 7.1 The Fundamental Tick-Budget Constraint (C5)
Between the last sub-frame swap of tick `k - 1` and sub-frame 0 swap of tick `k`, the main thread
must execute ALL of: `plat_poll`, Calc + Draw, early-render `kick(k)` (with capture), `replay(alpha0)`
(when `alpha0 < 1.0`), scanout, `albw_ss_frame_point`, `shot_maybe`, `prof_frame`, and composite.
Let this burst duration be $W$. On a fixed-refresh display at rate $n \times 60\text{ Hz}$
($T_d = 16.67 / n\text{ ms}$):

$$W < T_d \quad (\text{8.33 ms @ 120 Hz, 6.94 ms @ 144 Hz, 4.17 ms @ 240 Hz})$$

**Concrete engineering to keep $W$ microscopic:**
1. **Measure first (Phase 0):** Log p50 / p95 / p99 of $W$, replay CPU time, and replay GPU time
   (via `ALBW_INTERP_PERF=1` across `render_scale` 1×–4×). Only enable/ship a refresh tier where
   p99 fits cleanly.
2. **Defer non-critical housekeeping to mid-tick idle time:** Move `spec_poll_pending()`,
   `variant_prewarm_step()`, `spec_prewarm()`, `tp_drain()`, `tex_prewarm()`, op-pool GC
   ([render.c:4621–4658](../../native/render/render.c)), and window-title FPS formatting
   ([platform.c:3432](../../native/platform/platform.c)) out of the critical `tick -> alpha0` path
   into a `render_idle_housekeeping(budget_ns)` helper called **after a mid-tick sub-frame swap**
   only when sufficient idle margin remains before the next display deadline!
3. **Sub-frame deadline drop:** Before starting any sub-frame `i`, check
   `now + replay_est_ns + sim_headroom_ns < next_sim_deadline_ns`. If behind, **drop that
   sub-frame** rather than delay the 60 Hz simulation tick.
4. **Compute `alpha` from predicted present time:** Derive `alpha` from the predicted scanout
   timestamp of the upcoming swap, not an idealized un-jittered grid.
5. **Top window only in dual-window mode (M9):** In `g_separate` mode
   ([platform.c:3389](../../native/platform/platform.c)), present sub-frames to the **top window
   only** (bottom window swaps once per 60 Hz tick), avoiding 2× `SDL_GL_MakeCurrent` + double
   swaps on every sub-frame.

### 7.2 Two Clean Pacing Modes (M4)
Replace rev 1's single conflicting free-clock + VSync model with two explicit modes in
[native/platform/pacing.h](../../native/platform/pacing.h) (pure C, host-tested in
`pacing_test.c`):

1. **Locked Mode (VSync ON — Fixed-Refresh Panels):**
   - **Integer multiples (`pace_vsync_multiple(hz) == n`, e.g., 120 / 180 / 240 Hz):**
     `swap_interval = -1` (adaptive) -> `1`. Every `n` display swaps advance the 60 Hz `PaceClock`
     by 1 tick (`alpha = 1/n, 2/n, ..., n/n = 1.0`, with the last refresh scanning out the
     untouched real `DisplayBuffer` for zero replay cost!). The sim clock locks to the panel's
     actual crystal (e.g., 119.88 / 2 = 59.94 Hz) — zero periodic slip.
   - **Locked `5:12` cadence (144 Hz panels, `|hz - 144| < 1.5`):**
     `swap_interval = -1` -> `1`. Every 5 sim ticks lock to exactly 12 display swaps (`2, 2, 3, 2, 3`
     swaps per tick; exact `alpha` sequence `[5/12, 10/12]`, `[3/12, 8/12]`, `[1/12, 6/12, 11/12]`,
     `[4/12, 9/12]`, `[2/12, 7/12, 12/12]`). On a 143.855 Hz panel, sim runs at `143.855 * 5/12 =
     59.940 Hz` — within broadcast tolerance with **zero 6.9-second slip**!
   - **Compositor-throttle / fast-swap guard:** Reuse `PaceLock` semantics per tick (`n` swaps
     whose total duration < 92% of `T` drops back to Free software pacing after 3 ticks; if a
     swap blocks unexpectedly long, drop remaining sub-frames of the tick immediately so audio
     never underruns!).
2. **Free Mode (VRR / G-Sync / FreeSync or VSync OFF):**
   - `swap_interval = 0`. Software-paced via rational `PaceClock` at an **integer multiple of 60 Hz**
     inside the panel's refresh ceiling (e.g., **120 FPS** on a 144 Hz VRR panel -> exact
     `alpha = [0.5, 1.0]`, only 1 replay/tick, zero non-integer cadence!) or user-selected fixed
     cap (`120`, `144`, `Unlocked`).
   - **Spin-tail CPU hygiene:** Reduce per-sub-frame spin tail (`ALBW_PACE_SPIN_US` capped to
     `<= 300 us` on sub-frame wakes, keeping full spin only for the tick boundary or when
     explicitly overridden) so `n` wakes/tick do not burn 17–29% of a CPU core.
3. **Debug Speed Interaction:**
   - `g_dbg_speed == 0` (unlimited / headless CI) or `> 100` (fast-forward): bypass interpolation
     (`alpha = 1.0`, 0 sub-frames).
   - `0 < g_dbg_speed < 100` (slow-motion): scale tick interval by `100 / g_dbg_speed` for smooth
     120/144 FPS slow motion.

### 7.3 Sub-Frame Loop Inside `albw_sched_block` (M5) & Safe Hook Placement (C3)
Because C2 guarantees **zero live 3DS RAM reads** during replay, the entire sub-frame loop runs
**inside** `plat_end_frame()`'s existing `albw_sched_block_begin()` / `albw_sched_block_end()`
window ([platform.c:3402–3450](../../native/platform/platform.c)) via `noinline frame_pace(now)` ->
`noinline plat_interp_subframes(now)` — **never re-acquiring the Core-0 scheduler token per
sub-frame** (eliminating loader-burst stutters!) and keeping `plat_end_frame()` byte-identical:

- Sub-frame 0 (`alpha0`) runs inside `render_scanout(0)` (after Pre-Phase early-render seals
  `curr_frame`), scanning out `R.replay_disp[0]` if `alpha0 < 1.0` or the untouched real buffer if
  `alpha0 == 1.0`.
- `plat_end_frame()` runs once-per-tick `albw_ss_frame_point`, `shot_maybe`, `prof_frame`,
  `plat_composite` (with `plat_rumble_frame` & PBO readers seeing untouched bottom screen),
  `albw_sched_block_begin()`, `SDL_GL_SwapWindow(last)` (presents `alpha0`), `menu_run()` (paced
  at display Hz when active), `ne_service()`, `plat_qol_frame()`, and `frame_pace(now)`.
- `frame_pace(now)` executes the remaining sub-frames (`alpha_1 .. alpha_{m-1}`): wait (Free mode)
  -> `interp_replay(alpha, skip_bottom=1)` -> `render_scanout(0, ...)` -> `plat_composite_subframe()`
  -> `plat_poll_subframe()` (pumps window/display events, queues hotkeys/save requests to tick
  boundary, OR-latches gamepad/key presses for next `plat_poll()`, never calls `plat_qol_input()`)
  -> `SDL_GL_SwapWindow(top_win)` -> optional `render_idle_housekeeping(remaining_ns)` if idle
  headroom allows.

### 7.4 Config & Pause Menu UI
- [native/platform/layout.h](../../native/platform/layout.h) & `layout.c`: Add `int frame_rate;`
  (`frame_rate 60 | 120 | 144 | match | unlocked`, default `60`; env `ALBW_FPS` override).
  - Under `match` (Decision D1): resolves to the highest integer multiple of 60 Hz (`n * 60`)
    supported by the panel whose measured `W` fits the budget (e.g., 120 on 120/144/165 Hz VRR;
    144 fixed `5:12` only when explicitly selected by the user).
- [native/platform/menu.c](../../native/platform/menu.c): Add `Esc -> Video -> Frame Rate`, pace
  `menu_run()` (line 2535) at display Hz when interpolation is enabled, and show presented + sim
  FPS in the OSD/title.

---

## 8. Phased Delivery Plan & Mandatory Verification Gates

Every single PR below is gated on: (a) `tools/run_host_tests.sh` passing (32- & 64-bit),
(b) zero `albw_*`/`interp_*` stubs in `build/stubs.c`, (c) zero exported GL symbols in `.dynsym`,
(d) `bash windows/build_windows.sh` passing `imports, all provided`, (e) `never_blocks[]` `nm`
count `== 1` in both `build/albw` and `build/win/albw`, (f) byte-identity of `present_maybe`,
`wait_vblank`, and `plat_end_frame` (`llvm-objdump -d`), and (g) **loading a save state taken by
the previous release in a busy 3D scene**.

1. **Pre-Phase PR — Render-then-Present at 60 Hz:**
   - Implement `albw_gfx_early_render()` + `ALBW_RENDER_EARLY` toggle.
   - Verify ~16.67 ms latency reduction at 60 Hz, `RQ_DMA` fallback safety, 30 Hz bottom screen,
     capture-ring (`0014C108`), `albw_gfx_screens_shown()`, and 1-frame `ALBW_SHOT` baseline shift.
2. **Phase 0 PR (Standalone) — Capture, Sandboxed Replay Twins, Zero-Upload Mode & Budget Telemetry:**
   - Implement `native/render/interp.{h,c}` (packed `op_len()` stream, frame-owned GL VBO/IBO,
     clean present-to-present framing) + `render_replay_begin()/end()` twin surfaces/displays in
     `render.c` + strict no-upload mode in `render.c`/`render/h3d.c` + `ALBW_INTERP_PERF=1`
     logging p50/p95/p99 of $W$ and replay CPU/GPU times across `render_scale` 1×–4×.
   - **Dual Pixel Gates:**
     1. `ALBW_INTERP_TEST_REPLAY=1` (`alpha = 1.0` replay twin) is pixel-identical (`0` differing
        pixels) to baseline across Title, Link's House, Overworld, Hyrule Castle, Swamp Palace
        (fog), Lorule Fissure, and Wall-Merge Painting.
     2. With replay actively running at arbitrary `alpha`, `ALBW_SHOT` from the real display
        buffers is **pixel-identical** to interpolation OFF (proves C1 zero-side-effect isolation!).
3. **Phase 1 PR — In-Stream Owner Tags, Register Classification & Core 3D Math:**
   - Add `H3D_INTERP_OWNER`/`ROOT0`/`ROOT1` in `render/h3d.h`, 6 producer hooks (+ `00120FBC`
     cut latch), `never_blocks[]` entries in `ss_convert.c`, and host unit test
     `native/render/test/interp_test.c` (SLERP, TRS + mirrored props, root-relative closed-joint
     skinning, pointer-keyed camera + cut thresholds, view-space lights, repeat-only `roundf` UV
     wrap, wall-strip vertex blend).
   - Verify `ALBW_INTERP_ALPHA=0.5` across Link run/roll/sword-swing, orbiting camera, enemies,
     stencil shadows, water UVs, specular highlights, camera-locked particles, and wall-merge
     painting; verify `ops_pooled` stays bounded and mid-motion save-state load shows zero ghost.
4. **Phase 2 PR — Locked/Free Pacing, Mid-Tick Housekeeping Deferral & Menu UI:**
   - Add Locked (`n` / `5:12`) and Free (VRR integer multiple) pacing in `pacing.h` + extended
     `pacing_test.c`, sub-frame loop inside `albw_sched_block` in `platform.c`, top-window-only
     sub-frames in `g_separate`, mid-tick housekeeping deferral, `layout.{h,c}` + `menu.c` UI.
   - Verify exact 60 Hz audio/sim stability, frame-time histograms at 120 / 144 / VRR, active
     controller rumble (`rumble_is_active_target() == 1`, `o->valid == 1`), `ALBW_RECORD`/
     `ALBW_REPLAY` bit-exact determinism, and Linux + Windows (`ALBW.exe`) runs.
5. **Phase 3 PR (Follow-on Polish) — Per-Particle Motion & Animated 2D HUD/Minimap:**
   - Per-particle instanced interpolation (`c[1+10n..10+10n]` in `sdk/eft.c` with emitter + slot +
     monotonic age + bounded velocity fallback) and animated `nw::lyt` pane interpolation
     (`c32..c95` via in-stream `H3D_INTERP_OWNER` tags, which survive `lyt.c` caching!).

---

## 9. Explicit Not-Built List, Wave 1 Adjudication & Decisions

### Not Built (By Design)
- **No native 120/144 Hz simulation (`dt` scaling)** (~26k fixed-60Hz decomp funcs).
- **No screen-space optical-flow / motion-vector warp** (disocclusion halos, heavier GLES cost).
- **No game draw-phase re-entry or 3DS RAM mutation** (side effects & save-state corruption).
- **No speculative extrapolation past `alpha = 1.0`** (collision overshoot & stop lag).
- **No dedicated presenter thread in Phases 0–2** (adds `~T_d + worst-case W` latency and moves GL
  off the main thread; revisit only if Phase 0 telemetry proves $W$ cannot fit $T_d$ on target
  hardware).

### Wave 1 Adjudication Summary (Claude Fable 5.2 Max)
- **Accepted & integrated (all 5 Critical, all 10 Major, all Minor):**
  - **C1** -> `render_replay_begin()/end()` twin surfaces + scratch display images + intra-frame
    RTT-twin texture redirection + zero-cost `alpha == 1.0` + dual Phase 0 pixel gates (§5.3, §8).
  - **C2** -> strict no-validate / no-upload replay mode + once-per-tick frame-owned GL VBO/IBO
    for `R.attr`/dynamic draws + `h3d_forget_range`/`render_display_unregister` reset (§5.2).
  - **C3** -> zero capture edits in `gfx.c`, byte-identical `present_maybe`/`wait_vblank`/
    `plat_end_frame`, per-PR `never_blocks[]` additions, legacy save-state gate on every PR (§2.3, §4.3, §5.1, §8).
  - **C4** -> Pre-Phase Render-then-Present PR verified against `func_00322460` / `0032259C` /
    `00322880` / `003E35DC` (no-op) with `RQ_DMA` bailout guard (§4).
  - **C5** -> Phase 0 $W$ + replay timing telemetry, mid-tick housekeeping deferral, deadline
    sub-frame drop, predicted-present `alpha` (§7.1).
  - **M1–M10 & Minor** -> in-stream `H3D_INTERP_OWNER`/`ROOT0`/`ROOT1` (`ROP_EXT`) tags, register
    classification with `c79`-down vertex-light exclusion, verified `model+0x104` root-relative
    skinning (`func_004CEAF0`), pointer-keyed cameras, Locked (`n`/`5:12`) + Free (VRR integer)
    pacing, sub-frames inside `albw_sched_block`, present-to-present framing (`display_at`),
    repeat-only `roundf` UV translation wrap, view-space `FL_POS`, `op_len()` variable-length
    packing, top-window-only `g_separate` sub-frames, value-matched `eft` camera, and all line
    citation / `NormMtx` / hotkey-queue / no-saved-`getenv` fixes.

### Decision Register
- **D1 (Default mode) — Adopted:** Default `frame_rate` to `60` through all phases and at least
  one release; `match` resolves to integer multiples of 60 Hz unless user picks 144 fixed (`5:12`).
- **D2 (PR slicing) — Adopted:** Separate **Pre-Phase** (Render-then-Present), **Phase 0**
  (capture + sandboxed replay + perf telemetry, host-only), **Phase 1** (in-stream tags + 3D
  math), **Phase 2** (pacing + UI), **Phase 3** (particles + 2D HUD).
- **D3 (Latency pipeline) — Adopted:** Ship Render-then-Present *first* (Pre-Phase); never ship
  the high-latency in-place Phase 2 variant.
- **D4 (Bottom screen) — Adopted:** Skip bottom-screen replay on every sub-frame in all modes
  (and swap bottom window once/tick in `g_separate`) until Phase 3 adds interpolated bottom-screen
  content.
