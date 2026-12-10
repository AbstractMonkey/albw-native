/* Render-then-present at 60 Hz (docs/specs/SPEC-frame-interpolation.md section 4): the host-side
 * helpers of the func_0032259C wrapper (sdk/render_early.c). Defined in sdk/gfx.c, which owns the
 * command-list state (G.bound) and whose statics are host-side (tools/gen_ssmap.py excludes
 * sdk/gfx.o from save states): render_early.c itself keeps no state, since it is saved. */
#ifndef ALBW_SDK_GFX_EARLY_H
#define ALBW_SDK_GFX_EARLY_H

#include <stdint.h>

/* ALBW_RENDER_EARLY: 1 (default) runs the frame's command list before the vblank wait; "0" keeps
 * the original order (run after the wait) for A/B comparison. Read once. */
int albw_gfx_render_early_enabled(void);

/* 1 when the bound command list still has requests that have not run (req_run < req_used) */
int albw_gfx_bound_has_pending(void);

/* transfer serial of display buffer `dbuf_id` (0 if unknown or never written) */
uint64_t albw_gfx_dbuf_serial(uint32_t dbuf_id);

/* the wrapper ran the bound list and swapped the display buffers top_dbuf_id / bot_dbuf_id
 * (0: the bottom screen was not swapped this tick, the 30 Hz gate). Bookkeeping only; with
 * ALBW_RENDER_EARLY_STATS=1 it reports the submission cadence on stderr. */
void albw_gfx_mark_early_submission(uint32_t top_dbuf_id, uint32_t bot_dbuf_id);

/* frame interpolation producer (docs/specs/SPEC-frame-interpolation.md section 5.1, render/interp.h): brackets the
 * wrapper's early 00601390 - the one canonical frame submission. begin, right before it, returns the submission id
 * (0: ALBW_INTERP / ALBW_INTERP_HASH off, or not on the GL thread: then nothing at all happens, end included);
 * end, after the swap, seals the capture when the kick wrote the top display buffer `top_dbuf_id` (else aborts it)
 * and runs the debug probes. bot_dbuf_id: the swapped bottom buffer (0: not swapped). */
uint32_t albw_gfx_interp_begin(uint32_t top_dbuf_id);
void albw_gfx_interp_end(uint32_t sub, uint32_t top_dbuf_id, uint32_t bot_dbuf_id);

#endif
