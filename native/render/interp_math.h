/* Frame interpolation, Phase 1 math core (docs/specs/SPEC-frame-interpolation.md §6.2, §8.3).
 *
 * Pure, host-testable single-precision math: no GL, no renderer state, no allocation, no statics.
 * Later waves feed it the endpoints the Phase 0 capture (interp.{h,c}) retains and use its output in
 * replay. Everything here is IEEE-754 single precision and must be built with -ffp-contract=off (as the
 * game is, tools/link.sh FPFLAGS) so x86 SSE and ARM VFP agree.
 *
 * Matrix layout. A "mtx34" is the PICA / H3D 3x4 row-major matrix as the game stores it (12 floats,
 * 0x30 bytes): m[r * 4 + c], rows r = 0..2, the translation column at m[3], m[7], m[11]. A world /
 * bone matrix is [A | T] with A = R * diag(s) (the scale multiplies columns, as func_00676BF4 composes
 * it); a view matrix is [R | t] with R orthonormal.
 *
 * Results. Every interpolating function writes its output and returns an InterpResult bit set:
 *   0                   interpolated at alpha (alpha <= 0 / >= 1 reproduce prev / curr bit-exactly);
 *   INTERP_SAME         prev and curr are bit-identical (the ~80-90 % fast path): output == curr;
 *   any INTERP_CUT_*    do not interpolate: output == curr (a camera cut, a teleport, a degenerate or
 *                       non-TRS matrix, ...). The caller shows canonical curr at every sub-frame.
 * alpha is clamped to [0, 1] (no extrapolation, §9).
 * INTERP_SAME is tested right after the INTERP_CUT_NONFINITE check and before every shape guard (shear,
 * degenerate, handedness, ...; spec §6.2.1 puts the bit-identity fast path first): bit-identical endpoints
 * return INTERP_SAME even when they would fail a guard, and the output is curr either way.
 * interp_view_cut has no SAME path and reports the guard.
 * out must not overlap any input (prev / curr, w0 / w1, v0 / v1 / view_a, pv / dv): the endpoints are
 * reused for every sub-frame of the tick, and the INTERP_CUT_NONFINITE fallback copies curr into out.
 * Only interp_mtx34_mul allows out == a or b.
 *
 * The guards (interp_view_cut, interp_skel_prepare and the guard phase of each evaluator) depend only on
 * the endpoints (and, for lights, the replay view), never on alpha: a pair the guards cut at alpha 0.5 is
 * cut at alpha 0 and 1 too. Only then do alpha 0 / 1 short-cut. Separately, each evaluator checks its
 * result: when the value at some alpha in (0, 1) leaves the 1e12 range it returns INTERP_CUT_NONFINITE
 * with output == curr for that sub-frame only (alpha 0 / 1 never do, they return an endpoint). In-range
 * endpoints do not bound a mid-alpha result: an anisotropically scaled bone chain whose rotations cancel
 * grows by the product of its local scales. Game data is far from this; the caller shows curr for that
 * sub-frame and may latch it for the rest of the tick.
 *
 * Non-finite data. A NaN / inf, or a magnitude above 1e12 (out of range for any game value; it keeps every
 * intermediate of the classification finite), anywhere in an input (either endpoint, a projection, a
 * producing or replay view), in an intermediate the classification computes (an eye, a world-space light,
 * a wrapped UV delta), or in the result is INTERP_CUT_NONFINITE, checked before INTERP_SAME (bit-identical
 * NaN endpoints are not "same"). The output is then still a verbatim copy of curr, so when curr itself is
 * non-finite the output is non-finite too: the caller must treat any INTERP_CUT_NONFINITE result as
 * "no valid interpolated value" and validate curr itself if it is to be shown.
 *
 * libm: the object may import only sqrtf, sinf, cosf and floorf (windows/loader.c's import table and the
 * glibc <= 2.34 ceiling; tools/run_host_tests.sh checks it). The slerp angle uses a local atan, the UV
 * wrap a local round-half-away-from-zero identical to roundf.
 *
 * Known limitation (hierarchy). Children decompose as parent-local TRS L = W[parent]^-1 W. That is exact
 * for H3D scale mode 0 (Standard), and for modes 1 (Maya segment-scale-compensation) and 2 (Softimage,
 * func_00677B90: unscaled world times the accumulated componentwise scale) only under a uniformly scaled
 * parent (for mode 2, a uniform accumulated parent scale). Under a NON-uniformly scaled parent both yield a
 * sheared L, which is INTERP_CUT_SHEAR and snaps the whole skeleton for that tick. Shear is not interpolated.
 */
#ifndef ALBW_RENDER_INTERP_MATH_H
#define ALBW_RENDER_INTERP_MATH_H

#include <stdint.h>

/* ---- result bits ---- */
#define INTERP_SAME            0x0001u /* endpoints bit-identical: output = curr (not a cut) */
#define INTERP_CUT_DEGENERATE  0x0002u /* a scale axis / light direction shorter than INTERP_MIN_SCALE */
#define INTERP_CUT_SHEAR       0x0004u /* A is not R * diag(s) within INTERP_ORTHO_TOL (no clean TRS) */
#define INTERP_CUT_HANDEDNESS  0x0008u /* sign(det A) differs between prev and curr */
#define INTERP_CUT_SCALE_JUMP  0x0010u /* a scale axis changed by more than INTERP_MAX_SCALE_RATIO */
#define INTERP_CUT_TELEPORT    0x0020u /* translation / eye / child-local offset moved more than the jump threshold */
#define INTERP_CUT_TURN        0x0040u /* camera forward axes: dot < INTERP_CAM_MIN_FWD_DOT */
#define INTERP_CUT_PENDING     0x0080u /* caller latch: pending cut (func_00120FBC blend frames == 0) */
#define INTERP_CUT_NONCONSEC   0x0100u /* caller latch: prev / curr are not consecutive submissions */
#define INTERP_CUT_PROJ        0x0200u /* ProjMtx ortho <-> persp flip or focal jump > INTERP_MAX_FOCAL_RATIO */
#define INTERP_CUT_ANTIPODAL   0x0400u /* direction vectors near opposite: dot < INTERP_ANTIPODAL_DOT */
#define INTERP_CUT_SINGULAR    0x0800u /* a parent bone with |det A| < INTERP_MIN_PARENT_DET */
#define INTERP_CUT_HIERARCHY   0x1000u /* parent index cycle (no topological order) */
#define INTERP_CUT_UV_WRAP     0x2000u /* a UV translation changed on a non-Repeat axis */
#define INTERP_CUT_NONFINITE   0x4000u /* a NaN / inf / out-of-range input, intermediate or result (see above) */
#define INTERP_CUT_MASK        0x7ffeu
typedef uint32_t InterpResult;
#define INTERP_IS_CUT(r) (((r) & INTERP_CUT_MASK) != 0)

/* ---- thresholds (spec §6.2) ---- */
#define INTERP_CAM_MAX_EYE_DIST   3.5f    /* |E1 - E0| */
#define INTERP_CAM_MIN_FWD_DOT    0.82f   /* forward(prev) . forward(curr) */
#define INTERP_MAX_FOCAL_RATIO    1.25f   /* > 25 % focal change */
#define INTERP_RIGID_MAX_DIST     4.0f    /* |T1 - T0| of a WrldMtx / root bone; a child bone's local
                                            offset change, measured in world units through W1[parent];
                                            a point light's world position (interp_light_pos) */
#define INTERP_MIN_SCALE          1e-5f   /* |s_j| */
#define INTERP_MAX_SCALE_RATIO    2.5f    /* max(|s1_j| / |s0_j|, |s0_j| / |s1_j|) */
#define INTERP_MIN_PARENT_DET     1e-6f   /* |det A| of a parent bone */
#define INTERP_ANTIPODAL_DOT      (-0.999f)
#define INTERP_NLERP_DOT          0.9995f /* above: normalized lerp instead of slerp */
#define INTERP_ORTHO_TOL          1e-3f   /* |R^T R - I| entries of a decomposed rotation */

typedef struct { float x, y, z, w; } InterpQuat;

/* M = [R(q) * diag(s) | t]; a mirrored matrix (det A < 0) is carried as s[0] < 0. */
typedef struct {
    InterpQuat q;
    float s[3];
    float t[3];
} InterpTRS;

/* ---- primitives ---- */
void interp_mtx34_mul(const float a[12], const float b[12], float out[12]); /* out = a * b (affine) */
/* out = a^-1 (affine); returns det(A) (out untouched when |det| < INTERP_MIN_PARENT_DET) */
float interp_mtx34_inverse(const float a[12], float out[12]);
/* Shepperd: orthonormal 3x3 (rows of a mtx34) -> unit quaternion, and back */
InterpQuat interp_quat_from_rot(const float m[12]);
void interp_rot_from_quat(InterpQuat q, float m[12]); /* writes the 3x3 part only */
/* shortest-arc slerp (q1 negated when dot < 0), nlerp when dot > INTERP_NLERP_DOT; alpha 0 / 1 exact */
InterpQuat interp_quat_slerp(InterpQuat q0, InterpQuat q1, float alpha);

/* TRS decomposition: 0 or INTERP_CUT_NONFINITE / _DEGENERATE / _SHEAR (then *out is unspecified). */
InterpResult interp_trs_decompose(const float m[12], InterpTRS *out);
void interp_trs_compose(const InterpTRS *trs, float m[12]);
/* slerp q, lerp s and t (no guards; endpoints from interp_trs_decompose); alpha <= 0 / >= 1 (and NaN, as 0)
 * return a / b exactly */
void interp_trs_lerp(const InterpTRS *a, const InterpTRS *b, float alpha, InterpTRS *out);

/* ---- rigid WrldMtx (§6.2.3) ----
 * Guards: teleport (|T1 - T0| > INTERP_RIGID_MAX_DIST), degenerate / shear, handedness flip, scale
 * ratio. Mirrored props (det < 0 at both ends) interpolate. */
InterpResult interp_rigid(const float prev[12], const float curr[12], float alpha, float out[12]);

/* ---- camera ViewMtx (§6.2.2) ----
 * interp_view_cut: the cut latch for one prev -> curr camera pair, evaluated once per tick and held
 * for all its sub-frames. latch = the caller's INTERP_CUT_PENDING / INTERP_CUT_NONCONSEC bits;
 * proj0 / proj1 are the 4x4 row-major ProjMtx (the H3D and effects programs' c86..c89, render/h3d.c,
 * render/effects.c) or NULL to skip that check.
 * interp_view: E = -R^T t, slerp R, lerp E, t(alpha) = -R(alpha) E(alpha). Calls interp_view_cut with
 * no latch / projection itself (a non-orthonormal, non-identical view is INTERP_CUT_SHEAR).
 * interp_view_eye: E = -R^T t, the eye interp_view lerps (no check: any 12 floats).
 * interp_view_motion: what interp_view_cut's TELEPORT / TURN guards measure, for telemetry: the eye distance
 * |E1 - E0| and the angle (degrees, [0, 180]) between the two forward axes (row 2). NaN for non-finite input. */
InterpResult interp_view_cut(const float prev[12], const float curr[12], const float *proj0, const float *proj1,
                             InterpResult latch);
InterpResult interp_view(const float prev[12], const float curr[12], float alpha, float out[12]);
void interp_view_eye(const float v[12], float e[3]);
void interp_view_motion(const float prev[12], const float curr[12], float *eye_dist, float *fwd_deg);

/* ---- parent-local hierarchy skinning (§6.2.4, func_00676BF4 layout) ----
 * w0 / w1 = nbones world matrices (12 floats each) of prev / curr; parent[b] >= nbones marks a root.
 * interp_skel_prepare (once per changed skeleton per tick) decomposes roots as world TRS and children
 * as parent-local L[b] = W[parent]^-1 W[b], in a topological order it stores in bones[]. A cut anywhere
 * (non-finite w0 / w1, root teleport / guards, singular parent, local decomposition, a child-local
 * offset jump > INTERP_RIGID_MAX_DIST world units, cycle) snaps the WHOLE skeleton: the caller then uses
 * w1. interp_skel_eval (per sub-frame, only after a 0 / INTERP_SAME prepare) rebuilds W[b](alpha) =
 * W[parent](alpha) * L[b](alpha); a bone whose chain to its root is bit-identical between w0 and w1 is
 * copied from w1. It returns 0, or INTERP_CUT_NONFINITE with out = w1 when a result overflowed.
 * Palette entries are then interp_mtx34_mul(W[bone], inv_bind[bone]) (smooth) or W[bone] (rigid). */
typedef struct {
    InterpTRS a, b;    /* prev / curr: world (root) or parent-local (child) */
    uint16_t bone;     /* the bone this entry evaluates (entries are in topological order) */
    uint16_t parent;   /* its parent, >= nbones for a root */
    uint16_t slot;     /* indexed by BONE (bones[b].slot): the position of bone b in the order */
    uint8_t same;      /* bone and every ancestor bit-identical: copy w1 */
    uint8_t pad;
} InterpBone;
InterpResult interp_skel_prepare(int nbones, const uint16_t *parent, const float *w0, const float *w1,
                                 InterpBone *bones);
InterpResult interp_skel_eval(int nbones, const InterpBone *bones, const float *w0, const float *w1, float alpha,
                              float *out);

/* ---- world-recovered fragment lights (§6.2.5) ----
 * v0 / v1 = the orthonormal producing ViewMtx of prev / curr, pv0 / pv1 the captured view-space
 * values, view_a = the pass's interpolated view at alpha (interp_view). The value is taken to world
 * space by V_prod^-1 (position R^T (p - t), direction -R^T d), lerped (position) or slerped
 * (direction / spot direction, magnitude lerped, INTERP_CUT_ANTIPODAL below INTERP_ANTIPODAL_DOT) in
 * world space, and taken back by view_a. A non-orthonormal producing view is INTERP_CUT_SHEAR, a zero
 * direction INTERP_CUT_DEGENERATE. interp_light_pos also cuts a world-space jump of the light,
 * |w1 - w0| > INTERP_RIGID_MAX_DIST (INTERP_CUT_TELEPORT); directions are bounded vectors and keep
 * INTERP_CUT_ANTIPODAL instead. INTERP_SAME needs v0 == v1 == view_a and pv0 == pv1 (bit-identical);
 * alpha 0 / 1 return pv0 / pv1 exactly only when view_a is v0 / v1, otherwise the value still goes
 * through world space into view_a. */
InterpResult interp_light_pos(const float v0[12], const float pv0[3], const float v1[12], const float pv1[3],
                              const float view_a[12], float alpha, float out[3]);
InterpResult interp_light_dir(const float v0[12], const float dv0[3], const float v1[12], const float dv1[3],
                              const float view_a[12], float alpha, float out[3]);

/* ---- UV texture matrix (§6.2.6) ----
 * TexMtx rows 0 / 1 produce s / t; their translations m[3] / m[7] interpolate across the wrap
 * (d = b - a; d -= round-half-away(d), i.e. roundf) only when that axis wraps Repeat (PICA wrap mode 2). A translation
 * change on a non-Repeat axis (clamp, border, mirrored repeat) is INTERP_CUT_UV_WRAP. Every other
 * element lerps linearly. prev / curr / out are 3-row (12-float) buffers: TexMtx2 has only two rows
 * (c17..c18, and c19 is the independently owned TexTran), so the caller pads it into a 12-float temp and
 * never passes a contiguous register pointer. The Repeat wrap fits only the UV-attribute paths; projective
 * texgen (m[3] divided by q) and TexTran need their own handling in the runtime wiring. */
#define INTERP_WRAP_REPEAT 2
InterpResult interp_texmtx(const float prev[12], const float curr[12], int wrap_s, int wrap_t, float alpha,
                           float out[12]);

#endif
