/* Host test for native/platform/perfstats.h (docs/specs/SPEC-perf-metrics.md section 6, Phase 1a): window
 * statistics, the session histogram, the frame / scope / discontinuity state machine, the print policy and
 * the exact summary / total / frame-ms strings.
 *   clang -m32|-m64 -std=gnu11 -O1 -Wall -Wextra -Werror native/platform/test/perfstats_test.c -o perfstats_test
 * No SDL, no GL, no clock: time is fed in. */
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "../perfstats.h"

static int g_fail, g_checks;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fail++; fprintf(stderr, "FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); \
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
#define NEAR(a, b, eps) (fabs((double)(a) - (double)(b)) <= (eps))
#define MS(x) ((uint64_t)((x) * 1000000.0 + 0.5))

/* ------------------------------------------------------------------ percentiles (numpy type 7) */
static void test_percentiles(void) {
    double a[4] = {10, 20, 30, 40};
    CHECK(NEAR(ps_pct(a, 4, 0.50), 25.0, 1e-9), "p50 %f", ps_pct(a, 4, 0.50));
    CHECK(NEAR(ps_pct(a, 4, 0.95), 38.5, 1e-9), "p95 %f", ps_pct(a, 4, 0.95));
    CHECK(NEAR(ps_pct(a, 4, 0.99), 39.7, 1e-9), "p99 %f", ps_pct(a, 4, 0.99));
    double one[1] = {16.0};
    CHECK(ps_pct(one, 1, 0.5) == 16.0 && ps_pct(one, 1, 0.99) == 16.0, "N=1");
    double two[2] = {10, 30};
    CHECK(NEAR(ps_pct(two, 2, 0.50), 20.0, 1e-9), "N=2 p50 %f", ps_pct(two, 2, 0.5));
    CHECK(NEAR(ps_pct(two, 2, 0.95), 29.0, 1e-9), "N=2 p95 %f", ps_pct(two, 2, 0.95));
    CHECK(NEAR(ps_pct(two, 2, 0.99), 29.8, 1e-9), "N=2 p99 %f", ps_pct(two, 2, 0.99));
    CHECK(ps_pct(a, 0, 0.5) == 0.0, "N=0");
}

/* ------------------------------------------------------------------ window statistics */
static void test_stats(void) {
    static double x[PS_RING], w[PS_RING];
    PsStats s;
    /* N = 0 */
    ps_stats(x, w, 0, &s);
    CHECK(s.n == 0 && s.fps == 0.0, "N=0 stats n %ld fps %f", s.n, s.fps);
    /* all equal: 600 frames of 16.667 ms */
    for (int i = 0; i < 600; i++) { x[i] = 16.667; w[i] = 5.0; }
    ps_stats(x, w, 600, &s);
    CHECK(s.n == 600, "n %ld", s.n);
    CHECK(NEAR(s.fps, 1000.0 / 16.667, 1e-6), "fps %f", s.fps);
    CHECK(NEAR(s.p50, 16.667, 1e-9) && NEAR(s.p95, 16.667, 1e-9) && NEAR(s.p99, 16.667, 1e-9), "equal pcts");
    CHECK(NEAR(s.low1, 1000.0 / 16.667, 1e-6), "equal low1 %f", s.low1);
    CHECK(NEAR(s.max, 16.667, 1e-9) && s.gt20 == 0 && s.gt33 == 0, "equal max/thresholds");
    CHECK(NEAR(s.work99, 5.0, 1e-9), "work99 %f", s.work99);
    /* N = 1 and N = 2 */
    x[0] = 16.0; w[0] = 3.0;
    ps_stats(x, w, 1, &s);
    CHECK(s.n == 1 && s.p50 == 16.0 && s.p99 == 16.0 && NEAR(s.fps, 62.5, 1e-9) && NEAR(s.low1, 62.5, 1e-9), "N=1 stats");
    x[0] = 30; x[1] = 10; w[0] = w[1] = 1;
    ps_stats(x, w, 2, &s);
    CHECK(NEAR(s.p50, 20.0, 1e-9) && NEAR(s.p99, 29.8, 1e-9) && NEAR(s.max, 30, 1e-9), "N=2 stats (unsorted input)");
    CHECK(NEAR(s.fps, 2000.0 / 40.0, 1e-9), "N=2 fps time-weighted %f", s.fps);
    /* one 500 ms outlier among 99 x 16 ms */
    for (int i = 0; i < 99; i++) x[i] = 16.0;
    x[99] = 500.0;
    ps_stats(x, w, 100, &s);
    CHECK(NEAR(s.p99, 16.0 + 0.01 * 484.0, 1e-9), "outlier p99 %f", s.p99);
    CHECK(NEAR(s.low1, 2.0, 1e-9), "outlier low1 %f", s.low1);
    CHECK(NEAR(s.fps, 100000.0 / 2084.0, 1e-9), "outlier fps %f (time-weighted, not mean of fps)", s.fps);
    CHECK(s.max == 500.0 && s.gt20 == 1 && s.gt33 == 1, "outlier max %f >20 %ld >33 %ld", s.max, s.gt20, s.gt33);
    /* low1 with ties at p99: both 40 ms frames are in the tail */
    for (int i = 0; i < 98; i++) x[i] = 16.0;
    x[98] = 40.0; x[99] = 40.0;
    ps_stats(x, w, 100, &s);
    CHECK(NEAR(s.p99, 40.0, 1e-9) && NEAR(s.low1, 25.0, 1e-9), "ties p99 %f low1 %f", s.p99, s.low1);
    /* thresholds exactly at their values: > 20.0 and > 33.333 */
    x[0] = 20.0; x[1] = 20.001; x[2] = 33.333; x[3] = 33.334;
    ps_stats(x, w, 4, &s);
    CHECK(s.gt20 == 3 && s.gt33 == 1, ">20 %ld >33 %ld", s.gt20, s.gt33);
}

/* ------------------------------------------------------------------ helpers */
static void test_helpers(void) {
    CHECK(ps_d32(5u, 0xFFFFFFFBu) == 10u, "32-bit wrap delta %u", ps_d32(5u, 0xFFFFFFFBu));
    CHECK(ps_d32(100u, 40u) == 60u, "plain delta");
    int bad = 0;
    CHECK(ps_env_long(NULL, 1, 3600, 10, &bad) == 10 && !bad, "unset");
    CHECK(ps_env_long("", 1, 3600, 10, &bad) == 10 && !bad, "empty");
    CHECK(ps_env_long("30", 1, 3600, 10, &bad) == 30 && !bad, "30");
    bad = 0; CHECK(ps_env_long("5x", 1, 3600, 10, &bad) == 10 && bad, "trailing junk");
    bad = 0; CHECK(ps_env_long("abc", 1, 3600, 10, &bad) == 10 && bad, "not a number");
    bad = 0; CHECK(ps_env_long("0", 1, 3600, 10, &bad) == 10 && bad, "below range");
    bad = 0; CHECK(ps_env_long("3601", 1, 3600, 10, &bad) == 10 && bad, "above range");
    bad = 0; CHECK(ps_env_long("2", 0, 2, 1, &bad) == 2 && !bad, "ALBW_PERF=2");
    CHECK(PS_AREA_COURSE(PS_AREA(3, 12)) == 3 && PS_AREA_SCENE(PS_AREA(3, 12)) == 12, "area pack");
    CHECK(PS_AREA_COURSE(PS_AREA(-1, 0)) == -1, "area signed course");
}

/* ------------------------------------------------------------------ perf.c's own cost (self=, 4.9) */
static void test_self(void) {
    PsSelf s;
    ps_self_init(&s, 40.0);   /* one scope / note hook call costs 40 ns (calibrated once at init) */
    ps_self_add(&s, 1000);    /* the present hooks' measured work */
    for (int i = 0; i < 200; i++) ps_self_event(&s);   /* 100 scope pairs: priced, not timed */
    ps_self_frame(&s);
    CHECK(s.n == 1 && s.sum_ns == 1000 + 200 * 40 && s.max_ns == 9000, "hook calls counted: n %ld sum %llu max %llu", s.n,
          (unsigned long long)s.sum_ns, (unsigned long long)s.max_ns);
    CHECK(s.frame_ns == 0 && s.events == 0, "per-frame totals reset");
    ps_self_add(&s, 500);
    ps_self_frame(&s);
    CHECK(NEAR(ps_self_mean_us(&s), 4.75, 1e-9) && NEAR(ps_self_max_us(&s), 9.0, 1e-9), "mean %f max %f",
          ps_self_mean_us(&s), ps_self_max_us(&s));
    PsSelf z;
    ps_self_init(&z, 40.0);
    CHECK(ps_self_mean_us(&z) == 0.0 && ps_self_max_us(&z) == 0.0, "no frame yet");
}

/* ------------------------------------------------------------------ counter snapshots -> frame inputs */
static void test_counters(void) {
    PsCounters start, pres, now;
    memset(&start, 0, sizeof start); memset(&pres, 0, sizeof pres); memset(&now, 0, sizeof now);
    /* last present: any-thread counters (RomFS on every thread, texpack worker, uploads) */
    pres.rfs[0] = 10; pres.rfs[1] = 2048; pres.rfs[2] = 500; pres.rfs[3] = 90; pres.tpw = 0xFFFFFFF0u; pres.tex = 7;
    pres.mw[0] = MS(1);
    /* frame start (after albw_sched_block_end): the main thread's counters, inside busy only */
    start.mw[0] = MS(5); start.mw[1] = MS(2); start.mw[2] = MS(1); start.rfs[3] = 100;
    now.mw[0] = MS(8); now.mw[1] = MS(2); now.mw[2] = MS(0.5);   /* [2] below its start: clamped, never huge */
    now.rfs[0] = 13; now.rfs[1] = 2048 + 3 * 1024; now.rfs[2] = 1500; now.rfs[3] = 400;
    now.tpw = 0x10u; now.tex = 9;
    PsIn in; memset(&in, 0, sizeof in);
    in.frame = 77;
    ps_counters_in(&now, &pres, &start, &in);
    CHECK(in.os_wait_ns[PS_W_SYNC] == MS(3) && in.os_wait_ns[PS_W_SLEEP] == 0 && in.os_wait_ns[PS_W_SCHED] == 0,
          "main-thread waits since the frame start: %llu %llu %llu", (unsigned long long)in.os_wait_ns[0],
          (unsigned long long)in.os_wait_ns[1], (unsigned long long)in.os_wait_ns[2]);
    CHECK(in.romfs_main_ns == 300000u, "main-thread RomFS since the frame start, not the present: %llu",
          (unsigned long long)in.romfs_main_ns);
    CHECK(in.romfs_n == 3 && in.romfs_kb == 3 && in.romfs_ns == 1000000u, "RomFS since the present: n %u kb %u ns %llu",
          in.romfs_n, in.romfs_kb, (unsigned long long)in.romfs_ns);
    CHECK(in.texpack_worker_ns == 32000u, "worker us across a 32-bit wrap: %llu", (unsigned long long)in.texpack_worker_ns);
    CHECK(in.tex_n == 2 && in.frame == 77, "uploads since the present %u; other fields untouched", in.tex_n);
}

/* ------------------------------------------------------------------ histogram (session totals) */
static void test_histogram(void) {
    static PsSession ss;
    memset(&ss, 0, sizeof ss);
    static double x[1000];
    /* 1000 frames spread over 10..60 ms plus a few long ones: percentiles within one bin of exact */
    for (int i = 0; i < 1000; i++) {
        double v = 10.0 + 50.0 * i / 999.0;
        if (i % 250 == 0) v = 150.0 + i;   /* 150, 400, 650, 900 ms: the 1 ms bins */
        x[i] = v;
        PsFrame f; memset(&f, 0, sizeof f);
        f.frame_ms = v; f.work_ms = v / 2; f.period_ns = MS(16.6667); f.late = v > 25.0; f.top = PC_GAME;
        ps_session_add(&ss, &f);
    }
    double sorted[1000];
    memcpy(sorted, x, sizeof sorted);
    qsort(sorted, 1000, sizeof *sorted, ps_cmp_d);
    PsStats s;
    ps_session_stats(&ss, &s);
    CHECK(s.n == 1000, "session n %ld", s.n);
    double e50 = ps_pct(sorted, 1000, 0.5), e95 = ps_pct(sorted, 1000, 0.95), e99 = ps_pct(sorted, 1000, 0.99);
    CHECK(NEAR(s.p50, e50, 0.05), "hist p50 %f exact %f", s.p50, e50);
    CHECK(NEAR(s.p95, e95, 0.05), "hist p95 %f exact %f", s.p95, e95);
    CHECK(NEAR(s.p99, e99, 1.0), "hist p99 %f exact %f (1 ms bins)", s.p99, e99);
    CHECK(s.max == 900.0, "session max exact %f", s.max);
    double sum = 0; for (int i = 0; i < 1000; i++) sum += x[i];
    CHECK(NEAR(s.fps, 1000.0 * 1000.0 / sum, 1e-6), "session fps exact %f", s.fps);
    /* the session 1% low (avg) and work99 against the exact values of the same data (window formulas) */
    double tail = 0; int nt = 0;
    for (int i = 999; i >= 0 && sorted[i] >= e99; i--) { tail += sorted[i]; nt++; }
    double el1 = 1000.0 / (tail / nt);
    CHECK(NEAR(s.low1, el1, el1 * 0.01), "hist low1 %f exact %f (within 1%%)", s.low1, el1);
    double wsorted[1000];
    for (int i = 0; i < 1000; i++) wsorted[i] = sorted[i] / 2;
    double ew99 = ps_pct(wsorted, 1000, 0.99);
    CHECK(NEAR(s.work99, ew99, 1.0), "hist work99 %f exact %f (bin width at that value)", s.work99, ew99);
    /* fine-grained 0.05 ms bins: 60 000 frames of 14..30 ms, low1 within one bin's worth */
    static PsSession s2;
    static double y[60000];
    memset(&s2, 0, sizeof s2);
    uint32_t r = 12345u;
    for (int i = 0; i < 60000; i++) {
        r = r * 1103515245u + 12345u;
        double v = 14.0 + 16.0 * (double)(r >> 8) / 16777216.0;
        y[i] = v;
        PsFrame f; memset(&f, 0, sizeof f);
        f.frame_ms = v; f.work_ms = v - 10.0; f.top = PC_GAME;
        ps_session_add(&s2, &f);
    }
    qsort(y, 60000, sizeof *y, ps_cmp_d);
    double y99 = ps_pct(y, 60000, 0.99);
    tail = 0; nt = 0;
    for (int i = 59999; i >= 0 && y[i] >= y99; i--) { tail += y[i]; nt++; }
    double yl1 = 1000.0 / (tail / nt);
    ps_session_stats(&s2, &s);
    CHECK(NEAR(s.p99, y99, 0.05), "60k p99 %f exact %f", s.p99, y99);
    CHECK(NEAR(1000.0 / s.low1, 1000.0 / yl1, 0.05), "60k low1 %f exact %f (mean within 0.05 ms)", s.low1, yl1);
    CHECK(NEAR(s.work99, y99 - 10.0, 0.05), "60k work99 %f exact %f", s.work99, y99 - 10.0);
    /* exact ties straddling p99 with nothing above them: every tied frame has the same value, so low1 agrees */
    memset(&s2, 0, sizeof s2);
    for (int i = 0; i < 1000; i++) {
        PsFrame f; memset(&f, 0, sizeof f);
        f.frame_ms = i < 900 ? 16.0 : 33.0; f.top = PC_GAME;
        ps_session_add(&s2, &f);
    }
    ps_session_stats(&s2, &s);
    CHECK(NEAR(1000.0 / s.low1, 33.0, 0.05), "tied tail low1 %f exact %f", s.low1, 1000.0 / 33.0);
    /* review round 4: one 8900 ms stall among 99 x 16 ms. The tail is that one frame, whose exact duration is
     * the recorded max: low1 is 1000 / 8900, not the overflow bin's midpoint (2000 + 6900 / 2 ms) */
    memset(&s2, 0, sizeof s2);
    for (int i = 0; i < 100; i++) {
        PsFrame f; memset(&f, 0, sizeof f);
        f.frame_ms = i < 99 ? 16.0 : 8900.0; f.work_ms = i < 99 ? 4.0 : 8800.0; f.top = PC_GAME;
        ps_session_add(&s2, &f);
    }
    ps_session_stats(&s2, &s);
    CHECK(NEAR(s.low1, 1000.0 / 8900.0, 1e-9), "lone overflow stall low1 %f exact %f", s.low1, 1000.0 / 8900.0);
    CHECK(NEAR(s.p99, 16.0 + 0.01 * (8900.0 - 16.0), 0.05), "lone overflow stall p99 %f exact %f", s.p99,
          16.0 + 0.01 * (8900.0 - 16.0));
    CHECK(NEAR(s.work99, 4.0 + 0.01 * (8800.0 - 4.0), 0.05), "lone overflow stall work99 %f exact %f", s.work99,
          4.0 + 0.01 * (8800.0 - 4.0));
    CHECK(s.max == 8900.0 && s.p99 <= s.max, "max %f", s.max);
    /* frames clustered at the bottom of one bin: no session estimate above the recorded max */
    memset(&s2, 0, sizeof s2);
    for (int i = 0; i < 100; i++) {
        PsFrame f; memset(&f, 0, sizeof f);
        f.frame_ms = 16.0; f.work_ms = 5.0; f.top = PC_GAME;
        ps_session_add(&s2, &f);
    }
    ps_session_stats(&s2, &s);
    CHECK(s.p50 <= s.max && s.p95 <= s.max && s.p99 <= s.max, "percentiles above max: p50 %f p95 %f p99 %f max %f",
          s.p50, s.p95, s.p99, s.max);
    CHECK(NEAR(s.p99, 16.0, 1e-9) && NEAR(s.low1, 1000.0 / 16.0, 1e-9), "clustered p99 %f low1 %f", s.p99, s.low1);
    CHECK(s.work99 <= 5.0 + 1e-9, "clustered work99 %f above its max 5.0", s.work99);
    /* bins: 0.05 ms below 100, 1 ms to 2000, then overflow */
    CHECK(ps_hist_bin(0.0) == 0 && ps_hist_bin(0.049) == 0 && ps_hist_bin(0.05) == 1, "first bins");
    CHECK(ps_hist_bin(99.99) == 1999 && ps_hist_bin(100.0) == 2000 && ps_hist_bin(1999.5) == 3899, "1 ms bins");
    CHECK(ps_hist_bin(2000.0) == PS_HBINS - 1 && ps_hist_bin(1e9) == PS_HBINS - 1 && ps_hist_bin(-1.0) == 0, "overflow / negative");
}

/* ------------------------------------------------------------------ scopes */
static void test_scopes(void) {
    PsScopes sc;
    ps_scope_reset(&sc);
    uint64_t ex[PS_N], in[4];
    ps_scope_push(&sc, PS_EXEC, MS(0));
    ps_scope_push(&sc, PS_SHADER, MS(2));
    ps_scope_pop(&sc, PS_SHADER, MS(5));
    ps_scope_push(&sc, PS_TEX_UPLOAD, MS(6));
    ps_scope_push(&sc, PS_TEX_DECODE, MS(7));
    ps_scope_pop(&sc, PS_TEX_DECODE, MS(9));
    ps_scope_pop(&sc, PS_TEX_UPLOAD, MS(10));
    ps_scope_pop(&sc, PS_EXEC, MS(12));
    ps_scope_take(&sc, MS(20), ex, in);
    CHECK(ex[PS_EXEC] == MS(5), "exec self %llu", (unsigned long long)ex[PS_EXEC]);
    CHECK(ex[PS_SHADER] == MS(3) && ex[PS_TEX_UPLOAD] == MS(2) && ex[PS_TEX_DECODE] == MS(2), "nested exclusive");
    CHECK(in[PS_EXEC] == MS(12), "exec inclusive %llu", (unsigned long long)in[PS_EXEC]);
    uint64_t tot = 0; for (int i = 0; i < PS_N; i++) tot += ex[i];
    CHECK(tot == MS(12), "exclusive sums to the outer scope's wall time");
    /* take zeroes the totals */
    ps_scope_take(&sc, MS(30), ex, in);
    CHECK(ex[PS_EXEC] == 0 && in[PS_EXEC] == 0, "take zeroes");
    /* a render component nested in another adds no inclusive time twice */
    ps_scope_push(&sc, PS_FRAME_END, MS(40));
    ps_scope_push(&sc, PS_COMPOSITE, MS(41));
    ps_scope_pop(&sc, PS_COMPOSITE, MS(43));
    ps_scope_pop(&sc, PS_FRAME_END, MS(44));
    ps_scope_take(&sc, MS(50), ex, in);
    CHECK(in[PS_FRAME_END] == MS(4) && in[PS_COMPOSITE] == 0, "nested render component inclusive %llu %llu",
          (unsigned long long)in[PS_FRAME_END], (unsigned long long)in[PS_COMPOSITE]);
    CHECK(ex[PS_FRAME_END] == MS(2) && ex[PS_COMPOSITE] == MS(2), "nested render component exclusive");
    /* overflow: pushes past depth 8 are charged to the parent and balanced on pop */
    for (int i = 0; i < 10; i++) ps_scope_push(&sc, i < 8 ? PS_EXEC : PS_SHADER, MS(60 + i));
    CHECK(sc.depth == PS_DEPTH && sc.overflow == 2, "overflow depth %d over %d", sc.depth, sc.overflow);
    for (int i = 9; i >= 0; i--) ps_scope_pop(&sc, i < 8 ? PS_EXEC : PS_SHADER, MS(80 + (9 - i)));
    CHECK(sc.depth == 0 && sc.overflow == 0, "overflow balanced");
    ps_scope_take(&sc, MS(100), ex, in);
    CHECK(ex[PS_SHADER] == 0, "overflowed scopes charge their parent");
    CHECK(ex[PS_EXEC] == MS(89) - MS(60), "parent got all of it %llu", (unsigned long long)ex[PS_EXEC]);
    CHECK(in[PS_EXEC] == MS(89) - MS(60), "outermost exec inclusive %llu", (unsigned long long)in[PS_EXEC]);
    /* a mismatched pop does not unbalance the stack */
    ps_scope_push(&sc, PS_EXEC, MS(110));
    ps_scope_pop(&sc, PS_SHADER, MS(111));
    CHECK(sc.depth == 1 && sc.errors == 1, "mismatched pop ignored (depth %d errors %u)", sc.depth, sc.errors);
    ps_scope_pop(&sc, PS_EXEC, MS(112));
    CHECK(sc.depth == 0, "then balanced");
}

/* ------------------------------------------------------------------ frame state machine */
static PsIn in0(void) {
    PsIn in; memset(&in, 0, sizeof in);
    in.period_ns = 16666667; in.speed = 100; in.area = -1;
    return in;
}

static void test_frames(void) {
    PsFrameState st;
    ps_frame_init(&st);
    PsFrame f;
    PsIn in = in0();
    /* the first present after start is excluded */
    in.frame = 1;
    ps_frame_present(&st, MS(1000), &in, &f);
    CHECK(f.flags & PF_X, "first present X");
    ps_frame_swapped(&st, MS(1001));
    ps_frame_paced(&st, MS(4), 16666667, 100);
    ps_frame_start(&st, MS(1006));
    ps_frame_scope_push(&st, PS_EXEC, MS(1007));
    ps_frame_scope_pop(&st, PS_EXEC, MS(1010));
    ps_frame_scope_push(&st, PS_COMPOSITE, MS(1015));
    ps_frame_scope_pop(&st, PS_COMPOSITE, MS(1016));
    ps_frame_shader(&st, 0);
    ps_frame_shader(&st, 1);
    ps_frame_shader(&st, 1);
    in.frame = 2;
    in.os_wait_ns[PS_W_SLEEP] = MS(2);
    in.area = PS_AREA(3, 12);
    ps_frame_present(&st, MS(1020), &in, &f);
    CHECK(!(f.flags & PF_X), "second present included (flags %#x)", f.flags);
    CHECK(f.frame == 2, "frame number is the present's own");
    CHECK(NEAR(f.frame_ms, 20, 1e-9) && NEAR(f.busy_ms, 14, 1e-9) && NEAR(f.wait_ms, 6, 1e-9), "frame %f busy %f wait %f",
          f.frame_ms, f.busy_ms, f.wait_ms);
    CHECK(NEAR(f.swap_ms, 1, 1e-9) && NEAR(f.pace_ms, 4, 1e-9) && NEAR(f.cause_ms[PC_WAIT_OTHER], 1, 1e-9), "wait parts");
    CHECK(NEAR(f.render_ms, 4, 1e-9) && NEAR(f.comp_ms[PS_EXEC], 3, 1e-9) && NEAR(f.comp_ms[PS_COMPOSITE], 1, 1e-9), "render");
    CHECK(NEAR(f.cause_ms[PC_EXEC], 3, 1e-9) && NEAR(f.cause_ms[PC_COMPOSITE], 1, 1e-9), "exec %f composite %f",
          f.cause_ms[PC_EXEC], f.cause_ms[PC_COMPOSITE]);
    CHECK(NEAR(f.blocked_ms, 2, 1e-9) && NEAR(f.cause_ms[PC_SLEEP], 2, 1e-9), "blocked %f", f.blocked_ms);
    CHECK(NEAR(f.cause_ms[PC_GAME], 8, 1e-9) && NEAR(f.work_ms, 12, 1e-9), "game %f work %f", f.cause_ms[PC_GAME], f.work_ms);
    CHECK(f.top == PC_GAME, "game over half of busy is the top cause (%d)", f.top);
    CHECK(f.shader_c == 1 && f.shader_b == 2, "shader counts %u/%u", f.shader_c, f.shader_b);
    CHECK(!(f.flags & PF_O) && !f.late, "no overlap, not late");
    double sum = 0;
    for (int c = 0; c < PC_SWAP; c++) sum += f.cause_ms[c];
    CHECK(sum <= f.busy_ms + 1e-9, "busy causes sum to at most busy (%f > %f)", sum, f.busy_ms);
    /* a scope open across the present: its time up to the present stays in this frame, the time in the
     * wait part is dropped, the rest goes to the next frame */
    ps_frame_swapped(&st, MS(1021));
    ps_frame_paced(&st, MS(1), 16666667, 100);
    ps_frame_start(&st, MS(1024));
    ps_frame_scope_push(&st, PS_EXEC, MS(1030));
    in = in0(); in.frame = 3; in.area = PS_AREA(3, 14);
    ps_frame_present(&st, MS(1040), &in, &f);
    CHECK(NEAR(f.comp_ms[PS_EXEC], 10, 1e-9), "open scope charged up to the present: %f", f.comp_ms[PS_EXEC]);
    CHECK(f.area_prev == PS_AREA(3, 12) && f.area == PS_AREA(3, 14) && (f.flags & PF_A), "area change");
    ps_frame_swapped(&st, MS(1041));
    ps_frame_start(&st, MS(1045));
    ps_frame_scope_pop(&st, PS_EXEC, MS(1050));
    in.frame = 4;
    ps_frame_present(&st, MS(1060), &in, &f);
    CHECK(NEAR(f.comp_ms[PS_EXEC], 5, 1e-9), "rest charged to the next frame: %f", f.comp_ms[PS_EXEC]);
    CHECK(!(f.flags & PF_A), "area unchanged");
    /* scopes in the wait part (between the present and the frame start) are dropped */
    ps_frame_swapped(&st, MS(1061));
    ps_frame_scope_push(&st, PS_COMPOSITE, MS(1062));
    ps_frame_scope_pop(&st, PS_COMPOSITE, MS(1070));
    ps_frame_start(&st, MS(1071));
    in.frame = 5;
    ps_frame_present(&st, MS(1080), &in, &f);
    CHECK(f.render_ms == 0.0, "wait-part scope dropped: render %f", f.render_ms);
    /* discontinuity (pace_restart) excludes the frame in progress, and only that one */
    ps_frame_start(&st, MS(1081));
    ps_frame_discontinuity(&st);
    in.frame = 6;
    ps_frame_present(&st, MS(1100), &in, &f);
    CHECK((f.flags & PF_X) && !(f.flags & PF_V), "discontinuity X");
    ps_frame_start(&st, MS(1101));
    in.frame = 7;
    ps_frame_present(&st, MS(1117), &in, &f);
    CHECK(!(f.flags & PF_X), "next frame included again");
    /* a state save: X and V */
    ps_frame_start(&st, MS(1118));
    ps_frame_saved(&st);
    in.frame = 8;
    ps_frame_present(&st, MS(1300), &in, &f);
    CHECK((f.flags & PF_X) && (f.flags & PF_V), "save X|V (flags %#x)", f.flags);
    /* a state load resets the scope stack: X and V */
    ps_frame_start(&st, MS(1301));
    ps_frame_scope_push(&st, PS_EXEC, MS(1302));
    ps_frame_loaded(&st);
    CHECK(st.sc.depth == 0, "load clears the scope stack");
    in.frame = 9;
    ps_frame_present(&st, MS(1320), &in, &f);
    CHECK((f.flags & PF_X) && (f.flags & PF_V), "load X|V");
    /* no frame start seen since the last present (a load resumed elsewhere): X, never a negative busy */
    in.frame = 10;
    ps_frame_present(&st, MS(1340), &in, &f);
    CHECK((f.flags & PF_X) && f.busy_ms >= 0, "no frame start: X");
    /* late: frame_ms > 1.5 P exactly at the threshold (P = 16666667 ns: 1.5 P = 25000000.5 ns) */
    ps_frame_start(&st, MS(1341));
    in.frame = 11;
    ps_frame_present(&st, MS(1340) + 25000000u, &in, &f);
    CHECK(!f.late, "25.000000 ms is not late");
    ps_frame_start(&st, MS(1366));
    in.frame = 12;
    ps_frame_present(&st, MS(1340) + 25000000u + 25000001u, &in, &f);
    CHECK(f.late, "25.000001 ms is late");
    in.period_ns = 0; in.speed = 0;
    ps_frame_start(&st, MS(1400));
    in.frame = 13;
    ps_frame_present(&st, MS(1500), &in, &f);
    CHECK(!f.late && (f.flags & PF_F), "unlimited: never late, flag F");
}

/* review round 4: an ALBW_ROUTE "speed 400" step runs in the input pump after the pacer paced the interval
 * at 100 %. The interval is judged by the period and speed that paced it, not by the live setting */
static void test_pacer_period(void) {
    PsFrameState st;
    ps_frame_init(&st);
    PsFrame f;
    PsIn in = in0();
    ps_frame_present(&st, MS(0), &in, &f);
    ps_frame_swapped(&st, MS(1));
    ps_frame_paced(&st, MS(10), 16666667, 100);   /* paced at 100 % */
    ps_frame_start(&st, MS(12));
    in.period_ns = 4166667; in.speed = 400;        /* the live setting by the next present */
    ps_frame_present(&st, MS(16.667), &in, &f);
    CHECK(!f.late, "on-time 16.67 ms frame paced at 100 %% marked late against the new 400 %% period");
    CHECK(!(f.flags & PF_F) && f.period_ns == 16666667, "speed flag %#x period %llu: the pacer's, not the live one",
          f.flags, (unsigned long long)f.period_ns);
    /* the next interval was paced at 400 %: its own period */
    ps_frame_swapped(&st, MS(17));
    ps_frame_paced(&st, MS(1), 4166667, 400);
    ps_frame_start(&st, MS(18.5));
    ps_frame_present(&st, MS(16.667) + MS(4.2), &in, &f);
    CHECK(!f.late && (f.flags & PF_F) && f.period_ns == 4166667, "400 %% interval: late %d flags %#x period %llu", f.late,
          f.flags, (unsigned long long)f.period_ns);
    ps_frame_swapped(&st, MS(22));
    ps_frame_paced(&st, MS(1), 4166667, 400);
    ps_frame_start(&st, MS(23));
    ps_frame_present(&st, MS(16.667) + MS(4.2) + MS(16.667), &in, &f);
    CHECK(f.late, "16.67 ms paced at 400 %% is late");
    /* no pacer since the last present: the live values (as before) */
    ps_frame_start(&st, MS(40));
    in.period_ns = 16666667; in.speed = 100;
    ps_frame_present(&st, MS(16.667) * 2 + MS(4.2) + MS(30), &in, &f);
    CHECK(f.late && f.period_ns == 16666667 && !(f.flags & PF_F), "no pacer: live period %llu", (unsigned long long)f.period_ns);
}

static void test_attribution(void) {
    PsFrameState st;
    PsFrame f;
    PsIn in = in0();
    /* a 90 ms primary swap followed by 4 ms of game work names the swap */
    ps_frame_init(&st);
    ps_frame_present(&st, MS(0), &in, &f);
    ps_frame_swapped(&st, MS(90));
    ps_frame_paced(&st, 0, 16666667, 100);
    ps_frame_start(&st, MS(90));
    ps_frame_present(&st, MS(94), &in, &f);
    CHECK(NEAR(f.frame_ms, 94, 1e-9) && f.top == PC_SWAP, "90 ms swap + 4 ms game: top %s", ps_cause_name[f.top]);
    /* game under half of busy is not a candidate */
    ps_frame_swapped(&st, MS(95));
    ps_frame_paced(&st, MS(5), 16666667, 100);
    ps_frame_start(&st, MS(100));
    ps_frame_scope_push(&st, PS_EXEC, MS(100));
    ps_frame_scope_push(&st, PS_TEXPACK_SYNC, MS(101));
    ps_frame_scope_pop(&st, PS_TEXPACK_SYNC, MS(171));
    ps_frame_scope_pop(&st, PS_EXEC, MS(175));
    ps_frame_present(&st, MS(190), &in, &f);
    CHECK(f.top == PC_TEXPACK_SYNC, "texpack_sync hitch: top %s", ps_cause_name[f.top]);
    CHECK(NEAR(f.cause_ms[PC_TEXPACK_SYNC], 70, 1e-9) && NEAR(f.cause_ms[PC_EXEC], 5, 1e-9), "exclusive");
    CHECK(NEAR(f.cause_ms[PC_GAME], 15, 1e-9), "game %f", f.cause_ms[PC_GAME]);
    /* overlap: counters past busy clamp game to 0 and flag O */
    ps_frame_swapped(&st, MS(191));
    ps_frame_start(&st, MS(192));
    ps_frame_scope_push(&st, PS_EXEC, MS(192));
    ps_frame_scope_pop(&st, PS_EXEC, MS(200));
    in.os_wait_ns[PS_W_SYNC] = MS(5);
    in.romfs_main_ns = MS(5);
    ps_frame_present(&st, MS(208), &in, &f);
    CHECK((f.flags & PF_O) && f.cause_ms[PC_GAME] == 0.0, "overlap O (flags %#x game %f)", f.flags, f.cause_ms[PC_GAME]);
    CHECK(f.cause_ms[PC_EXEC] >= 0.0 && f.cause_ms[PC_SCANOUT] >= 0.0 && f.cause_ms[PC_COMPOSITE] >= 0.0 &&
          f.cause_ms[PC_FRAME_END] >= 0.0, "render self times never negative");
    /* swap0 is blocked time, not game */
    in = in0();
    ps_frame_swapped(&st, MS(209));
    ps_frame_start(&st, MS(210));
    ps_frame_scope_push(&st, PS_SWAP0, MS(212));
    ps_frame_scope_pop(&st, PS_SWAP0, MS(222));
    ps_frame_present(&st, MS(226), &in, &f);
    CHECK(NEAR(f.cause_ms[PC_SWAP0], 10, 1e-9) && NEAR(f.blocked_ms, 10, 1e-9) && NEAR(f.cause_ms[PC_GAME], 6, 1e-9),
          "swap0 %f blocked %f game %f", f.cause_ms[PC_SWAP0], f.blocked_ms, f.cause_ms[PC_GAME]);
    CHECK(f.top == PC_SWAP0, "swap0 top: %s", ps_cause_name[f.top]);
    /* ps_top_cause directly: game qualifies only above half of busy */
    double c[PC_N] = {0};
    c[PC_GAME] = 6; c[PC_SHADER] = 4;
    CHECK(ps_top_cause(c, 10.0, 16.67) == PC_GAME, "game 60%% of busy");
    c[PC_GAME] = 5; c[PC_SHADER] = 4;
    CHECK(ps_top_cause(c, 10.0, 16.67) == PC_SHADER, "game exactly 50%% is not a candidate");
    /* pace qualifies only above the period: exactly P is an ordinary sleep */
    c[PC_PACE] = 16.67;
    CHECK(ps_top_cause(c, 10.0, 16.67) == PC_SHADER, "pace exactly P is not a candidate");
    c[PC_PACE] = 16.68;
    CHECK(ps_top_cause(c, 10.0, 16.67) == PC_PACE, "pace over P is");
}

/* review round 5 (Fable 5.2, finding 1): the pacer's ordinary sleep (at most its period P) is the frame
 * being on time or quantized to the next vsync, not a stall. It must not outrank the busy causes; only a pacer
 * that overslept its own period competes. The frames are the ones logged on hardware */
static void test_pace_cause(void) {
    PsFrameState st;
    PsFrame f;
    PsIn in = in0();
    PsSession sess; memset(&sess, 0, sizeof sess);
    ps_frame_init(&st);
    ps_frame_present(&st, MS(0), &in, &f);
    /* host repro: a 41.5 ms frame at an area change, busy 30 (tex_upload 8, shader 6, render self 7, game 9),
     * wait 11.5 (swap 0.5, pace 11). Printed "top pace 11.00" */
    ps_frame_swapped(&st, MS(0.5));
    ps_frame_paced(&st, MS(11), 16666667, 100);
    ps_frame_start(&st, MS(11.5));
    ps_frame_scope_push(&st, PS_EXEC, MS(11.5));
    ps_frame_scope_push(&st, PS_TEX_UPLOAD, MS(12.5));
    ps_frame_scope_pop(&st, PS_TEX_UPLOAD, MS(20.5));
    ps_frame_scope_push(&st, PS_SHADER, MS(20.5));
    ps_frame_scope_pop(&st, PS_SHADER, MS(26.5));
    ps_frame_scope_pop(&st, PS_EXEC, MS(32.5));
    ps_frame_present(&st, MS(41.5), &in, &f);
    CHECK(NEAR(f.frame_ms, 41.5, 1e-9) && NEAR(f.busy_ms, 30, 1e-9) && NEAR(f.cause_ms[PC_GAME], 9, 1e-9),
          "repro frame %f busy %f game %f", f.frame_ms, f.busy_ms, f.cause_ms[PC_GAME]);
    CHECK(f.top == PC_TEX_UPLOAD, "41.5 ms frame, pace 11 < P: top %s (want tex_upload)", ps_cause_name[f.top]);
    /* f=4930 at render scale 2: 33.43 ms, busy 17.09 (render 15.92: exec 15.77), wait 16.34 (swap 0.03,
     * pace 16.31: the pacer waiting for the next vsync slot). Printed "top pace 16.31" */
    uint64_t t0 = MS(41.5);
    ps_frame_swapped(&st, t0 + MS(0.03));
    ps_frame_paced(&st, MS(16.31), 16666667, 100);
    ps_frame_start(&st, t0 + MS(16.34));
    ps_frame_scope_push(&st, PS_EXEC, t0 + MS(16.40));
    ps_frame_scope_pop(&st, PS_EXEC, t0 + MS(32.17));
    ps_frame_scope_push(&st, PS_COMPOSITE, t0 + MS(33.00));
    ps_frame_scope_pop(&st, PS_COMPOSITE, t0 + MS(33.15));
    ps_frame_present(&st, t0 + MS(33.43), &in, &f);
    CHECK(NEAR(f.busy_ms, 17.09, 1e-6) && NEAR(f.pace_ms, 16.31, 1e-6), "f=4930 busy %f pace %f", f.busy_ms, f.pace_ms);
    CHECK(f.top == PC_EXEC, "f=4930: top %s %.2f (want exec, not pace)", ps_cause_name[f.top],
          f.cause_ms[f.top]);
    ps_session_add(&sess, &f);
    PsStats s;
    ps_session_stats(&sess, &s);
    CHECK(s.max_top != PC_PACE, "summary max=(%s): an ordinary pacer sleep", ps_cause_name[s.max_top]);
    /* a pacer that overslept its period (a 30 ms sleep at P = 16.67) is the stall, and still competes */
    t0 += MS(33.43);
    ps_frame_swapped(&st, t0 + MS(0.1));
    ps_frame_paced(&st, MS(30), 16666667, 100);
    ps_frame_start(&st, t0 + MS(30.1));
    ps_frame_scope_push(&st, PS_EXEC, t0 + MS(30.1));
    ps_frame_scope_pop(&st, PS_EXEC, t0 + MS(34.1));
    ps_frame_present(&st, t0 + MS(35.1), &in, &f);
    CHECK(f.top == PC_PACE, "pace 30 > P: top %s (want pace)", ps_cause_name[f.top]);
    /* the period the pacer used, not the live one: a 10 ms sleep paced at 400 % (P 4.17) overslept */
    t0 += MS(35.1);
    ps_frame_swapped(&st, t0 + MS(0.1));
    ps_frame_paced(&st, MS(10), 4166667, 400);
    ps_frame_start(&st, t0 + MS(10.1));
    ps_frame_scope_push(&st, PS_EXEC, t0 + MS(10.1));
    ps_frame_scope_pop(&st, PS_EXEC, t0 + MS(13.1));
    ps_frame_present(&st, t0 + MS(13.2), &in, &f);
    CHECK(f.top == PC_PACE, "pace 10 > P 4.17 at 400 %%: top %s", ps_cause_name[f.top]);
}

/* review round 5 (Fable 5.2, finding 2): the wait to get the app core back after the swap and pacing
 * (albw_sched_block_end: another game thread holds it, reading the new area at a transition) is its own
 * cause, core_wait, not unnamed wait_other */
static void test_core_wait(void) {
    PsFrameState st;
    PsFrame f;
    PsIn in = in0();
    ps_frame_init(&st);
    ps_frame_present(&st, MS(0), &in, &f);
    /* f=3526 (area 1:17 -> 0:15): wait 20.97 = swap 0.03 + pace 16.32 + 4.62 printed as "other" */
    ps_frame_swapped(&st, MS(0.03));
    ps_frame_paced(&st, MS(16.32), 16666667, 100);
    ps_frame_core_waited(&st, MS(4.62));
    ps_frame_start(&st, MS(20.97));
    ps_frame_scope_push(&st, PS_EXEC, MS(21));
    ps_frame_scope_pop(&st, PS_EXEC, MS(24));
    ps_frame_present(&st, MS(28.97), &in, &f);
    CHECK(NEAR(f.wait_ms, 20.97, 1e-6) && NEAR(f.cause_ms[PC_CORE_WAIT], 4.62, 1e-6) &&
          NEAR(f.cause_ms[PC_WAIT_OTHER], 0, 1e-6), "f=3526: wait %f core_wait %f other %f", f.wait_ms,
          f.cause_ms[PC_CORE_WAIT], f.cause_ms[PC_WAIT_OTHER]);
    CHECK(f.top == PC_GAME, "f=3526: top %s (game 5 of busy 8)", ps_cause_name[f.top]);
    /* on a weak CPU the same wait is several times longer: it names the frame */
    ps_frame_swapped(&st, MS(29));
    ps_frame_paced(&st, MS(1), 16666667, 100);
    ps_frame_core_waited(&st, MS(25));
    ps_frame_start(&st, MS(55.5));
    ps_frame_scope_push(&st, PS_EXEC, MS(55.5));
    ps_frame_scope_pop(&st, PS_EXEC, MS(61.5));
    ps_frame_present(&st, MS(65.5), &in, &f);
    CHECK(f.top == PC_CORE_WAIT && NEAR(f.cause_ms[PC_CORE_WAIT], 25, 1e-9), "25 ms core wait: top %s %f",
          ps_cause_name[f.top], f.cause_ms[f.top]);
    CHECK(NEAR(f.cause_ms[PC_WAIT_OTHER], 0.5, 1e-6), "the rest stays other: %f", f.cause_ms[PC_WAIT_OTHER]);
    /* the core wait belongs to one interval only */
    ps_frame_swapped(&st, MS(66));
    ps_frame_start(&st, MS(67));
    ps_frame_present(&st, MS(80), &in, &f);
    CHECK(f.cause_ms[PC_CORE_WAIT] == 0.0 && NEAR(f.cause_ms[PC_WAIT_OTHER], 1, 1e-6), "no core wait seen: %f other %f",
          f.cause_ms[PC_CORE_WAIT], f.cause_ms[PC_WAIT_OTHER]);
}

/* review round 5 (Fable 5.2, finding 5): the render components' self time names its component in top and in
 * the cause list (exec, scanout, composite, frame_end), not one render_other: a first-draw exec frame and a
 * scanout stall are different transition hitches. Checked by name */
static int cause_is(int c, const char *name) { return c >= 0 && c < PC_N && !strcmp(ps_cause_name[c], name); }
static void test_render_component(void) {
    PsFrameState st;
    PsFrame f;
    PsIn in = in0();
    ps_frame_init(&st);
    ps_frame_present(&st, MS(0), &in, &f);
    /* f=3661: 76.82 ms, a first draw of the new area: exec 56.10 inclusive, 47 textures (tex_upload 2.5) */
    ps_frame_swapped(&st, MS(0.1));
    ps_frame_paced(&st, MS(1), 16666667, 100);
    ps_frame_start(&st, MS(1.2));
    ps_frame_scope_push(&st, PS_EXEC, MS(2));
    ps_frame_scope_push(&st, PS_TEX_UPLOAD, MS(10));
    ps_frame_scope_pop(&st, PS_TEX_UPLOAD, MS(12.5));
    ps_frame_scope_pop(&st, PS_EXEC, MS(58.1));
    ps_frame_scope_push(&st, PS_SCANOUT, MS(60));
    ps_frame_scope_pop(&st, PS_SCANOUT, MS(62));
    ps_frame_present(&st, MS(76.82), &in, &f);
    CHECK(cause_is(f.top, "exec") && NEAR(f.cause_ms[f.top], 53.6, 1e-6), "f=3661: top %s %.2f (want exec 53.60)",
          ps_cause_name[f.top], f.cause_ms[f.top]);
    /* f=3665: 81.32 ms, a scanout stall (the driver's sync): scanout 65.86, exec 6 */
    uint64_t t0 = MS(76.82);
    ps_frame_swapped(&st, t0 + MS(0.1));
    ps_frame_paced(&st, MS(1), 16666667, 100);
    ps_frame_start(&st, t0 + MS(1.2));
    ps_frame_scope_push(&st, PS_EXEC, t0 + MS(2));
    ps_frame_scope_pop(&st, PS_EXEC, t0 + MS(8));
    ps_frame_scope_push(&st, PS_SCANOUT, t0 + MS(10));
    ps_frame_scope_pop(&st, PS_SCANOUT, t0 + MS(75.86));
    ps_frame_present(&st, t0 + MS(81.32), &in, &f);
    CHECK(cause_is(f.top, "scanout") && NEAR(f.cause_ms[f.top], 65.86, 1e-6), "f=3665: top %s %.2f (want scanout)",
          ps_cause_name[f.top], f.cause_ms[f.top]);
    char buf[512];
    ps_format_frame_ms(buf, sizeof buf, &f);
    CHECK(strstr(buf, "| top scanout 65.86 | scanout 65.86 exec 6.00 |") != NULL, "f=3665 line: %s", buf);
    /* composite and frame_end self time too */
    t0 += MS(81.32);
    ps_frame_swapped(&st, t0 + MS(0.1));
    ps_frame_paced(&st, MS(1), 16666667, 100);
    ps_frame_start(&st, t0 + MS(1.2));
    ps_frame_scope_push(&st, PS_FRAME_END, t0 + MS(2));
    ps_frame_scope_push(&st, PS_TEXPACK_DRAIN, t0 + MS(3));
    ps_frame_scope_pop(&st, PS_TEXPACK_DRAIN, t0 + MS(4));
    ps_frame_scope_pop(&st, PS_FRAME_END, t0 + MS(30));
    ps_frame_scope_push(&st, PS_COMPOSITE, t0 + MS(31));
    ps_frame_scope_pop(&st, PS_COMPOSITE, t0 + MS(33));
    ps_frame_present(&st, t0 + MS(35), &in, &f);
    CHECK(cause_is(f.top, "frame_end") && NEAR(f.cause_ms[f.top], 27, 1e-6), "frame_end: top %s %.2f",
          ps_cause_name[f.top], f.cause_ms[f.top]);
    double rsum = 0;
    for (int c = 0; c < PC_RENDER_N; c++) rsum += f.cause_ms[c];
    CHECK(NEAR(rsum, f.render_ms, 1e-6), "render causes sum to render_ms: %f %f", rsum, f.render_ms);
}

/* ------------------------------------------------------------------ windows and the print policy */
static PsFrame fr(uint64_t t, double ms, unsigned flags) {
    PsFrame f; memset(&f, 0, sizeof f);
    f.t_pres = t; f.frame_ms = ms; f.flags = flags; f.work_ms = ms / 3; f.top = PC_GAME;
    f.period_ns = 16666667; f.late = ms * 2 > 16.666667 * 3;
    return f;
}

static void test_windows(void) {
    static PsWindow w;
    PsStats s;
    ps_window_reset(&w);
    uint64_t iv = 10000000000ull, t = MS(1000);
    int closed = ps_window_add(&w, &(PsFrame){.t_pres = t, .flags = PF_X, .top = PC_GAME}, iv, &s);
    CHECK(!closed && w.nx == 1 && w.n == 0, "X frame counted, not a sample");
    int closes = 0;
    for (int i = 1; i <= 601; i++) {
        t += MS(16.667);
        PsFrame f = fr(t, 16.667, 0);
        if (ps_window_add(&w, &f, iv, &s)) { closes++; break; }
    }
    CHECK(closes == 1, "window closes at 10 s");
    CHECK(s.n == 600 && s.nx == 1, "window n %ld x %ld", s.n, s.nx);
    CHECK(w.n == 0 && w.nx == 0, "window reset after close");
    /* early close on a full ring (uncapped speed) */
    for (int i = 0; i < PS_RING; i++) {
        t += MS(1);
        PsFrame f = fr(t, 1.0, 0);
        closed = ps_window_add(&w, &f, iv, &s);
        if (closed) { CHECK(i == PS_RING - 1, "closed early at %d", i); break; }
    }
    CHECK(closed && s.n == PS_RING, "full ring closes (n %ld)", s.n);
    /* the worst frame carries its top cause */
    ps_window_reset(&w);
    PsFrame a = fr(MS(1), 16.0, 0), b = fr(MS(2), 41.2, 0);
    b.top = PC_TEXPACK_SYNC;
    ps_window_add(&w, &a, iv, &s);
    ps_window_add(&w, &b, iv, &s);
    PsFrame c = fr(MS(2) + iv, 16.0, 0);
    CHECK(ps_window_add(&w, &c, iv, &s), "closes");
    CHECK(NEAR(s.max, 41.2, 1e-9) && s.max_top == PC_TEXPACK_SYNC, "max %f top %d", s.max, s.max_top);
    CHECK(s.late == 1 && s.paced == 3, "late %ld paced %ld", s.late, s.paced);
    CHECK(NEAR(s.hitch, 100.0 * 41.2 / (16.0 + 41.2 + 16.0), 1e-9), "hitch time share %f", s.hitch);
    /* unlimited speed: late and hitch not computed */
    ps_window_reset(&w);
    PsFrame u = fr(MS(1), 5.0, PF_F); u.period_ns = 0; u.late = 0;
    PsFrame u2 = u; u2.t_pres = MS(1) + iv;
    ps_window_add(&w, &u, iv, &s);
    CHECK(ps_window_add(&w, &u2, iv, &s) && s.paced == 0, "unlimited paced 0");

    /* print policy */
    PsPolicy p;
    memset(&p, 0, sizeof p);
    PsStats q; memset(&q, 0, sizeof q);
    q.n = 600; q.fps = 59.98;
    uint64_t tc = MS(10000);
    CHECK(ps_policy_print(&p, &q, tc, 0), "first window prints");
    tc += MS(10000);
    CHECK(!ps_policy_print(&p, &q, tc, 0), "clean, same fps: quiet");
    q.fps = 59.2; tc += MS(10000);
    CHECK(!ps_policy_print(&p, &q, tc, 0), "fps change under 1: quiet");
    q.fps = 58.97; tc += MS(10000);
    CHECK(ps_policy_print(&p, &q, tc, 0), "fps change of 1 or more prints");
    tc += MS(10000);
    q.late = 1;
    CHECK(ps_policy_print(&p, &q, tc, 0), "late prints");
    q.late = 0; q.gt33 = 1; tc += MS(10000);
    CHECK(ps_policy_print(&p, &q, tc, 0), ">33 prints");
    q.gt33 = 0; q.nx = 3; tc += MS(10000);
    CHECK(ps_policy_print(&p, &q, tc, 0), "a window after a discontinuity prints");
    q.nx = 0;
    uint64_t last = tc;
    for (int i = 0; i < 5; i++) { tc += MS(10000); CHECK(!ps_policy_print(&p, &q, tc, 0), "quiet %d", i); }
    tc = last + MS(60000);
    CHECK(ps_policy_print(&p, &q, tc, 0), "heartbeat at 60 s");
    tc += MS(10000);
    CHECK(ps_policy_print(&p, &q, tc, 1), "ALBW_PERF=2 prints every window");
    q.n = 0; tc += MS(60000);
    CHECK(!ps_policy_print(&p, &q, tc, 1), "no included frame prints nothing");
}

/* ------------------------------------------------------------------ exact strings */
static void test_strings(void) {
    char buf[512];
    PsStats s; memset(&s, 0, sizeof s);
    s.n = 600; s.nx = 0; s.fps = 59.98; s.p50 = 16.67; s.p95 = 16.91; s.p99 = 17.42; s.low1 = 55.12;
    s.max = 41.2; s.max_top = PC_TEXPACK_SYNC; s.gt20 = 3; s.gt33 = 1; s.late = 2; s.paced = 600; s.hitch = 0.4;
    s.work99 = 9.8;
    int n = ps_format_summary(buf, sizeof buf, 120, &s, "soft+vsync", 100, 0);
    const char *want = "perf: t=120 n=600 fps=59.98 p50=16.67 p95=16.91 p99=17.42 low1=55.12 max=41.20(texpack_sync) "
                       ">20=3 >33=1 late=2 hitch=0.4% work99=9.80 x=0 mode=soft+vsync";
    CHECK(!strcmp(buf, want), "summary\n got  %s\n want %s", buf, want);
    CHECK(n == (int)strlen(want) && n <= 160, "summary length %d", n);
    /* suffixes: speed, software GL; speed 0: late / hitch '-' */
    s.paced = 0;
    ps_format_summary(buf, sizeof buf, 7, &s, "unlimited", 0, 1);
    CHECK(strstr(buf, " late=- hitch=- ") && strstr(buf, " mode=unlimited speed=0 gpu=sw") &&
          buf[strlen(buf) - 1] != ' ', "speed 0 suffixes: %s", buf);
    /* worst case stays within 220 bytes */
    PsStats wc; memset(&wc, 0, sizeof wc);
    wc.n = PS_RING; wc.nx = 99999; wc.fps = 9999.99; wc.p50 = wc.p95 = wc.p99 = wc.work99 = 1999.99; wc.low1 = 9999.99;
    wc.max = 99999.99; wc.max_top = PC_TEXPACK_DRAIN; wc.gt20 = wc.gt33 = wc.late = wc.paced = PS_RING; wc.hitch = 100.0;
    n = ps_format_summary(buf, sizeof buf, 999999, &wc, "legacy-vsync-lock", 1000, 1);
    CHECK(n > 0 && n <= 220 && strlen(buf) <= 220, "worst-case summary %d bytes: %s", n, buf);
    /* total line */
    s.paced = 600;
    n = ps_format_total(buf, sizeof buf, 3600, &s, "vsync-lock", 3.21, 180.4);
    want = "perf: total t=3600 n=600 fps=59.98 p50=16.67 p95=16.91 p99=17.42 low1=55.12 max=41.20(texpack_sync) "
           ">20=3 >33=1 late=2 hitch=0.4% work99=9.80 x=0 mode=vsync-lock self=3.21us/frame selfmax=180us";
    CHECK(!strcmp(buf, want), "total\n got  %s\n want %s", buf, want);
    /* slow-frame line */
    PsFrame f; memset(&f, 0, sizeof f);
    f.frame = 1234; f.frame_ms = 92.0; f.busy_ms = 86.1; f.wait_ms = 5.9; f.swap_ms = 1.2; f.pace_ms = 4.7;
    /* the SPEC 4.7 example, consistent (Codex round 5): the render components (inclusive) sum to render, the
     * render causes (exclusive: exec's self time is 74.00 - 70.20 - 2.10 - 0.60 - 0.30) sum to render too, and
     * render + blocked + game = busy */
    f.render_ms = 77.4; f.comp_ms[PS_EXEC] = 74.0; f.comp_ms[PS_FRAME_END] = 2.1; f.comp_ms[PS_COMPOSITE] = 0.9;
    f.comp_ms[PS_SCANOUT] = 0.4; f.blocked_ms = 0.4; f.cause_ms[PC_WAIT_SYNC] = 0.4; f.cause_ms[PC_GAME] = 8.3;
    f.cause_ms[PC_SWAP] = 1.2; f.cause_ms[PC_PACE] = 4.7;
    f.cause_ms[PC_TEXPACK_SYNC] = 70.2; f.cause_ms[PC_TEX_DECODE] = 2.1; f.cause_ms[PC_TEX_UPLOAD] = 0.6;
    f.cause_ms[PC_SHADER] = 0.3; f.cause_ms[PC_EXEC] = 0.8; f.cause_ms[PC_FRAME_END] = 2.1; f.cause_ms[PC_COMPOSITE] = 0.9;
    f.cause_ms[PC_SCANOUT] = 0.4; f.cause_ms[PC_TEXPACK_DRAIN] = 0.04;
    {
        double comp = 0, rc = 0;
        for (int k = 0; k < 4; k++) comp += f.comp_ms[k];
        for (int c = 0; c < PC_RENDER_N; c++) if (c != PC_TEXPACK_DRAIN) rc += f.cause_ms[c];
        CHECK(NEAR(comp, f.render_ms, 1e-9) && NEAR(rc, f.render_ms, 1e-9) &&
              NEAR(f.render_ms + f.blocked_ms + f.cause_ms[PC_GAME], f.busy_ms, 1e-9), "SPEC example sums %f %f", comp, rc);
    }
    f.top = PC_TEXPACK_SYNC; f.tex_n = 3; f.shader_c = 0; f.shader_b = 1;
    f.romfs_n = 12; f.romfs_kb = 340; f.romfs_ms = 1.2; f.area_prev = PS_AREA(3, 12); f.area = PS_AREA(3, 14);
    ps_format_frame_ms(buf, sizeof buf, &f);
    want = "frame-ms: f=1234 92.00 ms: busy 86.10 (render 77.40: exec 74.00 frame_end 2.10 composite 0.90 scanout 0.40; "
           "blocked 0.40: sync 0.40; game 8.30) wait 5.90 (swap 1.20 pace 4.70) | top texpack_sync 70.20 | "
           "texpack_sync 70.20 tex_decode 2.10 frame_end 2.10 composite 0.90 exec 0.80 tex_upload 0.60 scanout 0.40 "
           "shader 0.30 | tex 3 shader 0c/1b | romfs 12 340KB 1.20 (main 0.00) | area 3:12->3:14";
    CHECK(!strcmp(buf, want), "frame-ms\n got  %s\n want %s", buf, want);
    /* other wait, parallel worker, overlap, no area, nothing blocked */
    memset(&f, 0, sizeof f);
    f.frame = 7; f.frame_ms = 40; f.busy_ms = 4; f.wait_ms = 36; f.swap_ms = 30; f.pace_ms = 1;
    f.cause_ms[PC_WAIT_OTHER] = 5; f.cause_ms[PC_SWAP] = 30; f.cause_ms[PC_PACE] = 1; f.cause_ms[PC_GAME] = 4;
    f.top = PC_SWAP; f.texpack_worker_ms = 3.25; f.flags = PF_O; f.area_prev = -1; f.area = -1;
    ps_format_frame_ms(buf, sizeof buf, &f);
    want = "frame-ms: f=7 40.00 ms: busy 4.00 (render 0.00: exec 0.00 scanout 0.00 composite 0.00 frame_end 0.00; "
           "blocked 0.00; game 4.00) wait 36.00 (swap 30.00 pace 1.00 other 5.00) | top swap 30.00 | none | "
           "tex 0 shader 0c/0b | romfs 0 0KB 0.00 (main 0.00) | texpack_worker 3.25 (parallel) | area - | overlap";
    CHECK(!strcmp(buf, want), "frame-ms 2\n got  %s\n want %s", buf, want);
    /* review round 5 (finding 3): the area-change marker, printed at every change whatever the frame time */
    memset(&f, 0, sizeof f);
    f.frame = 3526; f.frame_ms = 16.6; f.area_prev = PS_AREA(1, 17); f.area = PS_AREA(0, 15); f.flags = PF_A;
    n = ps_format_area_marker(buf, sizeof buf, &f);
    CHECK(!strcmp(buf, "perf: area 1:17->0:15 f=3526") && n == (int)strlen(buf), "area marker: %s", buf);
    f.area_prev = PS_AREA(-1, 300); f.area = PS_AREA(12, -2); f.frame = 2147483647L; f.flags = PF_A | PF_X;
    n = ps_format_area_marker(buf, sizeof buf, &f);
    CHECK(!strcmp(buf, "perf: area -1:300->12:-2 f=2147483647") && n == (int)strlen(buf), "area marker 2: %s", buf);
    f.flags = 0;
    n = ps_format_area_marker(buf, sizeof buf, &f);
    CHECK(n == 0 && buf[0] == 0, "no change, no marker: %d '%s'", n, buf);
    memset(&f, 0, sizeof f);
    f.frame = 7; f.frame_ms = 40; f.busy_ms = 4; f.wait_ms = 36; f.swap_ms = 30; f.pace_ms = 1;
    f.cause_ms[PC_WAIT_OTHER] = 5; f.cause_ms[PC_SWAP] = 30; f.cause_ms[PC_PACE] = 1; f.cause_ms[PC_GAME] = 4;
    f.top = PC_SWAP; f.texpack_worker_ms = 3.25; f.flags = PF_O; f.area_prev = -1; f.area = -1;
    /* Codex round 5: a fully populated slow-frame line (every render cause, every blocked kind, core_wait and
     * other, the worker, an area change, four-digit ms) fits perf.c's line buffer with room for the newline
     * perf_emit adds, so neither the area tag nor any byte is cut (perf.c formats into PS_LINE_MAX - 1) */
    {
        PsFrame w; memset(&w, 0, sizeof w);
        w.frame = 2147483647L; w.frame_ms = 9999.99; w.busy_ms = 9999.99; w.wait_ms = 9999.99; w.swap_ms = 9999.99;
        w.pace_ms = 9999.99; w.render_ms = 9999.99; w.blocked_ms = 9999.99;
        for (int k = 0; k < 4; k++) w.comp_ms[k] = 9999.99;
        for (int c = 0; c < PC_N; c++) w.cause_ms[c] = 9999.99;
        w.top = PC_TEXPACK_DRAIN; w.tex_n = 4294967295u; w.shader_c = w.shader_b = 4294967295u;
        w.romfs_n = w.romfs_kb = 4294967295u; w.romfs_ms = 9999.99; w.texpack_worker_ms = 9999.99;
        w.area_prev = PS_AREA(-128, -32768); w.area = PS_AREA(-127, -32767); w.flags = PF_A | PF_O;
        char big[4096];
        int len = ps_format_frame_ms(big, sizeof big, &w);
        CHECK(len + 2 <= PS_LINE_MAX, "worst-case frame-ms line %d bytes + newline + NUL over PS_LINE_MAX %d", len,
              PS_LINE_MAX);
        CHECK(len > 0 && strstr(big, "| area -128:-32768->-127:-32767 | overlap") != NULL, "worst case: %s", big);
    }
    memset(&f, 0, sizeof f);
    f.frame = 7; f.frame_ms = 40; f.busy_ms = 4; f.wait_ms = 36; f.swap_ms = 30; f.pace_ms = 1;
    f.cause_ms[PC_WAIT_OTHER] = 5; f.cause_ms[PC_SWAP] = 30; f.cause_ms[PC_PACE] = 1; f.cause_ms[PC_GAME] = 4;
    f.top = PC_SWAP; f.texpack_worker_ms = 3.25; f.flags = PF_O; f.area_prev = -1; f.area = -1;
    /* the core wait, between pace and other (review round 5) */
    f.wait_ms = 40; f.cause_ms[PC_CORE_WAIT] = 4; f.cause_ms[PC_WAIT_OTHER] = 5; f.frame_ms = 44;
    ps_format_frame_ms(buf, sizeof buf, &f);
    CHECK(strstr(buf, " wait 40.00 (swap 30.00 pace 1.00 core_wait 4.00 other 5.00) | top swap 30.00 |") != NULL,
          "frame-ms core_wait: %s", buf);
}

int main(void) {
    test_percentiles();
    test_stats();
    test_helpers();
    test_self();
    test_counters();
    test_histogram();
    test_scopes();
    test_frames();
    test_pacer_period();
    test_attribution();
    test_pace_cause();
    test_core_wait();
    test_render_component();
    test_windows();
    test_strings();
    printf("perfstats_test: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail != 0;
}
