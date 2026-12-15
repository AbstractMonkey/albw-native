/* Frame interpolation, Phase 1 math core: see interp_math.h. Pure single-precision math, no state. */
#include "interp_math.h"

#include <math.h>
#include <string.h>

/* libm: only sqrtf, sinf, cosf and floorf (fabsf / isfinite / signbit are inline). Every libm function
 * the game imports must exist in windows/loader.c's import table and in glibc <= 2.34 (acosf, atan2f,
 * hypotf and roundf do not all qualify); tools/run_host_tests.sh checks this object's imports. */

#define M34_BYTES (12 * sizeof(float))
#define PI_F 3.14159265358979323846f

static float clamp01(float a) { return a > 0.0f ? (a < 1.0f ? a : 1.0f) : 0.0f; } /* NaN -> 0 */
static float lerpf(float a, float b, float t) { return a + (b - a) * t; }
/* A value counts as valid only when finite and |v| <= INTERP_MAX_ABS. Game coordinates, matrix entries and light
 * vectors are orders of magnitude smaller; the bound keeps every intermediate (products of up to three inputs,
 * sums of squares) finite, so overflow can never turn a classification alpha-dependent. A mid-alpha result can
 * still leave the range (interp_math.h): each evaluator checks it. */
#define INTERP_MAX_ABS 1e12f
static int finite_n(const float *v, int n)
{
    for (int i = 0; i < n; i++)
        if (!(fabsf(v[i]) <= INTERP_MAX_ABS)) /* NaN fails the comparison */
            return 0;
    return 1;
}
static int finite3(const float v[3]) { return finite_n(v, 3); }
static float dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

/* Euclidean length of n <= 4 floats without overflow: the plain sum of squares when it is finite, else
 * rescaled by the largest magnitude (a non-finite input stays non-finite). */
static float len_n(const float *v, int n)
{
    float s = 0.0f;
    for (int i = 0; i < n; i++)
        s += v[i] * v[i];
    if (isfinite(s))
        return sqrtf(s);
    float m = 0.0f;
    for (int i = 0; i < n; i++)
        if (!(fabsf(v[i]) <= m))
            m = fabsf(v[i]); /* NaN / inf propagate into m */
    if (!isfinite(m))
        return m;
    float k = 1.0f / m;
    s = 0.0f;
    for (int i = 0; i < n; i++)
        s += (v[i] * k) * (v[i] * k);
    return m * sqrtf(s);
}
static float len3(const float v[3]) { return len_n(v, 3); }

/* atan(x) for x >= 0 (Cephes atanf: two-step range reduction + degree-9 odd polynomial, ~1 ulp) */
static float atan_pos(float x)
{
    float y = 0.0f;
    if (x > 2.414213562373095f) { /* tan(3 pi / 8) */
        y = PI_F * 0.5f;
        x = -1.0f / x;
    } else if (x > 0.4142135623730950f) { /* tan(pi / 8) */
        y = PI_F * 0.25f;
        x = (x - 1.0f) / (x + 1.0f);
    }
    float z = x * x;
    return y + ((((8.05374449538e-2f * z - 1.38776856032e-1f) * z + 1.99777106478e-1f) * z - 3.33329491539e-1f) *
                    z * x + x);
}

/* the angle in [0, pi] whose sine is proportional to s >= 0 and cosine to c (atan2(s, c) for s >= 0) */
static float angle_sc(float s, float c)
{
    float ac = fabsf(c), a;
    if (!(s > 0.0f))
        return c < 0.0f ? PI_F : 0.0f;
    a = ac >= s ? atan_pos(s / ac) : PI_F * 0.5f - atan_pos(ac / s);
    return c < 0.0f ? PI_F - a : a;
}

/* roundf: round half away from zero, keeping the sign of zero (roundf(-0.3) = -0) */
static float round_half_away(float x)
{
    float a = fabsf(x), f = floorf(a);
    if (a - f >= 0.5f) /* exact for a < 2^23; above, a is integral and a - f = 0 */
        f += 1.0f;
    return signbit(x) ? -f : f;
}

/* ---------------------------------------------------------------- primitives */

void interp_mtx34_mul(const float a[12], const float b[12], float out[12])
{
    float r[12];
    for (int i = 0; i < 3; i++) {
        const float *ar = a + i * 4;
        for (int j = 0; j < 4; j++)
            r[i * 4 + j] = ar[0] * b[j] + ar[1] * b[4 + j] + ar[2] * b[8 + j];
        r[i * 4 + 3] += ar[3];
    }
    memcpy(out, r, sizeof r);
}

static float det3(const float m[12])
{
    return m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) +
           m[2] * (m[4] * m[9] - m[5] * m[8]);
}

float interp_mtx34_inverse(const float a[12], float out[12])
{
    float d = det3(a);
    if (!(fabsf(d) >= INTERP_MIN_PARENT_DET))
        return d;
    float id = 1.0f / d, r[12];
    r[0] = (a[5] * a[10] - a[6] * a[9]) * id;
    r[1] = (a[2] * a[9] - a[1] * a[10]) * id;
    r[2] = (a[1] * a[6] - a[2] * a[5]) * id;
    r[4] = (a[6] * a[8] - a[4] * a[10]) * id;
    r[5] = (a[0] * a[10] - a[2] * a[8]) * id;
    r[6] = (a[2] * a[4] - a[0] * a[6]) * id;
    r[8] = (a[4] * a[9] - a[5] * a[8]) * id;
    r[9] = (a[1] * a[8] - a[0] * a[9]) * id;
    r[10] = (a[0] * a[5] - a[1] * a[4]) * id;
    for (int i = 0; i < 3; i++)
        r[i * 4 + 3] = -(r[i * 4] * a[3] + r[i * 4 + 1] * a[7] + r[i * 4 + 2] * a[11]);
    memcpy(out, r, sizeof r);
    return d;
}

static InterpQuat qnorm(InterpQuat q)
{
    float v[4] = {q.x, q.y, q.z, q.w}, n = len_n(v, 4);
    if (n > 0.0f && isfinite(n)) {
        float in = 1.0f / n;
        q.x *= in; q.y *= in; q.z *= in; q.w *= in;
    } else {
        q.x = q.y = q.z = 0.0f; q.w = 1.0f;
    }
    return q;
}

InterpQuat interp_quat_from_rot(const float m[12])
{
#define R(r, c) m[(r) * 4 + (c)]
    InterpQuat q;
    float tr = R(0, 0) + R(1, 1) + R(2, 2), s;
    if (tr > 0.0f) {
        s = sqrtf(tr + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (R(2, 1) - R(1, 2)) / s;
        q.y = (R(0, 2) - R(2, 0)) / s;
        q.z = (R(1, 0) - R(0, 1)) / s;
    } else if (R(0, 0) > R(1, 1) && R(0, 0) > R(2, 2)) {
        s = sqrtf(1.0f + R(0, 0) - R(1, 1) - R(2, 2)) * 2.0f;
        q.w = (R(2, 1) - R(1, 2)) / s;
        q.x = 0.25f * s;
        q.y = (R(0, 1) + R(1, 0)) / s;
        q.z = (R(0, 2) + R(2, 0)) / s;
    } else if (R(1, 1) > R(2, 2)) {
        s = sqrtf(1.0f + R(1, 1) - R(0, 0) - R(2, 2)) * 2.0f;
        q.w = (R(0, 2) - R(2, 0)) / s;
        q.x = (R(0, 1) + R(1, 0)) / s;
        q.y = 0.25f * s;
        q.z = (R(1, 2) + R(2, 1)) / s;
    } else {
        s = sqrtf(1.0f + R(2, 2) - R(0, 0) - R(1, 1)) * 2.0f;
        q.w = (R(1, 0) - R(0, 1)) / s;
        q.x = (R(0, 2) + R(2, 0)) / s;
        q.y = (R(1, 2) + R(2, 1)) / s;
        q.z = 0.25f * s;
    }
#undef R
    return qnorm(q);
}

void interp_rot_from_quat(InterpQuat q, float m[12])
{
    float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    m[0] = 1.0f - 2.0f * (yy + zz); m[1] = 2.0f * (xy - wz);        m[2] = 2.0f * (xz + wy);
    m[4] = 2.0f * (xy + wz);        m[5] = 1.0f - 2.0f * (xx + zz); m[6] = 2.0f * (yz - wx);
    m[8] = 2.0f * (xz - wy);        m[9] = 2.0f * (yz + wx);        m[10] = 1.0f - 2.0f * (xx + yy);
}

InterpQuat interp_quat_slerp(InterpQuat q0, InterpQuat q1, float alpha)
{
    if (!(alpha > 0.0f))
        return q0;
    if (alpha >= 1.0f)
        return q1;
    float d = q0.x * q1.x + q0.y * q1.y + q0.z * q1.z + q0.w * q1.w;
    if (d < 0.0f) { /* shortest arc: q and -q are the same rotation */
        d = -d;
        q1.x = -q1.x; q1.y = -q1.y; q1.z = -q1.z; q1.w = -q1.w;
    }
    float w0, w1;
    if (d > INTERP_NLERP_DOT) {
        w0 = 1.0f - alpha;
        w1 = alpha;
    } else { /* theta from its sine |q1 - d q0| and cosine d */
        float perp[4] = {q1.x - d * q0.x, q1.y - d * q0.y, q1.z - d * q0.z, q1.w - d * q0.w};
        float th = angle_sc(len_n(perp, 4), d), s = sinf(th);
        w0 = sinf((1.0f - alpha) * th) / s;
        w1 = sinf(alpha * th) / s;
    }
    InterpQuat r = {w0 * q0.x + w1 * q1.x, w0 * q0.y + w1 * q1.y, w0 * q0.z + w1 * q1.z, w0 * q0.w + w1 * q1.w};
    return qnorm(r);
}

/* ---------------------------------------------------------------- TRS */

InterpResult interp_trs_decompose(const float m[12], InterpTRS *out)
{
    if (!finite_n(m, 12))
        return INTERP_CUT_NONFINITE;
    float rot[12] = {0}, det = det3(m);
    if (!isfinite(det))
        return INTERP_CUT_NONFINITE;
    for (int j = 0; j < 3; j++) {
        float c[3] = {m[j], m[4 + j], m[8 + j]};
        float s = len3(c);
        if (!(s >= INTERP_MIN_SCALE))
            return INTERP_CUT_DEGENERATE;
        if (j == 0 && det < 0.0f)
            s = -s; /* mirrored: carried by the x axis, R stays a proper rotation */
        out->s[j] = s;
        for (int r = 0; r < 3; r++)
            rot[r * 4 + j] = c[r] / s;
    }
    out->t[0] = m[3]; out->t[1] = m[7]; out->t[2] = m[11];
    for (int i = 0; i < 3; i++)
        for (int j = i + 1; j < 3; j++) {
            float d = rot[i] * rot[j] + rot[4 + i] * rot[4 + j] + rot[8 + i] * rot[8 + j];
            if (!(fabsf(d) <= INTERP_ORTHO_TOL))
                return INTERP_CUT_SHEAR;
        }
    out->q = interp_quat_from_rot(rot);
    return 0;
}

void interp_trs_compose(const InterpTRS *trs, float m[12])
{
    interp_rot_from_quat(trs->q, m);
    for (int r = 0; r < 3; r++) {
        for (int j = 0; j < 3; j++)
            m[r * 4 + j] *= trs->s[j];
        m[r * 4 + 3] = trs->t[r];
    }
}

void interp_trs_lerp(const InterpTRS *a, const InterpTRS *b, float alpha, InterpTRS *out)
{
    if (!(alpha > 0.0f)) { /* endpoints exactly (a + (b - a) * 1 need not be b) */
        *out = *a;
        return;
    }
    if (alpha >= 1.0f) {
        *out = *b;
        return;
    }
    out->q = interp_quat_slerp(a->q, b->q, alpha);
    for (int i = 0; i < 3; i++) {
        out->s[i] = lerpf(a->s[i], b->s[i], alpha);
        out->t[i] = lerpf(a->t[i], b->t[i], alpha);
    }
}

/* decompose both ends and apply the rigid guards; max_dist <= 0 skips the teleport guard */
static InterpResult trs_pair(const float m0[12], const float m1[12], float max_dist, InterpTRS *a, InterpTRS *b)
{
    InterpResult r = interp_trs_decompose(m0, a) | interp_trs_decompose(m1, b);
    if (r)
        return r;
    if ((a->s[0] < 0.0f) != (b->s[0] < 0.0f))
        r |= INTERP_CUT_HANDEDNESS;
    for (int j = 0; j < 3; j++) {
        float s0 = fabsf(a->s[j]), s1 = fabsf(b->s[j]);
        if (s1 > s0 * INTERP_MAX_SCALE_RATIO || s0 > s1 * INTERP_MAX_SCALE_RATIO)
            r |= INTERP_CUT_SCALE_JUMP;
    }
    if (max_dist > 0.0f) {
        float d[3] = {b->t[0] - a->t[0], b->t[1] - a->t[1], b->t[2] - a->t[2]};
        if (!(len3(d) <= max_dist))
            r |= INTERP_CUT_TELEPORT;
    }
    return r;
}

InterpResult interp_rigid(const float prev[12], const float curr[12], float alpha, float out[12])
{
    if (!finite_n(prev, 12) || !finite_n(curr, 12)) {
        memcpy(out, curr, M34_BYTES);
        return INTERP_CUT_NONFINITE;
    }
    if (memcmp(prev, curr, M34_BYTES) == 0) {
        memcpy(out, curr, M34_BYTES);
        return INTERP_SAME;
    }
    InterpTRS a, b, m;
    InterpResult r = trs_pair(prev, curr, INTERP_RIGID_MAX_DIST, &a, &b);
    alpha = clamp01(alpha);
    if (r || alpha == 1.0f) {
        memcpy(out, curr, M34_BYTES);
        return r;
    }
    if (alpha == 0.0f) {
        memcpy(out, prev, M34_BYTES);
        return 0;
    }
    interp_trs_lerp(&a, &b, alpha, &m);
    interp_trs_compose(&m, out);
    if (!finite_n(out, 12)) {
        memcpy(out, curr, M34_BYTES);
        return INTERP_CUT_NONFINITE;
    }
    return 0;
}

/* ---------------------------------------------------------------- camera */

/* rows of R orthonormal and det > 0 (a proper rotation) */
static int view_ok(const float v[12])
{
    for (int i = 0; i < 3; i++) {
        if (!finite3(v + i * 4) || !isfinite(v[i * 4 + 3]))
            return 0;
        for (int j = i; j < 3; j++) {
            float d = dot3(v + i * 4, v + j * 4) - (i == j ? 1.0f : 0.0f);
            if (!(fabsf(d) <= INTERP_ORTHO_TOL))
                return 0;
        }
    }
    return det3(v) > 0.0f;
}

static void view_eye(const float v[12], float e[3]) /* E = -R^T t */
{
    for (int c = 0; c < 3; c++)
        e[c] = -(v[c] * v[3] + v[4 + c] * v[7] + v[8 + c] * v[11]);
}
void interp_view_eye(const float v[12], float e[3]) { view_eye(v, e); }

void interp_view_motion(const float prev[12], const float curr[12], float *eye_dist, float *fwd_deg)
{
    if (!finite_n(prev, 12) || !finite_n(curr, 12)) {
        *eye_dist = *fwd_deg = NAN;
        return;
    }
    float e0[3], e1[3];
    view_eye(prev, e0);
    view_eye(curr, e1);
    float d[3] = {e1[0] - e0[0], e1[1] - e0[1], e1[2] - e0[2]};
    *eye_dist = len3(d);
    const float *f0 = prev + 8, *f1 = curr + 8;
    float c[3] = {f0[1] * f1[2] - f0[2] * f1[1], f0[2] * f1[0] - f0[0] * f1[2], f0[0] * f1[1] - f0[1] * f1[0]};
    *fwd_deg = angle_sc(len3(c), dot3(f0, f1)) * (180.0f / PI_F);
}

static int proj_persp(const float *p) { return fabsf(p[14]) > fabsf(p[15]); }

static int focal_jump(float f0, float f1)
{
    return !(f0 > 0.0f && f1 > 0.0f) || f1 > f0 * INTERP_MAX_FOCAL_RATIO || f0 > f1 * INTERP_MAX_FOCAL_RATIO;
}

InterpResult interp_view_cut(const float prev[12], const float curr[12], const float *proj0, const float *proj1,
                             InterpResult latch)
{
    InterpResult r = latch & (INTERP_CUT_PENDING | INTERP_CUT_NONCONSEC);
    if (!finite_n(prev, 12) || !finite_n(curr, 12) || (proj0 && !finite_n(proj0, 16)) ||
        (proj1 && !finite_n(proj1, 16)))
        return r | INTERP_CUT_NONFINITE;
    if (!view_ok(prev) || !view_ok(curr))
        return r | INTERP_CUT_SHEAR;
    float e0[3], e1[3];
    view_eye(prev, e0);
    view_eye(curr, e1);
    float d[3] = {e1[0] - e0[0], e1[1] - e0[1], e1[2] - e0[2]};
    if (!finite3(d))
        return r | INTERP_CUT_NONFINITE;
    if (!(len3(d) <= INTERP_CAM_MAX_EYE_DIST))
        r |= INTERP_CUT_TELEPORT;
    if (!(dot3(prev + 8, curr + 8) >= INTERP_CAM_MIN_FWD_DOT)) /* row 2 = the view z axis in world */
        r |= INTERP_CUT_TURN;
    if (proj0 && proj1) {
        /* 3DS projections are rotated 90 degrees: the focal of each clip axis is the length of its xy */
        if (proj_persp(proj0) != proj_persp(proj1) ||
            focal_jump(len_n(proj0, 2), len_n(proj1, 2)) || focal_jump(len_n(proj0 + 4, 2), len_n(proj1 + 4, 2)))
            r |= INTERP_CUT_PROJ;
    }
    return r;
}

InterpResult interp_view(const float prev[12], const float curr[12], float alpha, float out[12])
{
    InterpResult r = finite_n(prev, 12) && finite_n(curr, 12) ? 0 : INTERP_CUT_NONFINITE;
    if (!r && memcmp(prev, curr, M34_BYTES) == 0) {
        memcpy(out, curr, M34_BYTES);
        return INTERP_SAME;
    }
    if (!r)
        r = interp_view_cut(prev, curr, NULL, NULL, 0);
    alpha = clamp01(alpha);
    if (r || alpha == 1.0f) {
        memcpy(out, curr, M34_BYTES);
        return r;
    }
    if (alpha == 0.0f) {
        memcpy(out, prev, M34_BYTES);
        return 0;
    }
    float e0[3], e1[3], e[3];
    view_eye(prev, e0);
    view_eye(curr, e1);
    for (int i = 0; i < 3; i++)
        e[i] = lerpf(e0[i], e1[i], alpha);
    interp_rot_from_quat(interp_quat_slerp(interp_quat_from_rot(prev), interp_quat_from_rot(curr), alpha), out);
    for (int r_ = 0; r_ < 3; r_++)
        out[r_ * 4 + 3] = -dot3(out + r_ * 4, e);
    if (!finite_n(out, 12)) {
        memcpy(out, curr, M34_BYTES);
        return INTERP_CUT_NONFINITE;
    }
    return 0;
}

/* ---------------------------------------------------------------- hierarchy */

InterpResult interp_skel_prepare(int nbones, const uint16_t *parent, const float *w0, const float *w1,
                                 InterpBone *bones)
{
    if (nbones <= 0 || nbones > 0xFFFF)
        return nbones == 0 ? INTERP_SAME : INTERP_CUT_HIERARCHY;
    if (!finite_n(w0, nbones * 12) || !finite_n(w1, nbones * 12))
        return INTERP_CUT_NONFINITE;
    const uint16_t none = 0xFFFF;
    for (int b = 0; b < nbones; b++)
        bones[b].slot = none;
    /* topological order (one pass for the usual parent-before-child layout); no progress = a cycle */
    int placed = 0;
    while (placed < nbones) {
        int before = placed;
        for (int b = 0; b < nbones; b++) {
            if (bones[b].slot != none)
                continue;
            int p = parent[b];
            if (p < nbones && bones[p].slot == none)
                continue;
            bones[b].slot = (uint16_t)placed;
            bones[placed].bone = (uint16_t)b;
            placed++;
        }
        if (placed == before)
            return INTERP_CUT_HIERARCHY;
    }
    InterpResult r = 0;
    int all_same = 1;
    for (int i = 0; i < nbones && !r; i++) {
        InterpBone *e = &bones[i];
        int b = e->bone, p = parent[b];
        const float *m0 = w0 + b * 12, *m1 = w1 + b * 12;
        e->parent = (uint16_t)p;
        e->same = memcmp(m0, m1, M34_BYTES) == 0 && (p >= nbones || bones[bones[p].slot].same);
        if (e->same)
            continue;
        all_same = 0;
        if (p >= nbones) {
            r |= trs_pair(m0, m1, INTERP_RIGID_MAX_DIST, &e->a, &e->b);
            continue;
        }
        float inv0[12], inv1[12], l0[12], l1[12];
        if (!(fabsf(interp_mtx34_inverse(w0 + p * 12, inv0)) >= INTERP_MIN_PARENT_DET) ||
            !(fabsf(interp_mtx34_inverse(w1 + p * 12, inv1)) >= INTERP_MIN_PARENT_DET)) {
            r |= INTERP_CUT_SINGULAR;
            break;
        }
        interp_mtx34_mul(inv0, m0, l0);
        interp_mtx34_mul(inv1, m1, l1);
        r |= trs_pair(l0, l1, 0.0f, &e->a, &e->b);
        if (r)
            break;
        /* the local translation's change in world units (through the curr parent): a large one is an
         * animation discontinuity, not motion, and cuts like a root teleport */
        const float *pa = w1 + p * 12;
        float dl[3] = {e->b.t[0] - e->a.t[0], e->b.t[1] - e->a.t[1], e->b.t[2] - e->a.t[2]}, dw[3];
        for (int k = 0; k < 3; k++)
            dw[k] = dot3(pa + k * 4, dl);
        if (!(len3(dw) <= INTERP_RIGID_MAX_DIST))
            r |= INTERP_CUT_TELEPORT;
    }
    return r ? r : all_same ? INTERP_SAME : 0;
}

InterpResult interp_skel_eval(int nbones, const InterpBone *bones, const float *w0, const float *w1, float alpha,
                              float *out)
{
    if (nbones <= 0)
        return 0;
    alpha = clamp01(alpha);
    if (alpha == 0.0f || alpha == 1.0f) {
        memcpy(out, alpha == 0.0f ? w0 : w1, (size_t)nbones * M34_BYTES);
        return 0;
    }
    for (int i = 0; i < nbones; i++) {
        const InterpBone *e = &bones[i];
        float *o = out + e->bone * 12;
        if (e->same) {
            memcpy(o, w1 + e->bone * 12, M34_BYTES);
            continue;
        }
        InterpTRS m;
        interp_trs_lerp(&e->a, &e->b, alpha, &m);
        interp_trs_compose(&m, o);
        if (e->parent < nbones) /* the parent precedes in the order: out[parent] is W[parent](alpha) */
            interp_mtx34_mul(out + e->parent * 12, o, o);
    }
    if (!finite_n(out, nbones * 12)) {
        memcpy(out, w1, (size_t)nbones * M34_BYTES);
        return INTERP_CUT_NONFINITE;
    }
    return 0;
}

/* ---------------------------------------------------------------- lights */

static void to_world_pos(const float v[12], const float p[3], float w[3]) /* R^T (p - t) */
{
    float d[3] = {p[0] - v[3], p[1] - v[7], p[2] - v[11]};
    for (int c = 0; c < 3; c++)
        w[c] = v[c] * d[0] + v[4 + c] * d[1] + v[8 + c] * d[2];
}

static void to_world_dir(const float v[12], const float d[3], float w[3]) /* -R^T d */
{
    for (int c = 0; c < 3; c++)
        w[c] = -(v[c] * d[0] + v[4 + c] * d[1] + v[8 + c] * d[2]);
}

/* the classification both lights share, independent of alpha: 0 = go on */
static InterpResult light_classify(const float v0[12], const float a0[3], const float v1[12], const float a1[3],
                                   const float view_a[12])
{
    if (!finite_n(v0, 12) || !finite_n(v1, 12) || !finite_n(view_a, 12) || !finite3(a0) || !finite3(a1))
        return INTERP_CUT_NONFINITE;
    /* SAME only when the replay view is the producing one too: otherwise the value still has to be
     * taken through world space into view_a */
    if (memcmp(v0, v1, M34_BYTES) == 0 && memcmp(view_a, v1, M34_BYTES) == 0 &&
        memcmp(a0, a1, 3 * sizeof(float)) == 0)
        return INTERP_SAME;
    return view_ok(v0) && view_ok(v1) ? 0 : INTERP_CUT_SHEAR;
}

/* alpha 0 / 1 under the producing view of that end: the captured value exactly. Returns 1 when out is final. */
static int light_endpoint(const float v0[12], const float a0[3], const float v1[12], const float a1[3],
                          const float view_a[12], float alpha, float out[3])
{
    if (alpha == 0.0f && memcmp(view_a, v0, M34_BYTES) == 0) {
        memcpy(out, a0, 3 * sizeof(float));
        return 1;
    }
    if (alpha == 1.0f && memcmp(view_a, v1, M34_BYTES) == 0) {
        memcpy(out, a1, 3 * sizeof(float));
        return 1;
    }
    return 0;
}

static InterpResult light_out(InterpResult r, const float a1[3], float out[3])
{
    if (r)
        memcpy(out, a1, 3 * sizeof(float));
    else if (!finite3(out)) {
        memcpy(out, a1, 3 * sizeof(float));
        r = INTERP_CUT_NONFINITE;
    }
    return r;
}

InterpResult interp_light_pos(const float v0[12], const float pv0[3], const float v1[12], const float pv1[3],
                              const float view_a[12], float alpha, float out[3])
{
    InterpResult r = light_classify(v0, pv0, v1, pv1, view_a);
    if (r)
        return light_out(r, pv1, out);
    float w0[3], w1[3], dw[3], w[3];
    to_world_pos(v0, pv0, w0);
    to_world_pos(v1, pv1, w1);
    for (int i = 0; i < 3; i++)
        dw[i] = w1[i] - w0[i];
    if (!finite3(w0) || !finite3(w1) || !finite3(dw))
        return light_out(INTERP_CUT_NONFINITE, pv1, out);
    if (!(len3(dw) <= INTERP_RIGID_MAX_DIST)) /* the light jumped in world space (a respawn, a set switch) */
        return light_out(INTERP_CUT_TELEPORT, pv1, out);
    alpha = clamp01(alpha);
    if (light_endpoint(v0, pv0, v1, pv1, view_a, alpha, out))
        return 0;
    for (int i = 0; i < 3; i++)
        w[i] = alpha == 1.0f ? w1[i] : w0[i] + dw[i] * alpha;
    for (int i = 0; i < 3; i++)
        out[i] = dot3(view_a + i * 4, w) + view_a[i * 4 + 3];
    return light_out(0, pv1, out);
}

InterpResult interp_light_dir(const float v0[12], const float dv0[3], const float v1[12], const float dv1[3],
                              const float view_a[12], float alpha, float out[3])
{
    InterpResult r = light_classify(v0, dv0, v1, dv1, view_a);
    if (r)
        return light_out(r, dv1, out);
    float w0[3], w1[3], w[3];
    to_world_dir(v0, dv0, w0);
    to_world_dir(v1, dv1, w1);
    if (!finite3(w0) || !finite3(w1))
        return light_out(INTERP_CUT_NONFINITE, dv1, out);
    float l0 = len3(w0), l1 = len3(w1);
    if (!(l0 >= INTERP_MIN_SCALE && l1 >= INTERP_MIN_SCALE))
        return light_out(INTERP_CUT_DEGENERATE, dv1, out);
    for (int i = 0; i < 3; i++) {
        w0[i] /= l0;
        w1[i] /= l1;
    }
    float d = dot3(w0, w1), k0, k1;
    if (d < INTERP_ANTIPODAL_DOT) /* no meaningful shortest arc */
        return light_out(INTERP_CUT_ANTIPODAL, dv1, out);
    alpha = clamp01(alpha);
    if (light_endpoint(v0, dv0, v1, dv1, view_a, alpha, out))
        return 0;
    if (alpha == 0.0f || alpha == 1.0f) { /* the recovered endpoint (lerpf(l0, l1, 1) need not be l1) */
        const float *we = alpha == 0.0f ? w0 : w1;
        float le = alpha == 0.0f ? l0 : l1;
        for (int i = 0; i < 3; i++)
            w[i] = we[i] * le;
    } else {
        if (d > INTERP_NLERP_DOT) {
            k0 = 1.0f - alpha;
            k1 = alpha;
        } else { /* theta from its sine |w0 x w1| and cosine d */
            float c[3] = {w0[1] * w1[2] - w0[2] * w1[1], w0[2] * w1[0] - w0[0] * w1[2], w0[0] * w1[1] - w0[1] * w1[0]};
            float th = angle_sc(len3(c), d), s = sinf(th);
            k0 = sinf((1.0f - alpha) * th) / s;
            k1 = sinf(alpha * th) / s;
        }
        for (int i = 0; i < 3; i++)
            w[i] = k0 * w0[i] + k1 * w1[i];
        float lw = len3(w), mag = lerpf(l0, l1, alpha) / lw;
        for (int i = 0; i < 3; i++)
            w[i] *= mag;
    }
    for (int i = 0; i < 3; i++) /* back to view space: d = -R w */
        out[i] = -dot3(view_a + i * 4, w);
    return light_out(0, dv1, out);
}

/* ---------------------------------------------------------------- UV */

InterpResult interp_texmtx(const float prev[12], const float curr[12], int wrap_s, int wrap_t, float alpha,
                           float out[12])
{
    if (!finite_n(prev, 12) || !finite_n(curr, 12)) {
        memcpy(out, curr, M34_BYTES);
        return INTERP_CUT_NONFINITE;
    }
    if (memcmp(prev, curr, M34_BYTES) == 0) {
        memcpy(out, curr, M34_BYTES);
        return INTERP_SAME;
    }
    int rep[2] = {wrap_s == INTERP_WRAP_REPEAT, wrap_t == INTERP_WRAP_REPEAT};
    InterpResult r = 0;
    float d[12];
    for (int i = 0; i < 12; i++) {
        d[i] = curr[i] - prev[i];
        if ((i == 3 && rep[0]) || (i == 7 && rep[1]))
            d[i] -= round_half_away(d[i]); /* the shortest way round the repeat period */
    }
    if (!finite_n(d, 12))
        r |= INTERP_CUT_NONFINITE;
    for (int row = 0; row < 2; row++)
        if (!rep[row] && prev[row * 4 + 3] != curr[row * 4 + 3])
            r |= INTERP_CUT_UV_WRAP;
    alpha = clamp01(alpha);
    if (r || alpha == 1.0f) {
        memcpy(out, curr, M34_BYTES);
        return r;
    }
    if (alpha == 0.0f) {
        memcpy(out, prev, M34_BYTES);
        return 0;
    }
    for (int i = 0; i < 12; i++)
        out[i] = prev[i] + d[i] * alpha;
    if (!finite_n(out, 12)) {
        memcpy(out, curr, M34_BYTES);
        return INTERP_CUT_NONFINITE;
    }
    return 0;
}
