/* Quality-of-life helpers (see qol.h). No SDL, GL or game symbols: platform.c #includes this file,
 * and native/platform/test/qol_test.c builds it on its own. */
#include "qol.h"

#ifndef ALBW_WINDOWS
#include <dirent.h>
#include <signal.h>
#endif
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* ASCII only, no <ctype.h>: its glibc tables (__ctype_b_loc ...) are not among the Windows loader's
 * imports */
static int qol_isspace(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
static int qol_isdigit(int c) { return c >= '0' && c <= '9'; }
static int qol_isxdigit(int c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
static int qol_isident(int c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
static int qol_toupper(int c) { return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c; }
static int qol_tolower(int c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; }

/* ------------------------------------------------------------------ buttons */
/* the 3DS button bits (platform.h KEY_*; platform.c checks they agree) under the ALBW_ROUTE names */
#define QOL_KEY_RIGHT_BIT (1u << 28)
#define QOL_KEY_LEFT_BIT (1u << 29)
#define QOL_KEY_UP_BIT (1u << 30)
#define QOL_KEY_DOWN_BIT (1u << 31)
static const struct { const char *name; uint32_t bit; } qol_buttons[] = {
    {"A", 1u << 0}, {"B", 1u << 1}, {"X", 1u << 10}, {"Y", 1u << 11}, {"L", 1u << 9}, {"R", 1u << 8},
    {"ZL", 1u << 14}, {"ZR", 1u << 15}, {"START", 1u << 3}, {"SELECT", 1u << 2},
    {"UP", 1u << 6}, {"DOWN", 1u << 7}, {"LEFT", 1u << 5}, {"RIGHT", 1u << 4},
    {"CUP", QOL_KEY_UP_BIT}, {"CDOWN", QOL_KEY_DOWN_BIT}, {"CLEFT", QOL_KEY_LEFT_BIT}, {"CRIGHT", QOL_KEY_RIGHT_BIT},
};
#define QOL_NBUTTONS (sizeof qol_buttons / sizeof qol_buttons[0])

void qol_format_buttons(uint32_t held, char *out, size_t cap) {
    size_t len = 0;
    if (!cap) return;
    out[0] = 0;
    uint32_t rest = held;
    for (size_t k = 0; k < QOL_NBUTTONS; k++) {
        if (!(held & qol_buttons[k].bit)) continue;
        rest &= ~qol_buttons[k].bit;
        int w = snprintf(out + len, cap - len, "%s%s", len ? "+" : "", qol_buttons[k].name);
        if (w < 0 || (size_t)w >= cap - len) return;
        len += (size_t)w;
    }
    if (rest) snprintf(out + len, cap - len, "%s0x%x", len ? "+" : "", (unsigned)rest);
    else if (!len) snprintf(out, cap, "-");
}

int qol_parse_buttons(const char *s, size_t n, uint32_t *out) {
    uint32_t v = 0;
    *out = 0;
    if (n == 1 && s[0] == '-') return 0;
    while (n) {
        size_t t = 0;
        while (t < n && s[t] != '+') t++;
        if (!t) return -1;
        char tok[16];
        if (t >= sizeof tok) return -1;
        memcpy(tok, s, t);
        tok[t] = 0;
        if (t > 2 && tok[0] == '0' && (tok[1] == 'x' || tok[1] == 'X')) {
            for (size_t i = 2; i < t; i++)
                if (!qol_isxdigit((unsigned char)tok[i])) return -1;
            char *end;
            errno = 0;
            unsigned long b = strtoul(tok + 2, &end, 16);
            if (errno == ERANGE || *end || b > 0xFFFFFFFFul) return -1;
            v |= (uint32_t)b;
        } else {
            size_t k = 0;
            for (; k < QOL_NBUTTONS; k++) {
                const char *nm = qol_buttons[k].name;
                size_t i = 0;
                while (nm[i] && tok[i] && qol_toupper((unsigned char)tok[i]) == nm[i]) i++;
                if (!nm[i] && !tok[i]) break;
            }
            if (k == QOL_NBUTTONS) return -1;
            v |= qol_buttons[k].bit;
        }
        s += t;
        n -= t;
        if (n) { s++; n--; if (!n) return -1; }   /* "A+" */
    }
    *out = v;
    return 0;
}

/* the circle pad the bits stand for when a step names no "stick" (ALBW_ROUTE press: full deflection) */
static void qol_stick_of(uint32_t held, int16_t *x, int16_t *y) {
    *x = (int16_t)((held & QOL_KEY_RIGHT_BIT ? 156 : 0) - (held & QOL_KEY_LEFT_BIT ? 156 : 0));
    *y = (int16_t)((held & QOL_KEY_UP_BIT ? 156 : 0) - (held & QOL_KEY_DOWN_BIT ? 156 : 0));
}

/* ------------------------------------------------------------------ recorder */
static int qol_frame_eq(const QolFrame *a, const QolFrame *b) {
    if (a->held != b->held || a->cx != b->cx || a->cy != b->cy || a->touch != b->touch) return 0;
    return !a->touch || (a->tx == b->tx && a->ty == b->ty);
}

static int qol_rec_line(const QolFrame *f, long n, char *out, size_t cap) {
    if (!f->held && !f->cx && !f->cy && !f->touch) {
        snprintf(out, cap, "wait %ld\n", n);
        return 1;
    }
    char b[96];
    qol_format_buttons(f->held, b, sizeof b);
    size_t len = (size_t)snprintf(out, cap, "hold %s %ld", b, n);
    int16_t sx, sy;
    qol_stick_of(f->held, &sx, &sy);
    if (len < cap && (sx != f->cx || sy != f->cy)) len += (size_t)snprintf(out + len, cap - len, " stick %d %d", f->cx, f->cy);
    if (len < cap && f->touch) len += (size_t)snprintf(out + len, cap - len, " touch %d %d", f->tx, f->ty);
    if (len < cap) snprintf(out + len, cap - len, "\n");
    return 1;
}

void qol_rec_init(QolRecorder *r) { memset(r, 0, sizeof *r); }

int qol_rec_push(QolRecorder *r, const QolFrame *f, char *out, size_t cap) {
    if (r->run && qol_frame_eq(&r->cur, f)) {
        r->run++;
        return 0;
    }
    int wrote = r->run ? qol_rec_line(&r->cur, r->run, out, cap) : 0;
    r->cur = *f;
    if (!r->cur.touch) r->cur.tx = r->cur.ty = 0;
    r->run = 1;
    return wrote;
}

int qol_rec_flush(QolRecorder *r, char *out, size_t cap) {
    if (!r->run) return 0;
    qol_rec_line(&r->cur, r->run, out, cap);
    r->run = 0;
    return 1;
}

void qol_format_mark(char *out, size_t cap, float x, float y, float z) {
    snprintf(out, cap, "mark %.3f %.3f %.3f\n", x, y, z);
}

/* ------------------------------------------------------------------ replay */
void qol_replay_init(QolReplay *r, const char *text) {
    memset(r, 0, sizeof *r);
    r->text = text ? text : "";
    r->line = 1;
}

/* next ';' or newline separated step into buf (trimmed); 1 = step, 0 = end, -1 = overlong step */
static int qol_next_step(QolReplay *r, char *buf, size_t cap, long *line) {
    for (;;) {
        const char *s = r->text + r->pos;
        if (!*s) return 0;
        size_t n = strcspn(s, ";\n");
        *line = r->line;
        r->pos += n;
        if (r->text[r->pos] == '\n') r->line++;
        if (r->text[r->pos]) r->pos++;
        while (n && qol_isspace((unsigned char)*s)) s++, n--;
        while (n && qol_isspace((unsigned char)s[n - 1])) n--;
        if (!n || *s == '#') continue;
        int over = n >= cap;
        size_t copy = over ? cap - 1 : n;
        memcpy(buf, s, copy);
        buf[copy] = 0;
        return over ? -1 : 1;
    }
}

#define QOL_COUNT_MAX 0x7fffffffL

static int qol_parse_long(const char **p, long lo, long hi, long *out) {
    const char *s = *p;
    while (qol_isspace((unsigned char)*s)) s++;
    if (!qol_isdigit((unsigned char)s[0]) && !((s[0] == '-' || s[0] == '+') && qol_isdigit((unsigned char)s[1])))
        return -1;
    char *end;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno == ERANGE || end == s || (*end && !qol_isspace((unsigned char)*end))) return -1;
    if (v < lo || v > hi) return -1;
    *out = v;
    *p = end;
    return 0;
}

static int qol_parse_float(const char **p, float *out) {
    const char *s = *p;
    while (qol_isspace((unsigned char)*s)) s++;
    if (!*s) return -1;
    char *end;
    errno = 0;
    double v = strtod(s, &end);
    if (errno == ERANGE || end == s || (*end && !qol_isspace((unsigned char)*end))) return -1;
    float fv = (float)v;
    if (!isfinite(fv)) return -1;
    *out = fv;
    *p = end;
    return 0;
}

static int qol_parse_word(const char **p, char *out, size_t cap) {
    const char *s = *p;
    while (qol_isspace((unsigned char)*s)) s++;
    if (!*s) return 0;
    size_t n = 0;
    while (s[n] && !qol_isspace((unsigned char)s[n])) n++;
    if (n >= cap) return -1;
    memcpy(out, s, n);
    out[n] = 0;
    *p = s + n;
    return 1;
}

/* optional frame count at *o ("hold A 12 ..."): 1 = present & valid, 0 = absent, -1 = malformed */
static int qol_opt_count(const char **o, long *n) {
    const char *s = *o;
    while (qol_isspace((unsigned char)*s)) s++;
    if (!qol_isdigit((unsigned char)s[0]) && !((s[0] == '-' || s[0] == '+') && qol_isdigit((unsigned char)s[1])))
        return 0;
    return qol_parse_long(o, 0, QOL_COUNT_MAX, n) == 0 ? 1 : -1;
}

int qol_replay_next(QolReplay *r, QolFrame *f, float mark[3]) {
    for (;;) {
        if (r->left > 0) {
            r->left--;
            *f = r->f;
            return QOL_RP_FRAME;
        }
        if (r->gap > 0) {
            r->gap--;
            memset(f, 0, sizeof *f);
            return QOL_RP_FRAME;
        }
        char step[256], op[16], btn[96];   /* btn: the recorder's longest mask (every name + hex) */
        long line;
        int ns = qol_next_step(r, step, sizeof step, &line);
        if (ns == 0) return QOL_RP_END;
        r->step_line = line;
        if (ns < 0) {
            snprintf(r->err, sizeof r->err, "line %ld: step too long", line);
            return QOL_RP_ERROR;
        }
        memset(&r->f, 0, sizeof r->f);
        r->left = r->gap = 0;
        const char *o = step;
        int wr = qol_parse_word(&o, op, sizeof op);
        if (wr == 0) continue;
        int bad = wr < 0;
        if (!bad && !strcmp(op, "wait")) {
            long n = 0;
            if (qol_parse_long(&o, 0, QOL_COUNT_MAX, &n)) bad = 1;
            else {
                while (qol_isspace((unsigned char)*o)) o++;
                if (*o) bad = 1;
                else r->left = n;
            }
        } else if (!bad && (!strcmp(op, "hold") || !strcmp(op, "press"))) {
            long n = 6;
            if (qol_parse_word(&o, btn, sizeof btn) != 1 || qol_parse_buttons(btn, strlen(btn), &r->f.held)) {
                bad = 1;
            } else {
                qol_stick_of(r->f.held, &r->f.cx, &r->f.cy);
                if (qol_opt_count(&o, &n) < 0) bad = 1;
                char word[16];
                while (!bad) {
                    int kw = qol_parse_word(&o, word, sizeof word);
                    if (kw == 0) break;
                    if (kw < 0) { bad = 1; break; }
                    long x = 0, y = 0;
                    if (!strcmp(word, "stick")) {
                        if (qol_parse_long(&o, -156, 156, &x) || qol_parse_long(&o, -156, 156, &y)) bad = 1;
                        else r->f.cx = (int16_t)x, r->f.cy = (int16_t)y;
                    } else if (!strcmp(word, "touch")) {
                        if (qol_parse_long(&o, 0, 319, &x) || qol_parse_long(&o, 0, 239, &y)) bad = 1;
                        else r->f.touch = 1, r->f.tx = (int16_t)x, r->f.ty = (int16_t)y;
                    } else {
                        bad = 1;
                    }
                }
                while (qol_isspace((unsigned char)*o)) o++;
                if (*o) bad = 1;
                r->left = n;
                r->gap = op[0] == 'p';   /* press: one frame released after it (ALBW_ROUTE) */
            }
        } else if (!bad && !strcmp(op, "touch")) {
            long x = 0, y = 0, n = 6;
            if (qol_parse_long(&o, 0, 319, &x) || qol_parse_long(&o, 0, 239, &y)) {
                bad = 1;
            } else {
                if (qol_opt_count(&o, &n) < 0) bad = 1;
                while (qol_isspace((unsigned char)*o)) o++;
                if (*o) bad = 1;
                else {
                    r->f.touch = 1, r->f.tx = (int16_t)x, r->f.ty = (int16_t)y;
                    r->left = n;
                    r->gap = 1;
                }
            }
        } else if (!bad && !strcmp(op, "mark")) {
            if (qol_parse_float(&o, &mark[0]) || qol_parse_float(&o, &mark[1]) || qol_parse_float(&o, &mark[2])) {
                bad = 1;
            } else {
                while (qol_isspace((unsigned char)*o)) o++;
                if (*o) bad = 1;
                else return QOL_RP_MARK;
            }
        } else if (!bad) {
            snprintf(r->err, sizeof r->err, "line %ld: unsupported step '%s'", line, step);
            return QOL_RP_ERROR;
        }
        if (bad) {
            snprintf(r->err, sizeof r->err, "line %ld: cannot parse '%s'", line, step);
            return QOL_RP_ERROR;
        }
    }
}

int qol_mark_diverged(const float want[3], const float got[3], float tol, float *dist) {
    float dx = got[0] - want[0], dy = got[1] - want[1], dz = got[2] - want[2];
    float d = sqrtf(dx * dx + dy * dy + dz * dz);
    if (dist) *dist = d;
    return !(d <= tol);
}

/* ------------------------------------------------------------------ colour vision */
static const float qol_cvd_m[3][9] = {{QOL_CVD_PROTAN_M}, {QOL_CVD_DEUTAN_M}, {QOL_CVD_TRITAN_M}};
static const float qol_lum_k[3] = {0.2126f, 0.7152f, 0.0722f};

const char *qol_cvd_name(int mode) {
    static const char *const n[QOL_CVD_COUNT] = {"Off", "Protanopia", "Deuteranopia", "Tritanopia"};
    return (unsigned)mode < QOL_CVD_COUNT ? n[mode] : "Off";
}

static void qol_lin(const float c[3], float l[3]) {
    for (int i = 0; i < 3; i++) l[i] = powf(c[i] > 0.0f ? c[i] : 0.0f, 2.2f);
}
static void qol_mul(int mode, const float l[3], float s[3]) {
    const float *m = qol_cvd_m[mode - 1];
    for (int i = 0; i < 3; i++) s[i] = m[3 * i] * l[0] + m[3 * i + 1] * l[1] + m[3 * i + 2] * l[2];
}
static float qol_fit(float v, float y, float t) {
    if (v > 1.0f) { float d = v - y > 1e-4f ? v - y : 1e-4f; if ((1.0f - y) / d < t) t = (1.0f - y) / d; }
    if (v < 0.0f) { float d = y - v > 1e-4f ? y - v : 1e-4f; if (y / d < t) t = y / d; }
    return t;
}

void qol_cvd_simulate(int mode, const float in[3], float out[3]) {
    if (mode <= QOL_CVD_OFF || mode >= QOL_CVD_COUNT) { memcpy(out, in, 3 * sizeof(float)); return; }
    float l[3], s[3];
    qol_lin(in, l);
    qol_mul(mode, l, s);
    for (int i = 0; i < 3; i++) out[i] = powf(s[i] < 0 ? 0 : s[i] > 1 ? 1 : s[i], 1.0f / 2.2f);
}

void qol_cvd_apply(int mode, const float in[3], float out[3]) {
    if (mode <= QOL_CVD_OFF || mode >= QOL_CVD_COUNT) { memcpy(out, in, 3 * sizeof(float)); return; }
    float l[3], s[3], e[3], o[3];
    qol_lin(in, l);
    qol_mul(mode, l, s);
    float er = l[0] - s[0], eg = l[1] - s[1], eb = l[2] - s[2];
    if (mode != QOL_CVD_TRITAN) e[0] = 0.0f, e[1] = 0.7f * er + eg, e[2] = 0.7f * er + eb;
    else e[0] = er + 0.7f * eb, e[1] = eg + 0.7f * eb, e[2] = 0.0f;
    float y = 0, yo = 0;
    for (int i = 0; i < 3; i++) {
        o[i] = l[i] + e[i];
        y += qol_lum_k[i] * l[i];
        yo += qol_lum_k[i] * o[i];
    }
    for (int i = 0; i < 3; i++) o[i] += y - yo;
    float t = qol_fit(o[0], y, qol_fit(o[1], y, qol_fit(o[2], y, 1.0f)));
    for (int i = 0; i < 3; i++) {
        float v = y + (o[i] - y) * t;
        v = v < 0 ? 0 : v > 1 ? 1 : v;
        out[i] = powf(v, 1.0f / 2.2f);
    }
}

/* ------------------------------------------------------------------ search */
static int qol_has_ci(const char *hay, const char *w, size_t n) {
    if (!hay) return 0;
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < n && hay[i] && qol_tolower((unsigned char)hay[i]) == qol_tolower((unsigned char)w[i])) i++;
        if (i == n) return 1;
    }
    return 0;
}

int qol_search_match(const char *query, const char *const *fields, int n) {
    const char *q = query ? query : "";
    for (;;) {
        while (*q && qol_isspace((unsigned char)*q)) q++;
        if (!*q) return 1;
        size_t w = 0;
        while (q[w] && !qol_isspace((unsigned char)q[w])) w++;
        int hit = 0;
        for (int i = 0; i < n && !hit; i++) hit = qol_has_ci(fields[i], q, w);
        if (!hit) return 0;
        q += w;
    }
}

/* ------------------------------------------------------------------ hold-to-toggle */
uint32_t qol_toggle_apply(QolToggle *t, uint32_t raw, uint32_t mask) {
    t->need_release &= raw;   /* released: free to toggle again */
    t->latched &= mask;       /* no longer in toggle mode: let go */
    uint32_t press = raw & ~t->prev & mask & ~t->need_release;
    t->latched ^= press;
    t->prev = raw;
    return (raw & ~mask) | t->latched;
}

void qol_toggle_reset(QolToggle *t, uint32_t raw) {
    t->latched = 0;
    t->need_release = raw;
    t->prev = raw;
}

/* ------------------------------------------------------------------ walk / volume */
/* round half away from zero (lroundf, which the Windows loader does not import) */
static int qol_round(float v) { return v < 0.0f ? -(int)(0.5f - v) : (int)(v + 0.5f); }

void qol_walk_scale(int16_t *x, int16_t *y, int pct) {
    if (pct < QOL_WALK_MIN) pct = QOL_WALK_MIN;
    if (pct > QOL_WALK_MAX) pct = QOL_WALK_MAX;
    *x = (int16_t)qol_round(*x * (float)pct / 100.0f);
    *y = (int16_t)qol_round(*y * (float)pct / 100.0f);
}

float qol_volume_gain(int pct) {
    if (pct <= 0) return 0.0f;
    if (pct >= 100) return 1.0f;
    float v = (float)pct / 100.0f;
    return v * v;
}

/* ------------------------------------------------------------------ controller light */
static const uint8_t qol_led_rest[3] = {0, 0, 64};
static const uint8_t qol_led_red[3] = {255, 0, 0};
static const uint8_t qol_led_amber[3] = {255, 110, 0};

void qol_led_reset(QolLed *l) {
    memset(l, 0, sizeof *l);
    l->prev_hp = -1;
}

int qol_led_step(QolLed *l, int hp, int max_hp, int low) {
    float base[3];
    if (hp < 0 || max_hp <= 0) {
        l->prev_hp = -1;
        l->flash = 0;
        l->phase = 0;
        low = 0;
    } else {
        if (l->prev_hp >= 0 && hp < l->prev_hp) l->flash = QOL_LED_FLASH_FRAMES;
        l->prev_hp = hp;
    }
    if (low) {
        float ph = (float)(l->phase % QOL_LED_BREATH_FRAMES) / QOL_LED_BREATH_FRAMES;
        float b = 0.2f + 0.8f * (0.5f - 0.5f * cosf(6.2831853f * ph));
        for (int i = 0; i < 3; i++) base[i] = qol_led_amber[i] * b;
        l->phase++;
    } else {
        for (int i = 0; i < 3; i++) base[i] = qol_led_rest[i];
        l->phase = 0;
    }
    float k = l->flash > 0 ? (float)l->flash / QOL_LED_FLASH_FRAMES : 0.0f;
    if (l->flash > 0) l->flash--;
    uint8_t rgb[3];
    for (int i = 0; i < 3; i++) rgb[i] = (uint8_t)qol_round(base[i] * (1.0f - k) + qol_led_red[i] * k);
    int changed = !l->sent || memcmp(rgb, l->rgb, 3) != 0;
    memcpy(l->rgb, rgb, 3);
    l->sent = 1;
    return changed;
}

/* ------------------------------------------------------------------ bug report / logs */
void qol_redact(const char *in, char *out, size_t cap, const char *const *secret, const char *const *repl, int n) {
    const char *start = in;
    size_t o = 0;
    if (!cap) return;
    while (*in && o + 1 < cap) {
        int best = -1;
        size_t best_len = 0;
        for (int i = 0; i < n; i++) {
            size_t sl = secret[i] ? strlen(secret[i]) : 0;
            if (sl <= best_len) continue;
            /* Short secrets (< 3 chars, e.g. 1-2 char usernames): require token/path boundaries so
             * ordinary words ("Link", "linear", "x86") are preserved while "/home/al/..." and "(al)"
             * are redacted. */
            if (sl < 3 && in > start && qol_isident((unsigned char)in[-1])) continue;
            size_t k = 0;
            while (k < sl && in[k] && qol_tolower((unsigned char)in[k]) == qol_tolower((unsigned char)secret[i][k])) k++;
            if (k != sl) continue;
            if (sl < 3 && in[sl] && qol_isident((unsigned char)in[sl])) continue;
            best = i;
            best_len = sl;
        }
        if (best >= 0) {
            for (const char *r = repl[best]; *r && o + 1 < cap; r++) out[o++] = *r;
            in += best_len;
        } else {
            out[o++] = *in++;
        }
    }
    out[o] = 0;
}

void qol_report_name(char *out, size_t cap, int year, int mon, int mday, int hour, int min, int sec) {
    snprintf(out, cap, "albw-report-%04d%02d%02d-%02d%02d%02d", year, mon, mday, hour, min, sec);
}

int qol_rotate_log(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) return errno == ENOENT ? 0 : -1;
    char old[1100];
    if (snprintf(old, sizeof old, "%s.1", path) >= (int)sizeof old) return -1;
    /* Replace .1 in one atomic rename (POSIX rename and Windows lx_rename MOVEFILE_REPLACE_EXISTING)
     * without removing .1 beforehand, so a failed rename preserves both logs. */
    return rename(path, old) == 0 ? 1 : -1;
}

/* ------------------------------------------------------------------ durable writes */
int qol_fsync_file(FILE *f) {
    if (fflush(f)) return -1;
    int fd = fileno(f);
    if (fd < 0) return -1;
    if (fsync(fd) == 0) return 0;
    return (errno == EINVAL || errno == ENOTSUP
#if defined(EOPNOTSUPP) && EOPNOTSUPP != ENOTSUP
            || errno == EOPNOTSUPP
#endif
            ) ? 0 : -1;
}

#define QOL_STALE_TMP_AGE_S 60

static int qol_tmp_is_aged(const char *p, time_t now) {
    struct stat st;
    if (stat(p, &st) != 0 || !S_ISREG(st.st_mode)) return 0;
    return now > st.st_mtime && (now - st.st_mtime) >= QOL_STALE_TMP_AGE_S;
}

#ifndef ALBW_WINDOWS
static int qol_parse_tmp_pid(const char *suffix, long *pid_out) {
    /* suffix after ".tmp.": "<pid>.<seq>" */
    if (!qol_isdigit((unsigned char)suffix[0])) return 0;
    char *end;
    errno = 0;
    long pid = strtol(suffix, &end, 10);
    if (errno == ERANGE || pid <= 0 || *end != '.') return 0;
    end++;
    if (!qol_isdigit((unsigned char)*end)) return 0;
    while (qol_isdigit((unsigned char)*end)) end++;
    if (*end) return 0;
    *pid_out = pid;
    return 1;
}
#endif

int qol_remove_stale_tmp(const char *const *paths, int n) {
    int removed = 0;
    time_t now = time(NULL);
    for (int i = 0; i < n; i++) {
        if (!paths[i] || !paths[i][0]) continue;
        /* Legacy fixed "<path>.tmp": remove only if aged, so a concurrently running older build's
         * active write is never unlinked. */
        char tmp[1100];
        if (snprintf(tmp, sizeof tmp, "%s.tmp", paths[i]) < (int)sizeof tmp && qol_tmp_is_aged(tmp, now)) {
            if (remove(tmp) == 0) removed++;
        }
#ifndef ALBW_WINDOWS
        /* Per-writer exclusive "<path>.tmp.<pid>.<seq>": remove only when owner PID is provably dead. */
        char dir[1024];
        const char *base = paths[i];
        const char *sl = strrchr(paths[i], '/');
        if (sl) {
            size_t dl = (size_t)(sl - paths[i]);
            if (dl == 0) snprintf(dir, sizeof dir, "/");
            else if (dl < sizeof dir) { memcpy(dir, paths[i], dl); dir[dl] = 0; }
            else continue;
            base = sl + 1;
        } else {
            snprintf(dir, sizeof dir, ".");
        }
        char prefix[300];
        int pl = snprintf(prefix, sizeof prefix, "%s.tmp.", base);
        if (pl <= 0 || pl >= (int)sizeof prefix) continue;
        DIR *dp = opendir(dir);
        if (!dp) continue;
        pid_t me = getpid();
        struct dirent *de;
        while ((de = readdir(dp)) != NULL) {
            if (strncmp(de->d_name, prefix, (size_t)pl) != 0) continue;
            long pid = 0;
            if (!qol_parse_tmp_pid(de->d_name + pl, &pid)) continue;
            if ((pid_t)pid == me) continue;
            if (kill((pid_t)pid, 0) == -1 && errno == ESRCH) {
                char full[1200];
                if (snprintf(full, sizeof full, "%s/%s", dir, de->d_name) < (int)sizeof full && remove(full) == 0)
                    removed++;
            }
        }
        closedir(dp);
#endif
    }
    return removed;
}

/* ------------------------------------------------------------------ startup timing */
void qol_format_startup(char *out, size_t cap, uint64_t t0, uint64_t rom, uint64_t prewarm, uint64_t first_frame) {
    const uint64_t m[3] = {rom, prewarm, first_frame};
    char v[3][24];
    for (int i = 0; i < 3; i++) {
        if (m[i] && m[i] >= t0) snprintf(v[i], sizeof v[i], "%llu", (unsigned long long)((m[i] - t0) / 1000000u));
        else snprintf(v[i], sizeof v[i], "-");
    }
    snprintf(out, cap, "startup: rom %s ms, prewarm %s ms, first_frame %s ms", v[0], v[1], v[2]);
}
