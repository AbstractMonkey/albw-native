/* Rumble observers (see rumble_hooks.h). Compiled into platform.c's translation unit or on its own;
 * file-scope names are prefixed rmh_. Game symbols are weak, so host-only binaries (asset viewer,
 * Qt frontend, unit tests) link without the game: absent, the player observer never fires. */
#include "rumble_hooks.h"
#include "rumble.h"
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* PlayerData instance pointer (native/GLOBALS.md); a 32-bit guest pointer word in every build */
extern uint32_t data_0070FB60 __attribute__((weak));
extern int albw_mem_ss_region(int i, uint8_t **base, uint32_t *committed) __attribute__((weak));
/* optional probes: weak defaults return "unknown" so gen_stubs.py never emits fatal tripwire
 * stubs for them; a strong definition in game code overrides either hook cleanly. */
__attribute__((weak)) int albw_rumble_player_hp(void) { return -1; }
__attribute__((weak)) float albw_camera_quake_level(void) { return -1.0f; }

static const uint8_t *rmh_guest_ptr(uint32_t va, size_t need) {
    if (!va) return NULL;
    if (albw_mem_ss_region) {
        for (int r = 0; r < 2; r++) {
            uint8_t *base = NULL;
            uint32_t committed = 0;
            if (albw_mem_ss_region(r, &base, &committed) != 0 || !base || committed == 0) continue;
            uint64_t rva = (uint64_t)(uintptr_t)base;
            if ((uint64_t)va >= rva && (uint64_t)va - rva <= (uint64_t)committed &&
                (uint64_t)need <= (uint64_t)committed - ((uint64_t)va - rva))
                return base + ((uint64_t)va - rva);
        }
        return NULL;
    }
    return (uint64_t)va <= UINTPTR_MAX - need ? (const uint8_t *)(uintptr_t)va : NULL;
}

#define RMH_ACTION_COUNT 178            /* rows of data_007111A8 */
#define RMH_ACT_OFS 0x14                /* PlayerData +0x14: the action object */
#define RMH_ACT_ID_OFS 0x42             /* action object +0x42: s16 current action id */
#define RMH_GRACE_MS 500.0f
#define RMH_MERGE_MS 200.0f
#define RMH_HEAVY_DROP 8                /* quarter hearts lost at once that count as a heavy hit */
#define RMH_QUAKE_MIN 0.15f
#define RMH_QUAKE_IMPULSE_RISE 0.15f
#define RMH_QUAKE_IMPULSE_LEVEL 0.2f
#define RMH_QUAKE_TREMOR_LEVEL 0.3f
#define RMH_QUAKE_TREMOR_HOLD_MS 250.0f
#define RMH_QUAKE_TREMOR_MAX_MS 4000.0f
#define RMH_PUSH_TREMOR_MIN_MS 400.0f   /* pushed shakes longer than this also get a tremor */

/* player action ids (rows of data_007111A8, names from 005C88D4) */
enum {
    RMH_DMG_NORMAL_F = 0x0B, RMH_DMG_NORMAL_B, RMH_DMG_MIDDLE_F, RMH_DMG_MIDDLE_B, RMH_DMG_BIG_F,
    RMH_DMG_BIG_B, RMH_DMG_FALL, RMH_DMG_DROWN, RMH_DMG_SAND_DROWN, RMH_DMG_LAVA_FALL, RMH_DMG_BIRIBIRI,
    RMH_DMG_PIYORI, RMH_DMG_BOYOYON, RMH_DMG_FIRE_PILLAR, RMH_DMG_HAMMER, RMH_DMG_TORNADE,
    RMH_DMG_TORNADE_WAIT, RMH_DMG_BOOMERANG_PULL, RMH_DMG_SWIM_F, RMH_DMG_SWIM_B, RMH_DMG_FIRE_F,
    RMH_DMG_FIRE_B, RMH_DMG_ICE, RMH_DMG_GRAB, RMH_DMG_GRAB_LIKELIKE, RMH_DMG_BELCH_LIKELIKE,
    RMH_DMG_BELCH_LIKELIKE_UP, RMH_DMG_CHEWUP_LIKELIKE, RMH_DMG_SHIELD, RMH_DMG_SCENE_CHANGE,
    RMH_DMG_LAYER_CHANGE,                                   /* 0x29 */
    RMH_PREWALL_OUT_FORCE_DAMAGE = 0x6A,                    /* State_PreWallOutForceDamege */
    RMH_DIE_BEFORE = 0x98, RMH_DIE_ANM = 0x99, RMH_RESURGE = 0x9A, RMH_DIE_RENTAL = 0x9B,
};

static struct {
    int has_base, last_action, last_hp, dead;
    float grace_ms;
    double now_ms, last_hit_ms;
    int last_hit_kind;
    float quake_prev, quake_hold_ms;
    float tremor_left_ms;
    uint32_t tremor;
    int tremor_spent;                   /* a held level used up its 4 s: wait for it to drop */
    float (*quake_probe)(void);
    int disabled;                       /* -1 = env not read yet */
    RumbleHooksStats st;
} rmh = {.last_action = -1, .last_hp = -1, .last_hit_ms = -1e9, .disabled = -1};

int rumble_hooks_action_hit_kind(int a) {
    switch (a) {
    case RMH_DMG_NORMAL_F: case RMH_DMG_NORMAL_B: case RMH_DMG_PIYORI: case RMH_DMG_BOYOYON:
    case RMH_DMG_BOOMERANG_PULL: case RMH_DMG_SWIM_F: case RMH_DMG_SWIM_B: case RMH_DMG_GRAB:
    case RMH_DMG_GRAB_LIKELIKE: case RMH_DMG_BELCH_LIKELIKE: case RMH_DMG_BELCH_LIKELIKE_UP:
    case RMH_DMG_CHEWUP_LIKELIKE: case RMH_PREWALL_OUT_FORCE_DAMAGE:
        return RUMBLE_HIT_LIGHT;
    case RMH_DMG_MIDDLE_F: case RMH_DMG_MIDDLE_B: case RMH_DMG_BIG_F: case RMH_DMG_BIG_B:
    case RMH_DMG_FALL: case RMH_DMG_DROWN: case RMH_DMG_SAND_DROWN: case RMH_DMG_LAVA_FALL:
    case RMH_DMG_FIRE_PILLAR: case RMH_DMG_HAMMER: case RMH_DMG_TORNADE:
        return RUMBLE_HIT_HEAVY;
    case RMH_DMG_BIRIBIRI: case RMH_DMG_FIRE_F: case RMH_DMG_FIRE_B: case RMH_DMG_ICE:
        return RUMBLE_HIT_ELEMENT;
    case RMH_DMG_SHIELD:
        return RUMBLE_HIT_GUARD;
    default:            /* TornadeWait follows Tornade; Scene / LayerChange are transitions */
        return RUMBLE_HIT_NONE;
    }
}

int rumble_hooks_action_is_death(int a) {
    return a == RMH_DIE_BEFORE || a == RMH_DIE_ANM || a == RMH_DIE_RENTAL;
}

static int rmh_disabled(void) {
    if (rmh.disabled < 0) {
        const char *e = getenv("ALBW_RUMBLE_HOOKS");
        rmh.disabled = e && !strcmp(e, "0");
    }
    return rmh.disabled;
}

static void rmh_stop_tremor(void) {
    if (rmh.tremor) rumble_stop(rmh.tremor);
    rmh.tremor = 0;
    rmh.tremor_left_ms = 0.0f;
}

void rumble_hooks_reset(void) {
    rmh_stop_tremor();
    rmh.has_base = 0;
    rmh.last_action = rmh.last_hp = -1;
    rmh.dead = 0;
    rmh.grace_ms = RMH_GRACE_MS;
    rmh.last_hit_ms = -1e9;
    rmh.last_hit_kind = RUMBLE_HIT_NONE;
    rmh.quake_prev = 0.0f;
    rmh.quake_hold_ms = 0.0f;
    rmh.tremor_spent = 0;
}

void rumble_hooks_set_quake_probe(float (*fn)(void)) { rmh.quake_probe = fn; }

void rumble_hooks_stats(RumbleHooksStats *out) {
    if (out) *out = rmh.st;
}

/* ------------------------------------------------------------------ cues */
static void rmh_hit(int kind) {
    if (kind == RUMBLE_HIT_NONE) return;
    /* merge: a second report of the same hit (action + HP) or a weaker one within 200 ms */
    if (rmh.now_ms - rmh.last_hit_ms < RMH_MERGE_MS && kind <= rmh.last_hit_kind) return;
    rmh.last_hit_ms = rmh.now_ms;
    rmh.last_hit_kind = kind;
    switch (kind) {
    case RUMBLE_HIT_LIGHT: rumble_play_cue(RUMBLE_CUE_HIT_LIGHT, 1.0f), rmh.st.hits_light++; break;
    case RUMBLE_HIT_HEAVY: rumble_play_cue(RUMBLE_CUE_HIT_HEAVY, 1.0f), rmh.st.hits_heavy++; break;
    case RUMBLE_HIT_ELEMENT: rumble_play_cue(RUMBLE_CUE_HIT_ELEMENT, 1.0f), rmh.st.hits_element++; break;
    case RUMBLE_HIT_GUARD: rumble_play_cue(RUMBLE_CUE_GUARD, 1.0f), rmh.st.guards++; break;
    default: break;
    }
}

static void rmh_death(void) {
    if (rmh.dead) return;
    rmh.dead = 1;
    rmh_stop_tremor();
    rumble_play_cue(RUMBLE_CUE_DEATH, 1.0f);
    rmh.st.deaths++;
}

static void rmh_tremor(float gain, float ms) {
    if (ms > RMH_QUAKE_TREMOR_MAX_MS) ms = RMH_QUAKE_TREMOR_MAX_MS;
    if (!rumble_is_playing(rmh.tremor)) {
        rmh.tremor = rumble_play_cue(RUMBLE_CUE_QUAKE_TREMOR, gain);
        if (!rmh.tremor) return;
        rmh.st.quake_tremors++;
    }
    if (ms > rmh.tremor_left_ms) rmh.tremor_left_ms = ms;
}

void rumble_hooks_camera_quake(float magnitude, float duration_ms) {
    if (rmh_disabled()) return;
    if (!(magnitude >= RMH_QUAKE_MIN)) {     /* idle / movement noise (and NaN) */
        rmh.st.quakes_filtered++;
        return;
    }
    if (magnitude > 1.0f) magnitude = 1.0f;
    if (rumble_play_cue(RUMBLE_CUE_QUAKE_IMPULSE, magnitude)) rmh.st.quake_impulses++;
    if (duration_ms > RMH_PUSH_TREMOR_MIN_MS) rmh_tremor(magnitude * 0.8f, duration_ms);
}

/* ------------------------------------------------------------------ observation */
static void rmh_quake_level(float q, float dt) {
    if (q < 0.0f) return;                    /* no quake source */
    if (q > 1.0f) q = 1.0f;
    if (q >= RMH_QUAKE_IMPULSE_LEVEL && q - rmh.quake_prev >= RMH_QUAKE_IMPULSE_RISE) {
        if (rumble_play_cue(RUMBLE_CUE_QUAKE_IMPULSE, q)) rmh.st.quake_impulses++;
    } else if (q > 0.0f && q < RMH_QUAKE_MIN && q > rmh.quake_prev) {
        rmh.st.quakes_filtered++;
    }
    rmh.quake_hold_ms = q >= RMH_QUAKE_TREMOR_LEVEL ? rmh.quake_hold_ms + dt : 0.0f;
    if (rmh.quake_hold_ms >= RMH_QUAKE_TREMOR_HOLD_MS && !rmh.tremor_spent) rmh_tremor(q, RMH_QUAKE_TREMOR_MAX_MS);
    if (q < RMH_QUAKE_MIN) {
        if (rmh.tremor) rmh_stop_tremor();
        rmh.tremor_spent = 0;
    }
    rmh.quake_prev = q;
}

void rumble_hooks_observe(const RumbleHooksSample *s, float dt) {
    if (!(dt > 0.0f)) dt = 0.0f;
    if (dt > 50.0f) dt = 50.0f;
    rmh.now_ms += dt;
    if (rmh.tremor_left_ms > 0.0f) {
        rmh.tremor_left_ms -= dt;
        if (rmh.tremor_left_ms <= 0.0f) rmh.tremor_spent = 1;     /* auto-fade: at most 4 s */
        if (rmh.tremor_left_ms <= 0.0f || !rumble_is_playing(rmh.tremor)) rmh_stop_tremor();
    }
    if (rmh.grace_ms > 0.0f) rmh.grace_ms -= dt;
    if (!s || !s->valid) {                   /* no player: the next one starts from scratch */
        if (rmh.has_base) rmh.st.rebaselines++;
        rmh.has_base = 0;
        return;
    }
    if (!rmh.has_base || rmh.grace_ms > 0.0f) {
        rmh.has_base = 1;
        rmh.last_action = s->action;
        rmh.last_hp = s->hp;
        rmh.dead = rumble_hooks_action_is_death(s->action);
        rmh.quake_prev = s->quake > 0.0f ? s->quake : 0.0f;
        rmh.quake_hold_ms = 0.0f;
        return;
    }

    /* action transitions */
    int a = s->action, old = rmh.last_action;
    if (a != old) {
        if (rumble_hooks_action_is_death(a)) rmh_death();
        else {
            int k = rumble_hooks_action_hit_kind(a), ko = rumble_hooks_action_hit_kind(old);
            if (k != RUMBLE_HIT_NONE && k > ko) rmh_hit(k);
            if (a != RMH_RESURGE && !rumble_hooks_action_is_death(a)) rmh.dead = 0;
        }
    }
    /* HP (when a source exists) */
    if (s->hp >= 0 && rmh.last_hp >= 0 && s->hp < rmh.last_hp) {
        int drop = rmh.last_hp - s->hp;
        if (s->hp == 0) rmh_death();
        else rmh_hit(drop >= RMH_HEAVY_DROP ? RUMBLE_HIT_HEAVY : RUMBLE_HIT_LIGHT);
    }
    rmh.last_action = a;
    rmh.last_hp = s->hp;
    rmh_quake_level(s->quake, dt);
}

int rumble_hooks_read_game(RumbleHooksSample *o) {
    o->valid = 0;
    o->action = -1;
    o->hp = -1;
    o->quake = -1.0f;
    if (&data_0070FB60 != NULL && data_0070FB60) {
        const uint8_t *rp = rmh_guest_ptr(data_0070FB60, RMH_ACT_OFS + 4u);
        uint32_t act = 0;
        if (rp) memcpy(&act, rp + RMH_ACT_OFS, 4);
        const uint8_t *ap = rmh_guest_ptr(act, RMH_ACT_ID_OFS + 2u);
        if (ap) {
            int16_t id = 0;
            memcpy(&id, ap + RMH_ACT_ID_OFS, 2);
            if (id >= 0 && id < RMH_ACTION_COUNT) o->valid = 1, o->action = id;
        }
    }
    if (o->valid) {
        int hp = albw_rumble_player_hp();
        o->hp = hp >= 0 ? hp : -1;
    }
    float (*probe)(void) = rmh.quake_probe ? rmh.quake_probe : albw_camera_quake_level;
    {
        float q = probe();
        o->quake = q >= 0.0f ? q : -1.0f;    /* NaN -> unknown */
    }
    return o->valid;
}

void rumble_hooks_tick(float real_dt_ms) {
    if (rmh_disabled()) return;
    RumbleHooksSample s;
    rumble_hooks_read_game(&s);
    rumble_hooks_observe(&s, real_dt_ms);
}
