/* plat_init's second SDL_Init (native/platform/video_driver.h, GitHub #81), against a real libSDL3.
 *
 * #81: AppRun exported SDL_VIDEO_DRIVER=wayland, the AppImage's SDL had no Wayland backend, and the retry
 * (unsetenv + SDL_SetHint) asked for Wayland again: SDL reads its own copy of the environment, and an
 * environment variable outranks a normal-priority hint. Each case runs in a child process with no display
 * (DISPLAY / WAYLAND_DISPLAY unset, an empty XDG_RUNTIME_DIR), so Wayland and X11 cannot start and the
 * dummy / offscreen drivers stand in for "a driver that works".
 *
 *   tools/run_host_tests.sh builds it with -m32 / -m64 against the libSDL3 of that width it finds. */
#include "../video_driver.h"
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails;
#define CHECK(c, ...)                                                    \
    do {                                                                 \
        if (!(c)) {                                                      \
            fprintf(stderr, "  FAIL %s:%d: ", __FILE__, __LINE__);       \
            fprintf(stderr, __VA_ARGS__);                                \
            fputc('\n', stderr);                                         \
            fails++;                                                     \
        }                                                                \
    } while (0)

static char g_rundir[64];

/* no display of any kind, and the test's driver variables only */
static void headless_env(void) {
    static const char *const drop[] = {"DISPLAY", "WAYLAND_DISPLAY", "WAYLAND_SOCKET", "XDG_SESSION_TYPE",
                                       "SDL_VIDEO_DRIVER", "SDL_VIDEODRIVER", "GAMESCOPE_WAYLAND_DISPLAY"};
    for (size_t i = 0; i < sizeof drop / sizeof *drop; i++) unsetenv(drop[i]);
    setenv("XDG_RUNTIME_DIR", g_rundir, 1);
}

static int has(const char *s, const char *sub) { return s && strstr(s, sub) != NULL; }

/* first SDL_Init with the environment's forced driver: must fail as in #81 */
static void first_init_fails(const char *want_err) {
    CHECK(!SDL_Init(SDL_INIT_VIDEO), "first SDL_Init succeeded with driver %s", SDL_GetCurrentVideoDriver());
    CHECK(has(SDL_GetError(), want_err), "first SDL_Init error '%s', expected '%s'", SDL_GetError(), want_err);
}

/* v0.4.0's retry, kept as the control: the environment variable still wins, the same driver fails again */
static void case_old_retry_repeats_the_failure(void) {
    setenv("SDL_VIDEO_DRIVER", "wayland", 1);
    first_init_fails("wayland not available");
    unsetenv("SDL_VIDEO_DRIVER");
    CHECK(!SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy"), "a normal hint overrode SDL's environment copy");
    CHECK(!SDL_Init(SDL_INIT_VIDEO), "old retry started %s", SDL_GetCurrentVideoDriver());
    CHECK(has(SDL_GetError(), "wayland not available"), "old retry error '%s'", SDL_GetError());
    CHECK(has(SDL_getenv("SDL_VIDEO_DRIVER"), "wayland"), "SDL's environment copy lost the variable");
}

/* the fix: both environment copies cleared, the hint at override priority -> the next driver starts */
static void case_force_after_env(const char *var, const char *forced, const char *want_err, const char *next) {
    setenv(var, forced, 1);
    first_init_fails(want_err);
    CHECK(plat_video_driver_force(next), "plat_video_driver_force(%s): %s", next, SDL_GetError());
    CHECK(getenv("SDL_VIDEO_DRIVER") == NULL && getenv("SDL_VIDEODRIVER") == NULL, "process environment kept a driver");
    CHECK(SDL_getenv("SDL_VIDEO_DRIVER") == NULL && SDL_getenv("SDL_VIDEODRIVER") == NULL, "SDL's environment kept a driver");
    CHECK(SDL_Init(SDL_INIT_VIDEO), "retry with %s failed: %s", next, SDL_GetError());
    const char *cur = SDL_GetCurrentVideoDriver();
    CHECK(cur && !strcmp(cur, next), "retry started '%s', expected '%s'", cur ? cur : "(none)", next);
    SDL_Quit();
}

/* plat_init's own retry value: SDL's automatic choice. Whatever it finds here (nothing, headless), it
 * must no longer be the environment's Wayland. */
static void case_auto_choice_drops_wayland(void) {
    setenv("SDL_VIDEO_DRIVER", "wayland", 1);
    setenv("SDL_VIDEODRIVER", "wayland", 1);
    first_init_fails("wayland not available");
    CHECK(plat_video_driver_force(""), "plat_video_driver_force(\"\"): %s", SDL_GetError());
    const char *h = SDL_GetHint(SDL_HINT_VIDEO_DRIVER);
    CHECK(h && !*h, "video driver hint '%s', expected empty (automatic)", h ? h : "(null)");
    if (SDL_Init(SDL_INIT_VIDEO)) {
        const char *cur = SDL_GetCurrentVideoDriver();
        CHECK(cur && strcmp(cur, "wayland"), "automatic choice started '%s'", cur ? cur : "(none)");
        SDL_Quit();
    } else {
        CHECK(!has(SDL_GetError(), "wayland not available"), "automatic choice still forced Wayland: %s", SDL_GetError());
    }
}

/* AppRun's list ("wayland,x11" with an X display): SDL takes the next entry itself when Wayland cannot
 * start (here dummy stands in for x11) */
static void case_list_falls_back(void) {
    setenv("SDL_VIDEO_DRIVER", "wayland,dummy", 1);
    CHECK(SDL_Init(SDL_INIT_VIDEO), "SDL_VIDEO_DRIVER=wayland,dummy: %s", SDL_GetError());
    const char *cur = SDL_GetCurrentVideoDriver();
    CHECK(cur && !strcmp(cur, "dummy"), "list started '%s', expected dummy", cur ? cur : "(none)");
    SDL_Quit();
}

/* the gamescope branch: WAYLAND_DISPLAY set for both readers (SDL's Wayland driver reads SDL_getenv) */
static void case_env_set_reaches_sdl(void) {
    CHECK(SDL_getenv("WAYLAND_DISPLAY") == NULL, "WAYLAND_DISPLAY set before the test");
    plat_env_set("WAYLAND_DISPLAY", "gamescope-0");
    CHECK(has(getenv("WAYLAND_DISPLAY"), "gamescope-0"), "process environment: %s", getenv("WAYLAND_DISPLAY"));
    CHECK(has(SDL_getenv("WAYLAND_DISPLAY"), "gamescope-0"), "SDL environment: %s", SDL_getenv("WAYLAND_DISPLAY"));
}

/* gamescope with an X display (Steam Game Mode): the first SDL_Init leaves WAYLAND_DISPLAY alone (AppRun
 * chose X11 there); only the retry offers gamescope's own socket */
static void case_gamescope_with_x(void) {
    setenv("GAMESCOPE_WAYLAND_DISPLAY", "gamescope-0", 1);
    setenv("DISPLAY", ":1", 1);
    CHECK(!plat_gamescope_wayland(true), "set WAYLAND_DISPLAY before the first SDL_Init with an X display");
    CHECK(SDL_getenv("WAYLAND_DISPLAY") == NULL, "SDL environment: WAYLAND_DISPLAY=%s", SDL_getenv("WAYLAND_DISPLAY"));
    CHECK(plat_gamescope_wayland(false), "the retry did not offer gamescope's socket");
    CHECK(has(SDL_getenv("WAYLAND_DISPLAY"), "gamescope-0"), "SDL environment: %s", SDL_getenv("WAYLAND_DISPLAY"));
}

/* gamescope's socket and nothing else (no X display, no WAYLAND_DISPLAY): SDL finds a compositor only
 * through WAYLAND_DISPLAY, and with no driver named the retry never runs, so the first SDL_Init needs it */
static void case_gamescope_socket_only(void) {
    setenv("GAMESCOPE_WAYLAND_DISPLAY", "gamescope-0", 1);
    CHECK(plat_gamescope_wayland(true), "first SDL_Init: gamescope's socket not offered (no X display)");
    CHECK(has(getenv("WAYLAND_DISPLAY"), "gamescope-0"), "process environment: %s", getenv("WAYLAND_DISPLAY"));
    CHECK(has(SDL_getenv("WAYLAND_DISPLAY"), "gamescope-0"), "SDL environment: %s", SDL_getenv("WAYLAND_DISPLAY"));
    CHECK(!plat_gamescope_wayland(false), "replaced a WAYLAND_DISPLAY that was already set");
}

static void run(const char *name, void (*fn)(void)) {
    fflush(NULL);
    pid_t pid = fork();
    if (pid == 0) {   /* a fresh SDL (environment copy, hints) per case */
        headless_env();
        fn();
        fflush(NULL);
        _exit(fails ? 1 : 0);
    }
    int st = 0;
    if (pid < 0 || waitpid(pid, &st, 0) != pid || !WIFEXITED(st) || WEXITSTATUS(st) != 0) {
        fprintf(stderr, "  case %s: FAILED (status %#x)\n", name, st);
        fails++;
    } else {
        printf("  case %s: ok\n", name);
    }
}

static void force_wayland_env(void) { case_force_after_env("SDL_VIDEO_DRIVER", "wayland", "wayland not available", "dummy"); }
static void force_sdl2_env(void) { case_force_after_env("SDL_VIDEODRIVER", "wayland", "wayland not available", "offscreen"); }
static void force_list_env(void) { case_force_after_env("SDL_VIDEO_DRIVER", "wayland,x11", "wayland,x11 not available", "dummy"); }

int main(void) {
    snprintf(g_rundir, sizeof g_rundir, "/tmp/albw_vdt.XXXXXX");
    if (!mkdtemp(g_rundir)) { perror("mkdtemp"); return 1; }
    int v = SDL_GetVersion();
    printf("video_driver_test: SDL %d.%d.%d, %d-bit\n", v / 1000000, v / 1000 % 1000, v % 1000, (int)(8 * sizeof(void *)));
    run("old retry repeats the failure (control)", case_old_retry_repeats_the_failure);
    run("SDL_VIDEO_DRIVER=wayland -> dummy", force_wayland_env);
    run("SDL_VIDEODRIVER=wayland (SDL 2 name) -> offscreen", force_sdl2_env);
    run("SDL_VIDEO_DRIVER=wayland,x11 -> dummy", force_list_env);
    run("automatic choice no longer forced to wayland", case_auto_choice_drops_wayland);
    run("wayland,<next> list falls back inside SDL", case_list_falls_back);
    run("plat_env_set reaches SDL_getenv", case_env_set_reaches_sdl);
    run("gamescope + X display: socket offered on the retry only", case_gamescope_with_x);
    run("gamescope socket only: offered before the first SDL_Init", case_gamescope_socket_only);
    rmdir(g_rundir);
    printf("video_driver_test: %s\n", fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
