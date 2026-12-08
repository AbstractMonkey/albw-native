/* Qt frontend input glue (see fe_input.h). */
#include "fe_input.h"
#include "../../platform/input.h"
#include "../../platform/platform.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

static PlatInput in;
static bool keys[SDL_SCANCODE_COUNT];
static int have_pads, touching, touch_x, touch_y;

void fein_config_changed(void) {
    /* input.c compiles keyboard bindings directly in input_load / input_set_config */
}

int fein_init(void) {
    have_pads = SDL_Init(SDL_INIT_GAMEPAD);
    if (!have_pads) fprintf(stderr, "input: SDL gamepad subsystem unavailable (%s): keyboard only\n", SDL_GetError());
    input_set_key_source(keys);
    if (have_pads) input_init();
    else input_load(NULL);
    return have_pads ? 0 : -1;
}

void fein_shutdown(void) {
    input_set_key_source(NULL);
    if (have_pads) {
        input_shutdown();
        SDL_Quit();
    }
}

int fein_have_gamepads(void) { return have_pads; }

void fein_pump(void) {
    if (!have_pads) return;
    SDL_Event e;
    while (SDL_PollEvent(&e)) input_handle_event(&e);
}

void fein_key(int sc, int down) {
    if (sc <= 0 || sc >= SDL_SCANCODE_COUNT) return;
    if (down && !keys[sc]) {
        /* input.c sees the key press too: MENU/QUIT key bindings and "press a key" capture */
        SDL_Event e;
        memset(&e, 0, sizeof e);
        e.type = SDL_EVENT_KEY_DOWN;
        e.key.scancode = (SDL_Scancode)sc;
        e.key.down = true;
        input_handle_event(&e);
    } else if (!down && keys[sc]) {
        SDL_Event e;
        memset(&e, 0, sizeof e);
        e.type = SDL_EVENT_KEY_UP;
        e.key.scancode = (SDL_Scancode)sc;
        input_handle_event(&e);
    }
    keys[sc] = down != 0;
}

void fein_clear_keys(void) {
    memset(keys, 0, sizeof keys);
    input_toggle_reset();
}

void fein_touch(int down, int x, int y) {
    touching = down;
    touch_x = x;
    touch_y = y;
}

int fein_update(void) {
    uint32_t prev = in.held, kb = 0, gp = 0, cp = 0;
    int ok = input_update(&in, &kb, &gp, &cp);   /* Qt keys + controllers (Walk & hold-to-toggle shared) */
    in.touch = touching;
    if (touching) {
        in.touch_x = touch_x;
        in.touch_y = touch_y;
    }
    in.held = kb | gp | cp | (in.touch ? KEY_TOUCH : 0);
    in.down = in.held & ~prev;
    in.up = prev & ~in.held;
    return (ok ? 0 : 1) | (in.menu ? 2 : 0);
}

const struct PlatInput *fein_state(void) { return &in; }

void fein_touch_state(int *t, int *x, int *y) {
    *t = in.touch;
    *x = in.touch_x;
    *y = in.touch_y;
}
