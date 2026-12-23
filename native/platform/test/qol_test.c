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
/* ALBW_RECORD and the controller's item strip / bottom menu (PR #133, finding A1): their actions are not in a
 * recording, so the log says so when recording starts, and once more the first time either is used */
static void test_record_menu_warning(void) {
    CHECK(strstr(QOL_REC_MENU_START, "warning") && strstr(QOL_REC_MENU_START, "item strip") &&
          strstr(QOL_REC_MENU_START, "bottom menu") && strstr(QOL_REC_MENU_START, "not fully recorded"));
    CHECK(strstr(QOL_REC_MENU_USED, "warning") && strstr(QOL_REC_MENU_USED, "%ld"));
    int warned = 0;
    CHECK(qol_rec_menu_used(&warned, 0) == 0);   /* not used yet: nothing */
    CHECK(qol_rec_menu_used(&warned, 1) == 1);   /* first use: warn */
    CHECK(qol_rec_menu_used(&warned, 1) == 0);   /* still open, or used again: once per session */
    CHECK(qol_rec_menu_used(&warned, 0) == 0);
    CHECK(qol_rec_menu_used(&warned, 1) == 0);
    CHECK(warned == 1);
}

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
    /* the menu passes a row in its own language and in English: any field may hold a word; accents and case do not count */
    const char *both[] = {"Échelle 3D interne", "2x", "Résolution de l'image", "Internal 3D scale", "Rendering scale"};
    CHECK(qol_search_match("resolution", both, 5) && qol_search_match("RÉSOLUTION", both, 5));
    CHECK(qol_search_match("echelle internal", both, 5));   /* a word of each language */
    CHECK(qol_search_match("e\xCC\x81" "chelle", both, 5));    /* typed as e, then U+0301 */
    CHECK(!qol_search_match("resolutions", both, 5) && !qol_search_match("ÿ", both, 5));
    const char *more[] = {"Größe, Ñandú, ação, STRAßE", "屏幕布局 (F2)", "حجم القائمة"};
    CHECK(qol_search_match("grosse", more, 1) == 0 && qol_search_match("große nandu acao straße", more, 3));
    CHECK(qol_search_match("布局", more, 3) && qol_search_match("القائمة", more, 3));
    CHECK(!qol_search_match("局布", more, 3));
    const char *cut[] = {"caf\xC3", "\xE5\xB1"};   /* a letter cut in half is no letter, and nothing is read past the end */
    CHECK(qol_search_match("caf", cut, 2) && !qol_search_match("cafe", cut, 2) && !qol_search_match("屏", cut, 2));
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
    /* a long state path (the save-state folder allows ~4 KB): its .tmp is still found */
    char longp[4300], longtmp[4400], longdead[4500];
    int k = snprintf(longp, sizeof longp, "%s", dir), ends[8], nd = 0;
    while (k < 1300 && nd < 8) {   /* nested 200-char folders (NAME_MAX is 255) */
        longp[k++] = '/';
        for (int j = 0; j < 200; j++) longp[k++] = 'd';
        longp[k] = 0;
        CHECK(mkdir(longp, 0755) == 0);
        ends[nd++] = k;
    }
    snprintf(longp + k, sizeof longp - (size_t)k, "/slot1.state.png");
    snprintf(longtmp, sizeof longtmp, "%s.tmp", longp);
    snprintf(longdead, sizeof longdead, "%s.tmp.%u.1", longp, (unsigned)dead_pid);
    f = fopen(longtmp, "w");
    CHECK(f != NULL);
    FILE *fdp = fopen(longdead, "w");
    CHECK(fdp != NULL);
    if (fdp) fclose(fdp);
    if (f) {
        fclose(f);
        CHECK(utime(longtmp, &old_t) == 0);
        const char *lp[] = {longp};
        CHECK(qol_remove_stale_tmp(lp, 1) == 2);
        CHECK(access(longtmp, F_OK) != 0);
        CHECK(access(longdead, F_OK) != 0);
        remove(longtmp);
    }
    remove(longdead);
    while (nd > 0) { longp[ends[--nd]] = 0; rmdir(longp); }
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

/* ------------------------------------------------------------------ save-state thumbnails */
#include <zlib.h>
static int z_deflate(uint8_t *d, size_t *dn, const uint8_t *s, size_t sn) {
    uLongf n = *dn;
    if (compress2(d, &n, s, sn, 9) != Z_OK) return -1;
    *dn = n;
    return 0;
}
static int z_inflate(uint8_t *d, size_t *dn, const uint8_t *s, size_t sn) {
    uLongf n = *dn;
    if (uncompress(d, &n, s, sn) != Z_OK || n != *dn) return -1;
    return 0;
}
static const QolCodec ZC = {z_deflate, z_inflate}, SC = {NULL, NULL};

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void put_be32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
/* offset of the length field of the first chunk of that type, -1 = none */
static long find_chunk(const uint8_t *p, size_t n, const char *type) {
    size_t o = 8;
    while (o + 12 <= n) {
        uint32_t len = be32(p + o);
        if (!memcmp(p + o + 4, type, 4)) return (long)o;
        o += 12 + (size_t)len;
    }
    return -1;
}
static void fix_crc(uint8_t *p, long o) {
    uint32_t len = be32(p + o);
    put_be32(p + o + 8 + len, (uint32_t)crc32(0, p + o + 4, len + 4));
}
static uint8_t *dup_png(const uint8_t *p, size_t n) { uint8_t *d = malloc(n + 64); memcpy(d, p, n); return d; }

static int decode_rc(const uint8_t *p, size_t n, const QolCodec *c) {
    uint8_t *rgb = NULL;
    int w, h;
    char t[QOL_PNG_TEXT_MAX + 1];
    int rc = qol_png_decode(p, n, c, QOL_THUMB_KEY, &rgb, &w, &h, t, sizeof t);
    free(rgb);
    return rc;
}

static uint8_t srgb8_of_linear(double l) {
    double s = l <= 0.0031308 ? 12.92 * l : 1.055 * pow(l, 1.0 / 2.4) - 0.055;
    return (uint8_t)lround(s * 255.0);
}

static void test_thumbs(void) {
    /* FNV-1a 64 reference values */
    CHECK(qol_fnv1a64(QOL_FNV64_INIT, "", 0) == 0xcbf29ce484222325ull);
    CHECK(qol_fnv1a64(QOL_FNV64_INIT, "a", 1) == 0xaf63dc4c8601ec8cull);
    CHECK(qol_fnv1a64(QOL_FNV64_INIT, "foobar", 6) == 0x85944171f73967e8ull);
    CHECK(qol_fnv1a64(qol_fnv1a64(QOL_FNV64_INIT, "foo", 3), "bar", 3) == 0x85944171f73967e8ull);

    CHECK(qol_thumb_width(400, 240) == 200);
    CHECK(qol_thumb_width(427, 240) == 214);
    CHECK(qol_thumb_width(320, 240) == 160);
    CHECK(qol_thumb_width(3200, 1920) == 200);
    CHECK(qol_thumb_width(10000, 10) == QOL_THUMB_MAX_W);
    CHECK(qol_thumb_width(1, 1000) == 1);
    CHECK(qol_thumb_width(0, 240) == 0 && qol_thumb_width(400, 0) == 0);

    /* a flat colour stays exactly that colour at any ratio */
    int sw = 800, sh = 480;
    uint8_t *src = malloc((size_t)sw * sh * 4), *dst = malloc(256 * 120 * 3);
    for (int i = 0; i < sw * sh; i++) { src[i * 4] = 77; src[i * 4 + 1] = 140; src[i * 4 + 2] = 200; src[i * 4 + 3] = 9; }
    CHECK(qol_downscale_rgba(src, sw, sh, dst, 200, 120) == 0);
    int flat = 1;
    for (int i = 0; i < 200 * 120; i++) flat &= dst[i * 3] == 77 && dst[i * 3 + 1] == 140 && dst[i * 3 + 2] == 200;
    CHECK(flat);
    CHECK(qol_downscale_rgba(src, 427, 240, dst, 214, 120) == 0);   /* 427 -> 214: fractional */
    flat = 1;
    for (int i = 0; i < 214 * 120; i++) flat &= dst[i * 3] == 77 && dst[i * 3 + 1] == 140 && dst[i * 3 + 2] == 200;
    CHECK(flat);
    /* black + white averaged in linear light: sRGB 188, not 128 */
    uint8_t cb[16] = {0, 0, 0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0, 0, 0, 255};
    CHECK(qol_downscale_rgba(cb, 2, 2, dst, 1, 1) == 0);
    CHECK(dst[0] == srgb8_of_linear(0.5) && dst[0] == 188 && dst[1] == 188 && dst[2] == 188);
    /* 3 -> 2 columns: dest 0 = src 0 + half of src 1, dest 1 = half of src 1 + src 2 */
    uint8_t c3[12] = {255, 255, 255, 255, 0, 0, 0, 255, 0, 0, 0, 255};
    CHECK(qol_downscale_rgba(c3, 3, 1, dst, 2, 1) == 0);
    CHECK(dst[0] == srgb8_of_linear(2.0 / 3.0) && dst[3] == 0);
    /* rows stay top first: 1 x 2 (white over black) -> 1 x 2 */
    uint8_t c2[8] = {255, 255, 255, 255, 0, 0, 0, 255};
    CHECK(qol_downscale_rgba(c2, 1, 2, dst, 1, 2) == 0 && dst[0] == 255 && dst[3] == 0);
    CHECK(qol_downscale_rgba(c2, 1, 2, dst, 0, 2) != 0 && qol_downscale_rgba(NULL, 1, 2, dst, 1, 1) != 0);
    CHECK(qol_downscale_rgba(c2, 1, 2, dst, 2, 2) != 0);   /* never upscales */
    free(src);

    /* metadata */
    QolThumbMeta m = {0x0123456789abcdefull, {0, 0, 200, 120}, {20, 120, 160, 120}}, m2;
    char t[QOL_PNG_TEXT_MAX];
    CHECK(qol_thumb_meta_format(t, sizeof t, &m) == 0);
    CHECK(!strcmp(t, "v1 fnv1a64=0123456789abcdef top=0,0,200,120 bottom=20,120,160,120"));
    CHECK(qol_thumb_meta_parse(t, 200, 240, &m2) == 0 && m2.digest == m.digest && m2.bottom.x == 20 &&
          m2.bottom.w == 160 && m2.top.h == 120);
    CHECK(qol_thumb_meta_parse(t, 200, 239, &m2) != 0);                 /* bottom out of the image */
    CHECK(qol_thumb_meta_parse("v2 fnv1a64=0123456789abcdef top=0,0,1,1 bottom=0,0,0,0", 10, 10, &m2) != 0);
    CHECK(qol_thumb_meta_parse("v1 fnv1a64=0123456789abcdeg top=0,0,1,1 bottom=0,0,0,0", 10, 10, &m2) != 0);
    CHECK(qol_thumb_meta_parse("v1 fnv1a64=0123456789abcdef top=0,0,0,0 bottom=0,0,0,0", 10, 10, &m2) != 0);
    CHECK(qol_thumb_meta_parse("v1 fnv1a64=0123456789abcdef top=0,0,4,4 bottom=0,0,0,0", 10, 10, &m2) == 0 &&
          m2.bottom.w == 0);
    CHECK(qol_thumb_meta_parse("v1 fnv1a64=0123456789abcdef top=-1,0,4,4 bottom=0,0,0,0", 10, 10, &m2) != 0);

    /* PNG round trip, zlib and stored, odd size */
    int w = 37, h = 23;
    uint8_t *img = malloc((size_t)w * h * 3);
    for (int i = 0; i < w * h * 3; i++) img[i] = (uint8_t)(i * 7 + (i / 3) % 5);
    uint8_t *pz = NULL, *ps = NULL, *back = NULL;
    size_t nz = 0, ns = 0;
    CHECK(qol_png_encode(img, w, h, QOL_THUMB_KEY, t, &ZC, &pz, &nz) == 0);
    CHECK(qol_png_encode(img, w, h, QOL_THUMB_KEY, t, &SC, &ps, &ns) == 0);
    CHECK(nz > 0 && ns > 0 && nz < ns);
    const QolCodec *codecs[2] = {&ZC, &SC};
    const uint8_t *pngs[2] = {pz, ps};
    size_t ns2[2] = {nz, ns};
    for (int c = 0; c < 2; c++) {
        int bw = 0, bh = 0;
        char bt[QOL_PNG_TEXT_MAX + 1];
        CHECK(qol_png_decode(pngs[c], ns2[c], codecs[c], QOL_THUMB_KEY, &back, &bw, &bh, bt, sizeof bt) == QOL_PNG_OK);
        CHECK(bw == w && bh == h && back && !memcmp(back, img, (size_t)w * h * 3) && !strcmp(bt, t));
        free(back);
        back = NULL;
    }
    /* a stored PNG decodes with the zlib reader too (any zlib reads stored blocks) */
    CHECK(decode_rc(ps, ns, &ZC) == QOL_PNG_OK);
    /* zlib-compressed data cannot be read without zlib */
    CHECK(decode_rc(pz, nz, &SC) == QOL_PNG_EDATA);

    /* decoder guards */
    uint8_t *b;
    long o;
    CHECK(decode_rc(pz, QOL_PNG_MAX_BYTES + 1, &ZC) == QOL_PNG_ESIZE);
    CHECK(decode_rc(pz, 10, &ZC) == QOL_PNG_ESIG || decode_rc(pz, 10, &ZC) == QOL_PNG_ECHUNK);
    b = dup_png(pz, nz); b[1] = 'Q'; CHECK(decode_rc(b, nz, &ZC) == QOL_PNG_ESIG); free(b);
    b = dup_png(pz, nz); o = find_chunk(b, nz, "IHDR"); b[o + 8 + 4] ^= 1; CHECK(decode_rc(b, nz, &ZC) == QOL_PNG_ECRC); free(b);
    b = dup_png(pz, nz); o = find_chunk(b, nz, "IHDR"); b[o + 8 + 9] = 6; fix_crc(b, o); CHECK(decode_rc(b, nz, &ZC) == QOL_PNG_EHDR); free(b);
    b = dup_png(pz, nz); o = find_chunk(b, nz, "IHDR"); b[o + 8 + 8] = 16; fix_crc(b, o); CHECK(decode_rc(b, nz, &ZC) == QOL_PNG_EHDR); free(b);
    b = dup_png(pz, nz); o = find_chunk(b, nz, "IHDR"); b[o + 8 + 12] = 1; fix_crc(b, o); CHECK(decode_rc(b, nz, &ZC) == QOL_PNG_EHDR); free(b);
    b = dup_png(pz, nz); o = find_chunk(b, nz, "IHDR"); put_be32(b + o + 8, 513); fix_crc(b, o); CHECK(decode_rc(b, nz, &ZC) == QOL_PNG_EHDR); free(b);
    b = dup_png(pz, nz); o = find_chunk(b, nz, "IHDR"); put_be32(b + o + 8, 0); fix_crc(b, o); CHECK(decode_rc(b, nz, &ZC) == QOL_PNG_EHDR); free(b);
    b = dup_png(pz, nz); o = find_chunk(b, nz, "IHDR"); put_be32(b + o, 14); CHECK(decode_rc(b, nz, &ZC) != QOL_PNG_OK); free(b);
    /* IHDR not first: rename it (CRC fixed) */
    b = dup_png(pz, nz); o = find_chunk(b, nz, "IHDR"); memcpy(b + o + 4, "IHDX", 4); fix_crc(b, o); CHECK(decode_rc(b, nz, &ZC) == QOL_PNG_EHDR); free(b);
    /* a chunk running past the file */
    b = dup_png(pz, nz); o = find_chunk(b, nz, "IDAT"); put_be32(b + o, 0x7fffff00u); CHECK(decode_rc(b, nz, &ZC) == QOL_PNG_ECHUNK); free(b);
    /* bytes after IEND */
    b = dup_png(pz, nz); b[nz] = 0; CHECK(decode_rc(b, nz + 1, &ZC) == QOL_PNG_ECHUNK); free(b);
    /* no IEND */
    CHECK(decode_rc(pz, nz - 12, &ZC) == QOL_PNG_ECHUNK);
    /* height + 1: the image data is one row short */
    b = dup_png(pz, nz); o = find_chunk(b, nz, "IHDR"); put_be32(b + o + 12, (uint32_t)h + 1); fix_crc(b, o); CHECK(decode_rc(b, nz, &ZC) == QOL_PNG_EDATA); free(b);
    /* stored: filter byte 5 in row 0, Adler-32, LEN/NLEN, BTYPE, zlib header */
    o = find_chunk(ps, ns, "IDAT");
    long d0 = o + 8;   /* zlib header (2), then the first stored block header (5), then row 0's filter byte */
    {   /* filter byte 5 with the Adler-32 recomputed, so only the filter check can catch it */
        uint32_t raw = (uint32_t)h * (1u + 3u * (uint32_t)w);
        b = dup_png(ps, ns);
        b[d0 + 7] = 5;
        put_be32(b + d0 + 7 + raw, (uint32_t)adler32(1, b + d0 + 7, raw));
        fix_crc(b, o);
        CHECK(decode_rc(b, ns, &SC) == QOL_PNG_EFILTER);
        CHECK(decode_rc(b, ns, &ZC) == QOL_PNG_EFILTER);
        free(b);
    }
    b = dup_png(ps, ns); b[d0 + 7] = 5; fix_crc(b, o); CHECK(decode_rc(b, ns, &SC) == QOL_PNG_EDATA); free(b);   /* Adler stale */
    b = dup_png(ps, ns); b[d0 + be32(ps + o) - 1] ^= 0x5a; fix_crc(b, o); CHECK(decode_rc(b, ns, &SC) == QOL_PNG_EDATA); free(b);
    b = dup_png(ps, ns); b[d0 + 5] ^= 0xff; fix_crc(b, o); CHECK(decode_rc(b, ns, &SC) == QOL_PNG_EDATA); free(b);
    b = dup_png(ps, ns); b[d0 + 2] = (uint8_t)((b[d0 + 2] & 1) | 2); fix_crc(b, o); CHECK(decode_rc(b, ns, &SC) == QOL_PNG_EDATA); free(b);
    b = dup_png(ps, ns); b[d0 + 1] ^= 0x01; fix_crc(b, o); CHECK(decode_rc(b, ns, &SC) == QOL_PNG_EDATA); free(b);
    /* text: a second albw-thumb tEXt, and one longer than the limit */
    {
        long to = find_chunk(pz, nz, "tEXt");
        uint32_t tl = be32(pz + to);
        size_t chunk = 12 + tl;
        b = malloc(nz + chunk);
        memcpy(b, pz, (size_t)to + chunk);
        memcpy(b + to + chunk, pz + to, chunk);
        memcpy(b + to + 2 * chunk, pz + to + chunk, nz - (size_t)to - chunk);
        CHECK(decode_rc(b, nz + chunk, &ZC) == QOL_PNG_ETEXT);
        free(b);
        /* the writer takes a tEXt up to the reader's limit, key + NUL + value = 256 bytes, and no more */
        char edge[QOL_PNG_TEXT_MAX - sizeof QOL_THUMB_KEY + 1];   /* 245 characters + NUL */
        memset(edge, 'y', sizeof edge - 1);
        edge[sizeof edge - 1] = 0;
        uint8_t *pb = NULL;
        size_t nb = 0;
        CHECK(qol_png_encode(img, w, h, QOL_THUMB_KEY, edge, &ZC, &pb, &nb) == 0);
        CHECK(pb && be32(pb + find_chunk(pb, nb, "tEXt")) == QOL_PNG_TEXT_MAX);
        CHECK(decode_rc(pb, nb, &ZC) == QOL_PNG_OK);
        free(pb);
        pb = NULL;
        char big[sizeof edge + 1];   /* one byte more */
        memset(big, 'x', sizeof big - 1);
        big[sizeof big - 1] = 0;
        CHECK(qol_png_encode(img, w, h, QOL_THUMB_KEY, big, &ZC, &pb, &nb) != 0 && !pb);
        /* the reader refuses such a chunk (written by hand): pz's tEXt replaced by a 257-byte one */
        size_t over = QOL_PNG_TEXT_MAX + 1, nn = nz - chunk + 12 + over;
        b = malloc(nn);
        memcpy(b, pz, (size_t)to);
        put_be32(b + to, (uint32_t)over);
        memcpy(b + to + 4, "tEXt", 4);
        memcpy(b + to + 8, QOL_THUMB_KEY, sizeof QOL_THUMB_KEY);   /* key and its NUL */
        memset(b + to + 8 + sizeof QOL_THUMB_KEY, 'x', over - sizeof QOL_THUMB_KEY);
        fix_crc(b, to);
        memcpy(b + to + 12 + over, pz + to + chunk, nz - (size_t)to - chunk);
        CHECK(decode_rc(b, nn, &ZC) == QOL_PNG_ETEXT);
        free(b);
    }
    /* a filtered row (every filter type the writer picks) decodes back: a gradient + noise image */
    {
        int gw = 200, gh = 240;
        uint8_t *g = malloc((size_t)gw * gh * 3);
        for (int y = 0; y < gh; y++)
            for (int x = 0; x < gw; x++)
                for (int k2 = 0; k2 < 3; k2++)
                    g[((size_t)y * gw + x) * 3 + k2] = (uint8_t)(y < 120 ? x + y * k2 : (x * 37 + y * 11 + k2 * 5) & 0xff);
        uint8_t *pg = NULL, *gb = NULL;
        size_t ng = 0;
        int bw, bh;
        char bt[8];
        CHECK(qol_png_encode(g, gw, gh, NULL, NULL, &ZC, &pg, &ng) == 0);
        CHECK(qol_png_decode(pg, ng, &ZC, QOL_THUMB_KEY, &gb, &bw, &bh, bt, sizeof bt) == QOL_PNG_OK && !bt[0]);
        CHECK(gb && bw == gw && bh == gh && !memcmp(gb, g, (size_t)gw * gh * 3));
        free(pg); free(gb); free(g);
    }
    free(img); free(pz); free(ps); free(dst);
}

static void test_cursor(void) {
    QolCursor c;
    qol_cursor_init(&c);
    CHECK(c.hidden == 0);
    /* already visible: force_show and mouse events are no-ops (no redundant SDL calls) */
    CHECK(qol_cursor_force_show(&c) == 0 && c.hidden == 0);
    CHECK(qol_cursor_on_mouse_motion(&c, 20.0f, 0.0f, 0) == 0 && c.hidden == 0);
    CHECK(qol_cursor_on_mouse_button(&c, 0) == 0 && c.hidden == 0);

    /* mild stick drift below deadzone must not hide the cursor */
    CHECK(qol_cursor_on_pad_axis(&c, 0, 0) == 0 && c.hidden == 0);
    CHECK(qol_cursor_on_pad_axis(&c, QOL_CURSOR_AXIS_DEADZONE - 1, 0) == 0 && c.hidden == 0);
    CHECK(qol_cursor_on_pad_axis(&c, -(QOL_CURSOR_AXIS_DEADZONE - 1), 0) == 0 && c.hidden == 0);

    /* gamepad button hides once; repeated presses do not re-trigger */
    CHECK(qol_cursor_on_pad_button(&c, 0) == 1 && c.hidden == 1);
    CHECK(qol_cursor_on_pad_button(&c, 0) == 0 && c.hidden == 1);
    CHECK(qol_cursor_on_pad_axis(&c, 20000, 0) == 0 && c.hidden == 1);

    /* synthetic zero-delta, NaN/Inf, and sub-threshold jitter do not unhide */
    CHECK(qol_cursor_on_mouse_motion(&c, 0.0f, 0.0f, 0) == 0 && c.hidden == 1);
    CHECK(qol_cursor_on_mouse_motion(&c, NAN, 10.0f, 0) == 0 && c.hidden == 1);
    CHECK(qol_cursor_on_mouse_motion(&c, INFINITY, 0.0f, 0) == 0 && c.hidden == 1);
    CHECK(qol_cursor_on_mouse_motion(&c, 1.0f, 0.0f, 0) == 0 && c.hidden == 1);
    CHECK(qol_cursor_on_mouse_motion(&c, -1.0f, 0.0f, 0) == 0 && c.hidden == 1);
    CHECK(qol_cursor_on_mouse_motion(&c, 2.0f, 1.0f, 0) == 0 && c.hidden == 1);

    /* touch-synthesized mouse events never unhide the cursor */
    CHECK(qol_cursor_on_mouse_motion(&c, 100.0f, 100.0f, 1) == 0 && c.hidden == 1);
    CHECK(qol_cursor_on_mouse_button(&c, 1) == 0 && c.hidden == 1);

    /* controller input resets sub-threshold mouse displacement accumulator */
    CHECK(qol_cursor_on_pad_button(&c, 0) == 0 && c.hidden == 1);
    CHECK(qol_cursor_on_mouse_motion(&c, 2.0f, 0.0f, 0) == 0 && c.hidden == 1);   /* 4 < 16 */
    CHECK(qol_cursor_on_mouse_motion(&c, 2.0f, 0.0f, 0) == 1 && c.hidden == 0);   /* 16 >= 16 -> show */
    CHECK(qol_cursor_on_mouse_motion(&c, 10.0f, 0.0f, 0) == 0 && c.hidden == 0);  /* already visible */

    /* axis beyond deadzone hides (positive and negative, including INT16_MIN) */
    CHECK(qol_cursor_on_pad_axis(&c, QOL_CURSOR_AXIS_DEADZONE, 0) == 1 && c.hidden == 1);
    CHECK(qol_cursor_on_mouse_button(&c, 0) == 1 && c.hidden == 0);               /* click/wheel unhides immediately */
    CHECK(qol_cursor_on_pad_axis(&c, -32768, 0) == 1 && c.hidden == 1);
    CHECK(qol_cursor_on_mouse_motion(&c, -3.0f, -3.0f, 0) == 1 && c.hidden == 0); /* 18 >= 16 -> show */

    /* suppressed state (layout editor, active drag, unfocused) prevents hiding and forces visible */
    CHECK(qol_cursor_on_pad_button(&c, 1) == 0 && c.hidden == 0);
    CHECK(qol_cursor_on_pad_axis(&c, 32767, 1) == 0 && c.hidden == 0);
    CHECK(qol_cursor_on_pad_button(&c, 0) == 1 && c.hidden == 1);
    CHECK(qol_cursor_force_show(&c) == 1 && c.hidden == 0);
    CHECK(qol_cursor_on_pad_button(&c, 0) == 1 && c.hidden == 1);
    CHECK(qol_cursor_on_pad_button(&c, 1) == 1 && c.hidden == 0);
    CHECK(qol_cursor_on_pad_axis(&c, -QOL_CURSOR_AXIS_DEADZONE, 0) == 1 && c.hidden == 1);
    CHECK(qol_cursor_on_pad_axis(&c, 1000, 1) == 1 && c.hidden == 0);
}

int main(void) {
    test_buttons();
    test_review_fixes();
    test_record_replay_roundtrip();
    test_record_menu_warning();
    test_replay_route_words();
    test_mark_divergence();
    test_cvd();
    test_search();
    test_toggle();
    test_walk_volume();
    test_led();
    test_report();
    test_files();
    test_thumbs();
    test_cursor();
    printf("qol: %d checks, %d failed (%d-bit)\n", g_checks, g_fail, (int)(sizeof(void *) * 8));
    return g_fail != 0;
}
