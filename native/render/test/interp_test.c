/* Host test of native/render/interp_math.c, the frame interpolation Phase 1 math core
 * (docs/specs/SPEC-frame-interpolation.md §6.2, §8.3 gates): SLERP, mirrored TRS, the 60 degree
 * parent-local bone hierarchy (zero joint opening, zero length contraction), the V_prod^-1 30 degree
 * orbital point light (zero chord drift, no snap), the antipodal guards, repeat-only UV wrap, the cut
 * latches, and alpha 0 / 1 reproducing the endpoints bit-exactly. Built 32- and 64-bit, -Werror,
 * -ffp-contract=off (tools/run_host_tests.sh, native/render/test/build.sh). Reference values are
 * built independently of the code under test (Rodrigues rotations in double precision). */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../interp_math.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
#define CHECK_NEAR(a, b, eps) do { double a_ = (a), b_ = (b); checks++; if (!(fabs(a_ - b_) <= (eps))) { \
    fprintf(stderr, "FAIL %s:%d: %s = %.9g, %s = %.9g (eps %g)\n", __FILE__, __LINE__, #a, a_, #b, b_, (double)(eps)); \
    fails++; } } while (0)

#define DEG (3.14159265358979323846 / 180.0)
#define EPS 2e-5 /* single-precision tolerance of a composed result at unit scale */

/* ---- reference builders (double precision, independent of interp_math) ---- */

/* m = [R(axis, deg) * diag(s) | t] */
static void mk(float m[12], double ax, double ay, double az, double deg, const double s[3], const double t[3])
{
    double n = sqrt(ax * ax + ay * ay + az * az), x = ax / n, y = ay / n, z = az / n;
    double c = cos(deg * DEG), sn = sin(deg * DEG), k = 1.0 - c;
    double r[3][3] = {{c + x * x * k, x * y * k - z * sn, x * z * k + y * sn},
                      {y * x * k + z * sn, c + y * y * k, y * z * k - x * sn},
                      {z * x * k - y * sn, z * y * k + x * sn, c + z * z * k}};
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++)
            m[i * 4 + j] = (float)(r[i][j] * s[j]);
        m[i * 4 + 3] = (float)t[i];
    }
}

static const double ONE[3] = {1, 1, 1}, ZERO[3] = {0, 0, 0};

/* camera at eye looking at the origin, y up: rows x, y, z (z = eye direction), t = -R E */
static void look_at(float v[12], double ex, double ey, double ez)
{
    double z[3] = {ex, ey, ez}, n = sqrt(ex * ex + ey * ey + ez * ez);
    for (int i = 0; i < 3; i++) z[i] /= n;
    double x[3] = {z[2], 0, -z[0]}; /* up (0,1,0) x z */
    double nx = sqrt(x[0] * x[0] + x[2] * x[2]);
    x[0] /= nx; x[2] /= nx;
    double y[3] = {z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]};
    const double *rows[3] = {x, y, z}, e[3] = {ex, ey, ez};
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) v[i * 4 + j] = (float)rows[i][j];
        v[i * 4 + 3] = (float)-(rows[i][0] * e[0] + rows[i][1] * e[1] + rows[i][2] * e[2]);
    }
}

static void xform(const float m[12], const float p[3], float o[3])
{
    for (int i = 0; i < 3; i++) o[i] = m[i * 4] * p[0] + m[i * 4 + 1] * p[1] + m[i * 4 + 2] * p[2] + m[i * 4 + 3];
}

static double dist3(const float a[3], const float b[3])
{
    double d0 = a[0] - b[0], d1 = a[1] - b[1], d2 = a[2] - b[2];
    return sqrt(d0 * d0 + d1 * d1 + d2 * d2);
}

/* largest element difference; a NaN anywhere (either side) is an infinite difference */
static double max_diff(const float *a, const float *b, int n)
{
    double m = 0;
    for (int i = 0; i < n; i++) {
        double d = fabs((double)a[i] - b[i]);
        if (d != d) return INFINITY;
        if (d > m) m = d;
    }
    return m;
}

static double col_len(const float m[12], int j)
{
    return sqrt((double)m[j] * m[j] + (double)m[4 + j] * m[4 + j] + (double)m[8 + j] * m[8 + j]);
}

static double det3d(const float m[12])
{
    return (double)m[0] * ((double)m[5] * m[10] - (double)m[6] * m[9]) - (double)m[1] * ((double)m[4] * m[10] - (double)m[6] * m[8]) +
           (double)m[2] * ((double)m[4] * m[9] - (double)m[5] * m[8]);
}

/* rotation angle (degrees) between the rotation parts of two pure-rotation matrices */
static double rot_angle(const float a[12], const float b[12])
{
    double tr = 0;
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++) tr += (double)a[k * 4 + i] * b[k * 4 + i]; /* trace(A^T B) */
    double c = (tr - 1.0) / 2.0;
    return acos(c > 1 ? 1 : c < -1 ? -1 : c) / DEG;
}

static double quat_angle(InterpQuat q) { double w = fabs((double)q.w); return 2.0 * acos(w > 1 ? 1 : w) / DEG; }

/* o = a * b (affine 3x4) in double precision, rounded once: the reference for interp_mtx34_mul */
static void mul_ref(const float a[12], const float b[12], float o[12])
{
    double r[12];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 4; j++)
            r[i * 4 + j] = (double)a[i * 4] * b[j] + (double)a[i * 4 + 1] * b[4 + j] + (double)a[i * 4 + 2] * b[8 + j] +
                           (j == 3 ? (double)a[i * 4 + 3] : 0.0);
    for (int i = 0; i < 12; i++) o[i] = (float)r[i];
}

/* ---- primitives: product and inverse against double-precision references (a general axis, so every
 * off-diagonal term matters) ---- */

static void test_mtx_primitives(void)
{
    float a[12], b[12], o[12], ref[12], inv[12];
    mk(a, 1, 2, 3, 37, (const double[]){1.5, 0.7, 2.2}, (const double[]){0.4, -1.3, 2.1});
    mk(b, -2, 0.5, 1, 71, (const double[]){0.8, 1.9, 1.1}, (const double[]){-0.6, 0.9, 1.7});
    interp_mtx34_mul(a, b, o);
    mul_ref(a, b, ref);
    CHECK(max_diff(o, ref, 12) < 4 * EPS);
    CHECK_NEAR(interp_mtx34_inverse(a, inv), det3d(a), 1e-5);
    mul_ref(a, inv, o); /* A * A^-1 = I, computed independently of interp_mtx34_mul */
    const float id[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    CHECK(max_diff(o, id, 12) < 4 * EPS);
    mul_ref(inv, a, o);
    CHECK(max_diff(o, id, 12) < 4 * EPS);
}

/* ---- SLERP ---- */

static void test_slerp(void)
{
    float m0[12], m1[12], m[12] = {0};
    mk(m0, 0, 0, 1, 0, ONE, ZERO);
    mk(m1, 0, 0, 1, 90, ONE, ZERO);
    InterpQuat q0 = interp_quat_from_rot(m0), q1 = interp_quat_from_rot(m1);
    /* constant angular velocity along the great arc, unit norm, the right axis */
    for (int k = 1; k < 8; k++) {
        float a = k / 8.0f;
        InterpQuat q = interp_quat_slerp(q0, q1, a);
        CHECK_NEAR(q.x * (double)q.x + q.y * (double)q.y + q.z * (double)q.z + q.w * (double)q.w, 1.0, 1e-6);
        CHECK_NEAR(quat_angle(q), 90.0 * a, 1e-3);
        CHECK_NEAR(q.x, 0.0, 1e-7);
        CHECK_NEAR(q.y, 0.0, 1e-7);
        float ref[12];
        mk(ref, 0, 0, 1, 90.0 * a, ONE, ZERO);
        interp_rot_from_quat(q, m);
        CHECK(max_diff((float[]){m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10]},
                       (float[]){ref[0], ref[1], ref[2], ref[4], ref[5], ref[6], ref[8], ref[9], ref[10]}, 9) < EPS);
    }
    /* endpoints bit-exact, clamped outside [0, 1] and on NaN */
    InterpQuat e0 = interp_quat_slerp(q0, q1, 0.0f), e1 = interp_quat_slerp(q0, q1, 1.0f);
    CHECK(memcmp(&e0, &q0, sizeof q0) == 0 && memcmp(&e1, &q1, sizeof q1) == 0);
    e0 = interp_quat_slerp(q0, q1, -0.5f); e1 = interp_quat_slerp(q0, q1, 1.5f);
    CHECK(memcmp(&e0, &q0, sizeof q0) == 0 && memcmp(&e1, &q1, sizeof q1) == 0);
    e0 = interp_quat_slerp(q0, q1, NAN);
    CHECK(memcmp(&e0, &q0, sizeof q0) == 0);
    /* tiny angle: the nlerp branch stays on the arc */
    mk(m1, 1, 2, 3, 0.5, ONE, ZERO);
    InterpQuat qs = interp_quat_slerp(q0, interp_quat_from_rot(m1), 0.5f);
    CHECK_NEAR(quat_angle(qs), 0.25, 1e-2);
    /* Shepperd round trip on all four branches (trace > 0, x / y / z dominant) */
    const double axes[4][4] = {{1, 1, 1, 30}, {1, 0.1, 0.1, 170}, {0.1, 1, 0.1, 170}, {0.1, 0.1, 1, 170}};
    for (int i = 0; i < 4; i++) {
        float r[12], back[12] = {0};
        mk(r, axes[i][0], axes[i][1], axes[i][2], axes[i][3], ONE, ZERO);
        interp_rot_from_quat(interp_quat_from_rot(r), back);
        back[3] = r[3]; back[7] = r[7]; back[11] = r[11];
        CHECK(max_diff(r, back, 12) < EPS);
    }
}

/* the shortest-arc (antipodal) guard of the quaternion slerp: q and -q are the same rotation */
static void test_slerp_shortest_arc(void)
{
    float m0[12], m1[12];
    mk(m0, 0, 1, 0, 10, ONE, ZERO);
    mk(m1, 0, 1, 0, 40, ONE, ZERO);
    InterpQuat q0 = interp_quat_from_rot(m0), q1 = interp_quat_from_rot(m1);
    InterpQuat n1 = {-q1.x, -q1.y, -q1.z, -q1.w};
    float a[12] = {0}, b[12] = {0};
    interp_rot_from_quat(interp_quat_slerp(q0, q1, 0.5f), a);
    interp_rot_from_quat(interp_quat_slerp(q0, n1, 0.5f), b);
    a[3] = b[3] = a[7] = b[7] = a[11] = b[11] = 0;
    CHECK(max_diff(a, b, 12) < EPS); /* 25 degrees, not the 205 degree long way */
    float ref[12];
    mk(ref, 0, 1, 0, 25, ONE, ZERO);
    b[3] = ref[3]; b[7] = ref[7]; b[11] = ref[11];
    CHECK(max_diff(b, ref, 12) < EPS);
    /* q to -q: no motion at all */
    InterpQuat nq0 = {-q0.x, -q0.y, -q0.z, -q0.w};
    interp_rot_from_quat(interp_quat_slerp(q0, nq0, 0.5f), a);
    a[3] = m0[3]; a[7] = m0[7]; a[11] = m0[11];
    CHECK(max_diff(a, m0, 12) < EPS);
}

/* ---- TRS ---- */

static void test_trs_roundtrip(void)
{
    const double sc[4][3] = {{1, 1, 1}, {2, 0.5, 3}, {-1.5, 1, 2}, {-1, -1, -1}};
    for (int i = 0; i < 4; i++) {
        float m[12], back[12];
        const double t[3] = {1.5, -2, 0.25};
        mk(m, 0.3, -1, 0.7, 73, sc[i], t);
        InterpTRS trs;
        CHECK(interp_trs_decompose(m, &trs) == 0);
        CHECK((trs.s[0] < 0) == (det3d(m) < 0)); /* a mirror is carried by s[0] */
        interp_trs_compose(&trs, back);
        CHECK(max_diff(m, back, 12) < 4 * EPS);
    }
    /* shear does not decompose cleanly; a zero axis is degenerate */
    float sh[12] = {1, 0.5f, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}, z[12] = {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0};
    InterpTRS trs;
    CHECK(interp_trs_decompose(sh, &trs) == INTERP_CUT_SHEAR);
    CHECK(interp_trs_decompose(z, &trs) == INTERP_CUT_DEGENERATE);
}

/* mirrored prop (det < 0 at both ends) interpolates as a mirrored rigid motion */
static void test_rigid_mirrored(void)
{
    const double s[3] = {-1.5, 1, 2}, t0[3] = {0, 0, 0}, t1[3] = {2, 1, 0};
    float m0[12], m1[12], o[12], ref[12];
    mk(m0, 0, 0, 1, 0, s, t0);
    mk(m1, 0, 0, 1, 60, s, t1);
    CHECK(det3d(m0) < 0 && det3d(m1) < 0);
    for (int k = 1; k < 4; k++) {
        float a = k / 4.0f;
        CHECK(interp_rigid(m0, m1, a, o) == 0);
        const double tm[3] = {2.0 * a, 1.0 * a, 0};
        mk(ref, 0, 0, 1, 60.0 * a, s, tm);
        CHECK(max_diff(o, ref, 12) < 4 * EPS);
        CHECK(det3d(o) < 0);
        CHECK_NEAR(col_len(o, 0), 1.5, EPS);
        CHECK_NEAR(col_len(o, 1), 1.0, EPS);
        CHECK_NEAR(col_len(o, 2), 2.0, EPS);
    }
    /* alpha 0 / 1 return the endpoints verbatim, not a recomposition (73 degrees with non-uniform scale does
     * not round-trip TRS bit-exactly) */
    mk(m0, 0.3, -1, 0.7, 73, (const double[]){1.7, 0.6, 2.3}, (const double[]){0.1, 0.2, 0.3});
    mk(m1, 0.3, -1, 0.7, 101, (const double[]){1.7, 0.6, 2.3}, (const double[]){1.1, 0.2, 0.3});
    InterpTRS ta, tb;
    float rc[12];
    CHECK(interp_trs_decompose(m0, &ta) == 0 && interp_trs_decompose(m1, &tb) == 0);
    interp_trs_compose(&ta, rc);
    CHECK(memcmp(rc, m0, sizeof rc) != 0); /* the control: recomposing is not bit-exact here */
    interp_trs_compose(&tb, rc);
    CHECK(memcmp(rc, m1, sizeof rc) != 0);
    CHECK(interp_rigid(m0, m1, 0.0f, o) == 0 && memcmp(o, m0, sizeof o) == 0);
    CHECK(interp_rigid(m0, m1, 1.0f, o) == 0 && memcmp(o, m1, sizeof o) == 0);
    CHECK(interp_rigid(m0, m1, -3.0f, o) == 0 && memcmp(o, m0, sizeof o) == 0);
    CHECK(interp_rigid(m0, m1, 7.0f, o) == 0 && memcmp(o, m1, sizeof o) == 0);
    /* scale lerps linearly while the rotation slerps */
    const double sa[3] = {1, 1, 1}, sb[3] = {2, 2, 2};
    mk(m0, 1, 0, 0, 0, sa, t0);
    mk(m1, 1, 0, 0, 90, sb, t0);
    CHECK(interp_rigid(m0, m1, 0.5f, o) == 0);
    mk(ref, 1, 0, 0, 45, (const double[]){1.5, 1.5, 1.5}, t0);
    CHECK(max_diff(o, ref, 12) < 4 * EPS);
}

/* WrldMtx guards: every cut returns curr verbatim */
static void test_rigid_guards(void)
{
    const double t0[3] = {0, 0, 0}, tfar[3] = {4.5, 0, 0}, tnear[3] = {3.9, 0, 0};
    float m0[12], m1[12], o[12];
    mk(m0, 0, 1, 0, 0, ONE, t0);
#define EXPECT_CUT(bit) do { memset(o, 0, sizeof o); InterpResult r_ = interp_rigid(m0, m1, 0.5f, o); \
    CHECK(r_ & (bit)); CHECK(INTERP_IS_CUT(r_)); CHECK(memcmp(o, m1, sizeof o) == 0); } while (0)
    mk(m1, 0, 1, 0, 10, ONE, tfar);
    EXPECT_CUT(INTERP_CUT_TELEPORT);
    mk(m1, 0, 1, 0, 10, ONE, tnear);
    CHECK(interp_rigid(m0, m1, 0.5f, o) == 0);
    mk(m1, 0, 1, 0, 0, (const double[]){-1, 1, 1}, t0);
    EXPECT_CUT(INTERP_CUT_HANDEDNESS);
    mk(m1, 0, 1, 0, 0, (const double[]){1, 2.6, 1}, t0);
    EXPECT_CUT(INTERP_CUT_SCALE_JUMP);
    mk(m1, 0, 1, 0, 0, (const double[]){1, 2.4, 1}, t0);
    CHECK(interp_rigid(m0, m1, 0.5f, o) == 0);
    mk(m1, 0, 1, 0, 0, (const double[]){1, 1e-6, 1}, t0);
    EXPECT_CUT(INTERP_CUT_DEGENERATE);
    memcpy(m1, m0, sizeof m1);
    m1[1] = 0.4f; /* shear */
    EXPECT_CUT(INTERP_CUT_SHEAR);
    memcpy(m1, m0, sizeof m1);
    m1[3] = NAN;
    EXPECT_CUT(INTERP_CUT_NONFINITE);
#undef EXPECT_CUT
    /* bit-identity fast path */
    CHECK(interp_rigid(m0, m0, 0.5f, o) == INTERP_SAME && memcmp(o, m0, sizeof o) == 0);
}

/* ---- hierarchy ---- */

#define NB 5
/* bone 0 root (moves, scale 1.5), 3 upper arm (child of 0), 1 forearm / sword (child of 3, listed BEFORE its parent),
 * 2 static prop (child of 0, unchanged locally), 4 a second root, bit-identical in both frames */
static const uint16_t PARENT[NB] = {0xFFFF, 3, 0, 0, 0xFFFF};

static void skel_pose(float *w, double arm_deg, double elbow_deg, double root_x)
{
    const double s[3] = {1.5, 1.5, 1.5}, troot[3] = {root_x, 0, 0}, tsh[3] = {0, 1, 0}, tel[3] = {2, 0, 0},
                 tprop[3] = {0, 0, 1}, t4[3] = {7, 7, 7};
    float l[12];
    /* the root is tilted about a general axis, so the parent inverse and the product use every term; the
     * reference composes with mul_ref, not the multiply under test */
    mk(w + 0 * 12, 1, 2, 0.5, 25, s, troot);
    mk(l, 0, 0, 1, arm_deg, ONE, tsh); /* shoulder: the 60 degree swing */
    mul_ref(w + 0 * 12, l, w + 3 * 12);
    mk(l, 0, 0, 1, elbow_deg, ONE, tel); /* elbow at 2 units along the upper arm */
    mul_ref(w + 3 * 12, l, w + 1 * 12);
    mk(l, 1, 0, 0, 20, ONE, tprop);
    mul_ref(w + 0 * 12, l, w + 2 * 12);
    mk(w + 4 * 12, 1, 1, 0, 33, ONE, t4);
}

static void test_hierarchy_60(void)
{
    float w0[NB * 12], w1[NB * 12], out[NB * 12];
    skel_pose(w0, 0, 0, 0);
    skel_pose(w1, 60, 20, 1);
    InterpBone bones[NB];
    CHECK(interp_skel_prepare(NB, PARENT, w0, w1, bones) == 0);
    /* topological order: every bone after its parent */
    for (int i = 0; i < NB; i++) {
        int b = bones[i].bone;
        CHECK(bones[b].slot == i);
        if (PARENT[b] < NB) CHECK(bones[PARENT[b]].slot < i);
    }
    double worst_open = 0, worst_len = 0, naive_shrink = 0;
    const float elbow_local[3] = {2, 0, 0}, origin[3] = {0, 0, 0};
    for (int k = 1; k < 16; k++) {
        float a = k / 16.0f;
        CHECK(interp_skel_eval(NB, bones, w0, w1, a, out) == 0);
        /* zero joint opening: the forearm's origin is exactly where the upper arm's frame puts the elbow */
        float elbow[3], fore[3], sh[3];
        xform(out + 3 * 12, elbow_local, elbow);
        xform(out + 1 * 12, origin, fore);
        xform(out + 3 * 12, origin, sh);
        double open = dist3(elbow, fore);
        if (open > worst_open) worst_open = open;
        /* zero length contraction: shoulder -> elbow stays 2 * 1.5 (root scale) */
        double len = fabs(dist3(sh, fore) - 3.0);
        if (len > worst_len) worst_len = len;
        /* the whole interpolated pose equals the analytic one (shoulder 60a, elbow 20a, root x a) */
        float ref[NB * 12];
        skel_pose(ref, 60.0 * a, 20.0 * a, 1.0 * a);
        CHECK(max_diff(out, ref, NB * 12) < 8 * EPS);
        /* what naive world-space TRS lerp of the forearm would do (the 13.4 % shrink at a = 0.5) */
        float naive[12], nf[3];
        interp_rigid(w0 + 12, w1 + 12, a, naive);
        xform(naive, origin, nf);
        double shrink = 1.0 - dist3(sh, nf) / 3.0;
        if (shrink > naive_shrink) naive_shrink = shrink;
        /* untouched branches: the static second root and the prop follow bit-exactly / rigidly */
        CHECK(memcmp(out + 4 * 12, w1 + 4 * 12, 48) == 0);
    }
    printf("  hierarchy 60 deg: worst joint opening %.3g, worst length error %.3g (naive world lerp shrinks %.1f %%)\n",
           worst_open, worst_len, naive_shrink * 100.0);
    CHECK(worst_open < 1e-5);  /* stated epsilon: 1e-5 units at bone length 3 */
    CHECK(worst_len < 1e-5);
    CHECK(naive_shrink > 0.10); /* the test does exercise the failure mode it guards */
    /* alpha 0 / 1 reproduce w0 / w1 bit-exactly */
    interp_skel_eval(NB, bones, w0, w1, 0.0f, out);
    CHECK(memcmp(out, w0, sizeof out) == 0);
    interp_skel_eval(NB, bones, w0, w1, 1.0f, out);
    CHECK(memcmp(out, w1, sizeof out) == 0);
    /* whole skeleton bit-identical: SAME */
    CHECK(interp_skel_prepare(NB, PARENT, w1, w1, bones) == INTERP_SAME);
}

static void test_hierarchy_guards(void)
{
    float w0[NB * 12], w1[NB * 12];
    InterpBone bones[NB];
    skel_pose(w0, 0, 0, 0);
    skel_pose(w1, 60, 20, 5); /* root teleports 5 units: the whole skeleton snaps */
    CHECK(interp_skel_prepare(NB, PARENT, w0, w1, bones) & INTERP_CUT_TELEPORT);
    /* a collapsed (scale 0) upper arm, static in both frames, under which the forearm moves: its parent-local
     * transform does not exist */
    skel_pose(w1, 0, 20, 0);
    memset(w0 + 3 * 12, 0, 9 * sizeof(float));
    memset(w1 + 3 * 12, 0, 9 * sizeof(float));
    CHECK(interp_skel_prepare(NB, PARENT, w0, w1, bones) == INTERP_CUT_SINGULAR);
    skel_pose(w0, 0, 0, 0);
    const uint16_t cyc[NB] = {0xFFFF, 3, 0, 1, 0xFFFF}; /* 1 <-> 3 */
    skel_pose(w1, 60, 20, 1);
    CHECK(interp_skel_prepare(NB, cyc, w0, w1, bones) == INTERP_CUT_HIERARCHY);
    const uint16_t self[NB] = {0xFFFF, 1, 0, 0, 0xFFFF};
    CHECK(interp_skel_prepare(NB, self, w0, w1, bones) == INTERP_CUT_HIERARCHY);
}

/* a child-local translation jump under an unchanged root is an animation discontinuity: cut, not 0 -> 5 */
static void test_hierarchy_child_jump(void)
{
    const uint16_t par[2] = {0xFFFF, 0};
    float w0[24], w1[24], out[24];
    InterpBone bones[2];
    mk(w0, 0, 1, 0, 0, ONE, ZERO);
    memcpy(w1, w0, 48);
    mk(w0 + 12, 0, 1, 0, 0, ONE, ZERO);
    mk(w1 + 12, 0, 1, 0, 0, ONE, (const double[]){10, 0, 0});
    InterpResult r = interp_skel_prepare(2, par, w0, w1, bones);
    CHECK(r == INTERP_CUT_TELEPORT);
    /* the guard is in world units: the same 3-unit local step is fine under a unit parent, a cut under a
     * parent scaled 1.5 (4.5 world units) */
    mk(w1 + 12, 0, 1, 0, 0, ONE, (const double[]){3, 0, 0});
    CHECK(interp_skel_prepare(2, par, w0, w1, bones) == 0);
    interp_skel_eval(2, bones, w0, w1, 0.5f, out);
    CHECK_NEAR(out[12 + 3], 1.5, EPS);
    const double s15[3] = {1.5, 1.5, 1.5};
    mk(w0, 0, 1, 0, 0, s15, ZERO);
    memcpy(w1, w0, 48);
    mk(w0 + 12, 0, 1, 0, 0, s15, ZERO);
    mk(w1 + 12, 0, 1, 0, 0, s15, (const double[]){4.5, 0, 0});
    CHECK(interp_skel_prepare(2, par, w0, w1, bones) == INTERP_CUT_TELEPORT);
}

/* known limitation: Maya segment-scale-compensation under a NON-uniformly scaled parent gives a sheared
 * parent-local transform, which is a cut (the skeleton snaps), not interpolated */
static void test_hierarchy_ssc_limitation(void)
{
    const uint16_t par[2] = {0xFFFF, 0};
    float w0[24], w1[24], l[12];
    InterpBone bones[2];
    const double sp[3] = {2, 1, 1}, inv[3] = {0.5, 1, 1};
    mk(w0, 0, 1, 0, 0, sp, ZERO);
    memcpy(w1, w0, 48);
    /* SSC: W[child] = W[parent] * S_parent^-1 * L_child, with L_child rotating 30 -> 40 degrees about z */
    float comp[12];
    mk(comp, 0, 0, 1, 0, inv, ZERO);
    mk(l, 0, 0, 1, 30, ONE, (const double[]){1, 0, 0});
    interp_mtx34_mul(comp, l, l);
    interp_mtx34_mul(w0, l, w0 + 12);
    mk(l, 0, 0, 1, 40, ONE, (const double[]){1, 0, 0});
    interp_mtx34_mul(comp, l, l);
    interp_mtx34_mul(w1, l, w1 + 12);
    CHECK(interp_skel_prepare(2, par, w0, w1, bones) == INTERP_CUT_SHEAR);
}

/* known limitation: H3D scale mode 2 (Softimage, func_00677B90) under a NON-uniformly scaled parent is not
 * exact either. It composes the unscaled world Wu[c] = Wu[p] * [R_c | diag(S_p) T_c], accumulates
 * S[c] = S[p] * s_c componentwise and applies W = Wu * diag(S) last, so W[p]^-1 W[c] = diag(1 / S_p) R_c
 * diag(S_p) diag(s_c): sheared whenever S_p is non-uniform and R_c is not axis-aligned. Mode 0 (Standard,
 * W[c] = W[p] * L_c) of the same pose interpolates. */
static void test_hierarchy_softimage_limitation(void)
{
    const uint16_t par[2] = {0xFFFF, 0};
    const double sp[3] = {2, 1, 1}, tc[3] = {1, 0.5, 0}, tcs[3] = {2 * 1, 1 * 0.5, 0}; /* diag(S_p) T_c */
    float w0[24], w1[24], l[12];
    InterpBone bones[2];
    mk(w0, 0, 0, 1, 0, sp, ZERO); /* root: Wu = I, S = (2, 1, 1) */
    memcpy(w1, w0, 48);
    /* mode 2, child rotating 40 -> 45 degrees about z with s_c = 1: W[c] = [Rz * diag(S_p) | diag(S_p) T_c] */
    mk(w0 + 12, 0, 0, 1, 40, sp, tcs);
    mk(w1 + 12, 0, 0, 1, 45, sp, tcs);
    CHECK(interp_skel_prepare(2, par, w0, w1, bones) == INTERP_CUT_SHEAR);
    /* the control, mode 0: W[c] = W[p] * [Rz | T_c] */
    mk(l, 0, 0, 1, 40, ONE, tc);
    interp_mtx34_mul(w0, l, w0 + 12);
    mk(l, 0, 0, 1, 45, ONE, tc);
    interp_mtx34_mul(w1, l, w1 + 12);
    CHECK(interp_skel_prepare(2, par, w0, w1, bones) == 0);
}

/* non-finite bones: never SAME, never success */
static void test_hierarchy_nonfinite(void)
{
    float w0[NB * 12], w1[NB * 12];
    InterpBone bones[NB];
    skel_pose(w0, 0, 0, 0);
    memcpy(w1, w0, sizeof w1);
    w0[3 * 12 + 7] = w1[3 * 12 + 7] = NAN; /* identical NaN in both frames */
    CHECK(interp_skel_prepare(NB, PARENT, w0, w1, bones) == INTERP_CUT_NONFINITE);
}

/* ---- camera & cut latches ---- */

static void test_view_and_cuts(void)
{
    float v0[12], v1[12], o[12];
    /* a 30 degree orbit at radius 6 (eye chord 3.11 < 3.5) */
    look_at(v0, 0, 2, 6);
    look_at(v1, 6 * sin(30 * DEG), 2, 6 * cos(30 * DEG));
    CHECK(interp_view_cut(v0, v1, NULL, NULL, 0) == 0);
    CHECK(interp_view(v0, v1, 0.5f, o) == 0);
    /* rotation halfway, eye on the lerped chord (spec: LERP E), t = -R E */
    float ref[12];
    look_at(ref, 6 * sin(15 * DEG), 2, 6 * cos(15 * DEG));
    CHECK(rot_angle(o, v0) > 14.9 && rot_angle(o, v1) > 14.9 && rot_angle(o, v0) < 15.1);
    float e[3] = {0, 0, 0};
    for (int c = 0; c < 3; c++) e[c] = -(o[c] * o[3] + o[4 + c] * o[7] + o[8 + c] * o[11]);
    CHECK_NEAR(e[0], 0.5 * 6 * sin(30 * DEG), EPS);
    CHECK_NEAR(e[1], 2.0, EPS);
    CHECK_NEAR(e[2], 0.5 * (6 + 6 * cos(30 * DEG)), EPS);
    /* endpoints */
    CHECK(interp_view(v0, v1, 0.0f, o) == 0 && memcmp(o, v0, sizeof o) == 0);
    CHECK(interp_view(v0, v1, 1.0f, o) == 0 && memcmp(o, v1, sizeof o) == 0);
    CHECK(interp_view(v1, v1, 0.5f, o) == INTERP_SAME && memcmp(o, v1, sizeof o) == 0);

    /* geometric latches */
    look_at(v1, 6 * sin(36 * DEG), 2, 6 * cos(36 * DEG)); /* eye chord 3.71 > 3.5 */
    CHECK(interp_view_cut(v0, v1, NULL, NULL, 0) & INTERP_CUT_TELEPORT);
    CHECK(interp_view(v0, v1, 0.5f, o) & INTERP_CUT_TELEPORT);
    CHECK(memcmp(o, v1, sizeof o) == 0);
    float r1[12], r2[12]; /* turn in place: 30 degrees passes, 40 (dot 0.766 < 0.82) is a cut */
    mk(r1, 0, 1, 0, 30, ONE, ZERO);
    mk(r2, 0, 1, 0, 40, ONE, ZERO);
    float id[12];
    mk(id, 0, 1, 0, 0, ONE, ZERO);
    CHECK(interp_view_cut(id, r1, NULL, NULL, 0) == 0);
    CHECK(interp_view_cut(id, r2, NULL, NULL, 0) == INTERP_CUT_TURN);
    /* caller latches: pending cut and non-consecutive submissions */
    CHECK(interp_view_cut(id, r1, NULL, NULL, INTERP_CUT_PENDING) == INTERP_CUT_PENDING);
    CHECK(interp_view_cut(id, r1, NULL, NULL, INTERP_CUT_NONCONSEC) == INTERP_CUT_NONCONSEC);
    CHECK(interp_view_cut(id, id, NULL, NULL, INTERP_CUT_PENDING) == INTERP_CUT_PENDING);
    /* projection: 3DS-rotated perspective (focal on the xy off-diagonal), ortho, focal jumps */
    const float persp[16] = {0, 1.2f, 0, 0, -2.0f, 0, 0, 0, 0, 0, -1.0f, -0.2f, 0, 0, -1.0f, 0};
    float p2[16], ortho[16] = {0, 0.01f, 0, 0, -0.02f, 0, 0, 0, 0, 0, -0.01f, -1, 0, 0, 0, 1};
    CHECK(interp_view_cut(id, r1, persp, persp, 0) == 0);
    CHECK(interp_view_cut(id, r1, persp, ortho, 0) == INTERP_CUT_PROJ);
    /* the type flip alone: an ortho with the perspective's xy focal entries */
    memcpy(p2, persp, sizeof p2);
    p2[14] = 0; p2[15] = 1;
    CHECK(interp_view_cut(id, r1, persp, p2, 0) == INTERP_CUT_PROJ);
    CHECK(interp_view_cut(id, r1, p2, persp, 0) == INTERP_CUT_PROJ);
    CHECK(interp_view_cut(id, r1, p2, p2, 0) == 0);
    memcpy(p2, persp, sizeof p2);
    p2[1] *= 1.2f; p2[4] *= 1.2f; /* 20 % zoom: interpolate */
    CHECK(interp_view_cut(id, r1, persp, p2, 0) == 0);
    p2[1] = persp[1] * 1.3f; p2[4] = persp[4] * 1.3f; /* 30 %: cut */
    CHECK(interp_view_cut(id, r1, persp, p2, 0) == INTERP_CUT_PROJ);
    /* each focal axis on its own (row 0's xy, then row 1's xy) */
    memcpy(p2, persp, sizeof p2);
    p2[1] = persp[1] * 1.3f;
    CHECK(interp_view_cut(id, r1, persp, p2, 0) == INTERP_CUT_PROJ);
    memcpy(p2, persp, sizeof p2);
    p2[4] = persp[4] * 1.3f;
    CHECK(interp_view_cut(id, r1, persp, p2, 0) == INTERP_CUT_PROJ);
    /* non-finite projection, even in an element the focal / persp tests do not read */
    memcpy(p2, persp, sizeof p2);
    p2[10] = NAN;
    CHECK(interp_view_cut(id, r1, persp, p2, 0) == INTERP_CUT_NONFINITE);
    CHECK(interp_view_cut(id, r1, p2, persp, INTERP_CUT_PENDING) == (INTERP_CUT_NONFINITE | INTERP_CUT_PENDING));
    /* non-orthonormal view: no clean rotation, snap */
    float bad[12];
    memcpy(bad, r1, sizeof bad);
    bad[0] *= 1.1f;
    CHECK(interp_view(id, bad, 0.5f, o) == INTERP_CUT_SHEAR && memcmp(o, bad, sizeof o) == 0);
    /* the bit-identity fast path precedes the shape guards (spec 6.2.1): a bit-identical non-orthonormal pair
     * is SAME (output curr, as a cut would be); interp_view_cut has no SAME path and reports the shear */
    CHECK(interp_view(bad, bad, 0.5f, o) == INTERP_SAME && memcmp(o, bad, sizeof o) == 0);
    CHECK(interp_view_cut(bad, bad, NULL, NULL, 0) == INTERP_CUT_SHEAR);
    /* non-finite views: never SAME, never success, out = curr */
    memcpy(bad, id, sizeof bad);
    bad[7] = NAN;
    CHECK(interp_view(bad, bad, 0.5f, o) == INTERP_CUT_NONFINITE);
    CHECK(interp_view(id, bad, 0.0f, o) == INTERP_CUT_NONFINITE && memcmp(o, bad, sizeof o) == 0);
    CHECK(interp_view_cut(bad, id, NULL, NULL, 0) == INTERP_CUT_NONFINITE);
    /* a mirrored view is not a rotation either */
    memcpy(bad, id, sizeof bad);
    bad[0] = -1;
    CHECK(interp_view_cut(id, bad, NULL, NULL, 0) & INTERP_CUT_SHEAR);
}

/* ---- world-recovered lights ---- */

static void test_light_orbit(void)
{
    /* stationary world point light; camera orbits 30 degrees around the target */
    const float pw[3] = {1.0f, 2.0f, 0.5f};
    float v0[12], v1[12], va[12], pv0[3], pv1[3], o[3], want[3];
    look_at(v0, 0, 2, 6);
    look_at(v1, 6 * sin(30 * DEG), 2, 6 * cos(30 * DEG));
    xform(v0, pw, pv0);
    xform(v1, pw, pv1);
    double worst = 0, naive_worst = 0;
    for (int k = 1; k < 16; k++) {
        float a = k / 16.0f;
        CHECK(interp_view(v0, v1, a, va) == 0);
        CHECK(interp_light_pos(v0, pv0, v1, pv1, va, a, o) == 0); /* no snap */
        xform(va, pw, want); /* where the light is seen from the interpolated camera */
        double d = dist3(o, want);
        if (d > worst) worst = d;
        float naive[3] = {pv0[0] + (pv1[0] - pv0[0]) * a, pv0[1] + (pv1[1] - pv0[1]) * a, pv0[2] + (pv1[2] - pv0[2]) * a};
        d = dist3(naive, want);
        if (d > naive_worst) naive_worst = d;
    }
    printf("  orbit 30 deg point light: worst drift %.3g (naive view-space lerp %.3g)\n", worst, naive_worst);
    CHECK(worst < 1e-5);
    CHECK(naive_worst > 0.05);

    /* pure turn about the eye: the light's view-space position follows the ARC (|p_v| constant) */
    float r0[12], r1[12];
    mk(r0, 0, 1, 0, 0, ONE, ZERO);
    mk(r1, 0, 1, 0, 30, ONE, ZERO);
    const float pl[3] = {0, 0, -5};
    xform(r0, pl, pv0);
    xform(r1, pl, pv1);
    double chord = 0;
    for (int k = 1; k < 16; k++) {
        float a = k / 16.0f;
        interp_view(r0, r1, a, va);
        CHECK(interp_light_pos(r0, pv0, r1, pv1, va, a, o) == 0);
        double rad = sqrt((double)o[0] * o[0] + (double)o[1] * o[1] + (double)o[2] * o[2]);
        if (fabs(rad - 5.0) > chord) chord = fabs(rad - 5.0);
    }
    CHECK(chord < 1e-5);

    /* endpoints bit-exact */
    interp_view(v0, v1, 0.0f, va);
    CHECK(interp_light_pos(v0, pv0, v1, pv1, va, 0.0f, o) == 0 && memcmp(o, pv0, sizeof o) == 0);
    interp_view(v0, v1, 1.0f, va);
    CHECK(interp_light_pos(v0, pv0, v1, pv1, va, 1.0f, o) == 0 && memcmp(o, pv1, sizeof o) == 0);
    CHECK(interp_light_pos(v1, pv1, v1, pv1, v1, 0.5f, o) == INTERP_SAME && memcmp(o, pv1, sizeof o) == 0);
    /* a non-orthonormal producing view cannot be inverted as V^-1 = [R^T | -R^T t]: snap */
    float bad[12];
    memcpy(bad, v1, sizeof bad);
    bad[5] *= 2;
    CHECK(interp_light_pos(v0, pv0, bad, pv1, v1, 0.5f, o) == INTERP_CUT_SHEAR && memcmp(o, pv1, sizeof o) == 0);

    /* a MOVING world light under the orbit: world position lerps (not frozen at either end) */
    const float q0[3] = {1.0f, 2.0f, 0.5f}, q1[3] = {-1.0f, 1.0f, 2.5f};
    xform(v0, q0, pv0);
    xform(v1, q1, pv1);
    for (int k = 1; k < 8; k++) {
        float a = k / 8.0f, qa[3] = {q0[0] + (q1[0] - q0[0]) * a, q0[1] + (q1[1] - q0[1]) * a, q0[2] + (q1[2] - q0[2]) * a};
        interp_view(v0, v1, a, va);
        CHECK(interp_light_pos(v0, pv0, v1, pv1, va, a, o) == 0);
        xform(va, qa, want);
        CHECK(dist3(o, want) < 4 * EPS);
    }
}

/* the replay view differs from the (identical) producing views: still taken through world space */
static void test_light_replay_view(void)
{
    float id[12], va[12], o[3];
    mk(id, 0, 1, 0, 0, ONE, ZERO);
    mk(va, 0, 1, 0, 0, ONE, (const double[]){2, 0, 0}); /* replay view translated +2 on x */
    const float p[3] = {1, 0, 0};
    CHECK(interp_light_pos(id, p, id, p, va, 0.5f, o) == 0);
    CHECK_NEAR(o[0], 3.0, EPS);
    CHECK(interp_light_pos(id, p, id, p, va, 0.0f, o) == 0 && o[0] == 3.0f); /* endpoints too */
    CHECK(interp_light_pos(id, p, id, p, va, 1.0f, o) == 0 && o[0] == 3.0f);
    CHECK(interp_light_pos(id, p, id, p, id, 0.5f, o) == INTERP_SAME && memcmp(o, p, sizeof o) == 0);
    /* direction under a rotated replay view: d_v = -R_a d_w with d_w = -d */
    float rv[12], want[3];
    mk(rv, 0, 1, 0, 90, ONE, ZERO);
    const float d[3] = {1, 0, 0}, dw[3] = {-1, 0, 0};
    CHECK(interp_light_dir(id, d, id, d, rv, 0.5f, o) == 0);
    for (int i = 0; i < 3; i++) want[i] = -(rv[i * 4] * dw[0] + rv[i * 4 + 1] * dw[1] + rv[i * 4 + 2] * dw[2]);
    CHECK(dist3(o, want) < EPS);
    CHECK(interp_light_dir(id, d, id, d, rv, 1.0f, o) == 0 && dist3(o, want) < EPS);
    CHECK(interp_light_dir(id, d, id, d, id, 0.5f, o) == INTERP_SAME && memcmp(o, d, sizeof o) == 0);
    /* alpha 0 / 1 under a replay view that is not the producing one: the recovered endpoint itself, not a
     * magnitude lerp (1e8 + (1 - 1e8) * 1 is 0 in single precision) */
    float rz[12];
    mk(rz, 0, 0, 1, 90, ONE, ZERO);
    const float big[3] = {1e8f, 0, 0};
    CHECK(interp_light_dir(id, big, id, d, rz, 1.0f, o) == 0);
    CHECK_NEAR(o[0], 0.0, EPS);
    CHECK_NEAR(o[1], 1.0, EPS);
    CHECK_NEAR(o[2], 0.0, EPS);
    CHECK(interp_light_dir(id, d, id, big, rz, 0.0f, o) == 0);
    CHECK_NEAR(o[1], 1.0, EPS);
    CHECK(interp_light_dir(id, big, id, d, rz, 0.0f, o) == 0);
    CHECK_NEAR(o[1] / 1e8, 1.0, 1e-6);
}

/* the light jump guard (SPEC 6.2.5, Wave 2E decision E6): a point light whose WORLD position moved more than
 * INTERP_RIGID_MAX_DIST between the ticks is a cut (INTERP_CUT_TELEPORT, out = curr) at every alpha, whatever the views
 * do; a camera move alone (the light still in world space) is no jump. Directions are bounded: no distance guard */
static void test_light_pos_jump_guard(void)
{
    float v0[12], v1[12], va[12], pv0[3], pv1[3], o[3];
    look_at(v0, 0, 2, 6);
    look_at(v1, 1, 2, 6);
    const float w0[3] = {1, 0, 0}, w10[3] = {11, 0, 0}, w39[3] = {1, 3.9f, 0}, w41[3] = {1, 4.1f, 0};
    xform(v0, w0, pv0);
    xform(v1, w10, pv1);
    for (int k = 0; k < 3; k++) {
        float a = 0.5f * (float)k;
        interp_view(v0, v1, a, va);
        CHECK(interp_light_pos(v0, pv0, v1, pv1, va, a, o) == INTERP_CUT_TELEPORT && memcmp(o, pv1, sizeof o) == 0);
    }
    interp_view(v0, v1, 0.5f, va);
    xform(v1, w39, pv1); /* 3.9 units: interpolated */
    CHECK(interp_light_pos(v0, pv0, v1, pv1, va, 0.5f, o) == 0);
    xform(v1, w41, pv1); /* 4.1 units: cut */
    CHECK(interp_light_pos(v0, pv0, v1, pv1, va, 0.5f, o) == INTERP_CUT_TELEPORT && memcmp(o, pv1, sizeof o) == 0);
    /* a still camera too */
    float q0[3], q1[3];
    xform(v0, w0, q0);
    xform(v0, w10, q1);
    CHECK(interp_light_pos(v0, q0, v0, q1, v0, 0.5f, o) == INTERP_CUT_TELEPORT && memcmp(o, q1, sizeof o) == 0);
    /* the camera 10 units away, the light still in world space: the view-space values differ a lot, no jump */
    float vf[12];
    look_at(vf, 10, 2, 6);
    xform(v0, w0, q0);
    xform(vf, w0, q1);
    CHECK(interp_light_pos(v0, q0, vf, q1, vf, 0.5f, o) == 0);
    /* the world-hold fallback (curr at both ends) is never cut by it */
    xform(v1, w10, pv1);
    CHECK(interp_light_pos(v1, pv1, v1, pv1, va, 0.5f, o) == 0);
    /* directions: a long and a short vector interpolate */
    const float d0[3] = {10, 0, 0}, d1[3] = {0, 0.1f, 0};
    CHECK(interp_light_dir(v0, d0, v0, d1, v0, 0.5f, o) == 0);
}

/* E = -R^T t, the eye of a view (the EFT scope's eye source, Wave 2E) */
static void test_view_eye(void)
{
    float v[12], e[3];
    look_at(v, 3, 2, -6);
    interp_view_eye(v, e);
    const float want[3] = {3, 2, -6};
    CHECK(dist3(e, want) < 4 * EPS);
    float id[12];
    mk(id, 0, 1, 0, 0, ONE, (const double[]){-1, -2, -3});
    interp_view_eye(id, e);
    CHECK(e[0] == 1.0f && e[1] == 2.0f && e[2] == 3.0f);
    /* interp_view_motion: the quantities the TELEPORT / TURN guards threshold (telemetry, E11) */
    float a[12], b[12], de, dth;
    look_at(a, 0, 2, 6);
    look_at(b, 6 * sin(30 * DEG), 2, 6 * cos(30 * DEG));
    interp_view_motion(a, b, &de, &dth);
    double e0[3] = {0, 2, 6}, e1[3] = {6 * sin(30 * DEG), 2, 6 * cos(30 * DEG)}, n0 = 0, n1 = 0, dd = 0, dot = 0;
    for (int i = 0; i < 3; i++) { n0 += e0[i] * e0[i]; n1 += e1[i] * e1[i]; dd += (e1[i] - e0[i]) * (e1[i] - e0[i]); dot += e0[i] * e1[i]; }
    CHECK_NEAR(de, sqrt(dd), 1e-5);
    CHECK_NEAR(dth, acos(dot / sqrt(n0 * n1)) / DEG, 1e-3);
    interp_view_motion(a, a, &de, &dth);
    CHECK(de == 0.0f && dth == 0.0f);
    memcpy(b, a, sizeof b);
    b[3] = NAN;
    interp_view_motion(a, b, &de, &dth);
    CHECK(de != de && dth != dth);
}

/* non-finite light data: INTERP_CUT_NONFINITE with out = curr; overflow-safe norms */
static void test_light_nonfinite(void)
{
    float id[12], bad[12], o[3];
    mk(id, 0, 1, 0, 0, ONE, ZERO);
    const float p0[3] = {1, 0, 0}, p1[3] = {1, 1, 0}, pn[3] = {NAN, 0, 0};
    memcpy(bad, id, sizeof bad);
    bad[3] = NAN; /* NaN in the replay view's translation */
    CHECK(interp_light_pos(id, p0, id, p1, bad, 0.5f, o) == INTERP_CUT_NONFINITE && memcmp(o, p1, sizeof o) == 0);
    CHECK(interp_light_dir(id, p0, id, p1, bad, 0.5f, o) == INTERP_CUT_NONFINITE);
    CHECK(interp_light_pos(bad, p0, id, p1, id, 0.5f, o) == INTERP_CUT_NONFINITE);
    CHECK(interp_light_pos(id, pn, id, pn, id, 0.5f, o) == INTERP_CUT_NONFINITE); /* identical NaN: not SAME */
    CHECK(interp_light_pos(id, p0, id, pn, id, 0.0f, o) == INTERP_CUT_NONFINITE);
    /* huge positions whose world-space difference overflows */
    const float h0[3] = {3e38f, 0, 0}, h1[3] = {-3e38f, 0, 0};
    CHECK(interp_light_pos(id, h0, id, h1, id, 0.5f, o) == INTERP_CUT_NONFINITE);
    CHECK(interp_light_pos(id, h0, id, h1, id, 0.0f, o) == INTERP_CUT_NONFINITE);
    /* out of range (> 1e12): cut at every alpha, never an overflow-dependent result */
    const float d0[3] = {1e20f, 0, 0}, d1[3] = {0, 0, 1e20f};
    const float g0[3] = {3e38f, 3e38f, 0}, g1[3] = {1, 0, 0};
    for (int k = 0; k < 3; k++) {
        float a = 0.5f * (float)k;
        CHECK(interp_light_dir(id, d0, id, d1, id, a, o) == INTERP_CUT_NONFINITE);
        CHECK(interp_light_dir(id, g0, id, g1, id, a, o) == INTERP_CUT_NONFINITE);
    }
    /* a large in-range direction still interpolates with a finite result */
    const float e0[3] = {1e9f, 0, 0}, e1[3] = {0, 0, 1e9f};
    CHECK(interp_light_dir(id, e0, id, e1, id, 0.5f, o) == 0);
    CHECK(isfinite(o[0]) && isfinite(o[1]) && isfinite(o[2]));
    CHECK_NEAR(o[0] / 1e9, sqrt(0.5), 1e-5);
    CHECK_NEAR(o[2] / 1e9, sqrt(0.5), 1e-5);
}

/* final verification: overflow in an intermediate (decompose scale, focal norm, camera eye) is out of range */
static void test_out_of_range(void)
{
    float id[12], m[12], o[12];
    InterpTRS t;
    mk(id, 0, 1, 0, 0, ONE, ZERO);
    memcpy(m, id, sizeof m);
    m[0] = 3e38f; m[4] = 3e38f; /* a finite matrix whose column norm overflows */
    CHECK(interp_trs_decompose(m, &t) == INTERP_CUT_NONFINITE);
    float p0[16] = {0}, p1[16] = {0};
    p0[0] = p0[1] = 2.42e38f; p1[0] = p1[1] = 3.2e38f; p0[5] = p1[5] = 1; p0[10] = p1[10] = -1; p0[14] = p1[14] = -1;
    CHECK(interp_view_cut(id, id, p0, p1, 0) & INTERP_CUT_NONFINITE);
    float far[12];
    memcpy(far, id, sizeof far);
    far[3] = far[7] = 2.6e38f; /* a camera at an out-of-range eye */
    for (int k = 0; k < 3; k++)
        CHECK(interp_view(far, far, 0.5f * (float)k, o) == INTERP_CUT_NONFINITE);
}

static void test_light_dir(void)
{
    /* stationary world direction (and spot direction): d_v = -R d_w at every interpolated view */
    const float dw[3] = {0.48f, -0.6f, 0.64f};
    float v0[12], v1[12], va[12], dv0[3], dv1[3], o[3];
    look_at(v0, 0, 2, 6);
    look_at(v1, 6 * sin(30 * DEG), 2, 6 * cos(30 * DEG));
    for (int i = 0; i < 3; i++) {
        dv0[i] = -(v0[i * 4] * dw[0] + v0[i * 4 + 1] * dw[1] + v0[i * 4 + 2] * dw[2]);
        dv1[i] = -(v1[i * 4] * dw[0] + v1[i * 4 + 1] * dw[1] + v1[i * 4 + 2] * dw[2]);
    }
    for (int k = 1; k < 8; k++) {
        float a = k / 8.0f, want[3];
        interp_view(v0, v1, a, va);
        CHECK(interp_light_dir(v0, dv0, v1, dv1, va, a, o) == 0);
        for (int i = 0; i < 3; i++) want[i] = -(va[i * 4] * dw[0] + va[i * 4 + 1] * dw[1] + va[i * 4 + 2] * dw[2]);
        CHECK(dist3(o, want) < EPS);
    }
    /* a direction turning 90 degrees under a fixed camera slerps (unit length kept) */
    float id[12], d0[3] = {1, 0, 0}, d1[3] = {0, 0, 1};
    mk(id, 0, 1, 0, 0, ONE, ZERO);
    CHECK(interp_light_dir(id, d0, id, d1, id, 0.5f, o) == 0);
    CHECK_NEAR(o[0], sqrt(0.5), EPS);
    CHECK_NEAR(o[2], sqrt(0.5), EPS);
    /* off the midpoint (where nlerp and slerp agree by symmetry): constant angular velocity, the angle
     * from d0 is 90 a degrees (nlerp gives 18.4 at a = 0.25) */
    for (int k = 1; k < 4; k += 2) {
        float a = k / 4.0f;
        CHECK(interp_light_dir(id, d0, id, d1, id, a, o) == 0);
        CHECK_NEAR(o[0], cos(90.0 * a * DEG), EPS);
        CHECK_NEAR(o[1], 0.0, EPS);
        CHECK_NEAR(o[2], sin(90.0 * a * DEG), EPS);
    }
    /* the magnitude lerps while the direction slerps: |d| 1 -> 3 is 2 at a = 0.5 */
    const float d3[3] = {0, 0, 3};
    CHECK(interp_light_dir(id, d0, id, d3, id, 0.5f, o) == 0);
    CHECK_NEAR(o[0], 2.0 * sqrt(0.5), 2 * EPS);
    CHECK_NEAR(o[2], 2.0 * sqrt(0.5), 2 * EPS);
    CHECK(interp_light_dir(id, d0, id, d3, id, 0.25f, o) == 0);
    CHECK_NEAR(sqrt((double)o[0] * o[0] + (double)o[1] * o[1] + (double)o[2] * o[2]), 1.5, 2 * EPS);
    /* antipodal guard: a direction flipping (dot < -0.999) has no shortest arc -> snap to curr */
    float n0[3] = {-1, 0, 0}, n1[3] = {0.9999f, 0.01f, 0};
    CHECK(interp_light_dir(id, d0, id, n0, id, 0.5f, o) == INTERP_CUT_ANTIPODAL && memcmp(o, n0, sizeof o) == 0);
    float m0[3] = {-n1[0], -n1[1], -n1[2]};
    CHECK(interp_light_dir(id, m0, id, n1, id, 0.5f, o) == INTERP_CUT_ANTIPODAL);
    float side[3] = {-0.99f, 0.141f, 0}; /* dot -0.99 > -0.999: still interpolates */
    CHECK(interp_light_dir(id, d0, id, side, id, 0.5f, o) == 0);
    /* the classification does not depend on alpha: antipodal and zero-length pairs cut at 0 and 1 too */
    const float a[3] = {0.0f, 1.0f, 0.5f};
    float zero[3] = {0, 0, 0};
    for (int k = 0; k < 3; k++) {
        CHECK(interp_light_dir(id, d0, id, n0, id, a[k], o) == INTERP_CUT_ANTIPODAL && memcmp(o, n0, sizeof o) == 0);
        CHECK(interp_light_dir(id, zero, id, d1, id, a[k], o) == INTERP_CUT_DEGENERATE && memcmp(o, d1, sizeof o) == 0);
    }
    /* endpoints */
    CHECK(interp_light_dir(id, d0, id, d1, id, 0.0f, o) == 0 && memcmp(o, d0, sizeof o) == 0);
    CHECK(interp_light_dir(id, d0, id, d1, id, 1.0f, o) == 0 && memcmp(o, d1, sizeof o) == 0);
}

/* ---- UV wrap ---- */

static void test_uv_wrap(void)
{
    float a[12] = {1, 0, 0, 0.9f, 0, 1, 0, 0.25f, 0, 0, 1, 0}, b[12], o[12];
    memcpy(b, a, sizeof b);
    b[3] = 0.1f; /* scrolled +0.2 across the wrap (0.9 -> 1.1 == 0.1) */
    CHECK(interp_texmtx(a, b, INTERP_WRAP_REPEAT, INTERP_WRAP_REPEAT, 0.5f, o) == 0);
    CHECK_NEAR(o[3], 1.0, 1e-6); /* not 0.5: the short way round */
    CHECK_NEAR(o[7], 0.25, 0);
    CHECK(interp_texmtx(a, b, INTERP_WRAP_REPEAT, INTERP_WRAP_REPEAT, 0.25f, o) == 0);
    CHECK_NEAR(o[3], 0.95, 1e-6);
    /* alpha 1 is curr exactly (not prev + the wrapped delta) */
    CHECK(interp_texmtx(a, b, INTERP_WRAP_REPEAT, INTERP_WRAP_REPEAT, 1.0f, o) == 0 && memcmp(o, b, sizeof o) == 0);
    CHECK(interp_texmtx(a, b, INTERP_WRAP_REPEAT, INTERP_WRAP_REPEAT, 0.0f, o) == 0 && memcmp(o, a, sizeof o) == 0);
    /* backwards across the wrap too, and a large step (3.95 ~ -0.05) */
    b[3] = 4.85f;
    CHECK(interp_texmtx(a, b, INTERP_WRAP_REPEAT, 0, 0.5f, o) == 0);
    CHECK_NEAR(o[3], 0.875, 1e-5);
    /* clamp (0), border (1) or mirrored repeat (3) on the changed axis: snap */
    for (int w = 0; w < 4; w++) {
        if (w == INTERP_WRAP_REPEAT) continue;
        CHECK(interp_texmtx(a, b, w, INTERP_WRAP_REPEAT, 0.5f, o) == INTERP_CUT_UV_WRAP && memcmp(o, b, sizeof o) == 0);
    }
    /* non-repeat t is fine while t's translation does not move; a t change needs Repeat on t */
    memcpy(b, a, sizeof b);
    b[0] = 2; /* scale only: plain lerp on any wrap mode */
    CHECK(interp_texmtx(a, b, 0, 0, 0.5f, o) == 0);
    CHECK_NEAR(o[0], 1.5, 0);
    b[7] = 0.75f;
    CHECK(interp_texmtx(a, b, INTERP_WRAP_REPEAT, 0, 0.5f, o) == INTERP_CUT_UV_WRAP);
    CHECK(interp_texmtx(a, b, 0, INTERP_WRAP_REPEAT, 0.5f, o) == 0);
    CHECK_NEAR(o[7], 0.0, 0); /* a delta of exactly half a period is a tie: roundf(0.5) = 1 takes -0.5 */
    CHECK(interp_texmtx(a, a, 0, 0, 0.5f, o) == INTERP_SAME);
    /* the negative tie: a delta of -0.5 rounds away from zero to -1, so d = +0.5 (0.75 -> 1.0), unlike
     * floorf(d + 0.5f), which would keep -0.5 (0.75 -> 0.5) */
    memcpy(b, a, sizeof b);
    a[3] = 0.75f; b[3] = 0.25f;
    CHECK(interp_texmtx(a, b, INTERP_WRAP_REPEAT, 0, 0.5f, o) == 0);
    CHECK_NEAR(o[3], 1.0, 0);
    /* the wrap matches roundf on both signs, ties, just-below-ties and large deltas */
    const float pairs[][2] = {{0, 0.5f}, {0.5f, 0}, {0, 1.5f}, {1.5f, 0}, {0, 2.5f}, {2.5f, 0}, {0, 0.49999997f},
                              {0.49999997f, 0}, {0, 0.50000006f}, {0.50000006f, 0}, {0.3f, 0}, {0, 0.3f},
                              {0, 8388608.5f}, {0, -8388609.0f}, {1e7f, -0.5f}, {-3.25f, 1.75f}};
    for (unsigned k = 0; k < sizeof pairs / sizeof pairs[0]; k++) {
        a[3] = pairs[k][0]; b[3] = pairs[k][1];
        float d = b[3] - a[3];
        float want = a[3] + (d - roundf(d)) * 0.25f;
        CHECK(interp_texmtx(a, b, INTERP_WRAP_REPEAT, 0, 0.25f, o) == 0);
        CHECK(memcmp(&o[3], &want, sizeof want) == 0);
    }
    /* non-finite: never SAME, never success */
    memcpy(b, a, sizeof b);
    b[5] = INFINITY;
    CHECK(interp_texmtx(b, b, 0, 0, 0.5f, o) == INTERP_CUT_NONFINITE);
    CHECK(interp_texmtx(a, b, 0, 0, 0.0f, o) == INTERP_CUT_NONFINITE && memcmp(o, b, sizeof o) == 0);
    /* a finite pair whose (wrapped) delta overflows cuts at every alpha */
    memcpy(b, a, sizeof b);
    a[0] = 3e38f; b[0] = -3e38f;
    CHECK(interp_texmtx(a, b, 0, 0, 0.0f, o) == INTERP_CUT_NONFINITE);
    CHECK(interp_texmtx(a, b, 0, 0, 0.5f, o) == INTERP_CUT_NONFINITE);
    /* in-range endpoints (9e11) whose delta (1.8e12) leaves the range: the delta guard, not the input check,
     * cuts at every alpha */
    a[0] = -9e11f; b[0] = 9e11f;
    for (int k = 0; k < 3; k++)
        CHECK(interp_texmtx(a, b, 0, 0, 0.5f * (float)k, o) == INTERP_CUT_NONFINITE && memcmp(o, b, sizeof o) == 0);
}

/* rigid / TRS non-finite and alpha-independence */
static void test_nonfinite_rigid(void)
{
    float m[12], o[12];
    mk(m, 0, 1, 0, 0, ONE, ZERO);
    m[5] = NAN;
    InterpTRS t;
    CHECK(interp_trs_decompose(m, &t) == INTERP_CUT_NONFINITE);
    CHECK(interp_rigid(m, m, 0.5f, o) == INTERP_CUT_NONFINITE); /* identical NaN: not SAME */
    CHECK(memcmp(o, m, sizeof o) == 0);                          /* out is curr verbatim (invalid) */
    float g[12];
    mk(g, 0, 1, 0, 0, ONE, ZERO);
    CHECK(interp_rigid(g, m, 0.0f, o) == INTERP_CUT_NONFINITE);
    CHECK(interp_rigid(g, m, 1.0f, o) == INTERP_CUT_NONFINITE);
}

/* every cut is classified the same at alpha 0, 0.5 and 1 */
static void test_cut_alpha_independent(void)
{
    const float al[3] = {0.0f, 0.5f, 1.0f};
    float m0[12], m1[12], o[12];
    mk(m0, 0, 1, 0, 0, ONE, ZERO);
    mk(m1, 0, 1, 0, 10, ONE, (const double[]){4.5, 0, 0});
    for (int k = 0; k < 3; k++) CHECK(interp_rigid(m0, m1, al[k], o) == INTERP_CUT_TELEPORT);
    float v1[12];
    mk(v1, 0, 1, 0, 40, ONE, ZERO);
    for (int k = 0; k < 3; k++) CHECK(interp_view(m0, v1, al[k], o) == INTERP_CUT_TURN);
    float t0[12] = {1, 0, 0, 0.1f, 0, 1, 0, 0, 0, 0, 1, 0}, t1[12];
    memcpy(t1, t0, sizeof t1);
    t1[3] = 0.2f;
    for (int k = 0; k < 3; k++) CHECK(interp_texmtx(t0, t1, 0, 0, al[k], o) == INTERP_CUT_UV_WRAP);
}

/* in-range endpoints do not bound a mid-alpha result: the classification passes (it takes no alpha), the
 * endpoints come back exactly, and only the sub-frame whose result leaves the 1e12 range is
 * INTERP_CUT_NONFINITE with out = curr. Far outside game data (bone scales ~1, coordinates ~1e4). */
#define CHAIN 20
static void test_mid_alpha_overflow(void)
{
    /* 20 consecutive bones, locals Rz(+90) diag(4, 0.25, 1) in prev and Rz(-90) diag(4, 0.25, 1) in curr:
     * pairs of locals cancel to a half turn, so every world entry stays <= 4 at both ends, but at alpha 0.5
     * the rotations slerp to identity and the x scale compounds to 4^20 ~ 1.1e12 */
    static float w0[CHAIN * 12], w1[CHAIN * 12], out[CHAIN * 12];
    uint16_t par[CHAIN];
    InterpBone bones[CHAIN];
    const double s[3] = {4, 0.25, 1};
    float l0[12], l1[12];
    mk(l0, 0, 0, 1, 90, s, ZERO);
    mk(l1, 0, 0, 1, -90, s, ZERO);
    for (int b = 0; b < CHAIN; b++) {
        par[b] = b == 0 ? 0xFFFF : (uint16_t)(b - 1);
        if (b == 0) {
            memcpy(w0, l0, 48);
            memcpy(w1, l1, 48);
        } else {
            interp_mtx34_mul(w0 + (b - 1) * 12, l0, w0 + b * 12);
            interp_mtx34_mul(w1 + (b - 1) * 12, l1, w1 + b * 12);
        }
    }
    double big = 0;
    for (int i = 0; i < CHAIN * 12; i++) {
        if (fabs(w0[i]) > big) big = fabs(w0[i]);
        if (fabs(w1[i]) > big) big = fabs(w1[i]);
    }
    CHECK(big <= 4.0 + 1e-3);
    CHECK(interp_skel_prepare(CHAIN, par, w0, w1, bones) == 0);
    CHECK(interp_skel_eval(CHAIN, bones, w0, w1, 0.0f, out) == 0 && memcmp(out, w0, sizeof out) == 0);
    CHECK(interp_skel_eval(CHAIN, bones, w0, w1, 1.0f, out) == 0 && memcmp(out, w1, sizeof out) == 0);
    CHECK(interp_skel_eval(CHAIN, bones, w0, w1, 0.5f, out) == INTERP_CUT_NONFINITE);
    CHECK(memcmp(out, w1, sizeof out) == 0);
    /* a rigid matrix with entries 8.98e11 (in range) at both ends: Rz(+/-45) diag(1.27e12, 1, 1) */
    float m0[12], m1[12], o[12];
    const double sx[3] = {1.27e12, 1, 1};
    mk(m0, 0, 0, 1, 45, sx, ZERO);
    mk(m1, 0, 0, 1, -45, sx, ZERO);
    CHECK(interp_rigid(m0, m1, 0.0f, o) == 0 && memcmp(o, m0, sizeof o) == 0);
    CHECK(interp_rigid(m0, m1, 1.0f, o) == 0 && memcmp(o, m1, sizeof o) == 0);
    CHECK(interp_rigid(m0, m1, 0.5f, o) == INTERP_CUT_NONFINITE && memcmp(o, m1, sizeof o) == 0);
}
#undef CHAIN

/* interp_trs_lerp at alpha 0 / 1 returns the endpoint TRS exactly (1e8 -> 1 would give 0 at alpha 1) */
static void test_trs_lerp_endpoints(void)
{
    InterpTRS a = {{0, 0, 0, 1}, {1, 1, 1}, {1e8f, 0, 0}}, b = {{0, 0, 0, 1}, {2, 2, 2}, {1, 0, 0}}, o;
    interp_trs_lerp(&a, &b, 1.0f, &o);
    CHECK(memcmp(&o, &b, sizeof o) == 0);
    interp_trs_lerp(&a, &b, 0.0f, &o);
    CHECK(memcmp(&o, &a, sizeof o) == 0);
}

int main(void)
{
    test_slerp();
    test_slerp_shortest_arc();
    test_mtx_primitives();
    test_trs_roundtrip();
    test_rigid_mirrored();
    test_rigid_guards();
    test_hierarchy_60();
    test_hierarchy_guards();
    test_hierarchy_child_jump();
    test_hierarchy_ssc_limitation();
    test_hierarchy_softimage_limitation();
    test_hierarchy_nonfinite();
    test_view_and_cuts();
    test_light_orbit();
    test_light_replay_view();
    test_light_pos_jump_guard();
    test_view_eye();
    test_light_nonfinite();
    test_out_of_range();
    test_light_dir();
    test_uv_wrap();
    test_nonfinite_rigid();
    test_cut_alpha_independent();
    test_trs_lerp_endpoints();
    test_mid_alpha_overflow();
    if (fails) { fprintf(stderr, "interp_test: %d of %d checks failed\n", fails, checks); return 1; }
    printf("interp_test: ok (%d checks)\n", checks);
    return 0;
}
