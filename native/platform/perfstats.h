/* perfstats.h: the pure part of the performance metrics (docs/specs/SPEC-perf-metrics.md 4.1-4.4, 4.7):
 * window statistics, the session histogram, the frame record with its exclusive per-cause attribution, the
 * scope stack, the discontinuity / window state machine, the print policy and the exact output strings.
 * No clock, no I/O, no allocation, no globals: native/platform/perf.c feeds it timestamps (plat_ticks_ns)
 * and prints what it formats; native/platform/test/perfstats_test.c feeds it event sequences.
 * Every function is static inline (header-only, like pacing.h). */
#ifndef ALBW_PERFSTATS_H
#define ALBW_PERFSTATS_H

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "perf.h"   /* PS_* scope ids */

/* ------------------------------------------------------------------ causes and flags */
/* per-frame exclusive causes (4.4): the busy causes (shader .. game), then the wait-side components. The render
 * components' own self time is one cause per component (exec .. frame_end, in PS_EXEC.. order), so top names the
 * one that stalled (review round 5; it was one "render_other") */
enum {
    PC_SHADER, PC_TEX_DECODE, PC_TEX_UPLOAD, PC_TEXPACK_SYNC, PC_TEXPACK_DRAIN,                    /* render */
    PC_EXEC, PC_SCANOUT, PC_COMPOSITE, PC_FRAME_END,                                               /* render self */
    PC_GFX_WAIT, PC_WAIT_SYNC, PC_SLEEP, PC_SCHED, PC_SWAP0, PC_ROMFS_MAIN,                        /* blocked */
    PC_GAME,                                                                                       /* derived */
    PC_SWAP, PC_PACE, PC_CORE_WAIT, PC_WAIT_OTHER,                                                 /* wait */
    PC_N
};
#define PC_RENDER_N (PC_FRAME_END + 1)
_Static_assert(PC_FRAME_END - PC_EXEC == PS_FRAME_END - PS_EXEC && PS_EXEC == 0, "render self causes follow PS_EXEC..");
static const char *const ps_cause_name[PC_N] = {
    "shader", "tex_decode", "tex_upload", "texpack_sync", "texpack_drain", "exec", "scanout", "composite", "frame_end",
    "gfx_wait", "wait_sync", "sleep", "sched", "swap0", "romfs_main", "game", "swap", "pace", "core_wait",
    "wait_other"};
/* the main thread's os.c wait totals (albw_os_main_waits order) */
enum { PS_W_SYNC, PS_W_SLEEP, PS_W_SCHED };
/* frame flags (4.7; Phase 1a sets X, V, O, A, F) */
enum { PF_X = 1u, PF_V = 2u, PF_O = 4u, PF_A = 8u, PF_F = 16u };

/* area: course (s8) and scene (low 16 bits of the s32) packed in an int32; -1 = unknown */
#define PS_AREA(c, s) ((int32_t)(((uint32_t)(uint8_t)(c) << 16) | (uint32_t)(uint16_t)(s)))
#define PS_AREA_COURSE(a) ((int)(int8_t)(((uint32_t)(a) >> 16) & 0xFFu))
#define PS_AREA_SCENE(a) ((int)(int16_t)((uint32_t)(a) & 0xFFFFu))

#define PS_DEPTH 8        /* scope stack depth; deeper pushes are charged to the parent */
#define PS_RING 4096      /* samples per summary window; a full ring closes the window early */
#define PS_LINE_MAX 1024  /* perf.c's output line buffer: the worst-case frame-ms line is about 700 bytes */
#define PS_HBINS 3901     /* session histogram: 2000 x 0.05 ms to 100 ms, 1900 x 1 ms to 2000 ms, overflow */

static inline uint32_t ps_d32(uint32_t now, uint32_t then) { return now - then; }   /* unsigned-wrap delta */
static inline double ps_ms(uint64_t ns) { return (double)ns / 1e6; }

/* ------------------------------------------------------------------ environment parse (4.8) */
/* unset or empty: def; base-10 integer in [lo, hi]: it; anything else: def and *bad = 1 */
static inline long ps_env_long(const char *s, long lo, long hi, long def, int *bad) {
    if (!s || !*s) return def;
    char *e = NULL;
    long v = strtol(s, &e, 10);
    if (e == s || *e || v < lo || v > hi) {
        if (bad) *bad = 1;
        return def;
    }
    return v;
}

/* ------------------------------------------------------------------ percentiles and window statistics */
static inline int ps_cmp_d(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}
/* linear interpolation between closest ranks (numpy's default, "type 7") over sorted x[0..n-1] */
static inline double ps_pct(const double *x, int n, double q) {
    if (n <= 0) return 0.0;
    if (n == 1) return x[0];
    double h = (double)(n - 1) * q;
    int i = (int)h;
    if (i >= n - 1) return x[n - 1];
    return x[i] + (h - (double)i) * (x[i + 1] - x[i]);
}

typedef struct {
    long n, nx;              /* included and excluded frames */
    double fps;              /* N * 1000 / sum: time-weighted */
    double p50, p95, p99;    /* ms */
    double low1;             /* 1% low (avg): 1000 / mean{x >= p99} */
    double max;              /* ms */
    int max_top;             /* the worst frame's top cause (PC_*) */
    long gt20, gt33;         /* x > 20.0, x > 33.333 */
    long late, paced;        /* frames over 1.5 P; frames with a P at all (0: unlimited, late / hitch print '-') */
    double hitch;            /* % of the time in late frames */
    double work99;           /* p99 of busy - blocked */
} PsStats;

/* the order-free statistics of x[0..n-1] (sorted in place) and the p99 of w[0..n-1] (sorted in place) */
static inline void ps_stats(double *x, double *w, int n, PsStats *s) {
    memset(s, 0, sizeof *s);
    s->max_top = PC_GAME;
    if (n <= 0) return;
    double sum = 0.0;
    for (int i = 0; i < n; i++) {
        sum += x[i];
        if (x[i] > 20.0) s->gt20++;
        if (x[i] > 33.333) s->gt33++;
    }
    qsort(x, (size_t)n, sizeof *x, ps_cmp_d);
    qsort(w, (size_t)n, sizeof *w, ps_cmp_d);
    s->n = n;
    s->fps = sum > 0.0 ? (double)n * 1000.0 / sum : 0.0;
    s->p50 = ps_pct(x, n, 0.50);
    s->p95 = ps_pct(x, n, 0.95);
    s->p99 = ps_pct(x, n, 0.99);
    double tail = 0.0;
    int nt = 0;
    for (int i = n - 1; i >= 0 && x[i] >= s->p99; i--) { tail += x[i]; nt++; }
    s->low1 = nt && tail > 0.0 ? 1000.0 / (tail / nt) : 0.0;
    s->max = x[n - 1];
    s->work99 = ps_pct(w, n, 0.99);
}

/* ------------------------------------------------------------------ session histogram (4.2) */
static inline int ps_hist_bin(double ms) {
    if (!(ms > 0.0)) return 0;
    if (ms < 100.0) return (int)(ms / 0.05);
    if (ms < 2000.0) return 2000 + (int)(ms - 100.0);
    return PS_HBINS - 1;
}
static inline double ps_hist_lo(int b) { return b < 2000 ? b * 0.05 : b < PS_HBINS - 1 ? 100.0 + (b - 2000) : 2000.0; }
static inline double ps_hist_width(int b, double max) {
    return b < 2000 ? 0.05 : b < PS_HBINS - 1 ? 1.0 : (max > 2000.0 ? max - 2000.0 : 0.0);
}
/* the estimated value of the sample of rank r (0-based) of n: samples spread evenly inside their bin, never
 * above the recorded max, and the top rank (n - 1) is the max itself (its exact duration is known) */
static inline double ps_hist_rank(const uint32_t *h, long n, long r, double max) {
    if (r >= n - 1) return max;
    long cum = 0;
    for (int b = 0; b < PS_HBINS; b++) {
        if (!h[b]) continue;
        if (r < cum + (long)h[b]) {
            double v = ps_hist_lo(b) + ((double)(r - cum) + 0.5) / h[b] * ps_hist_width(b, max);
            return v < max ? v : max;
        }
        cum += h[b];
    }
    return max;
}
/* type-7 percentile from the histogram: precision is the bin width */
static inline double ps_hist_pct(const uint32_t *h, long n, double q, double max) {
    if (n <= 0) return 0.0;
    double k = (double)(n - 1) * q;
    long i = (long)k;
    double a = ps_hist_rank(h, n, i, max);
    if (i >= n - 1) return a;
    return a + (k - (double)i) * (ps_hist_rank(h, n, i + 1, max) - a);
}
/* 1% low (avg) from the histogram: 1000 / mean of the samples at or above the type-7 p99, chosen by rank (the
 * ranks above floor((n-1) * 0.99), and that rank too when p99 falls on it), each valued like ps_hist_rank. By
 * rank, not by value, so the tail always holds the right number of samples: prorating the bin that holds p99
 * by value missed by a fraction of a sample, which with a few long frames in the tail moved the mean by
 * several percent. Frames tied exactly at p99 cannot be told apart in a bin: the tail keeps only its share
 * of them (the window's exact formula takes them all). The top rank is the recorded max and no estimate
 * exceeds it (as ps_hist_rank), so one long stall in the tail counts at its exact duration. */
static inline double ps_hist_low1(const uint32_t *h, long n, double max) {
    if (n <= 0) return 0.0;
    double k = (double)(n - 1) * 0.99;
    long i = (long)k;
    long cnt = n - (k > (double)i ? i + 1 : i);
    double sum = 0.0;
    long need = cnt;
    int top = 1;
    for (int b = PS_HBINS - 1; b >= 0 && need > 0; b--) {
        if (!h[b]) continue;
        long t = (long)h[b] < need ? (long)h[b] : need;
        double lo = ps_hist_lo(b), w = ps_hist_width(b, max);
        if (top) {
            /* the bin holding the max (only its estimates can pass it): its top sample is the max, the
             * others at lo + (j + 0.5) / h[b] * w capped at the max; at most cnt (1 % of n) iterations */
            sum += max;
            for (long j = (long)h[b] - t; j < (long)h[b] - 1; j++) {
                double v = lo + ((double)j + 0.5) / h[b] * w;
                sum += v < max ? v : max;
            }
            top = 0;
        } else {
            /* the top t of the bin's h[b] samples, at lo + (j + 0.5) / h[b] * w for j = h[b] - t .. h[b] - 1 */
            sum += (double)t * lo + w / h[b] * ((double)t * (2.0 * h[b] - (double)t) / 2.0);
        }
        need -= t;
    }
    return sum > 0.0 ? 1000.0 / (sum / (double)cnt) : 0.0;
}

/* ------------------------------------------------------------------ scope stack (4.3) */
typedef struct {
    int id[PS_DEPTH];
    uint64_t t0[PS_DEPTH];               /* inclusive start (moved to each cut) */
    unsigned char outer[PS_DEPTH];       /* a render component with no render component around it */
    int depth, overflow;
    uint64_t last;                       /* the last charge boundary */
    uint64_t excl[PS_N];                 /* self time per scope id since the last take */
    uint64_t incl[4];                    /* inclusive time of outermost render components (PS_EXEC..PS_FRAME_END) */
    uint32_t errors;                     /* mismatched pops */
} PsScopes;

static inline void ps_scope_reset(PsScopes *s) { memset(s, 0, sizeof *s); }
static inline int ps_is_render(int id) { return id >= PS_EXEC && id <= PS_FRAME_END; }
static inline void ps_scope_charge(PsScopes *s, uint64_t t) {
    if (t <= s->last) return;
    if (s->depth > 0) s->excl[s->id[s->depth - 1]] += t - s->last;
    s->last = t;
}
static inline void ps_scope_push(PsScopes *s, int id, uint64_t t) {
    if (id < 0 || id >= PS_N) { s->errors++; return; }
    if (s->depth >= PS_DEPTH) { s->overflow++; return; }   /* charged to the parent */
    ps_scope_charge(s, t);
    int outer = ps_is_render(id);
    for (int i = 0; i < s->depth && outer; i++) if (ps_is_render(s->id[i])) outer = 0;
    s->id[s->depth] = id;
    s->t0[s->depth] = t;
    s->outer[s->depth] = (unsigned char)outer;
    s->depth++;
}
static inline void ps_scope_pop(PsScopes *s, int id, uint64_t t) {
    if (s->overflow) { s->overflow--; return; }
    int k = s->depth - 1;
    while (k >= 0 && s->id[k] != id) k--;
    if (k < 0) { s->errors++; return; }   /* not open: ignored */
    if (k != s->depth - 1) s->errors++;   /* scopes left open inside it close with it */
    while (s->depth > k) {
        ps_scope_charge(s, t);
        int d = --s->depth;
        if (s->outer[d] && t > s->t0[d]) s->incl[s->id[d]] += t - s->t0[d];
    }
}
/* charge the open scopes up to t, copy the totals out and zero them (the stack stays open from t) */
static inline void ps_scope_take(PsScopes *s, uint64_t t, uint64_t excl[PS_N], uint64_t incl[4]) {
    ps_scope_charge(s, t);
    for (int d = 0; d < s->depth; d++) {
        if (s->outer[d] && t > s->t0[d]) s->incl[s->id[d]] += t - s->t0[d];
        s->t0[d] = t;
    }
    memcpy(excl, s->excl, sizeof s->excl);
    memcpy(incl, s->incl, sizeof s->incl);
    memset(s->excl, 0, sizeof s->excl);
    memset(s->incl, 0, sizeof s->incl);
}

/* ------------------------------------------------------------------ frame record (4.1, 4.4) */
typedef struct {
    long frame;                     /* g_plat_frames of this present */
    uint64_t os_wait_ns[3];         /* main-thread os.c waits inside busy (PS_W_*) */
    uint64_t romfs_main_ns;         /* main-thread RomFS reads inside busy */
    uint64_t romfs_ns;              /* RomFS reads on any thread since the last present */
    uint32_t romfs_n, romfs_kb;
    uint64_t texpack_worker_ns;     /* texpack worker lookups since the last present (parallel) */
    uint32_t tex_n;                 /* textures uploaded since the last present */
    uint64_t period_ns;             /* the pacer's period P; 0 = unlimited */
    int speed;                      /* Debug > Speed percent */
    int32_t area;                   /* PS_AREA or -1 */
} PsIn;

typedef struct {
    long frame;
    uint64_t t_pres;
    double frame_ms, busy_ms, wait_ms, swap_ms, pace_ms;
    double render_ms;               /* inclusive wall time of the outermost render components */
    double comp_ms[4];              /* exec, scanout, composite, frame_end (inclusive) */
    double blocked_ms;              /* gfx_wait + wait_sync + sleep + sched + swap0 + romfs_main */
    double work_ms;                 /* busy - blocked */
    double cause_ms[PC_N];          /* exclusive */
    double texpack_worker_ms, romfs_ms;
    uint32_t shader_c, shader_b, tex_n, romfs_n, romfs_kb;
    int32_t area_prev, area;
    unsigned flags;
    int top;                        /* PC_* */
    uint64_t period_ns;
    int late;                       /* frame_ms > 1.5 P (P > 0) */
} PsFrame;

/* the top cause over the whole frame: every cause but game, which qualifies only above half of busy, and pace,
 * which qualifies only when the pacer slept longer than the period it paced with (period_ms; 0 = unlimited).
 * A sleep of at most P is the pacer doing its job (the frame was on time, or it waits for the next vsync slot
 * after an overrun) and would otherwise outrank every busy cause of a slow frame (review round 5) */
static inline int ps_top_cause(const double c[PC_N], double busy_ms, double period_ms) {
    int top = -1;
    for (int i = 0; i < PC_N; i++) {
        if (i == PC_GAME && !(c[i] > busy_ms * 0.5)) continue;
        if (i == PC_PACE && !(c[i] > period_ms)) continue;
        if (top < 0 || c[i] > c[top]) top = i;
    }
    return top < 0 ? PC_GAME : top;
}

typedef struct {
    PsScopes sc;
    int have_prev;                  /* a primary present was seen */
    uint64_t t_pres_prev;           /* its stamp */
    uint64_t t_start;               /* this frame's start (end of plat_end_frame); 0 = not seen */
    uint64_t swap_prev_ns, pace_prev_ns;   /* primary swap and frame_pace of the previous present */
    uint64_t core_prev_ns;          /* the app-core reacquire (albw_sched_block_end) before this frame's start */
    int paced;                      /* frame_pace ran since the last present: the two below are its own */
    uint64_t pace_period_ns;        /* the period that pacer used (0 = unlimited) */
    int pace_speed;                 /* and its Debug > Speed percent */
    uint32_t shader_c, shader_b;    /* shader programs finished since the frame start */
    unsigned pend;                  /* flags for the frame in progress (X, V) */
    int32_t area_prev;
} PsFrameState;

static inline void ps_frame_init(PsFrameState *f) {
    memset(f, 0, sizeof *f);
    f->area_prev = -1;
}
static inline void ps_frame_scope_push(PsFrameState *f, int id, uint64_t t) { ps_scope_push(&f->sc, id, t); }
static inline void ps_frame_scope_pop(PsFrameState *f, int id, uint64_t t) { ps_scope_pop(&f->sc, id, t); }
static inline void ps_frame_discontinuity(PsFrameState *f) { f->pend |= PF_X; }
static inline void ps_frame_saved(PsFrameState *f) { f->pend |= PF_X | PF_V; }
/* a state load: the stack the loading process had open is gone (the saving process's stack runs on) */
static inline void ps_frame_loaded(PsFrameState *f) {
    ps_scope_reset(&f->sc);
    f->pend |= PF_X | PF_V;
    f->t_start = 0;
}
static inline void ps_frame_shader(PsFrameState *f, int binary) {
    if (binary) f->shader_b++;
    else f->shader_c++;
}
/* the frame's work starts (after albw_sched_block_end): what the scopes charged since the present (the
 * wait part: swap, menu, pacing) is dropped */
static inline void ps_frame_start(PsFrameState *f, uint64_t t) {
    uint64_t ex[PS_N], in[4];
    ps_scope_take(&f->sc, t, ex, in);
    f->t_start = t;
    f->shader_c = f->shader_b = 0;
}
/* the wait to get the app core back (albw_sched_block_end) after the swap and pacing, just before the frame
 * start: core_wait, its own wait-side cause (another game thread holds the core, e.g. reading a new area) */
static inline void ps_frame_core_waited(PsFrameState *f, uint64_t ns) { f->core_prev_ns = ns; }
static inline void ps_frame_swapped(PsFrameState *f, uint64_t t) {
    f->swap_prev_ns = f->have_prev && t > f->t_pres_prev ? t - f->t_pres_prev : 0;
}
/* frame_pace returned: its duration, and the period P and speed it paced this interval with. The interval
 * that ends at the next present is judged by them (late = 1.5 P, flag F), not by a setting changed after the
 * pacer ran (an ALBW_ROUTE "speed" step in the input pump, the Debug menu) */
static inline void ps_frame_paced(PsFrameState *f, uint64_t ns, uint64_t period_ns, int speed) {
    f->pace_prev_ns = ns;
    f->paced = 1;
    f->pace_period_ns = period_ns;
    f->pace_speed = speed;
}

/* the primary present (immediately before the swap): frame n's record. in->period_ns / in->speed (the live
 * setting) apply only when no frame_pace ran since the last present */
static inline void ps_frame_present(PsFrameState *f, uint64_t t, const PsIn *in, PsFrame *o) {
    uint64_t ex[PS_N], inc[4];
    ps_scope_take(&f->sc, t, ex, inc);
    uint64_t period_ns = f->paced ? f->pace_period_ns : in->period_ns;
    int speed = f->paced ? f->pace_speed : in->speed;
    memset(o, 0, sizeof *o);
    o->frame = in->frame;
    o->t_pres = t;
    o->flags = f->pend;
    o->period_ns = period_ns;
    o->area = in->area;
    o->area_prev = f->area_prev;
    if (in->area != -1 && f->area_prev != -1 && in->area != f->area_prev) o->flags |= PF_A;
    if (speed != 100) o->flags |= PF_F;
    int start_ok = f->t_start && f->have_prev && f->t_start >= f->t_pres_prev && f->t_start <= t;
    if (!f->have_prev || !start_ok) o->flags |= PF_X;
    uint64_t frame_ns = f->have_prev && t > f->t_pres_prev ? t - f->t_pres_prev : 0;
    uint64_t busy_ns = start_ok ? t - f->t_start : 0;
    uint64_t wait_ns = frame_ns - busy_ns;
    o->frame_ms = ps_ms(frame_ns);
    o->busy_ms = ps_ms(busy_ns);
    o->wait_ms = ps_ms(wait_ns);
    o->swap_ms = ps_ms(f->swap_prev_ns);
    o->pace_ms = ps_ms(f->pace_prev_ns);
    uint64_t sp = f->swap_prev_ns + f->pace_prev_ns + f->core_prev_ns;
    o->cause_ms[PC_SWAP] = o->swap_ms;
    o->cause_ms[PC_PACE] = o->pace_ms;
    o->cause_ms[PC_CORE_WAIT] = ps_ms(f->core_prev_ns);
    o->cause_ms[PC_WAIT_OTHER] = ps_ms(wait_ns > sp ? wait_ns - sp : 0);
    /* busy causes: scope self times, the os.c waits, main-thread RomFS */
    uint64_t c_ns[PC_GAME] = {0};
    c_ns[PC_SHADER] = ex[PS_SHADER];
    c_ns[PC_TEX_DECODE] = ex[PS_TEX_DECODE];
    c_ns[PC_TEX_UPLOAD] = ex[PS_TEX_UPLOAD];
    c_ns[PC_TEXPACK_SYNC] = ex[PS_TEXPACK_SYNC];
    c_ns[PC_TEXPACK_DRAIN] = ex[PS_TEXPACK_DRAIN];
    for (int k = 0; k < 4; k++) c_ns[PC_EXEC + k] = ex[PS_EXEC + k];   /* each component's self time */
    c_ns[PC_GFX_WAIT] = ex[PS_GFX_WAIT];
    c_ns[PC_WAIT_SYNC] = in->os_wait_ns[PS_W_SYNC];
    c_ns[PC_SLEEP] = in->os_wait_ns[PS_W_SLEEP];
    c_ns[PC_SCHED] = in->os_wait_ns[PS_W_SCHED];
    c_ns[PC_SWAP0] = ex[PS_SWAP0];
    c_ns[PC_ROMFS_MAIN] = in->romfs_main_ns;
    uint64_t sum = 0;
    for (int i = 0; i < PC_GAME; i++) { sum += c_ns[i]; o->cause_ms[i] = ps_ms(c_ns[i]); }
    if (sum > busy_ns) o->flags |= PF_O;   /* a counter overlap: game clamps to 0 */
    o->cause_ms[PC_GAME] = ps_ms(sum < busy_ns ? busy_ns - sum : 0);
    uint64_t blocked = c_ns[PC_GFX_WAIT] + c_ns[PC_WAIT_SYNC] + c_ns[PC_SLEEP] + c_ns[PC_SCHED] + c_ns[PC_SWAP0] +
                       c_ns[PC_ROMFS_MAIN];
    o->blocked_ms = ps_ms(blocked);
    o->work_ms = ps_ms(busy_ns > blocked ? busy_ns - blocked : 0);
    uint64_t render = 0;
    for (int i = 0; i < 4; i++) { o->comp_ms[i] = ps_ms(inc[i]); render += inc[i]; }
    o->render_ms = ps_ms(render);
    o->top = ps_top_cause(o->cause_ms, o->busy_ms, ps_ms(period_ns));
    o->late = period_ns > 0 && frame_ns * 2 > period_ns * 3;
    o->shader_c = f->shader_c;
    o->shader_b = f->shader_b;
    o->tex_n = in->tex_n;
    o->romfs_n = in->romfs_n;
    o->romfs_kb = in->romfs_kb;
    o->romfs_ms = ps_ms(in->romfs_ns);
    o->texpack_worker_ms = ps_ms(in->texpack_worker_ns);
    /* the next frame */
    f->have_prev = 1;
    f->t_pres_prev = t;
    f->t_start = 0;
    f->swap_prev_ns = f->pace_prev_ns = f->core_prev_ns = 0;
    f->paced = 0;
    f->shader_c = f->shader_b = 0;
    f->pend = 0;
    if (in->area != -1) f->area_prev = in->area;
}

/* ------------------------------------------------------------------ counter snapshots (4.3) */
/* the producers' counters as perf.c reads them: albw_os_main_waits (ns), albw_fs_romfs_stats (reads, bytes, us,
 * main-thread us; 32-bit, wrapping), albw_texpack_worker_us (32-bit, wrapping), render_stats().tex_uploads */
typedef struct {
    uint64_t mw[3];
    uint32_t rfs[4];
    uint32_t tpw;
    uint64_t tex;
} PsCounters;
/* frame n's counter inputs: the main thread's waits and RomFS time since the frame start (they lie inside busy),
 * the parallel counters since the last present. Fills only the counter fields of *in. */
static inline void ps_counters_in(const PsCounters *now, const PsCounters *pres, const PsCounters *start, PsIn *in) {
    for (int k = 0; k < 3; k++) in->os_wait_ns[k] = now->mw[k] > start->mw[k] ? now->mw[k] - start->mw[k] : 0;
    in->romfs_main_ns = (uint64_t)ps_d32(now->rfs[3], start->rfs[3]) * 1000u;
    in->romfs_n = ps_d32(now->rfs[0], pres->rfs[0]);
    in->romfs_kb = ps_d32(now->rfs[1], pres->rfs[1]) / 1024u;
    in->romfs_ns = (uint64_t)ps_d32(now->rfs[2], pres->rfs[2]) * 1000u;
    in->texpack_worker_ns = (uint64_t)ps_d32(now->tpw, pres->tpw) * 1000u;
    in->tex_n = (uint32_t)(now->tex - pres->tex);
}

/* ------------------------------------------------------------------ perf.c's own cost (self=, 4.9) */
/* per frame: the present / pace / frame-start hooks' measured work, plus every scope and shader-note hook call
 * on the main thread priced at a cost calibrated once at init (timing each call would double its cost) */
typedef struct {
    uint64_t frame_ns;      /* measured this frame */
    uint32_t events;        /* hook calls this frame */
    double event_ns;        /* calibrated price of one hook call */
    uint64_t sum_ns, max_ns;
    long n;
} PsSelf;
static inline void ps_self_init(PsSelf *s, double event_ns) {
    memset(s, 0, sizeof *s);
    s->event_ns = event_ns > 0.0 ? event_ns : 0.0;
}
static inline void ps_self_add(PsSelf *s, uint64_t ns) { s->frame_ns += ns; }
static inline void ps_self_event(PsSelf *s) { s->events++; }
static inline void ps_self_frame(PsSelf *s) {
    uint64_t f = s->frame_ns + (uint64_t)((double)s->events * s->event_ns + 0.5);
    s->sum_ns += f;
    if (f > s->max_ns) s->max_ns = f;
    s->n++;
    s->frame_ns = 0;
    s->events = 0;
}
static inline double ps_self_mean_us(const PsSelf *s) { return s->n ? (double)s->sum_ns / (double)s->n / 1000.0 : 0.0; }
static inline double ps_self_max_us(const PsSelf *s) { return (double)s->max_ns / 1000.0; }

/* ------------------------------------------------------------------ summary window (4.2) */
typedef struct {
    double x[PS_RING], work[PS_RING];   /* included frame_ms / work_ms */
    int n, nx;
    int have_begin;
    uint64_t t_begin;
    double sum, late_sum, max;
    int max_top;
    long late, paced;
} PsWindow;

/* an empty window; its start is set by the next frame added */
static inline void ps_window_reset(PsWindow *w) {
    w->n = w->nx = 0;
    w->sum = w->late_sum = w->max = 0.0;
    w->max_top = PC_GAME;
    w->late = w->paced = 0;
    w->have_begin = 0;
    w->t_begin = 0;
}
/* add a frame; 1 when the window closed (its statistics in *out; the window starts again at this present) */
static inline int ps_window_add(PsWindow *w, const PsFrame *fr, uint64_t interval_ns, PsStats *out) {
    if (!w->have_begin) { w->have_begin = 1; w->t_begin = fr->t_pres; }
    if (fr->flags & PF_X) { w->nx++; return 0; }
    w->x[w->n] = fr->frame_ms;
    w->work[w->n] = fr->work_ms;
    w->n++;
    w->sum += fr->frame_ms;
    if (fr->period_ns) w->paced++;
    if (fr->late) { w->late++; w->late_sum += fr->frame_ms; }
    if (w->n == 1 || fr->frame_ms > w->max) { w->max = fr->frame_ms; w->max_top = fr->top; }
    if (fr->t_pres - w->t_begin < interval_ns && w->n < PS_RING) return 0;
    ps_stats(w->x, w->work, w->n, out);
    out->nx = w->nx;
    out->max_top = w->max_top;
    out->late = w->late;
    out->paced = w->paced;
    out->hitch = w->sum > 0.0 ? 100.0 * w->late_sum / w->sum : 0.0;
    ps_window_reset(w);   /* tumbling: the next window starts at this present */
    w->have_begin = 1;
    w->t_begin = fr->t_pres;
    return 1;
}

/* ------------------------------------------------------------------ print policy (D3) */
typedef struct {
    int printed;          /* a line was printed this session */
    double last_fps;      /* its fps */
    uint64_t last_t;      /* its window close */
} PsPolicy;

/* first window, after a discontinuity (an excluded frame in it), late or >33 frames, fps 1 or more from the
 * last printed line, or 60 s since it; every = ALBW_PERF=2. A window with no included frame prints nothing */
static inline int ps_policy_print(PsPolicy *p, const PsStats *s, uint64_t t_close, int every) {
    if (s->n <= 0) return 0;
    double d = s->fps - p->last_fps;
    int go = every || !p->printed || s->nx > 0 || s->late > 0 || s->gt33 > 0 || d >= 1.0 || d <= -1.0 ||
             t_close - p->last_t >= 60000000000ull;
    if (!go) return 0;
    p->printed = 1;
    p->last_fps = s->fps;
    p->last_t = t_close;
    return 1;
}

/* ------------------------------------------------------------------ session totals */
typedef struct {
    uint32_t h[PS_HBINS], hw[PS_HBINS];   /* frame_ms, work_ms */
    long n, nx;
    double sum, late_sum, max, maxw;
    int max_top;
    long gt20, gt33, late, paced;
} PsSession;

static inline void ps_session_add(PsSession *s, const PsFrame *f) {
    if (f->flags & PF_X) { s->nx++; return; }
    s->h[ps_hist_bin(f->frame_ms)]++;
    s->hw[ps_hist_bin(f->work_ms)]++;
    if (s->n == 0 || f->frame_ms > s->max) { s->max = f->frame_ms; s->max_top = f->top; }
    if (f->work_ms > s->maxw) s->maxw = f->work_ms;
    s->n++;
    s->sum += f->frame_ms;
    if (f->frame_ms > 20.0) s->gt20++;
    if (f->frame_ms > 33.333) s->gt33++;
    if (f->period_ns) s->paced++;
    if (f->late) { s->late++; s->late_sum += f->frame_ms; }
}
static inline void ps_session_stats(const PsSession *s, PsStats *o) {
    memset(o, 0, sizeof *o);
    o->n = s->n;
    o->nx = s->nx;
    o->max_top = s->max_top;
    if (s->n <= 0) return;
    o->fps = s->sum > 0.0 ? (double)s->n * 1000.0 / s->sum : 0.0;
    o->p50 = ps_hist_pct(s->h, s->n, 0.50, s->max);
    o->p95 = ps_hist_pct(s->h, s->n, 0.95, s->max);
    o->p99 = ps_hist_pct(s->h, s->n, 0.99, s->max);
    o->low1 = ps_hist_low1(s->h, s->n, s->max);
    o->max = s->max;
    o->gt20 = s->gt20;
    o->gt33 = s->gt33;
    o->late = s->late;
    o->paced = s->paced;
    o->hitch = s->sum > 0.0 ? 100.0 * s->late_sum / s->sum : 0.0;
    o->work99 = ps_hist_pct(s->hw, s->n, 0.99, s->maxw);
}

/* ------------------------------------------------------------------ output strings (4.7) */
/* the fields shared by the summary and the total line; returns the length snprintf reports */
static inline int ps_format_fields(char *b, size_t n, const PsStats *s, const char *mode) {
    char late[24], hitch[24];
    if (s->paced > 0) {
        snprintf(late, sizeof late, "%ld", s->late);
        snprintf(hitch, sizeof hitch, "%.1f%%", s->hitch);
    } else {
        snprintf(late, sizeof late, "-");
        snprintf(hitch, sizeof hitch, "-");
    }
    return snprintf(b, n, "n=%ld fps=%.2f p50=%.2f p95=%.2f p99=%.2f low1=%.2f max=%.2f(%s) >20=%ld >33=%ld late=%s "
                    "hitch=%s work99=%.2f x=%ld mode=%s", s->n, s->fps, s->p50, s->p95, s->p99, s->low1, s->max,
                    ps_cause_name[s->max_top >= 0 && s->max_top < PC_N ? s->max_top : PC_GAME], s->gt20, s->gt33,
                    late, hitch, s->work99, s->nx, mode ? mode : "-");
}
/* "perf: t=..." at most 220 bytes (160 before the suffixes for ordinary values); no path, no name */
static inline int ps_format_summary(char *b, size_t n, long t_s, const PsStats *s, const char *mode, int speed, int gpu_sw) {
    char f[256];
    ps_format_fields(f, sizeof f, s, mode);
    char sfx[48] = "";
    int k = 0;
    if (speed != 100) k += snprintf(sfx + k, sizeof sfx - (size_t)k, " speed=%d", speed);
    if (gpu_sw && k >= 0 && (size_t)k < sizeof sfx) snprintf(sfx + k, sizeof sfx - (size_t)k, " gpu=sw");
    size_t cap = n < 221 ? n : 221;   /* 220 bytes + NUL */
    if (!cap) return 0;
    snprintf(b, cap, "perf: t=%ld %s%s", t_s, f, sfx);
    return (int)strlen(b);
}
static inline int ps_format_total(char *b, size_t n, long t_s, const PsStats *s, const char *mode, double self_us,
                                  double selfmax_us) {
    char f[256];
    ps_format_fields(f, sizeof f, s, mode);
    return snprintf(b, n, "perf: total t=%ld %s self=%.2fus/frame selfmax=%.0fus", t_s, f, self_us, selfmax_us);
}

static inline int ps_cat(char *b, size_t n, int o, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static inline int ps_cat(char *b, size_t n, int o, const char *fmt, ...) {
    if (o < 0 || (size_t)o >= n) return o;
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(b + o, n - (size_t)o, fmt, ap);
    va_end(ap);
    return k < 0 ? o : o + k;
}
static inline void ps_area_str(char *b, size_t n, int32_t a) {
    if (a == -1) snprintf(b, n, "-");
    else snprintf(b, n, "%d:%d", PS_AREA_COURSE(a), PS_AREA_SCENE(a));
}
/* the area-change marker, one line at every frame with flag A whatever its frame time (review round 5): a test
 * suite windows the frames after it (the hitches come about 135 frames later). Empty (0) without flag A */
static inline int ps_format_area_marker(char *b, size_t n, const PsFrame *f) {
    if (!n) return 0;
    b[0] = 0;
    if (!(f->flags & PF_A)) return 0;
    char a0[24], a1[24];
    ps_area_str(a0, sizeof a0, f->area_prev);
    ps_area_str(a1, sizeof a1, f->area);
    int k = snprintf(b, n, "perf: area %s->%s f=%ld", a0, a1, f->frame);
    return k < 0 ? 0 : k;
}
/* the ALBW_FRAME_MS line: render components inclusive and largest first; blocked kinds only when nonzero;
 * then the top cause, the render causes (exclusive, largest first, under 0.05 ms omitted), counts, area */
static inline int ps_format_frame_ms(char *b, size_t n, const PsFrame *f) {
    static const char *const comp[4] = {"exec", "scanout", "composite", "frame_end"};
    static const int bk[6] = {PC_GFX_WAIT, PC_WAIT_SYNC, PC_SLEEP, PC_SCHED, PC_SWAP0, PC_ROMFS_MAIN};
    static const char *const bkn[6] = {"gfx_wait", "sync", "sleep", "sched", "swap0", "romfs"};
    int o = 0;
    o = ps_cat(b, n, o, "frame-ms: f=%ld %.2f ms: busy %.2f (render %.2f:", f->frame, f->frame_ms, f->busy_ms, f->render_ms);
    int ord[4] = {0, 1, 2, 3};
    for (int i = 1; i < 4; i++)   /* stable insertion sort, largest first */
        for (int j = i; j > 0 && f->comp_ms[ord[j]] > f->comp_ms[ord[j - 1]]; j--) { int t = ord[j]; ord[j] = ord[j - 1]; ord[j - 1] = t; }
    for (int i = 0; i < 4; i++) o = ps_cat(b, n, o, " %s %.2f", comp[ord[i]], f->comp_ms[ord[i]]);
    o = ps_cat(b, n, o, "; blocked %.2f", f->blocked_ms);
    int first = 1;
    for (int i = 0; i < 6; i++)
        if (f->cause_ms[bk[i]] >= 0.005) { o = ps_cat(b, n, o, "%s %s %.2f", first ? ":" : "", bkn[i], f->cause_ms[bk[i]]); first = 0; }
    o = ps_cat(b, n, o, "; game %.2f) wait %.2f (swap %.2f pace %.2f", f->cause_ms[PC_GAME], f->wait_ms, f->swap_ms, f->pace_ms);
    if (f->cause_ms[PC_CORE_WAIT] >= 0.005) o = ps_cat(b, n, o, " core_wait %.2f", f->cause_ms[PC_CORE_WAIT]);
    if (f->cause_ms[PC_WAIT_OTHER] >= 0.005) o = ps_cat(b, n, o, " other %.2f", f->cause_ms[PC_WAIT_OTHER]);
    int top = f->top >= 0 && f->top < PC_N ? f->top : PC_GAME;
    o = ps_cat(b, n, o, ") | top %s %.2f |", ps_cause_name[top], f->cause_ms[top]);
    int rc[PC_RENDER_N], nr = 0;
    for (int i = 0; i < PC_RENDER_N; i++) if (f->cause_ms[i] >= 0.05) rc[nr++] = i;
    for (int i = 1; i < nr; i++)
        for (int j = i; j > 0 && f->cause_ms[rc[j]] > f->cause_ms[rc[j - 1]]; j--) { int t = rc[j]; rc[j] = rc[j - 1]; rc[j - 1] = t; }
    if (!nr) o = ps_cat(b, n, o, " none");
    for (int i = 0; i < nr; i++) o = ps_cat(b, n, o, " %s %.2f", ps_cause_name[rc[i]], f->cause_ms[rc[i]]);
    o = ps_cat(b, n, o, " | tex %u shader %uc/%ub | romfs %u %uKB %.2f (main %.2f)", f->tex_n, f->shader_c, f->shader_b,
               f->romfs_n, f->romfs_kb, f->romfs_ms, f->cause_ms[PC_ROMFS_MAIN]);
    if (f->texpack_worker_ms >= 0.005) o = ps_cat(b, n, o, " | texpack_worker %.2f (parallel)", f->texpack_worker_ms);
    char a0[24], a1[24];
    ps_area_str(a1, sizeof a1, f->area);
    if (f->area_prev != -1 && f->area != -1 && f->area_prev != f->area) {
        ps_area_str(a0, sizeof a0, f->area_prev);
        o = ps_cat(b, n, o, " | area %s->%s", a0, a1);
    } else o = ps_cat(b, n, o, " | area %s", a1);
    if (f->flags & PF_O) o = ps_cat(b, n, o, " | overlap");
    return o;
}

#endif
