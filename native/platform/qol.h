/* Quality-of-life helpers for the host frontend: the parts with no SDL / GL / game dependency, so a
 * host unit test (native/platform/test/qol_test.c) can drive them on their own. platform.c
 * #includes qol.c; everything here lives in the save-state-excluded platform module.
 *
 *   input record / replay   ALBW_RECORD=<path> writes the frames' input as a script, ALBW_REPLAY=<path>
 *                           plays one back (the ALBW_ROUTE step words wait / hold / press / touch, plus
 *                           "mark X Y Z" position checkpoints that stop a replay that has diverged)
 *   colour vision           daltonization for protanopia / deuteranopia / tritanopia (the CPU
 *                           reference of the composite shader's cvd_adjust, same constants)
 *   settings search         case-insensitive, every word must match one of the row's texts
 *   hold-to-toggle latches  per-button: a press latches the button, the next press releases it
 *   walk                    circle-pad scaling while the Walk key is held
 *   controller light        damage flash / low-health breathing colour for a light bar
 *   bug report helpers      path redaction, report folder name, log rotation
 *   durable writes          fsync a FILE before its rename; stale *.tmp cleanup
 *
 * The colour-vision matrices are the severity-1.0 simulation matrices published by Machado,
 * Oliveira & Fernandes, "A Physiologically-based Model for Simulation of Color Vision Deficiency"
 * (IEEE TVCG 15(6), 2009), for linear Rec.709 RGB. The correction is the classic error-shift
 * daltonization (the colour information a viewer cannot see is moved into the channels they can),
 * followed by restoring the original luminance and compressing toward grey to stay in gamut. */
#ifndef ALBW_QOL_H
#define ALBW_QOL_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* ------------------------------------------------------------------ input record / replay */
typedef struct {
    uint32_t held;          /* KEY_* bits as the game reads them (finalized, after single-screen remaps) */
    int16_t cx, cy;         /* circle pad, -156..156 */
    uint8_t touch;          /* bottom screen touched */
    int16_t tx, ty;         /* touch position, 0..319 / 0..239 */
} QolFrame;

typedef struct {
    QolFrame cur;           /* the run being collected */
    long run;               /* its length in frames (0 = nothing pending) */
} QolRecorder;

void qol_rec_init(QolRecorder *r);
/* Adds one frame. When it ends the pending run, that run's line ("wait N" / "hold ... N ...") is
 * written to out (with '\n') and 1 is returned; 0 = nothing to write yet. */
int qol_rec_push(QolRecorder *r, const QolFrame *f, char *out, size_t cap);
/* Writes the pending run (if any) and clears it: before a mark and at the end of the recording. */
int qol_rec_flush(QolRecorder *r, char *out, size_t cap);
void qol_format_mark(char *out, size_t cap, float x, float y, float z);
/* "A+CDOWN", "-" for none; unknown bits as hex ("0x40000") */
void qol_format_buttons(uint32_t held, char *out, size_t cap);
/* parses "A+CDOWN" / "-" / "0x..." (case-insensitive); -1 = unknown name */
int qol_parse_buttons(const char *s, size_t n, uint32_t *out);

enum { QOL_RP_FRAME = 1, QOL_RP_MARK = 2, QOL_RP_END = 0, QOL_RP_ERROR = -1 };
typedef struct {
    const char *text;       /* the whole script, NUL-terminated (the caller keeps it alive) */
    size_t pos;             /* next line */
    long line;              /* line number of the next step to read (1-based) */
    long step_line;         /* line number of the step just returned (a mark's, for a divergence) */
    QolFrame f;             /* the current step's frame */
    long left;              /* frames of it still to give */
    long gap;               /* then this many empty frames (press / touch release frame) */
    char err[160];
} QolReplay;

void qol_replay_init(QolReplay *r, const char *text);
/* QOL_RP_FRAME: *f is this frame's input. QOL_RP_MARK: mark[] is a checkpoint to compare now (call
 * again for the frame). QOL_RP_END: script done. QOL_RP_ERROR: r->err says why (with the line). */
int qol_replay_next(QolReplay *r, QolFrame *f, float mark[3]);
/* distance in the ground plane and height; 1 = beyond tol */
int qol_mark_diverged(const float want[3], const float got[3], float tol, float *dist);

/* ------------------------------------------------------------------ colour vision */
enum { QOL_CVD_OFF, QOL_CVD_PROTAN, QOL_CVD_DEUTAN, QOL_CVD_TRITAN, QOL_CVD_COUNT };
/* Machado et al. 2009, severity 1.0, rows of the linear-RGB matrix */
#define QOL_CVD_PROTAN_M  0.152286, 1.052583, -0.204868,  0.114503, 0.786281, 0.099216,  -0.003882, -0.048116, 1.051998
#define QOL_CVD_DEUTAN_M  0.367322, 0.860646, -0.227968,  0.280085, 0.672501, 0.047413,  -0.011820, 0.042940, 0.968881
#define QOL_CVD_TRITAN_M  1.255528, -0.076749, -0.178779,  -0.078411, 0.930809, 0.147602,  0.004733, 0.691367, 0.303900
#define QOL_STRV(...) #__VA_ARGS__
#define QOL_XSTRV(...) QOL_STRV(__VA_ARGS__)
/* GLSL of the same correction, cvd_adjust(colour, mode): mode 0 (an unset uniform) is a no-op.
 * mat3() fills columns, so the rows above become columns and "l * m" is the row-major product M l.
 * Everything stays within 0..1 (+ small headroom): mediump-safe. */
#define QOL_CVD_GLSL \
    "float cvd_fit(float v, float y, float t){\n" \
    "  if (v > 1.0) t = min(t, (1.0 - y) / max(v - y, 1e-4));\n" \
    "  if (v < 0.0) t = min(t, y / max(y - v, 1e-4));\n" \
    "  return t;\n" \
    "}\n" \
    "vec3 cvd_adjust(vec3 c, float cvd){\n" \
    "  if (cvd < 0.5) return c;\n" \
    "  vec3 l = pow(max(c, vec3(0.0)), vec3(2.2));\n" \
    "  mat3 m; vec3 e;\n" \
    "  if (cvd < 1.5) m = mat3(" QOL_XSTRV(QOL_CVD_PROTAN_M) ");\n" \
    "  else if (cvd < 2.5) m = mat3(" QOL_XSTRV(QOL_CVD_DEUTAN_M) ");\n" \
    "  else m = mat3(" QOL_XSTRV(QOL_CVD_TRITAN_M) ");\n" \
    "  vec3 err = l - l * m;\n" \
    "  if (cvd < 2.5) e = vec3(0.0, 0.7 * err.r + err.g, 0.7 * err.r + err.b);\n" \
    "  else e = vec3(err.r + 0.7 * err.b, err.g + 0.7 * err.b, 0.0);\n" \
    "  vec3 k = vec3(0.2126, 0.7152, 0.0722);\n" \
    "  vec3 o = l + e; float y = dot(l, k); o += vec3(y - dot(o, k));\n" \
    "  float t = cvd_fit(o.r, y, cvd_fit(o.g, y, cvd_fit(o.b, y, 1.0)));\n" \
    "  o = clamp(vec3(y) + (o - vec3(y)) * t, 0.0, 1.0);\n" \
    "  return pow(o, vec3(1.0 / 2.2));\n" \
    "}\n"
/* rgb: display values 0..1. mode QOL_CVD_OFF returns them unchanged. */
void qol_cvd_apply(int mode, const float in[3], float out[3]);
/* what a viewer with that deficiency sees (linear Machado simulation, display values in and out) */
void qol_cvd_simulate(int mode, const float in[3], float out[3]);
const char *qol_cvd_name(int mode);

/* ------------------------------------------------------------------ settings search */
/* 1 = every whitespace-separated word of query occurs (case-insensitive) in one of fields[0..n) */
int qol_search_match(const char *query, const char *const *fields, int n);

/* ------------------------------------------------------------------ hold-to-toggle */
typedef struct {
    uint32_t latched;       /* buttons the latch holds down */
    uint32_t prev;          /* raw buttons last frame */
    uint32_t need_release;  /* held through a reset: must go up before a press counts */
} QolToggle;
/* raw: the frame's held buttons; mask: the buttons in toggle mode. Returns the held buttons with
 * the toggled ones replaced by their latches. */
uint32_t qol_toggle_apply(QolToggle *t, uint32_t raw, uint32_t mask);
/* drops every latch; buttons still down (raw) must be released before they toggle again */
void qol_toggle_reset(QolToggle *t, uint32_t raw);

/* ------------------------------------------------------------------ walk */
#define QOL_WALK_MIN 30
#define QOL_WALK_MAX 90
#define QOL_WALK_DEFAULT 55
void qol_walk_scale(int16_t *x, int16_t *y, int pct);

/* ------------------------------------------------------------------ volume */
/* 0..100 % slider -> amplitude gain (square law: half way sounds about half as loud) */
float qol_volume_gain(int pct);

/* ------------------------------------------------------------------ controller light */
typedef struct {
    int prev_hp;            /* -1 = no player last frame */
    int flash;              /* damage flash frames left */
    unsigned phase;         /* low-health breathing, frames */
    uint8_t rgb[3];         /* last colour returned */
    int sent;               /* rgb holds a colour already sent */
} QolLed;
#define QOL_LED_FLASH_FRAMES 24
#define QOL_LED_BREATH_FRAMES 96
void qol_led_reset(QolLed *l);
/* one frame: hp / max_hp < 0 = no player; low = in the low-health state. Returns 1 when the colour
 * in l->rgb changed (send it), 0 when it is the one already sent. */
int qol_led_step(QolLed *l, int hp, int max_hp, int low);

/* ------------------------------------------------------------------ bug report / logs */
/* copies in to out, replacing every occurrence of each non-empty secret[i] with repl[i]; ASCII case
 * does not matter (Windows paths and user names are case-insensitive) */
void qol_redact(const char *in, char *out, size_t cap, const char *const *secret, const char *const *repl, int n);
/* "albw-report-YYYYMMDD-HHMMSS" from broken-down local time fields */
void qol_report_name(char *out, size_t cap, int year, int mon, int mday, int hour, int min, int sec);
/* path -> path.1 (an older path.1 is replaced atomically); 1 = rotated, 0 = no log, -1 = failed */
int qol_rotate_log(const char *path);

/* ------------------------------------------------------------------ durable writes */
/* fflush + fsync: the bytes are on disk before the caller renames the temporary over the real file
 * (EINVAL/ENOTSUP from fsync is treated as non-fatal). 0 = ok. Does not close f. */
int qol_fsync_file(FILE *f);
/* removes stale "<path>.tmp.<pid>.<seq>" (dead owner PID on POSIX) and aged legacy "<path>.tmp"
 * files for each of paths[0..n); never unlinks a live writer's temp file. Returns count removed. */
int qol_remove_stale_tmp(const char *const *paths, int n);

/* ------------------------------------------------------------------ startup timing */
/* "startup: rom 12 ms, prewarm 340 ms, first_frame 410 ms" (from t0; a mark of 0 = "-") */
void qol_format_startup(char *out, size_t cap, uint64_t t0, uint64_t rom, uint64_t prewarm, uint64_t first_frame);

#endif
