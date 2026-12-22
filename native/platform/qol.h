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

/* The controller's item strip (ZL / ZR) and bottom menu (SCREEN) are not fully in a recording: their
 * handler (native/sdk albw_menu_input) acts on the game directly before plat_poll hands the input to the
 * recorder (only the touches it makes are recorded, as plain touches), and a replay does not run it.
 * ALBW_RECORD prints QOL_REC_MENU_START when it starts and QOL_REC_MENU_USED (the recorded frame count) the
 * first time either is open while recording. The recording format is unchanged. */
#define QOL_REC_MENU_START "record: warning: the item strip (ZL / ZR) and the bottom menu (SCREEN) are " \
    "not fully recorded; a replay of a run that uses them diverges where they were used"
#define QOL_REC_MENU_USED "record: warning: the item strip or bottom menu was used at recorded frame %ld; " \
    "the recording does not hold all it did, so a replay diverges from here (said once)"
/* 1 the first time it is called with `used` set (print QOL_REC_MENU_USED), else 0; *warned remembers it */
int qol_rec_menu_used(int *warned, int used);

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
/* 1 = every whitespace-separated word of query occurs in one of fields[0..n) (UTF-8), whatever its case and accents:
 * "resolution" finds "Résolution" */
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

/* ------------------------------------------------------------------ save-state thumbnails */
/* slotN.state.png beside slotN.state (qol_plat.c writes it when a save commits, the Esc menu shows
 * it): both screens at half the 3DS resolution, the top over the centred bottom, an RGB8 PNG whose
 * tEXt "albw-thumb" names the state it shows by the FNV-1a 64 digest of the state file's bytes. */
#define QOL_THUMB_ROWS 120                /* rows per screen: half the 3DS height */
#define QOL_THUMB_MAX_W 256               /* widest screen (a 16:9 top is 214) */
#define QOL_PNG_MAX_BYTES (1u << 20)      /* largest PNG the reader accepts */
#define QOL_PNG_MAX_DIM 512               /* largest width / height the reader accepts */
#define QOL_PNG_TEXT_MAX 256              /* largest tEXt chunk the reader accepts */
#define QOL_THUMB_KEY "albw-thumb"
#define QOL_FNV64_INIT 0xcbf29ce484222325ull

/* zlib compress / uncompress, chosen by the caller (qol.c has no zlib); a NULL member = stored
 * deflate blocks. deflate: *dn = capacity in, size out. inflate: *dn = exact size expected; must
 * fill it exactly. 0 = ok. */
typedef struct {
    int (*deflate)(uint8_t *dst, size_t *dn, const uint8_t *src, size_t sn);
    int (*inflate)(uint8_t *dst, size_t *dn, const uint8_t *src, size_t sn);
} QolCodec;

typedef struct { int x, y, w, h; } QolRect;
typedef struct {
    uint64_t digest;        /* FNV-1a 64 of the state file */
    QolRect top, bottom;    /* where each screen is in the image (w = 0: absent) */
} QolThumbMeta;

uint64_t qol_fnv1a64(uint64_t h, const void *p, size_t n);
/* thumbnail width of a w x h screen: round(120 * w / h), 1..QOL_THUMB_MAX_W (0 when w or h <= 0) */
int qol_thumb_width(int w, int h);
/* rgba: sw x sh, rows top first -> rgb: dw x dh (RGB8, rows top first). Area average with exact
 * fractional overlap, in linear light (sRGB transfer), rounded to nearest. 0 = ok. */
int qol_downscale_rgba(const uint8_t *rgba, int sw, int sh, uint8_t *rgb, int dw, int dh);
/* "v1 fnv1a64=<16 hex> top=x,y,w,h bottom=x,y,w,h"; 0 = ok */
int qol_thumb_meta_format(char *out, size_t cap, const QolThumbMeta *m);
/* parses that text; every non-empty rectangle must lie within img_w x img_h and one must exist. 0 = ok */
int qol_thumb_meta_parse(const char *s, int img_w, int img_h, QolThumbMeta *m);
/* RGB8 PNG with one tEXt (key, text), malloc'd into *out (*on bytes). 0 = ok */
int qol_png_encode(const uint8_t *rgb, int w, int h, const char *key, const char *text, const QolCodec *c,
                   uint8_t **out, size_t *on);
enum {
    QOL_PNG_OK = 0, QOL_PNG_ESIZE = -1, QOL_PNG_ESIG = -2, QOL_PNG_ECHUNK = -3, QOL_PNG_ECRC = -4,
    QOL_PNG_EHDR = -5, QOL_PNG_ETEXT = -6, QOL_PNG_EDATA = -7, QOL_PNG_EFILTER = -8, QOL_PNG_EMEM = -9
};
/* decodes what qol_png_encode writes (RGB8, not interlaced, within the limits above): *rgb malloc'd
 * (w * h * 3), text = the tEXt value for key ("" when absent). QOL_PNG_OK or a QOL_PNG_E* code. */
int qol_png_decode(const uint8_t *png, size_t n, const QolCodec *c, const char *key, uint8_t **rgb, int *w,
                   int *h, char *text, size_t tcap);

/* ------------------------------------------------------------------ startup timing */
/* "startup: rom 12 ms, prewarm 340 ms, first_frame 410 ms" (from t0; a mark of 0 = "-") */
void qol_format_startup(char *out, size_t cap, uint64_t t0, uint64_t rom, uint64_t prewarm, uint64_t first_frame);

/* ------------------------------------------------------------------ cursor auto-hide */
/* Hide the mouse cursor while a controller is used (GitHub #84), unhide on genuine mouse input,
 * ignore touch-synthesized mouse events, and stay visible in forced-visible states (layout editor,
 * active slider/scrollbar drag, unfocused/background, shutdown). */
#define QOL_CURSOR_AXIS_DEADZONE 8000     /* ~25% stick/trigger travel: ignores mild drift */
#define QOL_CURSOR_MOUSE_DIST_SQ 16.0f    /* 4 logical px displacement to unhide */

typedef struct {
    int hidden;        /* 1 = cursor hidden, 0 = visible */
    float acc_x;       /* accumulated logical mouse dx while hidden */
    float acc_y;       /* accumulated logical mouse dy while hidden */
} QolCursor;

void qol_cursor_init(QolCursor *c);
/* Controller button down or non-centered hat -> hide unless suppressed. Returns 1 if hidden changed. */
int qol_cursor_on_pad_button(QolCursor *c, int suppressed);
/* Controller axis motion -> hide if |value| >= QOL_CURSOR_AXIS_DEADZONE and not suppressed. Returns 1 if changed. */
int qol_cursor_on_pad_axis(QolCursor *c, int value, int suppressed);
/* Mouse motion (logical relative dx, dy): ignores touch & zero-delta; unhides at QOL_CURSOR_MOUSE_DIST_SQ. */
int qol_cursor_on_mouse_motion(QolCursor *c, float dx, float dy, int is_touch);
/* Mouse button press or wheel: ignores touch; unhides immediately. Returns 1 if hidden changed. */
int qol_cursor_on_mouse_button(QolCursor *c, int is_touch);
/* Force cursor visible (layout editor, focus loss, minimize, background, shutdown). Returns 1 if changed. */
int qol_cursor_force_show(QolCursor *c);

#endif
