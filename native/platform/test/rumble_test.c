/* Unit tests: rumble mixer (rumble.c) + observers (rumble_hooks.c), SDL mocked.
 *
 *   clang -std=gnu11 -m32|-m64 -Wall -Wextra -Werror -I<SDL3 include> \
 *         native/platform/test/rumble_test.c -lm -o rumble_test && ./rumble_test
 *   (+ -fsanitize=address,undefined on 64-bit; -DRUMBLE_TEST_NO_GAME: no game symbols linked)
 *
 * The SDL functions rumble.c calls are defined here, so no SDL library is linked. */
#define _GNU_SOURCE
#include "../rumble.c"
#include "../rumble_hooks.c"
#include <stdio.h>
#include <sys/mman.h>

/* ------------------------------------------------------------------ SDL mocks */
typedef struct { SDL_Gamepad *pad; uint16_t lo, hi; uint32_t dur; double t; } Call;
static Call g_calls[4096];
static int g_ncalls;
static int g_fail_zero_once;
static bool g_has_rumble = true;
static SDL_JoystickConnectionState g_conn = SDL_JOYSTICK_CONNECTION_WIRED;
static SDL_GamepadType g_type = SDL_GAMEPAD_TYPE_XBOXONE;
static char g_pad_a, g_pad_b;
#define PAD_A ((SDL_Gamepad *)(void *)&g_pad_a)
#define PAD_B ((SDL_Gamepad *)(void *)&g_pad_b)

bool SDL_RumbleGamepad(SDL_Gamepad *g, Uint16 lo, Uint16 hi, Uint32 dur) {
    if (g_ncalls < (int)(sizeof g_calls / sizeof *g_calls)) g_calls[g_ncalls] = (Call){g, lo, hi, dur, rmb.now_ms};
    g_ncalls++;
    if (g_fail_zero_once && lo == 0 && hi == 0) { g_fail_zero_once = 0; return false; }
    return true;
}
SDL_PropertiesID SDL_GetGamepadProperties(SDL_Gamepad *g) { return g ? 7u : 0u; }
bool SDL_GetBooleanProperty(SDL_PropertiesID p, const char *name, bool def) {
    if (p == 7u && !strcmp(name, SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN)) return g_has_rumble;
    return def;
}
SDL_JoystickConnectionState SDL_GetGamepadConnectionState(SDL_Gamepad *g) { return g ? g_conn : SDL_JOYSTICK_CONNECTION_INVALID; }
SDL_GamepadType SDL_GetGamepadType(SDL_Gamepad *g) { return g ? g_type : SDL_GAMEPAD_TYPE_UNKNOWN; }
SDL_InitFlags SDL_WasInit(SDL_InitFlags f) { return f; }

/* ------------------------------------------------------------------ fake game memory */
#ifndef RUMBLE_TEST_NO_GAME
uint32_t data_0070FB60;                 /* strong here: PlayerData instance pointer (guest word) */
uint32_t data_00708998;                 /* strong here: CameraMgr instance pointer (guest word) */
static uint8_t *g_guest;                /* below 4 GiB in both builds */
static void guest_init(void) {
#if UINTPTR_MAX > 0xFFFFFFFFu
    g_guest = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
#else
    g_guest = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#endif
    if (g_guest == MAP_FAILED) { perror("mmap"); exit(2); }
}
static uint32_t gaddr(size_t off) { return (uint32_t)(uintptr_t)(g_guest + off); }
int albw_mem_ss_region(int i, uint8_t **base, uint32_t *committed) {
    if (i != 0 || !g_guest) return -1;
    *base = g_guest;
    *committed = 4096u;
    return 0;
}
#endif

/* ------------------------------------------------------------------ harness */
static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b, e) CHECK(fabs((double)(a) - (double)(b)) <= (e))

static __typeof__(rmb) g_rmb0;
static __typeof__(rmh) g_rmh0;
static void reset_all(void) {
    rmb = g_rmb0;
    rmh = g_rmh0;
    rmh.disabled = 0;
    g_ncalls = 0;
    g_fail_zero_once = 0;
    g_has_rumble = true;
    g_conn = SDL_JOYSTICK_CONNECTION_WIRED;
    g_type = SDL_GAMEPAD_TYPE_XBOXONE;
}
static RumbleDebug dbg(void) { RumbleDebug d; rumble_debug(&d); return d; }
static void ticks(int n, float dt) { for (int i = 0; i < n; i++) rumble_tick(dt); }

static RumblePreset P(float lo, float hi, float dur, uint8_t env, uint8_t bus, uint8_t tier) {
    RumblePreset p = {.low = lo, .high = hi, .dur_lo_ms = lo > 0 ? dur : 0, .dur_hi_ms = hi > 0 ? dur : 0,
                      .env_lo = env, .env_hi = env, .bus = bus, .tier = tier};
    return p;
}
static RumblePreset LOOP(float lo, float hi, uint8_t bus, uint8_t tier) {
    RumblePreset p = P(lo, hi, 1, RUMBLE_ENV_SQUARE, bus, tier);
    p.loop = 1;
    return p;
}

/* ------------------------------------------------------------------ mixer tests */
static void test_curve(void) {
    CHECK(rumble_motor_curve(0.0f, 0.18f, 1.15f) == 0);
    CHECK(rumble_motor_curve(0.005f, 0.18f, 1.15f) == 0);
    CHECK(rumble_motor_curve(-1.0f, 0.18f, 1.15f) == 0);
    CHECK(rumble_motor_curve(NAN, 0.18f, 1.15f) == 0);
    CHECK(rumble_motor_curve(1.0f, 0.18f, 1.15f) == 65535);
    CHECK(rumble_motor_curve(0.02f, 0.18f, 1.15f) >= (uint16_t)(0.18f * 65535.0f));
    CHECK(rumble_motor_curve(0.02f, 0.12f, 1.15f) >= (uint16_t)(0.12f * 65535.0f));
    CHECK(rumble_motor_curve(0.5f, 0.18f, 1.15f) < rumble_motor_curve(0.6f, 0.18f, 1.15f));
}

static void test_levels(void) {
    float g = -1;
    CHECK(!rumble_parse_level("off", &g) && g == 0.0f);
    CHECK(!rumble_parse_level("LOW", &g) && fabsf(g - 0.4f) < 1e-6f);
    CHECK(!rumble_parse_level("medium", &g) && fabsf(g - 0.7f) < 1e-6f);
    CHECK(!rumble_parse_level("high", &g) && g == 1.0f);
    CHECK(!rumble_parse_level("55", &g) && fabsf(g - 0.55f) < 1e-6f);
    CHECK(rumble_parse_level("101", &g) == -1);
    CHECK(rumble_parse_level("loud", &g) == -1);
    CHECK(rumble_parse_level("", &g) == -1);
}

/* gain BEFORE the floor: Low still clears the deadzone, 0 stays 0 */
static void test_gain_before_floor(void) {
    reset_all();
    rumble_set_gamepad(PAD_A);
    rumble_set_level(RUMBLE_LOW);
    RumblePreset p = P(0.2f, 0.0f, 500, RUMBLE_ENV_SQUARE, RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_NORMAL);
    CHECK(rumble_play(&p, 1.0f) != 0);
    ticks(3, 16.0f);                                   /* past the 30 ms kick */
    RumbleDebug d = dbg();
    NEAR(d.mix_lo, 0.08f, 1e-4);
    CHECK(d.sent_lo == rumble_motor_curve(0.08f, 0.18f, 1.15f));
    CHECK(d.sent_lo >= (uint16_t)(0.18f * 65535.0f));  /* above the stall zone */
    CHECK(d.sent_hi == 0);                             /* untouched motor stays 0 */
    rumble_set_level(RUMBLE_OFF);
    CHECK(rumble_play(&p, 1.0f) == 0);                 /* off: nothing new */
    rumble_tick(16.0f);
    CHECK(dbg().sent_lo == 0 && dbg().sent_hi == 0);   /* and the motor goes to 0 */
    CHECK(g_ncalls > 0 && g_calls[g_ncalls - 1].lo == 0 && g_calls[g_ncalls - 1].hi == 0);
}

static void test_kick(void) {
    reset_all();
    rumble_set_gamepad(PAD_A);
    RumblePreset modest = P(0.3f, 0.0f, 300, RUMBLE_ENV_SQUARE, RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_NORMAL);
    rumble_play(&modest, 1.0f);
    CHECK(dbg().kick_lo_ms > 29.0f);
    rumble_tick(16.0f);
    CHECK(dbg().sent_lo == 65535);                     /* overdrive from rest */
    rumble_tick(16.0f);
    CHECK(dbg().sent_lo == 65535);
    rumble_tick(16.0f);
    CHECK(dbg().sent_lo == rumble_motor_curve(0.3f, 0.18f, 1.15f));   /* kick over (30 ms) */
    /* motor already running: a second modest transient gets no kick */
    RumblePreset modest2 = P(0.4f, 0.0f, 300, RUMBLE_ENV_SQUARE, RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_NORMAL);
    rumble_play(&modest2, 1.0f);
    CHECK(dbg().kick_lo_ms == 0.0f);

    /* strong target (>= 0.6): no kick */
    reset_all();
    rumble_set_gamepad(PAD_A);
    RumblePreset strong = P(0.0f, 0.8f, 300, RUMBLE_ENV_SQUARE, RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_NORMAL);
    rumble_play(&strong, 1.0f);
    CHECK(dbg().kick_hi_ms == 0.0f);
    rumble_tick(16.0f);
    CHECK(dbg().sent_hi == rumble_motor_curve(0.8f, 0.12f, 1.15f));

    /* high motor kick is 16 ms */
    reset_all();
    rumble_set_gamepad(PAD_A);
    RumblePreset snap = P(0.0f, 0.3f, 300, RUMBLE_ENV_SQUARE, RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_NORMAL);
    rumble_play(&snap, 1.0f);
    NEAR(dbg().kick_hi_ms, 16.0f, 1e-3);
    rumble_tick(10.0f);
    CHECK(dbg().sent_hi == 65535);
    rumble_tick(10.0f);
    CHECK(dbg().sent_hi == 65535);                     /* 6 ms left at the start of this frame */
    rumble_tick(10.0f);
    CHECK(dbg().sent_hi != 65535);

    /* loops never kick: from rest, nor when resumed after a pause */
    reset_all();
    rumble_set_gamepad(PAD_A);
    rumble_set_sustain(1.0f);
    RumblePreset loop = LOOP(0.3f, 0.0f, RUMBLE_BUS_SUSTAIN, RUMBLE_TIER_SUSTAIN);
    rumble_play(&loop, 1.0f);
    CHECK(dbg().kick_lo_ms == 0.0f);
    rumble_tick(16.0f);
    CHECK(dbg().sent_lo == rumble_motor_curve(0.3f, 0.18f, 1.15f));
    rumble_set_paused(true);
    CHECK(dbg().sent_lo == 0);
    rumble_tick(16.0f);
    rumble_set_paused(false);
    CHECK(dbg().kick_lo_ms == 0.0f);
    for (int i = 0; i < 30; i++) {                     /* fade 150 ms, then a keepalive resend */
        rumble_tick(10.0f);
        CHECK(dbg().sent_lo != 65535);
    }
    CHECK(dbg().sent_lo == rumble_motor_curve(0.3f, 0.18f, 1.15f));   /* faded back to full */
}

static void test_bus_union_and_max(void) {
    reset_all();
    rumble_set_gamepad(PAD_A);
    rumble_set_sustain(1.0f);
    RumblePreset t1 = P(0.3f, 0.0f, 1000, RUMBLE_ENV_SQUARE, RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_SUSTAIN);
    RumblePreset t2 = P(0.5f, 0.0f, 1000, RUMBLE_ENV_SQUARE, RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_SUSTAIN);
    rumble_play(&t1, 1.0f);
    rumble_play(&t2, 1.0f);
    rumble_tick(10.0f);
    NEAR(dbg().mix_lo, 0.5f, 1e-5);                    /* max within a bus */
    RumblePreset s = LOOP(0.5f, 0.0f, RUMBLE_BUS_SUSTAIN, RUMBLE_TIER_SUSTAIN);
    rumble_play(&s, 1.0f);
    rumble_tick(10.0f);
    NEAR(dbg().mix_lo, 0.75f, 1e-5);                   /* 1 - 0.5 * 0.5 */
    RumblePreset a = LOOP(0.5f, 0.0f, RUMBLE_BUS_AMBIENT, RUMBLE_TIER_AMBIENT);
    rumble_play(&a, 1.0f);
    rumble_tick(10.0f);
    NEAR(dbg().mix_lo, 0.875f, 1e-5);                  /* 1 - 0.5^3 */
    rumble_set_sustain(0.6f);                          /* the sustain slider scales S and A only */
    rumble_tick(10.0f);
    NEAR(dbg().mix_lo, 1.0f - 0.5f * 0.7f * 0.7f, 1e-5);
}

static void test_ducking(void) {
    reset_all();
    rumble_set_gamepad(PAD_A);
    rumble_set_sustain(1.0f);
    RumblePreset s = LOOP(0.5f, 0.0f, RUMBLE_BUS_SUSTAIN, RUMBLE_TIER_SUSTAIN);
    rumble_play(&s, 1.0f);
    rumble_tick(10.0f);
    NEAR(dbg().mix_lo, 0.5f, 1e-5);
    RumblePreset hit = P(0.0f, 1.0f, 50, RUMBLE_ENV_SQUARE, RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_CRITICAL);
    rumble_play(&hit, 1.0f);
    rumble_tick(10.0f);
    NEAR(dbg().duck, 0.3f, 1e-6);                      /* instant attack */
    NEAR(dbg().mix_lo, 0.15f, 1e-5);
    ticks(4, 10.0f);                                   /* t = 10..50: the hit's last frame */
    NEAR(dbg().duck, 0.3f, 1e-6);
    rumble_tick(10.0f);                                /* the hit is gone: release starts */
    CHECK(dbg().duck > 0.3f && dbg().duck < 1.0f);
    NEAR(dbg().duck, 0.3f + 0.7f * 10.0f / 120.0f, 1e-4);
    ticks(5, 10.0f);                                   /* 60 ms into the release */
    NEAR(dbg().duck, 0.3f + 0.7f * 0.5f, 1e-4);
    ticks(6, 10.0f);                                   /* 120 ms */
    NEAR(dbg().duck, 1.0f, 1e-5);
    NEAR(dbg().mix_lo, 0.5f, 1e-5);

    /* a tier-1 transient does not duck */
    reset_all();
    rumble_set_gamepad(PAD_A);
    rumble_set_sustain(1.0f);
    rumble_play(&s, 1.0f);
    RumblePreset soft = P(0.0f, 0.5f, 100, RUMBLE_ENV_SQUARE, RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_SUSTAIN);
    rumble_play(&soft, 1.0f);
    rumble_tick(10.0f);
    NEAR(dbg().duck, 1.0f, 1e-6);
}

static void test_cooldown_refresh(void) {
    reset_all();
    rumble_set_gamepad(PAD_A);
    uint32_t h = rumble_play_cue(RUMBLE_CUE_HIT_LIGHT, 0.5f);
    CHECK(h != 0);
    for (int i = 0; i < 6; i++) {                      /* a flurry every 40 ms (cooldown 80) */
        ticks(4, 10.0f);
        uint32_t h2 = rumble_play_cue(RUMBLE_CUE_HIT_LIGHT, i == 2 ? 1.0f : 0.5f);
        CHECK(h2 == h);                                /* merged into the same cue */
        CHECK(dbg().active_voices == 1);
        CHECK(dbg().kick_hi_ms == 0.0f || i == 0);     /* no new kick on a refresh */
    }
    CHECK(rmb.v[0].gain == 1.0f);                      /* the larger gain kept */
    ticks(20, 10.0f);                                  /* cue (150 ms) over, cooldown long past */
    CHECK(dbg().active_voices == 0);
    uint32_t h3 = rumble_play_cue(RUMBLE_CUE_HIT_LIGHT, 0.5f);
    CHECK(h3 != 0 && h3 != h);
    /* within the cooldown with nothing left to refresh: swallowed */
    rumble_stop(h3);
    CHECK(rumble_play_cue(RUMBLE_CUE_HIT_LIGHT, 0.5f) == 0);
}

static void test_rate_limit(SDL_JoystickConnectionState conn, SDL_GamepadType type, double want_ms) {
    reset_all();
    g_conn = conn;
    g_type = type;
    rumble_set_gamepad(PAD_A);
    CHECK(fabs(dbg().min_send_interval_ms - want_ms) < 1e-6);
    int c0 = g_ncalls;
    RumblePreset p = P(0.0f, 1.0f, 1000, RUMBLE_ENV_LINEAR_DECAY, RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_NORMAL);
    rumble_play(&p, 1.0f);
    for (int i = 0; i < 250; i++) rumble_tick(2.0f);   /* a 500 Hz frame loop */
    int n = g_ncalls - c0;
    CHECK(n >= 5);
    CHECK(n <= (int)(500.0 / want_ms) + 2);
    for (int i = c0 + 1; i < g_ncalls; i++) {
        double gap = g_calls[i].t - g_calls[i - 1].t;
        CHECK(gap >= want_ms - 1e-6);                  /* steady updates are throttled */
        CHECK(gap <= 100.0 + 2.0 + 1e-6);              /* keepalive at most every 100 ms */
        CHECK(g_calls[i].dur == 200);
    }
}

static void test_connection_fallback(void) {
    test_rate_limit(SDL_JOYSTICK_CONNECTION_WIRED, SDL_GAMEPAD_TYPE_PS4, 16.0);
    test_rate_limit(SDL_JOYSTICK_CONNECTION_WIRELESS, SDL_GAMEPAD_TYPE_XBOXONE, 30.0);
    test_rate_limit(SDL_JOYSTICK_CONNECTION_UNKNOWN, SDL_GAMEPAD_TYPE_PS4, 30.0);
    test_rate_limit(SDL_JOYSTICK_CONNECTION_UNKNOWN, SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO, 30.0);
    test_rate_limit(SDL_JOYSTICK_CONNECTION_INVALID, SDL_GAMEPAD_TYPE_XBOXONE, 16.0);
}

static void test_onset_floor_and_zeroing(void) {
    /* wired: onset goes out at the 8 ms floor (before the 16 ms steady rate) */
    reset_all();
    rumble_set_gamepad(PAD_A);
    RumblePreset p = P(0.0f, 0.8f, 20, RUMBLE_ENV_SQUARE, RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_NORMAL);
    rumble_play(&p, 1.0f);
    rumble_tick(4.0f);                                 /* 4 ms after the attach zero: onset waits */
    rumble_tick(4.0f);
    int c = g_ncalls;
    CHECK(g_calls[c - 1].hi == rumble_motor_curve(0.8f, 0.12f, 1.15f));
    ticks(4, 4.0f);                                    /* cue over (20 ms): zero at once */
    CHECK(g_ncalls == c + 1 && g_calls[c].lo == 0 && g_calls[c].hi == 0 && g_calls[c].dur == 0);
    c = g_ncalls;
    rumble_play(&p, 1.0f);                             /* restart 4 ms after the zero */
    rumble_tick(4.0f);
    CHECK(g_ncalls == c);                              /* wired onset waits for the 8 ms floor */
    rumble_tick(4.0f);
    CHECK(g_ncalls == c + 1 && g_calls[c].hi != 0);    /* 8 ms: out, before 16 ms */

    /* wireless (Bluetooth): onset respects the 30 ms steady rate too; zeroing stays immediate */
    reset_all();
    g_conn = SDL_JOYSTICK_CONNECTION_WIRELESS;
    rumble_set_gamepad(PAD_A);
    RumblePreset pw = P(0.0f, 0.8f, 45, RUMBLE_ENV_SQUARE, RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_NORMAL);
    rumble_play(&pw, 1.0f);
    ticks(6, 4.0f);                                    /* 24 ms: still held back by Bluetooth 30 ms rate */
    CHECK(g_ncalls == 1);                              /* attach zero only */
    rumble_tick(6.0f);                                 /* 30 ms: onset allowed */
    c = g_ncalls;
    CHECK(c == 2 && g_calls[c - 1].hi == rumble_motor_curve(0.8f, 0.12f, 1.15f));
    ticks(5, 4.0f);                                    /* cue over (+20 ms): zero at once (< 30 ms) */
    CHECK(g_ncalls == c + 1 && g_calls[c].lo == 0 && g_calls[c].hi == 0 && g_calls[c].dur == 0);
    c = g_ncalls;
    rumble_hard_stop(true);                            /* bypass: immediately, no throttle */
    CHECK(g_ncalls == c + 1 && g_calls[c].lo == 0 && g_calls[c].hi == 0 && g_calls[c].dur == 0);
}

static void test_keepalive(void) {
    reset_all();
    rumble_set_gamepad(PAD_A);
    rumble_set_sustain(1.0f);
    int c0 = g_ncalls;
    RumblePreset s = LOOP(0.6f, 0.0f, RUMBLE_BUS_SUSTAIN, RUMBLE_TIER_SUSTAIN);
    rumble_play(&s, 1.0f);
    ticks(35, 10.0f);                                  /* steady for 350 ms */
    int n = g_ncalls - c0;
    CHECK(n >= 4 && n <= 5);                           /* onset + a refresh every 100 ms */
    for (int i = c0; i < g_ncalls; i++) {
        CHECK(g_calls[i].dur == 200);
        CHECK(g_calls[i].lo == rumble_motor_curve(0.6f, 0.18f, 1.15f));
        if (i > c0) CHECK(g_calls[i].t - g_calls[i - 1].t <= 100.0 + 1e-6);
    }
}

static void test_pause_and_lifecycle(void) {
    reset_all();
    rumble_set_gamepad(PAD_A);
    rumble_set_sustain(1.0f);
    RumblePreset s = LOOP(0.5f, 0.0f, RUMBLE_BUS_SUSTAIN, RUMBLE_TIER_SUSTAIN);
    RumblePreset t = P(0.0f, 0.8f, 500, RUMBLE_ENV_SQUARE, RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_NORMAL);
    uint32_t hs = rumble_play(&s, 1.0f), ht = rumble_play(&t, 1.0f);
    rumble_tick(10.0f);
    int c = g_ncalls;
    rumble_set_paused(true);
    CHECK(g_ncalls == c + 1 && g_calls[c].lo == 0 && g_calls[c].hi == 0);
    CHECK(rumble_is_playing(hs) && !rumble_is_playing(ht));   /* loop suspended, transient gone */
    CHECK(rumble_play(&t, 1.0f) == 0);                 /* nothing new while paused */
    ticks(10, 10.0f);
    CHECK(g_ncalls == c + 1);                          /* silent while paused */
    rumble_set_paused(false);
    rumble_tick(10.0f);
    CHECK(dbg().mix_lo > 0.0f && dbg().mix_lo < 0.1f); /* 150 ms fade-in */
    ticks(15, 10.0f);
    NEAR(dbg().mix_lo, 0.5f, 1e-5);
    rumble_hard_stop(false);                           /* keep loops: suspended */
    CHECK(rumble_is_playing(hs));
    rumble_hard_stop(true);
    CHECK(!rumble_is_playing(hs) && dbg().active_voices == 0);

    /* pad switch: the old pad gets its zero, the new one is zeroed on attach */
    reset_all();
    rumble_set_gamepad(PAD_A);
    rumble_play(&t, 1.0f);
    rumble_tick(10.0f);
    c = g_ncalls;
    rumble_set_gamepad(PAD_B);
    CHECK(g_ncalls == c + 2);
    CHECK(g_calls[c].pad == PAD_A && g_calls[c].lo == 0 && g_calls[c].hi == 0);
    CHECK(g_calls[c + 1].pad == PAD_B && g_calls[c + 1].lo == 0 && g_calls[c + 1].hi == 0);
    CHECK(dbg().active_voices == 0);
    rumble_set_gamepad(PAD_B);                         /* same pad: nothing */
    CHECK(g_ncalls == c + 2);
    rumble_set_gamepad(NULL);
    CHECK(g_ncalls == c + 3 && g_calls[c + 2].pad == PAD_B);
    CHECK(!dbg().has_pad);
}

static void test_no_rumble_cap(void) {
    reset_all();
    g_has_rumble = false;
    rumble_set_gamepad(PAD_A);
    CHECK(dbg().has_pad && !dbg().has_rumble);
    rumble_play_cue(RUMBLE_CUE_HIT_HEAVY, 1.0f);
    ticks(30, 10.0f);
    rumble_hard_stop(true);
    rumble_set_gamepad(NULL);
    CHECK(g_ncalls == 0);                              /* never touched */
}

static void test_hitch(void) {
    reset_all();
    rumble_set_gamepad(PAD_A);
    RumblePreset s = LOOP(0.5f, 0.0f, RUMBLE_BUS_SUSTAIN, RUMBLE_TIER_SUSTAIN);
    RumblePreset t = P(0.0f, 0.8f, 90, RUMBLE_ENV_SQUARE, RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_NORMAL);
    uint32_t hs = rumble_play(&s, 1.0f), ht = rumble_play(&t, 1.0f);
    rumble_tick(100.0f);                               /* slow frame: clamped to a 50 ms step */
    CHECK(rumble_is_playing(ht));
    NEAR(rmb.v[1].t_ms, 50.0f, 1e-4);
    rumble_tick(300.0f);                               /* hitch: pre-existing transients dropped */
    CHECK(!rumble_is_playing(ht) && rumble_is_playing(hs));
    CHECK(dbg().mix_hi == 0.0f);
    /* fresh transient started on the current frame (t_ms == 0) survives a hitch while an old one is dropped */
    uint32_t ht_old = rumble_play(&t, 0.6f);
    rumble_tick(10.0f);
    uint32_t ht_new = rumble_play(&t, 0.8f);
    rumble_tick(300.0f);
    CHECK(!rumble_is_playing(ht_old) && rumble_is_playing(ht_new));
    CHECK(dbg().mix_hi > 0.0f);
    rumble_stop(ht_new);
    rumble_tick(NAN);                                  /* garbage dt is harmless */
    rumble_tick(-5.0f);
    CHECK(rumble_is_playing(hs));
}

static void test_preemption(void) {
    reset_all();
    rumble_set_gamepad(PAD_A);
    uint32_t h[RUMBLE_MAX_VOICES];
    for (int i = 0; i < RUMBLE_MAX_VOICES; i++) {
        RumblePreset s = LOOP(0.1f + 0.05f * (float)i, 0.0f, RUMBLE_BUS_SUSTAIN, RUMBLE_TIER_SUSTAIN);
        h[i] = rumble_play(&s, 1.0f);
        CHECK(h[i] != 0);
    }
    rumble_tick(10.0f);
    RumblePreset hit = P(0.0f, 0.9f, 200, RUMBLE_ENV_SQUARE, RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_CRITICAL);
    CHECK(rumble_play(&hit, 1.0f) != 0);
    CHECK(!rumble_is_playing(h[0]));                   /* the quietest lowest-tier voice went */
    for (int i = 1; i < RUMBLE_MAX_VOICES; i++) CHECK(rumble_is_playing(h[i]));
    /* equal tier and level: the oldest goes */
    reset_all();
    rumble_set_gamepad(PAD_A);
    RumblePreset same = LOOP(0.3f, 0.0f, RUMBLE_BUS_SUSTAIN, RUMBLE_TIER_SUSTAIN);
    for (int i = 0; i < RUMBLE_MAX_VOICES; i++) {
        h[i] = rumble_play(&same, 1.0f);
        rumble_tick(10.0f);
    }
    CHECK(rumble_play(&same, 1.0f) != 0);
    CHECK(!rumble_is_playing(h[0]) && rumble_is_playing(h[1]));
    /* all busy with higher tiers: a low-tier cue gets nothing */
    reset_all();
    rumble_set_gamepad(PAD_A);
    for (int i = 0; i < RUMBLE_MAX_VOICES; i++) {
        RumblePreset c = LOOP(0.0f, 0.5f, RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_CRITICAL);
        rumble_play(&c, 1.0f);
    }
    CHECK(rumble_play(&same, 1.0f) == 0);
}

/* ------------------------------------------------------------------ hook tests */
static RumbleHooksSample S(int action, int hp) { return (RumbleHooksSample){1, action, hp, -1.0f, 0}; }
static RumbleHooksSample SM(int action, int hp, int max_hp) { return (RumbleHooksSample){1, action, hp, -1.0f, max_hp}; }
static void feed(RumbleHooksSample s, int frames) {
    for (int i = 0; i < frames; i++) {
        rumble_hooks_observe(&s, 16.0f);
        rumble_tick(16.0f);
    }
}
static RumbleHooksStats stats(void) { RumbleHooksStats s; rumble_hooks_stats(&s); return s; }
enum { WAIT = 0, DMG_NORMAL_F = 0x0B, DMG_MIDDLE_F = 0x0D, DMG_BIG_F = 0x0F, DMG_TORNADE = 0x1A,
       DMG_TORNADE_WAIT = 0x1B, DMG_BIRIBIRI = 0x15, DMG_PIYORI = 0x16, DMG_SHIELD = 0x27,
       DMG_SCENE_CHANGE = 0x28, DIE_BEFORE = 0x98, DIE_ANM = 0x99, RESURGE = 0x9A };

static void hooks_start(void) {
    reset_all();
    rumble_set_gamepad(PAD_A);
    rumble_hooks_reset();
    feed(S(WAIT, 24), 40);                             /* past the 500 ms grace */
}

static void test_hooks_classes(void) {
    CHECK(rumble_hooks_action_hit_kind(DMG_NORMAL_F) == RUMBLE_HIT_LIGHT);
    CHECK(rumble_hooks_action_hit_kind(DMG_MIDDLE_F) == RUMBLE_HIT_HEAVY);
    CHECK(rumble_hooks_action_hit_kind(DMG_BIG_F) == RUMBLE_HIT_HEAVY);
    CHECK(rumble_hooks_action_hit_kind(DMG_BIRIBIRI) == RUMBLE_HIT_ELEMENT);
    CHECK(rumble_hooks_action_hit_kind(DMG_SHIELD) == RUMBLE_HIT_GUARD);
    CHECK(rumble_hooks_action_hit_kind(DMG_TORNADE_WAIT) == RUMBLE_HIT_NONE);
    CHECK(rumble_hooks_action_hit_kind(DMG_SCENE_CHANGE) == RUMBLE_HIT_NONE);
    CHECK(rumble_hooks_action_hit_kind(WAIT) == RUMBLE_HIT_NONE);
    CHECK(rumble_hooks_action_hit_kind(0x44) == RUMBLE_HIT_NONE);      /* DashWait */
    CHECK(rumble_hooks_action_is_death(DIE_BEFORE) && rumble_hooks_action_is_death(DIE_ANM));
    CHECK(!rumble_hooks_action_is_death(RESURGE));
}

static void test_hooks_damage(void) {
    hooks_start();
    CHECK(stats().hits_light == 0 && dbg().active_voices == 0);
    feed(S(DMG_NORMAL_F, 24), 1);                      /* light hit */
    CHECK(stats().hits_light == 1 && stats().hits_heavy == 0);
    CHECK(dbg().mix_hi > 0.0f);
    feed(S(DMG_NORMAL_F, 24), 10);                     /* staying in the action: once */
    CHECK(stats().hits_light == 1);
    feed(S(WAIT, 24), 20);
    feed(S(DMG_BIG_F, 24), 1);                         /* heavy hit: Tier 3, ducks */
    CHECK(stats().hits_heavy == 1);
    CHECK(dbg().mix_lo > 0.5f && dbg().duck == 0.3f);
    feed(S(WAIT, 24), 30);
    /* a heavier hit while already in a light damage action upgrades */
    feed(S(DMG_NORMAL_F, 24), 2);
    feed(S(DMG_MIDDLE_F, 24), 1);
    CHECK(stats().hits_light == 2 && stats().hits_heavy == 2);
    feed(S(DMG_TORNADE, 24), 1);                       /* heavy -> heavy: no repeat */
    feed(S(DMG_TORNADE_WAIT, 24), 1);
    CHECK(stats().hits_heavy == 2);
    feed(S(WAIT, 24), 30);
    feed(S(DMG_BIRIBIRI, 24), 1);
    feed(S(WAIT, 24), 30);
    feed(S(DMG_SHIELD, 24), 1);
    CHECK(stats().hits_element == 1 && stats().guards == 1);
    feed(S(WAIT, 24), 30);
    feed(S(DMG_SCENE_CHANGE, 24), 5);                  /* transitions never rumble */
    CHECK(stats().hits_light == 2 && stats().hits_heavy == 2);
}

static void test_hooks_hp(void) {
    hooks_start();
    feed(S(WAIT, 22), 1);                              /* half a heart: light */
    CHECK(stats().hits_light == 1 && stats().hits_heavy == 0);
    feed(S(WAIT, 22), 30);
    feed(S(WAIT, 10), 1);                              /* 3 hearts at once: heavy */
    CHECK(stats().hits_heavy == 1);
    feed(S(WAIT, 10), 30);
    feed(S(WAIT, 24), 5);                              /* healing never rumbles */
    CHECK(stats().hits_light == 1 && stats().hits_heavy == 1);
    /* action + HP of the same hit merge into one */
    feed(S(DMG_NORMAL_F, 22), 1);
    CHECK(stats().hits_light == 2);
    feed(S(DMG_NORMAL_F, 20), 1);                      /* HP lands a frame later: still merged */
    CHECK(stats().hits_light == 2);
    feed(S(WAIT, 20), 30);
    feed(S(WAIT, 0), 1);                               /* to 0: KO */
    CHECK(stats().deaths == 1);
}

static void test_hooks_death(void) {
    hooks_start();
    feed(S(DIE_BEFORE, 0), 1);
    CHECK(stats().deaths == 1);
    CHECK(dbg().duck == 0.3f && dbg().mix_lo > 0.9f);  /* KO: full low motor, ducking the rest */
    feed(S(DIE_ANM, 0), 10);                           /* the rest of the death: once */
    CHECK(stats().deaths == 1);
    feed(S(DIE_ANM, 0), 60);                           /* 1 s fade, then hard zero */
    CHECK(dbg().active_voices == 0 && dbg().sent_lo == 0 && dbg().sent_hi == 0);
    feed(S(RESURGE, 24), 10);                          /* fairy */
    feed(S(WAIT, 24), 70);
    feed(S(DIE_BEFORE, 0), 1);                         /* a second death later counts again */
    CHECK(stats().deaths == 2);
}

static void test_hooks_reset(void) {
    hooks_start();
    /* a save state loaded mid-hit with less HP: nothing */
    rumble_hooks_reset();
    feed(S(DMG_BIG_F, 4), 1);
    feed(S(DMG_BIG_F, 4), 40);
    feed(S(WAIT, 4), 10);
    CHECK(stats().hits_light == 0 && stats().hits_heavy == 0 && stats().deaths == 0);
    CHECK(dbg().active_voices == 0);
    /* state flicker inside the grace window after a reset: still only a re-baseline, even with large dt */
    rumble_hooks_reset();
    feed(S(WAIT, 24), 3);
    rumble_hooks_observe(&(RumbleHooksSample){1, DMG_NORMAL_F, 24, -1.0f, 0}, 500.0f);   /* clamped to 50 ms */
    feed(S(DMG_NORMAL_F, 8), 3);
    feed(S(DIE_BEFORE, 0), 3);
    CHECK(stats().hits_light == 0 && stats().hits_heavy == 0 && stats().deaths == 0);
    feed(S(WAIT, 24), 40);
    feed(S(DMG_NORMAL_F, 22), 1);                      /* afterwards it works again */
    CHECK(stats().hits_light == 1);
    /* no player for a while (loading): the next player only re-baselines */
    feed(S(WAIT, 22), 30);
    RumbleHooksSample none = {0, -1, -1, -1.0f, -1};
    feed(none, 5);
    feed(S(WAIT, 6), 1);
    CHECK(stats().hits_light == 1 && stats().hits_heavy == 0);
    CHECK(stats().rebaselines >= 1);
}

static float g_q;
static float quake_probe(void) { return g_q; }

static void test_hooks_quake(void) {
    hooks_start();
    rumble_hooks_camera_quake(0.1f, 300.0f);           /* below threshold: idle / walking noise */
    rumble_hooks_camera_quake(NAN, 300.0f);
    CHECK(stats().quakes_filtered == 2 && stats().quake_impulses == 0);
    CHECK(dbg().active_voices == 0);
    rumble_hooks_camera_quake(0.5f, 200.0f);
    CHECK(stats().quake_impulses == 1 && stats().quake_tremors == 0);
    feed(S(WAIT, 24), 40);
    rumble_hooks_camera_quake(0.7f, 1000.0f);          /* long shake: impulse + tremor */
    CHECK(stats().quake_impulses == 2 && stats().quake_tremors == 1);
    CHECK(rumble_is_playing(rmh.tremor));
    feed(S(WAIT, 24), 70);                             /* ~1.1 s later the tremor stops */
    CHECK(rmh.tremor == 0);
    CHECK(dbg().active_voices == 0);

    /* polled level */
    hooks_start();
    rumble_hooks_set_quake_probe(quake_probe);
    RumbleHooksSample s;
    for (int i = 0; i < 60; i++) {                     /* walking bob: 0.04..0.12 */
        g_q = 0.08f + 0.04f * sinf((float)i * 0.7f);
        rumble_hooks_read_game(&s);
        s.valid = 1, s.action = WAIT, s.hp = 24;
        rumble_hooks_observe(&s, 16.0f);
        rumble_tick(16.0f);
    }
    CHECK(stats().quake_impulses == 0 && stats().quake_tremors == 0 && dbg().active_voices == 0);
    g_q = 0.5f;                                        /* slam */
    rumble_hooks_read_game(&s);
    NEAR(s.quake, 0.5f, 1e-6);
    s.valid = 1, s.action = WAIT, s.hp = 24;
    rumble_hooks_observe(&s, 16.0f);
    CHECK(stats().quake_impulses == 1);
    g_q = 0.4f;                                        /* held: tremor after 250 ms */
    for (int i = 0; i < 20; i++) {
        rumble_hooks_read_game(&s);
        s.valid = 1, s.action = WAIT, s.hp = 24;
        rumble_hooks_observe(&s, 16.0f);
        rumble_tick(16.0f);
    }
    CHECK(stats().quake_impulses == 1 && stats().quake_tremors == 1 && rumble_is_playing(rmh.tremor));
    g_q = 0.1f;                                        /* calm: stops */
    rumble_hooks_read_game(&s);
    s.valid = 1, s.action = WAIT, s.hp = 24;
    rumble_hooks_observe(&s, 16.0f);
    CHECK(rmh.tremor == 0);

    /* 4 s polled tremor safety cap: must stop and stay spent until q < 0.15 */
    g_q = 0.45f;
    for (int i = 0; i < 20; i++) {
        rumble_hooks_read_game(&s);
        s.valid = 1, s.action = WAIT, s.hp = 24;
        rumble_hooks_observe(&s, 16.0f);
        rumble_tick(16.0f);
    }
    uint32_t capped_h = rmh.tremor;
    CHECK(capped_h != 0 && rumble_is_playing(capped_h));
    for (int i = 0; i < 280; i++) {                    /* ~4.5 s while still >= 0.30 */
        rumble_hooks_read_game(&s);
        s.valid = 1, s.action = WAIT, s.hp = 24;
        rumble_hooks_observe(&s, 16.0f);
        rumble_tick(16.0f);
    }
    CHECK(rmh.tremor == 0 && !rumble_is_playing(capped_h) && rmh.tremor_spent == 1);
    CHECK(stats().quake_tremors == 2);
    g_q = 0.10f;                                       /* drop below 0.15 re-arms */
    rumble_hooks_read_game(&s);
    s.valid = 1, s.action = WAIT, s.hp = 24;
    rumble_hooks_observe(&s, 16.0f);
    CHECK(rmh.tremor_spent == 0);

    /* preset 4 damage-path dedup: quake impulse suppressed during player damage action */
    hooks_start();
    rumble_hooks_set_quake_probe(quake_probe);
    g_q = 0.6f;
    rumble_hooks_read_game(&s);
    s.valid = 1, s.action = DMG_NORMAL_F, s.hp = 22;
    rumble_hooks_observe(&s, 16.0f);
    rumble_tick(16.0f);
    CHECK(stats().hits_light == 1 && stats().quake_impulses == 0);
    rumble_hooks_set_quake_probe(NULL);
}

static void test_hooks_read_game(void) {
    reset_all();
    RumbleHooksSample s;
#ifdef RUMBLE_TEST_NO_GAME
    CHECK(&data_0070FB60 == NULL && &data_00708998 == NULL);
    CHECK(rumble_hooks_read_game(&s) == 0 && s.action == -1 && s.hp == -1 && s.max_hp == -1 && s.quake < 0.0f);
    CHECK(albw_rumble_player_hp() == -1 && albw_rumble_player_max_hp() == -1 && albw_camera_quake_level() < 0.0f);
    rumble_hooks_reset();
    for (int i = 0; i < 100; i++) rumble_hooks_tick(16.0f);   /* harmless without the game */
    CHECK(stats().hits_light + stats().hits_heavy + stats().deaths == 0);
#else
    guest_init();
    data_0070FB60 = 0;
    data_00708998 = 0;
    CHECK(rumble_hooks_read_game(&s) == 0);            /* no PlayerData yet */
    uint32_t root = gaddr(0x100), act = gaddr(0x200), actor = gaddr(0x300);
    data_0070FB60 = root;
    CHECK(rumble_hooks_read_game(&s) == 0);            /* no action object yet */
    memcpy(g_guest + 0x100 + 0x14, &act, 4);
    memcpy(g_guest + 0x100 + 0x10, &actor, 4);
    g_guest[0x300 + 0x598] = 24;
    g_guest[0x300 + 0x599] = 48;                       /* 12 max hearts = 0x30 quarter-hearts */
    int16_t id = DMG_BIG_F;
    memcpy(g_guest + 0x200 + 0x42, &id, 2);
    CHECK(rumble_hooks_read_game(&s) == 1 && s.action == DMG_BIG_F && s.hp == 24 && s.max_hp == 48 && s.quake < 0.0f);
    CHECK(albw_rumble_player_max_hp() == 48);
    g_guest[0x300 + 0x598] = 80;                       /* hp > max_hp: rejected */
    CHECK(albw_rumble_player_hp() == -1);
    g_guest[0x300 + 0x599] = 0x0B;                     /* max_hp < 0x0C: rejected */
    CHECK(albw_rumble_player_max_hp() == -1);
    g_guest[0x300 + 0x599] = 0x51;                     /* max_hp > 0x50: rejected */
    CHECK(albw_rumble_player_max_hp() == -1);
    g_guest[0x300 + 0x598] = 24;
    g_guest[0x300 + 0x599] = 48;

    /* CameraMgr -> +0x18 ctrl -> +0x184 CameraQuake */
    uint32_t cam_mgr = gaddr(0x800), cam_ctrl = gaddr(0x880), cam_q = gaddr(0xB00);
    memset(g_guest + 0x800, 0, 0x800);
    data_00708998 = cam_mgr;
    memcpy(g_guest + 0x800 + 0x18, &cam_ctrl, 4);
    memcpy(g_guest + 0x880 + 0x184, &cam_q, 4);
    CHECK(fabsf(albw_camera_quake_level()) < 1e-6f);   /* valid & idle = 0.0f */
    g_guest[0xB00 + 0x10] = 3;                         /* slots 0 and 1 active */
    uint16_t tot0 = 40, rem0 = 20, dly0 = 0;
    float amp0 = -0.50f;                               /* |-0.50| * (20/40) / 0.50 = 0.50 */
    memcpy(g_guest + 0xB00 + 0x14 + 0x00, &tot0, 2);
    memcpy(g_guest + 0xB00 + 0x14 + 0x04, &amp0, 4);
    memcpy(g_guest + 0xB00 + 0x14 + 0x10, &rem0, 2);
    memcpy(g_guest + 0xB00 + 0x14 + 0x12, &dly0, 2);
    uint16_t tot1 = 25, rem1 = 25, dly1 = 2;           /* delayed slot ignored until dly_left == 0 */
    float amp1 = 0.90f;
    memcpy(g_guest + 0xB00 + 0x2C + 0x00, &tot1, 2);
    memcpy(g_guest + 0xB00 + 0x2C + 0x04, &amp1, 4);
    memcpy(g_guest + 0xB00 + 0x2C + 0x10, &rem1, 2);
    memcpy(g_guest + 0xB00 + 0x2C + 0x12, &dly1, 2);
    NEAR(albw_camera_quake_level(), 0.50f, 1e-5);
    dly1 = 0;
    memcpy(g_guest + 0xB00 + 0x2C + 0x12, &dly1, 2);
    NEAR(albw_camera_quake_level(), 1.00f, 1e-5);      /* 0.90 / 0.50 clamped to 1.0 */
    data_00708998 = 0;

    id = 178;                                          /* out of the table: not trusted */
    memcpy(g_guest + 0x200 + 0x42, &id, 2);
    CHECK(rumble_hooks_read_game(&s) == 0);
    id = -1;
    memcpy(g_guest + 0x200 + 0x42, &id, 2);
    CHECK(rumble_hooks_read_game(&s) == 0);
    /* end to end through rumble_hooks_tick */
    rumble_set_gamepad(PAD_A);
    rumble_hooks_reset();
    id = WAIT;
    memcpy(g_guest + 0x200 + 0x42, &id, 2);
    for (int i = 0; i < 40; i++) rumble_hooks_tick(16.0f), rumble_tick(16.0f);
    id = DMG_NORMAL_F;
    memcpy(g_guest + 0x200 + 0x42, &id, 2);
    rumble_hooks_tick(16.0f);
    rumble_tick(16.0f);
    CHECK(stats().hits_light == 1 && dbg().sent_hi > 0);
    rmh.disabled = 1;                                  /* ALBW_RUMBLE_HOOKS=0 */
    id = DIE_BEFORE;
    memcpy(g_guest + 0x200 + 0x42, &id, 2);
    rumble_hooks_tick(16.0f);
    CHECK(stats().deaths == 0);
    rmh.disabled = 0;

    /* out-of-bounds / boundary-straddling guest pointers are rejected by albw_mem_ss_region */
    data_0070FB60 = 0x12345678u;
    CHECK(rumble_hooks_read_game(&s) == 0);
    data_0070FB60 = gaddr(4096 - 4);
    CHECK(rumble_hooks_read_game(&s) == 0);
    data_0070FB60 = root;
    act = gaddr(4096 - 10);
    memcpy(g_guest + 0x100 + 0x14, &act, 4);
    CHECK(rumble_hooks_read_game(&s) == 0);
    data_0070FB60 = 0;
#endif
}

static void test_wave3c_presets_feathering_and_p1(void) {
    CHECK(RUMBLE_CUE_COUNT == 20);
    for (int c = 0; c < RUMBLE_CUE_COUNT; c++) {
        const RumblePreset *p = rumble_preset((RumbleCue)c);
        CHECK(p != NULL && (p->dur_lo_ms > 0.0f || p->dur_hi_ms > 0.0f));
        CHECK(p->cat == (uint8_t)(c + 1));
    }

    /* damage feathering monotonicity: 1/4 < 1/2 < 1 < 1.5 <= 1.75 (light), 1/2 < 1 < 2 < 4 (heavy) */
    float l1 = rumble_hooks_damage_gain(RUMBLE_HIT_LIGHT, 1);
    float l2 = rumble_hooks_damage_gain(RUMBLE_HIT_LIGHT, 2);
    float l4 = rumble_hooks_damage_gain(RUMBLE_HIT_LIGHT, 4);
    float l7 = rumble_hooks_damage_gain(RUMBLE_HIT_LIGHT, 7);
    CHECK(l1 < l2 && l2 < l4 && l4 < l7 && fabsf(l7 - 1.0f) < 1e-6f);
    float h2 = rumble_hooks_damage_gain(RUMBLE_HIT_HEAVY, 2);
    float h8 = rumble_hooks_damage_gain(RUMBLE_HIT_HEAVY, 8);
    float h16 = rumble_hooks_damage_gain(RUMBLE_HIT_HEAVY, 16);
    CHECK(h2 < h8 && h8 < h16 && fabsf(h16 - 1.0f) < 1e-6f);
    CHECK(rumble_hooks_damage_gain(RUMBLE_HIT_GUARD, 4) == 1.0f);

    /* action-edge cues & negative locomotion exclusions */
    float g = 0.0f;
    CHECK(rumble_hooks_action_event_cue(0x06, &g) == RUMBLE_CUE_IMPACT_HEAVY && g > 0.9f);
    CHECK(rumble_hooks_action_event_cue(0x2F, &g) == RUMBLE_CUE_SPIN_ATTACK && g == 1.0f);
    CHECK(rumble_hooks_action_event_cue(0x69, &g) == RUMBLE_CUE_MERGE_TICK && g == 1.0f);
    CHECK(rumble_hooks_action_event_cue(0x7C, &g) == RUMBLE_CUE_CHEST_OPEN && g == 1.0f);
    CHECK(rumble_hooks_action_event_cue(0x84, &g) == RUMBLE_CUE_PORTAL_SWELL);
    CHECK(rumble_hooks_action_event_cue(0x00, &g) == -1);
    CHECK(rumble_hooks_action_event_cue(0x07, &g) == -1);
    CHECK(rumble_hooks_action_event_cue(0x2A, &g) == -1);
    CHECK(rumble_hooks_action_event_cue(0x44, &g) == -1);
    CHECK(rumble_hooks_action_event_cue(0x74, &g) == -1);

    hooks_start();
    feed((RumbleHooksSample){1, 0x2F, 24, 0.0f, 0}, 1);
    CHECK(stats().action_events == 1);
    feed((RumbleHooksSample){1, 0x2F, 24, 0.0f, 0}, 10); /* holding action does not re-fire */
    CHECK(stats().action_events == 1);

    /* SFX allowlist, denylist, grace discard, and SPSC drain */
    CHECK(rumble_hooks_sfx_match("SE_EN_BOSS_LAST_DAMAGE", &g) == RUMBLE_CUE_BOSS_FINAL_HIT);
    CHECK(rumble_hooks_sfx_match("SE_BombS_EXPLOSION", &g) == RUMBLE_CUE_EXPLOSION);
    CHECK(rumble_hooks_sfx_match("SE_PL_Sword_SWING_360", &g) == RUMBLE_CUE_SPIN_ATTACK);
    CHECK(rumble_hooks_sfx_match("SE_EN_DAMAGE", &g) == RUMBLE_CUE_HIT_CONFIRM);
    CHECK(rumble_hooks_sfx_match("SE_PL_HookShot_SHOT", &g) == RUMBLE_CUE_SHOT_KICK);
    CHECK(rumble_hooks_sfx_match("SE_ENV_WIND", &g) == -1);
    CHECK(rumble_hooks_sfx_match("SE_PL_DASH_FOOTSTEPS", &g) == -1);
    CHECK(rumble_hooks_sfx_match("SE_S_HART_WARNING", &g) == -1);
    CHECK(rumble_hooks_sfx_match("SE_S_DECIDE", &g) == -1);
    CHECK(rumble_hooks_sfx_match("SE_EN_DAMAGE_VOICE", &g) == -1);

    rumble_hooks_sfx_name("SE_BombL_EXPLOSION");
    rumble_hooks_sfx_name("SE_PL_DASH_FOOTSTEPS");
    rumble_hooks_sfx_name("SE_EN_DAMAGE");
    feed((RumbleHooksSample){1, 0x00, 24, 0.0f, 0}, 1);
    CHECK(stats().sfx_cues == 2);

    /* SFX queued during reset / grace are discarded */
    rumble_hooks_reset();
    rumble_hooks_sfx_name("SE_BombL_EXPLOSION");
    rumble_hooks_observe(&(RumbleHooksSample){1, 0x00, 24, 0.0f, 0}, 16.0f);
    CHECK(stats().sfx_cues == 2);
}

/* peak mixed output over ~1 s after one effect-sound label reaches the observer */
static void sfx_peak(const char *label, float *lo, float *hi) {
    *lo = *hi = 0.0f;
    rumble_hooks_sfx_name(label);
    for (int i = 0; i < 64; i++) {
        feed((RumbleHooksSample){1, 0x00, 24, 0.0f, 0}, 1);
        RumbleDebug d = dbg();
        if (d.mix_lo > *lo) *lo = d.mix_lo;
        if (d.mix_hi > *hi) *hi = d.mix_hi;
    }
}

static void test_boulder_break(void) {
    /* thrown giant boulder (MassRockL / ObjRockL) shatters: SE_RockL_BREAK is an EXPLOSION boom at 0.95 */
    float g = 9.0f;
    CHECK(rumble_hooks_sfx_match("SE_RockL_BREAK", &g) == RUMBLE_CUE_EXPLOSION && g == 0.95f);
    g = 9.0f;
    CHECK(rumble_hooks_sfx_match("SE_Rock_BREAK", &g) == RUMBLE_CUE_IMPACT_HEAVY && g == 0.85f);
    float gb = 0.0f;
    CHECK(rumble_hooks_sfx_match("SE_BombL_EXPLOSION", &gb) == RUMBLE_CUE_EXPLOSION && gb == 1.00f);
    CHECK(rumble_hooks_sfx_match("SE_RockL_BREAK", &g) == RUMBLE_CUE_EXPLOSION && g < gb);

    /* end to end: the queued label fires one EXPLOSION through the observer */
    hooks_start();
    uint32_t n0 = stats().sfx_cues;
    float boulder_lo, boulder_hi;
    sfx_peak("SE_RockL_BREAK", &boulder_lo, &boulder_hi);
    CHECK(stats().sfx_cues == n0 + 1);
    NEAR(boulder_lo, 1.00f * 0.95f, 1e-3);
    NEAR(boulder_hi, 0.75f * 0.95f, 1e-3);

    /* a fresh observer: a plain thrown rock peaks below the boulder on both motors */
    hooks_start();
    n0 = stats().sfx_cues;
    float rock_lo, rock_hi;
    sfx_peak("SE_Rock_BREAK", &rock_lo, &rock_hi);
    CHECK(stats().sfx_cues == n0 + 1);
    CHECK(boulder_lo > rock_lo && boulder_hi > rock_hi);
}

static void test_bug1_element_vs_hp(void) {
    /* Same-frame DMG_BIRIBIRI + 4 qh drop fires HIT_ELEMENT (not HIT_LIGHT) with feathering */
    hooks_start();
    feed(S(DMG_BIRIBIRI, 20), 1);                      /* drop = 4 qh */
    CHECK(stats().hits_element == 1 && stats().hits_light == 0 && stats().hits_heavy == 0);
    float expected_gain = rumble_hooks_damage_gain(RUMBLE_HIT_ELEMENT, 4);
    NEAR(dbg().mix_lo, 0.35f * expected_gain, 1e-4);
    NEAR(dbg().mix_hi, 0.80f * expected_gain, 1e-4);

    /* Same-frame DMG_BIRIBIRI + 8 qh drop upgrades to HIT_HEAVY */
    feed(S(WAIT, 20), 40);
    feed(S(DMG_BIRIBIRI, 12), 1);                      /* drop = 8 qh (>= RMH_HEAVY_DROP) */
    CHECK(stats().hits_heavy == 1 && stats().hits_element == 1 && stats().hits_light == 0);

    /* Lagged HP-only drop: DMG_BIRIBIRI (0 qh) followed 16 ms later by 2 qh drop refreshes ELEMENT without HIT_LIGHT */
    hooks_start();
    feed(S(DMG_BIRIBIRI, 24), 1);
    CHECK(stats().hits_element == 1 && stats().hits_light == 0);
    feed(S(DMG_BIRIBIRI, 22), 1);                      /* 16 ms later, drop = 2 qh */
    CHECK(stats().hits_element == 1 && stats().hits_light == 0 && stats().hits_heavy == 0);
    CHECK(dbg().active_voices == 1 && rmb.v[0].p.cat == RMB_CAT_ELEMENT);
    /* Lagged larger drop (6 qh) refreshes ELEMENT gain upward without firing HIT_LIGHT */
    feed(S(DMG_BIRIBIRI, 16), 1);                      /* 32 ms later, drop = 6 qh */
    CHECK(stats().hits_element == 1 && stats().hits_light == 0 && stats().hits_heavy == 0);
    NEAR(rmb.v[0].gain, rumble_hooks_damage_gain(RUMBLE_HIT_ELEMENT, 6), 1e-4);

    /* Lagged heavy HP-only drop (>= 8 qh) after DMG_BIRIBIRI still upgrades to HIT_HEAVY */
    hooks_start();
    feed(S(DMG_BIRIBIRI, 24), 1);
    feed(S(DMG_BIRIBIRI, 16), 1);                      /* 16 ms later, drop = 8 qh */
    CHECK(stats().hits_element == 1 && stats().hits_heavy == 1 && stats().hits_light == 0);

    /* Genuine subsequent DMG_NORMAL_F action within 200 ms of DMG_BIRIBIRI still upgrades Element -> Light */
    hooks_start();
    feed(S(DMG_BIRIBIRI, 24), 1);
    feed(S(DMG_NORMAL_F, 22), 1);
    CHECK(stats().hits_element == 1 && stats().hits_light == 1);

    /* Same-frame DMG_SHIELD + 4 qh drop fires HIT_LIGHT (not GUARD); 0 qh fires GUARD */
    hooks_start();
    feed(S(DMG_SHIELD, 20), 1);
    CHECK(stats().hits_light == 1 && stats().guards == 0);
    feed(S(WAIT, 20), 40);
    feed(S(DMG_SHIELD, 20), 1);
    CHECK(stats().guards == 1 && stats().hits_light == 1);

    /* Same-frame DMG_SHIELD + >= 8 qh drop upgrades to HIT_HEAVY (not GUARD or HIT_LIGHT) */
    hooks_start();
    feed(S(DMG_SHIELD, 16), 1);                        /* drop = 8 qh */
    CHECK(stats().hits_heavy == 1 && stats().guards == 0 && stats().hits_light == 0);

    /* LIGHT -> ELEMENT transition (DMG_PIYORI -> DMG_BIRIBIRI after 200 ms merge window) classifies as ELEMENT */
    hooks_start();
    feed(S(DMG_PIYORI, 24), 1);
    CHECK(stats().hits_light == 1 && stats().hits_element == 0);
    feed(S(DMG_PIYORI, 24), 15);                       /* +240 ms: past 200 ms merge window */
    feed(S(DMG_BIRIBIRI, 22), 1);                      /* drop = 2 qh: must fire ELEMENT, not HP-only LIGHT */
    CHECK(stats().hits_element == 1 && stats().hits_light == 1 && stats().hits_heavy == 0);

    /* LIGHT -> ELEMENT inside the 200 ms merge window: merged cleanly by rmh_hit() */
    hooks_start();
    feed(S(DMG_PIYORI, 24), 1);
    CHECK(stats().hits_light == 1 && stats().hits_element == 0);
    feed(S(DMG_BIRIBIRI, 22), 1);                      /* +16 ms (< 200 ms): weaker than LIGHT -> merged */
    CHECK(stats().hits_light == 1 && stats().hits_element == 0);

    /* Late HP drop at t = 150 ms after ELEMENT (past 120 ms voice dur, inside 200 ms merge & 500 ms cooldown) */
    hooks_start();
    feed(S(DMG_BIRIBIRI, 24), 1);
    CHECK(stats().hits_element == 1 && stats().hits_light == 0);
    for (int i = 0; i < 9; i++) {                      /* +135 ms */
        RumbleHooksSample s = S(DMG_BIRIBIRI, 24);
        rumble_hooks_observe(&s, 15.0f);
        rumble_tick(15.0f);
    }
    {
        RumbleHooksSample s = S(DMG_BIRIBIRI, 22);     /* +150 ms total, drop = 2 qh */
        rumble_hooks_observe(&s, 15.0f);
        rumble_tick(15.0f);
    }
    CHECK(stats().hits_element == 1 && stats().hits_light == 0 && stats().hits_heavy == 0);
    CHECK(dbg().active_voices == 0);
}

static void test_bug2_ramp_up_no_kick(void) {
    /* PORTAL_SWELL: both motors RAMP_UP -> never arms kick_lo_ms or kick_hi_ms across first 40 ms */
    reset_all();
    rumble_set_gamepad(PAD_A);
    CHECK(rumble_play_cue(RUMBLE_CUE_PORTAL_SWELL, 1.0f) != 0);
    CHECK(dbg().kick_lo_ms == 0.0f && dbg().kick_hi_ms == 0.0f);
    int saw_lo_sent = 0, saw_hi_sent = 0;
    for (int i = 0; i < 10; i++) {                     /* 10 x 4 ms = 40 ms */
        rumble_tick(4.0f);
        RumbleDebug d = dbg();
        CHECK(d.kick_lo_ms == 0.0f && d.kick_hi_ms == 0.0f);
        CHECK(d.sent_lo != 65535 && d.sent_hi != 65535);
        if (d.mix_lo > 0.01f && d.sent_lo > 0) saw_lo_sent = 1;
        if (d.mix_hi > 0.01f && d.sent_hi > 0) saw_hi_sent = 1;
    }
    CHECK(saw_lo_sent && saw_hi_sent);

    /* CHEST_OPEN: low is RAMP_UP, high is EXP_DECAY (0.65 >= 0.6 at gain=1.0) -> neither kicks */
    reset_all();
    rumble_set_gamepad(PAD_A);
    CHECK(rumble_play_cue(RUMBLE_CUE_CHEST_OPEN, 1.0f) != 0);
    CHECK(dbg().kick_lo_ms == 0.0f && dbg().kick_hi_ms == 0.0f);
    int saw_chest_lo_sent = 0;
    for (int i = 0; i < 10; i++) {                     /* 10 x 4 ms = 40 ms */
        rumble_tick(4.0f);
        RumbleDebug d = dbg();
        CHECK(d.kick_lo_ms == 0.0f && d.kick_hi_ms == 0.0f);
        CHECK(d.sent_lo != 65535 && d.sent_hi != 65535);
        if (d.mix_lo > 0.01f && d.sent_lo > 0) saw_chest_lo_sent = 1;
    }
    CHECK(saw_chest_lo_sent);
    /* At lower gain (0.75), RAMP_UP low motor still never kicks, while EXP_DECAY high motor (< 0.6) does */
    reset_all();
    rumble_set_gamepad(PAD_A);
    CHECK(rumble_play_cue(RUMBLE_CUE_CHEST_OPEN, 0.75f) != 0);
    CHECK(dbg().kick_lo_ms == 0.0f && dbg().kick_hi_ms > 0.0f);

    /* LINEAR_DECAY, EXP_DECAY, SQUARE with modest target (< 0.6) still arm kick-start */
    uint8_t envs[3] = {RUMBLE_ENV_LINEAR_DECAY, RUMBLE_ENV_EXP_DECAY, RUMBLE_ENV_SQUARE};
    for (int i = 0; i < 3; i++) {
        reset_all();
        rumble_set_gamepad(PAD_A);
        RumblePreset p = P(0.3f, 0.3f, 200, envs[i], RUMBLE_BUS_TRANSIENT, RUMBLE_TIER_NORMAL);
        CHECK(rumble_play(&p, 1.0f) != 0);
        CHECK(dbg().kick_lo_ms > 0.0f && dbg().kick_hi_ms > 0.0f);
    }
}

static void test_bug3_hp_only_ko_latch(void) {
    /* HP -> 0 -> 40 -> 0 in WAIT (no action change) fires deaths == 2 */
    hooks_start();
    feed(S(WAIT, 40), 1);
    feed(S(WAIT, 0), 1);
    CHECK(stats().deaths == 1 && rmh.dead == 1);
    feed(S(WAIT, 0), 10);                              /* stays latched at 0 HP */
    CHECK(stats().deaths == 1 && rmh.dead == 1);
    feed(S(WAIT, 40), 1);                              /* HP recovers above 0 without action change */
    CHECK(rmh.dead == 0);
    feed(S(WAIT, 40), 65);                             /* past 1000 ms death cooldown */
    feed(S(WAIT, 0), 1);                               /* second HP->0 KO fires again */
    CHECK(stats().deaths == 2 && rmh.dead == 1);

    /* Staying at HP == 0 across an action change keeps dead latched (no double KO) */
    hooks_start();
    feed(S(DMG_NORMAL_F, 0), 1);
    CHECK(stats().deaths == 1 && rmh.dead == 1);
    feed(S(WAIT, 0), 1);
    CHECK(rmh.dead == 1);
    feed(S(DIE_BEFORE, 0), 1);
    CHECK(stats().deaths == 1 && rmh.dead == 1);

    /* Re-baseline at hp == 0 suppresses subsequent KO until HP recovers */
    reset_all();
    rumble_set_gamepad(PAD_A);
    rumble_hooks_reset();
    feed(S(WAIT, 0), 40);                              /* clears grace while already at hp == 0 */
    CHECK(stats().deaths == 0 && rmh.dead == 1);
    feed(S(DIE_BEFORE, 0), 5);                         /* entering death action while dead: suppressed */
    CHECK(stats().deaths == 0 && rmh.dead == 1);
    feed(S(WAIT, 24), 1);                              /* HP recovers -> clears dead latch */
    CHECK(rmh.dead == 0);
    feed(S(WAIT, 0), 1);                               /* subsequent KO fires normally */
    CHECK(stats().deaths == 1 && rmh.dead == 1);
}

static void test_wave4_p2_actions(void) {
    float g = 0.0f;
    CHECK(rumble_hooks_action_event_cue(0x34, &g) == RUMBLE_CUE_SHOT_KICK && fabsf(g - 0.90f) < 1e-6f);
    CHECK(rumble_hooks_action_event_cue(0x4E, &g) == RUMBLE_CUE_CLANK && fabsf(g - 0.85f) < 1e-6f);
    CHECK(rumble_hooks_action_event_cue(0x54, &g) == RUMBLE_CUE_SHOT_KICK && fabsf(g - 0.90f) < 1e-6f);
    CHECK(rumble_hooks_action_event_cue(0x57, &g) == RUMBLE_CUE_SHOT_KICK && fabsf(g - 0.90f) < 1e-6f);
    CHECK(rumble_hooks_action_event_cue(0xAC, &g) == RUMBLE_CUE_SHOT_KICK && fabsf(g - 1.00f) < 1e-6f);
    /* SFX-driven rows must NOT be duplicated as action-edge cues */
    CHECK(rumble_hooks_action_event_cue(0x36, &g) == -1);
    CHECK(rumble_hooks_action_event_cue(0x4B, &g) == -1);
    CHECK(rumble_hooks_action_event_cue(0x4D, &g) == -1);
    CHECK(rumble_hooks_action_event_cue(0xAF, &g) == -1);
    CHECK(rumble_hooks_action_event_cue(0xB0, &g) == -1);

    hooks_start();
    feed(S(0x4E, 24), 1);
    CHECK(stats().action_events == 1);
    feed(S(0x4E, 24), 5);
    CHECK(stats().action_events == 1);
    feed(S(WAIT, 24), 10);
    feed(S(0xAC, 24), 1);
    CHECK(stats().action_events == 2);
}

static void test_wave4_low_hp(void) {
    /* Threshold table across all max-HP buckets (matching func_001DE420.c:147-168) */
    const struct { int max_hp, thresh; } B[] = {
        {12, 4}, {16, 6}, {20, 6}, {24, 8}, {28, 8}, {32, 10}, {36, 10}, {40, 12}, {80, 12}, {-1, 4}, {0, 4},
    };
    for (size_t i = 0; i < sizeof B / sizeof *B; i++) {
        CHECK(!rumble_hooks_is_low_hp(0, B[i].max_hp));
        CHECK(!rumble_hooks_is_low_hp(-1, B[i].max_hp));
        CHECK(rumble_hooks_is_low_hp(1, B[i].max_hp));
        CHECK(rumble_hooks_is_low_hp(B[i].thresh, B[i].max_hp));
        CHECK(!rumble_hooks_is_low_hp(B[i].thresh + 1, B[i].max_hp));
    }

    /* Preset waveform: double heartbeat (ON 0..66.5, OFF 66.5..190, ON 190..256.5, ends at 260), ambient bus */
    reset_all();
    rumble_set_gamepad(PAD_A);
    CHECK(rumble_play_cue(RUMBLE_CUE_LOW_HP, 1.0f) != 0);
    CHECK(dbg().kick_lo_ms == 0.0f && dbg().kick_hi_ms == 0.0f);
    rumble_tick(10.0f);                                /* t=0 evaluated: first beat ON */
    CHECK(dbg().mix_lo > 0.0f && dbg().mix_hi == 0.0f);
    ticks(9, 10.0f);                                   /* t=90 evaluated: gap OFF */
    CHECK(dbg().mix_lo == 0.0f);
    ticks(11, 10.0f);                                  /* t=200 evaluated: second beat ON */
    CHECK(dbg().mix_lo > 0.0f);
    ticks(7, 10.0f);                                   /* past 260 ms: ended */
    CHECK(dbg().active_voices == 0);

    /* Disabled by default: 0 pulses even at low HP */
    hooks_start();
    CHECK(rumble_hooks_get_low_hp() == 0);
    feed(SM(WAIT, 4, 12), 100);                        /* 1600 ms at low HP */
    CHECK(stats().low_hp_pulses == 0);

    /* Opt-in toggle persists across rumble_hooks_reset() and fires every >= 1300 ms */
    rumble_hooks_set_low_hp(1);
    CHECK(rumble_hooks_get_low_hp() == 1);
    rumble_hooks_reset();
    CHECK(rumble_hooks_get_low_hp() == 1);
    feed(SM(WAIT, 12, 12), 40);                        /* clear grace at full HP */
    CHECK(stats().low_hp_pulses == 0);
    feed(SM(WAIT, 5, 12), 100);                        /* just above threshold (5 > 4): 0 pulses */
    CHECK(stats().low_hp_pulses == 0);

    /* Use reset + grace at low HP (no damage taken, so post-hit mute is inactive) */
    hooks_start();
    rumble_hooks_set_low_hp(1);
    rumble_hooks_reset();
    feed(SM(WAIT, 4, 12), 31);                         /* 496 ms: still inside 500 ms grace */
    CHECK(stats().low_hp_pulses == 0);
    feed(SM(WAIT, 4, 12), 1);                          /* 512 ms: first post-grace frame -> pulse #1 */
    CHECK(stats().low_hp_pulses == 1);
    feed(SM(WAIT, 4, 12), 80);                         /* 80 * 16 = 1280 ms (< 1300 ms): still 1 */
    CHECK(stats().low_hp_pulses == 1);
    feed(SM(WAIT, 4, 12), 2);                          /* 82 * 16 = 1312 ms (>= 1300 ms): pulse #2 */
    CHECK(stats().low_hp_pulses == 2);

    /* 1500 ms post-hit mute after taking damage into low HP */
    hooks_start();
    rumble_hooks_set_low_hp(1);
    rumble_hooks_reset();
    feed(SM(WAIT, 12, 24), 40);                        /* baseline at 12/24 (above threshold 8) */
    CHECK(stats().hits_light == 0 && stats().low_hp_pulses == 0);
    feed(SM(WAIT, 8, 24), 1);                          /* 4 qh drop -> light hit, now at threshold (8 <= 8) */
    CHECK(stats().hits_light == 1 && stats().low_hp_pulses == 0);
    feed(SM(WAIT, 8, 24), 93);                         /* 93 * 16 = 1488 ms (< 1500 ms): muted */
    CHECK(stats().low_hp_pulses == 0);
    feed(SM(WAIT, 8, 24), 1);                          /* 94 * 16 = 1504 ms (>= 1500 ms): pulse #1 */
    CHECK(stats().low_hp_pulses == 1);

    /* Muted while in a damage action (in_dmg) even past 1500 ms post-hit mute */
    hooks_start();
    rumble_hooks_set_low_hp(1);
    feed(SM(DMG_NORMAL_F, 8, 24), 1);                  /* hit + enters DMG_NORMAL_F */
    feed(SM(DMG_NORMAL_F, 8, 24), 120);                /* 1920 ms still in DMG_NORMAL_F: muted */
    CHECK(stats().low_hp_pulses == 0);
    feed(SM(WAIT, 8, 24), 1);                          /* leaves damage action: pulse fires */
    CHECK(stats().low_hp_pulses == 1);

    /* Muted while dead (KO / RESURGE) */
    hooks_start();
    rumble_hooks_set_low_hp(1);
    feed(SM(DIE_BEFORE, 0, 24), 1);
    feed(SM(DIE_ANM, 0, 24), 120);                     /* 1920 ms dead */
    feed(SM(RESURGE, 4, 24), 100);                     /* 1600 ms in RESURGE with low HP: still dead -> muted */
    CHECK(stats().low_hp_pulses == 0);
    feed(SM(WAIT, 4, 24), 1);                          /* revived into WAIT with low HP: pulse fires */
    CHECK(stats().low_hp_pulses == 1);

    /* Muted during cutscenes, dialogue, item-get demos, and stage transitions (0x58..0x60, 0x7C, 0x91..0x97) */
    {
        static const int muted_acts[] = {0x58, 0x60, 0x7C, 0x91, 0x96, 0x97};
        for (size_t i = 0; i < sizeof muted_acts / sizeof *muted_acts; i++) {
            hooks_start();
            rumble_hooks_set_low_hp(1);
            rumble_hooks_reset();
            feed(SM(muted_acts[i], 4, 12), 40);        /* clear 500 ms grace inside muted action */
            feed(SM(muted_acts[i], 4, 12), 100);       /* 1600 ms at low HP: stays muted */
            CHECK(stats().low_hp_pulses == 0);
            feed(SM(WAIT, 4, 12), 1);                  /* leaving muted action -> heartbeat resumes */
            CHECK(stats().low_hp_pulses == 1);
        }
    }
}

static void test_active_target_and_stop_retry(void) {
    reset_all();
    CHECK(!rumble_is_active_target());
    g_has_rumble = false;
    rumble_set_gamepad(PAD_A);
    CHECK(!rumble_is_active_target());
    reset_all();
    rumble_set_gamepad(PAD_A);
    CHECK(rumble_is_active_target());
    rumble_set_paused(true);
    CHECK(!rumble_is_active_target());
    rumble_set_paused(false);
    CHECK(rumble_is_active_target());
    rumble_set_master(0.0f);
    CHECK(!rumble_is_active_target());
    rumble_set_master(1.0f);
    CHECK(rumble_is_active_target());

    RumblePreset s = LOOP(0.6f, 0.0f, RUMBLE_BUS_SUSTAIN, RUMBLE_TIER_SUSTAIN);
    rumble_play(&s, 1.0f);
    rumble_tick(10.0f);
    g_fail_zero_once = 1;
    int c = g_ncalls;
    rumble_hard_stop(true);
    CHECK(g_ncalls == c + 1 && rmb.stop_pending == 1);
    rumble_tick(16.0f);                                /* retries zeroing until SDL_RumbleGamepad succeeds */
    CHECK(g_ncalls == c + 2 && g_calls[c + 1].lo == 0 && g_calls[c + 1].hi == 0 && g_calls[c + 1].dur == 0);
    CHECK(rmb.stop_pending == 0);
}

static void test_env_lock(void) {
    reset_all();
    setenv("ALBW_RUMBLE", "low", 1);
    rmb.inited = 0;
    rumble_init();
    CHECK(rumble_master_locked() && fabsf(rumble_get_master() - 0.4f) < 1e-6f);
    rumble_set_level(RUMBLE_HIGH);                     /* the env value wins */
    CHECK(fabsf(rumble_get_master() - 0.4f) < 1e-6f);
    unsetenv("ALBW_RUMBLE");
}

int main(void) {
    g_rmb0 = rmb;
    g_rmh0 = rmh;
    struct { const char *name; void (*fn)(void); } T[] = {
        {"curve", test_curve}, {"levels", test_levels}, {"gain_before_floor", test_gain_before_floor},
        {"kick", test_kick}, {"bus_union_and_max", test_bus_union_and_max}, {"ducking", test_ducking},
        {"cooldown_refresh", test_cooldown_refresh}, {"rate_limit_bt_usb", test_connection_fallback},
        {"onset_floor_and_zeroing", test_onset_floor_and_zeroing}, {"keepalive", test_keepalive},
        {"pause_and_lifecycle", test_pause_and_lifecycle}, {"no_rumble_cap", test_no_rumble_cap},
        {"hitch", test_hitch}, {"preemption", test_preemption}, {"hooks_classes", test_hooks_classes},
        {"hooks_damage", test_hooks_damage}, {"hooks_hp", test_hooks_hp}, {"hooks_death", test_hooks_death},
        {"hooks_reset", test_hooks_reset}, {"hooks_quake", test_hooks_quake},
        {"hooks_read_game", test_hooks_read_game}, {"wave3c_presets_feathering_p1", test_wave3c_presets_feathering_and_p1},
        {"boulder_break", test_boulder_break},
        {"bug1_element_vs_hp", test_bug1_element_vs_hp}, {"bug2_ramp_up_no_kick", test_bug2_ramp_up_no_kick},
        {"bug3_hp_only_ko_latch", test_bug3_hp_only_ko_latch}, {"wave4_p2_actions", test_wave4_p2_actions},
        {"wave4_low_hp", test_wave4_low_hp},
        {"env_lock", test_env_lock},
        {"active_target_stop_retry", test_active_target_and_stop_retry},
    };
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
        int f0 = g_fail;
        T[i].fn();
        printf("%-26s %s\n", T[i].name, g_fail == f0 ? "ok" : "FAIL");
    }
    rumble_set_gamepad(NULL);
    printf("rumble_test (%d-bit): %d checks, %d failed\n", (int)(sizeof(void *) * 8), g_checks, g_fail);
    return g_fail != 0;
}
