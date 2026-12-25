# SPEC: Low-End Rendering: Stop Drawing the Unseen Right Eye, Then Measure What Is Left

| | |
|---|---|
| Status | **Proposed 1.0 disposition: Phases 0-1 are 1.0 work (low-end performance, allowed by the freeze; Phase 1 also feeds item 6, the published floor). Phase 2 only if Phase 0 or 1 points to it. Phase 3 parked.** DRAFT rev 3 (2026-12-21, after the cross-family review, section 11). **4.1 is built and tested on Linux (2026-12-22, section 12); it ran on Windows with a real GPU too, and is in v0.8.0 (PR #196); the Android run of section 6 is still to do. 4.2 and Phases 0, 2 and 3 are not built.** |
| Base | `origin/master` @ `9b8030b8` |
| Related | Issue #184 (Galaxy A03 Core, PowerVR GE8322), #163 (Celeron N5100), [SPEC-perf-metrics.md](SPEC-perf-metrics.md) Phase 3 (GPU timers), [STATUS.md](../../STATUS.md#road-to-10) item 6 |
| Decision owner | The project owner |
| **Recommendation** | **Build Phase 1: it halves the top screen's 3D draws on every device, and the picture was identical in every scene tested. It becomes the default only after the merge gate in section 6. Publish the reporter's phone as below the floor.** |

Confidence: **H** measured, or read in our source; **M** strong inference from measurements; **L** estimate or
outside source only. Line numbers drift; go by the named symbol.

## 1. Problem

v0.7.0 on a Galaxy A03 Core (SC9863A, 8x Cortex-A55, PowerVR GE8322, 2 GB) runs at 6-11 fps with
Resolution 1x and particles, fog and widescreen off. One game tick is one picture, so 9 fps is also about
15% game speed: the player sees slow motion while the audio plays normally. The reporter asked for a scale
below 1x and a 30 fps cap, and the log's `top composite` label pointed at the wrong cause.

## 2. Evidence

### 2.1 In the field the phone is GPU-bound; "composite" is a wait

From the reporter's log: 289 slow-frame lines, all in Hyrule Field (area 0:10), without one frame that
contained a shader build. Only frames over 100 ms were logged, so the real mean is a little lower (114 ms).

| ms | frame | game | exec | composite | swap |
|---|---|---|---|---|---|
| median | 117.0 | 5.4 | 27.3 | 81.9 | 1.1 |

- One frame spent 919 ms building a shader, which let the GPU catch up. Its composite took **0.69 ms**. So
  composite's own CPU cost is under 1 ms and the rest is waiting. **H**
- **Frame times sit on the display's grid:** 282 of the 289 are within 2 ms of a multiple of 16.667 ms, mostly
  100, 117 or 133. Any forecast from them is only good to about one step of 17 ms. **H**
- In frames of equal length composite shrinks as exec grows (r = -0.99), but that is arithmetic, not evidence of a
  GPU wait: over all frames r = -0.16.
- Ruled out: driver work put off until then (the 919 ms frame submitted a normal scene and still composited in
  0.69 ms); our pixel readback (every sixth frame, the wait is in every frame); the 60 Hz limit alone (it rounds
  up by 17 ms at most). A GPU held at a low clock looks the same, and is still GPU-bound.
- The wait is most likely the driver blocking on the window's next buffer at the first `glClear` on
  framebuffer 0 (`plat_composite_to`, platform.c). **M**: only a system trace would prove the exact call.
- GPU time per picture is therefore about the mean frame time: **114 ms** in the field, 93-106 in caves and
  most dungeons, **166** in the Ice Ruins. **M** (no GPU timer exists yet; the
  Desert Palace figure is one 6 s window)
- **Outside the field the place of the wait is not shown:** the log has only the worst frame of each 10 s, where
  composite led 14 of 22, `game` 5 and `exec` 3.
- `game` + `exec` + the small rest is about 34 ms a frame (p95 48). As a CPU floor this is **L**: `exec` may
  itself contain driver waits. If it holds, the CPU alone would also miss 60 fps (field only).
- Frames with almost nothing on screen (loads, fades) take 17-20 ms with the same passes and window draw. So
  passes, blits and the window picture cost at most about 17 ms; the rest is the drawn scene. **M**

### 2.2 The port draws the top screen twice

The game draws the left eye (`func_0014C108`), then the right eye (`func_0014C804`), every tick, even with
the 3D slider at 0. The port never shows the right eye: `func_00601658` (sdk/gfx.c) shows display slots 0
and 1, and the right eye is slot 2. PLAN.md step 6 lists it as open work. **H**

Measured on the real game in WSL: 1x, desktop GL, the reporter's own seven areas at the warp entry points,
two consecutive frames each (the bottom screen is drawn in one of the two). Counts only; llvmpipe times say
nothing about this GPU. "Skipped" set `+0x21c |= 0x27` and `+0x218 |= 7` on every tick. The first version (4.1)
skips less, so these numbers must be taken again with it.

| Average per frame | Phone ms | Draws | Indices | Scene fragments | LUT rows sent | Fragments, right eye skipped |
|---|---|---|---|---|---|---|
| Hyrule Field 0:10 | 114 | 108 | 39.5k | 909k | 22 | 487k (-46%) |
| CaveLight 4:0 | 101 | 152 | 35.8k | 686k | 42 | 376k (-45%) |
| CaveDark 5:0 | 106 | 86 | 11.0k | 832k | 16 | 449k (-46%) |
| Swamp Palace 14:0 | 104 | 118 | 26.9k | 823k | 36 | 462k (-44%) |
| Desert Palace 18:0 | 93 | 116 | 19.0k | 828k | 12 | 466k (-44%) |
| Skull Woods 15:0 | 105 | 206 | 45.0k | 1,034k | 16 | 568k (-45%) |
| Ice Ruins 17:0 | 166 | 248 | 46.6k | 936k | 72 | 521k (-44%) |

**All 28 screenshots (7 areas, 2 frames, both screens) were byte-identical with and without the right eye.
H** for those scenes.
An earlier check repeated this (40 of 40 pictures) and compared 278 more across warps, fades, the pause menu and
the item menu: all identical. Wall-merge, Game Over, cutscenes, the map and widescreen are still untested.

### 2.3 What the remaining GPU time is spent on: not known

- About 0.9M fragments a frame should not take this GPU 100 ms by its paper peak. **L** (third-party spec)
- Neither vertices nor fragment count track time across the seven areas (r = 0.37 for fragments). **M**
- Ice Ruins, the slowest, sends the most lighting-table rows and has the most draws, but it is one data point. **L**
- **One sign that pixels matter most:** in the field the bottom screen adds about 130k fragments and 16-19 ms.
  At that rate the whole frame's 909k would take 111-131 ms, and it takes 114. It also adds 48 draws, so this is a
  lean, not a proof (**L**).
- Suspects, all from reading our code:
  1. `upload_rows` (fraglight.c) rewrites one lighting-table texture **between draws that sample it**, at
     8-44 points a frame. Imagination's guides warn that this makes the driver copy or stall.
  2. Every fragment program contains `discard`, and many opaque draws keep blending on with ONE/ZERO (136
     of 210 draws in one field frame). Both can weaken PowerVR's hidden-surface removal.
  3. All shader arithmetic is `highp`, with a 6-stage combiner loop over constant arrays.

### 2.4 Where the research reports disagreed

| Question | Resolution |
|---|---|
| Is the even/odd frame difference the bottom screen? | Yes. `func_00322880` toggles gate +0x189 when the vblanks it asked for have already passed, and clears it otherwise. The port's normal pacing moves the vblank count on when the frame is presented, which is before this check, so in every run measured (Linux and Windows, below and at 60 fps, and uncapped) it was drawn every second tick. Debug pacing (`ALBW_PACING_LEGACY=1`, uncapped, vsync off) can differ: about 16-19 ms per draw, 8-9 ms a frame on average (**M**) |
| 15-20 fps after skipping the right eye? | Too high for the field. 114 ms less one eye (45-53 ms) leaves 61-69 ms, which the display grid may round up to 67 or 83: **about 12-16 fps** (**L**) |

## 3. Goals and non-goals

Goals: stop spending GPU and CPU time on pictures nobody sees, with an identical picture; learn from the reporter's
phone what limits it before building more; make the next low-end log explain itself; publish an honest floor.

Non-goals: 60 fps on the GE8322; changes to how the game looks by default; stereo 3D output; frame
interpolation, which adds GPU work and stays off on such devices.

## 4. Phases

### Phase 0: one question to the reporter (no code, no build)

Same spot in Hyrule Field, standing still: 30 seconds at Internal 3D scale **1x**, then Copy diagnostic log and
paste it; then the same at **2x**. **One copy per setting:** the copy keeps the last
96 KiB, and the 289 slow-frame lines alone take 90 KB (30 seconds at 1x is about 260 lines), so a single copy at
the end would lose the 1x baseline.

`r` = `fps` at 1x / `fps` at 2x, from the `perf:` lines: their mean is not tied to the 17 ms grid as p50 is, and
they keep coming after the 1000-line cap. About `p = (r - 1) / 3` of the frame scales with pixels:

| Result | Meaning | Next |
|---|---|---|
| `p` 0.6 or more (`r` 2.8+) | Limited by pixels. **It does not say whether by shader arithmetic or by memory bandwidth** | A test APK with one switch for each (2B; 2A item 2), then the one that helps; sub-1x is worth reconsidering |
| `p` 0.3-0.6 | Mixed | Phase 2A, then measure again |
| `p` 0.3 or less (`r` under 1.9) | Limited by stalls, draws or passes | Phase 2A; sub-1x would gain little |

Heat would raise `r`: if it lands within 0.3 of a boundary, ask for one more 1x run. The driver version and the
streaming mode are at the start of the log, which only 4.2 item 3 will bring back. Phase 1 does not wait.

### Phase 1: skip the right eye, and fix the diagnostics (small; for 1.0)

**4.1 Right eye.** Wrap `func_0014C804`. The first version is deliberately narrow:

1. If `ALBW_RIGHT_EYE=1`, **or a capture is pending on entry (`*(int32_t *)(self + 0x1d0) > 0`)**, call the
   original unmodified. This stays until skipping is shown to be equivalent on such ticks. Unmodified is not the
   same as drawn: while the byte `+0x210` is not 0, the original itself draws no scene and takes no capture, in
   both eyes' passes, and the requests wait for a later tick.
2. Otherwise save both words on the stack, set `+0x21c |= 0x07` and `+0x218 |= 0x07`, call the original, and
   restore both words. The bottom pass (`func_0014B788`) tests `+0x218 & 4`: a leak would remove its effects.

| Word | Bit | What the right-eye pass leaves out |
|---|---|---|
| `+0x21c` | 1 | Opaque scene (`func_001321B8`) |
| | 2 | Layout callbacks (`func_0012EC04`, which also draws a finished capture) and the conditional overlay (`func_004AB5F0`) |
| | 4 | Effect passes 0 and 1 |
| | 0x20 | **Left clear at first:** all active fader callbacks (`func_0014A40C`: 15 faders and the layout parts drawn with them) |
| `+0x218` | 1, 2, 4 | Translucent scene, late scene, effect pass 2 |

The capture queue, two rectangle passes (`func_0014B258`, `func_0014B3D8`), one layout part (`func_0012E6EC`) and
the copy and clear after the pass still run. The game also sets these bits (`func_0014B1D4`), but outside
this pass, so the restore should overwrite nothing (**M**).

*Why captures are exempt.* `func_00231CE4` queues one request per eye with a shared "done" byte;
`func_0014C804` copies the right one, at one of two stages (after effect pass 1, or after effect pass 2);
`func_002FE2DC` then filters both images, and `func_00532CC0` picks one by eye. Its three callers
(`func_003AEF7C`, `func_00323A80`, `func_0026DEB0`) pick the left one for the left eye, so no visible use of the
right one is known (**M**). An early return would lose the request; a skipped scene would capture an undrawn image.
*Cost:* about one unmodified pass per capture, plus one for each tick on which `+0x210` keeps it waiting (those draw
no scene). The code that queues them does so once, when a menu backdrop opens
(`func_0026DF10`) or a transition starts a phase, not every tick (**M**; row 6 counts them).

*State the skipped passes would have changed.* `func_0012FC20` stores the current camera in the shared renderer
(`+0x28e8`, `+0x29f8`, `+0x29fc`, and the projection at `+0x2a00`); after a skip these keep the left eye's values.
Scene passes set them before reading. Two readers do not: effect passes 0 and 1, and one fader, `func_0037A9E8`.
That is safe while the scene is drawn. While a menu backdrop hides it, they can read what the previous tick left,
**also in the visible left pass**: now the left camera, previously perhaps the right one. Those effects lie under the
backdrop, and at 3D slider 0 both cameras should be equal (not checked): rows 3 and 6 decide. On the bottom screen
neither reads them. The layout matrix (`+0x6b4`) ends the same, because the fader step rewrites it. **M**: the search
cannot see offsets held in the ROM's constant tables.

*Where it goes.* A strong four-argument `func_0014C804` in its own file, a line in `native/wraps.txt`, and a strong
reference to `func_0014C804__decomp`. The object is in save states, so it holds no static state: the switch is
read in sdk/gfx.c, as render_early.c does. Neither function goes into `never_blocks[]`.

Expected (**L**): field 114 -> 61-69 ms (12-16 fps on the grid), Ice Ruins 166 -> 87-95 ms, Desert Palace 50-58 ms;
exec from about 27 ms to 15-17. The bottom screen was drawn every second tick in every run measured, at 60 fps
too (2.4), so a device that gets near 60 fps should keep the gain.

**4.2 Diagnostics**, as a separate PR:

1. Time the first clear on framebuffer 0 on its own and print it as `default_clear_ms`: the name says what is
   timed, not why it is slow. Keep `gpu_wait` for a value checked against GPU timers (item 6).
2. Add mean game / exec / default_clear_ms / swap to each `perf:` line. Today the 1000-line cap in perf.c runs out
   in the first area, so no other area had a breakdown.
3. Copy diagnostic log: keep the first 8 KB as well as the end, and cut at a line break (menu.c,
   `LOG_COPY_MAX`).
4. Android: set `ALBW_VERSION`. The log says "version unknown" because only the AppImage and the Windows
   loader set it.
5. Call `albw_perf_discontinuity` when the app returns to the foreground. The log has a 619 s "frame".
6. Log the GL extension string once: it shows whether GPU timer queries exist on this driver.

### Phase 2: only what the measurements point to

**2A. Same picture, fewer stalls** (small to medium). Each item gets its own switch, so that one test APK can
compare them on the phone.

1. Upload each lighting table once into its own row of a larger texture, and pass row numbers as uniforms.
   Nothing is then rewritten during a frame. Interpolation copies table contents (`fraglight_snapshot`) and replays
   them, so extend `fraglight_lut_test` and `interp_sandbox_test`, and run the 120 fps row of section 6.
2. Turn blending off when it is ONE/ZERO/ADD for colour and alpha. Compile `discard` only into programs that
   use the alpha test. This adds program variants: each needs its own program-cache key (`prog_bin_key_spec`), a
   `prog_cache_test` case, and a second launch with 0 builds.
3. CPU: send only the changed range of the 96 vertex uniforms (`upload_uniforms` sends all 1.5 KB when one
   changes), and shadow the constant attributes in h3d.c (about a third of all GL calls). About 20 of exec's
   27 ms is probably the driver (**L**), so fewer calls should help more than faster C.
4. Single-screen mode (this reporter uses it) draws a bottom screen nobody sees: up to 8-9 ms a frame here. The item
   icons, menus and Skip button are read from that picture, so investigate only.

**2B. Cheaper shaders** (medium; only if `p` is 0.6 or more): straight-line combiner code, then `mediump` for
combiner colours. `mediump` can change colours slightly, so it would be GLES-only and needs the owner's eye. The
same cache-key and warm-cache tests apply.

Tile load/store hints (`glInvalidateFramebuffer`) are worth 1-4 ms at most (**L**): only if the test APK shows a gain.

### Phase 3 (parked): adaptive frame skip

Run the game logic at 60 Hz and draw only every Kth tick. It fixes **speed, not smoothness**: after Phase 1, K = 4
could give full speed at about 15 pictures/s in the field (**L**). It is not a small change: state commands and
copies must still run on skipped ticks, ticks with unusual targets must be drawn in full, the bottom screen could
starve, and save states, input and pacing assume one present per tick. It would need its own SPEC and gate runs.

**Reopen it only if the chosen floor phone still misses 60 fps after Phase 2.**

## 5. Rejected or deferred requests

- **30 fps cap.** The game does one tick per picture, so a plain cap halves the game speed on every device
  that reaches 60, and does nothing here. The useful form of this request is Phase 3.
- **0.5x / 0.75x scale.** 1x is already 400x240; 0.5x is 200x120 and visibly blurred. The scale is an integer
  from 1 to 8 throughout the renderer, so this is not just a setting. It saves nothing if `p` is low. Decide
  after Phase 0.

## 6. Test plan

WSL only, Mesa llvmpipe, 1x. "Skip" is the new default, "full" is `ALBW_RIGHT_EYE=1`. Extra runs start from the save of `vane`:
`ALBW_PRESS='1800:START,2200:A,2700:A'`, `ALBW_ROUTE='at 3200;...'`. The gate owns `layout.cfg`, so rows that change
it run outside it, isolated the same way.

**Two gates.** Not every row can be run on this machine, so the rows are split. Merging the PR is the project owner's
agreement to this split.

- **To merge into `master`** (skip is then the default there): rows 1, 3-6 and 8-10; row 7 at the speeds llvmpipe
  reaches; the links of row 2.
- **Before a release:** a run on Windows and one on Android, each with a real GPU: the field, the item menu, a room
  change and Game Over, with the draws seen to drop (the rest of row 2), and the field at a true 60 fps (the rest of
  row 7).

armhf Linux and the x86-64 build (`link64.sh`) are in neither gate, because neither is released: armhf Linux is a
build from source, and `link64.sh` is a development build that already fails on `master` without this change.
Their changed objects only have to compile.

| # | What | How | Pass |
|---|---|---|---|
| 1 | Wrapper | New host test beside `render_early_test.c`, red first: bits set during the call, both words restored, `+0x1d0 > 0` and the switch leave them alone, bit 0x20 never set, four arguments passed on | Green |
| 2 | Links everywhere | x86 and Android (`link.sh`), `tools/arm64/link.py`, Windows (armhf and `link64.sh`: see above): `llvm-nm` shows a strong `func_0014C804` and a defined `__decomp`, no stub. No C file calls the pass by name, so also see the draws drop in a run of each released build | All links to merge, the runs before a release |
| 3 | Known routes | `tools/route_gate.sh check vane ss ssfresh death death_quit --variant ALBW_RIGHT_EYE=1`. `death` and `death_quit` only record a hash: `cmp` their shots (wipe f=3200-3280, Continue from 3600) | Same class and prefix. **A changed prefix fails; no `--rebaseline` or `--accept-class`** |
| 4 | Areas | `scene FieldLight 11 0`, then `CaveLight`, `CaveDark`, `DungeonWater`, `DungeonSand`, `DungeonDokuro`, `DungeonIce` with `1 0`, `wait 300` each; again with `widescreen 1` in `layout.cfg` and with `zoom 200` | `ALBW_SHOT` (both screens) and `ALBW_WIN_SHOT` (final window) byte-identical |
| 5 | Scenes | Wall-merge: the Eastern Palace route in `native/PAINTING.md` (needs the castle save). Cutscenes: title and intro (first 7000 frames of `vane`), and `event zelda_talk`. Combat: `spawn EnemyKeese` six times, then `press B`, in the House of Gales (the Ice Ruins do not load that enemy) | As 4 |
| 6 | Captures and overlays | Pause (`press START`). With `single_screen 1`: Items (`press START`), then `press R` for Map and Gear ([UI-BASELINE.md](../testing/UI-BASELINE.md)). Backdrops use stage 0, transition faders stage 1: also `scene` warps with other TRANSITION values. A debug line gives stage and eye of each request and `+0x210`, and counts the unmodified passes | As 4. Both stages seen for the right eye; a stage not seen is reported as untested, not passed |
| 7 | Bottom screen | Row 4's field at `ALBW_SPEED=0`, and at `ALBW_SPEED=100` idle and under CPU load | As 4, for ticks that drew it and ticks that did not; compare only pairs with the same pattern. The field at a true 60 fps needs a real GPU: before a release |
| 8 | Save states | Save with skip or full, load with skip or full: in the same process (`ss`: `ALBW_SS_AT=5600:save:1,6000:load:1`) and a fresh one (`ssfresh`). The gate pairs equal values; run the two crossed pairs by hand, and one save on the frame Pause opens | Same hashes after the load in all four |
| 9 | 120 fps replay | `r7000` and `ss`, skip and full, with `ALBW_FPS=120 ALBW_FPS_FORCE=1 ALBW_INTERP=1 ALBW_INTERP_VERIFY=1 ALBW_INTERP_PERF=1 ALBW_PACE_TRACE=1`. The hashes cover only the normal frames | `verify-summary` with `mismatched=0`, `skin=n/0` (n > 0) and `status=PASS`; the same published, snapped (`pace-sub:`) and fallback counts, `r7000` at 6998 of 7002 ticks as before; `win_<f>_sub.ppm` (`ALBW_WIN_SHOT`) equal |
| 10 | Work drops | GL call counts in row 4's areas | Scene fragments down 40% or more |
| 11 | Phase 2A items | Rows 3-9, each switch alone and all together | As above |
| 12 | Real GPUs | Reporter's phone, an N5100-class laptop and the floor phone, same spot, `perf:` lines | Recorded here, whatever the result |

## 7. Risks

| Risk | Handling |
|---|---|
| A menu backdrop or effect uses a right-eye capture and shows an empty picture | Ticks with a pending capture run the original; row 6; `ALBW_RIGHT_EYE=1` as a fallback |
| Later passes rely on state set by the right-eye draws | Readers traced in 4.1, one case open (menu backdrop); rows 3-9 |
| The gain on the phone is smaller than half | Likely in part: fixed costs, faders still drawn, the 17 ms grid. Row 12 will show it |

## 8. Is it worth doing?

**Phase 1: yes, clearly.** It is small, invisible, and removes about 45% of the scene fragments and half of
the top-screen draw calls on every platform.

**Making this phone playable: no.** After Phase 1 the field would still need about 65 ms of GPU time and
perhaps 22 ms of CPU time (both **L**), against a 16.7 ms budget: a GPU about 4 times faster (5-6 in the Ice
Ruins). Phase 2 might bring 20-30 fps if a stall is the cause, but nothing measured supports promising that. **The GE8322 stays below the published floor.**

| Device | What helps |
|---|---|
| A03 Core / GE8322 | Phase 1 (about 9 -> 12-16 fps, **L**), perhaps 2A. Still below the floor |
| Budget phones with stronger GPUs | Phase 1 most, then 2A |
| N5100-class laptop | Close to 60 fps in the #163 reporter's short **v0.6.2** test; v0.7.0 not tested yet. Phase 1 adds headroom, not a higher rate |

## 9. Decisions for the owner

| # | Question | Recommendation |
|---|---|---|
| D1 | Post the 1x / 2x question on #184 now? | **Yes.** It costs one comment and decides Phase 2 |
| D2 | Skip the right eye by default, before 1.0? | **Yes**, on all platforms, once the merge gate of section 6 is met; `ALBW_RIGHT_EYE=1` is the way back |
| D3 | Wait for the reporter before Phase 1? | **No.** Its value does not depend on the answer |
| D4 | Phase 2A before 1.0? | **Only if Phase 0 gives `p` under 0.6**, and first as switches in one test APK |
| D5 | A scale below 1x? | **Not before 1.0.** Reconsider only if `p` is 0.6 or more and the floor phone needs it |
| D6 | A 30 fps cap or frame skip? | **No cap. Park frame skip** under the condition in Phase 3 |
| D7 | Is this phone the floor? | **No.** List it as "starts, but far below full speed" |
| D8 | Which budget phone is the floor? | **One that can be measured repeatedly**, holding 60 fps in the field and Ice Ruins after Phase 1. Item 6 needs this choice |

## 10. What only the reporter's phone can answer

Whether pixels limit it, the real gain from each step, GPU time per pass (if the driver has timer queries), where
the wait lands outside Hyrule Field, and whether heat lowers the clocks. Also what "14-15 fps in dark areas" means:
no window in the log shows it (the best steady one is 11.6).

## 11. Review log

**Author family: Claude (Anthropic). Reviewer family: OpenAI (Codex GPT-6.3 Astra, high).** Verdict on rev 2:
APPROVE WITH CHANGES. The code PRs need their own.

Rev 2 -> rev 3, 2026-12-21. Each finding was checked in the code or the log before it was applied.

| # | Finding | Result |
|---|---|---|
| 1 | High: right-eye captures have real consumers | **Confirmed, applied.** Original unmodified while `+0x1d0 > 0` |
| 2 | High: the masks skip more than the scene, and shared camera state | **Confirmed, applied.** Table by bit, 0x20 left clear, camera readers listed |
| 3 | Medium: normal-frame hashes do not certify 120 Hz replay | **Applied:** row 9; no rebaseline |
| 4 | Medium: display grid; the correlation is conditioning | **Confirmed.** Forecasts and CPU floor now **L**; `default_clear_ms` |
| 5 | Medium: one copy can lose the baseline | **Confirmed.** One copy per setting; the limit of the ratio is stated |
| 6 | Medium: stronger gate before default-on | **Applied:** rows 3-8. Wall-merge and combat have no checked-in route |
| 7 | Low: the wrapper seam is right | **Confirmed** in `link.sh`, `link64.sh` and `arm64/link.py`; row 2 |
| 8 | Low: Phase 2/3 scope | **Applied** to 2A items 1-2 and 2B |

Check of rev 3, 2026-12-21, same family as the author: bits, guard and log numbers confirmed. Corrected in 4.1: effect
passes 0 and 1 do **not** always follow a scene pass of their own eye; `func_0012E6EC` also still runs. Added: cost of
the exemption, how to reach stage 1 (row 6), `skin` (row 9).

Rev 1 -> rev 2, 2026-12-21, same family as the author: log numbers, right-eye counts and pictures reproduced.
Still not checked: the frame-skip trial, "a third of all GL calls", "20 of 27 ms is the driver", Imagination's guides.

## 12. Build record of 4.1 (2026-12-22)

`native/sdk/right_eye.c` (the wrapper, no state), `gfx_right_eye.h`, the switch and trace in `native/sdk/gfx.c`, a line in
`native/wraps.txt`, host test `native/sdk/test/right_eye_test.c`. `ALBW_RIGHT_EYE_TRACE=1` (off by default) logs each
pass that starts with captures waiting: stage and eye of each, the byte `+0x210`, and how many passes were left
unmodified so far. That is not the number that drew: with `+0x210` not 0 an unmodified pass draws no scene and takes
no capture. The left pass has normally taken the left eye's requests by then, so only right-eye ones are listed; if
left-eye ones are listed too, the left pass took none on that tick. The trace checks the queue before it reads an
entry (base `+0x1d4`, capacity 3, as the constructor `func_0014CEE4` sets them; first 0-2, count 0-3) and only logs
the values if they are odd (`native/sdk/test/right_eye_trace_test.c`).

One build, skip against `ALBW_RIGHT_EYE=1`, WSL, llvmpipe, 1x:

| Row | Result |
|---|---|
| 1 | Green (32- and 64-bit). Red first: 20 failures with the unmodified pass; eight one-line mutants of the wrapper all fail |
| 2 | Strong `func_0014C804`, defined `__decomp`, no stub: Linux x86, Windows, Android armv7 and ARM64. In this Linux round draws were counted on Linux x86 only and the others were linked, not run; the Windows run is below. armhf Linux: not released, only the object was compiled (no ARM sysroot here). `link64.sh`: not released, and fails with and without this change (`func_00670D14.c`: `ALBW_NAN_NEG` undeclared); both changed objects compile for x86-64 |
| 3 | PASS: `vane`, `ss`, `ssfresh` in class A on both sides, `death`, `death_quit`; the whole hash files are equal pair by pair, and so are the shots |
| 4 | PASS: the seven areas by default, with `widescreen 1`, `zoom 200`, both, and joined windows; 939 pictures each (`ALBW_SHOT` and `ALBW_WIN_SHOT`), 0 different |
| 5 | PASS with substitutes. Wall-merge 1245 pictures, title and intro 1984, `zelda_talk` 975, 0 different. Wall-merge used an edited copy of the `vane` save (the castle save is not in WSL). Combat: six Keese in the House of Gales (549) and six other enemies in the Ice Ruins (579), 0 different |
| 6 | PASS: Pause, the item screen, the single-screen menus, transitions 0-8 and 11-13: 0 different. Both stages seen for the right eye: stage 0 from the item screen and the single-screen menus, stage 1 from transitions 4, 7, 8, 11 and 13. Most captures cost one unmodified pass. Transition 7 queues two captures and has three unmodified passes (runs 767, 809 and 810): on the second one `+0x210` was 1, so it drew no scene and took nothing, and the third took the capture (seen again with `+0x210` in the log line: 0, 1, 0) |
| 7 | PASS at the speeds reached: ticks with and without the bottom screen, 0 different. At a true 60 fps on Windows: the field and `zelda_talk`, 0 different. The bottom screen was drawn every second tick in every run (2.4) |
| 8 | PASS: all four crossings, in the same process and in a fresh one, also with states saved on the frames around the Pause and Items openings: equal hashes and pictures |
| 9 | PASS: `ss` and `r7000`, `mismatched=0`, `skin=n/0`, `status=PASS`, 6396 of 6402 and 6998 of 7002 ticks on both sides; the window pictures are equal, the in-between ones too |
| 10 | Scene fragments over the two frames of each area: -46, -45, -46, -44, -44, -45, -44% (table order of 2.2); single frames -39 to -50% |

**How pictures were compared.** A room change can finish one tick earlier or later (the `f=` of the log's `perf: area` line,
or the route gate's class), and then the pictures are one tick apart. This also happens between two runs with the same
setting. So pictures are compared between runs with the same timing. Two timings came up without such a pair: one of
row 7 (full runs only) and class B of `r7000` at 120 fps (skip runs only, on a busy machine). Whether skip changes how
often each timing comes up is not known.

A separate check by another agent on a fresh build found no difference either: other areas and menus, Game Over, wall-merge,
transitions 1, 4, 7 and 8, 120 fps, and `master` without the wrapper against this build.

After the table, a review by another model family led to changes in the trace (wording, `+0x210`, the queue check), its
new host test and this text. The wrapper's machine code is the same as in the tested build.

**The merge gate of section 6 is met** by this table.

**Windows, NVIDIA RTX 3090 (2026-12-22, commit 789ba866): the Windows half of the release gate is met.** 45 runs, isolated
folders, both screens hashed on every tick, skip against `ALBW_RIGHT_EYE=1`: 0 of 9963 ticks different (field, single-screen
menus, transitions 1, 4, 7 and 8, wall-merge, six Keese, the field and `zelda_talk` at 60 fps, and a cold boot through Game
Over and Continue). Draws per tick fall by 38-46%. No crash, stub call or GL error in the logs.

| `ALBW_SPEED=0`, frame time | Skip | Full | Change |
|---|---|---|---|
| 8x, field | 4.78 ms | 8.67 ms | -45% |
| 8x, Ice Ruins | 4.87 ms | 8.59 ms | -43% |
| 1x, field | 0.81 ms | 1.27 ms | -36% |
| 1x, Ice Ruins | 1.39 ms | 1.88 ms | -26% |

Medians of 3 (8x) or 4 (1x) runs each. At 8x the GPU is the limit, and the gain is what the fragments of row 10 predict. At 1x
the CPU is mostly the limit, the machine was busy, and the field's ranges overlap.

**Still to do for Android, before its APKs:** the same run there with a real GPU (v0.8.0 starts with Linux and Windows). Row 12, the real gain on low-end devices, is open too:
this GPU is not one. Not tested at all: bosses, the ending, most cutscenes, StreetPass.

The debug step `scene` with transition 9, 10 or 14 crashes the game, with this change and without it.
