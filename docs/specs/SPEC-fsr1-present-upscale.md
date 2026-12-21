# SPEC: Optional AMD FidelityFX FSR 1 (EASU + RCAS) at the Present Upscale

| | |
|---|---|
| Status | **1.0 disposition (2026-12-20, [STATUS.md](../../STATUS.md#road-to-10)): PARKED.** Already "do not build now"; not a 1.0 item. **Researched; recommendation: do not build now.** Rev 1 (2026-12-19), research only. Nothing is built. |
| Base | `origin/master` @ `090ecbd5`. Every repo claim below was read with `git show origin/master:<path>`. |
| Reference | world-across (MIT, read only, never built or run): `src/runtime/albw_window.c`, `src/shaders/fsr_easu.frag`, `src/shaders/fsr_rcas.frag`, `third_party/fsr1/` |
| Upstream algorithm | [GPUOpen-Effects/FidelityFX-FSR](https://github.com/GPUOpen-Effects/FidelityFX-FSR) v1.0.2 (MIT) |
| Decision owner | The project owner |
| **Recommendation** | **Do not build now.** Park it behind a small measurement prototype that has go/no-go gates (Section 15). If it is built, it stays opt-in and off by default, and it is forced off on software GL. |

Line numbers are for `090ecbd5` and will drift; where they disagree, go by the named function.

---

## 1. Problem and scope

albw-native draws the two 3DS screens into offscreen targets of `TOP_W*render_scale x 240*render_scale`
and `320*render_scale x 240*render_scale` (`native/platform/platform.c:1212-1213`). At present it
stretches each target onto its window rectangle in one textured quad, sampled `GL_LINEAR` or
`GL_NEAREST` (`platform.c:3234`, "Texture filter: Smooth / Crisp", `native/platform/menu.c:1156-1160`).

At `render_scale 1` the upscale ratio is large. A 1080p window in the default stacked layout shows the
top screen at 900x540, 2.25x per axis. Single-screen or `top_only` at 1080p shows it at 1800x1080,
4.5x per axis. These follow from `layout_compute` (`native/platform/layout.c:226-232`).

This SPEC asks whether AMD FSR 1 should be an optional third choice at that step: EASU (edge-adaptive
spatial upsampling) followed by RCAS (robust contrast-adaptive sharpening). Out of scope: temporal
upscalers (FSR 2/3, DLSS), the Qt frontend's own composite (`native/frontend/qt/fe_gl.c:289-291`), and
the Esc-menu live preview blit (`native/platform/ui_draw.c:483-510`).

## 2. What FSR 1 is (external facts)

- Two passes: EASU, then RCAS as a separate pass. EASU is described as "1x to 4x area range spatial
  scaling", which is at most 2x per axis. AMD writes "Quality from 1x to 4x area scaling is good" and
  calls EASU "appropiate for laptops and other low-end GPUs" (`ffx_fsr1.h:40`, `:71-72`). RCAS "does
  not support scaling", and EASU output goes "straight into RCAS" (`ffx_fsr1.h:608-609`).
  Source: [ffx_fsr1.h](https://github.com/GPUOpen-Effects/FidelityFX-FSR/blob/master/ffx-fsr/ffx_fsr1.h).
  The vendored copy in world-across `third_party/fsr1/ffx_fsr1.h` matches AMD master byte for byte once
  CRs are stripped (checked by diff).
- Input requirements: 3-channel colour in [0,1], gamma-encoded "as if presenting to sRGB display", no
  banding or high-amplitude noise, 32 bpp preferred. Apply "before film grain or composite of the UI"
  (`ffx_fsr1.h:82-94`). Our screen targets are `GL_RGBA8` with gamma-encoded game output
  (`platform.c:807-816`), which matches.
- EASU removes ringing by clamping each result to the min/max of the nearest 2x2 input texels
  (`ffx_fsr1.h:79`). Its reference callbacks use `gather4` for each channel (`ffx_fsr1.h:132-137`).
- AMD's published cost is the combined FSR cost per frame: ≤0.40 / 0.60 / 1.0 ms at a 4K target on
  enthusiast / performance / mainstream desktop GPUs (RX 6800 XT, RX 6700 XT, RX 5700 XT tiers), and
  ≤0.20 / 0.30 / 0.50 ms at 1440p. AMD lists the modes as 1.3x to 2.0x per axis, and arbitrary scaling
  only for "1x to 4x" area. AMD gives no mobile or iGPU figures.
  [gpuopen.com/fidelityfx-superresolution](https://gpuopen.com/fidelityfx-superresolution/)
- v1.0.2 (2021-11-16) is the last release. It fixed RCAS over-sharpening isolated pixels by also
  clipping the centre tap.
  [Releases](https://github.com/GPUOpen-Effects/FidelityFX-FSR/releases). Licence: MIT (`gh api`
  licence field: `MIT`).

**Consequence for us:** at `render_scale 1`, our common ratios (2.25x to 4.5x per axis, 5x to 20x area)
are mostly **outside the range AMD says EASU is tuned for**. Quality there has to be judged by eye
(Section 10). AMD's documentation does not promise it.

## 3. The repo today: the present path

| Item | Where | Notes |
|---|---|---|
| Screen target type | `platform.c:506-508` (`Target {fbo,color,depth,w,h,filt}`) | `filt` keeps a copy of the filter last set, so `glTexParameteri` runs only when the filter changes (`target_filter`, `platform.c:834-839`) |
| Target creation | `target_init`, `platform.c:807-830` | `GL_RGBA8`, `GL_LINEAR`, clamp to edge |
| Blit shaders | `BLIT_VS` / `BLIT_FS`, `platform.c:522-538` | `#version 330 core`. FS applies `pic_adjust` (brightness, contrast, colour-vision) (`platform.c:527-532`) |
| GLSL ES rewrite | `es_source`, `platform.c:195-211` | Rewrites `#version 330 core` to `#version 320 es` with highp defaults. `ALBW_ES_REWRITE_VER` is at `native/platform/platform.h:66` |
| Composite | `plat_composite_to(fbo, l)`, `platform.c:3215-3291` | Binds `fbo`, viewport `l->ww x l->wh`, clear, then per visible screen binds the backdrop / `g_present_top` / `screens[i].color` (`:3240-3251`), filter from `linear_filter` (`:3234`), one quad at `layout_rect_ndc` (`:3239`, `layout.c:289-295`). Overlays come afterwards (`:3257-3262`) |
| Callers | `plat_composite` (`platform.c:3293-3299`, perf scope `PS_COMPOSITE` skipped on the repeat composite) | Joined window `:4037`, separate windows `:4059`, frame_rate 120 second composite `:3757-3762`, DRM lease `:963`, Android second display `native/platform/screen2.c:141-163` |
| Rects | `pixel_align`, `layout.c:161-164` | Rects land on whole pixels, which RCAS's 1:1 mapping needs |
| Integer scale | `layout.c:229` | `floor(s)` for presets only. Custom layouts are not floored |
| Settings | `layout.h:23-27`, `:133-138`. Parse `layout.c:588-593`. Save `layout.c:731-734`. Default `linear_filter 1` (`layout.c:53`) | `linear_filter` is parsed as `iv != 0` (`layout.c:589`) |
| Menu | `MI_FILTER` "Texture filter" Smooth/Crisp (`menu.c:1156-1160`), toggle `:1703`, reset `:808`, "modified" mark `:722`, help `:906`, Display section `:1467` | AGENTS.md section 10 applies (UI change) |
| Context | `plat_init`: ES 3.2 (Android always `ALBW_GLES`, desktop opt-in `ALBW_GLES`) or GL 3.3 core (`platform.c:1129-1138`). Refuses ES < 3.2 and GL < 3.3 (`:1203-1210`) | |
| Software GL detection | `platform.c:1194-1198` (warning), `native/platform/perf.c:178` (`gpu_sw`) | llvmpipe / softpipe |

## 4. GL 3.3 core / GLES constraints and textureGather

1. **Android requires GLES 3.2, not 3.0.** The context asks for 3.2 (`platform.c:1133-1135`, with
   `g_gl_es = 1` under `ALBW_GLES`, `:1129-1131`), and start-up refuses anything below ES 3.2
   (`:1203-1206`). `textureGather` is in GLSL ES 3.10, so it is **always available on our Android and
   ES paths**. The "GLES 3.0 constraint" in the brief does not apply to this codebase.
2. **Desktop GL 3.3 core does not guarantee textureGather.** It is GLSL 4.00
   ([Khronos refpage](https://registry.khronos.org/OpenGL-Refpages/gl4/html/textureGather.xhtml)) or
   `ARB_texture_gather`. Mesa's `docs/features.txt` (main) lists GL 4.0 as done for "crocus/gen7+"
   (line 114), and its `GL_ARB_texture_gather` row (line 137) does not name crocus at all. crocus
   reports `max_texture_gather_components` as 4 on gen7+, 1 on gen6 and 0 below
   (`src/gallium/drivers/crocus/crocus_screen.c`). So Sandy Bridge on crocus/gen6 may lack
   `ARB_texture_gather`, or expose it for the red channel only. Either way it cannot do EASU's R, G and
   B gathers. Our minimum message names "Intel HD 2000+" and "AMD HD 5000+" (`platform.c:1183-1186`).
   The desktop path must therefore not *require* gather.
3. **AMD's headers cannot be `#include`d into a GLSL 3.30 / ES shader as they are:**
   - `ffx_a.h` relies on `GL_GOOGLE_include_directive`, which only glslang has (`ffx_a.h:63`).
   - Its unconditional GLSL helpers call `packHalf2x16` / `unpackHalf2x16` (GLSL 4.20 core,
     `ffx_a.h:618-625`) and `bitfieldExtract` / `bitfieldInsert` (GLSL 4.00, `ffx_a.h:652-655`). A
     GLSL 3.30 compiler rejects them even if nothing calls them.
   - world-across avoids all of this by compiling `#version 450` to SPIR-V for SDL_GPU/Vulkan
     (`fsr_easu.frag:1`, its `CMakeLists.txt:127-144`). **That approach does not port to our GL
     renderer.**
4. **Gather-free EASU is exact, not a lossy variant.** EASU reads 12 texels. With
   `textureGather` it does 4 gathers x 3 channels (`ffx_fsr1.h:349-359`). Without gather, 12
   `texelFetch` calls return the same 12 RGB texels, so the output is the same within float rounding.
   mpv's port does this: it uses `textureGather` when `__VERSION__ >= 400` or ES >= 310, and otherwise
   12 single fetches ([FSR.glsl](https://github.com/iwalton3/default-shader-pack/blob/master/shaders/FSR.glsl)).
   The cost difference is in texture-instruction issue, and only measurement can tell it (Section 9).
5. **Lossy "mobile / lite" variants and what they cost in quality:**
   - **atyuwen, "Optimizing AMD FSR for Mobiles"** (iPhone 12, 1772x819 to 2532x1170): baseline fp32
     EASU 5.4 ms + RCAS 0.9 ms. Then half precision (4.7), no deringing (4.3, "barely noticeable except
     in some rare cases"), simplified analysis (3.8, "can hardly tell the difference"), early-out to
     bilinear on non-edge pixels (~3.6), and 5 bilinear taps instead of 12 point taps (1.8). Final cost:
     EASU 1.8 + RCAS 0.9 = 2.7 ms. The quality judgments are the author's own, with no metric.
     [Blog](https://atyuwen.github.io/posts/optimizing-fsr/) (post text CC BY-NC),
     [code gist](https://gist.github.com/atyuwen/78d6e810e6d0f7fd4aa6207d416f2eeb) (reported MIT,
     check the header before any use). A 2025 revision is reported to merge EASU and RCAS into one pass.
   - **Qualcomm Snapdragon GSR 1 (SGSR)**: one pass (12-tap Lanczos-like plus edge sharpening),
     BSD-3-Clause. Qualcomm reports 0.48 / 0.36 / 0.30 ms against bilinear 0.25 / 0.20 / 0.16 ms on
     Snapdragon 888 / 8 Gen 1 / 8 Gen 2 (input 1240x576). Time scales with output area.
     [snapdragon-gsr/sgsr/v1](https://github.com/SnapdragonGameStudios/snapdragon-gsr/tree/main/sgsr/v1).
     It is not FSR, so it would be a separate option name.
   - Both licences are GPL-compatible ([FSF licence list](https://www.gnu.org/licenses/license-list.html):
     Expat/MIT, Modified BSD).

**Design decision for v1:** hand-port the F32 (`*F`) EASU and RCAS functions into one
`#version 330 core` GLSL source, sampling with `texelFetch` and clamping explicitly. `texelFetch` is
GLSL 1.30+ and ES 3.00+, so the same source works on desktop and, through `es_source`, on ES 3.2. Its
results are identical to AMD's gather path. No `ffx_a.h`, no packed halves. Compute the EASU and RCAS
constants on the CPU as plain floats rather than AMD's `uint` bit-casts. A gather variant
(`#extension GL_ARB_texture_gather` / ES 3.1) and a lite variant are **phase-2 options**, considered
only if the Android numbers miss the gate.

## 5. Insertion point and passes

All of this goes inside `plat_composite_to` (`platform.c:3215`), so the joined window, separate windows,
the frame_rate 120 repeat, the DRM lease and the Android second display all inherit it from one place.

**Order matters on tiled GPUs (Adreno, Mali).** Rebinding a framebuffer mid-frame forces the tile
memory to be flushed and reloaded. Arm puts the bandwidth cost of such an incremental render at about
+400% ([Arm, "Mali Performance 2: How to Correctly Handle Framebuffers"](https://developer.arm.com/community/arm-community-blogs/b/mobile-graphics-and-gaming-blog/posts/mali-performance-2-how-to-correctly-handle-framebuffers)).
So **all EASU passes run first**, before `glBindFramebuffer(fbo)` and `glClear` at
`platform.c:3222-3227`. The window is then bound once and every RCAS draw and overlay goes into it.

```
plat_composite_to(fbo, l):
  pass 0 (new, before binding fbo): for each visible screen i where fsr_active(i):
      src = backdrop | g_present_top | screens[i].color   (same choice as :3240-3251)
      t   = fsr_target_for(i, rect.w, rect.h)              (RGBA8 texture+FBO, re-made only on size change)
      bind t.fbo; viewport(0,0,rect.w,rect.h); glInvalidateFramebuffer/clear-free full-quad draw
      program easu: uniforms con0..con3 (from src w,h -> rect w,h), src size; draw blit_vao full-screen quad
  existing: bind fbo, viewport(0,0,ww,wh), clear
  per screen (existing loop):
      fsr_active(i): program rcas; bind t.color; uniforms origin=(r.x, wh-r.y-r.h), sharp, pic;
                     draw quad at layout_rect_ndc(l,i)
      else:          unchanged blit_prog path
  overlays unchanged (pause view, title, banner, items, skip, OSD): UI after the upscale, as AMD advises
```

- **RCAS output goes straight to the backbuffer**, or to `lease_target.fbo` for the DRM lease. It reads
  the EASU target one to one with `texelFetch(ivec2(gl_FragCoord.xy - origin))`, as world-across does
  (`fsr_rcas.frag` `FsrRcasLoadF`, with `origin` from `albw_window.c:184`).
- **`pic_adjust` moves into the RCAS output.** Brightness, contrast and colour vision (`platform.c:527-532`)
  are applied after sharpening, so EASU and RCAS see the game's own colours, as AMD's input requirements
  ask. Today the colour adjustment is the last thing on the screen picture, and it stays last.
- **EASU target cache:** world-across re-makes one target per screen when its size changes
  (`albw_window.c:170-181`). We need a few more slots. The bottom screen can be drawn at different sizes
  in one frame (the window, then the Android second display `screen2.c:157-159`, or the lease panel
  `platform.c:963`). Use a small cache keyed by `(w,h)`: 4 entries, least recently used, deleted in
  `plat_shutdown` and on context loss. Do not bump `g_target_gen`. These are not screen targets, so the
  readback ring does not care about them (`platform.c:543-560`).
- **Filter state:** `texelFetch` ignores sampler filtering, so the `filt` shadow (`target_filter`) does
  not need to change while FSR samples a target. The fallback path still calls `target_filter` as it
  does now.
- **GL state hygiene:** depth, blend and scissor are already disabled at `:3219-3221` / `:3225-3227`.
  After pass 0, re-bind `blit_prog`, `blit_vao` and `GL_TEXTURE0` before the existing loop.
- **Code placement:** put it in a new `native/platform/fsr_gl.c`, `#include`d by `platform.c` after
  `target_filter`, as `perf.c` and `vpad.c` are. Shader text goes in `native/platform/fsr1_glsl.h`
  with AMD's MIT notice at the top. Keep the activation rule as a pure function in `fsr_rule.h` so it can
  be host-tested. Programs are built with `gl_program()` (`platform.c:1214`), so the ES rewrite applies
  and `ALBW_ES_REWRITE_VER` does not change.

## 6. When it activates

`fsr_active(i)` is true only if **all** of these hold:

1. **The setting is FSR:** `linear_filter == 2` (Section 8).
2. **The FSR programs compiled and linked** at `plat_init`. On failure, log one line and fall back
   silently. world-across does the same with `fsr_ok` (`albw_window.c:55`, `:159`).
3. **Not a software rasteriser.** `GL_RENDERER` contains `llvmpipe`, `softpipe` or `SWR`: the
   three-string test of the start-up warning at `platform.c:1196`. `perf.c:178` (`gpu_sw`) checks only
   `llvmpipe` and `softpipe`, so `fsr_rule` must not reuse `gpu_sw`; it uses the three-string test (or
   `gpu_sw` is widened to match, in the same PR). The renderer is already at "~20-25 fps and every core
   busy" (`platform.c:1197`). world-across measured its CPU FSR at "some 40 ns a pixel on one thread"
   (`albw_window.c:60`). The 875k-pixel 1080p stacked layout would then add roughly 35 ms of CPU per
   frame before threading, which the software renderer cannot afford. On Windows, Mesa's zink and
   D3D12 paths are hardware paths and stay eligible (`windows/README.md:79-80`). An override,
   `ALBW_FSR=force`, exists for tests only (Section 11).
4. **A strict upscale on both axes:** `rect.w > src.w && rect.h > src.h`, with `src` taken from the
   texture actually bound (`Target.w/h`; `g_present_top` has the top target's size, `platform.c:510-513`).
   This is deliberately stricter than world-across, which switches FSR on when the rect is larger on
   **either** axis (`smaller = tw < rect.w - 0.5f || th < rect.h - 0.5f`, `albw_window.c:673-674`).
   A rect that grows on one axis and shrinks on the other would make EASU downscale on that axis, which
   it is not built for, so it takes the existing path. EASU is not a downscaler. Equal or smaller
   rects take the existing path, which is `GL_LINEAR`, because `2` is truthy at `platform.c:3234`.
5. **`rect.w, rect.h >= 1`** and the screen is visible.

Interactions:

| Feature | Behaviour |
|---|---|
| `integer_scale` (`layout.c:229`) | No special case. Ratios become whole numbers, and FSR still applies if chosen. Most integer-scale users pick Crisp, so the two settings are independent. |
| `linear_filter` 0 / 1 | Unchanged. FSR is the third value. |
| `render_scale` 2..8 (`platform.c:1157-1161`, live change `:1003`) | The source grows, so the ratio shrinks. At 1080p stacked, rs 2 gives 800x480 into 900x540 (1.125x), and rs ≥3 is a downscale, so FSR turns itself off. Sizes are read every frame, so nothing needs invalidating. |
| Two-screen presets, custom layout, separate windows | Per-screen rects, already whole pixels (`pixel_align`). Separate windows call `plat_composite` per window (`:4052-4059`). |
| Single-screen (`layout.c:180-199`) | The top screen fills the window (the largest ratio, 4.5x at 1080p). The bottom screen, shown on top at 85%, goes through FSR as its own screen. |
| Widescreen (`platform.c:1172`, `LAYOUT_WIDE_TOP_W`) | The top source is wider. The constants come from the texture size, so no special case. |
| Frame interpolation | `g_present_top` (the in-between or debug picture) is the EASU source for the top screen. At frame_rate 120 every tick is composited twice (`plat_sub_present`, `platform.c:3747-3763`; `g_comp_sub` `:4027`), so **FSR's GPU cost doubles per 60 Hz tick** (once per presented frame). Geometry is unchanged, so `plat_interp_geom` / `interp_note_present_geom` (`:3956-3982`) is unaffected. |
| Pause / Esc menus | The backdrop still (`pause_backdrop`, `:3216`, `:3240-3243`) goes through FSR as well. Caching it is a possible later optimisation, not needed in v1. |
| Esc-menu live preview (`ui_draw.c:502`) | Stays bilinear (value 2 is truthy, so `GL_LINEAR`). |
| DRM lease (`platform.c:958-975`) | Works: RCAS draws into `lease_target`, then the existing rotate blit runs. |
| Android second display (`screen2.c:141-163`) | Works through `plat_composite`. The size-keyed cache prevents re-making targets every frame. |
| Qt frontend (`fe_gl.c:289-291`, `dialogs.cpp:54,81`, `mainwindow.cpp:127,131,207-208`) | Not covered. It reads `linear_filter` as a bool. `dialogs.cpp:81` rewrites 2 as 1 when that dialog saves, and the View > Screen Filtering actions set it to 0 or 1 outright (`mainwindow.cpp:127`, `:131`). `mainwindow.cpp:207-208` only sets the check marks, and shows 2 as "Linear". Accept this and note it. |

Screenshots and captures:

| Output | Source | FSR in it? |
|---|---|---|
| `ALBW_SHOT` (`shot_maybe`, `platform.c:3166-3212`) | `screens[]` targets | **No.** Release smoke tests (`tools/smoke_release.sh`, AGENTS.md section 8) are unaffected. |
| F12 screenshot (`plat_screenshot_now`, `platform.c:2365-2400`) | `screens[]` targets | No. These are native-resolution captures, as now. |
| Save-state thumbnails (`platform.c:510-513`) | canonical targets | No |
| `ALBW_WIN_SHOT` (`platform.c:3262-3289`) | the composed window | **Yes.** This is the hook for pixel checks of the FSR output. |

## 7. Cost estimate on low-end GPUs

Output pixels per present (EASU and RCAS each touch every output pixel of every FSR screen):

| Case | Rects | Output px |
|---|---|---|
| A. 1920x1080, joined default (stacked) | 900x540 + 720x540 | 874,800 |
| B. 1920x1080, single-screen / `top_only` | 1800x1080 | 1,944,000 |
| C. 1280x800 (Deck-class), stacked | 667x400 + 533x400 | ~480,000 |
| D. 1280x800, `top_only` | 1280x768 | 983,040 |
| E. 2400x1080 phone, single-screen | 1800x1080 | 1,944,000 |
| F. 3840x2160, `top_only` | 3600x2160 | 7,776,000 |

Rates from published measurements:

- **Mainstream desktop (RX 5700 XT / RTX 2060 S): ≤0.12 ns/px.** AMD gives ≤1.0 ms for a 4K target
  (8.29 M px) ([AMD](https://gpuopen.com/fidelityfx-superresolution/)). Case F is about ≤0.9 ms and
  case B about ≤0.25 ms. Negligible.
- **Phone, iPhone 12 (A14): 2.13 ns/px** with AMD's fp32 path (6.3 ms over 2.96 M px), or **0.91 ns/px**
  for the lossy optimised version (2.7 ms) ([atyuwen](https://atyuwen.github.io/posts/optimizing-fsr/)).
  Case E is then **about 4.1 ms reference, or about 1.8 ms lite, per present**. At frame_rate 120 that
  would double, but frame_rate 120 is not offered on Android (`menu.c` `#ifndef ALBW_ANDROID` around
  `MI_FRAME_RATE`).
- **Adreno, Qualcomm's single-pass SGSR:** about 1.9x the cost of a bilinear blit on Snapdragon
  888 / 8 Gen 1 / 8 Gen 2 ([Qualcomm](https://github.com/SnapdragonGameStudios/snapdragon-gsr/tree/main/sgsr/v1)).
  Two-pass FSR has to cost more than that.
- **Low-end iGPU (UHD 620 / Vega 3-8 class): no published FSR 1 measurement found.** *Inference only:*
  if such a part is about 20x slower than an RX 5700 XT on this ALU-heavy shader, that is about
  2.4 ns/px, so **case A about 2 ms and case B about 4.7 ms**. This number has to be measured; it is
  the one the go/no-go decision turns on.
- **llvmpipe:** tens of ms of CPU per frame (Section 6, item 3). It is forced off.

Compared with a 16.67 ms frame, the low-end cases (2-5 ms) take 12-30% of the budget, **on exactly the
hardware where `render_scale 1` is used and FSR's ratio is largest**. On hardware where FSR is cheap,
users can usually afford `render_scale 2-3`, which renders real detail and leaves FSR with little to do
or turns it off (Section 6, `render_scale` row). This tension is the main reason for the recommendation.

## 8. Settings UX

- **Key:** reuse `linear_filter`, with values `0` Crisp, `1` Smooth (default, unchanged at `layout.c:53`)
  and `2` FSR. `layout.c:589` becomes a clamped `0..2`, and the save at `layout.c:733` writes the
  number as it already does. This is backward compatible: **older builds read `2` as Smooth**
  (`iv != 0`), which is the right fallback. They rewrite it as `1` when they save, which is acceptable.
  The renderer's bool consumers (`platform.c:3234`, `ui_draw.c:502`) and the "modified" mark
  (`menu.c:722`) treat 2 as linear and need no edits. Two menu sites do need edits: the Esc-menu value
  label (`menu.c:1158`, `linear_filter ? "Smooth" : "Crisp"`) would show FSR as "Smooth", and the toggle
  (`menu.c:1703`, `linear_filter ^= 1`) would turn 2 into 3. Both become a three-way label and a
  0 -> 1 -> 2 cycle (see Menu below).
- **New key `fsr_sharpness 0..4`:** an index into RCAS stops `{0.0, 0.2, 0.5, 1.0, 2.0}` (0 = sharpest),
  the table world-across uses (`albw_launcher.h:46-47`). Default index 1 (0.2 stops) is provisional,
  to be settled by the A/B in Section 10. Older builds ignore unknown keys, as they do with
  `vsync` and `shader_loading` (`layout.h:47`, `:57`).
- **Menu:** `MI_FILTER` "Texture filter" cycles Crisp, Smooth, FSR 1 (sharp): the label at
  `menu.c:1158` and the toggle at `menu.c:1703` change (above). Its help text
  (`menu.c:906`) explains the GPU cost. A new `MI_FSR_SHARP` row (Sharpness: Max / High / Medium / Low
  / Soft) is shown only when FSR is chosen. On a software renderer or a failed compile, the FSR value
  shows "FSR 1 (unavailable: software GL)" and the active filter is Smooth. Reset default, as at
  `menu.c:808`, is Smooth.
- **Default: off.** The reasons are the cost in Section 7, the untested quality beyond 2x per axis in
  Section 2, and llvmpipe. This does not change by platform.
- AGENTS.md section 10: run `ui_menu_check.py` and `ui_reach_test` (via `tools/run_host_tests.sh`), add
  the new row to `ui_menu_check.py` if it becomes a key item, and update `docs/testing/UI-BASELINE.md`
  section 1. Section 5's by-hand phone steps are recommended rather than required unless Android
  paths change. The only Android-specific change here is GL, so say in the PR which steps were done.

## 9. Measurement plan

Ground rules: AGENTS.md section 7 isolation (`HOME`, `XDG_*`, `ALBW_STATE_DIR`, `ALBW_SAVE_DIR`,
`ALBW_LAYOUT_CFG`, ...). Run one GPU instance at a time. **Windows desktop runs are started by the maintainer, not by
agents.** Never change monitor settings; use vsync `off` for headroom
numbers.

1. **Instrument:** add an opt-in `ALBW_FSR_TIME=1` that wraps pass 0 and the RCAS draws in
   `GL_TIME_ELAPSED` queries. That is core in desktop GL 3.3 and `EXT_disjoint_timer_query` on ES; the
   pattern and its caveats are already in `native/render/interp.c:36-60`, `:2978-3055`, including
   "another GL user's query in progress". Read results 2-3 frames late and print
   `fsr: easu p50/p95 rcas p50/p95 ms px=<n>` every 10 s. The existing `perf:` summary line gives
   frame p50/p95/p99 and fps (`native/platform/perfstats.h:593-596`; `ALBW_PERF=2
   ALBW_PERF_INTERVAL=10`, `perf.c:7-8`).
2. **Scene:** one fixed save state per area (overworld field, a text box, the Items menu), loaded in an
   isolated state dir. Per memory "Route-7000 outcome classes", compare off and on within one outcome
   class and prefer a save-state gate to a long route.
3. **Matrix:** cases A, B and (phone) E from Section 7, with `linear_filter` 1 vs 2. For each: 3 runs
   x 60 s, vsync off (headroom) and vsync on (hitch counts `>20`, `>33`). Also `render_scale 1 + FSR`
   against `render_scale 2 + Smooth` at the same window size. **This is the comparison that decides
   whether FSR earns a place.**
4. **Devices:**
   - iGPU laptop (Intel UHD 6xx or AMD Vega 3-8, Linux AppImage).
   - Android Adreno (AYN Thor, Snapdragon 8 Gen 2, plus one Adreno 6xx phone if available).
   - Android Mali (Pixel).
   - Steam Deck if available.
   - Desktop dGPU as a sanity check only.
   - llvmpipe under xvfb in WSL, only to confirm that `gpu=sw` keeps FSR off and costs 0 ms (WSL limits
     per memory: `ALBW_JOBS=6`, `setsid -f`).
5. **Report:** a table of EASU and RCAS GPU p50/p95 ms, frame p50/p95, and fps delta per device and
   case, plus `ALBW_WIN_SHOT` crops of the three scenes for the visual A/B.

## 10. Quality review

A blind A/B for each scene: Smooth vs FSR at sharpness indices 0, 1 and 2, at 2.25x (case A) and 4.5x
(case B). At least 2 reviewers, one of them the maintainer. Look for text-box glyph edges, UI icons, the
triforce/heart HUD, foliage, and halos or "painterly" flat areas at 4.5x (beyond AMD's range). Also
check frame_rate 120 in-between pictures, where RCAS could make interpolation artefacts more visible.

## 11. Tests

- **Activation rule** (`fsr_rule.h`, a pure function): a host test in the `layout` suite
  (`tools/run_host_tests.sh:1028-1041` pattern). It covers mode, software GL, upscale on both axes,
  equal or downscale cases, zero rects, and render_scale 1..8 against several window sizes.
- **Config:** extend `layout_test` so that `linear_filter 2` round-trips, `0/1` are unchanged, values
  outside 0..2 clamp, and `fsr_sharpness` round-trips and clamps.
- **Shader compile (static):** compile `fsr1_glsl.h` sources with `glslangValidator` as GLSL 330 and
  as the `es_source` ES 320 rewrite. CI does not install glslang today (`.github/workflows/host-ci.yml:40-49`),
  so add `glslang-tools` there, and have the suite skip with a notice where it is missing locally.
- **Pixel checks (real GL, 64-bit, optional):** an EGL surfaceless llvmpipe harness, run with
  `ALBW_FSR=force`, on synthetic inputs:
  - a constant colour stays exact after EASU+RCAS;
  - every EASU output lies within its 2x2 source-neighbourhood min/max (the deringing invariant,
    `ffx_fsr1.h:79`);
  - a vertical step edge stays monotonic after EASU;
  - RCAS at a very large stop count is near identity (≤1/255);
  - with a phase-2 gather variant, gather and fetch agree to ≤1/255.

  Skip with a notice where llvmpipe EGL is absent. CI does not install Mesa EGL today.
- **Window check:** `ALBW_WIN_SHOT` + `ALBW_FSR=force` in the xvfb llvmpipe smoke as a non-gating
  check that the composed window is not black and differs from Smooth. The shipped smoke stays as it is
  (AGENTS.md section 8: no new game hooks for smoke).
- **GL error discipline:** every error check goes through `gl_err_take` / `gl_err_drain`; the
  `render_standalone` suite forbids raw `glGetError` (`tools/run_host_tests.sh:520-526`).

## 12. Licensing and packaging

- AMD FSR 1: MIT, © 2021 Advanced Micro Devices, Inc. (world-across `third_party/fsr1/license.txt`;
  repo licence field MIT). MIT is GPL-compatible, so the hand-port can live in our GPLv2-or-later tree
  with AMD's notice kept in `fsr1_glsl.h`.
- Ship the notice: add `packaging/licenses/AMD-FidelityFX-FSR1-MIT.txt`. `packaging/copy_licenses.sh:9`
  already copies `packaging/licenses/*.txt` into the Windows zip, the AppImage and the APK (its callers,
  `copy_licenses.sh:2-3`). Add an explicit `[[ -s ... ]]` existence check, as the script does for
  stb_image (`copy_licenses.sh:13-14`), and a line in `packaging/licenses/README.txt` ("AMD FidelityFX
  FSR 1 (screen upscale filter): AMD-FidelityFX-FSR1-MIT.txt").
- **Do not copy world-across code.** It is MIT too, but our version is written from AMD's header. If a
  snippet is ever reused, add world-across's MIT notice as well.
- A phase-2 SGSR or atyuwen variant would bring its own BSD-3 or MIT notice in the same way.

## 13. Save-state impact

**None for same-build states (confirmed by reading the code).**

- FSR state (programs, the EASU target cache, timer queries) is presentation-only `platform.c` state.
  Save states record game memory, VRAM, arena and renderer sections (`native/runtime/savestate.c:925-955`)
  plus the frame-point stack. They do not record GL objects, and the screen targets are not saved.
- Composite work runs after `albw_ss_frame_point` in `plat_end_frame` (`platform.c:4003-4016`, then `shot_maybe` and the composites).
- Thumbnails read the canonical targets.

Cross-build: any edit to `platform.c` can change `plat_end_frame`'s code, and `ss_convert` may then
refuse states from other builds. That is accepted (AGENTS.md section 2). Do not add `noinline` for
save-state reasons, and keep the `never_blocks[]` check green. Nothing here touches `ss_convert.c`.

## 14. Risks

- Quality beyond 2x per axis is unproven (Section 2). EASU's 2x2 clamp plus RCAS at 4.5x can give
  flat, posterised areas.
- Tiled-GPU bandwidth if pass ordering regresses (Section 5).
- ES precision: `es_source` forces highp (`platform.c:198-201`), which is the safe choice. mediump is
  a phase-2 speed lever (atyuwen: 5.4 to 4.7 ms).
- Upkeep: about 300 lines of shader and glue, a new setting, and UI-baseline obligations, against the
  "finish to 1.0, no feature race" positioning (memory: Positioning vs albs).

## 15. Recommendation

**Do not build it now.** The evidence:

1. The audience it would help (low-end GPUs at `render_scale 1`) is where it costs most: an estimated
   2-5 ms on iGPUs, and about 4 ms reference or about 1.8 ms lite on a phone at single-screen 1080p
   (Section 7).
2. It works at ratios AMD does not claim good quality for (2.25x-4.5x per axis against ≤2x).
3. The audience with cheap FSR already has `render_scale`, which renders real detail.
4. It is a parity feature with world-across, and the project's niche is low-end performance, not a
   feature race.

**If the project owner wants it anyway,** take these steps in order and stop at the first failed gate:

1. A prototype on a branch: the `texelFetch` F32 port, `ALBW_FSR=1` env only, no menu, timer queries.
   About 1-2 days.
2. Gate G1 (cost): EASU+RCAS GPU p95 ≤ 1.0 ms at case B on the iGPU, ≤ 1.5 ms at case E on the Adreno
   and Mali phones, and no frame p95 regression > 0.5 ms with vsync on.
3. Gate G2 (value): the blind A/B prefers FSR over Smooth in ≥ 2 of 3 scenes at case B. It is also not
   beaten by `render_scale 2 + Smooth` at equal or lower total GPU time on the iGPU.
4. If G1 fails only on Android, try the phase-2 lite or SGSR there, which is a separate option name,
   and re-run G1.
5. If both gates pass, ship it as `linear_filter 2` with sharpness, off by default, forced off on
   llvmpipe, softpipe and SWR. Add the license file, the tests from Section 11, and the UI-baseline updates.
   The PR is reviewed by a different model family, per the project's review rule.

A cheaper alternative worth weighing first: RCAS alone after the bilinear blit, as a "sharpen" slider.
It is one 5-tap pass; atyuwen measured RCAS at 0.9 ms against 5.4 ms for EASU on the same phone. Pixel-art
"sharp bilinear" filtering is another. Either one gets most of the perceived crispness at a fraction of
EASU's cost, and both have the same activation and UX plumbing as above.
