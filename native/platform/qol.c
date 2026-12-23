/* Quality-of-life helpers (see qol.h). No SDL, GL or game symbols: platform.c #includes this file,
 * and native/platform/test/qol_test.c builds it on its own. */
#include "qol.h"
#include "menu_lang.h"   /* N_() */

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

int qol_rec_menu_used(int *warned, int used) {
    if (!used || *warned) return 0;
    *warned = 1;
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
    static const char *const CVD_NAMES[QOL_CVD_COUNT] = {   /* English; the menu translates (TRV) */
        N_(VALUE, "Off"),
        /* TR: a kind of colour blindness (red) */
        N_(VALUE, "Protanopia"),
        /* TR: a kind of colour blindness (green) */
        N_(VALUE, "Deuteranopia"),
        /* TR: a kind of colour blindness (blue) */
        N_(VALUE, "Tritanopia")};
    return CVD_NAMES[(unsigned)mode < QOL_CVD_COUNT ? mode : QOL_CVD_OFF];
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
/* the next letter of [*p, end) as the search compares it: lower case, no accent; 0 at the end. A byte that is no whole
 * UTF-8 letter counts as itself */
static uint32_t qol_fold(const char **p, const char *end) {
    static const char base[] = "aaaaaa*ceeeeiiii*nooooo*ouuuuy**";   /* U+00C0.. and, in lower case, U+00E0..; * keeps it */
    for (;;) {
        const unsigned char *s = (const unsigned char *)*p;
        size_t left = (size_t)(end - *p);
        if (!left) return 0;
        uint32_t c = s[0];
        size_t n = c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 1, k = 1;
        while (k < n && k < left && (s[k] & 0xC0) == 0x80) k++;
        if (n == 1 || k < n) {
            *p += 1;
            return c < 0x80 ? (uint32_t)qol_tolower((int)c) : 0x110000u + c;
        }
        c &= 0x7Fu >> n;
        for (k = 1; k < n; k++) c = c << 6 | (s[k] & 0x3F);
        *p += n;
        if (c >= 0x300 && c <= 0x36F) continue;   /* an accent of its own, after its letter */
        if (c == 0x178) return 'y';
        if (c == 0x152) return 0x153;
        if (c < 0xC0 || c > 0xFF || c == 0xD7 || c == 0xDF || c == 0xF7) return c;
        char b = base[c & 0x1F];
        return c == 0xFF ? 'y' : b != '*' ? (uint32_t)b : c | 0x20;
    }
}

static int qol_has_word(const char *hay, const char *w, size_t n) {
    if (!hay) return 0;
    for (const char *end = hay + strlen(hay); hay < end; qol_fold(&hay, end)) {
        const char *h = hay, *q = w;
        uint32_t c;
        while ((c = qol_fold(&q, w + n)) && qol_fold(&h, end) == c) {}
        if (!c) return 1;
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
        for (int i = 0; i < n && !hit; i++) hit = qol_has_word(fields[i], q, w);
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
    if (errno == EINVAL || errno == ENOTSUP
#if defined(EOPNOTSUPP) && EOPNOTSUPP != ENOTSUP
        || errno == EOPNOTSUPP
#endif
        )
        return 0;
    return -1;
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
        char tmp[4400];   /* state paths run to 4200 (savestate.c), + ".png.tmp" */
        if (snprintf(tmp, sizeof tmp, "%s.tmp", paths[i]) < (int)sizeof tmp && qol_tmp_is_aged(tmp, now)) {
            if (remove(tmp) == 0) removed++;
        }
#ifndef ALBW_WINDOWS
        /* Per-writer exclusive "<path>.tmp.<pid>.<seq>": remove only when owner PID is provably dead. */
        char dir[4300];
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
                char full[4600];
                if (snprintf(full, sizeof full, "%s/%s", dir, de->d_name) < (int)sizeof full && remove(full) == 0)
                    removed++;
            }
        }
        closedir(dp);
#endif
    }
    return removed;
}

/* ------------------------------------------------------------------ save-state thumbnails */
uint64_t qol_fnv1a64(uint64_t h, const void *p, size_t n) {
    const uint8_t *b = p;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 0x100000001b3ull;
    return h;
}

int qol_thumb_width(int w, int h) {
    if (w <= 0 || h <= 0) return 0;
    long long v = ((long long)QOL_THUMB_ROWS * w * 2 + h) / (2LL * h);   /* round half up */
    return v < 1 ? 1 : v > QOL_THUMB_MAX_W ? QOL_THUMB_MAX_W : (int)v;
}

static float qol_srgb_lut[256];
static int qol_srgb_lut_ready;

static float qol_srgb_decode(int v) {
    float s = (float)v / 255.0f;
    return s <= 0.04045f ? s / 12.92f : powf((s + 0.055f) / 1.055f, 2.4f);
}

static uint8_t qol_srgb_encode(float l) {
    if (!(l > 0.0f)) return 0;
    if (l >= 1.0f) return 255;
    float s = l <= 0.0031308f ? l * 12.92f : 1.055f * powf(l, 1.0f / 2.4f) - 0.055f;
    int v = (int)(s * 255.0f + 0.5f);
    return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
}

/* the source pixels a destination cell covers, with integer overlap weights: in units where a source
 * pixel is d long and a destination cell s long, cell j spans [j*s, (j+1)*s) and pixel i [i*d, (i+1)*d) */
static void qol_span(int j, int s, int d, int *i0, int *i1) {
    long long a = (long long)j * s, b = a + s;
    *i0 = (int)(a / d);
    *i1 = (int)((b + d - 1) / d);   /* exclusive */
}
static float qol_overlap(int i, int j, int s, int d) {
    long long a = (long long)j * s, b = a + s, pa = (long long)i * d, pb = pa + d;
    long long lo = a > pa ? a : pa, hi = b < pb ? b : pb;
    return hi > lo ? (float)(hi - lo) : 0.0f;
}

int qol_downscale_rgba(const uint8_t *rgba, int sw, int sh, uint8_t *rgb, int dw, int dh) {
    if (!rgba || !rgb || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0 || dw > sw || dh > sh) return -1;
    if (!qol_srgb_lut_ready) {
        for (int v = 0; v < 256; v++) qol_srgb_lut[v] = qol_srgb_decode(v);
        qol_srgb_lut_ready = 1;
    }
    float *mid = malloc((size_t)dw * (size_t)sh * 3 * sizeof *mid);   /* columns done, rows not */
    if (!mid) return -1;
    for (int y = 0; y < sh; y++) {
        const uint8_t *row = rgba + (size_t)y * (size_t)sw * 4;
        for (int j = 0; j < dw; j++) {
            int i0, i1;
            qol_span(j, sw, dw, &i0, &i1);
            float acc[3] = {0, 0, 0};
            for (int i = i0; i < i1; i++) {
                float wgt = qol_overlap(i, j, sw, dw);
                for (int k = 0; k < 3; k++) acc[k] += wgt * qol_srgb_lut[row[(size_t)i * 4 + k]];
            }
            for (int k = 0; k < 3; k++) mid[((size_t)y * dw + j) * 3 + k] = acc[k] / (float)sw;
        }
    }
    for (int j = 0; j < dh; j++) {
        int y0, y1;
        qol_span(j, sh, dh, &y0, &y1);
        for (int x = 0; x < dw; x++) {
            float acc[3] = {0, 0, 0};
            for (int y = y0; y < y1; y++) {
                float wgt = qol_overlap(y, j, sh, dh);
                for (int k = 0; k < 3; k++) acc[k] += wgt * mid[((size_t)y * dw + x) * 3 + k];
            }
            for (int k = 0; k < 3; k++) rgb[((size_t)j * dw + x) * 3 + k] = qol_srgb_encode(acc[k] / (float)sh);
        }
    }
    free(mid);
    return 0;
}

int qol_thumb_meta_format(char *out, size_t cap, const QolThumbMeta *m) {
    if (!out || !cap || !m) return -1;
    int n = snprintf(out, cap, "v1 fnv1a64=%08x%08x top=%d,%d,%d,%d bottom=%d,%d,%d,%d",
                     (unsigned)(m->digest >> 32), (unsigned)m->digest, m->top.x, m->top.y, m->top.w, m->top.h,
                     m->bottom.x, m->bottom.y, m->bottom.w, m->bottom.h);
    return n > 0 && (size_t)n < cap ? 0 : -1;
}

static const char *qol_meta_lit(const char *s, const char *lit) {
    size_t n = strlen(lit);
    return s && !strncmp(s, lit, n) ? s + n : NULL;
}
static const char *qol_meta_int(const char *s, int *v) {   /* 1..5 decimal digits, no sign */
    int n = 0, d = 0;
    if (!s) return NULL;
    while (s[d] >= '0' && s[d] <= '9' && d < 6) n = n * 10 + (s[d++] - '0');
    if (d < 1 || d > 5) return NULL;
    *v = n;
    return s + d;
}
static const char *qol_meta_rect(const char *s, QolRect *r) {
    int *f[4] = {&r->x, &r->y, &r->w, &r->h};
    for (int i = 0; i < 4 && s; i++) {
        if (i) s = qol_meta_lit(s, ",");
        s = qol_meta_int(s, f[i]);
    }
    return s;
}
static int qol_rect_state(const QolRect *r, int iw, int ih) {   /* 1 = present, 0 = absent, -1 = bad */
    if (!r->x && !r->y && !r->w && !r->h) return 0;
    if (r->w <= 0 || r->h <= 0 || r->x + r->w > iw || r->y + r->h > ih) return -1;
    return 1;
}

int qol_thumb_meta_parse(const char *s, int img_w, int img_h, QolThumbMeta *m) {
    if (!m) return -1;
    QolThumbMeta t = {0};
    s = qol_meta_lit(s, "v1 fnv1a64=");
    for (int i = 0; i < 16 && s; i++, s++) {
        char c = *s;
        int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (v < 0) return -1;
        t.digest = t.digest << 4 | (uint64_t)v;
    }
    s = qol_meta_rect(qol_meta_lit(s, " top="), &t.top);
    s = qol_meta_rect(qol_meta_lit(s, " bottom="), &t.bottom);
    if (!s || *s) return -1;
    int a = qol_rect_state(&t.top, img_w, img_h), b = qol_rect_state(&t.bottom, img_w, img_h);
    if (a < 0 || b < 0 || a + b == 0) return -1;
    *m = t;
    return 0;
}

static uint32_t qol_crc_table[256];
static int qol_crc_ready;
static uint32_t qol_crc32(uint32_t crc, const uint8_t *p, size_t n) {
    if (!qol_crc_ready) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            qol_crc_table[i] = c;
        }
        qol_crc_ready = 1;
    }
    crc = ~crc;
    for (size_t i = 0; i < n; i++) crc = qol_crc_table[(crc ^ p[i]) & 0xff] ^ (crc >> 8);
    return ~crc;
}
static uint32_t qol_adler32(const uint8_t *p, size_t n) {
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < n; i++) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return b << 16 | a;
}
static uint32_t qol_rd32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static void qol_wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static uint8_t qol_paeth(int a, int b, int c) {
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return (uint8_t)(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}
/* filter type f applied to one row (n bytes, 3 per pixel); prev = NULL for the first row */
static void qol_filter_row(int f, const uint8_t *cur, const uint8_t *prev, uint8_t *out, size_t n) {
    for (size_t i = 0; i < n; i++) {
        int a = i >= 3 ? cur[i - 3] : 0, b = prev ? prev[i] : 0, c = prev && i >= 3 ? prev[i - 3] : 0;
        int p = f == 1 ? a : f == 2 ? b : f == 3 ? (a + b) / 2 : f == 4 ? qol_paeth(a, b, c) : 0;
        out[i] = (uint8_t)(cur[i] - p);
    }
}
/* a chunk at *o: length, type, data, CRC */
static void qol_put_chunk(uint8_t *buf, size_t *o, const char *type, const uint8_t *d, size_t n) {
    qol_wr32(buf + *o, (uint32_t)n);
    memcpy(buf + *o + 4, type, 4);
    if (n && d != buf + *o + 8) memcpy(buf + *o + 8, d, n);   /* (tEXt is assembled in place) */
    qol_wr32(buf + *o + 8 + n, qol_crc32(0, buf + *o + 4, n + 4));
    *o += 12 + n;
}

int qol_png_encode(const uint8_t *rgb, int w, int h, const char *key, const char *text, const QolCodec *c,
                   uint8_t **out, size_t *on) {
    if (!rgb || !out || !on || w < 1 || h < 1 || w > QOL_PNG_MAX_DIM || h > QOL_PNG_MAX_DIM) return -1;
    size_t klen = key && text ? strlen(key) : 0, tlen = klen ? strlen(text) : 0;
    if (key && text && (klen < 1 || klen > 79 || klen + 1 + tlen > QOL_PNG_TEXT_MAX)) return -1;   /* as the reader takes */
    size_t stride = (size_t)w * 3, raw_n = (size_t)h * (1 + stride);
    uint8_t *raw = malloc(raw_n), *cand = malloc(stride);
    /* stored deflate: zlib header, 5 bytes per 65535-byte block, Adler-32 */
    size_t cap = 2 + raw_n + 5 * (raw_n / 65535 + 1) + 4;
    uint8_t *z = malloc(cap);
    if (!raw || !cand || !z) {
        free(raw); free(cand); free(z);
        return -1;
    }
    for (int y = 0; y < h; y++) {   /* per row, the filter with the smallest sum of |signed byte| */
        const uint8_t *cur = rgb + (size_t)y * stride, *prev = y ? rgb + (size_t)(y - 1) * stride : NULL;
        uint8_t *dst = raw + (size_t)y * (1 + stride);
        unsigned long best = ~0ul;
        for (int f = 0; f < 5; f++) {
            qol_filter_row(f, cur, prev, cand, stride);
            unsigned long sum = 0;
            for (size_t i = 0; i < stride; i++) sum += (unsigned long)abs((int)(int8_t)cand[i]);
            if (sum < best) {
                best = sum;
                dst[0] = (uint8_t)f;
                memcpy(dst + 1, cand, stride);
            }
        }
    }
    free(cand);
    size_t zn = cap;
    if (!c || !c->deflate || c->deflate(z, &zn, raw, raw_n) != 0 || zn > cap) {
        zn = 0;
        z[zn++] = 0x78;
        z[zn++] = 0x01;
        for (size_t o = 0; o < raw_n || o == 0;) {
            size_t len = raw_n - o > 65535 ? 65535 : raw_n - o;
            z[zn++] = (uint8_t)(o + len == raw_n);
            z[zn++] = (uint8_t)len; z[zn++] = (uint8_t)(len >> 8);
            z[zn++] = (uint8_t)~len; z[zn++] = (uint8_t)(~len >> 8);
            memcpy(z + zn, raw + o, len);
            zn += len;
            o += len;
            if (o == raw_n) break;
        }
        qol_wr32(z + zn, qol_adler32(raw, raw_n));
        zn += 4;
    }
    free(raw);
    size_t tn = klen ? klen + 1 + tlen : 0, total = 8 + 25 + (tn ? 12 + tn : 0) + 12 + zn + 12;
    uint8_t *png = malloc(total), ihdr[13];
    if (!png) {
        free(z);
        return -1;
    }
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    size_t o = 8;
    memcpy(png, sig, 8);
    qol_wr32(ihdr, (uint32_t)w);
    qol_wr32(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    qol_put_chunk(png, &o, "IHDR", ihdr, 13);
    if (tn) {   /* key, NUL, text: assembled in place */
        memcpy(png + o + 8, key, klen);
        png[o + 8 + klen] = 0;
        memcpy(png + o + 8 + klen + 1, text, tlen);
        qol_put_chunk(png, &o, "tEXt", png + o + 8, tn);
    }
    qol_put_chunk(png, &o, "IDAT", z, zn);
    qol_put_chunk(png, &o, "IEND", NULL, 0);
    free(z);
    *out = png;
    *on = o;
    return 0;
}

/* stored deflate blocks only (what qol_png_encode writes without a codec): exactly n bytes out */
static int qol_inflate_stored(uint8_t *dst, size_t n, const uint8_t *s, size_t sn) {
    if (sn < 2 + 4) return -1;
    if ((s[0] & 0x0f) != 8 || (s[0] >> 4) > 7 || (s[1] & 0x20) || ((unsigned)s[0] << 8 | s[1]) % 31) return -1;
    size_t i = 2, o = 0;
    for (;;) {
        if (sn - i < 5) return -1;
        uint8_t hdr = s[i];
        if ((hdr >> 1 & 3) != 0) return -1;
        size_t len = (size_t)s[i + 1] | (size_t)s[i + 2] << 8, nlen = (size_t)s[i + 3] | (size_t)s[i + 4] << 8;
        if ((len ^ nlen) != 0xffff) return -1;
        i += 5;
        if (len > sn - i || len > n - o) return -1;
        memcpy(dst + o, s + i, len);
        i += len;
        o += len;
        if (hdr & 1) break;
    }
    if (o != n || sn - i != 4 || qol_rd32(s + i) != qol_adler32(dst, n)) return -1;
    return 0;
}

int qol_png_decode(const uint8_t *png, size_t n, const QolCodec *c, const char *key, uint8_t **rgb, int *w,
                   int *h, char *text, size_t tcap) {
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    if (rgb) *rgb = NULL;
    if (text && tcap) text[0] = 0;
    if (!png || !rgb || !w || !h) return QOL_PNG_ESIG;
    if (n > QOL_PNG_MAX_BYTES) return QOL_PNG_ESIZE;
    if (n < 8 || memcmp(png, sig, 8)) return QOL_PNG_ESIG;
    uint32_t iw = 0, ih = 0;
    int have_text = 0, seen_idat = 0, idat_done = 0, rc = QOL_PNG_ECHUNK;
    size_t o = 8, zn = 0;
    uint8_t *z = malloc(n);
    if (!z) return QOL_PNG_EMEM;
    for (;;) {
        if (n - o < 12) goto out;   /* no IEND */
        uint32_t len = qol_rd32(png + o);
        if (len > n - o - 12) goto out;
        const uint8_t *type = png + o + 4, *d = png + o + 8;
        if (qol_rd32(d + len) != qol_crc32(0, type, (size_t)len + 4)) {
            rc = QOL_PNG_ECRC;
            goto out;
        }
        int first = o == 8;
        if (first != !memcmp(type, "IHDR", 4)) {
            rc = QOL_PNG_EHDR;
            goto out;
        }
        if (first) {
            if (len != 13) { rc = QOL_PNG_EHDR; goto out; }
            iw = qol_rd32(d);
            ih = qol_rd32(d + 4);
            if (iw < 1 || ih < 1 || iw > QOL_PNG_MAX_DIM || ih > QOL_PNG_MAX_DIM || d[8] != 8 || d[9] != 2 ||
                d[10] || d[11] || d[12]) {
                rc = QOL_PNG_EHDR;
                goto out;
            }
        } else if (!memcmp(type, "IDAT", 4)) {
            if (idat_done) goto out;   /* IDAT chunks must be consecutive */
            seen_idat = 1;
            memcpy(z + zn, d, len);
            zn += len;
        } else if (!memcmp(type, "IEND", 4)) {
            if (len || o + 12 != n) goto out;   /* IEND is empty and last */
            break;
        } else {
            if (seen_idat) idat_done = 1;
            if (!memcmp(type, "tEXt", 4)) {
                const uint8_t *nul = len ? memchr(d, 0, len) : NULL;
                if (len > QOL_PNG_TEXT_MAX || !nul) {
                    rc = QOL_PNG_ETEXT;
                    goto out;
                }
                size_t klen = (size_t)(nul - d), vlen = len - klen - 1;
                if (key && klen == strlen(key) && !memcmp(d, key, klen)) {
                    if (have_text || memchr(nul + 1, 0, vlen) || (text && vlen >= tcap)) {
                        rc = QOL_PNG_ETEXT;
                        goto out;
                    }
                    have_text = 1;
                    if (text && tcap) {
                        memcpy(text, nul + 1, vlen);
                        text[vlen] = 0;
                    }
                }
            } else if (!(type[0] & 0x20)) {
                goto out;   /* an unknown critical chunk */
            }
        }
        o += 12 + (size_t)len;
    }
    rc = QOL_PNG_EDATA;
    if (!seen_idat) goto out;
    size_t stride = (size_t)iw * 3, raw_n = (size_t)ih * (1 + stride);
    uint8_t *raw = malloc(raw_n), *img = malloc((size_t)iw * ih * 3);
    if (!raw || !img) {
        free(raw); free(img);
        rc = QOL_PNG_EMEM;
        goto out;
    }
    size_t got = raw_n;
    int ok = c && c->inflate ? c->inflate(raw, &got, z, zn) == 0 && got == raw_n
                             : qol_inflate_stored(raw, raw_n, z, zn) == 0;
    if (!ok) {
        free(raw); free(img);
        goto out;
    }
    for (uint32_t y = 0; y < ih; y++) {
        const uint8_t *src = raw + (size_t)y * (1 + stride) + 1;
        uint8_t f = src[-1], *cur = img + (size_t)y * stride, *prev = y ? cur - stride : NULL;
        if (f > 4) {
            free(raw); free(img);
            rc = QOL_PNG_EFILTER;
            goto out;
        }
        for (size_t i = 0; i < stride; i++) {
            int a = i >= 3 ? cur[i - 3] : 0, b = prev ? prev[i] : 0, cc = prev && i >= 3 ? prev[i - 3] : 0;
            int p = f == 1 ? a : f == 2 ? b : f == 3 ? (a + b) / 2 : f == 4 ? qol_paeth(a, b, cc) : 0;
            cur[i] = (uint8_t)(src[i] + p);
        }
    }
    free(raw);
    *rgb = img;
    *w = (int)iw;
    *h = (int)ih;
    rc = QOL_PNG_OK;
out:
    free(z);
    if (rc != QOL_PNG_OK && text && tcap) text[0] = 0;
    return rc;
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

/* ------------------------------------------------------------------ cursor auto-hide */
void qol_cursor_init(QolCursor *c) {
    memset(c, 0, sizeof *c);
}

int qol_cursor_force_show(QolCursor *c) {
    c->acc_x = 0.0f;
    c->acc_y = 0.0f;
    if (!c->hidden) return 0;
    c->hidden = 0;
    return 1;
}

int qol_cursor_on_pad_button(QolCursor *c, int suppressed) {
    if (suppressed) return qol_cursor_force_show(c);
    c->acc_x = 0.0f;
    c->acc_y = 0.0f;
    if (c->hidden) return 0;
    c->hidden = 1;
    return 1;
}

int qol_cursor_on_pad_axis(QolCursor *c, int value, int suppressed) {
    if (suppressed) return qol_cursor_force_show(c);
    if (value > -QOL_CURSOR_AXIS_DEADZONE && value < QOL_CURSOR_AXIS_DEADZONE) return 0;
    c->acc_x = 0.0f;
    c->acc_y = 0.0f;
    if (c->hidden) return 0;
    c->hidden = 1;
    return 1;
}

int qol_cursor_on_mouse_motion(QolCursor *c, float dx, float dy, int is_touch) {
    if (is_touch || !c->hidden) return 0;
    if (!isfinite(dx) || !isfinite(dy) || (dx == 0.0f && dy == 0.0f)) return 0;
    c->acc_x += dx;
    c->acc_y += dy;
    if (c->acc_x * c->acc_x + c->acc_y * c->acc_y < QOL_CURSOR_MOUSE_DIST_SQ) return 0;
    c->hidden = 0;
    c->acc_x = 0.0f;
    c->acc_y = 0.0f;
    return 1;
}

int qol_cursor_on_mouse_button(QolCursor *c, int is_touch) {
    if (is_touch || !c->hidden) return 0;
    c->hidden = 0;
    c->acc_x = 0.0f;
    c->acc_y = 0.0f;
    return 1;
}
