/* albw-rumble-cal: standalone controller rumble calibration and trigger audit for ALBW.
 *
 * Links the UNMODIFIED native/platform/rumble.c (mixer + HID throttle) and rumble_hooks.c
 * (player / camera-quake observers). rumble_hooks.c alone is compiled with
 * -Drumble_play_cue=cal_rumble_play_cue, so every cue its state machines fire lands in
 * cal_rumble_play_cue() below, which logs it and plays either the user's edited preset or the
 * stock ALBW one (A/B switch) through the real rumble_play().
 *
 * Single-threaded (rumble.h: main thread only): one loop polls SDL events, serves a 127.0.0.1
 * HTTP/1.1 UI + JSON API with select(), and steps the simulation at sim_hz.
 *
 *   albw-rumble-cal.exe [--port N] [--no-open] [--verbose] [--self-test]
 *
 * Constants of rumble.c / rumble_hooks.c come from build/gen/rumble_consts.h, which build.sh
 * extracts from those files on every build (no hand-copied values). */
#define __USE_MINGW_ANSI_STDIO 1
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <mmsystem.h>
#include <shellapi.h>

#include <SDL3/SDL.h>

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rumble.h"
#include "rumble_hooks.h"
#include "rumble_consts.h"

#ifdef __MINGW_PRINTF_FORMAT
#define CAL_PRINTF(a, b) __attribute__((format(__MINGW_PRINTF_FORMAT, a, b)))
#else
#define CAL_PRINTF(a, b) __attribute__((format(printf, a, b)))
#endif

/* ================================================================== game stubs
 * rumble_hooks.c references these as weak externals; PE/COFF weak undefined symbols do not
 * resolve to NULL reliably on i686 MinGW, so define them. With no PlayerData pointer,
 * rumble_hooks_read_game() always reports "no player" (the observers are driven by the simulator
 * instead). albw_rumble_player_hp / albw_camera_quake_level keep rumble_hooks.c's weak defaults,
 * exactly as in the ALBW build today. */
uint32_t data_0070FB60 = 0;
int albw_mem_ss_region(int i, uint8_t **base, uint32_t *committed);
int albw_mem_ss_region(int i, uint8_t **base, uint32_t *committed) {
    (void)i;
    (void)base;
    (void)committed;
    return -1;
}
/* rumble_hooks.c gives these two WEAK DEFAULT definitions (-1 = unknown). i686-w64-mingw32 binutils
 * 2.41 cannot link an i686 PE weak default at all (the .weak._name alias never binds: every reference,
 * even from rumble_hooks.o itself, stays undefined), so strong definitions here override them the same
 * way a game-side probe would, returning exactly the weak defaults: the ALBW status quo (no live HP
 * field, no camera-quake source). */
int albw_rumble_player_hp(void);
float albw_camera_quake_level(void);
int albw_rumble_player_hp(void) { return -1; }
float albw_camera_quake_level(void) { return -1.0f; }
uint32_t cal_rumble_play_cue(RumbleCue c, float gain);

/* ================================================================== tables */
#define CAL_ENV_COUNT 5
#define CAL_TIER_COUNT 4
#define CAL_DEFAULT_PORT 18492
#define CAL_REQ_MAX (64 * 1024)
#define CAL_MAX_CONN 32
#define CAL_FRAME_RING 512
#define CAL_EVENT_RING 256
#define CAL_HANDLE_RING 64
#define CAL_MAX_DUR_MS 10000.0
#define CAL_MAX_COOLDOWN_MS 10000.0
#define CAL_MAX_PULSE_MS 5000.0
#define CAL_RAW_TIMEOUT_MIN 100.0
#define CAL_RAW_TIMEOUT_MAX 5000.0
#define CAL_HP_INIT 80                 /* quarter hearts (20 hearts) when the sim HP is unknown */
#define CAL_NEUTRAL_ACTION 0           /* any non-damage action id */

static const char *const CUE_NAMES[RUMBLE_CUE_COUNT] = {
    "HIT_LIGHT", "HIT_HEAVY", "HIT_ELEMENT", "GUARD", "DEATH", "QUAKE_IMPULSE", "QUAKE_TREMOR"};
static const char *const CUE_LABELS[RUMBLE_CUE_COUNT] = {
    "Light hit taken: high-motor snap", "Heavy hit taken: high snap + low body",
    "Shock / fire / ice hit", "Hit blocked by the shield: metallic double tap",
    "KO: high drops early, low fades", "Impulsive screen shake (slam, explosion)",
    "Long shake: sustain loop"};
static const char *const ENV_NAMES[CAL_ENV_COUNT] = {"SQUARE", "EXP_DECAY", "LINEAR_DECAY", "RAMP_UP", "PULSES"};
static const char *const BUS_NAMES[RUMBLE_BUS_COUNT] = {"TRANSIENT", "SUSTAIN", "AMBIENT"};
static const char *const TIER_NAMES[CAL_TIER_COUNT] = {"AMBIENT", "SUSTAIN", "NORMAL", "CRITICAL"};
/* rumble.c's private enum { RMB_CAT_NONE, RMB_CAT_HIT_LIGHT, ... } (self-test checks the stock cats) */
#define CAL_CAT_NAMED 8
static const char *const CAT_NAMES[CAL_CAT_NAMED] = {"NONE", "HIT_LIGHT", "HIT_HEAVY", "ELEMENT",
                                                     "GUARD", "DEATH", "QUAKE", "TREMOR"};
static const char *const HIT_NAMES[] = {"None", "Guard", "Element", "Light", "Heavy"};
static const char *const LEVEL_NAMES[RUMBLE_LEVEL_COUNT] = {"off", "low", "medium", "high"};

/* every player action rumble_hooks.c names (its enum, lines 50-61; State_* names from 005C88D4) */
typedef struct {
    int id;
    const char *state, *ident;
    int kind, death;
    const char *note;
} CalAction;
static const CalAction CAL_ACTIONS[] = {
    {0x0B, "State_DamageNormalF", "RMH_DMG_NORMAL_F", RUMBLE_HIT_LIGHT, 0, ""},
    {0x0C, "State_DamageNormalB", "RMH_DMG_NORMAL_B", RUMBLE_HIT_LIGHT, 0, ""},
    {0x0D, "State_DamageMiddleF", "RMH_DMG_MIDDLE_F", RUMBLE_HIT_HEAVY, 0, ""},
    {0x0E, "State_DamageMiddleB", "RMH_DMG_MIDDLE_B", RUMBLE_HIT_HEAVY, 0, ""},
    {0x0F, "State_DamageBigF", "RMH_DMG_BIG_F", RUMBLE_HIT_HEAVY, 0, ""},
    {0x10, "State_DamageBigB", "RMH_DMG_BIG_B", RUMBLE_HIT_HEAVY, 0, ""},
    {0x11, "State_DamageFall", "RMH_DMG_FALL", RUMBLE_HIT_HEAVY, 0, "pit fall"},
    {0x12, "State_DamageDrown", "RMH_DMG_DROWN", RUMBLE_HIT_HEAVY, 0, "drowning"},
    {0x13, "State_DamageSandDrown", "RMH_DMG_SAND_DROWN", RUMBLE_HIT_HEAVY, 0, "quicksand"},
    {0x14, "State_DamageLavaFall", "RMH_DMG_LAVA_FALL", RUMBLE_HIT_HEAVY, 0, "lava"},
    {0x15, "State_DamageBiriBiri", "RMH_DMG_BIRIBIRI", RUMBLE_HIT_ELEMENT, 0, "electric shock"},
    {0x16, "State_DamagePiyori", "RMH_DMG_PIYORI", RUMBLE_HIT_LIGHT, 0, "stun"},
    {0x17, "State_DamageBoyoyon", "RMH_DMG_BOYOYON", RUMBLE_HIT_LIGHT, 0, "bounce-off"},
    {0x18, "State_DamageFirePillar", "RMH_DMG_FIRE_PILLAR", RUMBLE_HIT_HEAVY, 0, "fire pillar"},
    {0x19, "State_DamageHammer", "RMH_DMG_HAMMER", RUMBLE_HIT_HEAVY, 0, "hammer"},
    {0x1A, "State_DamageTornade", "RMH_DMG_TORNADE", RUMBLE_HIT_HEAVY, 0, "tornado"},
    {0x1B, "State_DamageTornadeWait", "RMH_DMG_TORNADE_WAIT", RUMBLE_HIT_NONE, 0,
     "follows Tornade: tracked, never a second cue"},
    {0x1C, "State_DamageBoomerangPull", "RMH_DMG_BOOMERANG_PULL", RUMBLE_HIT_LIGHT, 0, ""},
    {0x1D, "State_DamageSwimF", "RMH_DMG_SWIM_F", RUMBLE_HIT_LIGHT, 0, ""},
    {0x1E, "State_DamageSwimB", "RMH_DMG_SWIM_B", RUMBLE_HIT_LIGHT, 0, ""},
    {0x1F, "State_DamageFireF", "RMH_DMG_FIRE_F", RUMBLE_HIT_ELEMENT, 0, "fire"},
    {0x20, "State_DamageFireB", "RMH_DMG_FIRE_B", RUMBLE_HIT_ELEMENT, 0, "fire"},
    {0x21, "State_DamageIce", "RMH_DMG_ICE", RUMBLE_HIT_ELEMENT, 0, "ice"},
    {0x22, "State_DamageGrab", "RMH_DMG_GRAB", RUMBLE_HIT_LIGHT, 0, "grab"},
    {0x23, "State_DamageGrabLikeLike", "RMH_DMG_GRAB_LIKELIKE", RUMBLE_HIT_LIGHT, 0, "Like Like grab"},
    {0x24, "State_DamageBelchLikeLike", "RMH_DMG_BELCH_LIKELIKE", RUMBLE_HIT_LIGHT, 0, ""},
    {0x25, "State_DamageBelchLikeLikeUp", "RMH_DMG_BELCH_LIKELIKE_UP", RUMBLE_HIT_LIGHT, 0, ""},
    {0x26, "State_DamageChewUpLikeLike", "RMH_DMG_CHEWUP_LIKELIKE", RUMBLE_HIT_LIGHT, 0, ""},
    {0x27, "State_DamageShield", "RMH_DMG_SHIELD", RUMBLE_HIT_GUARD, 0, "shield block"},
    {0x28, "State_DamageSceneChange", "RMH_DMG_SCENE_CHANGE", RUMBLE_HIT_NONE, 0,
     "transition: tracked, never a cue"},
    {0x29, "State_DamageLayerChange", "RMH_DMG_LAYER_CHANGE", RUMBLE_HIT_NONE, 0,
     "transition: tracked, never a cue"},
    {0x6A, "State_PreWallOutForceDamege", "RMH_PREWALL_OUT_FORCE_DAMAGE", RUMBLE_HIT_LIGHT, 0,
     "wall-merge forced out with damage ('Damege' is the game's spelling)"},
    {0x98, "State_DieBefore", "RMH_DIE_BEFORE", RUMBLE_HIT_NONE, 1, "KO fade (once per death)"},
    {0x99, "State_DieAnm", "RMH_DIE_ANM", RUMBLE_HIT_NONE, 1, "KO fade (once per death)"},
    {0x9A, "State_Resurge", "RMH_RESURGE", RUMBLE_HIT_NONE, 0,
     "revival (fairy): keeps the KO latch, so no re-fire until a non-death, non-Resurge action"},
    {0x9B, "State_DieRental", "RMH_DIE_RENTAL", RUMBLE_HIT_NONE, 1, "KO fade (once per death)"},
};
#define CAL_ACTION_N ((int)(sizeof CAL_ACTIONS / sizeof *CAL_ACTIONS))

static const CalAction *cal_action_find(int id) {
    for (int i = 0; i < CAL_ACTION_N; i++)
        if (CAL_ACTIONS[i].id == id) return &CAL_ACTIONS[i];
    return NULL;
}
static const char *cal_action_group(const CalAction *a) {
    if (a->death) return "Death";
    switch (a->kind) {
    case RUMBLE_HIT_LIGHT: return "Light Hit";
    case RUMBLE_HIT_HEAVY: return "Heavy Hit";
    case RUMBLE_HIT_ELEMENT: return "Element Hit";
    case RUMBLE_HIT_GUARD: return "Guard";
    default: return "Tracked Non-Trigger";
    }
}
static int cal_kind_cue(int kind, int death) {
    if (death) return RUMBLE_CUE_DEATH;
    switch (kind) {
    case RUMBLE_HIT_LIGHT: return RUMBLE_CUE_HIT_LIGHT;
    case RUMBLE_HIT_HEAVY: return RUMBLE_CUE_HIT_HEAVY;
    case RUMBLE_HIT_ELEMENT: return RUMBLE_CUE_HIT_ELEMENT;
    case RUMBLE_HIT_GUARD: return RUMBLE_CUE_GUARD;
    default: return -1;
    }
}

/* multi-step hook scenarios (times relative to the scenario start, one action change per frame) */
typedef struct {
    float at;
    int action;
} SimStep;
#define CAL_MAX_STEPS 8
typedef struct {
    const char *id, *label, *expect;
    int grace_test, n;
    SimStep steps[CAL_MAX_STEPS];
} Scenario;
static const Scenario SCENARIOS[] = {
    {"upgrade_light_to_heavy", "Light -> Heavy upgrade",
     "hits_light +1, then hits_heavy +1 at +100 ms: a stronger hit inside the 200 ms merge window upgrades",
     0, 4, {{0, CAL_NEUTRAL_ACTION}, {1, 0x0B}, {100, 0x0D}, {600, CAL_NEUTRAL_ACTION}}},
    {"merge_200ms", "200 ms cooldown / merge filter",
     "hits_heavy +1; the light hit at +120 ms is merged (weaker, inside RMH_MERGE_MS); the one at +500 ms fires: hits_light +1",
     0, 7, {{0, CAL_NEUTRAL_ACTION}, {1, 0x0D}, {60, CAL_NEUTRAL_ACTION}, {120, 0x0B}, {300, CAL_NEUTRAL_ACTION},
            {500, 0x0B}, {800, CAL_NEUTRAL_ACTION}}},
    {"death_flow", "Hit -> KO -> Resurge",
     "hits_light +1, deaths +1 (DieBefore); DieAnm and Resurge do not re-fire; neutral clears the latch",
     0, 6, {{0, CAL_NEUTRAL_ACTION}, {1, 0x0B}, {400, 0x98}, {600, 0x99}, {1800, 0x9A}, {2600, CAL_NEUTRAL_ACTION}}},
    {"shield_double_tap", "Shield double tap",
     "guards +2: blocks at 0 and +450 ms fire; the one at +180 ms is merged (inside RMH_MERGE_MS)",
     0, 7, {{0, CAL_NEUTRAL_ACTION}, {1, 0x27}, {150, CAL_NEUTRAL_ACTION}, {180, 0x27}, {330, CAL_NEUTRAL_ACTION},
            {450, 0x27}, {600, CAL_NEUTRAL_ACTION}}},
    {"grace_window", "500 ms grace window test",
     "rumble_hooks_reset() first: the light hit at +100 ms only re-baselines (grace); the one at +700 ms fires: hits_light +1",
     1, 5, {{0, CAL_NEUTRAL_ACTION}, {100, 0x0B}, {300, CAL_NEUTRAL_ACTION}, {700, 0x0B}, {900, CAL_NEUTRAL_ACTION}}},
};
#define CAL_SCENARIO_N ((int)(sizeof SCENARIOS / sizeof *SCENARIOS))

/* ================================================================== state */
typedef struct {
    uint64_t seq;
    double t_ms;
    float mix_lo, mix_hi;
    uint16_t sent_lo, sent_hi;
    float duck, kick_lo, kick_hi;
    int voices;
    uint32_t sends;
    int raw;
} CalFrame;

typedef struct {
    uint64_t seq;
    double t_ms;
    char kind[12];
    char msg[220];
} CalEvent;

typedef struct {
    uint32_t h;
    int cue;          /* -1 custom */
    int loop;
    char src[8];
} CalHandle;

typedef struct {
    SOCKET s;
    char *buf;
    size_t len;
    char *out;
    size_t out_len, out_off;
    int writing;
    double t_open;
} CalConn;

enum { CAL_OUT_NONE, CAL_OUT_NEW, CAL_OUT_MERGED, CAL_OUT_PREEMPT, CAL_OUT_REJECT };

static struct {
    int port, no_open, verbose;
    wchar_t index_path[32768];
    char session[32];
    SOCKET listen_s;
    CalConn conns[CAL_MAX_CONN];
    double wall_ms;

    SDL_Gamepad *pad;
    SDL_JoystickID pad_id;

    RumblePreset edited[RUMBLE_CUE_COUNT];
    int hooks_use_edited;
    float floor_lo, floor_hi, gamma;
    int paused, sim_hz;

    int raw_active;
    uint16_t raw_lo, raw_hi, raw_sent_lo, raw_sent_hi;
    double raw_deadline_ms, raw_timeout_ms, raw_last_send_ms;
    uint32_t raw_sends;

    double sim_ms, mixer_ms;
    int sim_active, sim_baselined;
    float sim_grace_est;
    RumbleHooksSample sample;
    int last_obs_action;
    const Scenario *script;
    SimStep single[3];
    Scenario single_sc;
    int script_i;
    double script_t0, single_release_at;
    double quake_release_at;
    RumbleHooksStats last_stats;

    double cat_last[RUMBLE_MAX_CATS];
    uint8_t cat_used[RUMBLE_MAX_CATS];

    CalFrame frames[CAL_FRAME_RING];
    uint64_t frame_seq;
    CalEvent events[CAL_EVENT_RING];
    uint64_t event_seq;
    CalHandle handles[CAL_HANDLE_RING];

    const RumblePreset *last_routed;
    int last_routed_edited;
    int last_outcome;
    char last_reason[160];
    uint32_t hook_handle[RUMBLE_CUE_COUNT];
    uint32_t dropped_steps;

    volatile LONG quit;
    HANDLE cleanup_done;
    int cleaned, sdl_up, wsa_up, timer_period;
} g = {.listen_s = INVALID_SOCKET, .hooks_use_edited = 1, .sim_hz = 60, .raw_timeout_ms = CAL_RAW_TIMEOUT_MAX,
       .quake_release_at = -1.0, .sample = {1, CAL_NEUTRAL_ACTION, -1, -1.0f}, .last_obs_action = -1};

/* ================================================================== small helpers */
static double cal_clampd(double v, double lo, double hi, double def) {
    if (!isfinite(v)) return def;
    return v < lo ? lo : v > hi ? hi : v;
}

static float cal_preset_len(const RumblePreset *p) { return p->dur_lo_ms > p->dur_hi_ms ? p->dur_lo_ms : p->dur_hi_ms; }

static int cal_presets_equal(const RumblePreset *a, const RumblePreset *b) {
    return a->low == b->low && a->high == b->high && a->dur_lo_ms == b->dur_lo_ms && a->dur_hi_ms == b->dur_hi_ms &&
           a->env_lo == b->env_lo && a->env_hi == b->env_hi && a->bus == b->bus && a->tier == b->tier &&
           a->cat == b->cat && a->loop == b->loop && a->cooldown_ms == b->cooldown_ms &&
           a->pulse_period_ms == b->pulse_period_ms;
}

static const char *cal_cat_name(int cat) { return cat >= 0 && cat < CAL_CAT_NAMED ? CAT_NAMES[cat] : "CUSTOM"; }

static void cal_ev(const char *kind, const char *fmt, ...) CAL_PRINTF(2, 3);
static void cal_ev(const char *kind, const char *fmt, ...) {
    uint64_t seq = ++g.event_seq;
    CalEvent *e = &g.events[seq % CAL_EVENT_RING];
    e->seq = seq;
    e->t_ms = g.sim_ms;
    snprintf(e->kind, sizeof e->kind, "%s", kind);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(e->msg, sizeof e->msg, fmt, ap);
    va_end(ap);
    if (g.verbose || !strcmp(kind, "hotplug") || !strcmp(kind, "error"))
        fprintf(stderr, "[%9.1f] %-8s %s\n", e->t_ms, e->kind, e->msg);
}

/* ================================================================== string builder + JSON writer */
typedef struct {
    char *d;
    size_t n, cap;
    int oom;
} Sb;

static void sb_reserve(Sb *b, size_t add) {
    if (b->oom || b->n + add + 1 <= b->cap) return;
    size_t nc = b->cap ? b->cap : 1024;
    while (nc < b->n + add + 1) nc *= 2;
    char *nd = (char *)realloc(b->d, nc);
    if (!nd) {
        b->oom = 1;
        return;
    }
    b->d = nd;
    b->cap = nc;
}
static void sb_putn(Sb *b, const char *s, size_t n) {
    sb_reserve(b, n);
    if (b->oom) return;
    memcpy(b->d + b->n, s, n);
    b->n += n;
    b->d[b->n] = 0;
}
static void sb_puts(Sb *b, const char *s) { sb_putn(b, s, strlen(s)); }
static void sb_putc(Sb *b, char c) { sb_putn(b, &c, 1); }
static void sb_printf(Sb *b, const char *fmt, ...) CAL_PRINTF(2, 3);
static void sb_printf(Sb *b, const char *fmt, ...) {
    va_list ap, aq;
    va_start(ap, fmt);
    va_copy(aq, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n > 0) {
        sb_reserve(b, (size_t)n);
        if (!b->oom) {
            vsnprintf(b->d + b->n, (size_t)n + 1, fmt, aq);
            b->n += (size_t)n;
        }
    }
    va_end(aq);
}
static void sb_free(Sb *b) {
    free(b->d);
    memset(b, 0, sizeof *b);
}

/* JSON string literal: quotes, backslash and control bytes escaped; UTF-8 passes through */
static void sb_jstr(Sb *b, const char *s) {
    sb_putc(b, '"');
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++) {
        unsigned char c = *p;
        switch (c) {
        case '"': sb_puts(b, "\\\""); break;
        case '\\': sb_puts(b, "\\\\"); break;
        case '\n': sb_puts(b, "\\n"); break;
        case '\r': sb_puts(b, "\\r"); break;
        case '\t': sb_puts(b, "\\t"); break;
        case '\b': sb_puts(b, "\\b"); break;
        case '\f': sb_puts(b, "\\f"); break;
        default:
            if (c < 0x20 || c == 0x7F) sb_printf(b, "\\u%04x", c);
            else if (c < 0x80) sb_putc(b, (char)c);
            else {
                int width = c < 0xC2 ? 0 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : c < 0xF5 ? 4 : 0;
                int n = 1;
                while (n < width && (p[n] & 0xC0) == 0x80) n++;
                if (width && n == width &&
                    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)p, n, NULL, 0)) {
                    sb_putn(b, (const char *)p, (size_t)n);
                    p += n - 1;
                } else sb_puts(b, "\\ufffd");
            }
        }
    }
    sb_putc(b, '"');
}

typedef struct {
    Sb sb;
    uint8_t nc[64];
    int depth, after_key;
} JW;

static void jw_pre(JW *w) {
    if (w->after_key) {
        w->after_key = 0;
        return;
    }
    if (w->depth > 0) {
        if (w->nc[w->depth]) sb_putc(&w->sb, ',');
        w->nc[w->depth] = 1;
    }
}
static void jw_open(JW *w, char c) {
    jw_pre(w);
    sb_putc(&w->sb, c);
    if (w->depth < 63) w->depth++;
    w->nc[w->depth] = 0;
}
static void jw_close(JW *w, char c) {
    sb_putc(&w->sb, c);
    if (w->depth > 0) w->depth--;
}
static void jw_obj(JW *w) { jw_open(w, '{'); }
static void jw_end(JW *w) { jw_close(w, '}'); }
static void jw_arr(JW *w) { jw_open(w, '['); }
static void jw_end_arr(JW *w) { jw_close(w, ']'); }
static void jw_key(JW *w, const char *k) {
    jw_pre(w);
    sb_jstr(&w->sb, k);
    sb_putc(&w->sb, ':');
    w->after_key = 1;
}
static void jw_num(JW *w, double v) {
    jw_pre(w);
    if (!isfinite(v)) sb_putc(&w->sb, '0');
    else if (v == floor(v) && fabs(v) < 1e15) sb_printf(&w->sb, "%.0f", v);
    else sb_printf(&w->sb, "%.9g", v);
}
static void jw_u64(JW *w, uint64_t v) {
    jw_pre(w);
    sb_printf(&w->sb, "%llu", (unsigned long long)v);
}
static void jw_int(JW *w, long long v) {
    jw_pre(w);
    sb_printf(&w->sb, "%lld", v);
}
static void jw_str(JW *w, const char *s) {
    jw_pre(w);
    sb_jstr(&w->sb, s);
}
static void jw_bool(JW *w, int v) {
    jw_pre(w);
    sb_puts(&w->sb, v ? "true" : "false");
}
static void jw_null(JW *w) {
    jw_pre(w);
    sb_puts(&w->sb, "null");
}
static void kv_num(JW *w, const char *k, double v) { jw_key(w, k), jw_num(w, v); }
static void kv_int(JW *w, const char *k, long long v) { jw_key(w, k), jw_int(w, v); }
static void kv_u64(JW *w, const char *k, uint64_t v) { jw_key(w, k), jw_u64(w, v); }
static void kv_str(JW *w, const char *k, const char *v) { jw_key(w, k), jw_str(w, v); }
static void kv_bool(JW *w, const char *k, int v) { jw_key(w, k), jw_bool(w, v); }

/* ================================================================== JSON parser (in place) */
typedef enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } JType;
typedef struct {
    JType t;
    double num;
    char *str, *key;
    int child, last, next;
} JNode;
#define J_MAX_NODES 1024
#define J_MAX_DEPTH 32
typedef struct {
    JNode n[J_MAX_NODES];
    int count;
    char *p;
    const char *err;
} JDoc;
static JDoc g_jdoc;

static int j_new(JDoc *d, JType t) {
    if (d->count >= J_MAX_NODES) {
        d->err = "too many JSON values";
        return -1;
    }
    JNode *x = &d->n[d->count];
    memset(x, 0, sizeof *x);
    x->t = t;
    x->child = x->last = x->next = -1;
    return d->count++;
}
static void j_link(JDoc *d, int parent, int child) {
    JNode *p = &d->n[parent];
    if (p->last < 0) p->child = child;
    else d->n[p->last].next = child;
    p->last = child;
}
static void j_ws(JDoc *d) {
    while (*d->p == ' ' || *d->p == '\t' || *d->p == '\n' || *d->p == '\r') d->p++;
}
static int j_hex4(const char *s, unsigned *out) {
    unsigned v = 0;
    for (int i = 0; i < 4; i++) {
        char c = s[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
        else return 0;
    }
    *out = v;
    return 1;
}
static char *j_utf8(char *w, unsigned cp) {
    if (cp < 0x80) *w++ = (char)cp;
    else if (cp < 0x800) *w++ = (char)(0xC0 | (cp >> 6)), *w++ = (char)(0x80 | (cp & 0x3F));
    else if (cp < 0x10000)
        *w++ = (char)(0xE0 | (cp >> 12)), *w++ = (char)(0x80 | ((cp >> 6) & 0x3F)), *w++ = (char)(0x80 | (cp & 0x3F));
    else
        *w++ = (char)(0xF0 | (cp >> 18)), *w++ = (char)(0x80 | ((cp >> 12) & 0x3F)),
        *w++ = (char)(0x80 | ((cp >> 6) & 0x3F)), *w++ = (char)(0x80 | (cp & 0x3F));
    return w;
}
/* *d->p == '"'. Unescapes in place: the write pointer always trails the read pointer. */
static char *j_string(JDoc *d) {
    char *start = d->p, *w = d->p, *r = d->p + 1;
    for (;;) {
        unsigned char c = (unsigned char)*r;
        if (!c) {
            d->err = "unterminated string";
            return NULL;
        }
        if (c == '"') {
            r++;
            break;
        }
        if (c < 0x20) {
            d->err = "control character in string";
            return NULL;
        }
        if (c != '\\') {
            *w++ = (char)c;
            r++;
            continue;
        }
        r++;
        switch (*r) {
        case '"': *w++ = '"'; break;
        case '\\': *w++ = '\\'; break;
        case '/': *w++ = '/'; break;
        case 'b': *w++ = '\b'; break;
        case 'f': *w++ = '\f'; break;
        case 'n': *w++ = '\n'; break;
        case 'r': *w++ = '\r'; break;
        case 't': *w++ = '\t'; break;
        case 'u': {
            unsigned cp, lo;
            if (!j_hex4(r + 1, &cp)) {
                d->err = "bad \\u escape";
                return NULL;
            }
            r += 4;
            if (cp >= 0xD800 && cp < 0xDC00 && r[1] == '\\' && r[2] == 'u' && j_hex4(r + 3, &lo) && lo >= 0xDC00 &&
                lo < 0xE000) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                r += 6;
            }
            if (!cp || (cp >= 0xD800 && cp < 0xE000)) {
                d->err = "NUL or unpaired surrogate in string";
                return NULL;
            }
            w = j_utf8(w, cp);
            break;
        }
        default: d->err = "bad escape"; return NULL;
        }
        r++;
    }
    *w = 0;
    d->p = r;
    return start;
}
static int j_value(JDoc *d, int depth) {
    if (depth > J_MAX_DEPTH) {
        d->err = "JSON nested too deeply";
        return -1;
    }
    j_ws(d);
    char c = *d->p;
    if (c == '{' || c == '[') {
        int obj = c == '{';
        int o = j_new(d, obj ? J_OBJ : J_ARR);
        if (o < 0) return -1;
        d->p++;
        j_ws(d);
        if (*d->p == (obj ? '}' : ']')) {
            d->p++;
            return o;
        }
        for (;;) {
            char *k = NULL;
            if (obj) {
                j_ws(d);
                if (*d->p != '"') {
                    d->err = "expected an object key";
                    return -1;
                }
                if (!(k = j_string(d))) return -1;
                j_ws(d);
                if (*d->p != ':') {
                    d->err = "expected ':'";
                    return -1;
                }
                d->p++;
            }
            int v = j_value(d, depth + 1);
            if (v < 0) return -1;
            if (k) {
                for (int i = d->n[o].child; i >= 0; i = d->n[i].next) {
                    if (!strcmp(d->n[i].key, k)) {
                        d->err = "duplicate object key";
                        return -1;
                    }
                }
            }
            d->n[v].key = k;
            j_link(d, o, v);
            j_ws(d);
            if (*d->p == ',') {
                d->p++;
                continue;
            }
            if (*d->p == (obj ? '}' : ']')) {
                d->p++;
                return o;
            }
            d->err = obj ? "expected ',' or '}'" : "expected ',' or ']'";
            return -1;
        }
    }
    if (c == '"') {
        int o = j_new(d, J_STR);
        if (o < 0) return -1;
        if (!(d->n[o].str = j_string(d))) return -1;
        return o;
    }
    if (!strncmp(d->p, "true", 4) || !strncmp(d->p, "false", 5)) {
        int o = j_new(d, J_BOOL);
        if (o < 0) return -1;
        d->n[o].num = *d->p == 't';
        d->p += *d->p == 't' ? 4 : 5;
        return o;
    }
    if (!strncmp(d->p, "null", 4)) {
        d->p += 4;
        return j_new(d, J_NULL);
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        char *s = d->p;
        if (*s == '-') s++;
        if (!isdigit((unsigned char)*s)) goto bad_num;
        if (*s == '0') s++;
        else while (isdigit((unsigned char)*s)) s++;
        if (*s == '.') {
            s++;
            if (!isdigit((unsigned char)*s)) goto bad_num;
            while (isdigit((unsigned char)*s)) s++;
        }
        if (*s == 'e' || *s == 'E') {
            s++;
            if (*s == '+' || *s == '-') s++;
            if (!isdigit((unsigned char)*s)) goto bad_num;
            while (isdigit((unsigned char)*s)) s++;
        }
        int o = j_new(d, J_NUM);
        if (o < 0) return -1;
        d->n[o].num = strtod(d->p, NULL);
        if (!isfinite(d->n[o].num)) {
            d->err = "number out of range";
            return -1;
        }
        d->p = s;
        return o;
    bad_num:
        d->err = "bad number";
        return -1;
    }
    d->err = c ? "unexpected character" : "unexpected end of input";
    return -1;
}
/* parse text (modified in place); empty / whitespace-only text parses as {} */
static int j_parse(JDoc *d, char *text) {
    d->count = 0;
    d->err = NULL;
    d->p = text;
    j_ws(d);
    if (!*d->p) return j_new(d, J_OBJ);
    int root = j_value(d, 0);
    if (root < 0) return -1;
    j_ws(d);
    if (*d->p) {
        d->err = "trailing characters after JSON";
        return -1;
    }
    return root;
}
static int jget(const JDoc *d, int obj, const char *key) {
    if (obj < 0 || d->n[obj].t != J_OBJ) return -1;
    for (int c = d->n[obj].child; c >= 0; c = d->n[c].next)
        if (d->n[c].key && !strcmp(d->n[c].key, key)) return c;
    return -1;
}
/* 1 = present and numeric (true/false = 1/0; "0x1A" / "12" strings accepted), 0 = absent or null,
 * -1 = present but not a number */
static int jnum(const JDoc *d, int obj, const char *key, double *out) {
    int c = jget(d, obj, key);
    if (c < 0 || d->n[c].t == J_NULL) return 0;
    if (d->n[c].t == J_NUM || d->n[c].t == J_BOOL) {
        *out = d->n[c].num;
        return 1;
    }
    if (d->n[c].t == J_STR && d->n[c].str[0]) {
        char *end;
        errno = 0;
        long long v = strtoll(d->n[c].str, &end, 0);
        if (end != d->n[c].str && !*end && errno != ERANGE) {
            *out = (double)v;
            return 1;
        }
    }
    return -1;
}
static const char *jstr(const JDoc *d, int obj, const char *key) {
    int c = jget(d, obj, key);
    return c >= 0 && d->n[c].t == J_STR ? d->n[c].str : NULL;
}
/* enum by index or by name (case-insensitive); 1 ok, 0 absent, -1 invalid */
static int jenum(const JDoc *d, int obj, const char *key, const char *const *names, int count, int *out) {
    const char *s = jstr(d, obj, key);
    if (s) {
        for (int i = 0; i < count; i++)
            if (!_stricmp(s, names[i])) {
                *out = i;
                return 1;
            }
    }
    double v;
    int r = jnum(d, obj, key, &v);
    if (r <= 0) return r == 0 && !s ? 0 : -1;
    if (v != floor(v) || v < 0 || v >= count) return -1;
    *out = (int)v;
    return 1;
}

/* ================================================================== cue routing */
static void cal_handle_record(uint32_t h, int cue, int loop, const char *src) {
    size_t slot = 0;
    while (slot < CAL_HANDLE_RING && rumble_is_playing(g.handles[slot].h)) slot++;
    if (slot == CAL_HANDLE_RING) return;
    CalHandle *r = &g.handles[slot];
    r->h = h;
    r->cue = cue;
    r->loop = loop;
    snprintf(r->src, sizeof r->src, "%s", src);
}

/* rumble_play() with an audit trail: classifies the result exactly as rumble_play() decides it
 * (every play in this process passes through here, so the per-category cooldown clock is mirrored) */
static void cal_mixer_tick(float dt) {
    if (dt > 0.0f) g.mixer_ms += dt;
    rumble_tick(dt);
}

static uint32_t cal_play(const RumblePreset *p, float gain, int cue, const char *src, int edited) {
    RumbleDebug d0;
    rumble_debug(&d0);
    uint32_t known[CAL_HANDLE_RING];
    int nk = 0;
    for (int i = 0; i < CAL_HANDLE_RING; i++)
        if (g.handles[i].h && rumble_is_playing(g.handles[i].h)) known[nk++] = g.handles[i].h;
    const char *name = cue >= 0 && cue < RUMBLE_CUE_COUNT ? CUE_NAMES[cue] : "CUSTOM";
    const char *set = cue < 0 ? "custom" : edited ? "edited" : "stock";
    int cat = p && p->cat < RUMBLE_MAX_CATS ? p->cat : 0;
    float gclamped = gain > 1.0f ? 1.0f : gain;
    uint32_t h = rumble_play(p, gain);
    if (!h) {
        const char *why;
        if (!p) why = "no preset";
        else if (g.paused) why = "paused (rumble_set_paused)";
        else if (rumble_get_master() <= 0.0f) why = "master is off";
        else if (!(gain > RMB_MIN_GAIN)) why = "gain <= RMB_MIN_GAIN";
        else if (cat && p->cooldown_ms > 0.0f && g.cat_used[cat] && g.mixer_ms - g.cat_last[cat] < p->cooldown_ms)
            why = "swallowed by the category cooldown (no playing cue of that category to refresh)";
        else why = "no voice: all RUMBLE_MAX_VOICES busy with higher tiers";
        snprintf(g.last_reason, sizeof g.last_reason, "%s", why);
        g.last_outcome = CAL_OUT_REJECT;
        cal_ev("reject", "%s %s (%s) gain %.2f rejected: %s", src, name, set, (double)gain, why);
        return 0;
    }
    int merged = 0;
    for (int i = 0; i < nk; i++)
        if (known[i] == h) merged = 1;
    if (cat) g.cat_last[cat] = g.mixer_ms, g.cat_used[cat] = 1;
    if (merged) {
        g.last_outcome = CAL_OUT_MERGED;
        snprintf(g.last_reason, sizeof g.last_reason, "merged into playing cue #%u (category %s cooldown %.0f ms)", h,
                 cal_cat_name(cat), (double)p->cooldown_ms);
        cal_ev("merge", "%s %s (%s) gain %.2f merged into #%u: category %s cooldown %.0f ms (envelope restarted, max gain)",
               src, name, set, (double)gclamped, h, cal_cat_name(cat), (double)p->cooldown_ms);
        return h;
    }
    cal_handle_record(h, cue, p->loop, src);
    if (d0.active_voices >= RUMBLE_MAX_VOICES) {
        g.last_outcome = CAL_OUT_PREEMPT;
        snprintf(g.last_reason, sizeof g.last_reason, "preempted a voice (all %d busy)", RUMBLE_MAX_VOICES);
        cal_ev("preempt", "%s %s (%s) gain %.2f -> #%u preempted a voice (lowest tier, then quietest, then oldest)", src,
               name, set, (double)gclamped, h);
    } else {
        g.last_outcome = CAL_OUT_NEW;
        snprintf(g.last_reason, sizeof g.last_reason, "new voice");
        cal_ev("cue", "%s %s (%s) gain %.2f -> #%u (%s, %.0f ms%s)", src, name, set, (double)gclamped, h,
               BUS_NAMES[p->bus < RUMBLE_BUS_COUNT ? p->bus : RUMBLE_BUS_AMBIENT], (double)cal_preset_len(p),
               p->loop ? ", loop" : "");
    }
    return h;
}

static const RumblePreset *cal_cue_preset(RumbleCue c, int edited) {
    if ((unsigned)c >= RUMBLE_CUE_COUNT) return NULL;
    return edited ? &g.edited[c] : rumble_preset(c);
}

/* rumble_hooks.c's rumble_play_cue() (renamed at compile time) */
uint32_t cal_rumble_play_cue(RumbleCue c, float gain) {
    const RumblePreset *p = cal_cue_preset(c, g.hooks_use_edited);
    g.last_routed = p;
    g.last_routed_edited = g.hooks_use_edited;
    if (!p) {
        g.last_outcome = CAL_OUT_REJECT;
        snprintf(g.last_reason, sizeof g.last_reason, "cue %d out of range", (int)c);
        cal_ev("reject", "hook cue %d out of range", (int)c);
        return 0;
    }
    uint32_t h = cal_play(p, gain, (int)c, "hook", g.hooks_use_edited);
    if (h) g.hook_handle[c] = h;
    return h;
}

/* ================================================================== hook simulator */
static void cal_stats_log(void) {
    RumbleHooksStats s;
    rumble_hooks_stats(&s);
    RumbleHooksStats *o = &g.last_stats;
#define CAL_STAT(f)                                                                    \
    if (s.f != o->f) cal_ev("hook", "stats." #f " %u -> %u", (unsigned)o->f, (unsigned)s.f);
    CAL_STAT(hits_light)
    CAL_STAT(hits_heavy)
    CAL_STAT(hits_element)
    CAL_STAT(guards)
    CAL_STAT(deaths)
    CAL_STAT(quake_impulses)
    CAL_STAT(quake_tremors)
    CAL_STAT(quakes_filtered)
    CAL_STAT(rebaselines)
#undef CAL_STAT
    *o = s;
}

/* rumble_hooks_observe() plus a mirror of its baseline / grace bookkeeping (rumble_hooks.c keeps
 * that state file-static, so the UI shows this estimate) */
static void cal_sim_observe(float dt) {
    float d = dt > 0.0f ? dt : 0.0f;
    if (d > 50.0f) d = 50.0f;
    if (g.sim_grace_est > 0.0f) g.sim_grace_est -= d;
    if (!g.sample.valid) g.sim_baselined = 0;
    else if (!g.sim_baselined || g.sim_grace_est > 0.0f) {
        if (g.sim_baselined && g.sample.action != g.last_obs_action && g.last_obs_action >= 0)
            cal_ev("hook", "grace window: action 0x%02X absorbed as the new baseline (%.0f ms grace left)",
                   (unsigned)g.sample.action, (double)(g.sim_grace_est > 0 ? g.sim_grace_est : 0));
        g.sim_baselined = 1;
    }
    g.last_obs_action = g.sample.valid ? g.sample.action : -1;
    rumble_hooks_observe(&g.sample, dt);
    cal_stats_log();
}

/* make the observers armed: baseline taken and grace over (fast-forwards the hooks clock only) */
static float cal_sim_arm(void) {
    g.sim_active = 1;
    g.sample.valid = 1;
    float ff = 0.0f;
    for (int i = 0; i < 40 && (!g.sim_baselined || g.sim_grace_est > 0.0f); i++) {
        cal_sim_observe(50.0f);
        ff += 50.0f;
    }
    if (ff > 0.0f)
        cal_ev("hook", "auto-arm: stepped rumble_hooks_observe() %.0f ms through the baseline / grace window",
               (double)ff);
    return ff;
}

static void cal_sim_reset(void) {
    rumble_hooks_reset();
    g.sim_baselined = 0;
    g.sim_grace_est = RMH_GRACE_MS;
    g.script = NULL;
    g.quake_release_at = -1.0;
    g.sample.valid = 1;
    g.sample.action = CAL_NEUTRAL_ACTION;
    g.sample.hp = -1;
    g.sample.quake = -1.0f;
    g.last_obs_action = -1;
    cal_stats_log();
}

static void cal_set_action(int a) {
    if (g.sample.action == a) return;
    const CalAction *ca = cal_action_find(a);
    cal_ev("action", "action 0x%02X -> 0x%02X %s%s%s", (unsigned)g.sample.action, (unsigned)a,
           ca ? ca->state : "(neutral)", ca ? " / " : "", ca ? (ca->death ? "Death" : HIT_NAMES[ca->kind]) : "");
    g.sample.action = a;
}

static void cal_script_start(const Scenario *sc) {
    if (g.script && g.script_i < g.script->n)
        cal_ev("hook", "scenario '%s' replaced before it finished", g.script->id);
    g.script = sc;
    g.script_i = 0;
    g.script_t0 = g.sim_ms;
    cal_ev("hook", "scenario '%s' started: %s", sc->id, sc->expect);
}

/* one action change per observed frame, so every step is seen by rumble_hooks_observe() */
static void cal_script_apply(void) {
    if (!g.script || g.script_i >= g.script->n) return;
    const SimStep *st = &g.script->steps[g.script_i];
    int single = g.script == &g.single_sc;
    if (single && g.script_i == 2) {
        if (g.sim_ms < g.single_release_at) return;
    } else if (g.sim_ms - g.script_t0 + 1e-6 < st->at) return;
    cal_set_action(st->action);
    if (single && g.script_i == 1)
        g.single_release_at = g.sim_ms + g.script->steps[2].at;
    if (++g.script_i >= g.script->n) cal_ev("hook", "scenario '%s' done", g.script->id);
}

static double cal_hold_left(void) {
    if (!g.script || g.script_i >= g.script->n) return 0.0;
    double left = g.script == &g.single_sc && g.script_i == 2
        ? g.single_release_at - g.sim_ms
        : g.script->steps[g.script->n - 1].at - (g.sim_ms - g.script_t0);
    return left > 0 ? left : 0;
}

/* ================================================================== simulation step */
static void cal_push_frame(int raw) {
    RumbleDebug d;
    rumble_debug(&d);
    uint64_t seq = ++g.frame_seq;
    CalFrame *f = &g.frames[seq % CAL_FRAME_RING];
    f->seq = seq;
    f->t_ms = g.sim_ms;
    f->raw = raw;
    if (raw) {
        f->mix_lo = g.raw_lo / 65535.0f, f->mix_hi = g.raw_hi / 65535.0f;
        f->sent_lo = g.raw_sent_lo, f->sent_hi = g.raw_sent_hi;
        f->duck = 1.0f, f->kick_lo = f->kick_hi = 0.0f;
        f->voices = 0;
        f->sends = d.sends + g.raw_sends;
    } else {
        f->mix_lo = d.mix_lo, f->mix_hi = d.mix_hi;
        f->sent_lo = d.sent_lo, f->sent_hi = d.sent_hi;
        f->duck = d.duck, f->kick_lo = d.kick_lo_ms, f->kick_hi = d.kick_hi_ms;
        f->voices = d.active_voices;
        f->sends = d.sends + g.raw_sends;
    }
}

static void cal_raw_stop(const char *why) {
    if (!g.raw_active) return;
    g.raw_active = 0;
    if (g.pad) {
        SDL_RumbleGamepad(g.pad, 0, 0, 0);
        g.raw_sends++;
    }
    g.raw_sent_lo = g.raw_sent_hi = 0;
    rumble_hard_stop(true);             /* resync the mixer's last-sent bookkeeping */
    cal_ev("raw", "raw test stopped: %s", why);
}

static void cal_raw_step(void) {
    if (g.wall_ms >= g.raw_deadline_ms) {
        cal_raw_stop("safety timeout");
        return;
    }
    RumbleDebug d;
    rumble_debug(&d);
    double since = g.wall_ms - g.raw_last_send_ms;
    int changed = g.raw_lo != g.raw_sent_lo || g.raw_hi != g.raw_sent_hi;
    double min_ms = d.min_send_interval_ms > 0 ? d.min_send_interval_ms : RMB_SEND_USB_MS;
    if (!((changed && since >= min_ms) || since >= RMB_KEEPALIVE_MS)) return;
    if (g.pad) {
        g.raw_sends++;
        if (SDL_RumbleGamepad(g.pad, g.raw_lo, g.raw_hi,
                             (uint32_t)ceil(fmin(RMB_SDL_DURATION_MS, g.raw_deadline_ms - g.wall_ms))))
            g.raw_sent_lo = g.raw_lo, g.raw_sent_hi = g.raw_hi;
    }
    g.raw_last_send_ms = g.wall_ms;
}

static void cal_step(float dt) {
    g.sim_ms += dt;
    if (g.paused && g.script) {
        g.script_t0 += dt;
        if (g.script == &g.single_sc && g.script_i == 2) g.single_release_at += dt;
    }
    if (g.paused && g.quake_release_at >= 0.0) g.quake_release_at += dt;
    if (g.raw_active) {
        cal_raw_step();
        if (g.raw_active) {
            cal_push_frame(1);
            return;
        }
    }
    if (g.sim_active && !g.paused) {
        cal_script_apply();
        if (g.quake_release_at >= 0.0 && g.sim_ms >= g.quake_release_at) {
            g.quake_release_at = -1.0;
            g.sample.quake = 0.0f;
            cal_ev("quake", "polled quake level pulse released -> 0.00");
        }
        cal_sim_observe(dt);
    }
    cal_mixer_tick(dt);
    cal_push_frame(0);
}

/* ================================================================== gamepads */
static const char *cal_conn_name(SDL_JoystickConnectionState cs) {
    switch (cs) {
    case SDL_JOYSTICK_CONNECTION_WIRED: return "wired";
    case SDL_JOYSTICK_CONNECTION_WIRELESS: return "wireless";
    case SDL_JOYSTICK_CONNECTION_UNKNOWN: return "unknown";
    default: return "invalid";
    }
}

static int cal_pad_open(SDL_JoystickID id) {
    if (g.pad && g.pad_id == id && SDL_GamepadConnected(g.pad)) return 1;
    SDL_Gamepad *gp = SDL_OpenGamepad(id);
    if (!gp) {
        cal_ev("error", "SDL_OpenGamepad(%u) failed: %s", (unsigned)id, SDL_GetError());
        return 0;
    }
    if (!SDL_GamepadConnected(gp)) {
        SDL_CloseGamepad(gp);
        return 0;
    }
    cal_raw_stop("controller changed");
    cal_sim_reset();
    g.sim_active = 0;
    SDL_Gamepad *old = g.pad;
    rumble_set_gamepad((struct SDL_Gamepad *)gp);   /* zeroes the old pad, drops every cue */
    if (old) SDL_CloseGamepad(old);
    g.pad = gp;
    g.pad_id = id;
    bool cap = SDL_GetBooleanProperty(SDL_GetGamepadProperties(gp), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false);
    cal_ev("hotplug", "active controller #%u: %s (VID %04X PID %04X, %s, %s)", (unsigned)id,
           SDL_GetGamepadName(gp) ? SDL_GetGamepadName(gp) : "?", SDL_GetGamepadVendor(gp),
           SDL_GetGamepadProduct(gp), cal_conn_name(SDL_GetGamepadConnectionState(gp)),
           cap ? "rumble capable" : "NO rumble capability");
    return 1;
}

static void cal_pad_pick_first(void) {
    int n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    for (int i = 0; ids && i < n && !g.pad; i++) cal_pad_open(ids[i]);
    SDL_free(ids);
}

static void cal_pad_removed(SDL_JoystickID id) {
    cal_ev("hotplug", "controller #%u removed", (unsigned)id);
    if (!g.pad || id != g.pad_id) return;
    cal_raw_stop("controller removed");
    cal_sim_reset();
    g.sim_active = 0;
    rumble_set_gamepad(NULL);
    SDL_CloseGamepad(g.pad);
    g.pad = NULL;
    g.pad_id = 0;
    cal_pad_pick_first();
}

static void cal_sdl_events(void) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_EVENT_GAMEPAD_ADDED:
            cal_ev("hotplug", "controller #%u added: %s", (unsigned)e.gdevice.which,
                   SDL_GetGamepadNameForID(e.gdevice.which) ? SDL_GetGamepadNameForID(e.gdevice.which) : "?");
            if (!g.pad) cal_pad_open(e.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED: cal_pad_removed(e.gdevice.which); break;
        case SDL_EVENT_QUIT: InterlockedExchange(&g.quit, 1); break;
        default: break;
        }
    }
}

/* ================================================================== JSON views */
static void json_preset(JW *w, const RumblePreset *p) {
    jw_obj(w);
    kv_num(w, "low", p->low);
    kv_num(w, "high", p->high);
    kv_num(w, "dur_lo_ms", p->dur_lo_ms);
    kv_num(w, "dur_hi_ms", p->dur_hi_ms);
    kv_int(w, "env_lo", p->env_lo);
    kv_int(w, "env_hi", p->env_hi);
    kv_int(w, "bus", p->bus);
    kv_int(w, "tier", p->tier);
    kv_int(w, "cat", p->cat);
    kv_int(w, "loop", p->loop);
    kv_num(w, "cooldown_ms", p->cooldown_ms);
    kv_num(w, "pulse_period_ms", p->pulse_period_ms);
    kv_str(w, "env_lo_name", p->env_lo < CAL_ENV_COUNT ? ENV_NAMES[p->env_lo] : "?");
    kv_str(w, "env_hi_name", p->env_hi < CAL_ENV_COUNT ? ENV_NAMES[p->env_hi] : "?");
    kv_str(w, "bus_name", p->bus < RUMBLE_BUS_COUNT ? BUS_NAMES[p->bus] : "?");
    kv_str(w, "tier_name", p->tier < CAL_TIER_COUNT ? TIER_NAMES[p->tier] : "?");
    kv_str(w, "cat_name", cal_cat_name(p->cat));
    jw_end(w);
}

static void json_pad(JW *w) {
    RumbleDebug d;
    rumble_debug(&d);
    jw_obj(w);
    kv_bool(w, "connected", g.pad != NULL);
    if (g.pad) {
        SDL_GamepadType t = SDL_GetGamepadType(g.pad);
        kv_u64(w, "instance_id", g.pad_id);
        kv_str(w, "name", SDL_GetGamepadName(g.pad) ? SDL_GetGamepadName(g.pad) : "");
        kv_int(w, "vid", SDL_GetGamepadVendor(g.pad));
        kv_int(w, "pid", SDL_GetGamepadProduct(g.pad));
        kv_str(w, "type_name", SDL_GetGamepadStringForType(t) ? SDL_GetGamepadStringForType(t) : "unknown");
        kv_str(w, "connection_state", cal_conn_name(SDL_GetGamepadConnectionState(g.pad)));
        kv_bool(w, "cap_rumble_prop",
                SDL_GetBooleanProperty(SDL_GetGamepadProperties(g.pad), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false));
    } else {
        jw_key(w, "instance_id"), jw_null(w);
        kv_str(w, "name", "");
        kv_int(w, "vid", 0);
        kv_int(w, "pid", 0);
        kv_str(w, "type_name", "");
        kv_str(w, "connection_state", "invalid");
        kv_bool(w, "cap_rumble_prop", 0);
    }
    kv_bool(w, "has_rumble", d.has_rumble);
    kv_bool(w, "wireless", d.wireless);
    kv_num(w, "min_send_interval_ms", d.min_send_interval_ms);
    jw_key(w, "all_pads");
    jw_arr(w);
    int n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    for (int i = 0; ids && i < n; i++) {
        SDL_GamepadType t = SDL_GetGamepadTypeForID(ids[i]);
        jw_obj(w);
        kv_u64(w, "instance_id", ids[i]);
        kv_str(w, "name", SDL_GetGamepadNameForID(ids[i]) ? SDL_GetGamepadNameForID(ids[i]) : "");
        kv_int(w, "vid", SDL_GetGamepadVendorForID(ids[i]));
        kv_int(w, "pid", SDL_GetGamepadProductForID(ids[i]));
        kv_str(w, "type_name", SDL_GetGamepadStringForType(t) ? SDL_GetGamepadStringForType(t) : "unknown");
        kv_bool(w, "active", g.pad && ids[i] == g.pad_id);
        jw_end(w);
    }
    SDL_free(ids);
    jw_end_arr(w);
    jw_end(w);
}

static void json_config(JW *w) {
    jw_obj(w);
    kv_num(w, "master", rumble_get_master());
    kv_bool(w, "master_locked", rumble_master_locked());
    int level = -1;
    for (int i = 0; i < RUMBLE_LEVEL_COUNT; i++)
        if (fabsf(rumble_get_master() - rumble_level_gain(i)) < 1e-4f) level = i;
    kv_int(w, "level", level);
    kv_str(w, "level_name", level >= 0 ? LEVEL_NAMES[level] : "custom");
    kv_num(w, "sustain", rumble_get_sustain());
    kv_num(w, "floor_lo", g.floor_lo);
    kv_num(w, "floor_hi", g.floor_hi);
    kv_num(w, "gamma", g.gamma);
    kv_bool(w, "paused", g.paused);
    kv_int(w, "sim_hz", g.sim_hz);
    kv_bool(w, "hooks_use_edited", g.hooks_use_edited);
    kv_bool(w, "raw_active", g.raw_active);
    kv_int(w, "raw_lo", g.raw_lo);
    kv_int(w, "raw_hi", g.raw_hi);
    kv_num(w, "raw_remaining_ms", g.raw_active ? fmax(0.0, g.raw_deadline_ms - g.wall_ms) : 0.0);
    kv_num(w, "raw_timeout_ms", g.raw_timeout_ms);
    jw_end(w);
}

static void json_constants(JW *w) {
    struct {
        const char *name;
        double v;
        const char *src;
    } C[] = {
#define CC(n) {#n, (double)(n), CALSRC_##n}
        CC(RMB_DUCK_LEVEL), CC(RMB_DUCK_RELEASE_MS), CC(RMB_RESUME_FADE_MS), CC(RMB_DT_CLAMP_MS),
        CC(RMB_HITCH_MS), CC(RMB_KICK_LO_MS), CC(RMB_KICK_HI_MS), CC(RMB_KICK_MAX_TARGET),
        CC(RMB_SEND_USB_MS), CC(RMB_SEND_BT_MS), CC(RMB_ONSET_MIN_MS), CC(RMB_KEEPALIVE_MS),
        CC(RMB_SDL_DURATION_MS), CC(RMB_QUANT), CC(RMB_MIN_GAIN),
        {"RUMBLE_MAX_VOICES", RUMBLE_MAX_VOICES, "rumble.h"}, {"RUMBLE_MAX_CATS", RUMBLE_MAX_CATS, "rumble.h"},
        CC(RMH_GRACE_MS), CC(RMH_MERGE_MS), CC(RMH_HEAVY_DROP), CC(RMH_QUAKE_MIN), CC(RMH_QUAKE_IMPULSE_RISE),
        CC(RMH_QUAKE_IMPULSE_LEVEL), CC(RMH_QUAKE_TREMOR_LEVEL), CC(RMH_QUAKE_TREMOR_HOLD_MS),
        CC(RMH_QUAKE_TREMOR_MAX_MS), CC(RMH_PUSH_TREMOR_MIN_MS), CC(RMH_ACTION_COUNT),
        CC(CAL_DEF_FLOOR_LO), CC(CAL_DEF_FLOOR_HI), CC(CAL_DEF_GAMMA), CC(CAL_DEF_SUSTAIN), CC(CAL_DEF_MASTER),
#undef CC
    };
    int n = (int)(sizeof C / sizeof *C);
    jw_key(w, "constants");
    jw_obj(w);
    for (int i = 0; i < n; i++) kv_num(w, C[i].name, C[i].v);
    jw_end(w);
    jw_key(w, "constants_source");
    jw_obj(w);
    for (int i = 0; i < n; i++) kv_str(w, C[i].name, C[i].src);
    jw_end(w);
}

static void json_hooks(JW *w) {
    RumbleHooksStats s;
    rumble_hooks_stats(&s);
    jw_obj(w);
    jw_key(w, "stats");
    jw_obj(w);
    kv_u64(w, "hits_light", s.hits_light);
    kv_u64(w, "hits_heavy", s.hits_heavy);
    kv_u64(w, "hits_element", s.hits_element);
    kv_u64(w, "guards", s.guards);
    kv_u64(w, "deaths", s.deaths);
    kv_u64(w, "quake_impulses", s.quake_impulses);
    kv_u64(w, "quake_tremors", s.quake_tremors);
    kv_u64(w, "quakes_filtered", s.quakes_filtered);
    kv_u64(w, "rebaselines", s.rebaselines);
    jw_end(w);
    kv_bool(w, "sim_active", g.sim_active);
    kv_bool(w, "valid", g.sample.valid);
    kv_int(w, "action", g.sample.action);
    const CalAction *ca = cal_action_find(g.sample.action);
    kv_str(w, "action_name", ca ? ca->state : "(neutral)");
    kv_int(w, "hp", g.sample.hp);
    kv_num(w, "quake", g.sample.quake);
    kv_num(w, "hold_left_ms", cal_hold_left());
    kv_num(w, "quake_release_ms", g.quake_release_at >= 0 ? g.quake_release_at - g.sim_ms : 0.0);
    kv_num(w, "grace_ms_est", g.sim_grace_est > 0 ? g.sim_grace_est : 0);
    kv_bool(w, "baselined_est", g.sim_baselined);
    kv_str(w, "scenario", g.script && g.script_i < g.script->n ? g.script->id : "");
    kv_bool(w, "use_edited", g.hooks_use_edited);
    kv_int(w, "probe_player_hp", albw_rumble_player_hp());
    kv_num(w, "probe_camera_quake_level", albw_camera_quake_level());
    jw_key(w, "active_loops");
    jw_arr(w);
    for (int i = 0; i < CAL_HANDLE_RING; i++) {
        const CalHandle *r = &g.handles[i];
        if (!r->h || !r->loop || !rumble_is_playing(r->h)) continue;
        jw_obj(w);
        kv_u64(w, "handle", r->h);
        kv_str(w, "cue_name", r->cue >= 0 ? CUE_NAMES[r->cue] : "CUSTOM");
        kv_str(w, "source", r->src);
        jw_end(w);
    }
    jw_end_arr(w);
    jw_end(w);
}

static void api_state(JW *w, uint64_t since, uint64_t esince) {
    RumbleDebug d;
    rumble_debug(&d);
    jw_obj(w);
    kv_bool(w, "ok", 1);
    jw_key(w, "pad");
    json_pad(w);
    jw_key(w, "debug");
    jw_obj(w);
    kv_num(w, "mix_lo", d.mix_lo);
    kv_num(w, "mix_hi", d.mix_hi);
    kv_int(w, "sent_lo", g.raw_active ? g.raw_sent_lo : d.sent_lo);
    kv_int(w, "sent_hi", g.raw_active ? g.raw_sent_hi : d.sent_hi);
    kv_num(w, "duck", d.duck);
    kv_num(w, "kick_lo_ms", d.kick_lo_ms);
    kv_num(w, "kick_hi_ms", d.kick_hi_ms);
    kv_int(w, "active_voices", d.active_voices);
    kv_num(w, "now_ms", d.now_ms);
    kv_u64(w, "sends", d.sends);
    kv_u64(w, "raw_sends", g.raw_sends);
    kv_bool(w, "is_active_target", rumble_is_active_target());
    kv_num(w, "sim_ms", g.sim_ms);
    kv_u64(w, "dropped_steps", g.dropped_steps);
    jw_end(w);
    jw_key(w, "config");
    json_config(w);
    json_constants(w);
    jw_key(w, "hooks");
    json_hooks(w);
    uint64_t oldest = g.frame_seq >= CAL_FRAME_RING ? g.frame_seq - CAL_FRAME_RING + 1 : 1;
    uint64_t from = since >= g.frame_seq ? g.frame_seq + 1 : (since + 1 > oldest ? since + 1 : oldest);
    kv_str(w, "session", g.session);
    kv_u64(w, "frame_seq", g.frame_seq);
    jw_key(w, "frames");
    jw_arr(w);
    for (uint64_t s = from; s <= g.frame_seq; s++) {
        const CalFrame *f = &g.frames[s % CAL_FRAME_RING];
        jw_obj(w);
        kv_u64(w, "seq", f->seq);
        kv_num(w, "t_ms", floor(f->t_ms * 100.0 + 0.5) / 100.0);
        kv_num(w, "mix_lo", f->mix_lo);
        kv_num(w, "mix_hi", f->mix_hi);
        kv_int(w, "sent_lo", f->sent_lo);
        kv_int(w, "sent_hi", f->sent_hi);
        kv_num(w, "duck", f->duck);
        kv_num(w, "kick_lo", f->kick_lo);
        kv_num(w, "kick_hi", f->kick_hi);
        kv_int(w, "active_voices", f->voices);
        kv_u64(w, "sends", f->sends);
        kv_int(w, "raw", f->raw);
        jw_end(w);
    }
    jw_end_arr(w);
    uint64_t eold = g.event_seq >= CAL_EVENT_RING ? g.event_seq - CAL_EVENT_RING + 1 : 1;
    uint64_t efrom = esince >= g.event_seq ? g.event_seq + 1 : (esince + 1 > eold ? esince + 1 : eold);
    kv_u64(w, "event_seq", g.event_seq);
    jw_key(w, "events");
    jw_arr(w);
    for (uint64_t s = efrom; s <= g.event_seq; s++) {
        const CalEvent *e = &g.events[s % CAL_EVENT_RING];
        jw_obj(w);
        kv_u64(w, "seq", e->seq);
        kv_num(w, "t_ms", floor(e->t_ms * 10.0 + 0.5) / 10.0);
        kv_str(w, "kind", e->kind);
        kv_str(w, "msg", e->msg);
        jw_end(w);
    }
    jw_end_arr(w);
    jw_end(w);
}

static void api_presets(JW *w) {
    jw_obj(w);
    kv_bool(w, "ok", 1);
    jw_key(w, "cues");
    jw_arr(w);
    for (int c = 0; c < RUMBLE_CUE_COUNT; c++) {
        const RumblePreset *st = rumble_preset((RumbleCue)c);
        jw_obj(w);
        kv_int(w, "id", c);
        kv_str(w, "name", CUE_NAMES[c]);
        kv_str(w, "label", CUE_LABELS[c]);
        kv_str(w, "cat_name", cal_cat_name(st->cat));
        kv_bool(w, "modified", !cal_presets_equal(st, &g.edited[c]));
        jw_key(w, "stock");
        json_preset(w, st);
        jw_key(w, "edited");
        json_preset(w, &g.edited[c]);
        jw_end(w);
    }
    jw_end_arr(w);
    jw_key(w, "enums");
    jw_obj(w);
#define CAL_ENUM_ARR(key, arr, n)                         \
    jw_key(w, key);                                       \
    jw_arr(w);                                            \
    for (int i = 0; i < (n); i++) jw_str(w, (arr)[i]);    \
    jw_end_arr(w);
    CAL_ENUM_ARR("env", ENV_NAMES, CAL_ENV_COUNT)
    CAL_ENUM_ARR("bus", BUS_NAMES, RUMBLE_BUS_COUNT)
    CAL_ENUM_ARR("tier", TIER_NAMES, CAL_TIER_COUNT)
    CAL_ENUM_ARR("cat", CAT_NAMES, CAL_CAT_NAMED)
    CAL_ENUM_ARR("cue", CUE_NAMES, RUMBLE_CUE_COUNT)
#undef CAL_ENUM_ARR
    jw_end(w);
    jw_end(w);
}

static void api_triggers(JW *w) {
    jw_obj(w);
    kv_bool(w, "ok", 1);
    kv_int(w, "count", CAL_ACTION_N);
    kv_str(w, "source", "native/platform/rumble_hooks.c (player action enum, rumble_hooks_action_hit_kind / _is_death)");
    kv_str(w, "action_source",
           "*(s16 *)(*(u32 *)(*data_0070FB60 + 0x14) + 0x42): PlayerData +0x14 action object, +0x42 action id "
           "(rows of data_007111A8, 178 rows)");
    jw_key(w, "actions");
    jw_arr(w);
    for (int i = 0; i < CAL_ACTION_N; i++) {
        const CalAction *a = &CAL_ACTIONS[i];
        char hex[8];
        snprintf(hex, sizeof hex, "0x%02X", (unsigned)a->id);
        int cue = cal_kind_cue(a->kind, a->death);
        jw_obj(w);
        kv_int(w, "id", a->id);
        kv_str(w, "hex", hex);
        kv_str(w, "state", a->state);
        kv_str(w, "ident", a->ident);
        kv_str(w, "group", cal_action_group(a));
        kv_str(w, "hit_kind", a->death ? "Death" : HIT_NAMES[a->kind]);
        kv_int(w, "live_hit_kind", rumble_hooks_action_hit_kind(a->id));
        kv_bool(w, "live_is_death", rumble_hooks_action_is_death(a->id));
        if (cue >= 0) kv_str(w, "cue", CUE_NAMES[cue]);
        else jw_key(w, "cue"), jw_null(w);
        kv_str(w, "note", a->note);
        jw_end(w);
    }
    jw_end_arr(w);
    jw_key(w, "hp_rules");
    jw_obj(w);
    kv_int(w, "RMH_HEAVY_DROP", RMH_HEAVY_DROP);
    kv_str(w, "light", "HP drop < RMH_HEAVY_DROP quarter hearts (< 2 hearts) -> HIT_LIGHT");
    kv_str(w, "heavy", "HP drop >= RMH_HEAVY_DROP quarter hearts (>= 2 hearts at once) -> HIT_HEAVY");
    kv_str(w, "death", "HP reaching 0 -> DEATH (once, until a non-death, non-Resurge action clears the latch)");
    kv_str(w, "merge", "an action hit and its HP drop within RMH_MERGE_MS merge (the stronger wins)");
    kv_str(w, "albw_status",
           "albw_rumble_player_hp() is a weak stub returning -1 in ALBW today (live HP field not identified): HP-drop "
           "detection is inactive in the game; this tool drives sample.hp directly");
    kv_int(w, "probe_value", albw_rumble_player_hp());
    jw_end(w);
    jw_key(w, "quake_rules");
    jw_obj(w);
    kv_num(w, "RMH_QUAKE_MIN", RMH_QUAKE_MIN);
    kv_num(w, "RMH_QUAKE_IMPULSE_RISE", RMH_QUAKE_IMPULSE_RISE);
    kv_num(w, "RMH_QUAKE_IMPULSE_LEVEL", RMH_QUAKE_IMPULSE_LEVEL);
    kv_num(w, "RMH_QUAKE_TREMOR_LEVEL", RMH_QUAKE_TREMOR_LEVEL);
    kv_num(w, "RMH_QUAKE_TREMOR_HOLD_MS", RMH_QUAKE_TREMOR_HOLD_MS);
    kv_num(w, "RMH_QUAKE_TREMOR_MAX_MS", RMH_QUAKE_TREMOR_MAX_MS);
    kv_num(w, "RMH_PUSH_TREMOR_MIN_MS", RMH_PUSH_TREMOR_MIN_MS);
    kv_str(w, "push",
           "rumble_hooks_camera_quake(magnitude, duration_ms): < 0.15 filtered; else QUAKE_IMPULSE at gain magnitude; "
           "duration > 400 ms adds a QUAKE_TREMOR at 0.8 x magnitude for the duration (max 4 s)");
    kv_str(w, "poll",
           "albw_camera_quake_level() each frame: < 0.15 noise; a rise >= 0.15 in one frame to >= 0.2 -> impulse; "
           ">= 0.3 held 250 ms -> tremor (stops below 0.15, at most 4 s, then waits for the level to drop)");
    kv_str(w, "albw_status",
           "no call site of rumble_hooks_camera_quake() and albw_camera_quake_level() is a weak stub returning -1 in "
           "ALBW today: camera-quake rumble is inactive in the game until a shake site is wired");
    kv_num(w, "probe_value", albw_camera_quake_level());
    jw_end(w);
    jw_key(w, "scenarios");
    jw_arr(w);
    for (int i = 0; i < CAL_SCENARIO_N; i++) {
        jw_obj(w);
        kv_str(w, "id", SCENARIOS[i].id);
        kv_str(w, "label", SCENARIOS[i].label);
        kv_str(w, "expect", SCENARIOS[i].expect);
        jw_end(w);
    }
    jw_end_arr(w);
    jw_end(w);
}

/* ================================================================== API: POST handlers */
typedef struct {
    int status;
    char err[200];
} ApiErr;

static int api_fail(ApiErr *e, int status, const char *fmt, ...) CAL_PRINTF(3, 4);
static int api_fail(ApiErr *e, int status, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(e->err, sizeof e->err, fmt, ap);
    va_end(ap);
    e->status = status;
    return -1;
}

/* fields of obj applied onto *out (validated; only on success) */
static int cal_preset_apply(const JDoc *d, int obj, RumblePreset *out, ApiErr *e) {
    if (d->n[obj].t != J_OBJ) return api_fail(e, 400, "preset must be an object");
    RumblePreset p = *out;
    double v;
    int r, iv;
    struct {
        const char *key;
        float *dst;
        double hi;
    } F[] = {{"low", &p.low, 1.0},
             {"high", &p.high, 1.0},
             {"dur_lo_ms", &p.dur_lo_ms, CAL_MAX_DUR_MS},
             {"dur_hi_ms", &p.dur_hi_ms, CAL_MAX_DUR_MS},
             {"cooldown_ms", &p.cooldown_ms, CAL_MAX_COOLDOWN_MS},
             {"pulse_period_ms", &p.pulse_period_ms, CAL_MAX_PULSE_MS}};
    for (int i = 0; i < (int)(sizeof F / sizeof *F); i++) {
        r = jnum(d, obj, F[i].key, &v);
        if (r < 0 || (r > 0 && !isfinite(v))) return api_fail(e, 400, "%s must be a finite number", F[i].key);
        if (r > 0) *F[i].dst = (float)cal_clampd(v, 0.0, F[i].hi, *F[i].dst);
    }
    struct {
        const char *key;
        uint8_t *dst;
        const char *const *names;
        int n;
    } E[] = {{"env_lo", &p.env_lo, ENV_NAMES, CAL_ENV_COUNT},
             {"env_hi", &p.env_hi, ENV_NAMES, CAL_ENV_COUNT},
             {"bus", &p.bus, BUS_NAMES, RUMBLE_BUS_COUNT},
             {"tier", &p.tier, TIER_NAMES, CAL_TIER_COUNT}};
    for (int i = 0; i < (int)(sizeof E / sizeof *E); i++) {
        r = jenum(d, obj, E[i].key, E[i].names, E[i].n, &iv);
        if (r < 0) return api_fail(e, 400, "%s must be an index 0..%d or a name", E[i].key, E[i].n - 1);
        if (r > 0) *E[i].dst = (uint8_t)iv;
    }
    r = jenum(d, obj, "cat", CAT_NAMES, CAL_CAT_NAMED, &iv);
    if (r < 0) {
        r = jnum(d, obj, "cat", &v);
        if (r <= 0 || v != floor(v) || v < 0 || v >= RUMBLE_MAX_CATS)
            return api_fail(e, 400, "cat must be an integer 0..%d", RUMBLE_MAX_CATS - 1);
        iv = (int)v;
    }
    if (r > 0) p.cat = (uint8_t)iv;
    r = jnum(d, obj, "loop", &v);
    if (r < 0 || (r > 0 && v != 0 && v != 1)) return api_fail(e, 400, "loop must be 0 or 1");
    if (r > 0) p.loop = (uint8_t)v;
    *out = p;
    return 0;
}

static int cal_parse_cue(const JDoc *d, int obj, const char *key) {
    int iv;
    int r = jenum(d, obj, key, CUE_NAMES, RUMBLE_CUE_COUNT, &iv);
    return r > 0 ? iv : -1;
}

static void cal_apply_floors(void) { rumble_set_floors(g.floor_lo, g.floor_hi, g.gamma); }

static int cal_parse_floors(const JDoc *d, int root, float *lo, float *hi, float *gamma, ApiErr *e) {
    double v;
    int r;
    if ((r = jnum(d, root, "floor_lo", &v)) != 0) {
        if (r < 0 || !isfinite(v)) return api_fail(e, 400, "floor_lo must be 0..1");
        *lo = (float)cal_clampd(v, 0, 1, *lo);
    }
    if ((r = jnum(d, root, "floor_hi", &v)) != 0) {
        if (r < 0 || !isfinite(v)) return api_fail(e, 400, "floor_hi must be 0..1");
        *hi = (float)cal_clampd(v, 0, 1, *hi);
    }
    if ((r = jnum(d, root, "gamma", &v)) != 0) {
        if (r < 0 || !((float)v > 0.1f && (float)v < 4.0f)) return api_fail(e, 400, "gamma must be in (0.1, 4) (rumble_set_floors)");
        *gamma = (float)v;
    }
    return 0;
}

static int cal_import_presets(const JDoc *d, int batch, int floors, JW *w, ApiErr *e) {
    if (d->n[batch].t != J_ARR || (floors >= 0 && d->n[floors].t != J_OBJ))
        return api_fail(e, 400, "expected a preset batch array and optional floors object");
    RumblePreset staged[RUMBLE_CUE_COUNT];
    memcpy(staged, g.edited, sizeof staged);
    unsigned seen = 0;
    for (int item = d->n[batch].child; item >= 0; item = d->n[item].next) {
        int cue = cal_parse_cue(d, item, "cue"), preset = jget(d, item, "preset");
        if (cue < 0 || preset < 0 || (seen & (1u << cue)))
            return api_fail(e, 400, "each batch entry needs a unique cue and a preset");
        if (cal_preset_apply(d, preset, &staged[cue], e)) return -1;
        seen |= 1u << cue;
    }
    if (!seen && floors < 0) return api_fail(e, 400, "empty preset batch");
    float lo = g.floor_lo, hi = g.floor_hi, gamma = g.gamma;
    if (floors >= 0 && cal_parse_floors(d, floors, &lo, &hi, &gamma, e)) return -1;
    memcpy(g.edited, staged, sizeof staged);
    g.floor_lo = lo, g.floor_hi = hi, g.gamma = gamma;
    cal_apply_floors();
    cal_ev("config", "preset batch imported");
    jw_obj(w);
    kv_bool(w, "ok", 1);
    jw_end(w);
    return 0;
}

static int api_post(const char *path, const JDoc *d, int root, JW *w, ApiErr *e) {
    double v;
    int r;
    if (!strcmp(path, "/api/presets/update")) {
        int batch = jget(d, root, "batch");
        if (batch >= 0) return cal_import_presets(d, batch, jget(d, root, "floors"), w, e);
        int cue = cal_parse_cue(d, root, "cue");
        if (cue < 0) return api_fail(e, 400, "cue must be 0..6 or a cue name");
        int obj = jget(d, root, "preset");
        if (obj < 0) obj = root;
        if (cal_preset_apply(d, obj, &g.edited[cue], e)) return -1;
        cal_ev("config", "edited preset %s updated%s", CUE_NAMES[cue],
               cal_presets_equal(&g.edited[cue], rumble_preset((RumbleCue)cue)) ? " (equals stock)" : "");
        jw_obj(w);
        kv_bool(w, "ok", 1);
        kv_int(w, "cue", cue);
        kv_bool(w, "modified", !cal_presets_equal(&g.edited[cue], rumble_preset((RumbleCue)cue)));
        jw_key(w, "edited");
        json_preset(w, &g.edited[cue]);
        jw_end(w);
        return 0;
    }
    if (!strcmp(path, "/api/presets/reset")) {
        const char *s = jstr(d, root, "cue");
        double all = 0;
        if ((s && !_stricmp(s, "all")) || (jnum(d, root, "all", &all) > 0 && all)) {
            for (int c = 0; c < RUMBLE_CUE_COUNT; c++) g.edited[c] = *rumble_preset((RumbleCue)c);
            cal_ev("config", "all edited presets reset to stock");
        } else {
            int cue = cal_parse_cue(d, root, "cue");
            if (cue < 0) return api_fail(e, 400, "cue must be 0..6, a cue name or \"all\"");
            g.edited[cue] = *rumble_preset((RumbleCue)cue);
            cal_ev("config", "edited preset %s reset to stock", CUE_NAMES[cue]);
        }
        jw_obj(w);
        kv_bool(w, "ok", 1);
        jw_end(w);
        return 0;
    }
    if (!strcmp(path, "/api/play")) {
        double gain = 1.0, force_loop = 0, use_edited = 1;
        if (jnum(d, root, "gain", &gain) < 0 || !isfinite(gain)) return api_fail(e, 400, "gain must be a number");
        gain = cal_clampd(gain, 0.0, 1.0, 1.0);
        if (jnum(d, root, "force_loop", &force_loop) < 0) return api_fail(e, 400, "force_loop must be 0|1");
        if (jnum(d, root, "use_edited", &use_edited) < 0) return api_fail(e, 400, "use_edited must be 0|1");
        RumblePreset p;
        int cue = -1, custom = jget(d, root, "custom");
        if (custom >= 0) {
            if (d->n[custom].t != J_OBJ) return api_fail(e, 400, "custom must be an object");
            memset(&p, 0, sizeof p);
            if (cal_preset_apply(d, custom, &p, e)) return -1;
        } else {
            cue = cal_parse_cue(d, root, "cue");
            if (cue < 0) return api_fail(e, 400, "cue must be 0..6 or a cue name (or pass custom:{...})");
            p = *cal_cue_preset((RumbleCue)cue, use_edited != 0);
        }
        if (force_loop) {
            p.loop = 1;
            p.cooldown_ms = 0;  /* an explicit audition must start its own loop */
            if (p.dur_lo_ms <= 0 && p.low > 0) p.dur_lo_ms = 1;
            if (p.dur_hi_ms <= 0 && p.high > 0) p.dur_hi_ms = 1;
        }
        cal_raw_stop("cue played");
        uint32_t h = cal_play(&p, (float)gain, cue, "api", custom < 0 && use_edited != 0);
        jw_obj(w);
        kv_bool(w, "ok", h != 0);
        kv_u64(w, "handle", h);
        kv_str(w, "reason", g.last_reason);
        kv_str(w, "outcome", g.last_outcome == CAL_OUT_NEW ? "new" : g.last_outcome == CAL_OUT_MERGED ? "merged"
                             : g.last_outcome == CAL_OUT_PREEMPT ? "preempted" : "rejected");
        kv_bool(w, "loop", p.loop);
        jw_end(w);
        return 0;
    }
    if (!strcmp(path, "/api/stop_handle")) {
        if (jnum(d, root, "handle", &v) <= 0 || v < 1 || v > UINT32_MAX || v != floor(v)) return api_fail(e, 400, "valid handle required");
        uint32_t h = (uint32_t)v;
        int was = rumble_is_playing(h);
        rumble_stop(h);
        cal_ev("stop", "rumble_stop(#%u)%s", h, was ? "" : " (was not playing)");
        jw_obj(w);
        kv_bool(w, "ok", 1);
        kv_bool(w, "was_playing", was);
        jw_end(w);
        return 0;
    }
    if (!strcmp(path, "/api/select_pad")) {
        if (jnum(d, root, "instance_id", &v) <= 0 || v < 1 || v > UINT32_MAX || v != floor(v)) return api_fail(e, 400, "valid instance_id required");
        if (!cal_pad_open((SDL_JoystickID)v)) return api_fail(e, 404, "cannot open gamepad %.0f", v);
        jw_obj(w);
        kv_bool(w, "ok", 1);
        jw_key(w, "pad");
        json_pad(w);
        jw_end(w);
        return 0;
    }
    if (!strcmp(path, "/api/config")) {
        int changed = 0;
        float master = rumble_get_master(), sustain = rumble_get_sustain();
        int paused = g.paused, hz = g.sim_hz, edited = g.hooks_use_edited;
        if ((r = jnum(d, root, "level", &v)) != 0) {
            if (r < 0 || v != floor(v) || v < 0 || v >= RUMBLE_LEVEL_COUNT) return api_fail(e, 400, "level must be 0..3");
            master = rumble_level_gain((int)v);
            changed++;
        }
        if ((r = jnum(d, root, "master", &v)) != 0) {
            if (r < 0 || !isfinite(v)) return api_fail(e, 400, "master must be 0..1");
            master = (float)cal_clampd(v, 0, 1, 1);
            changed++;
        }
        if ((r = jnum(d, root, "sustain", &v)) != 0) {
            if (r < 0 || !isfinite(v)) return api_fail(e, 400, "sustain must be 0..1");
            sustain = (float)cal_clampd(v, 0, 1, CAL_DEF_SUSTAIN);
            changed++;
        }
        float flo = g.floor_lo, fhi = g.floor_hi, gam = g.gamma;
        if (cal_parse_floors(d, root, &flo, &fhi, &gam, e)) return -1;
        if ((r = jnum(d, root, "paused", &v)) != 0) {
            if (r < 0) return api_fail(e, 400, "paused must be a bool");
            paused = v != 0;
            changed++;
        }
        if ((r = jnum(d, root, "sim_hz", &v)) != 0) {
            if (r < 0 || (v != 30 && v != 60 && v != 120)) return api_fail(e, 400, "sim_hz must be 30, 60 or 120");
            hz = (int)v;
            changed++;
        }
        if ((r = jnum(d, root, "hooks_use_edited", &v)) != 0) {
            if (r < 0) return api_fail(e, 400, "hooks_use_edited must be a bool");
            edited = v != 0;
            changed++;
        }
        if (flo != g.floor_lo || fhi != g.floor_hi || gam != g.gamma) {
            g.floor_lo = flo, g.floor_hi = fhi, g.gamma = gam;
            cal_apply_floors();
            changed++;
        }
        if (paused && !g.paused) cal_raw_stop("paused");
        g.paused = paused;
        g.sim_hz = hz;
        g.hooks_use_edited = edited;
        rumble_set_master(master);
        rumble_set_sustain(sustain);
        rumble_set_paused(paused);
        if (changed)
            cal_ev("config", "master %.2f%s sustain %.2f floors %.3f/%.3f gamma %.2f %s %d Hz hooks->%s",
                   (double)rumble_get_master(), rumble_master_locked() ? " (locked)" : "", (double)rumble_get_sustain(),
                   (double)g.floor_lo, (double)g.floor_hi, (double)g.gamma, g.paused ? "PAUSED" : "running", g.sim_hz,
                   g.hooks_use_edited ? "edited" : "stock");
        jw_obj(w);
        kv_bool(w, "ok", 1);
        jw_key(w, "config");
        json_config(w);
        jw_end(w);
        return 0;
    }
    if (!strcmp(path, "/api/raw")) {
        double active = 0;
        if (jnum(d, root, "active", &active) < 0) return api_fail(e, 400, "active must be a bool");
        if (!active) {
            cal_raw_stop("stopped by the UI");
        } else {
            if (g.paused) return api_fail(e, 400, "resume before starting a raw test");
            double lo = g.raw_lo, hi = g.raw_hi, to = CAL_RAW_TIMEOUT_MAX;
            if (jnum(d, root, "lo", &lo) < 0 || jnum(d, root, "hi", &hi) < 0 || jnum(d, root, "timeout_ms", &to) < 0)
                return api_fail(e, 400, "lo / hi / timeout_ms must be numbers");
            g.raw_lo = (uint16_t)cal_clampd(floor(lo + 0.5), 0, 65535, 0);
            g.raw_hi = (uint16_t)cal_clampd(floor(hi + 0.5), 0, 65535, 0);
            g.raw_timeout_ms = cal_clampd(to, CAL_RAW_TIMEOUT_MIN, CAL_RAW_TIMEOUT_MAX, CAL_RAW_TIMEOUT_MAX);
            g.raw_deadline_ms = g.wall_ms + g.raw_timeout_ms;
            if (!g.raw_active) {
                cal_sim_reset();
                g.sim_active = 0;
                rumble_hard_stop(true);
                g.raw_active = 1;
                g.raw_last_send_ms = -1e9;
                cal_ev("raw", "raw SDL_RumbleGamepad test: lo %u hi %u (mixer bypassed, safety timeout %.0f ms)%s",
                       g.raw_lo, g.raw_hi, g.raw_timeout_ms, g.pad ? "" : " - no controller connected");
            }
        }
        jw_obj(w);
        kv_bool(w, "ok", 1);
        kv_bool(w, "has_pad", g.pad != NULL);
        jw_key(w, "config");
        json_config(w);
        jw_end(w);
        return 0;
    }
    if (!strcmp(path, "/api/stop")) {
        double kill = 1;
        if (jnum(d, root, "kill_loops", &kill) < 0) return api_fail(e, 400, "kill_loops must be 0|1");
        cal_raw_stop("hard stop");
        rumble_hard_stop(kill != 0);
        if (kill) {
            cal_sim_reset();
            g.sim_active = 0;
        }
        cal_ev("stop", "rumble_hard_stop(%s)%s", kill ? "true" : "false",
               kill ? "" : ": loops suspended (Pause then Resume fades them back in)");
        jw_obj(w);
        kv_bool(w, "ok", 1);
        jw_end(w);
        return 0;
    }
    if (!strcmp(path, "/api/hook/action")) {
        const char *sc = jstr(d, root, "scenario");
        const Scenario *chosen = NULL;
        if (sc) {
            for (int i = 0; i < CAL_SCENARIO_N; i++)
                if (!strcmp(sc, SCENARIOS[i].id)) chosen = &SCENARIOS[i];
            if (!chosen) return api_fail(e, 400, "unknown scenario '%.60s'", sc);
        } else {
            double a, hold = 400;
            if (jnum(d, root, "action", &a) <= 0 || a != floor(a) || a < 0 || a >= 0x8000)
                return api_fail(e, 400, "action (id, e.g. 11 or \"0x0B\") or scenario required");
            if (jnum(d, root, "hold_ms", &hold) < 0) return api_fail(e, 400, "hold_ms must be a number");
            hold = cal_clampd(hold, 20, 10000, 400);
            g.single[0] = (SimStep){0, CAL_NEUTRAL_ACTION};
            g.single[1] = (SimStep){1, (int)a};
            g.single[2] = (SimStep){(float)hold, CAL_NEUTRAL_ACTION};
            const CalAction *ca = cal_action_find((int)a);
            g.single_sc = (Scenario){"single", "single action pulse",
                                     ca ? ca->state : "untracked action id (never a cue)", 0, 3, {{0, 0}}};
            memcpy(g.single_sc.steps, g.single, sizeof g.single);
            chosen = &g.single_sc;
        }
        if (g.raw_active) cal_raw_stop("hook simulation");
        float ff = 0.0f;
        if (chosen->grace_test) {
            cal_sim_reset();
            g.sim_active = 1;
            cal_ev("hook", "rumble_hooks_reset(): baseline + %.0f ms grace window restarted", (double)RMH_GRACE_MS);
        } else {
            ff = cal_sim_arm();
        }
        cal_script_start(chosen);
        jw_obj(w);
        kv_bool(w, "ok", 1);
        kv_str(w, "scenario", chosen->id);
        kv_str(w, "expect", chosen->expect);
        kv_int(w, "steps", chosen->n);
        kv_num(w, "fast_forward_ms", ff);
        jw_end(w);
        return 0;
    }
    if (!strcmp(path, "/api/hook/hp")) {
        double set = 0, delta = 0, init = CAL_HP_INIT, zero = 0, unknown = 0;
        int rs = jnum(d, root, "hp", &set), rd = jnum(d, root, "delta", &delta), ru = jnum(d, root, "unknown", &unknown);
        int rz = jnum(d, root, "to_zero", &zero);
        if (rs < 0 || rd < 0 || rz < 0 || ru < 0 || jnum(d, root, "init", &init) < 0)
            return api_fail(e, 400, "hp / delta / init must be numbers");
        if (rs <= 0 && rd <= 0 && !(rz > 0 && zero) && !(ru > 0 && unknown))
            return api_fail(e, 400, "pass hp (set), delta (drop, quarter hearts), to_zero or unknown");
        if (g.raw_active) cal_raw_stop("hook simulation");
        int before = g.sample.hp;
        if (ru > 0 && unknown) {
            g.sample.hp = -1;
            cal_sim_arm();
            cal_sim_observe(0.0f);
            cal_ev("hp", "sample.hp -> -1 (unknown, as the ALBW weak stub reports)");
        } else {
            if (g.sample.hp < 0 && rs <= 0) {
                g.sample.hp = (int)cal_clampd(init, 1, 32767, CAL_HP_INIT);
                cal_ev("hp", "HP baseline initialised to %d quarter hearts", g.sample.hp);
            }
            cal_sim_arm();
            cal_sim_observe(0.0f);      /* the baseline HP is seen before the drop */
            before = g.sample.hp;
            int target;
            if (rs > 0) target = (int)cal_clampd(set, 0, 32767, 0);
            else if (rz > 0 && zero) target = 0;
            else target = before - (int)cal_clampd(delta, 0, 32767, 0);
            if (target < 0) target = 0;
            g.sample.hp = target;
            cal_sim_observe(0.0f);
            int drop = before - target;
            cal_ev("hp", "sample.hp %d -> %d (%s%d quarter hearts: %s)", before, target, drop >= 0 ? "-" : "+",
                   drop >= 0 ? drop : -drop,
                   drop <= 0 ? "no cue" : target == 0 ? "KO" : drop >= RMH_HEAVY_DROP ? "heavy" : "light");
        }
        jw_obj(w);
        kv_bool(w, "ok", 1);
        kv_int(w, "hp_before", before);
        kv_int(w, "hp", g.sample.hp);
        jw_end(w);
        return 0;
    }
    if (!strcmp(path, "/api/hook/quake")) {
        const char *mode = jstr(d, root, "mode");
        if (!mode) return api_fail(e, 400, "mode must be \"push\" or \"poll\"");
        if (!strcmp(mode, "push")) {
            double mag = 0.5, dur = 0;
            if (jnum(d, root, "magnitude", &mag) < 0 || jnum(d, root, "duration_ms", &dur) < 0)
                return api_fail(e, 400, "magnitude / duration_ms must be numbers");
            dur = cal_clampd(dur, 0, 20000, 0);
            cal_raw_stop("hook simulation");
            cal_sim_arm();
            if (g.sample.quake >= 0.0f) {
                /* Switch from the poll simulation to a push-only source. A calm
                 * poll frame otherwise cuts off even a newly pushed tremor. */
                g.sample.quake = 0.0f;
                cal_sim_observe(0.0f);
                g.sample.quake = -1.0f;
                g.quake_release_at = -1.0;
            }
            cal_ev("quake", "rumble_hooks_camera_quake(%.2f, %.0f ms)", mag, dur);
            rumble_hooks_camera_quake((float)mag, (float)dur);
            cal_stats_log();
        } else if (!strcmp(mode, "poll")) {
            double level = 0, hold = 0, off = 0;
            if (jnum(d, root, "level", &level) < 0 || jnum(d, root, "hold_ms", &hold) < 0 ||
                jnum(d, root, "off", &off) < 0)
                return api_fail(e, 400, "level / hold_ms must be numbers");
            cal_raw_stop("hook simulation");
            cal_sim_arm();
            if (off) {
                g.sample.quake = -1.0f;
                g.quake_release_at = -1.0;
                cal_ev("quake", "polled quake level -> -1 (no source, as the ALBW weak stub)");
            } else {
                if (g.sample.quake < 0.0f) {
                    /* a live probe reports calm (0) between shakes; feed that once when the source comes
                     * online, which also clears a tremor_spent left by an expired pushed tremor exactly
                     * as the first calm game frame would */
                    g.sample.quake = 0.0f;
                    cal_sim_observe(0.0f);
                    cal_ev("quake", "polled quake source online: one calm frame (0.00) observed first");
                }
                g.sample.quake = (float)cal_clampd(level, 0, 1, 0);
                hold = cal_clampd(hold, 0, 20000, 0);
                g.quake_release_at = hold > 0 ? g.sim_ms + hold : -1.0;
                cal_ev("quake", "polled quake level -> %.2f%s", (double)g.sample.quake, hold > 0 ? " (pulse)" : " (held)");
            }
        } else {
            return api_fail(e, 400, "mode must be \"push\" or \"poll\"");
        }
        jw_obj(w);
        kv_bool(w, "ok", 1);
        kv_num(w, "quake", g.sample.quake);
        jw_end(w);
        return 0;
    }
    if (!strcmp(path, "/api/hook/reset")) {
        cal_sim_reset();
        g.sim_active = 0;
        cal_ev("hook", "rumble_hooks_reset(): tremor stopped, baseline cleared, %.0f ms grace armed; sim idle",
               (double)RMH_GRACE_MS);
        jw_obj(w);
        kv_bool(w, "ok", 1);
        jw_end(w);
        return 0;
    }
    return api_fail(e, 404, "no such endpoint");
}

/* ================================================================== HTTP */
static const char *cal_find(const char *hay, size_t n, const char *needle) {
    size_t m = strlen(needle);
    for (size_t i = 0; i + m <= n; i++)
        if (!memcmp(hay + i, needle, m)) return hay + i;
    return NULL;
}

/* value of header `name` (case-insensitive) in the header block hdr[0..n); 1 found */
static int cal_header(const char *hdr, size_t n, const char *name, char *out, size_t outn) {
    size_t nl = strlen(name);
    const char *p = hdr, *end = hdr + n;
    int found = 0;
    while (p < end) {
        const char *eol = cal_find(p, (size_t)(end - p), "\r\n");
        if (!eol || eol == p) break;
        if ((size_t)(eol - p) > nl && !_strnicmp(p, name, nl) && p[nl] == ':') {
            const char *v = p + nl + 1;
            while (v < eol && (*v == ' ' || *v == '\t')) v++;
            const char *ve = eol;
            while (ve > v && (ve[-1] == ' ' || ve[-1] == '\t')) ve--;
            size_t k = (size_t)(ve - v);
            if (found || k >= outn) return -1;
            found = 1;
            memcpy(out, v, k);
            out[k] = 0;
        }
        p = eol + 2;
    }
    return found;
}

/* Content-Length: -1 absent, -2 invalid, else the value */
static long cal_content_length(const char *hdr, size_t n) {
    char v[32];
    int header = cal_header(hdr, n, "Content-Length", v, sizeof v);
    if (header <= 0) return header == 0 ? -1 : -2;
    if (!v[0]) return -2;
    long len = 0;
    for (const char *p = v; *p; p++) {
        if (*p < '0' || *p > '9') return -2;
        if (len <= CAL_REQ_MAX) len = len * 10 + (*p - '0');
    }
    return len;
}

static const char *cal_status_text(int s) {
    switch (s) {
    case 200: return "OK";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 411: return "Length Required";
    case 413: return "Payload Too Large";
    case 500: return "Internal Server Error";
    default: return "Error";
    }
}

static void cal_respond(CalConn *c, int status, const char *ctype, const char *body, size_t blen) {
    Sb b = {0};
    sb_printf(&b,
              "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %lu\r\nCache-Control: no-store\r\n"
              "X-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\n"
              "Content-Security-Policy: frame-ancestors 'none'\r\nConnection: close\r\n\r\n",
              status, cal_status_text(status), ctype, (unsigned long)blen);
    if (body && blen) sb_putn(&b, body, blen);
    free(c->out);
    c->out = b.oom ? NULL : b.d;
    c->out_len = b.oom ? 0 : b.n;
    c->out_off = 0;
    c->writing = 1;
    if (b.oom) sb_free(&b);
}

static void cal_respond_err(CalConn *c, int status, const char *msg) {
    JW w = {0};
    jw_obj(&w);
    kv_bool(&w, "ok", 0);
    kv_str(&w, "error", msg);
    jw_end(&w);
    cal_respond(c, status, "application/json; charset=utf-8", w.sb.d, w.sb.n);
    sb_free(&w.sb);
}

static void cal_serve_index(CalConn *c) {
    FILE *f = _wfopen(g.index_path, L"rb");
    if (!f) {
        cal_respond_err(c, 500, "index.html not found next to albw-rumble-cal.exe");
        return;
    }
    Sb b = {0};
    char tmp[16384];
    size_t n;
    while (!b.oom && b.n < 1024 * 1024 && (n = fread(tmp, 1, sizeof tmp, f)) > 0)
        sb_putn(&b, tmp, n);
    int bad = ferror(f) || b.oom || b.n >= 1024 * 1024;
    fclose(f);
    if (bad) cal_respond_err(c, 500, "cannot read index.html");
    else cal_respond(c, 200, "text/html; charset=utf-8", b.d, b.n);
    sb_free(&b);
}

static uint64_t cal_query_u64(const char *q, const char *key) {
    size_t kl = strlen(key);
    for (const char *p = q; p && *p;) {
        if (!strncmp(p, key, kl) && p[kl] == '=') return strtoull(p + kl + 1, NULL, 10);
        p = strchr(p, '&');
        if (p) p++;
    }
    return 0;
}

static int cal_host_ok(const char *host) {
    char a[64], b[64];
    snprintf(a, sizeof a, "127.0.0.1:%d", g.port);
    snprintf(b, sizeof b, "localhost:%d", g.port);
    return !_stricmp(host, a) || !_stricmp(host, b) || !_stricmp(host, "127.0.0.1") || !_stricmp(host, "localhost");
}

static void cal_handle_request(CalConn *c, size_t hdr_len, size_t body_len) {
    char *req = c->buf;
    char *line_end = (char *)cal_find(req, hdr_len, "\r\n");
    if (!line_end) {
        cal_respond_err(c, 400, "bad request line");
        return;
    }
    char method[12] = {0}, target[1024] = {0};
    {
        const char *sp1 = memchr(req, ' ', (size_t)(line_end - req));
        const char *sp2 = sp1 ? memchr(sp1 + 1, ' ', (size_t)(line_end - sp1 - 1)) : NULL;
        if (!sp1 || sp1 == req || !sp2 || sp2 == sp1 + 1 || sp1[1] != '/' ||
            line_end - sp2 != 9 || (memcmp(sp2 + 1, "HTTP/1.1", 8) && memcmp(sp2 + 1, "HTTP/1.0", 8)) ||
            (size_t)(sp1 - req) >= sizeof method || (size_t)(sp2 - sp1 - 1) >= sizeof target) {
            cal_respond_err(c, 400, "bad request line");
            return;
        }
        memcpy(method, req, (size_t)(sp1 - req));
        memcpy(target, sp1 + 1, (size_t)(sp2 - sp1 - 1));
    }
    char host[64], hv[256];
    if (cal_header(req, hdr_len, "Host", host, sizeof host) != 1 || !cal_host_ok(host)) {
        cal_respond_err(c, 403, "unexpected Host header (DNS rebinding guard)");
        return;
    }
    char *query = strchr(target, '?');
    if (query) *query++ = 0;
    const char *path = target;
    int is_get = !strcmp(method, "GET"), is_post = !strcmp(method, "POST");

    if (is_get && (!strcmp(path, "/") || !strcmp(path, "/index.html"))) {
        cal_serve_index(c);
        return;
    }
    if (is_get && !strcmp(path, "/favicon.ico")) {
        cal_respond(c, 204, "text/plain", NULL, 0);
        return;
    }
    JW w = {0};
    if (is_get && (!strcmp(path, "/api/state") || !strcmp(path, "/api/presets") || !strcmp(path, "/api/triggers") ||
                   !strcmp(path, "/api/config"))) {
        if (!strcmp(path, "/api/state")) api_state(&w, cal_query_u64(query, "since"), cal_query_u64(query, "esince"));
        else if (!strcmp(path, "/api/presets")) api_presets(&w);
        else if (!strcmp(path, "/api/triggers")) api_triggers(&w);
        else {
            jw_obj(&w);
            kv_bool(&w, "ok", 1);
            jw_key(&w, "config");
            json_config(&w);
            jw_end(&w);
        }
        if (w.sb.oom) cal_respond_err(c, 500, "out of memory");
        else cal_respond(c, 200, "application/json; charset=utf-8", w.sb.d, w.sb.n);
        sb_free(&w.sb);
        return;
    }
    if (!is_post) {
        static const char *const POST_ROUTES[] = {
            "/api/presets/update", "/api/presets/reset", "/api/play", "/api/stop_handle", "/api/select_pad",
            "/api/config", "/api/raw", "/api/stop", "/api/hook/action", "/api/hook/hp", "/api/hook/quake",
            "/api/hook/reset"};
        int known = 0;
        for (int i = 0; i < (int)(sizeof POST_ROUTES / sizeof *POST_ROUTES); i++) known |= !strcmp(path, POST_ROUTES[i]);
        cal_respond_err(c, known ? 405 : 404, known ? "method not allowed (POST)" : "not found");
        return;
    }
    if (strncmp(path, "/api/", 5)) {
        cal_respond_err(c, 404, "not found");
        return;
    }
    int origin = cal_header(req, hdr_len, "Origin", hv, sizeof hv);
    char expected[80];
    snprintf(expected, sizeof expected, "http://%s", host);
    if (origin < 0 || (origin > 0 && _stricmp(hv, expected))) {
        cal_respond_err(c, 403, "cross-origin POST refused");
        return;
    }
    if (body_len && (memchr(req + hdr_len, 0, body_len) ||
        !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, req + hdr_len, (int)body_len, NULL, 0))) {
        cal_respond_err(c, 400, "body must be UTF-8 JSON without NUL bytes");
        return;
    }
    char *body = (char *)malloc(body_len + 1);
    if (!body) {
        cal_respond_err(c, 500, "out of memory");
        return;
    }
    memcpy(body, req + hdr_len, body_len);
    body[body_len] = 0;
    int root = j_parse(&g_jdoc, body);
    if (root < 0 || g_jdoc.n[root].t != J_OBJ) {
        char msg[128];
        snprintf(msg, sizeof msg, "invalid JSON body: %s", root < 0 ? g_jdoc.err : "expected an object");
        cal_respond_err(c, 400, msg);
        free(body);
        return;
    }
    ApiErr e = {0};
    if (api_post(path, &g_jdoc, root, &w, &e)) cal_respond_err(c, e.status, e.err);
    else if (w.sb.oom) cal_respond_err(c, 500, "out of memory");
    else cal_respond(c, 200, "application/json; charset=utf-8", w.sb.d, w.sb.n);
    sb_free(&w.sb);
    free(body);
}

static void cal_conn_close(CalConn *c) {
    if (c->s != INVALID_SOCKET) closesocket(c->s);
    free(c->buf);
    free(c->out);
    memset(c, 0, sizeof *c);
    c->s = INVALID_SOCKET;
}

/* after more bytes arrived: answer once the whole request is in */
static void cal_conn_try(CalConn *c) {
    const char *he = cal_find(c->buf, c->len, "\r\n\r\n");
    if (!he) {
        if (c->len >= CAL_REQ_MAX) cal_respond_err(c, 413, "request headers too large");
        return;
    }
    size_t hdr_len = (size_t)(he - c->buf) + 4;
    if (memchr(c->buf, 0, hdr_len)) {
        cal_respond_err(c, 400, "NUL byte in HTTP headers");
        return;
    }
    char te[64];
    if (cal_header(c->buf, hdr_len, "Transfer-Encoding", te, sizeof te)) {
        cal_respond_err(c, 411, "chunked bodies are not supported: send Content-Length");
        return;
    }
    long cl = cal_content_length(c->buf, hdr_len);
    if (cl == -2) {
        cal_respond_err(c, 400, "bad Content-Length");
        return;
    }
    if (cl < 0) cl = 0;
    if ((size_t)cl > CAL_REQ_MAX - hdr_len) {
        cal_respond_err(c, 413, "request body too large (64 KB max)");
        return;
    }
    if (c->len < hdr_len + (size_t)cl) return;
    if (c->len != hdr_len + (size_t)cl) {
        cal_respond_err(c, 400, "unexpected bytes after request");
        return;
    }
    cal_handle_request(c, hdr_len, (size_t)cl);
}

static int cal_http_listen(int port) {
    WSADATA wd;
    if (WSAStartup(MAKEWORD(2, 2), &wd)) {
        fprintf(stderr, "WSAStartup failed\n");
        return -1;
    }
    g.wsa_up = 1;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        fprintf(stderr, "socket() failed: %d\n", WSAGetLastError());
        return -1;
    }
    BOOL excl = TRUE;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&excl, sizeof excl);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 16)) {
        fprintf(stderr, "cannot listen on 127.0.0.1:%d (error %d): port in use? try --port N\n", port, WSAGetLastError());
        closesocket(s);
        return -1;
    }
    u_long nb = 1;
    if (ioctlsocket(s, FIONBIO, &nb) == SOCKET_ERROR) {
        fprintf(stderr, "cannot make listener nonblocking: %d\n", WSAGetLastError());
        closesocket(s);
        return -1;
    }
    g.listen_s = s;
    for (int i = 0; i < CAL_MAX_CONN; i++) g.conns[i].s = INVALID_SOCKET;
    return 0;
}

static void cal_http_poll(long timeout_us) {
    fd_set rd, wr;
    FD_ZERO(&rd);
    FD_ZERO(&wr);
    FD_SET(g.listen_s, &rd);
    for (int i = 0; i < CAL_MAX_CONN; i++) {
        CalConn *c = &g.conns[i];
        if (c->s == INVALID_SOCKET) continue;
        if (c->writing) FD_SET(c->s, &wr);
        else FD_SET(c->s, &rd);
    }
    struct timeval tv = {0, timeout_us};
    int n = select(0, &rd, &wr, NULL, &tv);
    if (n == SOCKET_ERROR) {
        Sleep(1);
        return;
    }
    if (FD_ISSET(g.listen_s, &rd)) {
        for (int i = 0; i < CAL_MAX_CONN; i++) {
            SOCKET s = accept(g.listen_s, NULL, NULL);
            if (s == INVALID_SOCKET) break;
            CalConn *slot = NULL;
            for (int j = 0; j < CAL_MAX_CONN && !slot; j++)
                if (g.conns[j].s == INVALID_SOCKET) slot = &g.conns[j];
            if (!slot) {
                closesocket(s);
                continue;
            }
            u_long nb = 1;
            if (ioctlsocket(s, FIONBIO, &nb) == SOCKET_ERROR) {
                closesocket(s);
                continue;
            }
            memset(slot, 0, sizeof *slot);
            slot->s = s;
            slot->t_open = g.wall_ms;
        }
    }
    for (int i = 0; i < CAL_MAX_CONN; i++) {
        CalConn *c = &g.conns[i];
        if (c->s == INVALID_SOCKET) continue;
        if (!c->writing && FD_ISSET(c->s, &rd)) {
            if (!c->buf && !(c->buf = (char *)malloc(CAL_REQ_MAX + 1))) {
                cal_conn_close(c);
                continue;
            }
            if (c->len >= CAL_REQ_MAX) {
                cal_respond_err(c, 413, "request too large (64 KB max)");
            } else {
                int got = recv(c->s, c->buf + c->len, (int)(CAL_REQ_MAX - c->len), 0);
                if (got == 0 || (got < 0 && WSAGetLastError() != WSAEWOULDBLOCK)) {
                    cal_conn_close(c);
                    continue;
                }
                if (got > 0) {
                    c->len += (size_t)got;
                    c->buf[c->len] = 0;
                    cal_conn_try(c);
                }
            }
        }
        if (c->writing && FD_ISSET(c->s, &wr)) {
            if (c->out && c->out_off < c->out_len) {
                size_t left = c->out_len - c->out_off;
                int k = send(c->s, c->out + c->out_off, left > 65536 ? 65536 : (int)left, 0);
                if (k > 0) c->out_off += (size_t)k;
                else if (!k || WSAGetLastError() != WSAEWOULDBLOCK) c->out_off = c->out_len;
            }
            if (!c->out || c->out_off >= c->out_len) {
                shutdown(c->s, SD_SEND);
                cal_conn_close(c);
                continue;
            }
        }
        if ((c->writing && !c->out) || g.wall_ms - c->t_open > 15000.0) cal_conn_close(c);   /* stalled client */
    }
}

/* ================================================================== lifecycle */
static void cal_cleanup(void) {
    if (g.cleaned) return;
    g.cleaned = 1;
    if (g.sdl_up) {
        g.raw_active = 0;
        if (g.pad) SDL_RumbleGamepad(g.pad, 0, 0, 0);
        rumble_hard_stop(true);
        rumble_set_gamepad(NULL);
        if (g.pad) SDL_CloseGamepad(g.pad);
        g.pad = NULL;
    }
    for (int i = 0; i < CAL_MAX_CONN; i++)
        if (g.conns[i].s != INVALID_SOCKET && g.conns[i].s != 0) cal_conn_close(&g.conns[i]);
    if (g.listen_s != INVALID_SOCKET) closesocket(g.listen_s);
    g.listen_s = INVALID_SOCKET;
    if (g.wsa_up) WSACleanup();
    g.wsa_up = 0;
    if (g.sdl_up) SDL_Quit();
    g.sdl_up = 0;
    if (g.timer_period) timeEndPeriod(1);
    g.timer_period = 0;
}

static void cal_atexit(void) {
    if (!g.cleaned) cal_cleanup();
}

static BOOL WINAPI cal_ctrl_handler(DWORD type) {
    (void)type;
    InterlockedExchange(&g.quit, 1);       /* the main thread stops the motors (rumble.h: main thread only) */
    if (g.cleanup_done) WaitForSingleObject(g.cleanup_done, 3000);
    return TRUE;
}

static double cal_now_ms(void) {
    static uint64_t t0, freq;
    if (!freq) {
        freq = SDL_GetPerformanceFrequency();
        t0 = SDL_GetPerformanceCounter();
    }
    return (double)(SDL_GetPerformanceCounter() - t0) * 1000.0 / (double)freq;
}

static void cal_init_presets(void) {
    for (int c = 0; c < RUMBLE_CUE_COUNT; c++) g.edited[c] = *rumble_preset((RumbleCue)c);
    g.floor_lo = CAL_DEF_FLOOR_LO;
    g.floor_hi = CAL_DEF_FLOOR_HI;
    g.gamma = CAL_DEF_GAMMA;
}

/* ================================================================== self-test */
static int st_pass, st_fail, st_known;
#define CHECK(cond, ...)                                          \
    do {                                                          \
        if (cond) st_pass++;                                      \
        else {                                                    \
            st_fail++;                                            \
            printf("  FAIL line %d: ", __LINE__);                 \
            printf(__VA_ARGS__);                                  \
            printf("\n");                                         \
        }                                                         \
    } while (0)

static RumbleHooksStats st_stats(void) {
    RumbleHooksStats s;
    rumble_hooks_stats(&s);
    return s;
}
static void st_step(RumbleHooksSample *s, float dt) {
    rumble_hooks_observe(s, dt);
    cal_mixer_tick(dt);
}
static void st_run(RumbleHooksSample *s, float ms, float dt) {
    while (ms > 1e-3f) {
        float k = ms < dt ? ms : dt;
        st_step(s, k);
        ms -= k;
    }
}
static int st_section(const char *name, int fail0) {
    printf("%-58s %s\n", name, st_fail == fail0 ? "ok" : "FAILED");
    return st_fail;
}

static int cal_self_test(void) {
    int f0 = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("albw-rumble-cal self-test (rumble.c + rumble_hooks.c linked unmodified)\n\n");
    cal_init_presets();
    g.hooks_use_edited = 0;

    /* -- 0. link sanity: rumble.h's weak functions must bind (PE weak definitions do not, see build.sh) */
    {
        void (*volatile hs)(bool) = rumble_hard_stop;
        void (*volatile sg)(struct SDL_Gamepad *) = rumble_set_gamepad;
        CHECK(hs != NULL && sg != NULL, "rumble_hard_stop / rumble_set_gamepad resolved to NULL (weak link)");
        if (!hs || !sg) {
            printf("link is broken: aborting the remaining tests\n");
            return 1;
        }
    }
    f0 = st_section("link: rumble.h weak functions bound to rumble.c", f0);

    /* -- 1. runtime defaults extracted by build.sh match the mixer's behaviour */
    CHECK(fabsf(rumble_get_master() - CAL_DEF_MASTER) < 1e-6f, "master default %f", (double)rumble_get_master());
    CHECK(fabsf(rumble_get_sustain() - CAL_DEF_SUSTAIN) < 1e-6f, "sustain default %f", (double)rumble_get_sustain());
    rumble_set_master(1.0f);
    {
        RumblePreset t = {.low = 0.8f, .high = 0.7f, .dur_lo_ms = 100, .dur_hi_ms = 100, .bus = RUMBLE_BUS_TRANSIENT,
                          .tier = RUMBLE_TIER_NORMAL};
        rumble_hard_stop(true);
        CHECK(rumble_play(&t, 1.0f) != 0, "play default-curve probe");
        cal_mixer_tick(16.0f);
        RumbleDebug d;
        rumble_debug(&d);
        CHECK(d.sent_lo == rumble_motor_curve(d.mix_lo, CAL_DEF_FLOOR_LO, CAL_DEF_GAMMA), "floor_lo/gamma default: sent %u",
              d.sent_lo);
        CHECK(d.sent_hi == rumble_motor_curve(d.mix_hi, CAL_DEF_FLOOR_HI, CAL_DEF_GAMMA), "floor_hi default: sent %u",
              d.sent_hi);
        CHECK(fabsf(d.mix_lo - 0.8f) < 1e-5f && fabsf(d.mix_hi - 0.7f) < 1e-5f, "mix %f %f", (double)d.mix_lo,
              (double)d.mix_hi);
        CHECK(d.duck == RMB_DUCK_LEVEL, "tier NORMAL transient ducks to RMB_DUCK_LEVEL (%f)", (double)d.duck);
        rumble_hard_stop(true);
    }
    f0 = st_section("mixer defaults (build-extracted floor/gamma/sustain/master)", f0);

    /* -- 2. presets */
    for (int c = 0; c < RUMBLE_CUE_COUNT; c++) {
        const RumblePreset *p = rumble_preset((RumbleCue)c);
        CHECK(p != NULL, "preset %d NULL", c);
        if (!p) continue;
        CHECK(p->low >= 0 && p->low <= 1 && p->high >= 0 && p->high <= 1, "%s amplitudes", CUE_NAMES[c]);
        CHECK(p->dur_lo_ms > 0 || p->dur_hi_ms > 0, "%s has a duration", CUE_NAMES[c]);
        CHECK(p->env_lo < CAL_ENV_COUNT && p->env_hi < CAL_ENV_COUNT, "%s envelopes", CUE_NAMES[c]);
        CHECK(p->bus < RUMBLE_BUS_COUNT && p->tier < CAL_TIER_COUNT, "%s bus/tier", CUE_NAMES[c]);
        CHECK(p->cat == c + 1, "%s cat %u (RMB_CAT_* order changed: update CAT_NAMES)", CUE_NAMES[c], p->cat);
        CHECK(p->loop == (c == RUMBLE_CUE_QUAKE_TREMOR), "%s loop flag", CUE_NAMES[c]);
        CHECK((p->bus == RUMBLE_BUS_TRANSIENT) == !p->loop, "%s bus vs loop", CUE_NAMES[c]);
        CHECK(cal_presets_equal(p, &g.edited[c]), "%s edited copy starts equal to stock", CUE_NAMES[c]);
    }
    CHECK(rumble_preset(RUMBLE_CUE_COUNT) == NULL, "preset out of range");
    CHECK(rumble_preset((RumbleCue)-1) == NULL, "preset -1");
    CHECK(rumble_preset((RumbleCue)1000) == NULL, "preset 1000");
    CHECK(cal_preset_len(rumble_preset(RUMBLE_CUE_HIT_LIGHT)) < cal_preset_len(rumble_preset(RUMBLE_CUE_HIT_HEAVY)) &&
              cal_preset_len(rumble_preset(RUMBLE_CUE_HIT_HEAVY)) < cal_preset_len(rumble_preset(RUMBLE_CUE_DEATH)),
          "light < heavy < death by length");
    f0 = st_section("rumble_preset: 7 cues + out-of-range NULL", f0);

    /* -- 3. motor curve */
    CHECK(rumble_motor_curve(0.0f, 0.18f, 1.15f) == 0, "x=0");
    CHECK(rumble_motor_curve(0.01f, 0.18f, 1.15f) == 0, "x=0.01 stays off");
    CHECK(rumble_motor_curve(0.0101f, 0.18f, 1.15f) >= (uint16_t)(65535 * 0.18f), "just above 0.01 clears the floor");
    CHECK(rumble_motor_curve(1.0f, 0.18f, 1.15f) == 65535, "x=1");
    CHECK(rumble_motor_curve(2.0f, 0.18f, 1.15f) == 65535, "x>1 clamps");
    CHECK(rumble_motor_curve(-1.0f, 0.18f, 1.15f) == 0, "x<0");
    CHECK(rumble_motor_curve(NAN, 0.18f, 1.15f) == 0, "NaN -> 0");
    CHECK(rumble_motor_curve(INFINITY, 0.18f, 1.15f) == 65535, "+inf -> full");
    for (float x = 0.05f; x <= 1.0f; x += 0.05f) {
        uint16_t want = (uint16_t)lrintf(65535.0f * (0.18f + 0.82f * powf(x, 1.15f)));
        CHECK(rumble_motor_curve(x, 0.18f, 1.15f) == want, "curve(%.2f) = %u want %u", (double)x,
              rumble_motor_curve(x, 0.18f, 1.15f), want);
    }
    CHECK(rumble_motor_curve(0.5f, 0.0f, 1.0f) == (uint16_t)lrintf(65535.0f * 0.5f), "linear, no floor");
    CHECK(rumble_motor_curve(0.5f, 1.0f, 1.0f) == 65535, "floor 1");
    {
        uint16_t prev = 0;
        int mono = 1;
        for (int i = 2; i <= 100; i++) {
            uint16_t v = rumble_motor_curve(i / 100.0f, 0.12f, 2.0f);
            if (v < prev) mono = 0;
            prev = v;
        }
        CHECK(mono, "monotonic");
    }
    f0 = st_section("rumble_motor_curve: off threshold, floor/gamma, NaN/bounds", f0);

    /* -- 4. action table */
    int counts[5] = {0}, deaths = 0;
    for (int i = 0; i < CAL_ACTION_N; i++) {
        const CalAction *a = &CAL_ACTIONS[i];
        CHECK(rumble_hooks_action_hit_kind(a->id) == a->kind, "%s 0x%02X hit kind %d want %d", a->state,
              (unsigned)a->id, rumble_hooks_action_hit_kind(a->id), a->kind);
        CHECK(rumble_hooks_action_is_death(a->id) == a->death, "%s death flag", a->state);
        counts[a->kind]++;
        deaths += a->death;
    }
    for (int id = -2; id < 0x10000; id++) {
        int live = rumble_hooks_action_hit_kind(id) != RUMBLE_HIT_NONE || rumble_hooks_action_is_death(id);
        if (live) CHECK(cal_action_find(id) != NULL, "action 0x%X fires a cue but is missing from the catalog", (unsigned)id);
    }
    CHECK(CAL_ACTION_N == 36, "catalog size %d", CAL_ACTION_N);
    CHECK(counts[RUMBLE_HIT_LIGHT] == 13 && counts[RUMBLE_HIT_HEAVY] == 11 && counts[RUMBLE_HIT_ELEMENT] == 4 &&
              counts[RUMBLE_HIT_GUARD] == 1 && deaths == 3,
          "group sizes L%d H%d E%d G%d D%d", counts[3], counts[4], counts[2], counts[1], deaths);
    {
        RumbleHooksSample rs;
        CHECK(rumble_hooks_read_game(&rs) == 0 && rs.action == -1 && rs.hp == -1, "read_game: no player (stubs)");
        CHECK(albw_rumble_player_hp() == -1 && albw_camera_quake_level() < 0.0f, "weak probes report unknown");
    }
    f0 = st_section("rumble_hooks_action_hit_kind / _is_death: 36 ids + coverage", f0);

    /* -- 5. observers */
    RumbleHooksSample s = {1, 0, -1, -1.0f};
    RumbleHooksStats a, b;
    rumble_hard_stop(true);
    rumble_hooks_reset();
    st_step(&s, 16);                                         /* baseline */
    a = st_stats();
    s.action = 0x0B;
    st_step(&s, 16);
    st_run(&s, 100, 16);
    b = st_stats();
    CHECK(b.hits_light == a.hits_light, "grace window swallows a hit");
    s.action = 0;
    st_run(&s, RMH_GRACE_MS, 16);
    a = st_stats();
    s.action = 0x0B;
    st_step(&s, 16);
    b = st_stats();
    CHECK(b.hits_light == a.hits_light + 1, "hit after grace fires (%u -> %u)", a.hits_light, b.hits_light);
    f0 = st_section("observe: 500 ms baseline grace window", f0);

    a = b;
    s.action = 0x0D;                                         /* Light -> Heavy inside the merge window */
    st_step(&s, 16);
    b = st_stats();
    CHECK(b.hits_heavy == a.hits_heavy + 1, "upgrade light -> heavy");
    s.action = 0;
    st_step(&s, 16);
    s.action = 0x0B;                                         /* weaker hit within 200 ms: merged */
    st_step(&s, 16);
    a = st_stats();
    CHECK(a.hits_light == b.hits_light, "weaker hit inside RMH_MERGE_MS merged");
    s.action = 0;
    st_run(&s, RMH_MERGE_MS + 50, 16);
    s.action = 0x0C;
    st_step(&s, 16);
    b = st_stats();
    CHECK(b.hits_light == a.hits_light + 1, "same hit after the window fires");
    s.action = 0;
    st_step(&s, 16);
    s.action = 0x0B;                                         /* equal-kind repeat within 200 ms: merged */
    st_step(&s, 16);
    a = st_stats();
    CHECK(a.hits_light == b.hits_light, "equal-kind repeat merged");
    s.action = 0;
    st_run(&s, 250, 16);
    s.action = 0x15;
    st_step(&s, 16);
    b = st_stats();
    CHECK(b.hits_element == a.hits_element + 1, "element hit");
    s.action = 0;
    st_step(&s, 16);
    s.action = 0x27;                                         /* guard (weaker than element) inside window */
    st_step(&s, 16);
    a = st_stats();
    CHECK(a.guards == b.guards, "guard right after element merged");
    s.action = 0;
    st_run(&s, 250, 16);
    s.action = 0x27;
    st_step(&s, 16);
    b = st_stats();
    CHECK(b.guards == a.guards + 1, "guard fires");
    s.action = 0;
    st_run(&s, 250, 16);
    a = st_stats();
    s.action = 0x1A;
    st_step(&s, 16);
    s.action = 0x1B;                                         /* Tornade -> TornadeWait: one cue */
    st_step(&s, 16);
    s.action = 0x28;
    st_step(&s, 16);
    s.action = 0x29;
    st_step(&s, 16);
    b = st_stats();
    CHECK(b.hits_heavy == a.hits_heavy + 1 && b.hits_light == a.hits_light, "Tornade once; TornadeWait/Scene/Layer silent");
    f0 = st_section("observe: upgrade, 200 ms merge, non-triggers", f0);

    s.action = 0;
    st_run(&s, 250, 16);
    s.hp = 80;
    st_step(&s, 16);                                         /* HP source appears: no cue */
    a = st_stats();
    CHECK(a.hits_light == b.hits_light && a.hits_heavy == b.hits_heavy, "HP appearing is not a drop");
    s.hp = 79;
    st_step(&s, 16);
    b = st_stats();
    CHECK(b.hits_light == a.hits_light + 1, "drop 1 -> light");
    st_run(&s, 250, 16);
    s.hp = 79 - (RMH_HEAVY_DROP - 1);
    st_step(&s, 16);
    a = st_stats();
    CHECK(a.hits_light == b.hits_light + 1 && a.hits_heavy == b.hits_heavy, "drop RMH_HEAVY_DROP-1 -> light");
    st_run(&s, 250, 16);
    s.hp -= RMH_HEAVY_DROP;
    st_step(&s, 16);
    b = st_stats();
    CHECK(b.hits_heavy == a.hits_heavy + 1, "drop RMH_HEAVY_DROP -> heavy");
    st_run(&s, 250, 16);
    s.action = 0x0D;                                         /* action hit + HP drop in one frame: one cue */
    s.hp -= 2;
    st_step(&s, 16);
    a = st_stats();
    CHECK(a.hits_heavy == b.hits_heavy + 1 && a.hits_light == b.hits_light, "action + HP same frame merged");
    s.action = 0;
    st_run(&s, 250, 16);
    s.hp = 0;
    st_step(&s, 16);
    b = st_stats();
    CHECK(b.deaths == a.deaths + 1, "HP -> 0 is a KO");
    s.hp = 40;
    st_step(&s, 16);
    s.hp = 0;
    st_step(&s, 16);
    a = st_stats();
    CHECK(a.deaths == b.deaths, "KO latch holds");
    f0 = st_section("observe: HP drop light (<8) / heavy (>=8) / KO (0)", f0);

    rumble_hooks_reset();
    s = (RumbleHooksSample){1, 0, -1, -1.0f};
    st_run(&s, 600, 16);
    a = st_stats();
    s.action = 0x98;
    st_step(&s, 16);
    s.action = 0x99;
    st_step(&s, 16);
    s.action = 0x9A;
    st_step(&s, 16);
    s.action = 0x9B;
    st_step(&s, 16);
    b = st_stats();
    CHECK(b.deaths == a.deaths + 1, "DieBefore/DieAnm/Resurge/DieRental: one KO (%u)", b.deaths - a.deaths);
    s.action = 0;
    st_step(&s, 16);
    s.action = 0x99;
    st_step(&s, 16);
    a = st_stats();
    CHECK(a.deaths == b.deaths + 1, "neutral action clears the KO latch");
    f0 = st_section("observe: death actions + latch", f0);

    rumble_hooks_reset();
    s = (RumbleHooksSample){1, 0, -1, 0.0f};
    st_run(&s, 600, 10);
    a = st_stats();
    s.quake = 0.10f;
    st_step(&s, 10);
    s.quake = 0.0f;
    st_step(&s, 10);
    s.quake = 0.149f;
    st_step(&s, 10);
    s.quake = 0.0f;
    st_step(&s, 10);
    b = st_stats();
    CHECK(b.quakes_filtered == a.quakes_filtered + 2 && b.quake_impulses == a.quake_impulses, "< 0.15 is noise");
    s.quake = 0.19f;
    st_step(&s, 10);
    s.quake = 0.0f;
    st_step(&s, 10);
    a = st_stats();
    CHECK(a.quake_impulses == b.quake_impulses, "rise to 0.19 (< RMH_QUAKE_IMPULSE_LEVEL) no impulse");
    s.quake = 0.25f;
    st_step(&s, 10);
    b = st_stats();
    CHECK(b.quake_impulses == a.quake_impulses + 1, "rise to 0.25 -> impulse");
    s.quake = 0.0f;
    st_run(&s, 200, 10);
    a = st_stats();
    s.quake = 0.45f;
    st_step(&s, 10);                                         /* hold 10 */
    st_run(&s, 230, 10);                                     /* hold 240 */
    b = st_stats();
    CHECK(b.quake_impulses == a.quake_impulses + 1 && b.quake_tremors == a.quake_tremors, "0.45: impulse, no tremor yet");
    st_step(&s, 10);                                         /* hold 250 */
    a = st_stats();
    CHECK(a.quake_tremors == b.quake_tremors + 1, "250 ms hold -> tremor");
    uint32_t th = g.hook_handle[RUMBLE_CUE_QUAKE_TREMOR];
    CHECK(th && rumble_is_playing(th), "tremor playing");
    st_run(&s, RMH_QUAKE_TREMOR_MAX_MS - 100, 10);
    CHECK(rumble_is_playing(th), "tremor still playing before 4 s");
    st_run(&s, 200, 10);
    if (rumble_is_playing(th)) {
        /* rumble_hooks.c: rmh_quake_level() calls rmh_tremor(q, RMH_QUAKE_TREMOR_MAX_MS) on every frame
         * the level stays >= RMH_QUAKE_TREMOR_LEVEL, and rmh_tremor() raises tremor_left_ms back to
         * 4000 each time, so a HELD polled level never reaches the documented 4 s cap (pushed quakes
         * are unaffected). Reported, not failed: this tool may not edit native/. */
        st_known++;
        printf("  KNOWN UPSTREAM ISSUE (rumble_hooks.c): a polled quake level held >= %.2f is never capped at "
               "%.0f ms: rmh_tremor() re-tops tremor_left_ms every frame; the tremor stops immediately below %.2f or counts down once refreshes end\n",
               (double)RMH_QUAKE_TREMOR_LEVEL, (double)RMH_QUAKE_TREMOR_MAX_MS, (double)RMH_QUAKE_MIN);
        st_run(&s, 500, 10);
        CHECK(rumble_is_playing(th), "uncapped tremor keeps playing while held");
    } else {
        CHECK(1, "tremor capped at RMH_QUAKE_TREMOR_MAX_MS");
        st_run(&s, 500, 10);
    }
    b = st_stats();
    CHECK(b.quake_tremors == a.quake_tremors, "no second tremor while held");
    s.quake = 0.0f;
    st_step(&s, 10);
    s.quake = 0.45f;
    st_run(&s, 300, 10);
    a = st_stats();
    CHECK(a.quake_tremors == b.quake_tremors + 1, "drop below 0.15 re-arms the tremor");
    th = g.hook_handle[RUMBLE_CUE_QUAKE_TREMOR];
    s.quake = 0.1f;
    st_step(&s, 10);
    CHECK(!rumble_is_playing(th), "level < 0.15 stops the tremor");
    f0 = st_section("observe: polled quake noise / impulse / 250 ms tremor / 4 s cap", f0);

    s.quake = -1.0f;
    st_run(&s, 300, 10);
    a = st_stats();
    rumble_hooks_camera_quake(0.10f, 0);
    rumble_hooks_camera_quake(NAN, 1000);
    b = st_stats();
    CHECK(b.quakes_filtered == a.quakes_filtered + 2 && b.quake_impulses == a.quake_impulses, "push < 0.15 / NaN filtered");
    rumble_hooks_camera_quake(0.6f, RMH_PUSH_TREMOR_MIN_MS - 100);
    a = st_stats();
    CHECK(a.quake_impulses == b.quake_impulses + 1 && a.quake_tremors == b.quake_tremors, "short push: impulse only");
    st_run(&s, 300, 10);
    rumble_hooks_camera_quake(0.7f, 1000);
    b = st_stats();
    th = g.hook_handle[RUMBLE_CUE_QUAKE_TREMOR];
    CHECK(b.quake_impulses == a.quake_impulses + 1 && b.quake_tremors == a.quake_tremors + 1 && rumble_is_playing(th),
          "long push: impulse + tremor");
    st_run(&s, 900, 10);
    CHECK(rumble_is_playing(th), "pushed tremor lasts its duration");
    st_run(&s, 150, 10);
    CHECK(!rumble_is_playing(th), "pushed tremor ends after duration_ms");
    f0 = st_section("rumble_hooks_camera_quake: filter, impulse, tremor duration", f0);

    /* -- 6. routing edited vs stock */
    rumble_hooks_reset();
    rumble_hard_stop(true);
    RumblePreset ed = {.low = 1.0f, .high = 0.0f, .dur_lo_ms = 1000, .dur_hi_ms = 0, .bus = RUMBLE_BUS_TRANSIENT,
                       .tier = RUMBLE_TIER_CRITICAL};
    g.edited[RUMBLE_CUE_HIT_LIGHT] = ed;
    g.hooks_use_edited = 1;
    uint32_t h = cal_rumble_play_cue(RUMBLE_CUE_HIT_LIGHT, 1.0f);
    cal_mixer_tick(16);
    RumbleDebug dbg;
    rumble_debug(&dbg);
    CHECK(h && g.last_routed == &g.edited[RUMBLE_CUE_HIT_LIGHT] && g.last_routed_edited, "routed to the edited preset");
    CHECK(fabsf(dbg.mix_lo - 1.0f) < 1e-5f && dbg.mix_hi == 0.0f, "edited preset drives the mixer (%f %f)",
          (double)dbg.mix_lo, (double)dbg.mix_hi);
    rumble_hard_stop(true);
    cal_mixer_tick(500);                                        /* clear the cooldown clock */
    g.hooks_use_edited = 0;
    h = cal_rumble_play_cue(RUMBLE_CUE_HIT_LIGHT, 1.0f);
    cal_mixer_tick(16);
    rumble_debug(&dbg);
    const RumblePreset *sl = rumble_preset(RUMBLE_CUE_HIT_LIGHT);
    CHECK(h && g.last_routed == sl && !g.last_routed_edited, "routed to the stock preset");
    CHECK(fabsf(dbg.mix_lo - sl->low) < 1e-5f && fabsf(dbg.mix_hi - sl->high) < 1e-5f, "stock preset drives the mixer");
    g.hooks_use_edited = 1;
    g.edited[RUMBLE_CUE_HIT_LIGHT] = *sl;
    CHECK(cal_rumble_play_cue((RumbleCue)RUMBLE_CUE_COUNT, 1.0f) == 0, "out-of-range cue rejected");
    f0 = st_section("cal_rumble_play_cue: edited vs stock routing", f0);

    /* -- 7. play outcome audit */
    rumble_hard_stop(true);
    cal_mixer_tick(2000);
    h = cal_play(rumble_preset(RUMBLE_CUE_HIT_LIGHT), 1.0f, RUMBLE_CUE_HIT_LIGHT, "test", 0);
    CHECK(h && g.last_outcome == CAL_OUT_NEW, "new voice");
    CHECK(cal_play(rumble_preset(RUMBLE_CUE_HIT_LIGHT), 1.0f, RUMBLE_CUE_HIT_LIGHT, "test", 0) == h &&
              g.last_outcome == CAL_OUT_MERGED,
          "cooldown merge detected");
    CHECK(!cal_play(rumble_preset(RUMBLE_CUE_GUARD), 0.01f, RUMBLE_CUE_GUARD, "test", 0) && strstr(g.last_reason, "MIN_GAIN"),
          "min gain reason: %s", g.last_reason);
    rumble_set_master(0.0f);
    CHECK(!cal_play(rumble_preset(RUMBLE_CUE_GUARD), 1.0f, RUMBLE_CUE_GUARD, "test", 0) && strstr(g.last_reason, "master"),
          "master off reason: %s", g.last_reason);
    rumble_set_master(1.0f);
    g.paused = 1;
    rumble_set_paused(true);
    CHECK(!cal_play(rumble_preset(RUMBLE_CUE_GUARD), 1.0f, RUMBLE_CUE_GUARD, "test", 0) && strstr(g.last_reason, "paused"),
          "paused reason: %s", g.last_reason);
    g.paused = 0;
    rumble_set_paused(false);
    rumble_hard_stop(true);
    cal_mixer_tick(2000);
    CHECK(cal_play(rumble_preset(RUMBLE_CUE_HIT_HEAVY), 1.0f, RUMBLE_CUE_HIT_HEAVY, "test", 0) != 0, "heavy plays");
    rumble_hard_stop(true);
    CHECK(!cal_play(rumble_preset(RUMBLE_CUE_HIT_HEAVY), 1.0f, RUMBLE_CUE_HIT_HEAVY, "test", 0) &&
              strstr(g.last_reason, "cooldown"),
          "cooldown swallow reason: %s", g.last_reason);
    cal_mixer_tick(2000);
    RumblePreset crit = {.low = 0.5f, .high = 0.5f, .dur_lo_ms = 5000, .dur_hi_ms = 5000, .bus = RUMBLE_BUS_TRANSIENT,
                         .tier = RUMBLE_TIER_CRITICAL};
    for (int i = 0; i < RUMBLE_MAX_VOICES; i++) cal_play(&crit, 1.0f, -1, "test", 0);
    rumble_debug(&dbg);
    CHECK(dbg.active_voices == RUMBLE_MAX_VOICES, "voices full (%d)", dbg.active_voices);
    CHECK(!cal_play(rumble_preset(RUMBLE_CUE_GUARD), 1.0f, RUMBLE_CUE_GUARD, "test", 0) && strstr(g.last_reason, "no voice"),
          "lower tier finds no voice: %s", g.last_reason);
    CHECK(cal_play(&crit, 1.0f, -1, "test", 0) && g.last_outcome == CAL_OUT_PREEMPT, "same tier preempts");
    rumble_hard_stop(true);
    f0 = st_section("play audit: new / merged / preempted / reject reasons", f0);

    /* -- 8. JSON + HTTP helpers */
    {
        Sb b2 = {0};
        sb_jstr(&b2, "a\"b\\c\n\x01\x7f\xc3\xa9<");
        CHECK(b2.d && !strcmp(b2.d, "\"a\\\"b\\\\c\\n\\u0001\\u007f\xc3\xa9<\""), "escape: %s", b2.d ? b2.d : "(null)");
        sb_free(&b2);
        JW w = {0};
        jw_obj(&w);
        kv_num(&w, "n", NAN);
        kv_num(&w, "i", 3);
        kv_num(&w, "f", 0.45f);
        jw_key(&w, "a");
        jw_arr(&w);
        jw_int(&w, 1);
        jw_str(&w, "x");
        jw_obj(&w);
        jw_end(&w);
        jw_end_arr(&w);
        jw_end(&w);
        CHECK(w.sb.d && !strcmp(w.sb.d, "{\"n\":0,\"i\":3,\"f\":0.449999988,\"a\":[1,\"x\",{}]}"), "writer: %s", w.sb.d);
        sb_free(&w.sb);
        char txt[] = "{\"a\":1.5,\"b\":\"x\\\"y\\u00e9\\ud83d\\ude00\",\"c\":[1,2],\"d\":true,\"e\":null,\"f\":{\"g\":-2e3},"
                     "\"h\":\"0x1B\",\"env\":\"exp_decay\"}";
        int root = j_parse(&g_jdoc, txt);
        double v = 0;
        int iv = -1;
        CHECK(root >= 0, "parse: %s", g_jdoc.err ? g_jdoc.err : "");
        CHECK(jnum(&g_jdoc, root, "a", &v) == 1 && v == 1.5, "number");
        CHECK(jstr(&g_jdoc, root, "b") && !strcmp(jstr(&g_jdoc, root, "b"), "x\"y\xc3\xa9\xf0\x9f\x98\x80"), "string escapes");
        CHECK(jnum(&g_jdoc, root, "d", &v) == 1 && v == 1, "bool");
        CHECK(jnum(&g_jdoc, root, "e", &v) == 0 && jnum(&g_jdoc, root, "zz", &v) == 0, "null / absent");
        CHECK(jnum(&g_jdoc, jget(&g_jdoc, root, "f"), "g", &v) == 1 && v == -2000, "nested");
        CHECK(jnum(&g_jdoc, root, "h", &v) == 1 && v == 0x1B, "hex string id");
        CHECK(jnum(&g_jdoc, root, "c", &v) == -1, "array is not a number");
        CHECK(jenum(&g_jdoc, root, "env", ENV_NAMES, CAL_ENV_COUNT, &iv) == 1 && iv == RUMBLE_ENV_EXP_DECAY, "enum by name");
        const char *bad[] = {"{\"a\":}", "{\"a\":1,}", "[1 2]", "{\"a\":01}", "{\"a\":\"\x01\"}", "{\"a\":1} x",
                             "{\"a\":nul}", "\"\\x\""};
        for (int i = 0; i < (int)(sizeof bad / sizeof *bad); i++) {
            char tmp[64];
            snprintf(tmp, sizeof tmp, "%s", bad[i]);
            CHECK(j_parse(&g_jdoc, tmp) < 0, "malformed JSON #%d accepted", i);
        }
        char deep[200];
        memset(deep, '[', 100);
        deep[100] = 0;
        CHECK(j_parse(&g_jdoc, deep) < 0, "deep nesting rejected");
        char empty[] = "  ";
        CHECK(j_parse(&g_jdoc, empty) >= 0, "empty body = {}");
        /* preset validation */
        char p1[] = "{\"low\":1.7,\"dur_lo_ms\":-5,\"env_hi\":\"PULSES\",\"cat\":31,\"loop\":1,\"cooldown_ms\":99999}";
        root = j_parse(&g_jdoc, p1);
        RumblePreset pp;
        memset(&pp, 0, sizeof pp);
        ApiErr e = {0};
        CHECK(root >= 0 && cal_preset_apply(&g_jdoc, root, &pp, &e) == 0, "valid preset: %s", e.err);
        CHECK(pp.low == 1.0f && pp.dur_lo_ms == 0.0f && pp.env_hi == RUMBLE_ENV_PULSES && pp.cat == 31 && pp.loop == 1 &&
                  pp.cooldown_ms == (float)CAL_MAX_COOLDOWN_MS,
              "clamped preset fields");
        const char *badp[] = {"{\"cat\":32}", "{\"env_lo\":5}", "{\"bus\":\"LOUD\"}", "{\"loop\":2}", "{\"low\":\"x\"}",
                              "{\"tier\":1.5}"};
        for (int i = 0; i < (int)(sizeof badp / sizeof *badp); i++) {
            char tmp[64];
            snprintf(tmp, sizeof tmp, "%s", badp[i]);
            root = j_parse(&g_jdoc, tmp);
            RumblePreset q = pp;
            CHECK(root >= 0 && cal_preset_apply(&g_jdoc, root, &q, &e) < 0 && e.status == 400 &&
                      cal_presets_equal(&q, &pp),
                  "invalid preset #%d accepted", i);
        }
        CHECK(cal_clampd(NAN, 0, 1, 0.5) == 0.5 && cal_clampd(INFINITY, 0, 1, 0.25) == 0.25, "clamp non-finite -> default");
        CHECK(cal_clampd(2, 0, 1, 0) == 1 && cal_clampd(-1, 0, 1, 0.5) == 0 && cal_clampd(0.3, 0, 1, 0) == 0.3, "clamp range");
        const char hdr[] = "POST /api/play HTTP/1.1\r\nHost: 127.0.0.1\r\ncontent-length:   17 \r\nX-A: b\r\n\r\n";
        CHECK(cal_content_length(hdr, sizeof hdr - 1) == 17, "content-length case-insensitive");
        const char hdr2[] = "GET / HTTP/1.1\r\nContent-Length: 1x\r\n\r\n";
        CHECK(cal_content_length(hdr2, sizeof hdr2 - 1) == -2, "bad content-length");
        const char hdr3[] = "GET / HTTP/1.1\r\nX-Content-Length: 5\r\n\r\n";
        CHECK(cal_content_length(hdr3, sizeof hdr3 - 1) == -1, "header name must match exactly");
        const char duplicate[] = "Content-Length: 1\r\nContent-Length: 2\r\n\r\n";
        CHECK(cal_content_length(duplicate, sizeof duplicate - 1) == -2, "duplicate Content-Length");
        char nul_key[] = "{\"cue\\u0000suffix\":0}";
        CHECK(j_parse(&g_jdoc, nul_key) < 0, "escaped NUL cannot alias a key");
        char duplicate_key[] = "{\"cue\":0,\"\\u0063ue\":1}";
        CHECK(j_parse(&g_jdoc, duplicate_key) < 0, "duplicate decoded keys rejected");
        char nonfinite[] = "{\"gamma\":1e999}";
        CHECK(j_parse(&g_jdoc, nonfinite) < 0, "number overflow rejected");
        CHECK(cal_query_u64("a=1&since=42&esince=7", "since") == 42 && cal_query_u64("since=3", "esince") == 0,
              "query parsing");
    }
    f0 = st_section("JSON escape / writer / parser, clamps, HTTP header parsing", f0);
    (void)f0;

    printf("\n%d checks: %d passed, %d failed, %d known upstream issue(s) -> %s\n", st_pass + st_fail, st_pass, st_fail,
           st_known, st_fail ? "FAIL" : "PASS");
    return st_fail ? 1 : 0;
}

/* ================================================================== main */
static void cal_usage(void) {
    printf("albw-rumble-cal: ALBW controller rumble calibration and trigger audit\n"
           "  --port N      HTTP port on 127.0.0.1 (default %d)\n"
           "  --no-open     do not open the browser\n"
           "  --verbose     echo every event to stderr\n"
           "  --self-test   run the unit tests and exit (0 = pass)\n",
           CAL_DEFAULT_PORT);
}

int main(int argc, char **argv) {
    g.port = CAL_DEFAULT_PORT;
    int self_test = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--self-test")) self_test = 1;
        else if (!strcmp(argv[i], "--no-open")) g.no_open = 1;
        else if (!strcmp(argv[i], "--verbose")) g.verbose = 1;
        else if (!strcmp(argv[i], "--port") && i + 1 < argc) {
            char *end;
            long p = strtol(argv[++i], &end, 10);
            if (*end || p < 1 || p > 65535) {
                fprintf(stderr, "--port must be 1..65535\n");
                return 2;
            }
            g.port = (int)p;
        } else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            cal_usage();
            return 0;
        } else {
            fprintf(stderr, "unknown argument: %s\n", argv[i]);
            cal_usage();
            return 2;
        }
    }
    if (self_test) return cal_self_test();

    setvbuf(stderr, NULL, _IONBF, 0);
    g.cleanup_done = CreateEventA(NULL, TRUE, FALSE, NULL);
    SetConsoleCtrlHandler(cal_ctrl_handler, TRUE);
    DWORD path_len = GetModuleFileNameW(NULL, g.index_path, ARRAYSIZE(g.index_path));
    wchar_t *slash = path_len && path_len < ARRAYSIZE(g.index_path) ? wcsrchr(g.index_path, L'\\') : NULL;
    if (!slash || (size_t)(slash - g.index_path) + ARRAYSIZE(L"\\index.html") > ARRAYSIZE(g.index_path)) {
        fprintf(stderr, "cannot resolve index.html next to the executable\n");
        return 1;
    }
    wcscpy(slash, L"\\index.html");
    FILETIME started;
    GetSystemTimeAsFileTime(&started);
    snprintf(g.session, sizeof g.session, "%08lx%08lx-%08lx",
             started.dwHighDateTime, started.dwLowDateTime, GetCurrentProcessId());
    if (timeBeginPeriod(1) == TIMERR_NOERROR) g.timer_period = 1;

    /* keep gamepad events + rumble alive while the browser has focus */
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL_Init(SDL_INIT_GAMEPAD) failed: %s\n", SDL_GetError());
        return 1;
    }
    g.sdl_up = 1;
    rumble_init();                  /* ALBW_RUMBLE env + its own atexit zeroing */
    atexit(cal_atexit);             /* runs before rumble.c's (LIFO), while the pad is still set */
    cal_init_presets();
    cal_apply_floors();
    if (cal_http_listen(g.port)) {
        cal_cleanup();
        return 1;
    }
    cal_ev("info", "albw-rumble-cal listening on http://127.0.0.1:%d/ (sim %d Hz)", g.port, g.sim_hz);
    if (rumble_master_locked())
        cal_ev("info", "ALBW_RUMBLE is set: master locked at %.0f%%", (double)rumble_get_master() * 100.0);
    cal_pad_pick_first();
    if (!g.pad) cal_ev("hotplug", "no controller connected yet (hotplug is watched)");

    char url[64];
    snprintf(url, sizeof url, "http://127.0.0.1:%d/", g.port);
    printf("albw-rumble-cal: %s  (Ctrl+C to quit; motors are zeroed on exit)\n", url);
    fflush(stdout);
    if (!g.no_open) ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);

    double last = cal_now_ms(), acc = 0.0;
    while (!InterlockedCompareExchange(&g.quit, 0, 0)) {
        cal_sdl_events();
        double now = cal_now_ms();
        g.wall_ms = now;
        if (g.raw_active && now >= g.raw_deadline_ms) cal_raw_stop("safety timeout");
        acc += now - last;
        last = now;
        double step = 1000.0 / g.sim_hz;
        int n = 0;
        while (acc >= step && n < 4) {
            cal_step((float)step);
            acc -= step;
            n++;
        }
        if (acc >= step) {          /* far behind (debugger, sleep): drop the backlog */
            acc = 0.0;
            g.dropped_steps++;
        }
        double wait = step - acc;
        long us = (long)(wait * 1000.0);
        if (us > 4000) us = 4000;
        if (us < 0) us = 0;
        cal_http_poll(us);
    }
    printf("albw-rumble-cal: stopping motors and exiting\n");
    fflush(stdout);
    cal_cleanup();
    if (g.cleanup_done) SetEvent(g.cleanup_done);
    return 0;
}
