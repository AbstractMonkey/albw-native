/* Frame interpolation, Phase 1 math core: see interp_math.h. Pure single-precision math, no state. */
#include "interp_math.h"

#include <math.h>
#include <string.h>

#define M34_BYTES (12 * sizeof(float))

static float clamp01(float a) { return a > 0.0f ? (a < 1.0f ? a : 1.0f) : 0.0f; } /* NaN -> 0 */
static float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static int finite3(const float v[3]) { return isfinite(v[0]) && isfinite(v[1]) && isfinite(v[2]); }
static float dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static float len3(const float v[3]) { return sqrtf(dot3(v, v)); }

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
    float n = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (n > 0.0f) {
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
    } else {
        float th = acosf(d), s = sinf(th);
        w0 = sinf((1.0f - alpha) * th) / s;
        w1 = sinf(alpha * th) / s;
    }
    InterpQuat r = {w0 * q0.x + w1 * q1.x, w0 * q0.y + w1 * q1.y, w0 * q0.z + w1 * q1.z, w0 * q0.w + w1 * q1.w};
    return qnorm(r);
}

/* ---------------------------------------------------------------- TRS */

InterpResult interp_trs_decompose(const float m[12], InterpTRS *out)
{
    float rot[12] = {0}, det = det3(m);
    for (int j = 0; j < 3; j++) {
        float c[3] = {m[j], m[4 + j], m[8 + j]};
        float s = len3(c);
        if (!finite3(c) || !(s >= INTERP_MIN_SCALE))
            return INTERP_CUT_DEGENERATE;
        if (j == 0 && det < 0.0f)
            s = -s; /* mirrored: carried by the x axis, R stays a proper rotation */
        out->s[j] = s;
        for (int r = 0; r < 3; r++)
            rot[r * 4 + j] = c[r] / s;
    }
    out->t[0] = m[3]; out->t[1] = m[7]; out->t[2] = m[11];
    if (!finite3(out->t))
        return INTERP_CUT_DEGENERATE;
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

static int proj_persp(const float *p) { return fabsf(p[14]) > fabsf(p[15]); }

static int focal_jump(float f0, float f1)
{
    return !(f0 > 0.0f && f1 > 0.0f) || f1 > f0 * INTERP_MAX_FOCAL_RATIO || f0 > f1 * INTERP_MAX_FOCAL_RATIO;
}

InterpResult interp_view_cut(const float prev[12], const float curr[12], const float *proj0, const float *proj1,
                             InterpResult latch)
{
    InterpResult r = latch & (INTERP_CUT_PENDING | INTERP_CUT_NONCONSEC);
    if (!view_ok(prev) || !view_ok(curr))
        return r | INTERP_CUT_SHEAR;
    float e0[3], e1[3];
    view_eye(prev, e0);
    view_eye(curr, e1);
    float d[3] = {e1[0] - e0[0], e1[1] - e0[1], e1[2] - e0[2]};
    if (!(len3(d) <= INTERP_CAM_MAX_EYE_DIST))
        r |= INTERP_CUT_TELEPORT;
    if (!(dot3(prev + 8, curr + 8) >= INTERP_CAM_MIN_FWD_DOT)) /* row 2 = the view z axis in world */
        r |= INTERP_CUT_TURN;
    if (proj0 && proj1) {
        /* 3DS projections are rotated 90 degrees: the focal of each clip axis is the length of its xy */
        if (proj_persp(proj0) != proj_persp(proj1) ||
            focal_jump(hypotf(proj0[0], proj0[1]), hypotf(proj1[0], proj1[1])) ||
            focal_jump(hypotf(proj0[4], proj0[5]), hypotf(proj1[4], proj1[5])))
            r |= INTERP_CUT_PROJ;
    }
    return r;
}

InterpResult interp_view(const float prev[12], const float curr[12], float alpha, float out[12])
{
    if (memcmp(prev, curr, M34_BYTES) == 0) {
        memcpy(out, curr, M34_BYTES);
        return INTERP_SAME;
    }
    InterpResult r = interp_view_cut(prev, curr, NULL, NULL, 0);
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
    return 0;
}

/* ---------------------------------------------------------------- hierarchy */

InterpResult interp_skel_prepare(int nbones, const uint16_t *parent, const float *w0, const float *w1,
                                 InterpBone *bones)
{
    if (nbones <= 0 || nbones > 0xFFFF)
        return nbones == 0 ? INTERP_SAME : INTERP_CUT_HIERARCHY;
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
        r |= trs_pair(l0, l1, 0.0f, &e->a, &e->b); /* a bone's own length never "teleports" */
    }
    return r ? r : all_same ? INTERP_SAME : 0;
}

void interp_skel_eval(int nbones, const InterpBone *bones, const float *w0, const float *w1, float alpha,
                      float *out)
{
    alpha = clamp01(alpha);
    if (alpha == 0.0f || alpha == 1.0f) {
        memcpy(out, alpha == 0.0f ? w0 : w1, (size_t)nbones * M34_BYTES);
        return;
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

/* common head: SAME fast path, producing-view check, alpha endpoints. Returns 1 when out is final. */
static int light_head(const float v0[12], const float a0[3], const float v1[12], const float a1[3], float *alpha,
                      float out[3], InterpResult *res)
{
    if (memcmp(v0, v1, M34_BYTES) == 0 && memcmp(a0, a1, 3 * sizeof(float)) == 0) {
        memcpy(out, a1, 3 * sizeof(float));
        *res = INTERP_SAME;
        return 1;
    }
    *res = view_ok(v0) && view_ok(v1) && finite3(a0) && finite3(a1) ? 0 : INTERP_CUT_SHEAR;
    *alpha = clamp01(*alpha);
    if (*res || *alpha == 1.0f || *alpha == 0.0f) {
        memcpy(out, *res || *alpha == 1.0f ? a1 : a0, 3 * sizeof(float));
        return 1;
    }
    return 0;
}

InterpResult interp_light_pos(const float v0[12], const float pv0[3], const float v1[12], const float pv1[3],
                              const float view_a[12], float alpha, float out[3])
{
    InterpResult r;
    if (light_head(v0, pv0, v1, pv1, &alpha, out, &r))
        return r;
    float w0[3], w1[3], w[3];
    to_world_pos(v0, pv0, w0);
    to_world_pos(v1, pv1, w1);
    for (int i = 0; i < 3; i++)
        w[i] = lerpf(w0[i], w1[i], alpha);
    for (int i = 0; i < 3; i++)
        out[i] = dot3(view_a + i * 4, w) + view_a[i * 4 + 3];
    return 0;
}

InterpResult interp_light_dir(const float v0[12], const float dv0[3], const float v1[12], const float dv1[3],
                              const float view_a[12], float alpha, float out[3])
{
    InterpResult r;
    if (light_head(v0, dv0, v1, dv1, &alpha, out, &r))
        return r;
    float w0[3], w1[3], w[3];
    to_world_dir(v0, dv0, w0);
    to_world_dir(v1, dv1, w1);
    float l0 = len3(w0), l1 = len3(w1);
    if (!(l0 >= INTERP_MIN_SCALE && l1 >= INTERP_MIN_SCALE)) {
        memcpy(out, dv1, 3 * sizeof(float));
        return INTERP_CUT_DEGENERATE;
    }
    for (int i = 0; i < 3; i++) {
        w0[i] /= l0;
        w1[i] /= l1;
    }
    float d = dot3(w0, w1), k0, k1;
    if (d < INTERP_ANTIPODAL_DOT) { /* no meaningful shortest arc */
        memcpy(out, dv1, 3 * sizeof(float));
        return INTERP_CUT_ANTIPODAL;
    }
    if (d > INTERP_NLERP_DOT) {
        k0 = 1.0f - alpha;
        k1 = alpha;
    } else {
        float th = acosf(d), s = sinf(th);
        k0 = sinf((1.0f - alpha) * th) / s;
        k1 = sinf(alpha * th) / s;
    }
    for (int i = 0; i < 3; i++)
        w[i] = k0 * w0[i] + k1 * w1[i];
    float lw = len3(w), mag = lerpf(l0, l1, alpha) / lw;
    for (int i = 0; i < 3; i++)
        w[i] *= mag;
    for (int i = 0; i < 3; i++) /* back to view space: d = -R w */
        out[i] = -dot3(view_a + i * 4, w);
    return 0;
}

/* ---------------------------------------------------------------- UV */

InterpResult interp_texmtx(const float prev[12], const float curr[12], int wrap_s, int wrap_t, float alpha,
                           float out[12])
{
    if (memcmp(prev, curr, M34_BYTES) == 0) {
        memcpy(out, curr, M34_BYTES);
        return INTERP_SAME;
    }
    int rep[2] = {wrap_s == INTERP_WRAP_REPEAT, wrap_t == INTERP_WRAP_REPEAT};
    InterpResult r = 0;
    for (int i = 0; i < 12; i++)
        if (!isfinite(prev[i]) || !isfinite(curr[i]))
            r = INTERP_CUT_DEGENERATE;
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
    for (int i = 0; i < 12; i++) {
        float d = curr[i] - prev[i];
        if ((i == 3 && rep[0]) || (i == 7 && rep[1]))
            d -= roundf(d); /* the shortest way round the repeat period */
        out[i] = prev[i] + d * alpha;
    }
    return 0;
}
