/* SDL video driver choice on Linux: forcing a driver for plat_init's second SDL_Init (GitHub #81).
 *
 * SDL 3 reads environment variables through its own copy of the process environment
 * (SDL_GetEnvironment(), taken at the first SDL call), so unsetenv() / setenv() after that point do
 * not reach it. And an environment variable outranks a hint set at normal priority: with
 * SDL_VIDEO_DRIVER=wayland exported (AppRun / run.sh), SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "") fails and
 * the retry asked for Wayland again ("SDL_Init (retry): wayland not available" although X11 worked).
 * These helpers change both copies and set the hint at SDL_HINT_OVERRIDE priority.
 * Header-only so native/platform/test/video_driver_test.c runs the same code against a real libSDL3. */
#pragma once
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdlib.h>

/* setenv() for this process and for SDL's environment copy (e.g. WAYLAND_DISPLAY, which SDL's Wayland
 * driver reads through SDL_getenv before libwayland-client reads it through getenv) */
static inline void plat_env_set(const char *name, const char *value) {
    SDL_Environment *env = SDL_GetEnvironment();
    setenv(name, value, 1);
    if (env) SDL_SetEnvironmentVariable(env, name, value, true);
}

/* gamescope's own Wayland socket (GAMESCOPE_WAYLAND_DISPLAY) as WAYLAND_DISPLAY, when that is empty: SDL's
 * Wayland driver finds a compositor only through WAYLAND_DISPLAY. Before the first SDL_Init only when there
 * is no X display either (the socket is then the only display; with one, X11 is the choice under gamescope:
 * AppRun), on plat_init's retry always. Returns true when it set WAYLAND_DISPLAY. */
static inline bool plat_gamescope_wayland(bool before_first_init) {
    const char *gw = getenv("GAMESCOPE_WAYLAND_DISPLAY"), *wd = getenv("WAYLAND_DISPLAY"), *x = getenv("DISPLAY");
    if (!gw || !*gw || (wd && *wd) || (before_first_init && x && *x)) return false;
    plat_env_set("WAYLAND_DISPLAY", gw);
    return true;
}

/* Drop any video driver named in the environment (SDL_VIDEO_DRIVER and SDL 2's SDL_VIDEODRIVER, which
 * SDL 3 still honours) and choose `drivers` instead: a comma-separated list, "" = SDL's automatic choice.
 * Returns false when SDL refused the hint. */
static inline bool plat_video_driver_force(const char *drivers) {
    static const char *const names[] = {"SDL_VIDEO_DRIVER", "SDL_VIDEODRIVER"};
    SDL_Environment *env = SDL_GetEnvironment();
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        unsetenv(names[i]);
        if (env) SDL_UnsetEnvironmentVariable(env, names[i]);
    }
    return SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, drivers ? drivers : "", SDL_HINT_OVERRIDE);
}
