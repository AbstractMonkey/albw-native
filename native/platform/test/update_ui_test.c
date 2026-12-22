/* Tests of the update notifier's game side and shared schema (update_ui.h / update_ui.c) and of
 * layout.cfg's update_check key. No SDL, no network: update.cache files are written by hand.
 *
 *   cc -m32 -std=gnu11 -Wall -Wextra -Werror -O1 native/platform/test/update_ui_test.c -o /tmp/upd32 && /tmp/upd32
 *   cc -m64 -std=gnu11 -Wall -Wextra -Werror -O1 native/platform/test/update_ui_test.c -o /tmp/upd64 && /tmp/upd64
 */
#define UPDATE_UI_NO_SDL 1
#include "../layout.c"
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
static void write_file(const char *name, const char *text) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", g_dir, name);
    FILE *f = fopen(p, "wb");
    if (!f) { perror(p); exit(2); }
    fputs(text, f);
    fclose(f);
}
static int cmpv(const char *a, const char *b) {
    int r = 99;
    return albw_upd_compare(a, b, &r) ? 99 : r;
}

static void test_semver(void) {
    AlbwUpdVer v;
    CHECK(cmpv("0.2.28", "0.2.29") == -1);
    CHECK(cmpv("0.2.29", "0.2.28") == 1);
    CHECK(cmpv("v0.2.28", "0.2.28") == 0);
    CHECK(cmpv("V0.2.28", "v0.2.28") == 0);
    CHECK(cmpv("0.2.9", "0.2.10") == -1);           /* numeric, not text */
    CHECK(cmpv("0.3.0", "0.2.99") == 1);
    CHECK(cmpv("1.0", "1.0.0") == 0);               /* missing parts are 0 */
    CHECK(cmpv("1.0.0.1", "1.0.0") == 1);
    CHECK(cmpv("v0.3.0-rc1", "0.3.0") == -1);       /* a pre-release is below its release */
    CHECK(cmpv("0.3.0", "v0.3.0-rc1") == 1);
    CHECK(cmpv("v0.3.0-rc1", "0.2.28") == 1);       /* but above the release before */
    CHECK(cmpv("0.3.0-rc.2", "0.3.0-rc.10") == -1); /* numeric identifiers by value */
    CHECK(cmpv("0.3.0-alpha", "0.3.0-alpha.1") == -1);
    CHECK(cmpv("0.3.0-alpha.1", "0.3.0-alpha.beta") == -1);
    CHECK(cmpv("0.3.0-beta", "0.3.0-alpha") == 1);
    CHECK(cmpv("0.3.0-1", "0.3.0-alpha") == -1);    /* numeric below alphanumeric */
    CHECK(cmpv("1.0.0+build.5", "1.0.0") == 0);     /* build metadata ignored */
    /* not versions */
    static const char *const bad[] = {"", "v", "abc", "0.2.x", "0.2.", ".1", "0..2", "1.2.3.4.5", "01.2.3",
                                      "0.2.28 ", " 0.2.28", "0.2.28\n", "0.2.28-", "0.2.28-rc..1", "0.2.28+",
                                      "1234567890.0", "0.2.28-r c", "0.2.28-\xc3\xa9", "javascript:alert(1)",
                                      "0.2.28-rc1.", "-1.0"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        int r = albw_upd_parse_ver(bad[i], &v);
        if (r != -1) fprintf(stderr, "  accepted bad version \"%s\"\n", bad[i]);
        CHECK(r == -1);
    }
    CHECK(cmpv("garbage", "0.2.28") == 99);
    CHECK(cmpv("0.2.28", "") == 99);
    char longv[80];
    memset(longv, '1', sizeof longv - 1);
    longv[sizeof longv - 1] = 0;
    CHECK(albw_upd_parse_ver(longv, &v) == -1);
    CHECK(albw_upd_parse_ver("v0.2.28", &v) == 0 && v.ncomp == 3 && v.num[2] == 28 && !v.pre[0]);
    CHECK(albw_upd_parse_ver("0.3.0-rc1", &v) == 0 && !strcmp(v.pre, "rc1"));
}

static void test_urls(void) {
    CHECK(albw_upd_release_url_ok("https://github.com/spacestate1/albw-native/releases/tag/v0.2.29"));
    CHECK(albw_upd_release_url_ok("https://github.com/spacestate1/albw-native/releases/latest"));
    CHECK(albw_upd_url_ok("https://github.com/spacestate1/albw-native/", ALBW_UPD_REPO_URL));
    static const char *const bad[] = {
        "javascript:alert(1)", "http://evil.com", "http://github.com/spacestate1/albw-native/releases/latest",
        "https://evil.com/spacestate1/albw-native/releases/", "https://github.com.evil.com/spacestate1/albw-native/releases/",
        "https://github.com/spacestate1/albw-native-evil/releases/x", "https://github.com/someone/albw-native/releases/",
        "https://github.com/spacestate1/albw-native/releases/../../../evil", "https://github.com/spacestate1/albw-native/releases/a b",
        "https://github.com/spacestate1/albw-native/releases/\"onload", "https://github.com/spacestate1/albw-native/releases/x\ny",
        "https://github.com/spacestate1/albw-native/releases/x\r", "https://github.com/spacestate1/albw-native/releases/<script>",
        "https://github.com/spacestate1/albw-native/releases/x\\y", "file:///etc/passwd", "", "HTTPS://GITHUB.COM/spacestate1/albw-native/releases/",
        "https://github.com/spacestate1/albw-native/releases/\xc3\xa9"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        int ok = albw_upd_release_url_ok(bad[i]) || albw_upd_url_ok(bad[i], ALBW_UPD_REPO_URL);
        if (ok) fprintf(stderr, "  accepted bad URL \"%s\"\n", bad[i]);
        CHECK(!ok);
    }
    CHECK(!albw_upd_release_url_ok(NULL));
    char longu[400];
    snprintf(longu, sizeof longu, "%s", ALBW_UPD_RELEASES_PREFIX);
    size_t n = strlen(longu);
    memset(longu + n, 'a', sizeof longu - n - 1);
    longu[sizeof longu - 1] = 0;
    CHECK(!albw_upd_release_url_ok(longu));
    /* the repo prefix is looser than the release prefix: the game may open the repo's pages */
    CHECK(!albw_upd_release_url_ok("https://github.com/spacestate1/albw-native/issues"));
    CHECK(albw_upd_url_ok("https://github.com/spacestate1/albw-native/issues", ALBW_UPD_REPO_URL));
}

static void test_cache(void) {
    AlbwUpdCache c;
    const char *good = "# comment\n"
                       "last_check_epoch=1764806400\r\n"
                       "etag=W/\"0123abcd\"\n"
                       "latest_ver=v0.2.29\n"
                       "release_url=https://github.com/spacestate1/albw-native/releases/tag/v0.2.29\n"
                       "checked_ver=0.2.28";   /* no final newline */
    CHECK(albw_upd_cache_parse(good, strlen(good), &c) == 5);
    CHECK(c.last_check_epoch == 1764806400LL);
    CHECK_STR(c.etag, "W/\"0123abcd\"");
    CHECK_STR(c.latest_ver, "v0.2.29");
    CHECK_STR(c.release_url, "https://github.com/spacestate1/albw-native/releases/tag/v0.2.29");
    CHECK_STR(c.checked_ver, "0.2.28");

    /* corrupt values are dropped one by one, the rest is kept */
    const char *bad = "last_check_epoch=12x\n"
                      "latest_ver=v0.2.29; rm -rf /\n"
                      "release_url=javascript:alert(1)\n"
                      "etag=\x01\x02\n"
                      "unknown_key=1\n"
                      "no equals sign\n"
                      "=empty key\n"
                      "checked_ver=0.2.27\n";
    CHECK(albw_upd_cache_parse(bad, strlen(bad), &c) == 1);
    CHECK(c.last_check_epoch == 0 && !c.latest_ver[0] && !c.release_url[0] && !c.etag[0]);
    CHECK_STR(c.checked_ver, "0.2.27");
    const char *http = "latest_ver=0.3.0\nrelease_url=http://evil.com/spacestate1/albw-native/releases/\n";
    CHECK(albw_upd_cache_parse(http, strlen(http), &c) == 1 && !c.release_url[0]);
    const char *epoch13 = "last_check_epoch=1234567890123\n";
    CHECK(albw_upd_cache_parse(epoch13, strlen(epoch13), &c) == 0 && c.last_check_epoch == 0);

    /* an oversized line is skipped, also when it holds a valid-looking key */
    char big[2048];
    int k = snprintf(big, sizeof big, "latest_ver=v9.9.9");
    memset(big + k, ' ', 600);
    k += 600;
    k += snprintf(big + k, sizeof big - (size_t)k, "\nlatest_ver=v0.2.30\n");
    CHECK(albw_upd_cache_parse(big, (size_t)k, &c) == 1);
    CHECK_STR(c.latest_ver, "v0.2.30");
    /* an oversized file is refused as a whole */
    char *huge = malloc(ALBW_UPD_CACHE_MAX + 100);
    memset(huge, '#', ALBW_UPD_CACHE_MAX + 100);
    memcpy(huge, "latest_ver=v0.2.29\n", 19);
    CHECK(albw_upd_cache_parse(huge, ALBW_UPD_CACHE_MAX + 100, &c) == -1 && !c.latest_ver[0]);
    free(huge);
    /* an embedded NUL ends a line, it does not hide the rest */
    const char nul[] = "latest_ver=v0.2.29\0junk\nchecked_ver=0.2.28\n";
    CHECK(albw_upd_cache_parse(nul, sizeof nul - 1, &c) == 2);
    CHECK(albw_upd_cache_parse("", 0, &c) == 0);

    /* format -> parse round trip; empty fields are left out */
    AlbwUpdCache w, r;
    albw_upd_cache_clear(&w);
    w.last_check_epoch = 1764806400LL;
    snprintf(w.etag, sizeof w.etag, "\"abc\"");
    snprintf(w.latest_ver, sizeof w.latest_ver, "v0.2.29");
    snprintf(w.release_url, sizeof w.release_url, "%s", ALBW_UPD_RELEASES_LATEST);
    snprintf(w.checked_ver, sizeof w.checked_ver, "0.2.28");
    char text[ALBW_UPD_CACHE_MAX];
    int len = albw_upd_cache_format(&w, text, sizeof text);
    CHECK(len > 0 && (size_t)len == strlen(text));
    CHECK(albw_upd_cache_parse(text, (size_t)len, &r) == 5);
    CHECK(r.last_check_epoch == w.last_check_epoch && !strcmp(r.etag, w.etag) && !strcmp(r.latest_ver, w.latest_ver) &&
          !strcmp(r.release_url, w.release_url) && !strcmp(r.checked_ver, w.checked_ver));
    w.etag[0] = w.latest_ver[0] = 0;
    len = albw_upd_cache_format(&w, text, sizeof text);
    CHECK(len > 0 && !strstr(text, "etag=") && !strstr(text, "latest_ver="));
    CHECK(albw_upd_cache_format(&w, text, 20) == -1);   /* too small: refused, not cut */
    char exact[256];
    len = albw_upd_cache_format(&w, exact, sizeof exact);
    CHECK(len > 0 && albw_upd_cache_format(&w, exact, (size_t)len + 1) == len && albw_upd_cache_format(&w, exact, (size_t)len) == -1);
}

static void test_due(void) {
    AlbwUpdCache c;
    albw_upd_cache_clear(&c);
    CHECK(albw_upd_due(&c, 1000000, "0.2.28"));                       /* never asked */
    c.last_check_epoch = 1000000;
    snprintf(c.checked_ver, sizeof c.checked_ver, "0.2.28");
    CHECK(!albw_upd_due(&c, 1000000 + 30, "0.2.28"));                 /* the same minute (launch loop) */
    CHECK(albw_upd_due(&c, 1000000 + 3600, "0.2.28"));                /* every launch (SPEC-update-flow 5.1) */
    CHECK(albw_upd_due(&c, 1000000 + 30, "0.2.29"));                  /* another version */
    CHECK(albw_upd_due(&c, 1000000 - 60, "0.2.28"));                  /* the clock went back */
    snprintf(c.etag, sizeof c.etag, "\"x\"");
    CHECK(albw_upd_use_etag(&c, "0.2.28") && !albw_upd_use_etag(&c, "0.2.29"));
}

static const char *RELEASE_JSON =
    "{\n  \"url\": \"https://api.github.com/repos/spacestate1/albw-native/releases/1\",\n"
    "  \"author\": {\"login\": \"spacestate1\", \"html_url\": \"https://github.com/spacestate1\", \"tag_name\": \"v99.0.0\"},\n"
    "  \"html_url\": \"https://github.com/spacestate1/albw-native/releases/tag/v0.2.29\",\n"
    "  \"id\": 123, \"tag_name\": \"v0.2.29\", \"name\": \"v0.2.29 \\\"fixes\\\" \\u00e9\",\n"
    "  \"draft\": false, \"prerelease\": false, \"created_at\": \"2026-12-01T00:00:00Z\",\n"
    "  \"assets\": [{\"browser_download_url\": \"https://github.com/x\", \"uploader\": {\"html_url\": \"https://evil.com\"}}],\n"
    "  \"body\": \"\\\"tag_name\\\": \\\"v9.9.9\\\" [x](https://evil.com) \\n more\", \"reactions\": {\"+1\": 3, \"nested\": [[[1]]]}\n}\n";

static void test_json(void) {
    char tag[64], url[300];
    int pre, draft;
    CHECK(albw_upd_json_release(RELEASE_JSON, strlen(RELEASE_JSON), tag, sizeof tag, url, sizeof url, &pre, &draft) == 0);
    CHECK_STR(tag, "v0.2.29");   /* the top-level one, not author's or the body's */
    CHECK_STR(url, "https://github.com/spacestate1/albw-native/releases/tag/v0.2.29");
    CHECK(!pre && !draft);
    const char *p1 = "{\"tag_name\":\"v0.3.0-rc1\",\"prerelease\":true,\"html_url\":\"https://github.com/spacestate1/albw-native/releases/tag/v0.3.0-rc1\"}";
    CHECK(albw_upd_json_release(p1, strlen(p1), tag, sizeof tag, url, sizeof url, &pre, &draft) == 0 && pre && !draft);
    const char *d1 = "{\"draft\":true,\"tag_name\":\"v0.3.0\"}";
    CHECK(albw_upd_json_release(d1, strlen(d1), tag, sizeof tag, url, sizeof url, &pre, &draft) == 0 && draft && !url[0]);
    const char *evil = "{\"tag_name\":\"v0.3.0\",\"html_url\":\"javascript:alert(1)\"}";
    CHECK(albw_upd_json_release(evil, strlen(evil), tag, sizeof tag, url, sizeof url, &pre, &draft) == 0 && !url[0]);
    const char *esc = "{\"tag_name\":\"v0.3.0\",\"html_url\":\"https:\\/\\/github.com\\/spacestate1\\/albw-native\\/releases\\/tag\\/v0.3.0\"}";
    CHECK(albw_upd_json_release(esc, strlen(esc), tag, sizeof tag, url, sizeof url, &pre, &draft) == 0);
    CHECK_STR(url, "https://github.com/spacestate1/albw-native/releases/tag/v0.3.0");
    /* refused: no tag, a tag that is not a version, escapes in the tag, broken or non-object JSON */
    static const char *const bad[] = {
        "", "[]", "{}", "null", "\"v0.2.29\"", "{\"name\":\"v0.2.29\"}", "{\"tag_name\":\"latest\"}",
        "{\"tag_name\":\"v0.2.29\\n\"}", "{\"tag_name\":\"v0.2\\u002e29\"}", "{\"tag_name\":\"v0.2.29\"",
        "{\"tag_name\":\"v0.2.29}", "{\"tag_name\" \"v0.2.29\"}", "{\"tag_name\":\"v0.2.29\",}", "{\"tag_name\":12}",
        "{\"a\":[1,2,{\"b\":\"}\"}],\"tag_name\":\"v1.0\""};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        int r = albw_upd_json_release(bad[i], strlen(bad[i]), tag, sizeof tag, url, sizeof url, &pre, &draft);
        if (r == 0) fprintf(stderr, "  accepted bad JSON [%zu] %s\n", i, bad[i]);
        CHECK(r == -1);
    }
    /* deep nesting is refused, not recursed into */
    char deep[400];
    int k = snprintf(deep, sizeof deep, "{\"x\":");
    for (int i = 0; i < 100; i++) deep[k++] = '[';
    for (int i = 0; i < 100; i++) deep[k++] = ']';
    k += snprintf(deep + k, sizeof deep - (size_t)k, ",\"tag_name\":\"v1.0\"}");
    CHECK(albw_upd_json_release(deep, (size_t)k, tag, sizeof tag, url, sizeof url, &pre, &draft) == -1);
    /* a cut-off body never reads past n */
    size_t full = strlen(RELEASE_JSON);
    for (size_t cut = 0; cut + 2 < full; cut += 7)
        CHECK(albw_upd_json_release(RELEASE_JSON, cut, tag, sizeof tag, url, sizeof url, &pre, &draft) == -1);
}

static void test_apply(void) {
    AlbwUpdCache c;
    albw_upd_cache_clear(&c);
    /* no answer: nothing written */
    CHECK(albw_upd_apply_response(&c, 0, NULL, NULL, 0, 5000, "0.2.28") == 0 && c.last_check_epoch == 0);
    /* 200 + a release */
    CHECK(albw_upd_apply_response(&c, 200, "W/\"e1\"", RELEASE_JSON, strlen(RELEASE_JSON), 5000, "0.2.28") == 1);
    CHECK(c.last_check_epoch == 5000);
    CHECK_STR(c.latest_ver, "v0.2.29");
    CHECK_STR(c.release_url, "https://github.com/spacestate1/albw-native/releases/tag/v0.2.29");
    CHECK_STR(c.etag, "W/\"e1\"");
    CHECK_STR(c.checked_ver, "0.2.28");
    /* 304: only the time moves */
    CHECK(albw_upd_apply_response(&c, 304, "W/\"other\"", NULL, 0, 99999, "0.2.28") == 1);
    CHECK(c.last_check_epoch == 99999);
    CHECK_STR(c.latest_ver, "v0.2.29");
    CHECK_STR(c.etag, "W/\"e1\"");
    CHECK_STR(c.release_url, "https://github.com/spacestate1/albw-native/releases/tag/v0.2.29");
    /* 403 (rate limit): fields kept, cooldown restarts */
    CHECK(albw_upd_apply_response(&c, 403, "", "{\"message\":\"rate limit\"}", 24, 100000, "0.2.28") == 1);
    CHECK(c.last_check_epoch == 100000 && !strcmp(c.latest_ver, "v0.2.29") && !strcmp(c.etag, "W/\"e1\""));
    /* 200 pre-release: release fields stay, ETag dropped (the next check asks in full) */
    const char *pre = "{\"tag_name\":\"v0.3.0-rc1\",\"prerelease\":true}";
    CHECK(albw_upd_apply_response(&c, 200, "W/\"e2\"", pre, strlen(pre), 200000, "0.2.28") == 1);
    CHECK_STR(c.latest_ver, "v0.2.29");
    CHECK(!c.etag[0]);
    /* 200 without a usable html_url: the releases/latest page */
    const char *nourl = "{\"tag_name\":\"v0.2.30\",\"html_url\":\"http://evil.com/\"}";
    CHECK(albw_upd_apply_response(&c, 200, "\"e3\"", nourl, strlen(nourl), 300000, "0.2.28") == 1);
    CHECK_STR(c.latest_ver, "v0.2.30");
    CHECK_STR(c.release_url, ALBW_UPD_RELEASES_LATEST);
    /* 200 garbage: fields kept */
    CHECK(albw_upd_apply_response(&c, 200, "\"e4\"", "<html>", 6, 400000, "0.2.28") == 1);
    CHECK_STR(c.latest_ver, "v0.2.30");
    CHECK(!c.etag[0]);
    /* an ETag with a newline is never stored */
    CHECK(albw_upd_apply_response(&c, 200, "\"a\nlatest_ver=v9\"", RELEASE_JSON, strlen(RELEASE_JSON), 500000, "0.2.28") == 1);
    CHECK(!c.etag[0]);
    char text[ALBW_UPD_CACHE_MAX];
    CHECK(albw_upd_cache_format(&c, text, sizeof text) > 0 && !strstr(text, "v9"));
}

static void test_cfg_enabled(void) {
    const char *a = "preset default\nupdate_check 0\n";
    const char *b = "update_check off # no\n";
    const char *c = "update_check 0\nupdate_check on\n";
    const char *d = "update_check maybe\n";
    const char *e = "update_checks 0\n# update_check 0\n";
    const char *f = "  update_check\t0\r\n";
    CHECK(albw_upd_cfg_enabled(a, strlen(a)) == 0);
    CHECK(albw_upd_cfg_enabled(b, strlen(b)) == 0);
    CHECK(albw_upd_cfg_enabled(c, strlen(c)) == 1);
    CHECK(albw_upd_cfg_enabled(d, strlen(d)) == 1);
    CHECK(albw_upd_cfg_enabled(e, strlen(e)) == 1);
    CHECK(albw_upd_cfg_enabled(f, strlen(f)) == 0);
    CHECK(albw_upd_cfg_enabled("", 0) == 1);
    CHECK(albw_upd_env_off("1") && albw_upd_env_off("yes") && !albw_upd_env_off("0") && !albw_upd_env_off("") && !albw_upd_env_off(NULL));
}

static void test_layout_roundtrip(void) {
    char path[512];
    LayoutConfig c, d;
    snprintf(path, sizeof path, "%s/sub/layout.cfg", g_dir);
    layout_defaults(&c);
    CHECK(c.update_check == 1);
    c.update_check = 0;
    CHECK(layout_save(&c, path) == 0);
    CHECK(layout_load(&d, path) == 0 && d.update_check == 0);
    /* the launcher reads the same file */
    FILE *f = fopen(path, "rb");
    char buf[4096];
    size_t n = f ? fread(buf, 1, sizeof buf, f) : 0;
    if (f) fclose(f);
    CHECK(n > 0 && albw_upd_cfg_enabled(buf, n) == 0);
    c.update_check = 1;
    CHECK(layout_save(&c, path) == 0 && layout_load(&d, path) == 0 && d.update_check == 1);
    write_file("l2.cfg", "update_check off\n");
    snprintf(path, sizeof path, "%s/l2.cfg", g_dir);
    CHECK(layout_load(&d, path) == 0 && d.update_check == 0);
    write_file("l3.cfg", "update_check 0\nupdate_check on\n");
    snprintf(path, sizeof path, "%s/l3.cfg", g_dir);
    CHECK(layout_load(&d, path) == 0 && d.update_check == 1);
    write_file("l4.cfg", "update_check maybe\n");
    snprintf(path, sizeof path, "%s/l4.cfg", g_dir);
    CHECK(layout_load(&d, path) == 0 && d.update_check == 1);   /* unrecognised: the default */
    write_file("l5.cfg", "update_check 1\nupdate_check 7\n");
    snprintf(path, sizeof path, "%s/l5.cfg", g_dir);
    CHECK(layout_load(&d, path) == 0 && d.update_check == 1);
    snprintf(path, sizeof path, "%s/missing.cfg", g_dir);
    CHECK(layout_load(&d, path) == -1 && d.update_check == 1);
}

static char g_opened[512];
static int g_open_ok = 1;
static int mock_open(const char *url) { snprintf(g_opened, sizeof g_opened, "%s", url); return g_open_ok; }
/* the launchers' messages (windows/update_install.h, albw-update.sh, AppRun): found among the known ones, their words
 * taken out, and written again as they came; any other goes through as it is */
static void test_startup_text(void) {
    static const struct { const char *status, *a, *b; } T[] = {
        {"Updated to v0.8.0 (backup in backup-0.7.0/)", "v0.8.0", "backup-0.7.0/"},
        {"Updated to v0.8.0", "v0.8.0", ""},
        {"Rolled back to 0.7.0", "0.7.0", ""},
        {"Update to v0.8.0 failed to start - went back to v0.7.0", "v0.8.0", "v0.7.0"},
        {"Updated to v0.8.0 (backup in backup-0.7.0/) twice", NULL, NULL},
        {"Updated to ", NULL, NULL},
        {"Update failed: 100% of %s", NULL, NULL},
        {"", NULL, NULL},
    };
    static const char *const known[] = {"Updated to %s (backup in %s)", "Updated to %s", "Rolled back to %s",
                                        "Update to %s failed to start - went back to %s"};
    char s[160], v[2][80];
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
        setenv(ALBW_UPD_STATUS_ENV, T[i].status, 1);
        update_ui_init(g_dir, "0.8.0");
        update_ui_startup_text(s, sizeof s);
        CHECK_STR(s, T[i].status);
        for (size_t k = 0; k < sizeof known / sizeof *known; k++) {
            v[1][0] = 0;
            int hit = update_ui_match(T[i].status, known[k], v);
            CHECK(hit == (T[i].a && i == k));
            if (hit) { CHECK_STR(v[0], T[i].a); CHECK_STR(v[1], T[i].b); }
        }
    }
    char word[120];   /* longer than the room for a word: not one of the known messages */
    memset(word, 'v', sizeof word - 1);
    word[sizeof word - 1] = 0;
    snprintf(s, sizeof s, "Updated to %s", word);
    CHECK(!update_ui_match(s, known[1], v));
    unsetenv(ALBW_UPD_STATUS_ENV);
    update_ui_init(g_dir, "0.8.0");
}

static void force_poll(void) { g_upd.last_poll = 0; g_upd.last_read = 0; }

static void test_ui(void) {
    char v[80], s[160];
    update_ui_set_url_opener(mock_open);
    unsetenv("ALBW_NO_UPDATE_CHECK");
    setenv("ALBW_VERSION", "0.2.28", 1);   /* the mock running version */

    /* no cache yet */
    update_ui_init(g_dir, NULL);
    update_ui_set_enabled(1);
    CHECK(update_ui_poll() == 0);
    CHECK(!update_ui_available(v, sizeof v) && !v[0]);
    update_ui_status_text(s, sizeof s);
    CHECK_STR(s, "Not checked yet (Enter: releases)");
    CHECK(update_ui_open_releases() == 0);
    CHECK_STR(g_opened, ALBW_UPD_RELEASES_LATEST);

    /* the launcher writes a newer release: shown after the next poll, without a restart */
    write_file("update.cache", "last_check_epoch=1764806400\nlatest_ver=v0.2.29\n"
                               "release_url=https://github.com/spacestate1/albw-native/releases/tag/v0.2.29\nchecked_ver=0.2.28\n");
    CHECK(update_ui_poll() == 0);   /* rate limited: within UPDATE_UI_POLL_SECONDS */
    force_poll();
    CHECK(update_ui_poll() == 1);
    CHECK(update_ui_available(v, sizeof v) == 1);
    CHECK_STR(v, "v0.2.29");
    CHECK(update_ui_banner_text(s, sizeof s) == 1);
    CHECK_STR(s, "Update v0.2.29 is out - open the menu (Esc / L3) > Support");
    update_ui_status_text(s, sizeof s);
    CHECK_STR(s, "v0.2.29 available (Enter: release notes)");
    CHECK(update_ui_open_releases() == 0);
    CHECK_STR(g_opened, "https://github.com/spacestate1/albw-native/releases/tag/v0.2.29");
    force_poll();
    CHECK(update_ui_poll() == 0);   /* unchanged file */

    /* turned off in the menu: nothing shown */
    update_ui_set_enabled(0);
    CHECK(!update_ui_available(v, sizeof v) && !update_ui_banner_text(s, sizeof s));
    update_ui_status_text(s, sizeof s);
    CHECK_STR(s, "Updates: not checked (off)");
    update_ui_set_enabled(1);
    CHECK(update_ui_available(v, sizeof v));
    /* ALBW_NO_UPDATE_CHECK wins over the setting */
    setenv("ALBW_NO_UPDATE_CHECK", "1", 1);
    update_ui_set_enabled(1);
    CHECK(!update_ui_enabled() && !update_ui_available(v, sizeof v));
    unsetenv("ALBW_NO_UPDATE_CHECK");
    update_ui_set_enabled(1);

    /* the running version is the latest: up to date */
    write_file("update.cache", "last_check_epoch=1764806401\nlatest_ver=0.2.28\nchecked_ver=0.2.28\n");
    force_poll();
    CHECK(update_ui_poll() == 1);
    CHECK(!update_ui_available(v, sizeof v));
    update_ui_status_text(s, sizeof s);
    CHECK_STR(s, "Up to date (latest 0.2.28)");
    /* a pre-release of the next version is newer; one of this version is not */
    write_file("update.cache", "latest_ver=v0.2.29-rc1\n");
    force_poll();
    update_ui_poll();
    CHECK(update_ui_available(v, sizeof v) && !strcmp(v, "v0.2.29-rc1"));
    write_file("update.cache", "latest_ver=v0.2.28-rc1\n");
    force_poll();
    update_ui_poll();
    CHECK(!update_ui_available(v, sizeof v));

    /* a tampered cache: the bad URL is dropped, the fallback page opens */
    write_file("update.cache", "latest_ver=v0.3.0\nrelease_url=javascript:alert(document.cookie)\n");
    force_poll();
    update_ui_poll();
    CHECK(update_ui_available(v, sizeof v));
    g_opened[0] = 0;
    CHECK(update_ui_open_releases() == 0);
    CHECK_STR(g_opened, ALBW_UPD_RELEASES_LATEST);
    /* a cache that grew too big is ignored */
    {
        char big[ALBW_UPD_CACHE_MAX + 200];
        memset(big, '#', sizeof big - 1);
        big[sizeof big - 1] = 0;
        memcpy(big, "latest_ver=v0.4.0\n", 18);
        write_file("update.cache", big);
        force_poll();
        update_ui_poll();
        CHECK(!update_ui_available(v, sizeof v));
    }
    /* a corrupt cache (binary junk) shows nothing */
    write_file("update.cache", "\x7f" "ELF\x01\x01\x01 garbage\nlatest_ver=\x80\x81\n");
    force_poll();
    update_ui_poll();
    CHECK(!update_ui_available(v, sizeof v));
    /* the browser cannot be opened: an error, not a crash */
    write_file("update.cache", "latest_ver=v0.3.0\n");
    force_poll();
    update_ui_poll();
    g_open_ok = 0;
    CHECK(update_ui_open_releases() == -2 && update_ui_last_error()[0]);
    g_open_ok = 1;
    /* the cache file disappears: nothing shown */
    char p[512];
    snprintf(p, sizeof p, "%s/update.cache", g_dir);
    unlink(p);
    force_poll();
    CHECK(update_ui_poll() == 1 && !update_ui_available(v, sizeof v));

    /* an unknown running version (dev build): no notice, the About row names the latest */
    write_file("update.cache", "latest_ver=v0.2.29\n");
    update_ui_init(g_dir, "");
    update_ui_set_enabled(1);
    update_ui_poll();
    CHECK(!update_ui_available(v, sizeof v));
    update_ui_status_text(s, sizeof s);
    CHECK_STR(s, "Latest release: v0.2.29 (Enter: open)");
    /* a newer running version than the cache (the user updated): no notice */
    update_ui_init(g_dir, "0.2.30");
    update_ui_set_enabled(1);
    update_ui_poll();
    CHECK(!update_ui_available(v, sizeof v));
    /* small buffers are fine */
    update_ui_init(g_dir, "0.2.28");
    update_ui_set_enabled(1);
    update_ui_poll();
    char tiny[4];
    CHECK(update_ui_available(tiny, sizeof tiny) && !strcmp(tiny, "v0."));
    CHECK(update_ui_banner_text(tiny, sizeof tiny) && strlen(tiny) == 3);
    update_ui_status_text(tiny, 1);
    CHECK(!tiny[0]);
    /* default config dir from XDG_CONFIG_HOME */
    setenv("XDG_CONFIG_HOME", "/nonexistent-xdg", 1);
    update_ui_init(NULL, NULL);
    CHECK_STR(g_upd.cfg_dir, "/nonexistent-xdg/albw-port");
    CHECK_STR(g_upd.cur_ver, "0.2.28");
    unsetenv("XDG_CONFIG_HOME");
    setenv("HOME", "/home/test", 1);
    update_ui_init(NULL, NULL);
    CHECK_STR(g_upd.cfg_dir, "/home/test/.config/albw-port");
}

static void test_phase2_validators_and_json(void) {
    /* SHA-256 validation & lowercase normalization */
    const char *upper_sha = "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF";
    const char *lower_sha = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    char norm[65];
    CHECK(albw_upd_sha256_ok(upper_sha, norm));
    CHECK_STR(norm, lower_sha);
    CHECK(albw_upd_sha256_ok(lower_sha, NULL));
    CHECK(!albw_upd_sha256_ok("0123456789abcdef", NULL));
    CHECK(!albw_upd_sha256_ok("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef0", NULL));
    CHECK(!albw_upd_sha256_ok("g123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", NULL));
    CHECK(!albw_upd_sha256_ok(NULL, NULL));

    /* Asset download URL validator */
    CHECK(albw_upd_asset_url_ok("https://github.com/spacestate1/albw-native/releases/download/v0.2.32/ALBW-windows-v0.2.32-experimental.zip"));
    CHECK(!albw_upd_asset_url_ok("https://github.com/spacestate1/albw-native/releases/download/"));
    CHECK(!albw_upd_asset_url_ok("https://github.com/spacestate1/albw-native/releases/tag/v0.2.32"));
    CHECK(!albw_upd_asset_url_ok("http://github.com/spacestate1/albw-native/releases/download/v0.2.32/x.zip"));
    CHECK(!albw_upd_asset_url_ok("https://evil.com/spacestate1/albw-native/releases/download/v0.2.32/x.zip"));
    CHECK(!albw_upd_asset_url_ok("https://github.com/spacestate1/albw-native/releases/download/v0.2.32/../x.zip"));
    CHECK(!albw_upd_asset_url_ok("https://github.com/spacestate1/albw-native/releases/download/v0.2.32/a b.zip"));

    /* CDN redirect host allowlist */
    CHECK(albw_upd_cdn_host_ok("github.com"));
    CHECK(albw_upd_cdn_host_ok("objects.githubusercontent.com"));
    CHECK(albw_upd_cdn_host_ok("release-assets.githubusercontent.com"));
    CHECK(albw_upd_cdn_host_ok("github-releases.githubusercontent.com"));
    CHECK(albw_upd_cdn_host_ok("Objects.GitHubUserContent.COM"));
    CHECK(!albw_upd_cdn_host_ok("evil.com"));
    CHECK(!albw_upd_cdn_host_ok("github.com.evil.com"));
    CHECK(!albw_upd_cdn_host_ok("sub.objects.githubusercontent.com"));
    CHECK(!albw_upd_cdn_host_ok("raw.githubusercontent.com"));
    CHECK(!albw_upd_cdn_host_ok(""));
    CHECK(!albw_upd_cdn_host_ok(NULL));

    /* ZIP relative path validator */
    CHECK(albw_upd_zip_relpath_ok("ALBW.exe"));
    CHECK(albw_upd_zip_relpath_ok("mesa/opengl32.dll"));
    CHECK(albw_upd_zip_relpath_ok("HOW TO PLAY.txt"));
    CHECK(albw_upd_zip_relpath_ok("roms/PUT YOUR 3DS FILE HERE.txt"));
    static const char *const bad_paths[] = {
        "", "/", "/etc/passwd", "../evil", "a/../b", "a/./b", ".", "..",
        "a\\b", "a\\..\\b", "C:foo", "C:/foo", "mesa/", "a//b",
        "foo ", "foo.", "CON", "nul.txt", "COM1", "LPT9.bin",
        "bad\x01name", "bad?name", "bad*name", "bad<name", "bad>name", "bad|name", "bad\"name",
        "ALBW-D~1/save.bin", "ROMS~1/game.3ds", "foo~1.txt"
    };
    for (size_t i = 0; i < sizeof bad_paths / sizeof *bad_paths; i++)
        CHECK(!albw_upd_zip_relpath_ok(bad_paths[i]));
    CHECK(!albw_upd_zip_relpath_ok(NULL));

    /* Protected user paths */
    CHECK(albw_upd_is_protected_user_path("roms"));
    CHECK(albw_upd_is_protected_user_path("roms/game.3ds"));
    CHECK(albw_upd_is_protected_user_path("ROMS/PUT YOUR 3DS FILE HERE.txt"));
    CHECK(albw_upd_is_protected_user_path("albw-data"));
    CHECK(albw_upd_is_protected_user_path("albw-data/save.bin"));
    CHECK(albw_upd_is_protected_user_path("ALBW-DATA/config/layout.cfg"));
    CHECK(albw_upd_is_protected_user_path("albw.log"));
    CHECK(albw_upd_is_protected_user_path("sub/ALBW.LOG"));
    CHECK(albw_upd_is_protected_user_path("mygame.3ds"));
    CHECK(albw_upd_is_protected_user_path("MYGAME.3DS"));
    CHECK(albw_upd_is_protected_user_path("dump.cci"));
    CHECK(albw_upd_is_protected_user_path("custom.state"));
    CHECK(albw_upd_is_protected_user_path("layout.cfg"));
    CHECK(!albw_upd_is_protected_user_path("ALBW.exe"));
    CHECK(!albw_upd_is_protected_user_path("albw"));
    CHECK(!albw_upd_is_protected_user_path("albw.ssmap"));
    CHECK(!albw_upd_is_protected_user_path("SDL3.dll"));
    CHECK(!albw_upd_is_protected_user_path("VERSION"));
    CHECK(!albw_upd_is_protected_user_path("mesa/opengl32.dll"));
    CHECK(!albw_upd_is_protected_user_path("HOW TO PLAY.txt"));
    CHECK(!albw_upd_is_protected_user_path("roms_extra/readme.txt"));

    /* Realistic v0.2.32 GitHub releases/latest JSON with assets[] */
    const char *v32_json =
        "{\n"
        "  \"tag_name\": \"v0.2.32\",\n"
        "  \"html_url\": \"https://github.com/spacestate1/albw-native/releases/tag/v0.2.32\",\n"
        "  \"draft\": false,\n"
        "  \"prerelease\": false,\n"
        "  \"assets\": [\n"
        "    {\n"
        "      \"name\": \"ALBW-x86_64.AppImage\",\n"
        "      \"size\": 22000000,\n"
        "      \"digest\": \"sha256:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\",\n"
        "      \"browser_download_url\": \"https://github.com/spacestate1/albw-native/releases/download/v0.2.32/ALBW-x86_64.AppImage\"\n"
        "    },\n"
        "    {\n"
        "      \"size\": 18452310,\n"
        "      \"digest\": \"sha256:0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF\",\n"
        "      \"browser_download_url\": \"https:\\/\\/github.com\\/spacestate1\\/albw-native\\/releases\\/download\\/v0.2.32\\/ALBW-windows-v0.2.32-experimental.zip\",\n"
        "      \"name\": \"ALBW-windows-v0.2.32-experimental.zip\"\n"
        "    }\n"
        "  ]\n"
        "}\n";
    AlbwUpdRelease rel;
    CHECK(albw_upd_parse_github_json(v32_json, strlen(v32_json), &rel) == 0);
    CHECK_STR(rel.tag, "v0.2.32");
    CHECK_STR(rel.release_url, "https://github.com/spacestate1/albw-native/releases/tag/v0.2.32");
    CHECK(!rel.prerelease && !rel.draft);
    CHECK_STR(rel.win_zip_url, "https://github.com/spacestate1/albw-native/releases/download/v0.2.32/ALBW-windows-v0.2.32-experimental.zip");
    CHECK_STR(rel.win_zip_sha256, lower_sha);
    CHECK(rel.win_zip_size == 18452310ull);

    /* Cache apply + format + parse roundtrip for all 8 keys */
    AlbwUpdCache c, r;
    albw_upd_cache_clear(&c);
    CHECK(albw_upd_apply_response(&c, 200, "W/\"v32\"", v32_json, strlen(v32_json), 1764900000LL, "0.2.31") == 1);
    CHECK_STR(c.win_zip_url, rel.win_zip_url);
    CHECK_STR(c.win_zip_sha256, lower_sha);
    CHECK(c.win_zip_size == 18452310ull);
    char text[ALBW_UPD_CACHE_MAX];
    int len = albw_upd_cache_format(&c, text, sizeof text);
    CHECK(len > 0 && albw_upd_cache_parse(text, (size_t)len, &r) == 8);
    CHECK_STR(r.win_zip_url, c.win_zip_url);
    CHECK_STR(r.win_zip_sha256, c.win_zip_sha256);
    CHECK(r.win_zip_size == c.win_zip_size);

    /* Stale win_zip_* cleared when a newer release has no Windows zip asset */
    const char *no_win = "{\"tag_name\":\"v0.2.33\",\"draft\":false,\"prerelease\":false,\"assets\":[]}";
    CHECK(albw_upd_apply_response(&c, 200, "W/\"v33\"", no_win, strlen(no_win), 1765000000LL, "0.2.31") == 1);
    CHECK_STR(c.latest_ver, "v0.2.33");
    CHECK(!c.win_zip_url[0] && !c.win_zip_sha256[0] && c.win_zip_size == 0);

    /* Malformed asset fields rejected cleanly */
    const char *bad_asset =
        "{\"tag_name\":\"v0.2.34\",\"assets\":[{\"name\":\"ALBW-windows-v0.2.34.zip\","
        "\"browser_download_url\":\"https://evil.com/x.zip\",\"digest\":\"sha256:short\",\"size\":999999999999}]}";
    CHECK(albw_upd_parse_github_json(bad_asset, strlen(bad_asset), &rel) == 0);
    CHECK(!rel.win_zip_url[0] && !rel.win_zip_sha256[0] && rel.win_zip_size == 0);

    /* F10: tag-bound asset name & download URL checks (reject -symbols.zip, mismatched tag, wrong case;
     * accept exact ALBW-windows-<tag>.zip / -experimental.zip even when assets precedes tag_name) */
    CHECK(albw_upd_win_asset_name_ok("ALBW-windows-v0.2.32-experimental.zip", "v0.2.32"));
    CHECK(albw_upd_win_asset_name_ok("ALBW-windows-v0.2.32.zip", "v0.2.32"));
    CHECK(!albw_upd_win_asset_name_ok("ALBW-windows-v0.2.32-symbols.zip", "v0.2.32"));
    CHECK(!albw_upd_win_asset_name_ok("ALBW-windows-v0.2.31-experimental.zip", "v0.2.32"));
    CHECK(!albw_upd_win_asset_name_ok("ALBW-windows-V0.2.32.zip", "v0.2.32"));
    CHECK(albw_upd_asset_url_for_tag_ok(
        "https://github.com/spacestate1/albw-native/releases/download/v0.2.32/ALBW-windows-v0.2.32.zip", "v0.2.32"));
    CHECK(!albw_upd_asset_url_for_tag_ok(
        "https://github.com/spacestate1/albw-native/releases/download/v0.2.31/ALBW-windows-v0.2.32.zip", "v0.2.32"));
    CHECK(!albw_upd_asset_url_for_tag_ok(
        "https://github.com/spacestate1/albw-native/releases/download/V0.2.32/ALBW-windows-v0.2.32.zip", "v0.2.32"));
    CHECK(!albw_upd_asset_url_for_tag_ok(
        "https://github.com/spacestate1/albw-native/releases/download/v0.2.32-extra/ALBW-windows-v0.2.32.zip", "v0.2.32"));

    const char *symbols_only =
        "{\"tag_name\":\"v0.2.35\",\"assets\":[{"
        "\"name\":\"ALBW-windows-v0.2.35-symbols.zip\","
        "\"size\":12345,"
        "\"digest\":\"sha256:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\","
        "\"browser_download_url\":\"https://github.com/spacestate1/albw-native/releases/download/v0.2.35/ALBW-windows-v0.2.35-symbols.zip\""
        "}]}";
    CHECK(albw_upd_parse_github_json(symbols_only, strlen(symbols_only), &rel) == 0);
    CHECK(!rel.win_zip_url[0] && !rel.win_zip_sha256[0] && rel.win_zip_size == 0);

    const char *wrong_tag_url =
        "{\"tag_name\":\"v0.2.35\",\"assets\":[{"
        "\"name\":\"ALBW-windows-v0.2.35.zip\","
        "\"size\":12345,"
        "\"digest\":\"sha256:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\","
        "\"browser_download_url\":\"https://github.com/spacestate1/albw-native/releases/download/v0.2.34/ALBW-windows-v0.2.35.zip\""
        "}]}";
    CHECK(albw_upd_parse_github_json(wrong_tag_url, strlen(wrong_tag_url), &rel) == 0);
    CHECK(!rel.win_zip_url[0]);

    /* assets before tag_name in JSON still binds strictly to tag_name */
    const char *assets_first =
        "{\"assets\":[{"
        "\"name\":\"ALBW-windows-v0.2.36.zip\","
        "\"size\":54321,"
        "\"digest\":\"sha256:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\","
        "\"browser_download_url\":\"https://github.com/spacestate1/albw-native/releases/download/v0.2.36/ALBW-windows-v0.2.36.zip\""
        "}],\"tag_name\":\"v0.2.36\"}";
    CHECK(albw_upd_parse_github_json(assets_first, strlen(assets_first), &rel) == 0);
    CHECK_STR(rel.win_zip_url, "https://github.com/spacestate1/albw-native/releases/download/v0.2.36/ALBW-windows-v0.2.36.zip");
    CHECK(rel.win_zip_size == 54321ull);

    /* update_ui_can_install() and update_ui_startup_status() (F13d: cleared on init) */
    char s[160];
    unsetenv(ALBW_UPD_CAN_INSTALL_ENV);
    unsetenv(ALBW_UPD_STATUS_ENV);
    write_file("update.cache", text);
    update_ui_set_platform(ALBW_UPD_PLAT_WINDOWS);
    update_ui_init(g_dir, "0.2.31");
    update_ui_set_enabled(1);
    update_ui_poll();
    CHECK(update_ui_available(NULL, 0) == 1);
    CHECK(update_ui_can_install() == 0);   /* off without ALBW_CAN_SELF_UPDATE=1 */
    update_ui_status_text(s, sizeof s);
    CHECK_STR(s, "v0.2.32 available (Enter: release notes)");

    setenv(ALBW_UPD_CAN_INSTALL_ENV, "1", 1);
    CHECK(update_ui_can_install() == 1);
    update_ui_status_text(s, sizeof s);
    CHECK_STR(s, "v0.2.32 available (Enter: release notes)");

    update_ui_set_enabled(0);
    CHECK(update_ui_can_install() == 0);
    update_ui_set_enabled(1);
    CHECK(update_ui_can_install() == 1);

    /* F13d: ALBW_UPDATE_STATUS captured into g_upd.status and cleared from env in update_ui_init() */
    setenv(ALBW_UPD_STATUS_ENV, "Updated to v0.2.32 (backup in backup-0.2.31/)", 1);
    update_ui_init(g_dir, "0.2.32");
    CHECK_STR(update_ui_startup_status(), "Updated to v0.2.32 (backup in backup-0.2.31/)");
    {
        const char *after = getenv(ALBW_UPD_STATUS_ENV);
        CHECK(!after || !after[0]);
    }
    /* A subsequent init (simulating Reset game) does not repeat stale status */
    update_ui_init(g_dir, "0.2.32");
    CHECK_STR(update_ui_startup_status(), "");

    setenv(ALBW_UPD_STATUS_ENV, "Line1\nLine2", 1);
    update_ui_init(g_dir, "0.2.32");
    CHECK_STR(update_ui_startup_status(), "Line1");
    unsetenv(ALBW_UPD_STATUS_ENV);
    update_ui_init(g_dir, "0.2.32");
    CHECK_STR(update_ui_startup_status(), "");
    unsetenv(ALBW_UPD_CAN_INSTALL_ENV);

    /* F2: update_ui_confirm_boot() writes token once and clears both env vars */
    {
        char boot_path[512], rbuf[128];
        snprintf(boot_path, sizeof boot_path, "%s/boot-ok", g_dir);
        unlink(boot_path);
        setenv(ALBW_UPD_BOOT_TOKEN_ENV, "0123456789abcdef", 1);
        setenv(ALBW_UPD_BOOT_MARKER_ENV, boot_path, 1);
        update_ui_init(g_dir, "0.2.32");
        update_ui_confirm_boot();
        FILE *bf = fopen(boot_path, "rb");
        CHECK(bf != NULL);
        if (bf) {
            size_t bn = fread(rbuf, 1, sizeof rbuf - 1, bf);
            fclose(bf);
            rbuf[bn] = 0;
            CHECK_STR(rbuf, "0123456789abcdef\n");
        }
        const char *bt = getenv(ALBW_UPD_BOOT_TOKEN_ENV), *bm = getenv(ALBW_UPD_BOOT_MARKER_ENV);
        CHECK((!bt || !bt[0]) && (!bm || !bm[0]));
        /* Calling confirm_boot again after removing marker does NOT recreate it (runs once per process) */
        unlink(boot_path);
        setenv(ALBW_UPD_BOOT_TOKEN_ENV, "fedcba9876543210", 1);
        setenv(ALBW_UPD_BOOT_MARKER_ENV, boot_path, 1);
        update_ui_confirm_boot();
        CHECK(fopen(boot_path, "rb") == NULL);
        unsetenv(ALBW_UPD_BOOT_TOKEN_ENV);
        unsetenv(ALBW_UPD_BOOT_MARKER_ENV);
    }

    /* F4: update_ui_write_install_request() writes one-shot token and clears env vars */
    {
        char req_path[512], rbuf[128];
        snprintf(req_path, sizeof req_path, "%s/update.req", g_dir);
        unlink(req_path);
        unsetenv(ALBW_UPD_REQ_TOKEN_ENV);
        unsetenv(ALBW_UPD_REQ_FILE_ENV);
        CHECK(update_ui_write_install_request() == -1);

        setenv(ALBW_UPD_REQ_TOKEN_ENV, "deadbeefcafebabe", 1);
        setenv(ALBW_UPD_REQ_FILE_ENV, req_path, 1);
        CHECK(update_ui_write_install_request() == 0);
        FILE *rf = fopen(req_path, "rb");
        CHECK(rf != NULL);
        if (rf) {
            size_t rn = fread(rbuf, 1, sizeof rbuf - 1, rf);
            fclose(rf);
            rbuf[rn] = 0;
            CHECK_STR(rbuf, "deadbeefcafebabe\n");
        }
        const char *rt = getenv(ALBW_UPD_REQ_TOKEN_ENV), *rp = getenv(ALBW_UPD_REQ_FILE_ENV);
        CHECK((!rt || !rt[0]) && (!rp || !rp[0]));
        /* Second call fails because env vars were cleared */
        CHECK(update_ui_write_install_request() == -1);
    }
}

/* a config folder whose UTF-8 path is over 1024 bytes (ALBW.exe's UTF-8 code page): update.prefs is written to
 * and read back from that folder, not one cut short (the Codex F4 class, PR #180) */
static void test_long_utf8_cfg_dir(void) {
    char dir[1200], want[1300];
    int k = snprintf(dir, sizeof dir, "%s", g_dir);
    while (k < 1060) {   /* folders of 70 x U+65E5 (210 bytes) */
        dir[k++] = '/';
        for (int i = 0; i < 70; i++) { memcpy(dir + k, "\xE6\x97\xA5", 3); k += 3; }
        dir[k] = 0;
        CHECK(mkdir(dir, 0755) == 0);
    }
    snprintf(want, sizeof want, "%s/update.prefs", dir);
    update_ui_init(dir, "0.2.30");
    CHECK(update_ui_skip(0) == 0);
    CHECK(access(want, R_OK) == 0);
}

int main(void) {
    snprintf(g_dir, sizeof g_dir, "/tmp/albw_upd_test_XXXXXX");
    if (!mkdtemp(g_dir)) { perror("mkdtemp"); return 2; }
    test_semver();
    test_urls();
    test_cache();
    test_due();
    test_json();
    test_apply();
    test_cfg_enabled();
    test_layout_roundtrip();
    test_ui();
    test_startup_text();
    test_phase2_validators_and_json();
    test_long_utf8_cfg_dir();
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", g_dir);
    if (system(cmd)) fprintf(stderr, "cleanup of %s failed\n", g_dir);
    printf("update_ui_test (%zu-bit): %d passed, %d failed\n", sizeof(void *) * 8, g_pass, g_fail);
    return g_fail ? 1 : 0;
}
