/* Host test for native/platform/qol.c: input record / replay, colour-vision correction, settings
 * search, hold-to-toggle, walk, volume, controller light, report helpers, durable writes.
 *   clang -m32|-m64 -std=gnu11 -Wall -Wextra -Werror native/platform/qol.c \
 *         native/platform/test/qol_test.c -lm -o qol_test && ./qol_test
 * (tools/run_host_tests.sh runs it.) */
#include "../qol.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)

enum { K_A = 1u << 0, K_B = 1u << 1, K_L = 1u << 9, K_R = 1u << 8, K_ZL = 1u << 14,
       K_CRIGHT = 1u << 28, K_CUP = 1u << 30 };

static QolFrame fr(uint32_t held, int cx, int cy, int touch, int tx, int ty) {
    QolFrame f = {held, (int16_t)cx, (int16_t)cy, (uint8_t)touch, (int16_t)tx, (int16_t)ty};
    return f;
}
static int same(const QolFrame *a, const QolFrame *b) {
    return a->held == b->held && a->cx == b->cx && a->cy == b->cy && a->touch == b->touch &&
           (!a->touch || (a->tx == b->tx && a->ty == b->ty));
}

static void test_buttons(void) {
    char b[64];
    qol_format_buttons(0, b, sizeof b);
    CHECK(!strcmp(b, "-"));
    qol_format_buttons(K_A | K_CUP, b, sizeof b);
    CHECK(!strcmp(b, "A+CUP"));
    uint32_t v = 0;
    CHECK(qol_parse_buttons("a+cup", 5, &v) == 0 && v == (K_A | K_CUP));
    CHECK(qol_parse_buttons("-", 1, &v) == 0 && v == 0);
    CHECK(qol_parse_buttons("ZL+0x40000", 10, &v) == 0 && v == (K_ZL | 0x40000u));
    CHECK(qol_parse_buttons("NOPE", 4, &v) == -1);
    qol_format_buttons(K_ZL | (1u << 18), b, sizeof b);   /* a bit with no name round-trips as hex */
    CHECK(qol_parse_buttons(b, strlen(b), &v) == 0 && v == (K_ZL | (1u << 18)));
}

/* record a frame sequence (with a mark in the middle), replay the text, get the same frames back */
static void test_record_replay_roundtrip(void) {
    QolFrame seq[40];
    int n = 0;
    for (int i = 0; i < 5; i++) seq[n++] = fr(0, 0, 0, 0, 0, 0);
    for (int i = 0; i < 4; i++) seq[n++] = fr(K_A, 0, 0, 0, 0, 0);
    for (int i = 0; i < 3; i++) seq[n++] = fr(K_A | K_CRIGHT, 156, 0, 0, 0, 0);
    for (int i = 0; i < 2; i++) seq[n++] = fr(0, 37, -12, 0, 0, 0);    /* analogue under the bit threshold */
    for (int i = 0; i < 6; i++) seq[n++] = fr(0, 0, 0, 1, 160, 120);  /* touch */
    seq[n++] = fr(K_B, 0, 0, 1, 10, 230);
    for (int i = 0; i < 3; i++) seq[n++] = fr(0, 0, 0, 0, 0, 0);
    char text[4096] = "# albw-record v1\n";
    char line[256];
    QolRecorder r;
    qol_rec_init(&r);
    for (int i = 0; i < n; i++) {
        if (i == 9) {   /* checkpoint before frame 9 */
            if (qol_rec_flush(&r, line, sizeof line)) strcat(text, line);
            qol_format_mark(line, sizeof line, 1.5f, -2.25f, 30.125f);
            strcat(text, line);
        }
        if (qol_rec_push(&r, &seq[i], line, sizeof line)) strcat(text, line);
    }
    if (qol_rec_flush(&r, line, sizeof line)) strcat(text, line);
    CHECK(strstr(text, "wait 5\n") != NULL);
    CHECK(strstr(text, "hold A 4\n") != NULL);
    CHECK(strstr(text, "mark 1.500 -2.250 30.125\n") != NULL);

    QolReplay rp;
    qol_replay_init(&rp, text);
    QolFrame f;
    float mk[3];
    int got = 0, marks = 0, rc;
    while ((rc = qol_replay_next(&rp, &f, mk)) != QOL_RP_END) {
        if (rc == QOL_RP_ERROR) { fprintf(stderr, "replay error: %s\n%s", rp.err, text); g_fail++; break; }
        if (rc == QOL_RP_MARK) {
            CHECK(got == 9);
            CHECK(fabsf(mk[0] - 1.5f) < 1e-4f && fabsf(mk[1] + 2.25f) < 1e-4f && fabsf(mk[2] - 30.125f) < 1e-4f);
            marks++;
            continue;
        }
        CHECK(got < n);
        if (got < n && !same(&f, &seq[got])) {
            fprintf(stderr, "frame %d differs: held %x/%x cx %d/%d touch %d/%d\n", got, f.held, seq[got].held,
                    f.cx, seq[got].cx, f.touch, seq[got].touch);
            g_fail++;
        }
        got++;
    }
    CHECK(got == n);
    CHECK(marks == 1);
}

/* the ALBW_ROUTE words replay as the route would play them */
static void test_replay_route_words(void) {
    QolReplay rp;
    QolFrame f;
    float mk[3];
    qol_replay_init(&rp, "press A 2;wait 1\nhold CUP 2 ; touch 5 6 1\n");
    uint32_t want[] = {K_A, K_A, 0, 0, K_CUP, K_CUP, 0, 0};
    int touch[] = {0, 0, 0, 0, 0, 0, 1, 0};
    for (int i = 0; i < 8; i++) {
        CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_FRAME);
        CHECK(f.held == want[i]);
        CHECK(f.touch == touch[i]);
        if (want[i] == K_CUP) CHECK(f.cy == 156 && f.cx == 0);   /* bits without "stick": full deflection */
        if (touch[i]) CHECK(f.tx == 5 && f.ty == 6);
    }
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_END);

    qol_replay_init(&rp, "wait 1\ngoto 4 12\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_FRAME);
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR);
    CHECK(strstr(rp.err, "line 2") != NULL);
    qol_replay_init(&rp, "hold BOGUS 3\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR);
    qol_replay_init(&rp, "mark 1 2\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR);
    qol_replay_init(&rp, "");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_END);
}

static void test_mark_divergence(void) {
    float a[3] = {0, 0, 0}, b[3] = {0.3f, 0, 0.4f}, d;
    CHECK(!qol_mark_diverged(a, b, 0.6f, &d));
    CHECK(fabsf(d - 0.5f) < 1e-5f);
    CHECK(qol_mark_diverged(a, b, 0.4f, &d));
    float c[3] = {0, 2.0f, 0};
    CHECK(qol_mark_diverged(a, c, 1.0f, &d));   /* fell off a ledge: height counts too */
}

static float lum(const float c[3]) {
    float l[3];
    for (int i = 0; i < 3; i++) l[i] = powf(c[i], 2.2f);
    return 0.2126f * l[0] + 0.7152f * l[1] + 0.0722f * l[2];
}
static float dist3(const float a[3], const float b[3]) {
    return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

static void test_cvd(void) {
    float o[3];
    const float red[3] = {0.85f, 0.15f, 0.1f}, green[3] = {0.35f, 0.55f, 0.1f};
    qol_cvd_apply(QOL_CVD_OFF, red, o);
    CHECK(o[0] == red[0] && o[1] == red[1] && o[2] == red[2]);
    for (int m = QOL_CVD_PROTAN; m < QOL_CVD_COUNT; m++) {
        /* greys stay grey */
        for (int g = 0; g <= 10; g++) {
            float v = g / 10.0f, in[3] = {v, v, v};
            qol_cvd_apply(m, in, o);
            CHECK(fabsf(o[0] - v) < 2e-3f && fabsf(o[1] - v) < 2e-3f && fabsf(o[2] - v) < 2e-3f);
        }
        /* in gamut and luminance kept, over a grid of colours */
        int lum_ok = 1, gamut_ok = 1;
        for (int r = 0; r <= 4; r++)
            for (int g = 0; g <= 4; g++)
                for (int b = 0; b <= 4; b++) {
                    float in[3] = {r / 4.0f, g / 4.0f, b / 4.0f};
                    qol_cvd_apply(m, in, o);
                    for (int k = 0; k < 3; k++) if (!(o[k] >= 0.0f && o[k] <= 1.0f)) gamut_ok = 0;
                    if (fabsf(lum(o) - lum(in)) > 0.02f) lum_ok = 0;
                }
        CHECK(gamut_ok);
        CHECK(lum_ok);
    }
    /* the point: a red / green pair a protan or deutan viewer confuses is further apart after the
     * correction, as that viewer sees it; the same for a blue / green pair and tritan */
    for (int m = QOL_CVD_PROTAN; m <= QOL_CVD_DEUTAN; m++) {
        float s1[3], s2[3], c1[3], c2[3], t1[3], t2[3];
        qol_cvd_simulate(m, red, s1);
        qol_cvd_simulate(m, green, s2);
        qol_cvd_apply(m, red, c1);
        qol_cvd_apply(m, green, c2);
        qol_cvd_simulate(m, c1, t1);
        qol_cvd_simulate(m, c2, t2);
        CHECK(dist3(t1, t2) > dist3(s1, s2) * 1.15f);
    }
    {
        const float blue[3] = {0.2f, 0.45f, 0.8f}, teal[3] = {0.2f, 0.6f, 0.45f};
        float s1[3], s2[3], c1[3], c2[3], t1[3], t2[3];
        qol_cvd_simulate(QOL_CVD_TRITAN, blue, s1);
        qol_cvd_simulate(QOL_CVD_TRITAN, teal, s2);
        qol_cvd_apply(QOL_CVD_TRITAN, blue, c1);
        qol_cvd_apply(QOL_CVD_TRITAN, teal, c2);
        qol_cvd_simulate(QOL_CVD_TRITAN, c1, t1);
        qol_cvd_simulate(QOL_CVD_TRITAN, c2, t2);
        CHECK(dist3(t1, t2) > dist3(s1, s2) * 1.15f);
    }
    /* the matrices are Machado's: rows sum to 1 (white maps to white) */
    static const float M[3][9] = {{QOL_CVD_PROTAN_M}, {QOL_CVD_DEUTAN_M}, {QOL_CVD_TRITAN_M}};
    for (int m = 0; m < 3; m++)
        for (int r = 0; r < 3; r++) CHECK(fabsf(M[m][3 * r] + M[m][3 * r + 1] + M[m][3 * r + 2] - 1.0f) < 1e-5f);
    CHECK(strstr(QOL_CVD_GLSL, "mat3(0.152286, 1.052583, -0.204868,") != NULL);   /* not "mat3((..." */
    CHECK(!strcmp(qol_cvd_name(QOL_CVD_DEUTAN), "Deuteranopia"));
    CHECK(!strcmp(qol_cvd_name(QOL_CVD_OFF), "Off"));
}

static void test_search(void) {
    const char *row[] = {"Master volume", "80%", "Loudness of all game sound."};
    CHECK(qol_search_match("vol", row, 3));
    CHECK(qol_search_match("  VOLUME  sound ", row, 3));
    CHECK(qol_search_match("80", row, 3));
    CHECK(!qol_search_match("volume rumble", row, 3));
    CHECK(qol_search_match("", row, 3));
    const char *row2[] = {"Brightness", NULL, NULL};
    CHECK(qol_search_match("bright", row2, 3));
    CHECK(!qol_search_match("x", row2, 3));
}

static void test_toggle(void) {
    QolToggle t = {0, 0, 0};
    uint32_t mask = K_L;
    CHECK(qol_toggle_apply(&t, K_L, mask) == K_L);           /* press: latched */
    CHECK(qol_toggle_apply(&t, 0, mask) == K_L);             /* released: still held */
    CHECK(qol_toggle_apply(&t, K_A, mask) == (K_L | K_A));   /* other buttons pass through */
    CHECK(qol_toggle_apply(&t, K_L, mask) == 0);             /* second press: let go */
    CHECK(qol_toggle_apply(&t, K_L, mask) == 0);             /* holding does not re-latch */
    CHECK(qol_toggle_apply(&t, 0, mask) == 0);
    CHECK(qol_toggle_apply(&t, K_L, mask) == K_L);
    /* reset (menu opened / focus lost) while held: the latch drops and the button must come up
     * before it can latch again */
    qol_toggle_reset(&t, K_L);
    CHECK(qol_toggle_apply(&t, K_L, mask) == 0);
    CHECK(qol_toggle_apply(&t, K_L, mask) == 0);
    CHECK(qol_toggle_apply(&t, 0, mask) == 0);
    CHECK(qol_toggle_apply(&t, K_L, mask) == K_L);
    /* a button not in toggle mode is plain hold */
    CHECK(qol_toggle_apply(&t, K_R, mask) == (K_R | K_L));
    CHECK(qol_toggle_apply(&t, 0, mask) == K_L);
    /* taking a button out of toggle mode drops its latch */
    CHECK(qol_toggle_apply(&t, 0, 0) == 0);
}

static void test_walk_volume(void) {
    int16_t x = 156, y = -156;
    qol_walk_scale(&x, &y, 55);
    CHECK(x == 86 && y == -86);
    x = 156, y = 0;
    qol_walk_scale(&x, &y, 10);   /* clamped to QOL_WALK_MIN */
    CHECK(x == 47);
    x = 100, y = 0;
    qol_walk_scale(&x, &y, 200);  /* clamped to QOL_WALK_MAX */
    CHECK(x == 90);
    CHECK(qol_volume_gain(0) == 0.0f);
    CHECK(qol_volume_gain(100) == 1.0f);
    CHECK(fabsf(qol_volume_gain(50) - 0.25f) < 1e-6f);
    CHECK(qol_volume_gain(-5) == 0.0f && qol_volume_gain(150) == 1.0f);
    for (int p = 1; p <= 100; p++) CHECK(qol_volume_gain(p) > qol_volume_gain(p - 1));
}

static void test_led(void) {
    QolLed l;
    qol_led_reset(&l);
    CHECK(qol_led_step(&l, -1, -1, 0) == 1);   /* first frame: send the resting colour */
    uint8_t rest[3] = {l.rgb[0], l.rgb[1], l.rgb[2]};
    CHECK(qol_led_step(&l, -1, -1, 0) == 0);   /* unchanged: nothing to send */
    CHECK(qol_led_step(&l, 12, 12, 0) == 0);
    CHECK(qol_led_step(&l, 8, 12, 0) == 1);    /* damage: red flash */
    CHECK(l.rgb[0] == 255 && l.rgb[1] == 0 && l.rgb[2] == 0);
    for (int i = 0; i < QOL_LED_FLASH_FRAMES + 2; i++) qol_led_step(&l, 8, 12, 0);
    CHECK(!memcmp(l.rgb, rest, 3));            /* faded back */
    CHECK(qol_led_step(&l, 10, 12, 0) == 0);   /* healing: no flash */
    /* low health: amber, breathing (the brightness moves) */
    int lo = 999, hi = -1;
    for (int i = 0; i < QOL_LED_BREATH_FRAMES; i++) {
        qol_led_step(&l, 2, 12, 1);
        CHECK(l.rgb[0] >= l.rgb[1] && l.rgb[2] == 0);
        if (l.rgb[0] < lo) lo = l.rgb[0];
        if (l.rgb[0] > hi) hi = l.rgb[0];
    }
    CHECK(hi - lo > 100);
    CHECK(lo > 0);
    qol_led_step(&l, 1, 12, 1);                /* hit while low: the flash wins */
    CHECK(l.rgb[0] == 255 && l.rgb[1] == 0);
    qol_led_step(&l, -1, -1, 0);               /* player gone (title): resting, no flash next time */
    CHECK(!memcmp(l.rgb, rest, 3));
    CHECK(qol_led_step(&l, 12, 12, 0) == 0);
}

static void test_report(void) {
    char out[256];
    const char *sec[] = {"/home/alice", "alice", ""};
    const char *rep[] = {"~", "<user>", "x"};
    qol_redact("log at /home/alice/.config/albw (alice) ok", out, sizeof out, sec, rep, 3);
    CHECK(!strcmp(out, "log at ~/.config/albw (<user>) ok"));
    qol_redact("abc", out, 3, sec, rep, 2);    /* truncated, still terminated */
    CHECK(!strcmp(out, "ab"));
    const char *sec2[] = {"C:\\Users\\Bob"};
    const char *rep2[] = {"%USERPROFILE%"};
    qol_redact("C:\\Users\\Bob\\AppData", out, sizeof out, sec2, rep2, 1);
    CHECK(!strcmp(out, "%USERPROFILE%\\AppData"));
    qol_report_name(out, sizeof out, 2026, 12, 7, 9, 5, 3);
    CHECK(!strcmp(out, "albw-report-20261207-090503"));
    qol_format_startup(out, sizeof out, 1000000, 13000000, 0, 411000000);
    CHECK(!strcmp(out, "startup: rom 12 ms, prewarm - ms, first_frame 410 ms"));
}

static int file_text(const char *p, char *buf, size_t n) {
    FILE *f = fopen(p, "r");
    if (!f) return -1;
    size_t k = fread(buf, 1, n - 1, f);
    buf[k] = 0;
    fclose(f);
    return 0;
}

static void test_files(void) {
    char dir[] = "/tmp/qol_testXXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    char log[300], log1[300], buf[64];
    snprintf(log, sizeof log, "%s/albw.log", dir);
    snprintf(log1, sizeof log1, "%s/albw.log.1", dir);
    CHECK(qol_rotate_log(log) == 0);                       /* nothing to rotate */
    FILE *f = fopen(log, "w"); fputs("first", f); fclose(f);
    CHECK(qol_rotate_log(log) == 1);
    CHECK(access(log, F_OK) != 0 && file_text(log1, buf, sizeof buf) == 0 && !strcmp(buf, "first"));
    f = fopen(log, "w"); fputs("second", f); fclose(f);
    CHECK(qol_rotate_log(log) == 1);                       /* replaces the older .1 */
    CHECK(file_text(log1, buf, sizeof buf) == 0 && !strcmp(buf, "second"));

    char cfg[300], tmp[300], tmp_live[340], tmp_dead[340], other[300];
    snprintf(cfg, sizeof cfg, "%s/layout.cfg", dir);
    snprintf(tmp, sizeof tmp, "%s/layout.cfg.tmp", dir);
    snprintf(other, sizeof other, "%s/input.cfg", dir);
    f = fopen(tmp, "w");
    fputs("half", f);
    CHECK(qol_fsync_file(f) == 0);
    fclose(f);
    FILE *nf = fopen("/dev/null", "w");
    if (nf) {
        fputs("x", nf);
        CHECK(fflush(nf) == 0);
        CHECK(fsync(fileno(nf)) != 0 && errno == EINVAL);
        CHECK(qol_fsync_file(nf) == 0);
        fclose(nf);
    }
    const char *paths[] = {cfg, other};
    /* Fresh legacy .tmp is NOT removed (could belong to an active older-build writer) */
    CHECK(qol_remove_stale_tmp(paths, 2) == 0);
    CHECK(access(tmp, F_OK) == 0);
    /* Aged legacy .tmp IS removed */
    struct utimbuf old_t = {time(NULL) - 120, time(NULL) - 120};
    CHECK(utime(tmp, &old_t) == 0);
    CHECK(qol_remove_stale_tmp(paths, 2) == 1);
    CHECK(access(tmp, F_OK) != 0);
    /* Live-PID exclusive .tmp.<pid>.<seq> is preserved; dead-PID one is removed */
    snprintf(tmp_live, sizeof tmp_live, "%s.tmp.%u.1", cfg, (unsigned)getpid());
    f = fopen(tmp_live, "w"); fputs("live", f); fclose(f);
    pid_t dead_pid = fork();
    if (dead_pid == 0) _exit(0);
    CHECK(dead_pid > 0);
    int st = 0;
    if (dead_pid > 0) waitpid(dead_pid, &st, 0);
    snprintf(tmp_dead, sizeof tmp_dead, "%s.tmp.%u.1", cfg, (unsigned)dead_pid);
    f = fopen(tmp_dead, "w"); fputs("dead", f); fclose(f);
    CHECK(qol_remove_stale_tmp(paths, 2) == 1);
    CHECK(access(tmp_dead, F_OK) != 0);
    CHECK(access(tmp_live, F_OK) == 0);
    remove(tmp_live);
    CHECK(qol_remove_stale_tmp(paths, 2) == 0);
    /* Failed log rotation preserves .1 and returns -1 (directory over .1 blocks rename) */
    char badlog[300], badlog1[300];
    snprintf(badlog, sizeof badlog, "%s/fail.log", dir);
    snprintf(badlog1, sizeof badlog1, "%s/fail.log.1", dir);
    CHECK(mkdir(badlog1, 0755) == 0);
    f = fopen(badlog, "w"); fputs("keep", f); fclose(f);
    CHECK(qol_rotate_log(badlog) == -1);
    CHECK(file_text(badlog, buf, sizeof buf) == 0 && !strcmp(buf, "keep"));
    remove(badlog);
    rmdir(badlog1);
    remove(log1);
    rmdir(dir);
}

/* review fixes (PR #76): strict replay steps, long button masks, mark line numbers, redaction
 * case, toggle reset against whatever is held */
static void test_review_fixes(void) {
    QolReplay rp;
    QolFrame f;
    float mk[3];
    /* trailing garbage is an error, not a silent "hold A 6" */
    qol_replay_init(&rp, "hold A garbage\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR);
    qol_replay_init(&rp, "touch 10 20 5 extra\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR);
    qol_replay_init(&rp, "touch 10 20 bogus\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR);
    /* options without a frame count: the default 6 frames, the stick kept */
    qol_replay_init(&rp, "press A stick 50 0\n");
    for (int i = 0; i < 6; i++) {
        CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_FRAME);
        CHECK(f.held == K_A && f.cx == 50 && f.cy == 0);
    }
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_FRAME && f.held == 0);   /* press: release frame */
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_END);
    /* every named button plus unnamed bits: the recorder's line replays */
    uint32_t all = 0;
    for (int b = 0; b < 32; b++)
        if (b != 20) all |= 1u << b;   /* KEY_TOUCH is the touch flag, not a button */
    char line[256];
    QolRecorder r;
    qol_rec_init(&r);
    QolFrame big = fr(all, 0, 0, 0, 0, 0);
    qol_rec_push(&r, &big, line, sizeof line);
    qol_rec_push(&r, &big, line, sizeof line);
    CHECK(qol_rec_flush(&r, line, sizeof line) == 1);
    qol_replay_init(&rp, line);
    for (int i = 0; i < 2; i++) CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_FRAME && f.held == all);
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_END);
    /* a mark reports its own line, not the next one */
    qol_replay_init(&rp, "wait 1\nmark 1 2 3\nwait 1\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_FRAME);
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_MARK);
    CHECK(rp.step_line == 2);
    /* Windows paths and names are case-insensitive: so is the redaction */
    char out[256];
    const char *sec[] = {"C:\\Users\\Bob", "Bob"};
    const char *rep[] = {"%USERPROFILE%", "<user>"};
    qol_redact("c:\\users\\bob\\AppData BOB", out, sizeof out, sec, rep, 2);
    CHECK(!strcmp(out, "%USERPROFILE%\\AppData <user>"));
    /* reset against "everything held": a button held through it must come up first */
    QolToggle t = {0, 0, 0};
    CHECK(qol_toggle_apply(&t, K_B, K_B) == K_B);
    qol_toggle_reset(&t, ~0u);
    CHECK(qol_toggle_apply(&t, K_B, K_B) == 0);
    CHECK(qol_toggle_apply(&t, 0, K_B) == 0);
    CHECK(qol_toggle_apply(&t, K_B, K_B) == K_B);
    /* Sol review fixes: strict replay bounds/overflow/overlong steps & short-username redaction */
    char overlong[320];
    strcpy(overlong, "wait 1");
    memset(overlong + 6, ' ', 260);
    strcpy(overlong + 266, "garbage\n");
    qol_replay_init(&rp, overlong);
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR && strstr(rp.err, "line 1") != NULL);
    qol_replay_init(&rp, "hold A 1 stick 65536 0\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR);
    qol_replay_init(&rp, "hold A 1 stick -200 0\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR);
    qol_replay_init(&rp, "touch 320 0\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR);
    qol_replay_init(&rp, "touch 0 240\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR);
    qol_replay_init(&rp, "hold A 12stick 50 0\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR);
    qol_replay_init(&rp, "hold 0x100000001 1\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR);
    qol_replay_init(&rp, "hold 0x-1 1\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR);
    qol_replay_init(&rp, "wait 99999999999999999999\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR);
    qol_replay_init(&rp, "mark 1 2 nan\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR);
    qol_replay_init(&rp, "mark 1 2 1e50\n");
    CHECK(qol_replay_next(&rp, &f, mk) == QOL_RP_ERROR);
    const char *short_sec[] = {"al", "x"};
    const char *short_rep[] = {"<user>", "<user>"};
    qol_redact("Link albw /mnt/al/log (AL) x86 user=x", out, sizeof out, short_sec, short_rep, 2);
    CHECK(!strcmp(out, "Link albw /mnt/<user>/log (<user>) x86 user=<user>"));
}

int main(void) {
    test_buttons();
    test_review_fixes();
    test_record_replay_roundtrip();
    test_replay_route_words();
    test_mark_divergence();
    test_cvd();
    test_search();
    test_toggle();
    test_walk_volume();
    test_led();
    test_report();
    test_files();
    printf("qol: %d checks, %d failed (%d-bit)\n", g_checks, g_fail, (int)(sizeof(void *) * 8));
    return g_fail != 0;
}
