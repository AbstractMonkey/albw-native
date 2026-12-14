/* Tests of the update flow (docs/specs/SPEC-update-flow.md): the every-launch check with its back-off,
 * the per-version dismissal (Skip this version / Remind me later) in update.prefs, the 12 s title toast,
 * the menu actions that write the dismissal, the AppImage asset in the release JSON and the Linux install
 * request. No SDL, no network: files are written by hand, the clock is injected.
 *
 *   cc -m32 -std=gnu11 -Wall -Wextra -Werror -O1 native/platform/test/update_flow_test.c -o /tmp/uf32 && /tmp/uf32
 *   cc -m64 -std=gnu11 -Wall -Wextra -Werror -O1 native/platform/test/update_flow_test.c -o /tmp/uf64 && /tmp/uf64
 */
#define UPDATE_UI_NO_SDL 1
#include "../update_ui.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int g_fail, g_pass;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_STR(a, b) do { const char *a_ = (a), *b_ = (b); if (!strcmp(a_, b_)) g_pass++; else { g_fail++; \
    fprintf(stderr, "FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, a_, b_); } } while (0)

static char g_dir[256];
static long long g_now = 1765000000LL;
static long long fake_now(void) { return g_now; }
static int mock_open(const char *url) { (void)url; return 1; }

static void write_file(const char *name, const char *text) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", g_dir, name);
    FILE *f = fopen(p, "wb");
    if (!f) { perror(p); exit(2); }
    fputs(text, f);
    fclose(f);
}
static int read_file(const char *name, char *buf, size_t n) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", g_dir, name);
    FILE *f = fopen(p, "rb");
    if (!f) { buf[0] = 0; return -1; }
    size_t k = fread(buf, 1, n - 1, f);
    fclose(f);
    buf[k] = 0;
    return (int)k;
}
static void remove_file(const char *name) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", g_dir, name);
    unlink(p);
}
static void force_poll(void) { g_upd.last_poll = 0; g_upd.last_read = 0; }
static void fresh(const char *ver) {   /* a new game process */
    update_ui_set_url_opener(mock_open);
    update_ui_set_clock(fake_now);
    update_ui_init(g_dir, ver);
    update_ui_set_enabled(1);
    force_poll();
    update_ui_poll();
}

/* ---- the check: every launch, a 60 s floor, a back-off after errors */
static void test_due_every_launch(void) {
    AlbwUpdCache c;
    albw_upd_cache_clear(&c);
    const long long t = 2000000;
    CHECK(albw_upd_due(&c, t, "0.5.0"));                                   /* never asked */
    c.last_check_epoch = t;
    snprintf(c.checked_ver, sizeof c.checked_ver, "0.5.0");
    CHECK(!albw_upd_due(&c, t + 10, "0.5.0"));                             /* a launch loop: the 60 s floor */
    CHECK(!albw_upd_due(&c, t + ALBW_UPD_MIN_INTERVAL - 1, "0.5.0"));
    CHECK(albw_upd_due(&c, t + ALBW_UPD_MIN_INTERVAL, "0.5.0"));           /* the next launch a minute later */
    CHECK(albw_upd_due(&c, t + 3600, "0.5.0"));                            /* an hour later: no daily cooldown */
    CHECK(albw_upd_due(&c, t + 5, "0.5.1"));                               /* another version asks at once */
    CHECK(albw_upd_due(&c, t - 3600, "0.5.0"));                            /* the clock went back */
    /* back-off after an error answer */
    c.retry_after_epoch = t + 3600;
    CHECK(!albw_upd_due(&c, t + 120, "0.5.0"));
    CHECK(!albw_upd_due(&c, t + 3599, "0.5.0"));
    CHECK(albw_upd_due(&c, t + 3600, "0.5.0"));
    CHECK(albw_upd_due(&c, t + 120, "0.5.1"));                             /* a new version ignores it */
    /* a back-off further away than the longest one (a broken clock) is ignored */
    c.retry_after_epoch = t + 120 + ALBW_UPD_BACKOFF_RATE + 1;
    CHECK(albw_upd_due(&c, t + 120, "0.5.0"));
}

static void test_apply_backoff(void) {
    AlbwUpdCache c;
    albw_upd_cache_clear(&c);
    const long long t = 3000000;
    /* rate limit / abuse: an hour */
    CHECK(albw_upd_apply_response(&c, 403, "", "{}", 2, t, "0.5.0") == 1);
    CHECK(c.retry_after_epoch == t + ALBW_UPD_BACKOFF_RATE && c.last_check_epoch == t);
    CHECK(albw_upd_apply_response(&c, 429, "", NULL, 0, t + 5, "0.5.0") == 1);
    CHECK(c.retry_after_epoch == t + 5 + ALBW_UPD_BACKOFF_RATE);
    /* server errors: ten minutes */
    CHECK(albw_upd_apply_response(&c, 503, "", NULL, 0, t + 10, "0.5.0") == 1);
    CHECK(c.retry_after_epoch == t + 10 + ALBW_UPD_BACKOFF_ERR);
    CHECK(albw_upd_apply_response(&c, 404, "", NULL, 0, t + 11, "0.5.0") == 1);
    CHECK(c.retry_after_epoch == t + 11 + ALBW_UPD_BACKOFF_ERR);
    /* 304 and 200 clear it */
    CHECK(albw_upd_apply_response(&c, 304, "", NULL, 0, t + 20, "0.5.0") == 1);
    CHECK(c.retry_after_epoch == 0);
    c.retry_after_epoch = 99;
    const char *rel = "{\"tag_name\":\"v0.6.0\"}";
    CHECK(albw_upd_apply_response(&c, 200, "\"e\"", rel, strlen(rel), t + 30, "0.5.0") == 1);
    CHECK(c.retry_after_epoch == 0);
    /* no answer: the cache is left alone */
    c.retry_after_epoch = 7;
    CHECK(albw_upd_apply_response(&c, 0, NULL, NULL, 0, t + 40, "0.5.0") == 0 && c.retry_after_epoch == 7);
    /* the key round-trips; a junk value is dropped */
    AlbwUpdCache r;
    char text[ALBW_UPD_CACHE_MAX];
    c.retry_after_epoch = 3003600;
    int len = albw_upd_cache_format(&c, text, sizeof text);
    CHECK(len > 0 && strstr(text, "retry_after_epoch=3003600\n"));
    CHECK(albw_upd_cache_parse(text, (size_t)len, &r) > 0 && r.retry_after_epoch == 3003600);
    const char *bad = "retry_after_epoch=12a\nlatest_ver=v0.6.0\n";
    CHECK(albw_upd_cache_parse(bad, strlen(bad), &r) == 1 && r.retry_after_epoch == 0);
    c.retry_after_epoch = 0;
    len = albw_upd_cache_format(&c, text, sizeof text);
    CHECK(len > 0 && !strstr(text, "retry_after_epoch"));
}

/* ---- update.prefs and the notice state */
static void test_prefs(void) {
    AlbwUpdPrefs p, q;
    const char *t = "# albw\nskip_ver=v0.6.0\r\nlater_ver=v0.6.1\nlater_until=1765086400\nunknown=1\n";
    CHECK(albw_upd_prefs_parse(t, strlen(t), &p) == 3);
    CHECK_STR(p.skip_ver, "v0.6.0");
    CHECK_STR(p.later_ver, "v0.6.1");
    CHECK(p.later_until == 1765086400LL);
    char out[ALBW_UPD_PREFS_MAX];
    int len = albw_upd_prefs_format(&p, out, sizeof out);
    CHECK(len > 0 && albw_upd_prefs_parse(out, (size_t)len, &q) == 3);
    CHECK(!strcmp(q.skip_ver, p.skip_ver) && !strcmp(q.later_ver, p.later_ver) && q.later_until == p.later_until);
    /* junk values are dropped one by one */
    const char *junk = "skip_ver=latest; rm -rf /\nlater_ver=\x01\nlater_until=-5\n";
    CHECK(albw_upd_prefs_parse(junk, strlen(junk), &p) == 0 && !p.skip_ver[0] && !p.later_ver[0] && !p.later_until);
    /* an oversized file is refused as a whole */
    char *big = malloc(ALBW_UPD_PREFS_MAX + 50);
    memset(big, '#', ALBW_UPD_PREFS_MAX + 50);
    memcpy(big, "skip_ver=v1.0.0\n", 16);
    CHECK(albw_upd_prefs_parse(big, ALBW_UPD_PREFS_MAX + 50, &p) == -1 && !p.skip_ver[0]);
    free(big);
    albw_upd_prefs_clear(&p);
    len = albw_upd_prefs_format(&p, out, sizeof out);
    CHECK(len > 0 && !strstr(out, "skip_ver") && !strstr(out, "later_"));
    CHECK(albw_upd_prefs_format(&q, out, 10) == -1);
}

static void test_notice_state(void) {
    AlbwUpdPrefs p;
    const long long t = 1765000000LL;
    albw_upd_prefs_clear(&p);
    CHECK(albw_upd_notice_state("v0.6.0", "0.5.0", &p, t) == ALBW_UPD_NOTICE_SHOW);
    CHECK(albw_upd_notice_state("v0.5.0", "0.5.0", &p, t) == ALBW_UPD_NOTICE_NONE);     /* same version */
    CHECK(albw_upd_notice_state("v0.4.1", "0.5.0", &p, t) == ALBW_UPD_NOTICE_NONE);     /* older */
    CHECK(albw_upd_notice_state("v0.6.0", "", &p, t) == ALBW_UPD_NOTICE_NONE);          /* dev build */
    CHECK(albw_upd_notice_state("", "0.5.0", &p, t) == ALBW_UPD_NOTICE_NONE);
    CHECK(albw_upd_notice_state(NULL, "0.5.0", NULL, t) == ALBW_UPD_NOTICE_NONE);
    CHECK(albw_upd_notice_state("v0.6.0", "0.5.0", NULL, t) == ALBW_UPD_NOTICE_SHOW);
    /* skip this version: hidden for it, back for a newer one */
    snprintf(p.skip_ver, sizeof p.skip_ver, "v0.6.0");
    CHECK(albw_upd_notice_state("v0.6.0", "0.5.0", &p, t) == ALBW_UPD_NOTICE_SKIPPED);
    CHECK(albw_upd_notice_state("0.6.0", "0.5.0", &p, t) == ALBW_UPD_NOTICE_SKIPPED);   /* with or without v */
    CHECK(albw_upd_notice_state("v0.6.1", "0.5.0", &p, t) == ALBW_UPD_NOTICE_SHOW);
    CHECK(albw_upd_notice_state("v0.5.0", "0.5.0", &p, t) == ALBW_UPD_NOTICE_NONE);
    /* remind me later: hidden for that version until later_until */
    albw_upd_prefs_clear(&p);
    snprintf(p.later_ver, sizeof p.later_ver, "v0.6.0");
    p.later_until = t + ALBW_UPD_LATER_SECONDS;
    CHECK(albw_upd_notice_state("v0.6.0", "0.5.0", &p, t) == ALBW_UPD_NOTICE_LATER);
    CHECK(albw_upd_notice_state("v0.6.0", "0.5.0", &p, t + ALBW_UPD_LATER_SECONDS - 1) == ALBW_UPD_NOTICE_LATER);
    CHECK(albw_upd_notice_state("v0.6.0", "0.5.0", &p, t + ALBW_UPD_LATER_SECONDS) == ALBW_UPD_NOTICE_SHOW);
    CHECK(albw_upd_notice_state("v0.6.1", "0.5.0", &p, t) == ALBW_UPD_NOTICE_SHOW);     /* newer: at once */
    /* a later_until further away than the snooze (a broken clock) is ignored */
    p.later_until = t + ALBW_UPD_LATER_SECONDS + 1;
    CHECK(albw_upd_notice_state("v0.6.0", "0.5.0", &p, t) == ALBW_UPD_NOTICE_SHOW);
    /* skip wins over later */
    p.later_until = t + 100;
    snprintf(p.skip_ver, sizeof p.skip_ver, "v0.6.0");
    CHECK(albw_upd_notice_state("v0.6.0", "0.5.0", &p, t) == ALBW_UPD_NOTICE_SKIPPED);
}

/* ---- the game side: toast timing, menu actions, persisted dismissal */
static void test_toast_and_dismiss(void) {
    char s[160], buf[512];
    unsetenv("ALBW_NO_UPDATE_CHECK");
    unsetenv(ALBW_UPD_STATUS_ENV);
    remove_file("update.prefs");
    write_file("update.cache", "last_check_epoch=1765000000\nlatest_ver=v0.6.0\n"
                               "release_url=https://github.com/spacestate1/albw-native/releases/tag/v0.6.0\nchecked_ver=0.5.0\n");
    g_now = 1765000000LL;
    fresh("0.5.0");
    CHECK(update_ui_notice_state() == ALBW_UPD_NOTICE_SHOW);
    /* shown for 720 drawn frames (12 s at the game's 60 Hz), then gone for this launch. Frames, not
       seconds: a slow boot or a loading stall (the clock jumping while nothing is drawn) does not use
       it up before the player sees the title (found by the headless run under llvmpipe) */
    CHECK(update_ui_banner_text(s, sizeof s) == 1);
    CHECK_STR(s, "Update v0.6.0 is out - open the menu (Esc / L3) > Support");
    g_now += 3600;   /* a long stall after the first frame */
    {
        int shown = 1;
        for (int f = 2; f <= 720; f++) shown &= update_ui_banner_text(s, sizeof s) == 1;
        CHECK(shown);
    }
    CHECK(update_ui_banner_text(s, sizeof s) == 0 && !s[0]);
    g_now += 3600;
    CHECK(update_ui_banner_text(s, sizeof s) == 0);
    /* the status row still names it (the menu ignores the dismissal) */
    update_ui_status_text(s, sizeof s);
    CHECK_STR(s, "v0.6.0 available (Enter: release notes)");
    /* the next launch shows it again */
    fresh("0.5.0");
    CHECK(update_ui_banner_text(s, sizeof s) == 1);
    /* opening the menu ends it for this launch */
    update_ui_toast_end();
    CHECK(update_ui_banner_text(s, sizeof s) == 0);
    /* a newer release arriving mid-session gets a toast of its own */
    write_file("update.cache", "last_check_epoch=1765000100\nlatest_ver=v0.6.1\nchecked_ver=0.5.0\n");
    force_poll();
    CHECK(update_ui_poll() == 1);
    CHECK(update_ui_banner_text(s, sizeof s) == 1);
    CHECK_STR(s, "Update v0.6.1 is out - open the menu (Esc / L3) > Support");

    /* Remind me later: hidden for 24 h for this version, persisted across launches */
    CHECK(update_ui_later() == 0);
    CHECK(update_ui_notice_state() == ALBW_UPD_NOTICE_LATER);
    CHECK(update_ui_banner_text(s, sizeof s) == 0);
    CHECK(read_file("update.prefs", buf, sizeof buf) > 0 && strstr(buf, "later_ver=v0.6.1\n"));
    fresh("0.5.0");
    CHECK(update_ui_notice_state() == ALBW_UPD_NOTICE_LATER && update_ui_banner_text(s, sizeof s) == 0);
    g_now += ALBW_UPD_LATER_SECONDS;
    fresh("0.5.0");
    CHECK(update_ui_notice_state() == ALBW_UPD_NOTICE_SHOW && update_ui_banner_text(s, sizeof s) == 1);

    /* Skip this version: hidden for good for it, persisted; Undo clears it */
    CHECK(update_ui_skip(1) == 0);
    CHECK(update_ui_notice_state() == ALBW_UPD_NOTICE_SKIPPED && update_ui_banner_text(s, sizeof s) == 0);
    CHECK(read_file("update.prefs", buf, sizeof buf) > 0 && strstr(buf, "skip_ver=v0.6.1\n"));
    fresh("0.5.0");
    CHECK(update_ui_notice_state() == ALBW_UPD_NOTICE_SKIPPED && update_ui_banner_text(s, sizeof s) == 0);
    CHECK(update_ui_available(NULL, 0) == 1);   /* still offered in the menu */
    CHECK(update_ui_skip(0) == 0);
    CHECK(update_ui_notice_state() == ALBW_UPD_NOTICE_SHOW);
    CHECK(update_ui_skip(1) == 0);
    /* a newer release brings the notice back */
    write_file("update.cache", "last_check_epoch=1765100000\nlatest_ver=v0.6.2\nchecked_ver=0.5.0\n");
    fresh("0.5.0");
    CHECK(update_ui_notice_state() == ALBW_UPD_NOTICE_SHOW && update_ui_banner_text(s, sizeof s) == 1);
    /* nothing to dismiss: refused, nothing written */
    write_file("update.cache", "last_check_epoch=1765100000\nlatest_ver=v0.5.0\nchecked_ver=0.5.0\n");
    fresh("0.5.0");
    CHECK(update_ui_notice_state() == ALBW_UPD_NOTICE_NONE);
    CHECK(update_ui_later() == -1 && update_ui_skip(1) == -1);
    /* turned off: no toast */
    write_file("update.cache", "latest_ver=v0.7.0\n");
    fresh("0.5.0");
    update_ui_set_enabled(0);
    CHECK(update_ui_banner_text(s, sizeof s) == 0);
    setenv("ALBW_NO_UPDATE_CHECK", "1", 1);
    fresh("0.5.0");
    CHECK(update_ui_banner_text(s, sizeof s) == 0 && update_ui_notice_state() == ALBW_UPD_NOTICE_NONE);
    unsetenv("ALBW_NO_UPDATE_CHECK");
}

/* ---- "is a toast due?" without using one up: the game holds the toast (and its 720 frames) until the top
   screen shows a picture, and samples the screen only while one is due (the headless run: the frames
   otherwise ran out over the black boot, before the title) */
static void test_banner_due(void) {
    char s[160];
    unsetenv("ALBW_NO_UPDATE_CHECK");
    unsetenv(ALBW_UPD_STATUS_ENV);
    remove_file("update.prefs");
    write_file("update.cache", "last_check_epoch=1765000000\nlatest_ver=v0.6.0\nchecked_ver=0.5.0\n");
    g_now = 1765000000LL;
    fresh("0.5.0");
    {
        int due = 1;
        for (int k = 0; k < 5000; k++) due &= update_ui_banner_due() == 1;   /* asking uses nothing up */
        CHECK(due);
    }
    {
        int shown = 1;
        for (int f = 1; f <= ALBW_UPD_TOAST_FRAMES; f++) shown &= update_ui_banner_text(s, sizeof s) == 1 && update_ui_banner_due() == (f < ALBW_UPD_TOAST_FRAMES);
        CHECK(shown);
    }
    CHECK(update_ui_banner_due() == 0 && update_ui_banner_text(s, sizeof s) == 0);
    /* the menu opened while it showed: over for this launch */
    fresh("0.5.0");
    CHECK(update_ui_banner_text(s, sizeof s) == 1);
    update_ui_toast_end();
    CHECK(update_ui_banner_due() == 0);
    /* the menu opened before it ever showed (the black boot): still due */
    fresh("0.5.0");
    update_ui_toast_end();
    CHECK(update_ui_banner_due() == 1);
    /* a newer release: due again */
    CHECK(update_ui_banner_text(s, sizeof s) == 1);
    update_ui_toast_end();
    write_file("update.cache", "last_check_epoch=1765000100\nlatest_ver=v0.6.1\nchecked_ver=0.5.0\n");
    force_poll();
    update_ui_poll();
    CHECK(update_ui_banner_due() == 1);
    /* dismissed or nothing newer: never due */
    CHECK(update_ui_later() == 0);
    CHECK(update_ui_banner_due() == 0);
    write_file("update.cache", "last_check_epoch=1765000100\nlatest_ver=v0.5.0\nchecked_ver=0.5.0\n");
    remove_file("update.prefs");
    fresh("0.5.0");
    CHECK(update_ui_banner_due() == 0);
    update_ui_set_enabled(0);
    write_file("update.cache", "last_check_epoch=1765000100\nlatest_ver=v0.7.0\nchecked_ver=0.5.0\n");
    force_poll();
    update_ui_poll();
    CHECK(update_ui_banner_due() == 0);
    update_ui_set_enabled(1);
}

/* ---- the prefs file is saved through a temp file of its own (review C4, R9) */
static void test_prefs_save_safety(void) {
    char buf[512], p[512], q[512];
    unsetenv("ALBW_NO_UPDATE_CHECK");
    unsetenv(ALBW_UPD_STATUS_ENV);
    remove_file("update.prefs");
    write_file("update.cache", "last_check_epoch=1765000000\nlatest_ver=v0.6.0\nchecked_ver=0.5.0\n");
    g_now = 1765000000LL;
    /* C4: a link planted at the old fixed temp name is not followed: the file it points at keeps its text */
    write_file("sentinel", "keep");
    snprintf(p, sizeof p, "%s/sentinel", g_dir);
    snprintf(q, sizeof q, "%s/update.prefs.tmp", g_dir);
    unlink(q);
    CHECK(symlink(p, q) == 0);
    fresh("0.5.0");
    CHECK(update_ui_notice_state() == ALBW_UPD_NOTICE_SHOW);
    CHECK(update_ui_later() == 0);
    CHECK(read_file("sentinel", buf, sizeof buf) == 4 && !strcmp(buf, "keep"));
    CHECK(read_file("update.prefs", buf, sizeof buf) > 0 && strstr(buf, "later_ver=v0.6.0\n"));
    unlink(q);
    remove_file("sentinel");
    /* R9: a save that fails returns -1 and leaves the choice as it was, in memory too */
    remove_file("update.prefs");
    fresh("0.5.0");
    CHECK(update_ui_notice_state() == ALBW_UPD_NOTICE_SHOW);
    snprintf(g_upd.cfg_dir, sizeof g_upd.cfg_dir, "%s/no-such-dir", g_dir);
    CHECK(update_ui_later() == -1);
    CHECK(!g_upd.prefs.later_ver[0] && g_upd.prefs.later_until == 0);
    CHECK(update_ui_skip(1) == -1);
    CHECK(!g_upd.prefs.skip_ver[0]);
    CHECK(update_ui_notice_state() == ALBW_UPD_NOTICE_SHOW);
    snprintf(g_upd.cfg_dir, sizeof g_upd.cfg_dir, "%s", g_dir);
}

/* ---- startup status (after an update or a rollback) */
static void test_startup_status(void) {
    setenv(ALBW_UPD_STATUS_ENV, "Updated to v0.6.0", 1);
    fresh("0.6.0");
    CHECK_STR(update_ui_startup_status(), "Updated to v0.6.0");
    CHECK(update_ui_startup_status_kind() == 1);
    setenv(ALBW_UPD_STATUS_ENV, "Update failed: download (network error)", 1);
    fresh("0.5.0");
    CHECK(update_ui_startup_status_kind() == 2);
    setenv(ALBW_UPD_STATUS_ENV, "Rolled back to 0.5.0", 1);
    fresh("0.5.0");
    CHECK(update_ui_startup_status_kind() == 2);
    unsetenv(ALBW_UPD_STATUS_ENV);
    fresh("0.5.0");
    CHECK(update_ui_startup_status_kind() == 0 && !update_ui_startup_status()[0]);
}

/* ---- the AppImage asset and the Linux install request */
static const char *AI_SHA = "fb0a776c949f6c80b06e99f823b696889be84917e2ecad1532396b3901f3bdf6";
static void release_json(char *out, size_t n, const char *tag, const char *ai_name, const char *ai_tag, const char *digest,
                         const char *size) {
    snprintf(out, n,
             "{\n  \"tag_name\": \"%s\",\n  \"html_url\": \"https://github.com/spacestate1/albw-native/releases/tag/%s\",\n"
             "  \"prerelease\": false, \"draft\": false,\n  \"assets\": [\n"
             "    {\"name\": \"ALBW-windows-%s-experimental.zip\", \"size\": 20914709, \"uploader\": {\"login\": \"x\"},\n"
             "     \"digest\": \"sha256:dca96f3d8f2dbc7ce91a7001a670f689a6bd0d03eac42a14767fa24f7c7eaeb2\",\n"
             "     \"browser_download_url\": \"https://github.com/spacestate1/albw-native/releases/download/%s/ALBW-windows-%s-experimental.zip\"},\n"
             "    {\"name\": \"%s\", \"size\": %s, \"digest\": \"%s\", \"uploader\": {\"html_url\": \"https://evil.example\"},\n"
             "     \"browser_download_url\": \"https://github.com/spacestate1/albw-native/releases/download/%s/%s\"}\n  ]\n}\n",
             tag, tag, tag, tag, tag, ai_name, size, digest, ai_tag, ai_name);
}

static void test_appimage_asset(void) {
    char js[4096], name[128], dig[96];
    AlbwUpdRelease rel;
    CHECK(albw_upd_appimage_asset_name_ok("ALBW-native-v0.6.0-x86_64.AppImage", "v0.6.0"));
    CHECK(!albw_upd_appimage_asset_name_ok("ALBW-native-v0.6.0-x86_64.AppImage", "v0.6.1"));
    CHECK(!albw_upd_appimage_asset_name_ok("ALBW-native-v0.6.0-x86_64.AppImage.zsync", "v0.6.0"));
    CHECK(!albw_upd_appimage_asset_name_ok("ALBW-native-v0.6.0-armeabi-v7a.apk", "v0.6.0"));
    CHECK(!albw_upd_appimage_asset_name_ok("../ALBW-native-v0.6.0-x86_64.AppImage", "v0.6.0"));
    snprintf(name, sizeof name, "ALBW-native-v0.6.0-x86_64.AppImage");
    snprintf(dig, sizeof dig, "sha256:%s", AI_SHA);
    release_json(js, sizeof js, "v0.6.0", name, "v0.6.0", dig, "17418744");
    CHECK(albw_upd_parse_github_json(js, strlen(js), &rel) == 0);
    CHECK_STR(rel.ai_url, "https://github.com/spacestate1/albw-native/releases/download/v0.6.0/ALBW-native-v0.6.0-x86_64.AppImage");
    CHECK_STR(rel.ai_sha256, AI_SHA);
    CHECK(rel.ai_size == 17418744ull);
    CHECK(rel.win_zip_size == 20914709ull);   /* the Windows asset still parses */
    /* a URL bound to another tag, a missing digest, an oversized asset: no AppImage install data */
    release_json(js, sizeof js, "v0.6.0", name, "v0.5.0", dig, "17418744");
    CHECK(albw_upd_parse_github_json(js, strlen(js), &rel) == 0 && !rel.ai_url[0]);
    release_json(js, sizeof js, "v0.6.0", name, "v0.6.0", "md5:abc", "17418744");
    CHECK(albw_upd_parse_github_json(js, strlen(js), &rel) == 0 && !rel.ai_sha256[0]);
    release_json(js, sizeof js, "v0.6.0", name, "v0.6.0", dig, "999999999999");
    CHECK(albw_upd_parse_github_json(js, strlen(js), &rel) == 0 && rel.ai_size == 0);

    /* the game: can_install on the AppImage platform needs ALBW_CAN_SELF_UPDATE and the asset for the cached tag */
    char req[512], buf[512];
    snprintf(req, sizeof req, "%s/update.req", g_dir);
    release_json(js, sizeof js, "v0.6.0", name, "v0.6.0", dig, "17418744");
    write_file("update.release.json", js);
    write_file("update.cache", "last_check_epoch=1765000000\nlatest_ver=v0.6.0\nchecked_ver=0.5.0\n");
    update_ui_set_platform(ALBW_UPD_PLAT_APPIMAGE);
    unsetenv(ALBW_UPD_CAN_INSTALL_ENV);
    fresh("0.5.0");
    CHECK(update_ui_available(NULL, 0) == 1 && update_ui_can_install() == 0);
    setenv(ALBW_UPD_CAN_INSTALL_ENV, "1", 1);
    fresh("0.5.0");
    CHECK(update_ui_can_install() == 1);
    /* the request carries the token, then the version, digest and size (AppRun builds the URL itself) */
    setenv(ALBW_UPD_REQ_TOKEN_ENV, "0123456789abcdef", 1);
    setenv(ALBW_UPD_REQ_FILE_ENV, req, 1);
    CHECK(update_ui_write_install_request() == 0);
    CHECK(read_file("update.req", buf, sizeof buf) > 0);
    char want[400];
    snprintf(want, sizeof want, "0123456789abcdef\nver=v0.6.0\nsha256=%s\nsize=17418744\n", AI_SHA);
    CHECK_STR(buf, want);
    /* the release JSON names another tag than the cache (stale body): no install */
    write_file("update.cache", "last_check_epoch=1765000000\nlatest_ver=v0.6.1\nchecked_ver=0.5.0\n");
    fresh("0.5.0");
    CHECK(update_ui_available(NULL, 0) == 1 && update_ui_can_install() == 0);
    /* no release JSON: no install */
    write_file("update.cache", "last_check_epoch=1765000000\nlatest_ver=v0.6.0\nchecked_ver=0.5.0\n");
    remove_file("update.release.json");
    fresh("0.5.0");
    CHECK(update_ui_can_install() == 0);
    /* Windows: the zip fields, and the request stays the bare token (loader.c matches the whole file) */
    update_ui_set_platform(ALBW_UPD_PLAT_WINDOWS);
    write_file("update.cache", "latest_ver=v0.6.0\nwin_zip_url=https://github.com/spacestate1/albw-native/releases/download/v0.6.0/"
                               "ALBW-windows-v0.6.0-experimental.zip\n"
                               "win_zip_sha256=dca96f3d8f2dbc7ce91a7001a670f689a6bd0d03eac42a14767fa24f7c7eaeb2\nwin_zip_size=20914709\n");
    fresh("0.5.0");
    CHECK(update_ui_can_install() == 1);
    setenv(ALBW_UPD_REQ_TOKEN_ENV, "fedcba9876543210", 1);
    setenv(ALBW_UPD_REQ_FILE_ENV, req, 1);
    CHECK(update_ui_write_install_request() == 0);
    CHECK(read_file("update.req", buf, sizeof buf) > 0);
    CHECK_STR(buf, "fedcba9876543210\n");
    /* no platform installer (source build, Android): never */
    update_ui_set_platform(ALBW_UPD_PLAT_NONE);
    fresh("0.5.0");
    CHECK(update_ui_can_install() == 0);
    unsetenv(ALBW_UPD_CAN_INSTALL_ENV);
}

int main(void) {
    snprintf(g_dir, sizeof g_dir, "/tmp/albw_upd_flow_XXXXXX");
    if (!mkdtemp(g_dir)) { perror("mkdtemp"); return 2; }
    test_due_every_launch();
    test_apply_backoff();
    test_prefs();
    test_notice_state();
    test_toast_and_dismiss();
    test_prefs_save_safety();
    test_banner_due();
    test_startup_status();
    test_appimage_asset();
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", g_dir);
    if (system(cmd)) fprintf(stderr, "cleanup of %s failed\n", g_dir);
    printf("update_flow_test (%zu-bit): %d passed, %d failed\n", sizeof(void *) * 8, g_pass, g_fail);
    return g_fail ? 1 : 0;
}
