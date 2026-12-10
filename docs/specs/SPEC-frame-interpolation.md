# SPEC: 120 / 144 FPS & VRR Frame Interpolation

| | |
|---|---|
| Status | DRAFT rev 1 (2026-12-09): audited against `origin/master` @ `2939443d`; awaiting wave 1 adversarial first-principles review (Claude Fable 5.2 Max) |
| Base | `origin/master` @ `2939443d` |
| Related | [ISSUES_TRIAGE.md](../../ISSUES_TRIAGE.md) Issue #3 ("120+ FPS"), PR #49 (unified 60 Hz pacing & dual-motor rumble), PR #71 (MTSDF pause UI & OSD), PR #80/#88 (`ss_convert` & RomFS protection), v0.4.1 (`GL_HIDDEN` `.dynsym` & `video_driver.h`), `qol_plat.c` (`ALBW_RECORD` / `ALBW_REPLAY`) |
| Decision owner | Sean |

All paths are relative to the repository root; links are written relative to this file. Line numbers
were verified against `2939443d` and may drift: prefer the named symbol when they disagree.

**North Star Goal:** Buttery-smooth, responsive high-refresh gameplay (**120 Hz, 144 Hz non-integer
2.4x, 165/240 Hz, and VRR**) with **minimal input-to-photon latency** and **microscopic, rock-steady
frame times**, while keeping ALBW's fixed **60.000 Hz** simulation, physics, audio, input
record/replay, and cross-version save-state compatibility 100% intact.

---

## 1. Executive Summary & Recommended Architecture

**Recommended Strategy: Semantic-Tagged Flat Frame Command-Stream Capture & Interpolated Replay**
implemented in a new host-side module `native/render/interp.{h,c}` with thin semantic tag hooks in
the existing native SDK producers ([native/sdk/h3d.c](../../native/sdk/h3d.c),
[native/sdk/light.c](../../native/sdk/light.c), [native/sdk/eft.c](../../native/sdk/eft.c),
[native/game/func_00171510.c](../../native/game/func_00171510.c)) and a dual-clock sub-frame
presentation pacer in [native/platform/pacing.h](../../native/platform/pacing.h) and
[native/platform/platform.c](../../native/platform/platform.c).

Why this architecture fits `albw-native` specifically:

1. **Structured native `ROp` stream already exists:** There is no PICA200 register emulation.
   Every GPU operation already flows through structured `ROp` records
   ([native/render/render.h](../../native/render/render.h) lines 171-237) and `sdk/gfx.c`
   `Request` queues executed synchronously inside `nngxRunCmdlist` -> `kick()`
   ([native/sdk/gfx.c](../../native/sdk/gfx.c) lines 573-642).
2. **All 3D transform producers are hand-written native C and 100% GPU-skinned:** Cameras, rigid
   world matrices, skeletal bone palettes (`c[25..84]`), material UV matrices, and fragment lights
   are already produced in native C with direct access to stable game object pointers (`model`,
   `skel`, `st`, `light_obj`, `rnd`). Character meshes are static BCH VBO/VAOs skinned on the GPU
   in `RENDER_VS_H3D` ([native/render/h3d.c](../../native/render/h3d.c) lines 61-228).
3. **100% save-state & ABI compatible:** [tools/gen_ssmap.py](../../tools/gen_ssmap.py) (lines
   25-31) excludes `/native/render/*` and `/native/platform/*` from save states. Keeping all
   interpolation state in `native/render/interp.c` and `native/platform/` leaves `sizeof(ROp)`,
   `H3dVtx`, `struct Side` (`LSD1`), `struct G`, and parked-thread stack prologues untouched.
4. **Native support for non-integer refresh rates (144 Hz = 2.4x) and VRR:** Replaying the
   captured stream at arbitrary monotonic phase `alpha in (0, 1]` eliminates 3:2 pulldown judder
   on 144/165 Hz panels without modifying the 60.000 Hz game tick.

---

## 2. Non-Negotiable Repository Invariants

Every phase must preserve the following verified repository constraints ([AGENTS.md](../../AGENTS.md)):

1. **Save-State Static Exclusion ([tools/gen_ssmap.py](../../tools/gen_ssmap.py) lines 23-31):**
   - Excluded (host-side): `/native/platform/*`, `/native/render/*`,
     `/native/sdk/{os,gfx,fs,memory,snd,light}.o`, `/native/audio/*`, `/native/assets/*`.
   - Saved in save states: `/native/sdk/{h3d,eft,lyt,prim,gr,h3d_fog}.o`, `/native/game/*`,
     `/native/gameplay/*`, all decompiled objects (`MAX_STATIC_RANGES = 248`).
   - **Rule:** Zero new static variables in `sdk/h3d.c`, `sdk/eft.c`, `sdk/lyt.c`, `sdk/prim.c`,
     or `native/game/*.c`. All caches/tables/arenas live in `native/render/interp.c` and
     `native/platform/`.
2. **Save-State Binary Serialization Stability:**
   - `render_pool_export()` ([native/render/render.c](../../native/render/render.c) line 4676)
     serializes raw `ROp` bytes; `h3d_ss_state()` ([native/render/h3d.c](../../native/render/h3d.c)
     line 1185) serializes `Blob`/`H3dVtx`/`Ibuf`; `light_ss_export()`
     ([native/sdk/light.c](../../native/sdk/light.c) line 97) serializes `sizeof(Side)` verbatim
     (`LSD1`); `albw_gfx_ss_write()` serializes `struct G`.
   - **Rule:** Never alter `sizeof(ROp)`, `H3dVtx`, `struct Side`, or `struct G`.
3. **Parked-Thread Prologues & `never_blocks[]` ([AGENTS.md](../../AGENTS.md) §2):**
   - Preserve prologues and stack frames of `albw_ss_frame_point`, `do_save`
     ([native/runtime/savestate.c](../../native/runtime/savestate.c)), `plat_end_frame`
     ([native/platform/platform.c](../../native/platform/platform.c) line 3325, `0x3ec` i386 frame),
     and `wait_vblank` / `present_maybe` ([native/sdk/gfx.c](../../native/sdk/gfx.c) lines 398,
     1677; active 60 Hz pacing routes through `wait_vblank_paced`).
   - All new platform/pacing helpers must be `static __attribute__((noinline))` outside
     `plat_end_frame`, and any new active non-blocking helper added to `never_blocks[]` in
     [native/runtime/ss_convert.c](../../native/runtime/ss_convert.c) (line 759) must have `nm`
     symbol count `== 1` in both `build/albw` and `build/win/albw` (enforced at link time by
     [tools/link.sh](../../tools/link.sh)).
4. **Weak-Hook & Exported-GL `.dynsym` Hygiene ([AGENTS.md](../../AGENTS.md) §1, §3):**
   - Never declare bare undefined `__attribute__((weak))` symbols. All `interp_*` entry points are
     strong definitions in `native/render/interp.c` (auto-compiled by
     [tools/link.sh](../../tools/link.sh) line 126 and added to
     [native/render/test/build.sh](../../native/render/test/build.sh)). Zero `albw_*` or
     `interp_*` symbols may appear in `build/stubs.c`.
   - Any GL function pointers in `interp.c` must be `static` / `GL_HIDDEN` so `-rdynamic` never
     exports `gl*`/`egl*`/`glX*` into `.dynsym` (GitHub #82, enforced by `tools/link.sh` and
     `tools/make_release_appimage.sh`).
5. **Cross-Platform & Windows Loader Invariants ([AGENTS.md](../../AGENTS.md) §4):**
   - OpenGL 3.3 Core + OpenGL ES 3.2 only (no compute shaders, SSBOs, or desktop-only extensions).
   - Every non-weak `UND` dynamic symbol in `build/win/albw` must exist in
     [windows/loader.c](../../windows/loader.c) or `SDL3.dll` (checked by
     [windows/build_windows.sh](../../windows/build_windows.sh) line 70).
6. **Cooperative Core-0 Thread Safety & QoL Record/Replay Determinism:**
   - [native/platform/platform.c](../../native/platform/platform.c) releases the Core-0 scheduling
     token via `albw_sched_block_begin()` around swap/pacing so background 3DS threads (room
     loader `001E1EDC`, audio) run without starving. `interp_replay()` must **never** dereference
     live 3DS RAM pointers (all transient vertex/index/uniform bytes are snapshotted into host
     arenas at capture time), and only blocking `SDL_GL_SwapWindow`/sleep calls run inside
     `albw_sched_block_begin/end`.
   - `plat_qol_input()` (`ALBW_RECORD`/`ALBW_REPLAY`), `plat_qol_frame()`, `plat_rumble_frame()`,
     `shot_maybe()`, `albw_ss_frame_point()`, and bottom-screen PBO readbacks (`title_composite`,
     `items_composite`, `skip_composite`) must execute **strictly once per 60 Hz sim tick**, never
     per interpolated sub-frame.

---

## 3. Architectural Alternatives & Trade-Off Matrix

| Criterion | Pure Scene-Graph Replay | Pure Untagged `render.c` Replay | **Recommended: Semantic-Tagged `InterpFrame` Replay** | Re-invoke Game Draw Phase (SoH / Zelda64Recomp) | Screen-Space Motion-Vector / Depth Warp | Native 120/144 Hz Simulation (`dt`) |
|---|---|---|---|---|---|---|
| **Feasibility in `albw-native`** | High, duplicates draw routing above `sdk/h3d.c` | High technically, flawed visual quality | **Very High** — reuses native `sdk/*.c` + `ROp` stream | **Unsafe** — draw phase has irreversible side effects | Medium (extra MRT/MV + disocclusion pass) | **Infeasible** (~26k fixed-60Hz decomp funcs) |
| **3D World, Camera & Rigid Models** | Excellent | Good (fragile order matching) | **Excellent** (world-eye + Shepperd SLERP + TRS) | Excellent (if de-mutated) | Edge/disocclusion artifacts on fast pans | N/A |
| **Skinned Characters (Link / Enemies)** | Excellent | **Broken** (interpolates post-`inv_bind` `pal[i]`) | **Excellent** (interpolates pre-`inv_bind` `world[bone]`, then `* inv_bind`) | Excellent | Smearing/ghosting on sword swings & limbs | N/A |
| **Lighting, Shadows, RTT, Water UVs** | Good | **Broken specular** (view-space `FL_POS` lags at 60 Hz) | **Excellent** (world lights re-transformed by `View(alpha)`, RTTs replayed) | Risky (capture ring / RTT re-entry) | Ghosting on shadows, water, transparencies | N/A |
| **Wall-Merge 2D Painting** | Custom hook | Broken (dynamic strip overwritten) | **Clean** (128x128 RTT replayed + snapshotted strip lerped) | Risky (re-entry into strip/RTT) | Severe artifacts on pop-in/out | N/A |
| **120 / 144 Hz (2.4x) / VRR** | Arbitrary `alpha` | Arbitrary `alpha` | **Exact arbitrary `alpha in (0, 1]`** | Arbitrary `alpha` | Artifacts worsen at non-0.5 `alpha` | Full `dt` rewrite |
| **Sub-Frame GPU/CPU Cost** | Low | Low | **Very Low** (~100-400 3DS draws, 80-90% `memcmp` fast-path) | Higher (re-runs game C++ trees) | High on GLES 3.2 / iGPUs | Higher CPU |
| **Save-State & `AGENTS.md` Safety** | Moderate | Very High | **Very High** (host-only module, zero saved statics) | **High Risk** (mutates 3DS RAM mid-tick) | High | Destroys determinism |

### Why Rejected Approaches Are Disqualified (Verified Evidence)
- **Re-invoking the game draw phase:** `func_002E3DF4` -> `func_003F8250`
  ([native/sdk/eft.c](../../native/sdk/eft.c) line 145) fuses particle simulation stepping with
  draw command emission and emitter reaping; `func_0014C108` destructively drains a framebuffer
  capture ring buffer; `func_002FE9CC`/`002FEA3C` flip double-buffered sub-list slots. Calling draw
  multiple times per tick doubles particle speed and corrupts capture/list state.
- **Pure untagged `render.c` replay:** Raw bone uniforms `c[25..84]` already have `inverse_bind`
  baked in ([native/sdk/h3d.c](../../native/sdk/h3d.c) line 1855), causing limb shrinkage/skew
  under interpolation; fragment lights (`FL_POS`) are pre-transformed to view space
  ([native/sdk/light.c](../../native/sdk/light.c) line 469); frustum culling (`001312BC`) changes
  draw order every time an object enters/leaves view.
- **Native 120/144 Hz simulation:** [native/gameplay/link_walk.c](../../native/gameplay/link_walk.c)
  (line 18) documents per-frame world-unit integration at fixed timestep 1 (`SPEED_ON_GROUND = 0.095f`),
  and hundreds of decompiled `StateMgr` counters, camera blend countdowns (`00121634`), quake
  timers (`rumble_hooks.c`), and dialogue `<wait>` tags assume exact 60 Hz ticks.

---

## 4. `native/render/interp.{h,c}` Architecture & Data Structures

### 4.1 Command-Buffer Address Tagging (Avoiding `ROp` Pool Deduplication Collisions)
`render_rec(p, &op)` ([native/render/render.c](../../native/render/render.c) line 4597) deduplicates
identical `ROp`s into a shared pool slot (`tok`). Two distinct actors sharing an identical matrix
on a tick get the **same `tok`**, so keying tags by `tok` would collide.

Instead, producers attach semantic tags to the **3DS command-buffer write address `(uintptr_t)p`**
where `{tok, RENDER_MARK}` is written. Within one frame's command buffers, every emitted dynamic
transform op has a distinct `p`, and `render_exec_cmds()`
([native/render/render.c](../../native/render/render.c) line 5017) walks that exact address `a`.
The per-tick `cmd_addr -> Tag` open-addressed hash table lives in `interp.c` and is cleared when the
frame commits, leaving `ROp`, `PoolEnt`, and `render_pool_export()` completely untouched.

### 4.2 Public Interface (`native/render/interp.h`)

```c
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "render.h"

struct H3dVtx;

enum {
    INTERP_OFF      = 0,  /* native 60 Hz; zero capture overhead */
    INTERP_120      = 1,
    INTERP_144      = 2,
    INTERP_MATCH    = 3,  /* match primary display refresh / VRR */
    INTERP_UNLOCKED = 4,  /* uncapped sub-frames within each 60 Hz tick */
};

typedef enum {
    ITAG_NONE = 0,
    ITAG_CAM_PROJ,       /* 00130C1C / 00131244: 4x4 proj (4 regs) */
    ITAG_CAM_VIEW,       /* 00130C1C / 00131244: 3x4 view (3 regs) */
    ITAG_NORM_HEMI,      /* 00170378 / albw_h3d_norm_hemi: 3x4 normal mtx (3 regs) */
    ITAG_RIGID_WORLD,    /* 00170558 / 00387E58 / 002C3870 / 00171510: 3x4 world (3 regs) */
    ITAG_SKIN_PALETTE,   /* 005683D0 / 00568224: first ROP_VS_FLOAT of nb<=20 bone palette */
    ITAG_SKIN_CONT,      /* subsequent split ROP_VS_FLOAT chunks of same palette (skipped) */
    ITAG_MAT_TEXMTX,     /* 00565204: TexMtx0..2 (8 regs) or TexTran (1 reg) */
    ITAG_FL_POS,         /* sdk/light.c 00562978: ROP_FL(FL_POS) keyed by light_obj */
    ITAG_EFT_CAM,        /* sdk/eft.c 002E39E8: particle pass c85..c92 */
    ITAG_EFT_PARTICLES,  /* Phase 3: instanced particle block c[1+10n..10+10n] */
    ITAG_LYT_RECTS,      /* Phase 3: nw::lyt c32..c95 modelview/rect pool */
} InterpTagKind;

/* Lifecycle (GL thread) */
void interp_set_enabled(int enabled);
int  interp_is_enabled(void);
int  interp_can_replay(void);
void interp_reset(void);               /* call on save-state load, rescale, mode toggle */

/* Capture hooks (sdk/gfx.c, render.c, render/h3d.c — GL thread) */
void interp_capture_ensure_open(uint64_t sim_tick);
void interp_capture_commit(void);      /* seals curr_frame after display B2L / kick */
void interp_capture_fill(uintptr_t start, uint32_t size, uint32_t value, int bits);
void interp_capture_copy(uintptr_t src, uintptr_t dst, uint32_t size);
void interp_capture_b2l(uintptr_t src, int sw, int sh, int sfmt,
                        uintptr_t dst, int dw, int dh, int dfmt, int flip, int aa,
                        int screen_id); /* 0 top, 1 bottom, -1 non-display RTT */
void interp_capture_op(uintptr_t cmd_addr, const ROp *op);
void interp_capture_raw_draw(const ROp *op, uint32_t vmin, uint32_t vmax,
                             const void *idx_ptr, uint32_t idx_bytes);
void interp_capture_h3d_dyn_draw(const ROp *op, const struct H3dVtx *v,
                                 const void *idx_ptr, uint32_t idx_count,
                                 int index_u16, uint32_t max_vert);

/* Replay (GL thread, host-only memory; never dereferences live 3DS RAM) */
void interp_replay(float alpha, int skip_bottom);
const void *interp_curr_display_mem(int screen); /* last B2L DisplayBuffer dst of curr_frame */

/* Producer semantic tag hooks (game thread during command recording; no GL) */
void interp_tag_cam_proj(uintptr_t cmd_addr, uint32_t rnd, uint32_t pass_idx);
void interp_tag_cam_view(uintptr_t cmd_addr, uint32_t rnd, uint32_t pass_idx);
void interp_tag_norm_mtx(uintptr_t cmd_addr, uint32_t loc);
void interp_tag_rigid_world(uintptr_t cmd_addr, uint32_t owner_ptr, uint32_t res_ptr, uint16_t sub_id);
void interp_tag_skin_palette(const uintptr_t *cmd_addrs, int n_ops, uint32_t skel, uint32_t mesh,
                             uint16_t sub_idx, uint8_t reg, uint8_t kind, uint8_t nb,
                             const float *world_mats, const float *inv_bind_mats, const uint16_t *bone_ids);
void interp_tag_mat_texmtx(uintptr_t cmd_addr, uint32_t mat_state, uint8_t sub_id, uint8_t reg, uint8_t count);
void interp_light_world_set(uint32_t light_obj, uint8_t type, const float world_pos[3], const float world_dir[3]);
void interp_tag_fl_pos(uintptr_t cmd_addr, uint32_t light_obj);
void interp_tag_eft_cam(uintptr_t cmd_addr, uint32_t pass_idx, uint8_t reg, uint8_t count);
void interp_note_camera_cut(void);

typedef struct {
    uint64_t replays, fast_path_poses, slerp_poses, snapped_poses, cuts;
    uint32_t last_cmds, last_vtx_bytes, last_aux_bytes;
} InterpStats;
InterpStats interp_stats(void);
```

### 4.3 Double-Buffered `InterpFrame` Layout & Display-Buffer Ownership
`interp.c` maintains two grow-only `InterpFrame` buffers (`g_frames[2]`, zero steady-state
`malloc`/`free`, ~2-4 MB total host RAM):

- `cmds[]`: Flattened `ICmd` array (`ICMD_FILL`, `ICMD_COPY`, `ICMD_B2L`, `ICMD_ROP`,
  `ICMD_RAW_DRAW_SNAP`, `ICMD_H3D_DYN_SNAP`). `ROP_CALL` is expanded inline during capture so
  replay never touches mutable 3DS command buffers or double-buffered sub-lists.
- `aux[]`: Host arena holding tagged pose payloads (`Mtx34`, `Mtx44`, per-bone `world[b]` +
  `inv_bind[b]`, world-space light pos/dir).
- `vtx[]`: Host arena holding snapshotted vertex/index bytes for dynamic CPU geometry (`ROP_DRAW`
  active `R.attr[]` ranges and `H3D_DRAW` where `h3d_vtx_ext(v) && v->dynamic`). Static BCH VBOs
  (`!v->dynamic`) and `RPROG_FONT_RECT` quads are zero-copy.
- `htab[]`: Per-frame open-addressed hash table keyed by composite
  `PoseKey { uint32_t owner_ptr, res_ptr; uint16_t sub_id; uint8_t kind; }` for `O(1)` lookup of
  `prev_frame` poses. Including `res_ptr` + `seen_in_prev_tick` guards against actor heap-slot
  reuse.
- `display_dst[2]`: Records the exact `DisplayBuffer` address targeted by `ICMD_B2L` for top (`0`)
  and bottom (`1`) screens during that frame.
  - **Display-buffer ring invariant:** In `func_00322460`, Tick `k-1`'s `nngxRunCmdlist` transfers
    into DisplayBuffer `B_{k-1}`, and Tick `k`'s `nngxSwapBuffers` + `present_now()` scan out
    `G.shown_mem[s] == B_{k-1}` BEFORE Tick `k`'s `nngxRunCmdlist` runs for `B_k`. Thus, when
    interpolating `(k-2 -> k-1)` inside Tick `k`'s `present_now()`, `curr_frame` IS Tick `k-1`
    whose `ICMD_B2L` writes directly to `B_{k-1} == G.shown_mem[s]`. If Phase 3 shifts presentation
    immediately after Tick `k`'s `kick()`, scanout must read `interp_curr_display_mem(s)` (`B_k`)
    rather than `G.shown_mem[s]`.

### 4.4 Atomic Multi-Chunk Framing
Because a single 60 Hz frame can execute multiple `RQ_CMD3D` requests or split `kick()` calls before
transferring the top display buffer, `interp_capture_ensure_open(sim_tick)` opens `curr_frame`
lazily on the first request after a commit, and `interp_capture_commit()` seals `curr_frame` at the
end of `kick()` once a top-screen `RQ_B2L` has been observed (discarding partial/non-display utility
kicks without overwriting valid frame history).

---

## 5. Exact Producer & Renderer Hook Map

### 5.1 Capture Hooks (Phase 0)

| File & Symbol | Exact Hook |
|---|---|
| [native/sdk/gfx.c](../../native/sdk/gfx.c) `exec_request()` (line 573) & `kick()` (line 629) | Call `interp_capture_ensure_open(g_sim_tick)` on first request; record `RQ_FILL`, `RQ_COPY`, `RQ_B2L` (passing `screen_id = b ? b->screen : -1`); seal via `interp_capture_commit()` after `kick()` completes when a display transfer occurred. |
| [native/render/render.c](../../native/render/render.c) `render_exec_cmds()` (line 5002) & `render_exec_op()` (line 4781) | Pass marker address `a` into `g_exec_cmd_addr` around `render_exec_op(&copy)` (0 for decoded `Blob` / `h3d_translate_call` ops). Record non-`ROP_CALL`, non-`ROP_DRAW`, non-dynamic-`H3D_DRAW` leaf ops when capturing and `!g_replaying`. |
| [native/render/render.c](../../native/render/render.c) `ROP_DRAW` / `draw_setup()` (lines 4102, 4906) | After resolving `vmin`/`vmax` and `ia`, call `interp_capture_raw_draw()` to snapshot active `R.attr[0..11]` vertex ranges + index bytes into `curr.vtx`. |
| [native/render/h3d.c](../../native/render/h3d.c) `draw()` (line 847) | When `h3d_vtx_ext(v) && v->dynamic`: call `interp_capture_h3d_dyn_draw()` snapshotting a copy of `*v`, active `baddr[0..nbuffers-1]` ranges (`max_index + 1` verts), and index bytes. During replay, upload into a dedicated host scratch VBO/IBO (`g_interp_dyn_vbo`/`ibo`), never reading `v->baddr[]` from 3DS RAM. |
| [native/render/render.c](../../native/render/render.c) `render_ss_loaded()` (line 5075) & `render_set_scale()` | Call `interp_reset()`. |

### 5.2 Semantic Tag Hooks (Phase 1)

| Producer File & Symbol | Hook & Key |
|---|---|
| [native/sdk/h3d.c](../../native/sdk/h3d.c) `camera_rec()` (line 1674; callers `00131244`, `00130C1C`) | Tag `ProjMtx` write address (`ITAG_CAM_PROJ`) and `ViewMtx` write address (`ITAG_CAM_VIEW`) with `(rnd, pass_idx)` (`pass_idx` counter lives inside `interp.c`, reset on commit). |
| [native/sdk/h3d.c](../../native/sdk/h3d.c) `func_00170378()` (line 2250) & `albw_h3d_norm_hemi()` (line 2263) | Tag `NormMtx` (`loc + 0x12`) with `ITAG_NORM_HEMI`. |
| [native/sdk/h3d.c](../../native/sdk/h3d.c) `func_00170558()` (line 2038), `func_00387E58()` (line 2105), `func_002C3870()` (line 2147) | Tag unskinned world matrix (`ctx_mtx34`) with `ITAG_RIGID_WORLD` keyed by `(model_or_obj, res_model, source_id)`. |
| [native/game/func_00171510.c](../../native/game/func_00171510.c) (line 42) | Tag wall-painting strip `h3d_rec_matrix34` with `ITAG_RIGID_WORLD` `(model, 0x57414C4C, 0)` and associate `model` with the subsequent dynamic `H3D_DRAW`. |
| [native/sdk/h3d.c](../../native/sdk/h3d.c) `func_005683D0()` (line 1833) & `func_00568224()` (line 1807) | Capture raw pre-`inv_bind` `world[bone]` (`G32(skel, 0x14) + bone*0x30`) and static `inv_bind[bone]` (`G32(G32(mesh, 0x2C), 0x70) + bone*0x64 + 0x2C`), plus `bone_ids[]`. **Split-palette handling:** because `ROP_VS_FLOAT` holds at most 16 vec4 regs ([render.h](../../native/render/render.h) line 226) and `nb <= 20` bones emit up to 60 regs (1-4 ops), tag op 0 as `ITAG_SKIN_PALETTE` and ops `1..n_ops-1` as `ITAG_SKIN_CONT` (skipped at replay while op 0 uploads all `nb * 3` interpolated regs). |
| [native/sdk/h3d.c](../../native/sdk/h3d.c) `func_00565204()` (line 2200) | Tag `TexMtx0..2` (8 regs, `sub_id = 0`) and `TexTran` (1 reg, `sub_id = 1`) with `ITAG_MAT_TEXMTX` keyed by `st`. |
| [native/sdk/light.c](../../native/sdk/light.c) `view_light()` (line 469) & `func_00562978()` (line 204) | Record world-space `dir` (`L+0x40`) and `pos` (`L+0x1C`) via `interp_light_world_set(obj, type, pos, dir)` on eye 0 (`00567734` and `view0` pass of `00567AFC`); tag `FL_POS` marker address in `00562978` with `ITAG_FL_POS(obj)`. Preserves `sizeof(Side)` and `LSD1`. |
| [native/sdk/eft.c](../../native/sdk/eft.c) `func_002E39E8()` (line 131) + [native/sdk/h3d.c](../../native/sdk/h3d.c) `h3d_translate_live()` (line 965) | Tag `ROP_VS_FLOAT` ops writing particle pass camera registers `c85..c92` ([native/render/effects.c](../../native/render/effects.c) line 17) as `ITAG_EFT_CAM`, immediately camera-locking all particles in Phase 1. |
| [native/game/func_00120FBC.c](../../native/game/func_00120FBC.c) | Call `interp_note_camera_cut()` when camera blend frames `== 0`. |

---

## 6. Interpolation Math & Discontinuity Guards

All routines are pure IEEE-754 single precision (`-msse2 -mfpmath=sse -ffp-contract=off`), host-tested
in `native/render/test/interp_test.c`.

1. **Bit-Identity Fast Path (~80-90% of poses):** `if (memcmp(prev, curr, bytes) == 0)` emit `curr`
   directly with zero trig or decomposition.
2. **Camera `ViewMtx` (`3x4` `[R | t]`):**
   - Extract orthonormal $R$ and world eye $E = -R^T t$; convert $R \to q$ via Shepperd's method.
   - **Global Cut Guard** (evaluated once per tick on primary 3D pass): set `curr.cut_detected = 1`
     if any holds: explicit `interp_note_camera_cut()`, $\|E_1 - E_0\|_2 > 3.5$ units, forward dot
     $F_0 \cdot F_1 < 0.82$ ($\sim 35^\circ$), `ProjMtx` perspective/ortho flip or $>25\%$ focal
     jump, or `curr.tick_id != prev.tick_id + 1`.
   - Shortest-arc align ($\text{dot}(q_0, q_1) < 0 \Rightarrow q_1 = -q_1$),
     $q(\alpha) = \text{slerp}(q_0, q_1, \alpha)$ (`nlerp` when $\text{dot} > 0.9995$),
     $E(\alpha) = \text{lerp}(E_0, E_1, \alpha)$, rebuild $t(\alpha) = -R(q(\alpha)) E(\alpha)$.
   - Cache active `g_replay_view` and `g_replay_eye` for downstream `NormMtx`, `FL_POS`, and `eft`.
3. **Rigid `WrldMtx` & Skinned Bone `world[b]` (`3x4` `[A | T]`):**
   - Per-object jump guard: snap to `M1` if $\|T_1 - T_0\|_2 > 4.0$ units, any column scale
     $s_j < 10^{-5}$, scale ratio $> 2.5\times$, or $\text{sign}(\det(A_0)) \neq \text{sign}(\det(A_1))$.
   - Handle mirrored props ($\det(A) < 0$) by negating $s_0$ and column 0; normalize columns (with
     Gram-Schmidt guard for mild shear) -> $q$; SLERP $q$, LERP $T$ and $S$; rebuild
     $[R(q(\alpha)) \cdot \text{diag}(S(\alpha)) \mid T(\alpha)]$.
   - **Skinned palette (`ITAG_SKIN_PALETTE`):** Interpolate each bone's `world[bone]` via the routine
     above (keyed by `(skel, mesh, bone_id)`), then multiply by static `inv_bind[bone]` when
     `kind & 1` (smooth skinning), and upload all `nb * 3` registers in one `render_set_vs_float()`.
4. **Derived Pass State:**
   - `ITAG_NORM_HEMI`: Derive from `g_replay_view`'s upper 3x3 (preserving zero translation).
   - `ITAG_FL_POS`: Interpolate world-space `pos`/`dir`, then apply [sdk/light.c](../../native/sdk/light.c)
     lines 473-488 with `g_replay_view` and run `fraglight_exec()`.
   - `ITAG_MAT_TEXMTX`: Periodic wrap-safe LERP (`d = b - a; if (fabsf(d) > 0.5f && fabsf(d) < 1.0f) d -= copysignf(1.0f, d);`)
     so scrolling water/lava does not glitch backward on `0.99 -> 0.01`.
   - `ICMD_H3D_DYN_SNAP` (wall-merge strip): Match `prev_frame` by `owner_ptr`; if vertex count,
     buffer count, layout, and indices match and max vertex delta `< 0.75` units, linearly blend
     position/UV attributes into a scratch upload buffer; else snap for 1 tick on corner topology
     change.
   - **Read-Modify-Write Target Guard:** Track VRAM surfaces cleared by `ICMD_FILL` in `curr_frame`.
     If a pass targets an uncleared persistent RTT, skip re-blending on sub-frames (`alpha < 1.0`).

---

## 7. Dual-Clock Pacing, Latency Analysis & Presentation Loop

### 7.1 Dual-Clock Monotonic `(t_prev, t_curr]` Schedule ([native/platform/pacing.h](../../native/platform/pacing.h))
The existing rational 60 Hz `PaceClock` (`5,000,000,000 / (3 * speed)` ns) remains the single master
simulation and vblank clock (`plat_vblank_count()` / `plat_vblank_until()`), guaranteeing exact
60.000 Hz gameplay, audio, and `ALBW_RECORD`/`ALBW_REPLAY` cadence.

A pure-C `InterpPacer` tracks display refreshes $t_d \in (t_{\text{prev}}, t_{\text{curr}}]$ and
computes monotonically increasing phase:

$$\alpha = \text{clamp}\!\left(\frac{t_d - t_{\text{prev}}}{t_{\text{curr}} - t_{\text{prev}}},\; 0.0,\; 1.0\right)$$

- **60 Hz:** `[1.000]` (interpolation bypassed, zero overhead).
- **120 Hz (2.0x):** `[0.500, 1.000]` every tick.
- **144 Hz (2.4x):** exact 5-tick = 12-refresh cycle:
  `[0.417, 0.833]` -> `[0.250, 0.667]` -> `[0.083, 0.500, 0.917]` -> `[0.333, 0.750]` -> `[0.167, 0.583, 1.000]`.
- **Slow-motion / Fast-forward:** When `g_dbg_speed == 0` (unlimited / headless CI) or `> 100`
  (fast-forward), bypass interpolation (`alpha = 1.0`, zero extra sub-frames). When
  `0 < g_dbg_speed < 100` (slow-motion), scaling `t_curr - t_prev` by `100 / g_dbg_speed` gives
  smooth 120/144 FPS slow motion automatically.

### 7.2 Monotonic Ordering & `plat_end_frame` Preservation
**Critical ordering rule:** Sub-frame 0 (`alpha_0`, e.g., `0.500` at 120 Hz or `0.250` on Tick 1 of
144 Hz) MUST be replayed **before** `plat_end_frame()`'s first `render_scanout` +
`SDL_GL_SwapWindow()`. Presenting `alpha = 1.0` first and then interpolating `alpha = 0.5` would
jump motion backward every tick.

```
present_now(shown, shown_mem)  [native/sdk/gfx.c:352]
  1. plat_interp_tick_begin(&alpha0)  [noinline]
  2. If active && alpha0 < 0.9999f: interp_replay(alpha0, skip_bottom)
  3. render_scanout(0..1, shown_mem)  [existing loop]
  4. plat_end_frame()  [native/platform/platform.c:3325 — PROLOGUE & 0x3ec FRAME UNCHANGED]
       - Once-per-tick: albw_ss_frame_point(), shot_maybe(), prof_frame(), plat_composite()
         (includes PBO readbacks & plat_rumble_frame()), albw_sched_block_begin(),
         SDL_GL_SwapWindow(last) [presents alpha0], menu_run() [paced at T_disp],
         ne_service(), plat_qol_frame(),
       - frame_pace(now) [noinline, line 3287] -> plat_interp_subframes(now, shown_mem) [noinline]:
           While next display time t_d <= sim_curr_ns - sim_margin:
             (a) Wait/pace to t_d if software/VRR mode (inside sched_block)
             (b) albw_sched_block_end()
             (c) interp_replay(alpha, skip_bottom) -> render_scanout() -> plat_composite_subframe()
             (d) plat_poll_subframe()  /* window/menu events + OR-latch button edges */
             (e) albw_sched_block_begin()
             (f) SDL_GL_SwapWindow(last)
       - albw_sched_block_end()
  5. render_frame_end()  [native/sdk/gfx.c:362]
  6. pump(true) -> plat_poll()  [consumes OR-latched button edges + plat_qol_input()]
```

### 7.3 Input-to-Photon Latency Analysis & Latency-Absorption Path
- **Baseline in-place (`present_now()`):** Because `func_00322460` already has a 1-frame 3DS GPU
  pipeline (`nngxRunCmdlist` renders Tick `k` at the end of Tick `k`, and Tick `k+1` swaps/presents
  it), interpolating `(k-2 -> k-1)` inside Tick `k`'s `present_now()` adds **+8.33 ms avg**
  (+16.67 ms at `alpha = 0` down to 0 ms at `alpha = 1`) over vanilla 60 Hz, and disables
  `PaceLate`'s 60 Hz late-start delay (since sub-frames actively fill the 16.67 ms window).
- **Zero-Added-Latency Pipeline (Decision D3 — Phase 2 vs Phase 3):** Because `kick()` runs
  synchronously on the CPU/GL thread at the end of Tick `k`, `curr_frame` for Tick `k` is ALREADY
  captured 16.67 ms before Tick `k+1`'s `nngxSwapBuffers`! Shifting the `(k-1 -> k)` sub-frame
  presentation slice immediately after Tick `k`'s `kick()` (reading `interp_curr_display_mem(s)`,
  while keeping `albw_ss_frame_point()` and display-CS `*data_00715160` unlock hygiene intact)
  **absorbs ALBW's built-in 1-frame 3DS pipeline delay**, achieving **equal or lower input-to-photon
  latency than native 60 Hz** even with 2-frame interpolation.

### 7.4 VSync, Sub-Frame Input Latching & UI/Config
- **VSync Policy ([native/platform/platform.c](../../native/platform/platform.c) `plat_apply_vsync`,
  line 1344):** When `frame_rate == 60`, behavior is 100% unchanged. When interpolation is active:
  - `LAYOUT_VSYNC_OFF` or `INTERP_UNLOCKED`: `swap_interval = 0`.
  - `LAYOUT_VSYNC_AUTO` / `LAYOUT_VSYNC_ON`: if `INTERP_MATCH` or `|target_hz - display_hz| <= 1.5`
    (including 120 Hz and 144 Hz!), request adaptive `-1` -> `1` -> `0`; if `display_hz / target_hz`
    is an integer `k` (e.g., 120 FPS on 240 Hz), request `-k` / `k`; else `0` + rational software
    pacer (`SDL_DelayNS` + `ALBW_PACE_SPIN_US`).
- **Input Edge Latching:** `plat_poll_subframe()` pumps SDL window/display/menu events immediately
  at display Hz and OR-accumulates button presses into `g_subframe_pressed_latch`, consumed once
  per 60 Hz tick by `plat_poll()` (never dropping quick taps, never double-firing, never touching
  `plat_qol_input()` during `ALBW_REPLAY`).
- **Config & Menu ([native/platform/layout.h](../../native/platform/layout.h),
  [native/platform/menu.c](../../native/platform/menu.c)):** Add `LayoutConfig.frame_rate`
  (`frame_rate 60 | 120 | 144 | match | unlocked` in `layout.cfg`; `ALBW_FPS` env override),
  `Esc -> Video -> Frame Rate`, native-Hz pacing in `menu_run()` (line 2535), and presented+sim
  FPS readout in the OSD/title.

---

## 8. Phased Implementation & Verification Matrix

### Phase 0: Replay Scaffolding & Bit-Exact 60 Hz Validation
- **Deliverables:** `native/render/interp.{h,c}`, capture hooks in `sdk/gfx.c`, `render.c`,
  `render/h3d.c`, `ALBW_INTERP_TEST_REPLAY=1` (`alpha = 1.0` replay), add `render/interp.c` to
  [native/render/test/build.sh](../../native/render/test/build.sh).
- **Acceptance Gates:**
  1. `native/render/test/build.sh` and `tools/run_host_tests.sh` pass (32- and 64-bit).
  2. Pixel-identical (`0` differing pixels) `ALBW_SHOT` PPMs vs baseline across Title, Link's
     House, Hyrule Overworld, Hyrule Castle, Swamp Palace (fog), Lorule Fissure, Wall-Merge.
  3. Zero `albw_*`/`interp_*` stubs in `build/stubs.c`; zero exported GL symbols in `.dynsym`.
  4. `bash windows/build_windows.sh` passes `imports, all provided`.
  5. `llvm-objdump -d` confirms unchanged prologues for `plat_end_frame`, `albw_ss_frame_point`,
     `do_save`, `wait_vblank`, `present_maybe`.

### Phase 1: Core 3D Interpolation
- **Deliverables:** Pose hash table, math & cut guards in `interp.c`; semantic tag hooks in
  `sdk/h3d.c`, `sdk/light.c`, `sdk/eft.c`, `game/func_00171510.c`, `game/func_00120FBC.c`; new host
  unit test `native/render/test/interp_test.c` wired into `tools/run_host_tests.sh`; debug flags
  `ALBW_INTERP_ALPHA=0.5` and `ALBW_INTERP_TRACE=1`.
- **Acceptance Gates:**
  1. `interp_test` (32- & 64-bit, `-Werror`) passes: SLERP shortest-arc/hemisphere flip, TRS +
     mirrored negative-determinant matrices, pre-`inv_bind` bone pivot accuracy, orbital world-eye
     camera, view-space light re-transform, wrap-safe UV (`0.98 -> 0.02` @ `0.5` = `0.00`), cut &
     jump snap thresholds.
  2. Visual check at `ALBW_INTERP_ALPHA=0.5`: clean mid-poses on Link run/roll/sword swing,
     orbiting camera, enemies, shadows, water UVs, specular highlights, camera-locked particles,
     and wall-merge painting (RTT + strip).
  3. Mid-motion save-state load produces zero ghost frame; room/fissure cuts trip `cuts >= 1`.

### Phase 2: Dual-Clock Pacing, High-Refresh Modes & Menu UI
- **Deliverables:** `InterpPacer` in `pacing.h`; `plat_interp_tick_begin`/`plat_interp_subframes`
  & `plat_composite_subframe` in `platform.c`; `plat_apply_vsync` update; `layout.{h,c}` + `menu.c`
  settings & native-Hz `menu_run()`; `ss_convert.c` `never_blocks[]` entries; extended
  `native/platform/test/pacing_test.c`.
- **Acceptance Gates:**
  1. `pacing_test` verifies exact monotonic `alpha` schedules for 60 / 120 / 144 (5-tick exact
     cycle) / 165 / 240 Hz, slow-mo (`speed=50`), fast-forward/unlimited bypass, and zero drift.
  2. `ALBW_PACE_TRACE=1` shows exact 60.000 Hz sim/audio cadence + tight frame-time histogram at
     120 Hz, 144 Hz, and VRR.
  3. Controller rumble test (`rumble_is_active_target() == 1`, spawned player `o->valid == 1`) and
     `ALBW_RECORD`/`ALBW_REPLAY` determinism test pass unchanged.
  4. Single-screen mode (`items_composite`/`skip_composite`/`title_composite`), dual-window
     (`g_separate`), Esc menu, Linux + Windows (`ALBW.exe`) verified.
  5. `never_blocks[]` `nm` audit (`== 1` in `build/albw` & `build/win/albw`) and legacy save-state
     load pass.

### Phase 3: Polish (Per-Particle Motion, 2D HUD/Minimap, Fillrate & Latency Pipeline)
- Per-particle instanced interpolation (`c[1+10n..10+10n]` in `sdk/eft.c` keyed by emitter + slot
  + monotonic age, with bounded velocity fallback `c5 - (1 - alpha) * c6`).
- Animated `nw::lyt` 2D HUD / minimap pane interpolation (`c32..c95` with UV/texture guards).
- Single-screen bottom-screen sub-frame skip optimization (~20-30% GPU savings when hidden).
- Latency-absorption pipeline evaluation (if not pulled into Phase 2 via Decision D3).

---

## 9. Explicit Not-Built List & Open Decisions

### Not Built (By Design)
- **No native 120/144 Hz simulation (`dt` scaling):** Disqualified by ~26k fixed-60Hz decomp funcs.
- **No screen-space optical-flow / motion-vector frame generation:** Worse quality & heavier GPU
  cost than true geometric replay at 3DS draw counts.
- **No game-memory mutation / draw-phase re-entry:** Unsafe side effects and save-state hazard.
- **No speculative extrapolation past `alpha = 1.0`:** Overshoots collisions/walls and breaks
  cut/stop responsiveness.

### Open Decisions
- **D1 (Default mode):** Default `frame_rate` to `60` (opt-in) during Phases 0-2, then reconsider
  `match` once verified across Linux/Windows/macOS/Android?
- **D2 (First implementation PR scope):** Land Phase 0 + Phase 1 first (replay engine + 3D math +
  unit tests), or Phase 0-2 together for immediate live 120/144 FPS testing?
- **D3 (Minimal-latency pipeline timing):** Pull the post-`kick()` latency-absorption pipeline (to
  absorb ALBW's built-in 1-frame 3DS GPU pipeline delay) into **Phase 2** rather than deferring to
  Phase 3, given the minimal-input-lag goal?
- **D4 (Bottom-screen cadence):** Skip bottom-screen replay on sub-frames (`alpha < 1.0`) when
  hidden in single-screen mode by default, or also when unchanged in dual-screen mode?
