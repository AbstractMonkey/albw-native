/* albw-rumble-cal: standalone controller rumble calibration and trigger audit for ALBW.
 *
 * Links the UNMODIFIED native/platform/rumble.c (mixer + HID throttle, 20 cue presets) and
 * rumble_hooks.c (player damage / KO, damage-amount feathering, action-edge and effect-sound
 * classifiers, the opt-in Low-HP heartbeat, camera-quake observers and the live HP / max-HP / quake
 * probes). rumble_hooks.c alone is compiled with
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

/* ================================================================== game stubs + fake guest image
 * rumble_hooks.c references the two game instance pointers and albw_mem_ss_region() as weak
 * externals; PE/COFF weak undefined symbols do not resolve to NULL reliably on i686 MinGW, so
 * they are defined here. albw_rumble_player_hp(), albw_rumble_player_max_hp() and
 * albw_camera_quake_level() are rumble_hooks.c's own strong probes: with both instance pointers 0
 * they report "unknown" (-1 / -1 / -1.0f), which is the state the tool starts in and the self-test's
 * first sections check.
 *
 * The hook simulator then points the two globals into a 4 KB fake guest image, so the REAL probes
 * and rumble_hooks_read_game() walk their real pointer chains:
 *   action  *(s16 *)(*(u32 *)(*data_0070FB60 + 0x14) + 0x42)
 *   HP      *(u8  *)(*(u32 *)(*data_0070FB60 + 0x10) + 0x598)   (max HP at +0x599, 0x0C..0x50)
 *   quake   *(u32 *)(*(u32 *)(*data_00708998 + 0x18) + 0x184) -> mask +0x10, two slots at +0x14
 * This process is 32-bit, so a guest VA is a host address; rmh_guest_ptr() bounds-checks every hop
 * against the one region albw_mem_ss_region() reports. The image is laid out with the RMH_*_OFS
 * values build.sh extracts from rumble_hooks.c, so it follows that file. */
uint32_t data_0070FB60 = 0;
uint32_t data_00708998 = 0;
int albw_mem_ss_region(int i, uint8_t **base, uint32_t *committed);
uint32_t cal_rumble_play_cue(RumbleCue c, float gain);

#define CAL_IMG_SIZE 0x1000u
enum {
    CAL_IMG_PLAYERDATA = 0x000,    /* +0x10 actor, +0x14 action component */
    CAL_IMG_ACTCOMP = 0x040,       /* +0x42 s16 action id */
    CAL_IMG_ACTOR = 0x100,         /* +0x598 hp, +0x599 max hp */
    CAL_IMG_CAMMGR = 0x700,        /* +0x18 controller */
    CAL_IMG_CAMCTRL = 0x740,       /* +0x184 CameraQuake */
    CAL_IMG_QUAKE = 0x900,         /* +0x10 mask, +0x14 two 0x18-byte slots */
};
_Static_assert(sizeof(void *) == 4, "the fake guest image needs a 32-bit build (guest VA == host address)");
_Static_assert(CAL_IMG_PLAYERDATA + RMH_ACT_OFS + 4 <= CAL_IMG_ACTCOMP, "image layout: PlayerData");
_Static_assert(CAL_IMG_ACTCOMP + RMH_ACT_ID_OFS + 2 <= CAL_IMG_ACTOR, "image layout: action component");
_Static_assert(CAL_IMG_ACTOR + RMH_MAX_HP_OFS + 1 <= CAL_IMG_CAMMGR, "image layout: player actor");
_Static_assert(CAL_IMG_CAMMGR + RMH_CAM_CTRL_OFS + 4 <= CAL_IMG_CAMCTRL, "image layout: CameraMgr");
_Static_assert(CAL_IMG_CAMCTRL + RMH_CAM_QUAKE_OFS + 4 <= CAL_IMG_QUAKE, "image layout: camera controller");
_Static_assert(CAL_IMG_QUAKE + RMH_QUAKE_SLOT_OFS + 2 * RMH_QUAKE_SLOT_STRIDE <= CAL_IMG_SIZE, "image layout: CameraQuake");
static uint32_t cal_img_store[CAL_IMG_SIZE / 4];
static int cal_img_on;
#define CAL_IMG ((uint8_t *)cal_img_store)

int albw_mem_ss_region(int i, uint8_t **base, uint32_t *committed) {
    if (!cal_img_on || i != 0) return -1;
    *base = CAL_IMG;
    *committed = CAL_IMG_SIZE;
    return 0;
}

/* one CameraQuake slot as the game keeps it (fields rumble_hooks.c reads: +0x00 u16 total frames,
 * +0x04 f32 amplitude, +0x10 u16 remaining frames, +0x12 u16 delay left) */
typedef struct {
    int active;
    uint16_t total, rem, delay_left;
    float amp;
} CalQuakeSlot;

static uint32_t cal_img_va(uint32_t off) { return (uint32_t)(uintptr_t)(CAL_IMG + off); }
static void cal_img_put32(uint32_t off, uint32_t v) { memcpy(CAL_IMG + off, &v, 4); }
static void cal_img_put16(uint32_t off, uint16_t v) { memcpy(CAL_IMG + off, &v, 2); }

/* PlayerData: valid = 0 clears the instance pointer ("no player") */
static void cal_img_player(int valid, int action, int hp, int max_hp) {
    cal_img_on = 1;
    cal_img_put32(CAL_IMG_PLAYERDATA + RMH_ACTOR_OFS, cal_img_va(CAL_IMG_ACTOR));
    cal_img_put32(CAL_IMG_PLAYERDATA + RMH_ACT_OFS, cal_img_va(CAL_IMG_ACTCOMP));
    cal_img_put16(CAL_IMG_ACTCOMP + RMH_ACT_ID_OFS, (uint16_t)(int16_t)action);
    CAL_IMG[CAL_IMG_ACTOR + RMH_HP_OFS] = (uint8_t)hp;
    CAL_IMG[CAL_IMG_ACTOR + RMH_MAX_HP_OFS] = (uint8_t)max_hp;
    data_0070FB60 = valid ? cal_img_va(CAL_IMG_PLAYERDATA) : 0;
}

/* CameraMgr: present = 0 clears the instance pointer (the probe then reports -1) */
static void cal_img_camera(int present, const CalQuakeSlot slot[2]) {
    cal_img_on = 1;
    cal_img_put32(CAL_IMG_CAMMGR + RMH_CAM_CTRL_OFS, cal_img_va(CAL_IMG_CAMCTRL));
    cal_img_put32(CAL_IMG_CAMCTRL + RMH_CAM_QUAKE_OFS, cal_img_va(CAL_IMG_QUAKE));
    uint8_t mask = 0;
    for (uint32_t k = 0; k < 2; k++) {
        uint32_t so = CAL_IMG_QUAKE + RMH_QUAKE_SLOT_OFS + k * RMH_QUAKE_SLOT_STRIDE;
        memset(CAL_IMG + so, 0, RMH_QUAKE_SLOT_STRIDE);
        if (!slot[k].active) continue;
        mask |= (uint8_t)(1u << k);
        cal_img_put16(so + 0x00, slot[k].total);
        memcpy(CAL_IMG + so + 0x04, &slot[k].amp, 4);
        cal_img_put16(so + 0x10, slot[k].rem);
        cal_img_put16(so + 0x12, slot[k].delay_left);
    }
    CAL_IMG[CAL_IMG_QUAKE + RMH_QUAKE_MASK_OFS] = mask;
    data_00708998 = present ? cal_img_va(CAL_IMG_CAMMGR) : 0;
}

/* back to the start-up state: no game globals, the probes report unknown */
static void cal_img_off(void) {
    data_0070FB60 = 0;
    data_00708998 = 0;
    cal_img_on = 0;
}

/* ================================================================== tables */
#define CAL_ENV_COUNT 5
#define CAL_TIER_COUNT 4
#define CAL_DEFAULT_PORT 18492
#define CAL_REQ_MAX (64 * 1024)
#define CAL_MAX_CONN 32
#define CAL_FRAME_RING 512
#define CAL_EVENT_RING 256
#define CAL_HANDLE_RING 64
#define CAL_CAP_MAX 8
#define CAL_MAX_DUR_MS 10000.0
#define CAL_MAX_COOLDOWN_MS 10000.0
#define CAL_MAX_PULSE_MS 5000.0
#define CAL_RAW_TIMEOUT_MIN 100.0
#define CAL_RAW_TIMEOUT_MAX 5000.0
#define CAL_HP_INIT 80                 /* the simulated player's max HP at start: 20 hearts = 0x50, the game's cap */
#define CAL_HP_MAX_MIN 0x0C            /* max HP the probes accept: 3 hearts .. 20 hearts, in quarter hearts */
#define CAL_HP_MAX_MAX 0x50
#define CAL_LOW_HP_QH 4                /* 1 heart: at or below the Low-HP threshold for every max HP */
#define CAL_NEUTRAL_ACTION 0           /* any non-damage action id */

/* one entry per RumbleCue / RMB_CAT_*, in enum order. build.sh also extracts both enums from
 * rumble.h / rumble.c (CAL_GEN_CUE_NAMES / CAL_GEN_CAT_NAMES) and the self-test compares them. */
static const char *const CUE_NAMES[] = {
    "HIT_LIGHT",   "HIT_HEAVY",      "HIT_ELEMENT",  "GUARD",       "DEATH",        "QUAKE_IMPULSE", "QUAKE_TREMOR",
    "EXPLOSION",   "BOSS_FINAL_HIT", "IMPACT_HEAVY", "SPIN_ATTACK", "CHARGE_READY", "CLANK",         "HIT_CONFIRM",
    "CHEST_OPEN",  "HEAVY_DOOR",     "MERGE_TICK",   "PORTAL_SWELL", "SHOT_KICK",   "LOW_HP"};
static const char *const CUE_LABELS[] = {
    "Light hit taken: high-motor snap",
    "Heavy hit taken: high snap + low body",
    "Shock / fire / ice hit",
    "Shield block, sword clash: metallic double tap",
    "KO: high drops early, low fades",
    "Impulsive screen shake: wall bonk, hammer ground slam",
    "Long shake: sustain loop (a polled tremor is capped at 4 s)",
    "Bombs, boss death explosion",
    "Boss finishing blow",
    "Rock / ice break, statue landing, hammer big landing, dash break",
    "Sword spin attack",
    "Spin charge complete: short high-motor tick",
    "Sword deflect, armour bounce, locked door",
    "Sword hit landed on an enemy",
    "Treasure chest, big chest, item-get flourish",
    "Door / boss door stone grind",
    "Wall merge enter / exit / force-out",
    "Lorule fissure, warp swell",
    "Bow, hookshot, boomerang, rod shot kick",
    "Low-HP heartbeat (opt-in): low-motor double pulse on the AMBIENT bus"};
static const char *const ENV_NAMES[CAL_ENV_COUNT] = {"SQUARE", "EXP_DECAY", "LINEAR_DECAY", "RAMP_UP", "PULSES"};
static const char *const BUS_NAMES[RUMBLE_BUS_COUNT] = {"TRANSIENT", "SUSTAIN", "AMBIENT"};
static const char *const TIER_NAMES[CAL_TIER_COUNT] = {"AMBIENT", "SUSTAIN", "NORMAL", "CRITICAL"};
/* rumble.c's private enum { RMB_CAT_NONE, RMB_CAT_HIT_LIGHT, ... }: NONE + one category per cue */
#define CAL_CAT_NAMED 21
static const char *const CAT_NAMES[] = {
    "NONE",         "HIT_LIGHT",    "HIT_HEAVY", "ELEMENT",     "GUARD",      "DEATH",      "QUAKE",
    "TREMOR",       "EXPLOSION",    "BOSS_FINAL_HIT", "IMPACT_HEAVY", "SPIN_ATTACK", "CHARGE_READY", "CLANK",
    "HIT_CONFIRM",  "CHEST_OPEN",   "HEAVY_DOOR", "MERGE_TICK",  "PORTAL_SWELL", "SHOT_KICK", "LOW_HP"};
_Static_assert(RUMBLE_CUE_COUNT == 20, "RumbleCue changed: update CUE_NAMES / CUE_LABELS / CAT_NAMES / CAL_MOMENTS");
_Static_assert(RUMBLE_CUE_LOW_HP == RUMBLE_CUE_COUNT - 1, "LOW_HP is the last cue (the self-test's range checks use it)");
_Static_assert(sizeof CUE_NAMES / sizeof *CUE_NAMES == RUMBLE_CUE_COUNT, "CUE_NAMES must name every RumbleCue");
_Static_assert(sizeof CUE_LABELS / sizeof *CUE_LABELS == RUMBLE_CUE_COUNT, "CUE_LABELS must cover every RumbleCue");
_Static_assert(sizeof CAT_NAMES / sizeof *CAT_NAMES == CAL_CAT_NAMED, "CAT_NAMES must have CAL_CAT_NAMED entries");
_Static_assert(CAL_CAT_NAMED == RUMBLE_CUE_COUNT + 1 && CAL_CAT_NAMED <= RUMBLE_MAX_CATS, "one category per cue, plus NONE");
static const char *const HIT_NAMES[] = {"None", "Guard", "Element", "Light", "Heavy"};
static const char *const LEVEL_NAMES[RUMBLE_LEVEL_COUNT] = {"off", "low", "medium", "high"};
static const char *const LEVEL_TITLES[RUMBLE_LEVEL_COUNT] = {"Off", "Low", "Medium", "High"};

/* damage-amount feathering: the heart amounts the tester and the matrix use (quarter hearts) */
#define CAL_FEATHER_N 7
static const int CAL_FEATHER_QH[CAL_FEATHER_N] = {1, 2, 4, 6, 8, 12, 16};
static const char *const CAL_FEATHER_HEARTS[CAL_FEATHER_N] = {"1/4", "1/2", "1", "1.5", "2", "3", "4+"};
typedef struct {
    const char *key, *label;
    int kind, action;                  /* RUMBLE_HIT_* of the damage action; action -1 = HP drop only */
} CalDamageRow;
static const CalDamageRow CAL_DAMAGE_ROWS[] = {
    {"light", "Light damage action (0x0B State_DamageNormalF)", RUMBLE_HIT_LIGHT, 0x0B},
    {"heavy", "Heavy damage action (0x0D State_DamageMiddleF)", RUMBLE_HIT_HEAVY, 0x0D},
    {"element", "Element damage action (0x15 State_DamageBiriBiri)", RUMBLE_HIT_ELEMENT, 0x15},
    {"hp_only", "HP drop only (no damage action)", RUMBLE_HIT_NONE, -1},
    {"guard", "Shield block (0x27 State_DamageShield)", RUMBLE_HIT_GUARD, 0x27},
};
#define CAL_DAMAGE_ROW_N ((int)(sizeof CAL_DAMAGE_ROWS / sizeof *CAL_DAMAGE_ROWS))
#define CAL_DAMAGE_MATRIX_ROWS 4       /* the guard row is constant (gain 1.00): left out of the matrix */

/* every player action row of rumble_hooks.c's enum that fires a cue or is tracked by the hit / death
 * classifiers (State_* names from 005C88D4's action table). The rows that only mute the Low-HP
 * heartbeat are CAL_LOW_HP_MUTES below. */
typedef struct {
    int id;
    const char *state, *ident;
    int kind, death;                   /* rumble_hooks_action_hit_kind() / _is_death() */
    int ev_cue;                        /* rumble_hooks_action_event_cue(): RumbleCue or -1 */
    float ev_gain;
    const char *note;
} CalAction;
#define A_HIT(id, st, ident, kind, note) {id, st, ident, kind, 0, -1, 0.0f, note}
#define A_DIE(id, st, ident, note) {id, st, ident, RUMBLE_HIT_NONE, 1, -1, 0.0f, note}
#define A_EVT(id, st, ident, cue, gain, note) {id, st, ident, RUMBLE_HIT_NONE, 0, cue, gain, note}
static const CalAction CAL_ACTIONS[] = {
    A_EVT(0x06, "State_HammerJumpBigLanding", "RMH_ACT_HAMMER_BIG_LAND", RUMBLE_CUE_IMPACT_HEAVY, 1.00f,
          "hammer jump: big landing"),
    A_EVT(0x09, "State_DashStagger", "RMH_ACT_DASH_STAGGER", RUMBLE_CUE_QUAKE_IMPULSE, 0.85f,
          "dash into a wall; shares category QUAKE with camera quake preset 7 and SE_PL_HIT_WALL"),
    A_HIT(0x0B, "State_DamageNormalF", "RMH_DMG_NORMAL_F", RUMBLE_HIT_LIGHT, ""),
    A_HIT(0x0C, "State_DamageNormalB", "RMH_DMG_NORMAL_B", RUMBLE_HIT_LIGHT, ""),
    A_HIT(0x0D, "State_DamageMiddleF", "RMH_DMG_MIDDLE_F", RUMBLE_HIT_HEAVY, ""),
    A_HIT(0x0E, "State_DamageMiddleB", "RMH_DMG_MIDDLE_B", RUMBLE_HIT_HEAVY, ""),
    A_HIT(0x0F, "State_DamageBigF", "RMH_DMG_BIG_F", RUMBLE_HIT_HEAVY, ""),
    A_HIT(0x10, "State_DamageBigB", "RMH_DMG_BIG_B", RUMBLE_HIT_HEAVY, ""),
    A_HIT(0x11, "State_DamageFall", "RMH_DMG_FALL", RUMBLE_HIT_HEAVY, "pit fall"),
    A_HIT(0x12, "State_DamageDrown", "RMH_DMG_DROWN", RUMBLE_HIT_HEAVY, "drowning"),
    A_HIT(0x13, "State_DamageSandDrown", "RMH_DMG_SAND_DROWN", RUMBLE_HIT_HEAVY, "quicksand"),
    A_HIT(0x14, "State_DamageLavaFall", "RMH_DMG_LAVA_FALL", RUMBLE_HIT_HEAVY, "lava"),
    A_HIT(0x15, "State_DamageBiriBiri", "RMH_DMG_BIRIBIRI", RUMBLE_HIT_ELEMENT, "electric shock"),
    A_HIT(0x16, "State_DamagePiyori", "RMH_DMG_PIYORI", RUMBLE_HIT_LIGHT, "stun"),
    A_HIT(0x17, "State_DamageBoyoyon", "RMH_DMG_BOYOYON", RUMBLE_HIT_LIGHT, "bounce-off"),
    A_HIT(0x18, "State_DamageFirePillar", "RMH_DMG_FIRE_PILLAR", RUMBLE_HIT_HEAVY, "fire pillar"),
    A_HIT(0x19, "State_DamageHammer", "RMH_DMG_HAMMER", RUMBLE_HIT_HEAVY, "hammer"),
    A_HIT(0x1A, "State_DamageTornade", "RMH_DMG_TORNADE", RUMBLE_HIT_HEAVY, "tornado"),
    A_HIT(0x1B, "State_DamageTornadeWait", "RMH_DMG_TORNADE_WAIT", RUMBLE_HIT_NONE,
          "follows Tornade: tracked, never a second cue"),
    A_HIT(0x1C, "State_DamageBoomerangPull", "RMH_DMG_BOOMERANG_PULL", RUMBLE_HIT_LIGHT, ""),
    A_HIT(0x1D, "State_DamageSwimF", "RMH_DMG_SWIM_F", RUMBLE_HIT_LIGHT, ""),
    A_HIT(0x1E, "State_DamageSwimB", "RMH_DMG_SWIM_B", RUMBLE_HIT_LIGHT, ""),
    A_HIT(0x1F, "State_DamageFireF", "RMH_DMG_FIRE_F", RUMBLE_HIT_ELEMENT, "fire"),
    A_HIT(0x20, "State_DamageFireB", "RMH_DMG_FIRE_B", RUMBLE_HIT_ELEMENT, "fire"),
    A_HIT(0x21, "State_DamageIce", "RMH_DMG_ICE", RUMBLE_HIT_ELEMENT, "ice"),
    A_HIT(0x22, "State_DamageGrab", "RMH_DMG_GRAB", RUMBLE_HIT_LIGHT, "grab"),
    A_HIT(0x23, "State_DamageGrabLikeLike", "RMH_DMG_GRAB_LIKELIKE", RUMBLE_HIT_LIGHT, "Like Like grab"),
    A_HIT(0x24, "State_DamageBelchLikeLike", "RMH_DMG_BELCH_LIKELIKE", RUMBLE_HIT_LIGHT, ""),
    A_HIT(0x25, "State_DamageBelchLikeLikeUp", "RMH_DMG_BELCH_LIKELIKE_UP", RUMBLE_HIT_LIGHT, ""),
    A_HIT(0x26, "State_DamageChewUpLikeLike", "RMH_DMG_CHEWUP_LIKELIKE", RUMBLE_HIT_LIGHT, ""),
    A_HIT(0x27, "State_DamageShield", "RMH_DMG_SHIELD", RUMBLE_HIT_GUARD, "shield block"),
    A_HIT(0x28, "State_DamageSceneChange", "RMH_DMG_SCENE_CHANGE", RUMBLE_HIT_NONE,
          "transition: tracked, never a cue"),
    A_HIT(0x29, "State_DamageLayerChange", "RMH_DMG_LAYER_CHANGE", RUMBLE_HIT_NONE,
          "transition: tracked, never a cue"),
    A_EVT(0x2D, "State_SwordCompete", "RMH_ACT_SWORD_COMPETE", RUMBLE_CUE_GUARD, 0.90f, "sword clash"),
    A_EVT(0x2E, "State_SwordRolling", "RMH_ACT_SWORD_ROLLING", RUMBLE_CUE_SPIN_ATTACK, 0.85f,
          "spin attack; SE_PL_Sword_SWING_360 refreshes the same cue at 1.00"),
    A_EVT(0x2F, "State_SwordSpecialRolling", "RMH_ACT_SWORD_SPECIAL_ROLLING", RUMBLE_CUE_SPIN_ATTACK, 1.00f,
          "special spin attack"),
    A_EVT(0x34, "State_FireShot", "RMH_ACT_FIRE_SHOT", RUMBLE_CUE_SHOT_KICK, 0.90f, "Fire Rod shot"),
    A_EVT(0x3B, "State_TornadeAttack", "RMH_ACT_TORNADE_ATTACK", RUMBLE_CUE_IMPACT_HEAVY, 0.65f, "Tornado Rod"),
    A_EVT(0x3E, "State_TornadeLanding", "RMH_ACT_TORNADE_LANDING", RUMBLE_CUE_IMPACT_HEAVY, 0.65f,
          "Tornado Rod landing"),
    A_EVT(0x46, "State_DashBreak", "RMH_ACT_DASH_BREAK", RUMBLE_CUE_IMPACT_HEAVY, 0.95f, "dash smashes an obstacle"),
    A_EVT(0x47, "State_DashBreakUp", "RMH_ACT_DASH_BREAK_UP", RUMBLE_CUE_IMPACT_HEAVY, 0.95f, ""),
    A_EVT(0x4E, "State_HookShotHooked", "RMH_ACT_HOOKSHOT_HOOKED", RUMBLE_CUE_CLANK, 0.85f,
          "hookshot latches onto a target (the shot itself is SE_PL_HookShot_SHOT)"),
    A_EVT(0x54, "State_SandRodShot", "RMH_ACT_SAND_ROD_SHOT", RUMBLE_CUE_SHOT_KICK, 0.90f, "Sand Rod shot"),
    A_EVT(0x57, "State_IceRodShot", "RMH_ACT_ICE_ROD_SHOT", RUMBLE_CUE_SHOT_KICK, 0.90f, "Ice Rod shot"),
    A_EVT(0x61, "State_UraOmoteIn", "RMH_ACT_URAOMOTE_IN", RUMBLE_CUE_PORTAL_SWELL, 0.90f, "Lorule fissure: in"),
    A_EVT(0x62, "State_UraOmoteOut", "RMH_ACT_URAOMOTE_OUT", RUMBLE_CUE_PORTAL_SWELL, 0.90f, "Lorule fissure: out"),
    A_EVT(0x67, "State_PreWallIn", "RMH_ACT_PREWALL_IN", RUMBLE_CUE_MERGE_TICK, 0.75f, "wall merge: enter"),
    A_EVT(0x68, "State_PreWallOut", "RMH_ACT_PREWALL_OUT", RUMBLE_CUE_MERGE_TICK, 0.75f, "wall merge: exit"),
    A_EVT(0x69, "State_PreWallOutForce", "RMH_ACT_PREWALL_OUT_FORCE", RUMBLE_CUE_MERGE_TICK, 1.00f,
          "wall merge: forced out"),
    A_HIT(0x6A, "State_PreWallOutForceDamege", "RMH_PREWALL_OUT_FORCE_DAMAGE", RUMBLE_HIT_LIGHT,
          "wall-merge forced out with damage ('Damege' is the game's spelling)"),
    A_EVT(0x71, "State_GrabHeavyUp", "RMH_ACT_GRAB_HEAVY_UP", RUMBLE_CUE_IMPACT_HEAVY, 0.75f, "lifting a heavy object"),
    A_EVT(0x78, "State_OpenDoorSuccess", "RMH_ACT_OPEN_DOOR_SUCCESS", RUMBLE_CUE_HEAVY_DOOR, 0.75f, "door opens"),
    A_EVT(0x79, "State_OpenDoorFailure", "RMH_ACT_OPEN_DOOR_FAILURE", RUMBLE_CUE_CLANK, 0.85f, "locked door"),
    A_EVT(0x7C, "State_GetDemoAnm", "RMH_ACT_GET_DEMO_ANM", RUMBLE_CUE_CHEST_OPEN, 1.00f,
          "item-get flourish; the row mutes the Low-HP heartbeat while it is held"),
    A_EVT(0x83, "State_WarpHoleOut", "RMH_ACT_WARP_START", RUMBLE_CUE_PORTAL_SWELL, 0.90f, "warp (rows 0x83..0x88)"),
    A_EVT(0x84, "State_WarpHoleIn", "RMH_ACT_WARP_START + 1", RUMBLE_CUE_PORTAL_SWELL, 0.90f, ""),
    A_EVT(0x85, "State_WarpFloorOut", "RMH_ACT_WARP_START + 2", RUMBLE_CUE_PORTAL_SWELL, 0.90f, ""),
    A_EVT(0x86, "State_WarpFloorIn", "RMH_ACT_WARP_START + 3", RUMBLE_CUE_PORTAL_SWELL, 0.90f, ""),
    A_EVT(0x87, "State_WarpSagesOut", "RMH_ACT_WARP_START + 4", RUMBLE_CUE_PORTAL_SWELL, 0.90f, ""),
    A_EVT(0x88, "State_WarpSagesIn", "RMH_ACT_WARP_END", RUMBLE_CUE_PORTAL_SWELL, 0.90f, ""),
    A_DIE(0x98, "State_DieBefore", "RMH_DIE_BEFORE", "KO fade (once per death)"),
    A_DIE(0x99, "State_DieAnm", "RMH_DIE_ANM", "KO fade (once per death)"),
    A_HIT(0x9A, "State_Resurge", "RMH_RESURGE", RUMBLE_HIT_NONE,
          "revival (fairy): keeps the KO latch; it clears on the next non-death action entered with HP above 0, or when "
          "the HP rises above 0"),
    A_DIE(0x9B, "State_DieRental", "RMH_DIE_RENTAL", "KO fade (once per death)"),
    A_EVT(0xAC, "State_BowLightShot", "RMH_ACT_BOW_LIGHT_SHOT", RUMBLE_CUE_SHOT_KICK, 1.00f, "Bow of Light shot"),
};
#undef A_HIT
#undef A_DIE
#undef A_EVT
#define CAL_ACTION_N ((int)(sizeof CAL_ACTIONS / sizeof *CAL_ACTIONS))
#define CAL_ACTION_EVENT_N 29          /* action-edge rows: 24 P1 + 5 P2 (0x34, 0x4E, 0x54, 0x57, 0xAC) */

static const CalAction *cal_action_find(int id) {
    for (int i = 0; i < CAL_ACTION_N; i++)
        if (CAL_ACTIONS[i].id == id) return &CAL_ACTIONS[i];
    return NULL;
}
static const char *cal_action_group(const CalAction *a) {
    if (a->death) return "Death";
    if (a->ev_cue >= 0) return "Action Event";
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
/* rumble_hooks.c's in_dmg test: a polled quake impulse is suppressed, and the Low-HP heartbeat muted,
 * while Link is in these rows */
static int cal_action_in_damage(int a) { return (a >= 0x0B && a <= 0x29) || a == 0x6A; }

/* the hit kind one frame resolves to, from a calm baseline: ak = the damage action entered
 * (RUMBLE_HIT_NONE = none), hk = the kind of the HP drop seen in the same frame. Mirrors
 * rumble_hooks_observe(): an Element action keeps a Light-sized drop (only a Heavy drop outranks it);
 * everything else takes the larger kind, so a Guard that still costs HP plays the drop's kind. */
static int cal_resolve_kind(int ak, int hk) {
    if (ak == RUMBLE_HIT_ELEMENT) return hk == RUMBLE_HIT_HEAVY ? RUMBLE_HIT_HEAVY : RUMBLE_HIT_ELEMENT;
    return hk > ak ? hk : ak;
}

/* action rows that mute the opt-in Low-HP heartbeat without being damage or death rows:
 * rumble_hooks.c's static rmh_action_mutes_low_hp() (its enum values are not #defines, so the ids are
 * written out; the self-test holds every action row through the real observer and compares) */
typedef struct {
    int from, to;
    const char *ident, *what;
} CalLowHpMute;
static const CalLowHpMute CAL_LOW_HP_MUTES[] = {
    {0x58, 0x60, "RMH_ACT_STAGE_TRANS_START..RMH_ACT_STAGE_TRANS_END",
     "stage transition (State_StageIn .. State_StageOut .. State_ZeldaScroll, State_LayerScroll)"},
    {0x7C, 0x7C, "RMH_ACT_GET_DEMO_ANM", "item-get demo (State_GetDemoAnm)"},
    {0x91, 0x97, "RMH_ACT_TALK_START..RMH_ACT_FLOW_RAIL_MOVE",
     "dialogue / cutscene (State_Talk, Read, Look, Check, Touch, AnmFromFlow, FlowRailMove)"},
};
#define CAL_LOW_HP_MUTE_N ((int)(sizeof CAL_LOW_HP_MUTES / sizeof *CAL_LOW_HP_MUTES))
static const CalLowHpMute *cal_action_mutes_low_hp(int a) {
    for (int i = 0; i < CAL_LOW_HP_MUTE_N; i++)
        if (a >= CAL_LOW_HP_MUTES[i].from && a <= CAL_LOW_HP_MUTES[i].to) return &CAL_LOW_HP_MUTES[i];
    return NULL;
}
/* the Low-HP threshold for a max HP, in quarter hearts: the largest HP rumble_hooks_is_low_hp() calls
 * low (asked from the real function, so the table of func_001DE420 is not copied here) */
static int cal_low_hp_threshold(int max_hp) {
    int t = 0;
    for (int hp = 1; hp <= CAL_HP_MAX_MAX; hp++)
        if (rumble_hooks_is_low_hp(hp, max_hp)) t = hp;
    return t;
}

/* effect-sound labels for the observer tester: one per prefix rumble_hooks_sfx_match() names, plus
 * denied examples. The self-test checks each against the live classifier, and that every prefix
 * literal build.sh extracts from rumble_hooks.c (CAL_GEN_SFX_PREFIXES) is covered here. */
typedef struct {
    const char *label;
    int allow;                         /* 1 = fires a cue, 0 = ignored */
    const char *note;
} CalSfxSample;
static const CalSfxSample CAL_SFX[] = {
    {"SE_EN_BOSS_LAST_DAMAGE", 1, "boss finishing blow"},
    {"SE_EN_BOSS_DIE_EXPLODE", 1, "boss explodes"},
    {"SE_EN_BOSS_DIE_FX_LAST", 1, "last boss death effect"},
    {"SE_BombL_EXPLOSION", 1, "large bomb"},
    {"SE_BombS_EXPLOSION", 1, "bomb"},
    {"SE_BombIce_EXPLOSION", 1, "ice bomb"},
    {"SE_RockL_BREAK", 1, "giant boulder shatters (MassRockL / ObjRockL)"},
    {"SE_EN_BOSS_DIE_FX", 1, "boss death effect"},
    {"SE_PL_Hammer_HIT_GROUND", 1, "hammer hits the ground"},
    {"SE_PL_HIT_WALL", 1, "Link hits a wall"},
    {"SE_KnuckleMaster_HIT_WALL", 1, "Knucklemaster hits a wall"},
    {"SE_DegTail_LAND", 1, "EnemyDegTail lands"},
    {"SE_PL_Sword_SWING_360", 1, "spin attack swing"},
    {"SE_PL_Sword_POWER_CHARGE_FIN", 1, "spin charge complete"},
    {"SE_PL_Sword_HIT_EN_BOUNCE", 1, "sword bounces off an enemy"},
    {"SE_PL_Sword_HIT_SWORD", 1, "sword hits a sword"},
    {"SE_EN_REFLECT_", 1, "prefix: enemy reflects an attack"},
    {"SE_WallBreak_REFLECT_SWORD", 1, "sword bounces off a breakable wall"},
    {"SE_HookShot_REFLECT", 1, "hookshot bounces off"},
    {"SE_PL_Shield_GARD", 1, "shield guard"},
    {"SE_EN_DAMAGE", 1, "enemy takes damage"},
    {"SE_TreasureBoxL_OPEN", 1, "big chest"},
    {"SE_TreasureBox_OPEN", 1, "treasure chest"},
    {"SE_DoorBoss_OPEN", 1, "boss door"},
    {"SE_DoorBossGanon_OPEN", 1, "final boss door"},
    {"SE_PL_WALL_OUT_FORCE", 1, "wall merge: forced out"},
    {"SE_PL_WALL_IN", 1, "wall merge: enter"},
    {"SE_PL_WALL_OUT", 1, "wall merge: exit"},
    {"SE_S_URAOMOTE_START", 1, "Lorule fissure"},
    {"SE_Rock_BREAK", 1, "rock breaks"},
    {"SE_GoroIwa_", 1, "prefix: rolling boulder"},
    {"SE_IceBlock_BREAK", 1, "ice block breaks"},
    {"SE_PushPullStatue_LAND", 1, "statue lands"},
    {"SE_HammerStop_DOWN", 1, "hammer peg driven down"},
    {"SE_PL_HookShot_SHOT", 1, "hookshot fired"},
    {"SE_PL_Arrow_SHOT", 1, "bow fired"},
    {"SE_PL_Boomerang_SHOT", 1, "boomerang thrown"},
    {"SE_PL_RS_SWING_", 1, "prefix: RS swing"},
    {"SE_PL_TornadeRod_BLOWUP", 1, "Tornado Rod"},
    {"SE_ENV_", 0, "prefix: ambience"},
    {"SE_PV_", 0, "prefix: player voice"},
    {"SE_EN_V_SAMPLE", 0, "made-up label: any label containing _V_ (voices) is ignored"},
    {"SE_PL_FS_SAMPLE", 0, "made-up label: any label containing _FS_ (footsteps) is ignored"},
    {"SE_PL_DASH_FOOTSTEPS", 0, "footsteps"},
    {"SE_S_HART_WARNING", 0, "low-health beep"},
    {"SE_S_MAGIC_WARNING", 0, "low-energy beep"},
    {"SE_PL_DASH", 0, "dash loop"},
    {"SE_PL_JUMP", 0, "jump"},
    {"SE_PL_SWIM_WAVE", 0, "swimming"},
    {"SE_PL_SLIDE", 0, "sliding"},
    {"SE_BombL_FUSE", 0, "fuse loop"},
    {"SE_SwordBeam_MOVE", 0, "sword beam loop"},
    {"SE_DegTail_MOVE", 0, "boss movement loop"},
    {"SE_Togegoma_Rotate", 0, "boss spin loop"},
    {"SE_BlackShueyes_MOVE", 0, "boss movement loop"},
    {"SE_Gigabari_ELEC", 0, "electric loop"},
    {"SE_GuruGuruBar_BURNING", 0, "fire bar loop"},
    {"SE_EN_DAMAGE_VOICE", 0, "enemy voice (blocked before SE_EN_DAMAGE)"},
    {"SE_PL_Sword_SWING", 0, "plain sword swing: no rule, default deny"},
    {"SE_S_DECIDE", 0, "menu sound: no rule, default deny"},
    {"SE_PL_LANDING", 0, "landing: no rule, default deny"},
};
#define CAL_SFX_N ((int)(sizeof CAL_SFX / sizeof *CAL_SFX))

/* camera quake presets (func_004ED46C(CameraMgr, preset) call sites, per the Wave 3C trigger audit).
 * rumble_hooks.c documents only the range: "EU ROM presets 0..8 = 0.10..0.90" against
 * RMH_QUAKE_AMP_REF. The per-preset amplitude and frame count are ROM data that is not in the
 * tree, so the simulator's values (default: linear across that range, 12 frames = 200 ms) are
 * ASSUMPTIONS the UI lets you change. The length matters: a preset whose level stays >= 0.3 for
 * RMH_QUAKE_TREMOR_HOLD_MS (250 ms) would also start the QUAKE_TREMOR loop. */
#define CAL_QUAKE_PRESETS 9
#define CAL_QUAKE_DEF_FRAMES 12
#define CAL_GAME_FRAME_MS (1000.0 / 60.0)  /* assumed game frame for the slot countdown */
static const char *const CAL_QUAKE_SITES[CAL_QUAKE_PRESETS] = {
    "after SE_Rock_BREAK (func_00284D7C)",
    "owner unidentified (func_00208EB4, func_0020A0F0, func_0020AB50, func_0020C704, func_00269F0C, func_0026A4D8)",
    "owner unidentified (func_002092E0, func_00229BE0, func_00266C68, func_0026A1F8)",
    "owner unidentified (func_003ADB10)",
    "player damage path (func_00363A0C): deduplicated against the hit cue",
    "'Thunder' (func_00317F4C)",
    "no call site found",
    "wall bonk (func_002D5D40), hammer ground hit (func_00346E10), Knucklemaster wall slam (func_00353DC4), "
    "hookshot hits a wall (func_003773F8)",
    "owner unidentified (func_0024E1F0)",
};

/* 1-click gameplay moments: what happens in the game, as the stimuli the observers see in ONE frame.
 * Cue, gain, trace text and output levels are computed live from the real classifiers. */
#define CAL_HP_REFILL (-1)
#define CAL_HP_KO (-2)
#define CAL_HP_LOW_DROP (-3)           /* script step: the HP drops to CAL_LOW_HP_QH (1 heart) in one hit */
#define CAL_HP_LOW_HOLD (-4)           /* moment: Link stands at CAL_LOW_HP_QH with no hit (the Low-HP heartbeat) */
typedef struct {
    const char *id, *group, *title, *note;
    int action;                        /* player action row entered, -1 = none */
    int hp;                            /* quarter hearts lost in the same frame, CAL_HP_KO = to zero,
                                        * CAL_HP_LOW_HOLD = no drop: the opt-in Low-HP heartbeat's stimulus */
    const char *sfx;                   /* effect-sound label started, NULL = none */
    int quake_p1;                      /* camera quake preset + 1, 0 = none */
    float qlevel;                      /* polled quake level held ... */
    int qhold_ms;                      /* ... for this long (0 = none) */
} CalMoment;
#define G_DMG "Damage Taken"
#define G_SWORD "Sword & Combat"
#define G_WORLD "Items & World"
#define G_BOSS "Bosses & Quakes"
static const CalMoment CAL_MOMENTS[] = {
    {"dmg_quarter", G_DMG, "Link takes a 1/4-heart chip hit (weak enemy, or mail-reduced damage)", "",
     0x0B, 1, NULL, 0, 0, 0},
    {"dmg_half", G_DMG, "Link takes a 1/2-heart hit", "", 0x0B, 2, NULL, 0, 0, 0},
    {"dmg_one", G_DMG, "Link takes a 1-heart hit", "", 0x0B, 4, NULL, 0, 0, 0},
    {"dmg_one_half", G_DMG, "Link takes a 1 1/2-heart hit (State_DamageNormalB)", "", 0x0C, 6, NULL, 0, 0, 0},
    {"dmg_heavy_two", G_DMG, "Link is knocked back hard and loses 2 hearts", "", 0x0D, 8, NULL, 0, 0, 0},
    {"dmg_heavy_four", G_DMG, "Link is sent flying and loses 4 hearts", "", 0x0F, 16, NULL, 0, 0, 0},
    {"dmg_pit", G_DMG, "Link falls into a pit",
     "no HP drop in this frame, so the fallback gain applies; a later HP drop fires its own feathered hit", 0x11, 0,
     NULL, 0, 0, 0},
    {"dmg_shock", G_DMG, "Link gets an electric shock and loses 1 heart",
     "stays HIT_ELEMENT with a Light-sized HP drop, feathered by the Element curve; a drop of 2 hearts or more makes it "
     "HIT_HEAVY",
     0x15, 4, NULL, 0, 0, 0},
    {"dmg_fire", G_DMG, "Link is set on fire",
     "no HP drop in this frame, so the 0.85 fallback gain applies; a Light-sized drop up to 200 ms later replays "
     "HIT_ELEMENT at the feathered gain",
     0x1F, 0, NULL, 0, 0, 0},
    {"dmg_guard", G_DMG, "The shield blocks a hit",
     "action and SFX both map to GUARD: the SFX refreshes the playing cue", 0x27, 0, "SE_PL_Shield_GARD", 0, 0, 0},
    {"dmg_wall_force", G_DMG, "Wall merge ends inside a wall: Link is forced out with damage", "", 0x6A, 2, NULL, 0, 0, 0},
    {"dmg_hp_only", G_DMG, "HP drops 2 hearts with no damage action (HP-only path)",
     "the HP probe alone decides: a drop of RMH_HEAVY_DROP quarter-hearts or more is a heavy hit", -1, 8, NULL, 0, 0, 0},
    {"dmg_ko", G_DMG, "Link loses his last heart (KO)",
     "fires once per KO: latched until the HP rises above 0, or a non-death, non-Resurge action is entered with HP left",
     0x98, CAL_HP_KO, NULL, 0, 0, 0},
    {"low_hp", G_DMG, "Link stands at 1 heart: Low-HP heartbeat (opt-in)",
     "silent unless the Low-HP heartbeat is switched on (Hook simulator panel; in the game: Esc > Controls > Low-HP rumble, "
     "layout.cfg rumble_low_hp). The HP is set through a re-baseline, as a loaded save would, so it is not a hit",
     -1, CAL_HP_LOW_HOLD, NULL, 0, 0, 0},

    {"sword_spin", G_SWORD, "Spin attack released", "", 0x2E, 0, "SE_PL_Sword_SWING_360", 0, 0, 0},
    {"sword_spin_special", G_SWORD, "Special spin attack (State_SwordSpecialRolling)", "", 0x2F, 0,
     "SE_PL_Sword_SWING_360", 0, 0, 0},
    {"sword_charge", G_SWORD, "Spin charge is ready: the sword glints", "", -1, 0, "SE_PL_Sword_POWER_CHARGE_FIN", 0, 0, 0},
    {"sword_hit", G_SWORD, "A sword hit lands on an enemy", "", -1, 0, "SE_EN_DAMAGE", 0, 0, 0},
    {"sword_bounce", G_SWORD, "The sword bounces off an armoured enemy", "", -1, 0, "SE_PL_Sword_HIT_EN_BOUNCE", 0, 0, 0},
    {"sword_clash", G_SWORD, "Sword clash with an enemy blade", "two cues (GUARD from the action, CLANK from the SFX): the transient bus plays the louder of the two per motor",
     0x2D, 0, "SE_PL_Sword_HIT_SWORD", 0, 0, 0},
    {"enemy_reflect", G_SWORD, "An enemy reflects the attack", "", -1, 0, "SE_EN_REFLECT_SWORD", 0, 0, 0},

    {"bomb", G_WORLD, "A bomb explodes", "no distance scaling: the sound observer has no position", -1, 0,
     "SE_BombS_EXPLOSION", 0, 0, 0},
    {"bomb_large", G_WORLD, "A large bomb explodes", "", -1, 0, "SE_BombL_EXPLOSION", 0, 0, 0},
    {"bow", G_WORLD, "Bow fired", "", -1, 0, "SE_PL_Arrow_SHOT", 0, 0, 0},
    {"bow_light", G_WORLD, "Bow of Light fired (State_BowLightShot)", "", 0xAC, 0, NULL, 0, 0, 0},
    {"hookshot", G_WORLD, "Hookshot fired", "", -1, 0, "SE_PL_HookShot_SHOT", 0, 0, 0},
    {"hookshot_latch", G_WORLD, "The hookshot latches onto a target (State_HookShotHooked)", "", 0x4E, 0, NULL, 0, 0, 0},
    {"boomerang", G_WORLD, "Boomerang thrown", "", -1, 0, "SE_PL_Boomerang_SHOT", 0, 0, 0},
    {"rod_swing", G_WORLD, "RS swing (SE_PL_RS_SWING_* prefix)", "", -1, 0, "SE_PL_RS_SWING_", 0, 0, 0},
    {"fire_rod", G_WORLD, "Fire Rod shot (State_FireShot)", "", 0x34, 0, NULL, 0, 0, 0},
    {"sand_rod", G_WORLD, "Sand Rod shot (State_SandRodShot)", "", 0x54, 0, NULL, 0, 0, 0},
    {"ice_rod", G_WORLD, "Ice Rod shot (State_IceRodShot)", "", 0x57, 0, NULL, 0, 0, 0},
    {"tornado_rod", G_WORLD, "Tornado Rod launches Link", "two cues: IMPACT_HEAVY from the action, SHOT_KICK from the SFX", 0x3B, 0,
     "SE_PL_TornadeRod_BLOWUP", 0, 0, 0},
    {"hammer_ground", G_WORLD, "Hammer hits the ground (camera quake preset 7)",
     "SFX and the polled camera quake both map to QUAKE_IMPULSE: one voice", -1, 0, "SE_PL_Hammer_HIT_GROUND", 8, 0, 0},
    {"hammer_big_land", G_WORLD, "Hammer jump: big landing", "", 0x06, 0, NULL, 0, 0, 0},
    {"dash_bonk", G_WORLD, "Link dashes into a wall (camera quake preset 7)",
     "action, SFX and camera quake all map to QUAKE_IMPULSE: one voice", 0x09, 0, "SE_PL_HIT_WALL", 8, 0, 0},
    {"dash_break", G_WORLD, "A dash smashes through an obstacle", "", 0x46, 0, NULL, 0, 0, 0},
    {"rock_break", G_WORLD, "A rock breaks (camera quake preset 0)", "", -1, 0, "SE_Rock_BREAK", 1, 0, 0},
    {"boulder_break", G_WORLD, "A huge boulder shatters (MassRockL / Titan's Mitt)", "", -1, 0, "SE_RockL_BREAK", 0, 0, 0},
    {"lift_heavy", G_WORLD, "Link lifts a heavy object", "", 0x71, 0, NULL, 0, 0, 0},
    {"statue_land", G_WORLD, "A pushed statue lands", "", -1, 0, "SE_PushPullStatue_LAND", 0, 0, 0},
    {"merge_in", G_WORLD, "Wall merge: Link enters the wall", "", 0x67, 0, "SE_PL_WALL_IN", 0, 0, 0},
    {"merge_out", G_WORLD, "Wall merge: Link leaves the wall", "", 0x68, 0, "SE_PL_WALL_OUT", 0, 0, 0},
    {"merge_force", G_WORLD, "Wall merge force-out", "", 0x69, 0, "SE_PL_WALL_OUT_FORCE", 0, 0, 0},
    {"chest", G_WORLD, "A treasure chest opens", "", -1, 0, "SE_TreasureBox_OPEN", 0, 0, 0},
    {"chest_big", G_WORLD, "A big chest opens", "", -1, 0, "SE_TreasureBoxL_OPEN", 0, 0, 0},
    {"item_get", G_WORLD, "Item get: Link holds the item up", "", 0x7C, 0, NULL, 0, 0, 0},
    {"door_open", G_WORLD, "Link opens a door", "", 0x78, 0, NULL, 0, 0, 0},
    {"door_locked", G_WORLD, "A locked door will not open", "", 0x79, 0, NULL, 0, 0, 0},
    {"boss_door", G_WORLD, "A boss door grinds open", "", -1, 0, "SE_DoorBoss_OPEN", 0, 0, 0},
    {"fissure", G_WORLD, "Link slips through a Lorule fissure", "", 0x61, 0, "SE_S_URAOMOTE_START", 0, 0, 0},
    {"warp", G_WORLD, "Warp (State_WarpHoleOut, rows 0x83..0x88)", "", 0x83, 0, NULL, 0, 0, 0},

    {"boss_final_hit", G_BOSS, "A boss takes its finishing blow", "", -1, 0, "SE_EN_BOSS_LAST_DAMAGE", 0, 0, 0},
    {"boss_die_fx", G_BOSS, "Boss death effect", "", -1, 0, "SE_EN_BOSS_DIE_FX", 0, 0, 0},
    {"boss_explode", G_BOSS, "A boss explodes", "", -1, 0, "SE_EN_BOSS_DIE_EXPLODE", 0, 0, 0},
    {"knuckle_wall", G_BOSS, "Knucklemaster slams into a wall (camera quake preset 7)", "", -1, 0,
     "SE_KnuckleMaster_HIT_WALL", 8, 0, 0},
    {"degtail_land", G_BOSS, "EnemyDegTail (Tower of Hera boss actor) lands", "", -1, 0, "SE_DegTail_LAND", 0, 0, 0},
    {"quake_thunder", G_BOSS, "Thunder strike (camera quake preset 5)", "polled camera quake only", -1, 0, NULL, 6, 0, 0},
    {"quake_hook_wall", G_BOSS, "Hookshot hits a wall (camera quake preset 7)", "polled camera quake only", -1, 0, NULL,
     8, 0, 0},
    {"quake_in_damage", G_BOSS, "Camera quake preset 4 on player damage (deduplicated)",
     "only the hit cue plays: the quake impulse is suppressed during a damage action and for 200 ms after a hit", 0x0D,
     4, NULL, 5, 0, 0},
    {"quake_held", G_BOSS, "Long earthquake: level 0.45 held for 5 s",
     "impulse, then a QUAKE_TREMOR loop after 250 ms that is cut off 4 s after it starts (the fixed cap)", -1, 0, NULL, 0,
     0.45f, 5000},
};
#undef G_DMG
#undef G_SWORD
#undef G_WORLD
#undef G_BOSS
#define CAL_MOMENT_N ((int)(sizeof CAL_MOMENTS / sizeof *CAL_MOMENTS))

/* multi-step hook scenarios (times relative to the scenario start, at most one step per observed
 * frame). A step can change the action, drop HP, start an effect sound, start a camera quake
 * preset and set the polled quake level, all in the same frame. */
typedef struct {
    float at;
    int action;                        /* -1 = unchanged */
    int hp;                            /* quarter hearts to drop; CAL_HP_REFILL / CAL_HP_KO / CAL_HP_LOW_DROP; 0 = none */
    const char *sfx;                   /* rumble_hooks_sfx_name() label, NULL = none */
    int quake_p1;                      /* camera quake preset + 1, 0 = none */
    float qlevel1;                     /* 1 + polled quake level to set, 0 = unchanged */
} SimStep;
#define SA(at, action) {(at), (action), 0, NULL, 0, 0.0f}
#define SX(at, action, hp, sfx, quake_p1, qlevel1) {(at), (action), (hp), (sfx), (quake_p1), (qlevel1)}
#define CAL_MAX_STEPS 16
typedef struct {
    const char *id, *label, *expect;
    int grace_test, n;
    SimStep steps[CAL_MAX_STEPS];
} Scenario;
static const Scenario SCENARIOS[] = {
    {"upgrade_light_to_heavy", "Light -> Heavy upgrade",
     "hits_light +1, then hits_heavy +1 at +100 ms: a stronger hit inside the 200 ms merge window upgrades",
     0, 4, {SA(0, CAL_NEUTRAL_ACTION), SA(1, 0x0B), SA(100, 0x0D), SA(600, CAL_NEUTRAL_ACTION)}},
    {"merge_200ms", "200 ms cooldown / merge filter",
     "hits_heavy +1; the light hit at +120 ms is merged (weaker, inside RMH_MERGE_MS); the one at +500 ms fires: hits_light +1",
     0, 7, {SA(0, CAL_NEUTRAL_ACTION), SA(1, 0x0D), SA(60, CAL_NEUTRAL_ACTION), SA(120, 0x0B),
            SA(300, CAL_NEUTRAL_ACTION), SA(500, 0x0B), SA(800, CAL_NEUTRAL_ACTION)}},
    {"death_flow", "Hit -> KO -> Resurge",
     "hits_light +1, deaths +1 (DieBefore); DieAnm and Resurge do not re-fire; neutral clears the latch",
     0, 6, {SA(0, CAL_NEUTRAL_ACTION), SA(1, 0x0B), SA(400, 0x98), SA(600, 0x99), SA(1800, 0x9A),
            SA(2600, CAL_NEUTRAL_ACTION)}},
    {"shield_double_tap", "Shield double tap",
     "guards +2: blocks at 0 and +450 ms fire; the one at +180 ms is merged (inside RMH_MERGE_MS)",
     0, 7, {SA(0, CAL_NEUTRAL_ACTION), SA(1, 0x27), SA(150, CAL_NEUTRAL_ACTION), SA(180, 0x27),
            SA(330, CAL_NEUTRAL_ACTION), SA(450, 0x27), SA(600, CAL_NEUTRAL_ACTION)}},
    {"grace_window", "500 ms grace window test",
     "rumble_hooks_reset() first: the light hit at +100 ms only re-baselines (grace); the one at +700 ms fires: hits_light +1",
     1, 5, {SA(0, CAL_NEUTRAL_ACTION), SA(100, 0x0B), SA(300, CAL_NEUTRAL_ACTION), SA(700, 0x0B),
            SA(900, CAL_NEUTRAL_ACTION)}},
    {"feather_action_then_hp", "Feathering: HP drop lands after the action",
     "hits_light +1 at the fallback gain 0.75 (no HP drop in the action's frame); the 1/4-heart drop 100 ms later is "
     "the same hit (inside RMH_MERGE_MS): it replays HIT_LIGHT at the feathered 0.40 without counting a second hit",
     0, 4, {SA(0, CAL_NEUTRAL_ACTION), SA(1, 0x0B), SX(100, -1, 1, NULL, 0, 0.0f), SA(500, CAL_NEUTRAL_ACTION)}},
    {"spin_action_and_sfx", "Spin attack: action edge + SFX",
     "action_events +1 (0x2E -> SPIN_ATTACK x 0.85) and sfx_cues +1 (SE_PL_Sword_SWING_360 x 1.00) in one frame: one "
     "voice, the SFX refreshes it inside the 180 ms category cooldown at the larger gain",
     0, 3, {SA(0, CAL_NEUTRAL_ACTION), SX(1, 0x2E, 0, "SE_PL_Sword_SWING_360", 0, 0.0f), SA(500, CAL_NEUTRAL_ACTION)}},
    {"hammer_sfx_and_quake", "Hammer: SFX + camera quake",
     "quake_impulses +1 (camera quake preset 7, polled) and sfx_cues +1 (SE_PL_Hammer_HIT_GROUND x 0.85): one "
     "QUAKE_IMPULSE voice (category QUAKE cooldown 150 ms)",
     0, 2, {SA(0, CAL_NEUTRAL_ACTION), SX(1, -1, 0, "SE_PL_Hammer_HIT_GROUND", 8, 0.0f)}},
    {"damage_blocks_quake", "Damage suppresses camera quake preset 4",
     "hits_heavy +1 only: the quake the game starts on player damage adds no impulse during a damage action or "
     "within RMH_MERGE_MS of a hit",
     0, 3, {SA(0, CAL_NEUTRAL_ACTION), SX(1, 0x0D, 4, NULL, 5, 0.0f), SA(500, CAL_NEUTRAL_ACTION)}},
    {"tremor_cap_4s", "Polled tremor: 4 s cap",
     "quake_impulses +1, quake_tremors +1 after 250 ms; the level is held 5.3 s but the tremor stops 4.0 s after it "
     "started and does not restart until the level drops below 0.15",
     0, 3, {SA(0, CAL_NEUTRAL_ACTION), SX(1, -1, 0, NULL, 0, 1.45f), SX(5300, -1, 0, NULL, 0, 1.0f)}},
    {"element_same_frame", "Element hit + HP drop in one frame",
     "hits_element +1 only: a shock (0x15) whose 1-heart HP drop lands in the same frame stays HIT_ELEMENT, feathered "
     "to 0.74 by the Element curve; it is not turned into a Light hit",
     0, 3, {SA(0, CAL_NEUTRAL_ACTION), SX(1, 0x15, 4, NULL, 0, 0.0f), SA(500, CAL_NEUTRAL_ACTION)}},
    {"element_then_hp", "Element hit, HP drop 100 ms later",
     "hits_element +1 at the fallback gain 0.85; the 1-heart drop 100 ms later is the same hit (inside RMH_MERGE_MS): "
     "it replays HIT_ELEMENT at the feathered 0.74 and counts neither a second Element hit nor a Light hit",
     0, 4, {SA(0, CAL_NEUTRAL_ACTION), SA(1, 0x15), SX(100, -1, 4, NULL, 0, 0.0f), SA(500, CAL_NEUTRAL_ACTION)}},
    {"ko_hp_only_twice", "HP-only KO, revive, HP-only KO",
     "deaths +2: the HP reaching 0 with no death action fires DEATH; the refill at +600 ms releases the KO latch "
     "(the HP rises above 0), so the second HP-only KO at +1200 ms fires again",
     0, 4, {SX(0, CAL_NEUTRAL_ACTION, CAL_HP_REFILL, NULL, 0, 0.0f), SX(100, -1, CAL_HP_KO, NULL, 0, 0.0f),
            SX(600, -1, CAL_HP_REFILL, NULL, 0, 0.0f), SX(1200, -1, CAL_HP_KO, NULL, 0, 0.0f)}},
    {"low_hp_heartbeat", "Low-HP heartbeat (opt-in)",
     "needs the Low-HP heartbeat ON (Player HP panel); OFF, only the hit, the item-get cue and the KO fire. hits_heavy "
     "+1 (the drop to 1 heart), then RMH_LOW_HP_POST_HIT_MS of quiet; low_hp_pulses +3 at about +1.6 / +2.9 / +4.2 s; "
     "the item-get demo (0x7C, action_events +1) at +4.6 s mutes it; +1 pulse when it ends at +6.4 s; the KO at +7.1 s "
     "(deaths +1) stops it",
     0, 5, {SX(0, CAL_NEUTRAL_ACTION, CAL_HP_REFILL, NULL, 0, 0.0f), SX(100, -1, CAL_HP_LOW_DROP, NULL, 0, 0.0f),
            SA(4600, 0x7C), SA(6400, CAL_NEUTRAL_ACTION), SX(7100, -1, CAL_HP_KO, NULL, 0, 0.0f)}},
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
    int script_i, script_quiet;
    double script_t0;
    double quake_release_at;
    RumbleHooksStats last_stats;

    RumbleHooksSample observed;        /* what rumble_hooks_read_game() read back from the guest image */
    int hp_max;                        /* quarter hearts written to the actor's max-HP byte */
    /* the observer's clock as this tool has stepped it, and when the last hit / Low-HP pulse was counted:
     * estimates of rumble_hooks.c's file-static now_ms / last_hit_ms / last_low_hp_ms, for the status line */
    double hooks_ms, hit_at_ms, low_hp_at_ms;
    int last_obs_hp, ko_est;           /* ... and of its KO latch (rmh.dead), stepped by the same rules */
    int rej_cue;                      /* last rejected play: repeats of it are logged once a second */
    const char *rej_why;
    double rej_ms;
    CalQuakeSlot qslot;                /* camera quake preset running in image slot 0 */
    int qslot_preset, qslot_fresh;
    double qframe_acc;
    float q_amp[CAL_QUAKE_PRESETS];    /* assumed preset amplitudes / frame counts (see CAL_QUAKE_SITES) */
    int q_frames[CAL_QUAKE_PRESETS];
    Scenario custom_sc;                /* damage / staircase / moment script built per request */
    char custom_id[48], custom_expect[280];
    uint32_t cue_count[RUMBLE_CUE_COUNT];   /* plays accepted per cue (new, merged or preempting) */
    int last_hook_cue;
    float last_hook_gain;
    struct {                           /* cues rumble_hooks.c asked for since the capture was cleared */
        int cue, outcome;
        float gain;
    } cap[CAL_CAP_MAX];
    int cap_n;
    struct {                           /* the last cue any source asked for: the signal-chain readout */
        int valid, cue, edited, outcome;
        uint64_t seq;
        char src[8];
        RumblePreset p;
        float gain, master, sustain;
    } last_play;
    uint32_t tuning_rev;               /* bumped when strength, curve, presets or quake assumptions change */
    int hooks_env_off;                 /* ALBW_RUMBLE_HOOKS=0: the observers are dormant */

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
       .quake_release_at = -1.0, .sample = {1, CAL_NEUTRAL_ACTION, CAL_HP_INIT, 0.0f, CAL_HP_INIT}, .last_obs_action = -1,
       .observed = {0, -1, -1, -1.0f, -1}, .hp_max = CAL_HP_INIT, .hit_at_ms = -1e9, .low_hp_at_ms = -1e9,
       .rej_cue = -2, .last_hook_cue = -1};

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

static uint32_t cal_play_audited(const RumblePreset *p, float gain, int cue, const char *src, int edited) {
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
        /* the Low-HP heartbeat retries a refused pulse every frame (e.g. at strength Off): one log line a second */
        if (strcmp(src, "hook") || g.rej_cue != cue || g.rej_why != why || g.sim_ms - g.rej_ms >= 1000.0 ||
            g.sim_ms < g.rej_ms) {
            cal_ev("reject", "%s %s (%s) gain %.2f rejected: %s", src, name, set, (double)gain, why);
            g.rej_cue = cue;
            g.rej_why = why;
            g.rej_ms = g.sim_ms;
        }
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

/* cal_play_audited() plus the bookkeeping the UI's signal-chain readout and the self-test use */
static uint32_t cal_play(const RumblePreset *p, float gain, int cue, const char *src, int edited) {
    float master = rumble_get_master(), sustain = rumble_get_sustain();
    uint32_t h = cal_play_audited(p, gain, cue, src, edited);
    g.last_play.valid = p != NULL;
    if (p) g.last_play.p = *p;
    g.last_play.cue = cue;
    g.last_play.edited = edited;
    g.last_play.outcome = g.last_outcome;
    g.last_play.seq++;
    snprintf(g.last_play.src, sizeof g.last_play.src, "%s", src);
    g.last_play.gain = gain;
    g.last_play.master = master;
    g.last_play.sustain = sustain;
    if (h && cue >= 0 && cue < RUMBLE_CUE_COUNT) g.cue_count[cue]++;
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
    g.last_hook_cue = (int)c;
    g.last_hook_gain = gain;
    if (!p) {
        g.last_outcome = CAL_OUT_REJECT;
        snprintf(g.last_reason, sizeof g.last_reason, "cue %d out of range", (int)c);
        cal_ev("reject", "hook cue %d out of range", (int)c);
        return 0;
    }
    uint32_t h = cal_play(p, gain, (int)c, "hook", g.hooks_use_edited);
    if (h) g.hook_handle[c] = h;
    if (g.cap_n < CAL_CAP_MAX) {
        g.cap[g.cap_n].cue = (int)c;
        g.cap[g.cap_n].gain = gain;
        g.cap[g.cap_n++].outcome = g.last_outcome;
    }
    return h;
}

/* ================================================================== signal chain
 * The peak level one cue reaches, stage by stage, written the way rumble_play() / rumble_tick()
 * compute it:
 *   mix    = clamp01(preset x event_gain [x sustain, SUSTAIN / AMBIENT bus only] x ALBW master)
 *   report = mix <= 0.01 ? 0 : 65535 x (floor + (1 - floor) x mix^gamma)
 *   kick   = a transient starting a resting motor at a target < RMB_KICK_MAX_TARGET: 100 % for
 *            RMB_KICK_LO_MS / RMB_KICK_HI_MS first. A motor whose envelope is RAMP_UP is never
 *            kick-started (a swell must not open with a 100 % spike): kick_*_ramp marks a motor whose
 *            kick is withheld for that reason. Every armed kick lands (kick_*_lands == armed).
 * ALBW Rumble Strength (master) and Sustain therefore act BEFORE the ERM curve. The self-test
 * plays all 20 presets at every strength level and compares this prediction with the mixer. */
typedef struct {
    float preset_lo, preset_hi;        /* authored amplitude per motor (0 when that motor's duration is 0) */
    float event_gain;                  /* gameplay gain passed to rumble_play(), clamped to 1 */
    float master;                      /* ALBW Rumble Strength, 0..1 */
    float sustain;                     /* sustain slider setting */
    int sustain_applies, plays;
    float mix_lo, mix_hi;              /* RumbleDebug.mix_*: after the user gains, before the curve */
    uint16_t curve_lo, curve_hi;       /* report after the ERM curve */
    float kick_lo_ms, kick_hi_ms;      /* kick-start timer armed by rumble_play() */
    int kick_lo_lands, kick_hi_lands;  /* ... and whether its 100 % reaches the motor: always, when armed */
    int kick_lo_ramp, kick_hi_ramp;    /* the target qualifies, but the motor's RAMP_UP envelope withholds the kick */
} CalChain;

static float cal_clamp01f(float x) { return !(x > 0.0f) ? 0.0f : x > 1.0f ? 1.0f : x; }
static float cal_union(float a, float b) { return 1.0f - (1.0f - a) * (1.0f - b); }

static CalChain cal_chain(const RumblePreset *p, float gain, float master) {
    CalChain c;
    memset(&c, 0, sizeof c);
    c.master = cal_clamp01f(master);
    c.sustain = rumble_get_sustain();
    c.event_gain = gain > 1.0f ? 1.0f : gain > 0.0f ? gain : 0.0f;
    if (!p) return c;
    c.preset_lo = p->dur_lo_ms > 0.0f && p->low > 0.0f ? p->low : 0.0f;
    c.preset_hi = p->dur_hi_ms > 0.0f && p->high > 0.0f ? p->high : 0.0f;
    c.sustain_applies = p->bus != RUMBLE_BUS_TRANSIENT;
    c.plays = c.master > 0.0f && gain > RMB_MIN_GAIN;
    if (!c.plays) return c;
    float lo = c.preset_lo * c.event_gain, hi = c.preset_hi * c.event_gain;
    if (c.sustain_applies) {            /* duck and resume fade are 1 for a cue playing alone */
        lo = cal_union(0.0f, cal_union(lo * c.sustain, 0.0f));
        hi = cal_union(0.0f, cal_union(hi * c.sustain, 0.0f));
    } else {
        lo = cal_union(lo, cal_union(0.0f, 0.0f));
        hi = cal_union(hi, cal_union(0.0f, 0.0f));
    }
    c.mix_lo = cal_clamp01f(lo * c.master);
    c.mix_hi = cal_clamp01f(hi * c.master);
    c.curve_lo = rumble_motor_curve(c.mix_lo, g.floor_lo, g.gamma);
    c.curve_hi = rumble_motor_curve(c.mix_hi, g.floor_hi, g.gamma);
    if (p->bus == RUMBLE_BUS_TRANSIENT && !p->loop) {
        float tlo = p->dur_lo_ms > 0 ? p->low * c.event_gain * c.master : 0.0f;
        float thi = p->dur_hi_ms > 0 ? p->high * c.event_gain * c.master : 0.0f;
        int want_lo = tlo > 0.01f && tlo < RMB_KICK_MAX_TARGET, want_hi = thi > 0.01f && thi < RMB_KICK_MAX_TARGET;
        c.kick_lo_ramp = want_lo && p->env_lo == RUMBLE_ENV_RAMP_UP;
        c.kick_hi_ramp = want_hi && p->env_hi == RUMBLE_ENV_RAMP_UP;
        if (want_lo && !c.kick_lo_ramp) c.kick_lo_ms = RMB_KICK_LO_MS;
        if (want_hi && !c.kick_hi_ramp) c.kick_hi_ms = RMB_KICK_HI_MS;
        c.kick_lo_lands = c.kick_lo_ms > 0.0f;
        c.kick_hi_lands = c.kick_hi_ms > 0.0f;
    }
    return c;
}

/* numbers rounded to 1e-6, so a float such as 0.4f prints as 0.4 */
static void kv_r(JW *w, const char *k, double v) { kv_num(w, k, floor(v * 1e6 + 0.5) / 1e6); }

static void json_chain(JW *w, const CalChain *c) {
    jw_obj(w);
    kv_bool(w, "plays", c->plays);
    kv_r(w, "preset_lo", c->preset_lo);
    kv_r(w, "preset_hi", c->preset_hi);
    kv_r(w, "event_gain", c->event_gain);
    kv_r(w, "albw_master", c->master);
    kv_r(w, "sustain", c->sustain);
    kv_bool(w, "sustain_applies", c->sustain_applies);
    kv_r(w, "mix_lo", c->mix_lo);
    kv_r(w, "mix_hi", c->mix_hi);
    kv_int(w, "curve_lo", c->curve_lo);
    kv_int(w, "curve_hi", c->curve_hi);
    kv_num(w, "curve_lo_pct", floor(c->curve_lo / 65535.0 * 1000.0 + 0.5) / 10.0);
    kv_num(w, "curve_hi_pct", floor(c->curve_hi / 65535.0 * 1000.0 + 0.5) / 10.0);
    kv_r(w, "kick_lo_ms", c->kick_lo_ms);
    kv_r(w, "kick_hi_ms", c->kick_hi_ms);
    kv_r(w, "kick_ms", c->kick_lo_ms > c->kick_hi_ms ? c->kick_lo_ms : c->kick_hi_ms);
    kv_bool(w, "kick_lo_lands", c->kick_lo_lands);
    kv_bool(w, "kick_hi_lands", c->kick_hi_lands);
    kv_bool(w, "kick_lo_ramp", c->kick_lo_ramp);
    kv_bool(w, "kick_hi_ramp", c->kick_hi_ramp);
    jw_end(w);
}

/* one strength tier of a chain, compact */
static void json_tier(JW *w, int level, const CalChain *c) {
    jw_obj(w);
    kv_int(w, "level", level);
    kv_str(w, "name", LEVEL_TITLES[level]);
    kv_int(w, "percent", (int)lrintf(rumble_level_gain(level) * 100.0f));
    kv_bool(w, "plays", c->plays);
    kv_r(w, "mix_lo", c->mix_lo);
    kv_r(w, "mix_hi", c->mix_hi);
    kv_num(w, "curve_lo_pct", floor(c->curve_lo / 65535.0 * 1000.0 + 0.5) / 10.0);
    kv_num(w, "curve_hi_pct", floor(c->curve_hi / 65535.0 * 1000.0 + 0.5) / 10.0);
    kv_r(w, "kick_ms", c->kick_lo_ms > c->kick_hi_ms ? c->kick_lo_ms : c->kick_hi_ms);
    jw_end(w);
}

/* the same cue at Off / Low / Medium / High */
static void json_tiers(JW *w, const RumblePreset *p, float gain) {
    jw_arr(w);
    for (int i = 0; i < RUMBLE_LEVEL_COUNT; i++) {
        CalChain c = cal_chain(p, gain, rumble_level_gain(i));
        json_tier(w, i, &c);
    }
    jw_end_arr(w);
}

/* ================================================================== trigger prediction
 * What rumble_hooks_observe() does with one frame's stimuli (from a calm, armed baseline), using the
 * real classifiers. This mirrors the observer's decision order; the self-test fires every gameplay
 * moment and every damage-matrix cell through the real observer and fails if a prediction is off. */
typedef struct {
    const char *via;                   /* "hit" | "death" | "action" | "quake" | "sfx" */
    int cue;
    float gain;
    char trace[320];
} CalSrc;
#define CAL_MAX_SRC 4
typedef struct {
    CalSrc src[CAL_MAX_SRC];
    int n;
    int resolved_kind;                 /* RUMBLE_HIT_* the damage resolves to */
    char silent[3][320];               /* stimuli that fire nothing, and why */
    int n_silent;
    char rule[400];
} CalPred;

static void cal_appendf(char *buf, size_t n, const char *fmt, ...) CAL_PRINTF(3, 4);
static void cal_appendf(char *buf, size_t n, const char *fmt, ...) {
    size_t used = strlen(buf);
    if (used + 1 >= n) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf + used, n - used, fmt, ap);
    va_end(ap);
}

static CalSrc *cal_pred_add(CalPred *o, const char *via, int cue, float gain) {
    CalSrc *s = &o->src[o->n < CAL_MAX_SRC ? o->n++ : CAL_MAX_SRC - 1];
    s->via = via;
    s->cue = cue;
    s->gain = gain;
    s->trace[0] = 0;
    return s;
}
static char *cal_pred_silent(CalPred *o) {
    char *s = o->silent[o->n_silent < 3 ? o->n_silent++ : 2];
    s[0] = 0;
    return s;
}

static float cal_quake_preset_level(int preset) { return cal_clamp01f(fabsf(g.q_amp[preset]) / RMH_QUAKE_AMP_REF); }
/* ms a preset's envelope (amp x remaining / total frames) stays at or above a level, at 60 fps */
static int cal_quake_preset_ms_above(int preset, float thr) {
    int n = 0, frames = g.q_frames[preset];
    for (int rem = 1; rem <= frames; rem++)
        if (cal_clamp01f(fabsf(g.q_amp[preset]) * ((float)rem / (float)frames) / RMH_QUAKE_AMP_REF) >= thr) n++;
    return (int)lrint(n * CAL_GAME_FRAME_MS);
}

/* hp: quarter hearts dropped in the frame (0 = none) or CAL_HP_KO */
static void cal_predict(int action, int hp, const char *sfx, int quake_p1, float qlevel, int qhold_ms, CalPred *o) {
    memset(o, 0, sizeof *o);
    const CalAction *ca = action >= 0 ? cal_action_find(action) : NULL;
    const char *state = ca ? ca->state : "untracked row";
    int drop = hp > 0 ? hp : 0, hit_fired = 0;
    if (hp == CAL_HP_KO || (action >= 0 && rumble_hooks_action_is_death(action))) {
        CalSrc *s = cal_pred_add(o, "death", RUMBLE_CUE_DEATH, 1.0f);
        if (action >= 0 && rumble_hooks_action_is_death(action))
            cal_appendf(s->trace, sizeof s->trace, "action row 0x%02X %s (s16 at *(*data_0070FB60+0x14)+0x42) is a death state",
                        (unsigned)action, state);
        if (hp == CAL_HP_KO)
            cal_appendf(s->trace, sizeof s->trace, "%sHP u8 at *(*data_0070FB60+0x10)+0x598 reaches 0", s->trace[0] ? "; " : "");
        cal_appendf(s->trace, sizeof s->trace, " -> DEATH x 1.00, once per death");
    } else {
        int ak = action >= 0 ? rumble_hooks_action_hit_kind(action) : RUMBLE_HIT_NONE;
        int hk = drop > 0 ? (drop >= RMH_HEAVY_DROP ? RUMBLE_HIT_HEAVY : RUMBLE_HIT_LIGHT) : RUMBLE_HIT_NONE;
        int best = cal_resolve_kind(ak, hk);
        o->resolved_kind = best;
        if (best != RUMBLE_HIT_NONE) {
            float gain = rumble_hooks_damage_gain(best, drop);
            CalSrc *s = cal_pred_add(o, "hit", cal_kind_cue(best, 0), gain);
            hit_fired = 1;
            if (ak != RUMBLE_HIT_NONE)
                cal_appendf(s->trace, sizeof s->trace, "action row 0x%02X %s (s16 at *(*data_0070FB60+0x14)+0x42) = %s hit; ",
                            (unsigned)action, state, HIT_NAMES[ak]);
            if (drop > 0)
                cal_appendf(s->trace, sizeof s->trace, "HP u8 at *(*data_0070FB60+0x10)+0x598 drops %d quarter-heart%s%s; ", drop,
                            drop == 1 ? "" : "s",
                            ak == RUMBLE_HIT_ELEMENT ? (hk == RUMBLE_HIT_HEAVY ? " (>= RMH_HEAVY_DROP: Heavy outranks the Element action)"
                                                                               : " (< RMH_HEAVY_DROP: the hit stays Element)")
                            : hk > ak && ak != RUMBLE_HIT_NONE ? (hk == RUMBLE_HIT_HEAVY ? " (>= RMH_HEAVY_DROP: Heavy outranks the action)"
                                                                                       : " (the HP drop's Light kind outranks the action)")
                            : ak == RUMBLE_HIT_NONE ? (hk == RUMBLE_HIT_HEAVY ? " (>= RMH_HEAVY_DROP = Heavy)" : " (< RMH_HEAVY_DROP = Light)")
                            : "");
            else cal_appendf(s->trace, sizeof s->trace, "no HP drop in this frame (fallback gain); ");
            cal_appendf(s->trace, sizeof s->trace, "rumble_hooks_damage_gain(%s, %d) = %.2f", HIT_NAMES[best], drop, (double)gain);
        } else if (action >= 0) {
            float gain = 0.0f;
            int cue = rumble_hooks_action_event_cue(action, &gain);
            if (cue >= 0) {
                CalSrc *s = cal_pred_add(o, "action", cue, gain);
                cal_appendf(s->trace, sizeof s->trace,
                            "action row 0x%02X %s entered (s16 at *(*data_0070FB60+0x14)+0x42): "
                            "rumble_hooks_action_event_cue = %s x %.2f, on the edge only",
                            (unsigned)action, state, CUE_NAMES[cue], (double)gain);
            } else {
                snprintf(cal_pred_silent(o), sizeof o->silent[0], "action row 0x%02X %s: tracked, never a cue",
                         (unsigned)action, state);
            }
        }
    }
    float level = -1.0f;
    int tremor_ms = 0;
    if (quake_p1 > 0 && quake_p1 <= CAL_QUAKE_PRESETS) {
        level = cal_quake_preset_level(quake_p1 - 1);
        tremor_ms = cal_quake_preset_ms_above(quake_p1 - 1, RMH_QUAKE_TREMOR_LEVEL);
    } else if (qhold_ms > 0) {
        level = cal_clamp01f(qlevel);
        tremor_ms = level >= RMH_QUAKE_TREMOR_LEVEL ? qhold_ms : 0;
    }
    if (level >= 0.0f) {
        char src[200];
        if (quake_p1 > 0)
            snprintf(src, sizeof src,
                     "camera quake preset %d: albw_camera_quake_level() reads the CameraQuake slot at "
                     "*(*(*data_00708998+0x18)+0x184), amp %.2f (assumed) / RMH_QUAKE_AMP_REF %.2f = level %.2f",
                     quake_p1 - 1, (double)g.q_amp[quake_p1 - 1], (double)RMH_QUAKE_AMP_REF, (double)level);
        else
            snprintf(src, sizeof src, "albw_camera_quake_level() = %.2f (CameraQuake at *(*(*data_00708998+0x18)+0x184))",
                     (double)level);
        int suppress = hit_fired || (action >= 0 && cal_action_in_damage(action));
        if (level < RMH_QUAKE_IMPULSE_LEVEL || level < RMH_QUAKE_IMPULSE_RISE)
            snprintf(cal_pred_silent(o), sizeof o->silent[0], "%s: below the impulse threshold (rise >= %.2f to >= %.2f)", src,
                     (double)RMH_QUAKE_IMPULSE_RISE, (double)RMH_QUAKE_IMPULSE_LEVEL);
        else if (suppress)
            snprintf(cal_pred_silent(o), sizeof o->silent[0],
                     "%s: impulse suppressed (damage action rows 0x0B..0x29 / 0x6A, or %.0f ms after a hit)", src,
                     (double)RMH_MERGE_MS);
        else {
            CalSrc *s = cal_pred_add(o, "quake", RUMBLE_CUE_QUAKE_IMPULSE, level);
            cal_appendf(s->trace, sizeof s->trace, "%s -> QUAKE_IMPULSE x level", src);
        }
        if (tremor_ms >= (int)RMH_QUAKE_TREMOR_HOLD_MS)
            snprintf(cal_pred_silent(o), sizeof o->silent[0],
                     "then: the level stays >= %.2f for about %d ms (hold needed: %.0f ms), so the QUAKE_TREMOR loop "
                     "starts (SUSTAIN bus, x Sustain); it stops below %.2f, or %.0f ms after it starts",
                     (double)RMH_QUAKE_TREMOR_LEVEL, tremor_ms, (double)RMH_QUAKE_TREMOR_HOLD_MS, (double)RMH_QUAKE_MIN,
                     (double)RMH_QUAKE_TREMOR_MAX_MS);
    }
    if (sfx) {
        float gain = 0.0f;
        int cue = rumble_hooks_sfx_match(sfx, &gain);
        if (cue >= 0) {
            CalSrc *s = cal_pred_add(o, "sfx", cue, gain);
            cal_appendf(s->trace, sizeof s->trace,
                        "SFX %s: func_0040A7EC wrap (native/sdk/rumble_sfx.c) -> rumble_hooks_sfx_name -> "
                        "rumble_hooks_sfx_match prefix rule = %s x %.2f",
                        sfx, CUE_NAMES[cue], (double)gain);
        } else {
            snprintf(cal_pred_silent(o), sizeof o->silent[0], "SFX %s: ignored by rumble_hooks_sfx_match (denylist / no rule)", sfx);
        }
    }
    /* cooldown / dedup rules of the cues involved */
    for (int i = 0; i < o->n; i++) {
        int dup = 0, same = 0;
        for (int j = 0; j < o->n; j++) {
            if (o->src[j].cue != o->src[i].cue) continue;
            if (j < i) dup = 1;
            same++;
        }
        if (dup) continue;
        const RumblePreset *p = cal_cue_preset((RumbleCue)o->src[i].cue, g.hooks_use_edited);
        cal_appendf(o->rule, sizeof o->rule, "%s%s: category %s cooldown %.0f ms", o->rule[0] ? "; " : "",
                    CUE_NAMES[o->src[i].cue], cal_cat_name(p->cat), (double)p->cooldown_ms);
        if (same > 1) cal_appendf(o->rule, sizeof o->rule, " (%d sources, one voice, the larger gain)", same);
    }
    if (hit_fired)
        cal_appendf(o->rule, sizeof o->rule,
                    "; hits within RMH_MERGE_MS %.0f ms merge (the stronger kind wins; an Element hit keeps a Light-sized HP drop)",
                    (double)RMH_MERGE_MS);
    if (o->n > 1) {
        int distinct = 0;
        for (int i = 1; i < o->n; i++) distinct |= o->src[i].cue != o->src[0].cue;
        if (distinct) cal_appendf(o->rule, sizeof o->rule, "; different cues share the transient bus: max per motor");
    }
}

/* ---- the opt-in Low-HP heartbeat
 * rumble_hooks_observe() plays LOW_HP x 1.00 at the end of an armed frame when ALL of these hold:
 * the heartbeat is on (rumble_hooks_set_low_hp); no KO latch; the action is neither a damage row
 * (0x0B..0x29 / 0x6A) nor a CAL_LOW_HP_MUTES row; RMH_LOW_HP_POST_HIT_MS have passed since the last
 * counted hit; rumble_hooks_is_low_hp(hp, max_hp); RMH_LOW_HP_INTERVAL_MS have passed since the last
 * pulse. cal_low_hp_gate() evaluates the same conditions for a given HP / max HP / action. The KO
 * latch and the two clocks are file-static in rumble_hooks.c, so the tool uses its own estimates
 * (g.hooks_ms / hit_at_ms / low_hp_at_ms and g.ko_est, stepped in cal_sim_observe() by the observer's
 * rules: exact while every observed frame goes through it). The self-test holds the heartbeat
 * against this gate through the real observer. */
#define CAL_RESURGE_ACTION 0x9A        /* RMH_RESURGE: keeps the KO latch */
enum { CAL_LHP_OFF, CAL_LHP_MUTED, CAL_LHP_NOT_LOW, CAL_LHP_WAIT, CAL_LHP_FIRE };
static const char *const CAL_LHP_NAMES[] = {"off", "muted", "not_low", "beating", "beating"};
typedef struct {
    int state;                         /* CAL_LHP_* */
    int threshold;                     /* quarter hearts, for this max HP */
    double wait_ms;                    /* post-hit quiet window left (MUTED) / time to the next pulse (WAIT) */
    char why[240];
} CalLowHp;

static CalLowHp cal_low_hp_gate(int valid, int hp, int max_hp, int action, int ko, double grace_ms) {
    CalLowHp r;
    memset(&r, 0, sizeof r);
    r.threshold = cal_low_hp_threshold(max_hp);
    const CalLowHpMute *mu = cal_action_mutes_low_hp(action);
    double post = RMH_LOW_HP_POST_HIT_MS - (g.hooks_ms - g.hit_at_ms);
    double next = RMH_LOW_HP_INTERVAL_MS - (g.hooks_ms - g.low_hp_at_ms);
    if (!rumble_hooks_get_low_hp()) {
        r.state = CAL_LHP_OFF;
        snprintf(r.why, sizeof r.why, "off: it is opt-in (rumble_hooks_set_low_hp; in the game Esc > Controls > Low-HP "
                                      "rumble, layout.cfg rumble_low_hp)");
    } else if (!valid) {
        r.state = CAL_LHP_MUTED;
        snprintf(r.why, sizeof r.why, "muted: no player (title, loading): the observers only re-baseline");
    } else if (ko || hp == 0 || rumble_hooks_action_is_death(action)) {
        r.state = CAL_LHP_MUTED;
        snprintf(r.why, sizeof r.why, "muted: KO (the latch holds until the HP rises from 0, or a non-death, non-Resurge "
                                      "action is entered with the HP above 0)");
    } else if (!rumble_hooks_is_low_hp(hp, max_hp)) {      /* not low: none of the mutes below matters */
        r.state = CAL_LHP_NOT_LOW;
        if (hp < 0) snprintf(r.why, sizeof r.why, "silent: the HP is unknown");
        else
            snprintf(r.why, sizeof r.why, "silent: HP %d is above the low-HP threshold of %d quarter hearts (max HP %d)", hp,
                     r.threshold, max_hp);
    } else if (grace_ms > 0.0) {
        r.state = CAL_LHP_MUTED;
        r.wait_ms = grace_ms;
        snprintf(r.why, sizeof r.why, "muted: post-reset grace window (~%.0f ms left)", grace_ms);
    } else if (cal_action_in_damage(action)) {
        r.state = CAL_LHP_MUTED;
        snprintf(r.why, sizeof r.why, "muted: action row 0x%02X is a damage row (0x0B..0x29 / 0x6A)", (unsigned)action);
    } else if (mu) {
        r.state = CAL_LHP_MUTED;
        snprintf(r.why, sizeof r.why, "muted: action row 0x%02X is a %s row (0x%02X..0x%02X)", (unsigned)action, mu->what,
                 (unsigned)mu->from, (unsigned)mu->to);
    } else if (post > 0.0) {
        r.state = CAL_LHP_MUTED;
        r.wait_ms = post;
        snprintf(r.why, sizeof r.why, "muted: about %.0f ms of the RMH_LOW_HP_POST_HIT_MS %.0f ms quiet window after a hit "
                                      "are left", post, (double)RMH_LOW_HP_POST_HIT_MS);
    } else if (g.paused || rumble_get_master() <= 0.0f) {
        r.state = CAL_LHP_MUTED;
        snprintf(r.why, sizeof r.why, "muted: HP %d <= threshold %d, but rumble_play() refuses the pulse while %s (it is "
                                      "retried every frame and not counted)",
                 hp, r.threshold, g.paused ? "rumble is paused" : "ALBW Rumble Strength is Off");
    } else if (next > 0.0) {
        r.state = CAL_LHP_WAIT;
        r.wait_ms = next;
        snprintf(r.why, sizeof r.why, "beating: HP %d <= threshold %d, next pulse in about %.0f ms (every "
                                      "RMH_LOW_HP_INTERVAL_MS %.0f ms)", hp, r.threshold, next, (double)RMH_LOW_HP_INTERVAL_MS);
    } else {
        r.state = CAL_LHP_FIRE;
        snprintf(r.why, sizeof r.why, "beating: HP %d <= threshold %d, a pulse fires on the next observed frame", hp,
                 r.threshold);
    }
    return r;
}

/* the Low-HP gameplay moment: Link at CAL_LOW_HP_QH in the neutral action, freshly baselined */
static void cal_predict_low_hp(CalPred *o) {
    memset(o, 0, sizeof *o);
    /* cal_fire_low_hp() gets there through a re-baseline (which clears the KO latch) unless Link is there already */
    int there = g.sample.valid && g.sample.hp == CAL_LOW_HP_QH && g.sample.action == CAL_NEUTRAL_ACTION;
    CalLowHp gt = cal_low_hp_gate(1, CAL_LOW_HP_QH, g.hp_max, CAL_NEUTRAL_ACTION, there ? g.ko_est : 0, 0.0);
    const RumblePreset *p = cal_cue_preset(RUMBLE_CUE_LOW_HP, g.hooks_use_edited);
    if (gt.state == CAL_LHP_FIRE) {
        CalSrc *s = cal_pred_add(o, "low_hp", RUMBLE_CUE_LOW_HP, 1.0f);
        cal_appendf(s->trace, sizeof s->trace,
                    "HP u8 at *(*data_0070FB60+0x10)+0x598 = %d, max HP u8 at +0x599 = %d: rumble_hooks_is_low_hp "
                    "threshold %d quarter hearts (func_001DE420's table) -> LOW_HP x 1.00, again every "
                    "RMH_LOW_HP_INTERVAL_MS %.0f ms",
                    CAL_LOW_HP_QH, g.hp_max, gt.threshold, (double)RMH_LOW_HP_INTERVAL_MS);
    } else {
        snprintf(cal_pred_silent(o), sizeof o->silent[0], "Low-HP heartbeat %s", gt.why);
    }
    cal_appendf(o->rule, sizeof o->rule,
                "LOW_HP: category %s cooldown %.0f ms; AMBIENT bus: x Sustain x ALBW Rumble Strength, ducked while a "
                "transient of the NORMAL tier or higher plays; muted while KO'd, in damage rows, stage transitions, the "
                "item-get demo and dialogue, and for RMH_LOW_HP_POST_HIT_MS %.0f ms after a hit",
                cal_cat_name(p->cat), (double)p->cooldown_ms, (double)RMH_LOW_HP_POST_HIT_MS);
}

static void cal_moment_predict(const CalMoment *m, CalPred *o) {
    if (m->hp == CAL_HP_LOW_HOLD) cal_predict_low_hp(o);
    else cal_predict(m->action, m->hp, m->sfx, m->quake_p1, m->qlevel, m->qhold_ms, o);
}

/* peak of everything a prediction plays: one cue = its own chain, several = max per motor */
static CalChain cal_pred_chain(const CalPred *o, float master) {
    if (o->n == 1) return cal_chain(cal_cue_preset((RumbleCue)o->src[0].cue, g.hooks_use_edited), o->src[0].gain, master);
    RumblePreset syn;
    memset(&syn, 0, sizeof syn);
    syn.dur_lo_ms = syn.dur_hi_ms = 1.0f;
    syn.bus = RUMBLE_BUS_TRANSIENT;
    for (int i = 0; i < o->n; i++) {
        const RumblePreset *p = cal_cue_preset((RumbleCue)o->src[i].cue, g.hooks_use_edited);
        if (!(o->src[i].gain > RMB_MIN_GAIN)) continue;
        float gn = o->src[i].gain > 1.0f ? 1.0f : o->src[i].gain;
        float lo = p->dur_lo_ms > 0.0f ? p->low * gn : 0.0f, hi = p->dur_hi_ms > 0.0f ? p->high * gn : 0.0f;
        if (lo > syn.low) syn.low = lo;
        if (hi > syn.high) syn.high = hi;
    }
    return cal_chain(&syn, o->n ? 1.0f : 0.0f, master);
}

static void json_pred(JW *w, const CalPred *o) {
    jw_key(w, "sources");
    jw_arr(w);
    for (int i = 0; i < o->n; i++) {
        jw_obj(w);
        kv_str(w, "via", o->src[i].via);
        kv_int(w, "cue", o->src[i].cue);
        kv_str(w, "cue_name", CUE_NAMES[o->src[i].cue]);
        kv_r(w, "gain", o->src[i].gain);
        kv_str(w, "trace", o->src[i].trace);
        jw_end(w);
    }
    jw_end_arr(w);
    jw_key(w, "silent");
    jw_arr(w);
    for (int i = 0; i < o->n_silent; i++) jw_str(w, o->silent[i]);
    jw_end_arr(w);
    kv_str(w, "rule", o->rule);
    kv_bool(w, "combined", o->n > 1);
    CalChain now = cal_pred_chain(o, rumble_get_master());
    jw_key(w, "chain");
    json_chain(w, &now);
    jw_key(w, "tiers");
    jw_arr(w);
    for (int i = 0; i < RUMBLE_LEVEL_COUNT; i++) {
        CalChain c = cal_pred_chain(o, rumble_level_gain(i));
        json_tier(w, i, &c);
    }
    jw_end_arr(w);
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
    CAL_STAT(action_events)
    CAL_STAT(sfx_cues)
    CAL_STAT(sfx_dropped)
    CAL_STAT(rebaselines)
    CAL_STAT(low_hp_pulses)
#undef CAL_STAT
    /* rmh_hit() stamps last_hit_ms exactly when it counts a hit; the heartbeat stamps last_low_hp_ms
     * when it counts a pulse: mirror both for cal_low_hp_gate() */
    if (s.hits_light != o->hits_light || s.hits_heavy != o->hits_heavy || s.hits_element != o->hits_element ||
        s.guards != o->guards)
        g.hit_at_ms = g.hooks_ms;
    if (s.low_hp_pulses != o->low_hp_pulses) g.low_hp_at_ms = g.hooks_ms;
    *o = s;
}

/* write the simulated frame into the fake guest image: the player's action and HP bytes, and the
 * CameraQuake slots (slot 0 = a running preset, slot 1 = the manual polled level as a static slot
 * whose envelope equals it). HP unknown = an invalid max-HP byte; quake unknown = no CameraMgr. */
static void cal_img_sync(void) {
    int hp = g.sample.hp > g.hp_max ? g.hp_max : g.sample.hp;
    cal_img_player(g.sample.valid, g.sample.action, hp < 0 ? 0 : hp, hp < 0 ? 0 : g.hp_max);
    CalQuakeSlot sl[2];
    sl[0] = g.qslot;
    memset(&sl[1], 0, sizeof sl[1]);
    if (g.sample.quake > 0.0f) {
        sl[1].active = 1;
        sl[1].total = sl[1].rem = 1;
        sl[1].amp = g.sample.quake * RMH_QUAKE_AMP_REF;
    }
    cal_img_camera(g.sample.quake >= 0.0f || g.qslot.active, sl);
}

/* one observed frame: rumble_hooks_tick(), the game's own per-frame entry, reads the image back
 * through the real probes (rumble_hooks_read_game) and runs rumble_hooks_observe() on it. g.observed
 * is the same read, kept for the UI. Also mirrors the observer's baseline / grace bookkeeping
 * (rumble_hooks.c keeps that state file-static, so the UI shows this estimate). */
static void cal_sim_observe(float dt) {
    float d = dt > 0.0f ? dt : 0.0f;
    if (d > 50.0f) d = 50.0f;
    cal_img_sync();
    rumble_hooks_read_game(&g.observed);
    if (g.sim_grace_est > 0.0f) g.sim_grace_est -= d;
    if (!g.observed.valid) g.sim_baselined = 0;
    else if (!g.sim_baselined || g.sim_grace_est > 0.0f) {
        if (g.sim_baselined && g.observed.action != g.last_obs_action && g.last_obs_action >= 0)
            cal_ev("hook", "grace window: action 0x%02X absorbed as the new baseline (%.0f ms grace left)",
                   (unsigned)g.observed.action, (double)(g.sim_grace_est > 0 ? g.sim_grace_est : 0));
        g.sim_baselined = 1;
        g.ko_est = rumble_hooks_action_is_death(g.observed.action) || g.observed.hp == 0;
    } else {                            /* the KO latch: set by an HP drop to 0 or a death action, cleared by an HP
                                           rise from 0 or a non-death, non-Resurge action entered with HP != 0 */
        int a = g.observed.action, old = g.last_obs_action, hp = g.observed.hp, lhp = g.last_obs_hp;
        int death = a != old && rumble_hooks_action_is_death(a);
        if ((hp == 0 && lhp > 0) || death) g.ko_est = 1;
        else if (((a != old && hp != 0) || (hp > 0 && lhp == 0)) && a != CAL_RESURGE_ACTION &&
                 !rumble_hooks_action_is_death(a))
            g.ko_est = 0;
    }
    g.last_obs_action = g.observed.valid ? g.observed.action : -1;
    g.last_obs_hp = g.observed.valid ? g.observed.hp : -1;
    g.hooks_ms += d;                   /* rumble_hooks_observe() advances its clock by the same clamped dt */
    rumble_hooks_tick(dt);              /* the game's per-frame entry: read_game() + observe() */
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
    g.sample.hp = g.hp_max;
    g.sample.max_hp = g.hp_max;
    g.sample.quake = 0.0f;
    memset(&g.qslot, 0, sizeof g.qslot);
    g.qframe_acc = 0.0;
    g.last_obs_action = -1;
    g.observed = (RumbleHooksSample){0, -1, -1, -1.0f, -1};
    g.ko_est = 0;
    g.last_obs_hp = -1;
    cal_img_off();                      /* no game until the next observed frame */
    cal_stats_log();
    g.hit_at_ms = g.low_hp_at_ms = -1e9;    /* rumble_hooks_reset() clears last_hit_ms / last_low_hp_ms */
}

static void cal_set_action(int a) {
    if (g.sample.action == a) return;
    const CalAction *ca = cal_action_find(a);
    cal_ev("action", "action 0x%02X -> 0x%02X %s%s%s", (unsigned)g.sample.action, (unsigned)a,
           ca ? ca->state : "(neutral)", ca ? " / " : "",
           ca ? (ca->death ? "Death" : ca->ev_cue >= 0 ? CUE_NAMES[ca->ev_cue] : HIT_NAMES[ca->kind]) : "");
    g.sample.action = a;
}

/* HP change of one script step (hp_step: quarter hearts to drop, CAL_HP_REFILL, CAL_HP_KO or
 * CAL_HP_LOW_DROP = down to 1 heart in one hit) */
static void cal_hp_apply(int hp_step) {
    int before = g.sample.hp;
    if (hp_step == CAL_HP_LOW_HOLD) return;     /* a moment's stimulus (cal_fire_low_hp), never a script step */
    if (hp_step == CAL_HP_REFILL) {
        g.sample.hp = g.hp_max;
        if (before != g.hp_max) cal_ev("hp", "HP refilled %d -> %d quarter hearts (a rise never fires a cue)", before, g.hp_max);
        return;
    }
    if (before < 0) before = g.hp_max;
    int target = hp_step == CAL_HP_KO ? 0
                 : hp_step == CAL_HP_LOW_DROP ? (before > CAL_LOW_HP_QH ? CAL_LOW_HP_QH : before)
                 : before - hp_step;
    if (target < 0) target = 0;
    g.sample.hp = target;
    int drop = before - target;
    cal_ev("hp", "HP byte %d -> %d (-%d quarter hearts: %s)", before, target, drop,
           drop <= 0 ? "no cue" : target == 0 ? "KO" : drop >= RMH_HEAVY_DROP ? "heavy" : "light");
}

/* start a camera quake preset in image slot 0, as CameraController_StartQuakePreset would */
static void cal_quake_preset_start(int preset) {
    int frames = g.q_frames[preset];
    g.qslot = (CalQuakeSlot){1, (uint16_t)frames, (uint16_t)frames, 0, g.q_amp[preset]};
    g.qslot_preset = preset;
    g.qslot_fresh = 1;
    g.qframe_acc = 0.0;
    if (g.sample.quake < 0.0f) g.sample.quake = 0.0f;
    cal_ev("quake", "camera quake preset %d started: slot amp %.2f x %d frames (assumed values) -> level %.2f at onset",
           preset, (double)g.q_amp[preset], frames, (double)cal_quake_preset_level(preset));
}

/* the game counts the slot down one frame at a time: envelope = amp x remaining / total */
static void cal_quake_slot_step(float dt) {
    if (!g.qslot.active) return;
    if (g.qslot_fresh) {                /* the frame it starts in is observed at remaining == total */
        g.qslot_fresh = 0;
        return;
    }
    g.qframe_acc += dt;
    while (g.qslot.active && g.qframe_acc >= CAL_GAME_FRAME_MS) {
        g.qframe_acc -= CAL_GAME_FRAME_MS;
        if (g.qslot.rem > 1) g.qslot.rem--;
        else {
            g.qslot.rem = 0;
            g.qslot.active = 0;
            cal_ev("quake", "camera quake preset %d ended", g.qslot_preset);
        }
    }
}

static void cal_script_abandon(void) {
    if (g.script && g.script_i < g.script->n) {
        if (!g.script_quiet) cal_ev("hook", "scenario '%s' replaced before it finished", g.script->id);
        for (int i = 0; i < g.script_i; i++)
            if (g.script->steps[i].qlevel1 > 1.0f) g.sample.quake = 0.0f;   /* do not leave its quake level held */
    }
    g.script = NULL;
}

/* quiet = a follow-up (release the action, end a held quake level): no scenario lines in the log */
static void cal_script_start(const Scenario *sc, int quiet) {
    cal_script_abandon();
    g.script = sc;
    g.script_i = 0;
    g.script_quiet = quiet;
    g.script_t0 = g.sim_ms;
    if (!quiet) cal_ev("hook", "scenario '%s' started: %s", sc->id, sc->expect);
}

static void cal_step_apply(const SimStep *st) {
    if (st->action >= 0) cal_set_action(st->action);
    if (st->hp) cal_hp_apply(st->hp);
    if (st->quake_p1 > 0 && st->quake_p1 <= CAL_QUAKE_PRESETS) cal_quake_preset_start(st->quake_p1 - 1);
    if (st->qlevel1 > 0.0f) {
        g.sample.quake = cal_clamp01f(st->qlevel1 - 1.0f);
        g.quake_release_at = -1.0;
        cal_ev("quake", "polled quake level -> %.2f", (double)g.sample.quake);
    }
    if (st->sfx) {
        rumble_hooks_sfx_name(st->sfx);
        cal_ev("sfx", "rumble_hooks_sfx_name(\"%s\") queued for this frame's drain", st->sfx);
    }
}

/* at most one step per observed frame, so every step is seen by rumble_hooks_observe() */
static void cal_script_apply(void) {
    if (!g.script || g.script_i >= g.script->n) return;
    const SimStep *st = &g.script->steps[g.script_i];
    if (g.sim_ms - g.script_t0 + 1e-6 < st->at) return;
    cal_step_apply(st);
    if (++g.script_i >= g.script->n && !g.script_quiet) cal_ev("hook", "scenario '%s' done", g.script->id);
}

static double cal_hold_left(void) {
    if (!g.script || g.script_i >= g.script->n) return 0.0;
    double left = g.script->steps[g.script->n - 1].at - (g.sim_ms - g.script_t0);
    return left > 0 ? left : 0;
}

/* ---- per-request scripts (damage, staircase, gameplay moments) */
static void cal_custom_begin(const char *id, const char *expect) {
    cal_script_abandon();
    snprintf(g.custom_id, sizeof g.custom_id, "%s", id);
    snprintf(g.custom_expect, sizeof g.custom_expect, "%s", expect);
    memset(&g.custom_sc, 0, sizeof g.custom_sc);
    g.custom_sc.id = g.custom_id;
    g.custom_sc.label = g.custom_id;
    g.custom_sc.expect = g.custom_expect;
}
static void cal_custom_add(float at, int action, int hp, const char *sfx, int quake_p1, float qlevel1) {
    if (g.custom_sc.n >= CAL_MAX_STEPS) return;
    g.custom_sc.steps[g.custom_sc.n++] = (SimStep){at, action, hp, sfx, quake_p1, qlevel1};
}
/* The simulated max HP (the actor's +0x599 byte, CAL_HP_MAX_MIN..CAL_HP_MAX_MAX). Lowering it below
 * the current HP clamps the HP; that is shown to the observer as a re-baseline, so it is not a hit. */
static void cal_hp_max_apply(int max, int observe_same_hp) {
    int before = g.hp_max, hp = g.sample.hp;
    if (max == before) return;
    g.hp_max = max;
    g.sample.max_hp = max;
    if (hp > max) {
        g.sample.valid = 0;
        cal_sim_observe(0.0f);
        g.sample.valid = 1;
        g.sample.hp = max;
        cal_sim_observe(0.0f);
        cal_ev("hp", "max HP byte %d -> %d quarter hearts: HP clamped %d -> %d through a re-baseline (no cue); the "
                     "low-HP threshold is now %d",
               before, max, hp, max, cal_low_hp_threshold(max));
    } else {
        if (observe_same_hp) cal_sim_observe(0.0f);
        cal_ev("hp", "max HP byte %d -> %d quarter hearts: the low-HP threshold is now %d", before, max,
               cal_low_hp_threshold(max));
    }
}

/* 1 when the simulated HP cannot take this drop and stay above 0 (so the script refills first) */
static int cal_hp_needs_refill(int total_drop) { return g.sample.hp < 0 || g.sample.hp - total_drop < 1; }

/* Fire one frame of stimuli through the REAL observer, now (dt 0), and capture the cues it asks
 * for. When the frame enters an action, neutral is observed first so the action is an edge; when
 * the simulated HP cannot take the drop, it is refilled first (a rise never fires a cue). */
static void cal_fire_frame(int action, int hp, const char *sfx, int quake_p1, float qlevel1) {
    cal_sim_arm();
    if (hp > 0 && hp < CAL_HP_MAX_MAX && g.hp_max <= hp)
        cal_hp_max_apply(((hp / 4) + 1) * 4, 0);
    int refill = hp == CAL_HP_KO ? g.sample.hp < 1 : hp > 0 && cal_hp_needs_refill(hp);
    int to_neutral = action >= 0 && g.sample.action != CAL_NEUTRAL_ACTION;
    if (refill || to_neutral) {
        SimStep pre = {0, to_neutral ? CAL_NEUTRAL_ACTION : -1, refill ? CAL_HP_REFILL : 0, NULL, 0, 0.0f};
        cal_step_apply(&pre);
        cal_sim_observe(0.0f);
    }
    g.cap_n = 0;
    SimStep st = {0, action, hp, sfx, quake_p1, qlevel1};
    cal_step_apply(&st);
    cal_sim_observe(0.0f);
}

/* The Low-HP moment: put Link at CAL_LOW_HP_QH in the neutral action through a re-baseline (one frame
 * without a player, as on a scene load, so the HP change is neither a hit nor a KO), then observe one
 * armed frame and capture what the heartbeat does with it. */
static void cal_fire_low_hp(void) {
    cal_sim_arm();
    if (g.sample.hp != CAL_LOW_HP_QH || g.sample.action != CAL_NEUTRAL_ACTION) {
        g.sample.valid = 0;
        cal_sim_observe(0.0f);
        g.sample.valid = 1;
        cal_set_action(CAL_NEUTRAL_ACTION);
        cal_ev("hp", "HP byte %d -> %d through a re-baseline (one frame without a player): not a hit", g.sample.hp,
               CAL_LOW_HP_QH);
        g.sample.hp = CAL_LOW_HP_QH;
        cal_sim_observe(0.0f);          /* the new baseline */
    }
    g.cap_n = 0;
    cal_sim_observe(0.0f);
}

static void cal_moment_fire(const CalMoment *m) {
    if (m->hp == CAL_HP_LOW_HOLD) cal_fire_low_hp();
    else cal_fire_frame(m->action, m->hp, m->sfx, m->quake_p1, m->qhold_ms > 0 ? 1.0f + m->qlevel : 0.0f);
}

/* the feathering staircase: 1/4, 1/2, 1, 1.5, 2, 3, 4 hearts, 900 ms apart, from a full HP bar */
#define CAL_STAIR_GAP_MS 900.0f
static void cal_staircase_script(const CalDamageRow *row) {
    char id[48];
    snprintf(id, sizeof id, "staircase_%s", row->key);
    cal_custom_begin(id, "seven hits, 1/4 heart to 4 hearts, 900 ms apart: each one's gain is "
                         "rumble_hooks_damage_gain(resolved kind, quarter hearts), so each step feels stronger");
    cal_custom_add(0, CAL_NEUTRAL_ACTION, CAL_HP_REFILL, NULL, 0, 0.0f);
    int sim_hp = g.hp_max;
    for (int i = 0; i < CAL_FEATHER_N; i++) {
        float t = 100.0f + (float)i * CAL_STAIR_GAP_MS;
        cal_custom_add(t, row->action, CAL_FEATHER_QH[i], NULL, 0, 0.0f);
        sim_hp -= CAL_FEATHER_QH[i];
        int need_refill = (i + 1 < CAL_FEATHER_N) && (sim_hp - CAL_FEATHER_QH[i + 1] < 1);
        if (need_refill) sim_hp = g.hp_max;
        if (row->action >= 0 || need_refill)
            cal_custom_add(t + 350.0f, row->action >= 0 ? CAL_NEUTRAL_ACTION : -1,
                           need_refill ? CAL_HP_REFILL : 0, NULL, 0, 0.0f);
    }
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
    if (g.paused && g.script) g.script_t0 += dt;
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
        cal_quake_slot_step(dt);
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

/* the Esc > Controls level the master equals (RUMBLE_OFF..RUMBLE_HIGH), or -1 for a custom percent */
static int cal_master_level(void) {
    for (int i = 0; i < RUMBLE_LEVEL_COUNT; i++)
        if (fabsf(rumble_get_master() - rumble_level_gain(i)) < 1e-4f) return i;
    return -1;
}

static void json_config(JW *w) {
    jw_obj(w);
    kv_r(w, "master", rumble_get_master());
    kv_bool(w, "master_locked", rumble_master_locked());
    int level = cal_master_level();
    kv_int(w, "level", level);
    kv_str(w, "level_name", level >= 0 ? LEVEL_NAMES[level] : "custom");
    kv_r(w, "sustain", rumble_get_sustain());
    kv_r(w, "floor_lo", g.floor_lo);
    kv_r(w, "floor_hi", g.floor_hi);
    kv_r(w, "gamma", g.gamma);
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

static const char *cal_outcome_name(int o) {
    return o == CAL_OUT_NEW ? "new" : o == CAL_OUT_MERGED ? "merged" : o == CAL_OUT_PREEMPT ? "preempted" : "rejected";
}

/* ALBW Rumble Strength (Esc > Controls > Rumble: Off / Low / Medium / High = rumble_set_level) and
 * Sustain (layout.cfg rumble_sustain, not in the menu), with the signal chain of the last cue
 * re-evaluated at the CURRENT strength and at each menu level */
static void json_strength(JW *w) {
    int level = cal_master_level();
    jw_obj(w);
    kv_r(w, "master", rumble_get_master());
    kv_num(w, "percent", floor((double)rumble_get_master() * 1000.0 + 0.5) / 10.0);
    kv_int(w, "level", level);
    kv_str(w, "level_name", level >= 0 ? LEVEL_TITLES[level] : "Custom");
    kv_bool(w, "locked", rumble_master_locked());
    kv_r(w, "sustain", rumble_get_sustain());
    kv_num(w, "sustain_percent", floor((double)rumble_get_sustain() * 1000.0 + 0.5) / 10.0);
    kv_r(w, "sustain_default", CAL_DEF_SUSTAIN);
    jw_key(w, "levels");
    jw_arr(w);
    for (int i = 0; i < RUMBLE_LEVEL_COUNT; i++) {
        jw_obj(w);
        kv_int(w, "level", i);
        kv_str(w, "name", LEVEL_TITLES[i]);
        kv_r(w, "master", rumble_level_gain(i));
        kv_int(w, "percent", (int)lrintf(rumble_level_gain(i) * 100.0f));
        jw_end(w);
    }
    jw_end_arr(w);
    jw_key(w, "curve");
    jw_obj(w);
    kv_r(w, "floor_lo", g.floor_lo);
    kv_r(w, "floor_hi", g.floor_hi);
    kv_r(w, "gamma", g.gamma);
    kv_r(w, "off_below", 0.01);
    kv_r(w, "kick_max_target", RMB_KICK_MAX_TARGET);
    kv_r(w, "kick_lo_ms", RMB_KICK_LO_MS);
    kv_r(w, "kick_hi_ms", RMB_KICK_HI_MS);
    jw_end(w);
    kv_str(w, "formula",
           "mix = clamp01(preset x gameplay gain [x Sustain, SUSTAIN / AMBIENT bus only] x ALBW Rumble Strength); "
           "report = mix <= 0.01 ? 0 : floor + (1 - floor) x mix^gamma; a transient that starts a resting motor at a "
           "target below RMB_KICK_MAX_TARGET is driven at 100% for RMB_KICK_LO_MS / RMB_KICK_HI_MS first, except a "
           "motor whose envelope is RAMP_UP, which is never kick-started");
    jw_key(w, "last");
    if (!g.last_play.valid) jw_null(w);
    else {
        CalChain c = cal_chain(&g.last_play.p, g.last_play.gain, rumble_get_master());
        int cue = g.last_play.cue;
        jw_obj(w);
        kv_u64(w, "seq", g.last_play.seq);
        kv_int(w, "cue", cue);
        kv_str(w, "cue_name", cue >= 0 && cue < RUMBLE_CUE_COUNT ? CUE_NAMES[cue] : "CUSTOM");
        kv_str(w, "source", g.last_play.src);
        kv_str(w, "set", cue < 0 ? "custom" : g.last_play.edited ? "edited" : "stock");
        kv_str(w, "outcome", cal_outcome_name(g.last_play.outcome));
        kv_str(w, "bus_name", BUS_NAMES[g.last_play.p.bus < RUMBLE_BUS_COUNT ? g.last_play.p.bus : RUMBLE_BUS_AMBIENT]);
        kv_r(w, "played_master", g.last_play.master);
        jw_key(w, "chain");
        json_chain(w, &c);
        jw_key(w, "tiers");
        json_tiers(w, &g.last_play.p, g.last_play.gain);
        jw_end(w);
    }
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
        CC(RMH_QUAKE_TREMOR_MAX_MS), CC(RMH_PUSH_TREMOR_MIN_MS), CC(RMH_QUAKE_AMP_REF), CC(RMH_ACTION_COUNT),
        CC(RMH_SFX_Q_CAP), CC(RMH_SFX_LABEL_MAX), CC(RMH_LOW_HP_INTERVAL_MS), CC(RMH_LOW_HP_POST_HIT_MS),
        CC(RMH_HP_OFS), CC(RMH_MAX_HP_OFS),
        CC(CAL_DEF_FLOOR_LO), CC(CAL_DEF_FLOOR_HI), CC(CAL_DEF_GAMMA), CC(CAL_DEF_SUSTAIN), CC(CAL_DEF_MASTER),
#undef CC
    };
    int n = (int)(sizeof C / sizeof *C);
    jw_key(w, "constants");
    jw_obj(w);
    for (int i = 0; i < n; i++) kv_r(w, C[i].name, C[i].v);
    jw_end(w);
    jw_key(w, "constants_source");
    jw_obj(w);
    for (int i = 0; i < n; i++) kv_str(w, C[i].name, C[i].src);
    jw_end(w);
}

/* the opt-in Low-HP heartbeat: switch, live threshold and why it is or is not beating right now. full
 * adds the parts that do not change from frame to frame: the threshold for every max HP (asked from
 * the real rumble_hooks_is_low_hp()), the muting rules and the mixer facts. */
static void json_low_hp(JW *w, int full) {
    RumbleHooksStats s;
    rumble_hooks_stats(&s);
    int max = g.sample.hp < 0 ? -1 : g.hp_max;      /* HP unknown = the max-HP byte is invalid too */
    double grace = g.sim_active && g.sample.valid
                       ? (!g.sim_baselined ? (double)RMH_GRACE_MS : (g.sim_grace_est > 0.0f ? (double)g.sim_grace_est : 0.0))
                       : 0.0;
    CalLowHp gt = cal_low_hp_gate(g.sample.valid, g.sample.hp, max, g.sample.action, g.ko_est, grace);
    jw_obj(w);
    kv_bool(w, "enabled", rumble_hooks_get_low_hp());
    kv_str(w, "state", CAL_LHP_NAMES[gt.state]);
    kv_str(w, "status", gt.why);
    kv_int(w, "hp", g.sample.hp);
    kv_int(w, "max_hp", g.hp_max);
    kv_int(w, "threshold", cal_low_hp_threshold(g.hp_max));
    kv_bool(w, "is_low", rumble_hooks_is_low_hp(g.sample.hp, max));
    kv_num(w, "wait_ms_est", gt.wait_ms > 0.0 ? floor(gt.wait_ms + 0.5) : 0.0);
    kv_u64(w, "pulses", s.low_hp_pulses);
    kv_int(w, "probe_player_max_hp", albw_rumble_player_max_hp());
    if (full) {
        const RumblePreset *p = cal_cue_preset(RUMBLE_CUE_LOW_HP, g.hooks_use_edited);
        CalChain c = cal_chain(p, 1.0f, rumble_get_master());
        kv_r(w, "interval_ms", RMH_LOW_HP_INTERVAL_MS);
        kv_r(w, "post_hit_ms", RMH_LOW_HP_POST_HIT_MS);
        kv_int(w, "max_hp_min", CAL_HP_MAX_MIN);
        kv_int(w, "max_hp_max", CAL_HP_MAX_MAX);
        kv_int(w, "unknown_max_threshold", cal_low_hp_threshold(-1));
        jw_key(w, "table");
        jw_arr(w);
        for (int m = CAL_HP_MAX_MIN; m <= CAL_HP_MAX_MAX; m += 4) {
            jw_obj(w);
            kv_int(w, "max_hp", m);
            kv_int(w, "hearts", m / 4);
            kv_int(w, "threshold", cal_low_hp_threshold(m));
            jw_end(w);
        }
        jw_end_arr(w);
        jw_key(w, "mutes");
        jw_arr(w);
        jw_str(w, "KO: HP 0, a death row (0x98, 0x99, 0x9B) or Resurge (0x9A) after one; the latch clears when the HP "
                  "rises above 0 or a non-death, non-Resurge action is entered with HP above 0");
        jw_str(w, "damage action rows 0x0B..0x29 and 0x6A");
        for (int i = 0; i < CAL_LOW_HP_MUTE_N; i++) {
            char line[200];
            if (CAL_LOW_HP_MUTES[i].from == CAL_LOW_HP_MUTES[i].to)
                snprintf(line, sizeof line, "action row 0x%02X: %s (%s)", (unsigned)CAL_LOW_HP_MUTES[i].from,
                         CAL_LOW_HP_MUTES[i].what, CAL_LOW_HP_MUTES[i].ident);
            else
                snprintf(line, sizeof line, "action rows 0x%02X..0x%02X: %s (%s)", (unsigned)CAL_LOW_HP_MUTES[i].from,
                         (unsigned)CAL_LOW_HP_MUTES[i].to, CAL_LOW_HP_MUTES[i].what, CAL_LOW_HP_MUTES[i].ident);
            jw_str(w, line);
        }
        jw_str(w, "the first RMH_LOW_HP_POST_HIT_MS after a counted hit (Light, Heavy, Element or Guard)");
        jw_end_arr(w);
        kv_str(w, "rule",
               "rumble_hooks_observe() plays LOW_HP x 1.00 every RMH_LOW_HP_INTERVAL_MS while the heartbeat is on and "
               "0 < HP <= the threshold rumble_hooks_is_low_hp() takes from the max HP (func_001DE420's low-health beep "
               "table; an unknown max HP uses the smallest threshold). It is off by default: rumble_hooks_set_low_hp(), "
               "in the game Esc > Controls > Low-HP rumble (layout.cfg rumble_low_hp). The switch survives "
               "rumble_hooks_reset().");
        kv_str(w, "mixer",
               "LOW_HP plays on the AMBIENT bus: its level is preset x Sustain x ALBW Rumble Strength (rumble_sustain 0 "
               "silences it; strength Off refuses the pulse), it is never kick-started and it is ducked to RMB_DUCK_LEVEL "
               "while a transient of the NORMAL tier or higher plays.");
        kv_str(w, "albw_status",
               "live in ALBW: albw_rumble_player_max_hp() (rumble_hooks.c) reads the u8 at *(*data_0070FB60 + 0x10) + "
               "0x599 every frame and reports -1 unless it is 0x0C..0x50. This tool writes that byte into a fake guest "
               "image, so probe_player_max_hp is the real probe's reading.");
        jw_key(w, "chain");
        json_chain(w, &c);
        jw_key(w, "tiers");
        json_tiers(w, p, 1.0f);
    }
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
    kv_u64(w, "action_events", s.action_events);
    kv_u64(w, "sfx_cues", s.sfx_cues);
    kv_u64(w, "sfx_dropped", s.sfx_dropped);
    kv_u64(w, "quake_impulses", s.quake_impulses);
    kv_u64(w, "quake_tremors", s.quake_tremors);
    kv_u64(w, "quakes_filtered", s.quakes_filtered);
    kv_u64(w, "rebaselines", s.rebaselines);
    kv_u64(w, "low_hp_pulses", s.low_hp_pulses);
    jw_end(w);
    kv_bool(w, "sim_active", g.sim_active);
    kv_bool(w, "valid", g.sample.valid);
    kv_int(w, "action", g.sample.action);
    const CalAction *ca = cal_action_find(g.sample.action);
    kv_str(w, "action_name", ca ? ca->state : "(neutral)");
    kv_int(w, "hp", g.sample.hp);
    kv_int(w, "hp_max", g.hp_max);
    kv_r(w, "quake", g.sample.quake);
    /* what rumble_hooks_read_game() read back from the fake guest image on the last observed frame */
    jw_key(w, "observed");
    jw_obj(w);
    kv_bool(w, "valid", g.observed.valid);
    kv_int(w, "action", g.observed.action);
    kv_int(w, "hp", g.observed.hp);
    kv_int(w, "max_hp", g.observed.max_hp);
    kv_r(w, "quake", g.observed.quake);
    jw_end(w);
    jw_key(w, "low_hp");
    json_low_hp(w, 0);
    jw_key(w, "quake_slot");
    jw_obj(w);
    kv_bool(w, "active", g.qslot.active);
    kv_int(w, "preset", g.qslot_preset);
    kv_int(w, "remaining", g.qslot.rem);
    kv_int(w, "total", g.qslot.total);
    kv_r(w, "amp", g.qslot.amp);
    jw_end(w);
    kv_num(w, "hold_left_ms", cal_hold_left());
    kv_num(w, "quake_release_ms", g.quake_release_at >= 0 ? g.quake_release_at - g.sim_ms : 0.0);
    kv_num(w, "grace_ms_est", g.sim_grace_est > 0 ? g.sim_grace_est : 0);
    kv_bool(w, "baselined_est", g.sim_baselined);
    kv_str(w, "scenario", g.script && !g.script_quiet && g.script_i < g.script->n ? g.script->id : "");
    kv_bool(w, "use_edited", g.hooks_use_edited);
    kv_bool(w, "hooks_env_was_off", g.hooks_env_off);
    kv_int(w, "probe_player_hp", albw_rumble_player_hp());
    kv_int(w, "probe_player_max_hp", albw_rumble_player_max_hp());
    kv_r(w, "probe_camera_quake_level", albw_camera_quake_level());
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
    jw_key(w, "strength");
    json_strength(w);
    kv_u64(w, "tuning_rev", g.tuning_rev);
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
    kv_int(w, "count", RUMBLE_CUE_COUNT);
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
        /* peak output at gameplay gain 1.00 for each ALBW Rumble Strength level */
        jw_key(w, "tiers");
        json_tiers(w, &g.edited[c], 1.0f);
        jw_key(w, "stock_tiers");
        json_tiers(w, st, 1.0f);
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

/* ---- effect-sound observer views */
static int cal_sfx_label_ok(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (!n || n >= RMH_SFX_LABEL_MAX) return 0;
    for (size_t i = 0; i < n; i++)
        if (!isalnum((unsigned char)s[i]) && s[i] != '_') return 0;
    return 1;
}

static const CalSfxSample *cal_sfx_sample(const char *label) {
    for (int i = 0; i < CAL_SFX_N; i++)
        if (!strcmp(CAL_SFX[i].label, label)) return &CAL_SFX[i];
    return NULL;
}

/* keys of one label's live classification (rumble_hooks_sfx_match), inside an open object */
static void json_sfx_match(JW *w, const char *label, int full) {
    float gain = 0.0f;
    int cue = rumble_hooks_sfx_match(label, &gain);
    const CalSfxSample *sm = cal_sfx_sample(label);
    kv_str(w, "label", label);
    kv_bool(w, "matched", cue >= 0);
    if (cue >= 0) {
        kv_int(w, "cue", cue);
        kv_str(w, "cue_name", CUE_NAMES[cue]);
    } else {
        jw_key(w, "cue"), jw_null(w);
        jw_key(w, "cue_name"), jw_null(w);
    }
    kv_r(w, "gain", gain);
    kv_str(w, "note", sm ? sm->note : "");
    if (!full) return;
    if (cue >= 0) {
        const RumblePreset *p = cal_cue_preset((RumbleCue)cue, g.hooks_use_edited);
        CalChain c = cal_chain(p, gain, rumble_get_master());
        jw_key(w, "chain");
        json_chain(w, &c);
        jw_key(w, "tiers");
        json_tiers(w, p, gain);
        char rule[120];
        snprintf(rule, sizeof rule, "category %s cooldown %.0f ms", cal_cat_name(p->cat), (double)p->cooldown_ms);
        kv_str(w, "rule", rule);
    } else {
        kv_str(w, "rule", "ignored: on the denylist, or no allowlist prefix matches (default deny)");
    }
}

static void json_sfx_samples(JW *w) {
    jw_arr(w);
    for (int i = 0; i < CAL_SFX_N; i++) {
        jw_obj(w);
        json_sfx_match(w, CAL_SFX[i].label, 0);
        kv_bool(w, "expect_allow", CAL_SFX[i].allow);
        jw_end(w);
    }
    jw_end_arr(w);
}

#define CAL_SFX_SOURCE                                                                                            \
    "native/sdk/rumble_sfx.c wraps func_0040A7EC (effect-sound start) and passes the label to "                  \
    "rumble_hooks_sfx_name(): a lock-free queue of RMH_SFX_Q_CAP labels, drained once per frame by "               \
    "rumble_hooks_observe() after the player and quake observers. rumble_hooks_sfx_match() is default-deny: the " \
    "denylist first, then the first matching SE_* prefix. Labels queued without a player or during the grace "   \
    "window are discarded."

static void api_sfx(JW *w, const char *preview) {
    RumbleHooksStats s;
    rumble_hooks_stats(&s);
    jw_obj(w);
    kv_bool(w, "ok", 1);
    kv_str(w, "source", CAL_SFX_SOURCE);
    kv_int(w, "queue_cap", RMH_SFX_Q_CAP);
    kv_int(w, "label_max", RMH_SFX_LABEL_MAX - 1);
    kv_u64(w, "sfx_cues", s.sfx_cues);
    kv_u64(w, "sfx_dropped", s.sfx_dropped);
    if (preview) {
        jw_key(w, "preview");
        jw_obj(w);
        json_sfx_match(w, preview, 1);
        jw_end(w);
    }
    jw_key(w, "samples");
    json_sfx_samples(w);
    jw_end(w);
}

/* ---- damage feathering views */
static const CalDamageRow *cal_damage_row(const char *key) {
    if (!key) return NULL;
    if (!strcmp(key, "auto")) key = "hp_only";
    for (int i = 0; i < CAL_DAMAGE_ROW_N; i++)
        if (!strcmp(key, CAL_DAMAGE_ROWS[i].key)) return &CAL_DAMAGE_ROWS[i];
    return NULL;
}

/* the kind the feathering formula is asked for: the HP-only row follows the size of the drop */
static int cal_damage_row_kind(const CalDamageRow *row, int qh) {
    if (row->kind != RUMBLE_HIT_NONE) return row->kind;
    return qh >= RMH_HEAVY_DROP ? RUMBLE_HIT_HEAVY : RUMBLE_HIT_LIGHT;
}

/* one cell: the row's damage action entered and qh quarter hearts lost in the SAME frame, as the
 * real observer resolves it (the HP drop's kind can outrank the action's) */
static void json_damage_cell(JW *w, const CalDamageRow *row, int qh, int full) {
    CalPred pr;
    cal_predict(row->action, qh, NULL, 0, 0.0f, 0, &pr);
    int kind = cal_damage_row_kind(row, qh);
    jw_obj(w);
    kv_int(w, "quarter_hearts", qh);
    kv_r(w, "hearts", qh / 4.0);
    kv_str(w, "resolved_kind", HIT_NAMES[pr.resolved_kind]);
    if (pr.n) {
        kv_int(w, "cue", pr.src[0].cue);
        kv_str(w, "cue_name", CUE_NAMES[pr.src[0].cue]);
        kv_r(w, "gain", pr.src[0].gain);
    } else {
        jw_key(w, "cue"), jw_null(w);
        jw_key(w, "cue_name"), jw_null(w);
        kv_r(w, "gain", 0.0);
    }
    /* the formula alone for the row's own kind: differs from "gain" where the HP drop outranks it */
    kv_r(w, "kind_gain", rumble_hooks_damage_gain(kind, qh));
    kv_bool(w, "reachable", pr.resolved_kind == kind);
    if (full) json_pred(w, &pr);
    else {
        jw_key(w, "tiers");
        jw_arr(w);
        for (int i = 0; i < RUMBLE_LEVEL_COUNT; i++) {
            CalChain c = cal_pred_chain(&pr, rumble_level_gain(i));
            json_tier(w, i, &c);
        }
        jw_end_arr(w);
    }
    jw_end(w);
}

static void json_damage_matrix(JW *w) {
    jw_obj(w);
    jw_key(w, "quarter_hearts");
    jw_arr(w);
    for (int i = 0; i < CAL_FEATHER_N; i++) jw_int(w, CAL_FEATHER_QH[i]);
    jw_end_arr(w);
    jw_key(w, "hearts");
    jw_arr(w);
    for (int i = 0; i < CAL_FEATHER_N; i++) jw_str(w, CAL_FEATHER_HEARTS[i]);
    jw_end_arr(w);
    jw_key(w, "levels");
    jw_arr(w);
    for (int i = 0; i < RUMBLE_LEVEL_COUNT; i++) {
        jw_obj(w);
        kv_str(w, "name", LEVEL_TITLES[i]);
        kv_int(w, "percent", (int)lrintf(rumble_level_gain(i) * 100.0f));
        jw_end(w);
    }
    jw_end_arr(w);
    jw_key(w, "rows");
    jw_arr(w);
    for (int r = 0; r < CAL_DAMAGE_MATRIX_ROWS; r++) {
        const CalDamageRow *row = &CAL_DAMAGE_ROWS[r];
        jw_obj(w);
        kv_str(w, "kind", row->key);
        kv_str(w, "label", row->label);
        kv_int(w, "action", row->action);
        kv_str(w, "hit_kind", HIT_NAMES[row->kind]);
        kv_r(w, "fallback_gain", row->kind != RUMBLE_HIT_NONE ? rumble_hooks_damage_gain(row->kind, 0) : 0.0);
        jw_key(w, "cells");
        jw_arr(w);
        for (int i = 0; i < CAL_FEATHER_N; i++) json_damage_cell(w, row, CAL_FEATHER_QH[i], 0);
        jw_end_arr(w);
        jw_end(w);
    }
    jw_end_arr(w);
    jw_end(w);
}

/* in words: what one damage test does */
static void cal_damage_expect(const CalDamageRow *row, int qh, int lag, int direct, char *b, size_t n) {
    b[0] = 0;
    int ak = row->action >= 0 ? rumble_hooks_action_hit_kind(row->action) : RUMBLE_HIT_NONE;
    int hk = qh > 0 ? (qh >= RMH_HEAVY_DROP ? RUMBLE_HIT_HEAVY : RUMBLE_HIT_LIGHT) : RUMBLE_HIT_NONE;
    if (direct) {
        int kind = cal_damage_row_kind(row, qh);
        cal_appendf(b, n, "direct: rumble_play_cue(%s, rumble_hooks_damage_gain(%s, %d) = %.2f); the observer, its merge "
                          "window and the simulated HP are not involved",
                    CUE_NAMES[cal_kind_cue(kind, 0)], HIT_NAMES[kind], qh, (double)rumble_hooks_damage_gain(kind, qh));
        return;
    }
    if (lag <= 0 || ak == RUMBLE_HIT_NONE || hk == RUMBLE_HIT_NONE) {
        int best = cal_resolve_kind(ak, hk);
        if (best == RUMBLE_HIT_NONE) {
            cal_appendf(b, n, "nothing fires: no damage action and no HP drop");
            return;
        }
        cal_appendf(b, n, "%s x %.2f", CUE_NAMES[cal_kind_cue(best, 0)], (double)rumble_hooks_damage_gain(best, qh));
        if (ak == RUMBLE_HIT_ELEMENT && hk == RUMBLE_HIT_LIGHT)
            cal_appendf(b, n, ": the Element damage action keeps a Light-sized HP drop (feathered by the Element curve)");
        else if (ak != RUMBLE_HIT_NONE && hk > ak)
            cal_appendf(b, n, ": the HP drop's %s kind outranks the %s damage action", HIT_NAMES[hk], HIT_NAMES[ak]);
        else if (hk == RUMBLE_HIT_NONE && best != RUMBLE_HIT_GUARD)
            cal_appendf(b, n, " (fallback gain: no HP drop in the action's frame)");
        else if (ak == RUMBLE_HIT_NONE)
            cal_appendf(b, n, ": HP drop only, %s", hk == RUMBLE_HIT_HEAVY ? ">= RMH_HEAVY_DROP = Heavy" : "< RMH_HEAVY_DROP = Light");
        return;
    }
    cal_appendf(b, n, "%s x %.2f at the action (fallback gain: the HP has not dropped yet); ",
                CUE_NAMES[cal_kind_cue(ak, 0)], (double)rumble_hooks_damage_gain(ak, 0));
    const char *hc = CUE_NAMES[cal_kind_cue(hk, 0)];
    double hg = (double)rumble_hooks_damage_gain(hk, qh);
    if ((float)lag >= RMH_MERGE_MS)
        cal_appendf(b, n, "the HP drop %d ms later is outside RMH_MERGE_MS: a separate %s x %.2f hit", lag, hc, hg);
    else if (ak == RUMBLE_HIT_ELEMENT && hk == RUMBLE_HIT_LIGHT)
        cal_appendf(b, n, "the Light-sized HP drop %d ms later is the same Element hit (inside RMH_MERGE_MS): HIT_ELEMENT is "
                          "replayed at the feathered %.2f and not counted again; the mixer keeps the larger of the two gains",
                    lag, (double)rumble_hooks_damage_gain(RUMBLE_HIT_ELEMENT, qh));
    else if (hk > ak)
        cal_appendf(b, n, "the HP drop %d ms later is a stronger kind inside RMH_MERGE_MS: %s x %.2f fires as an upgrade", lag,
                    hc, hg);
    else if (hk == ak)
        cal_appendf(b, n, "the HP drop %d ms later is the same hit (inside RMH_MERGE_MS): %s is replayed at the feathered "
                          "%.2f and not counted again; the mixer keeps the larger of the two gains",
                    lag, hc, hg);
    else
        cal_appendf(b, n, "the HP drop %d ms later is a weaker kind inside RMH_MERGE_MS: swallowed", lag);
}

static void api_damage(JW *w, const CalDamageRow *preview, int preview_qh) {
    jw_obj(w);
    kv_bool(w, "ok", 1);
    kv_str(w, "source", "rumble_hooks_damage_gain(hit_kind, quarter_hearts) and rmh_hit() in native/platform/rumble_hooks.c");
    jw_key(w, "formulas");
    jw_obj(w);
    kv_str(w, "light", "0.40 + 0.60 x clamp01((quarter_hearts - 1) / 6); 0.75 without an HP drop");
    kv_str(w, "heavy", "0.55 + 0.45 x clamp01((quarter_hearts - 2) / 14); 0.75 without an HP drop");
    kv_str(w, "element", "0.55 + 0.45 x clamp01((quarter_hearts - 1) / 7); 0.85 without an HP drop");
    kv_str(w, "guard", "1.00 (not feathered)");
    jw_end(w);
    jw_key(w, "rules");
    jw_arr(w);
    jw_str(w, "An HP drop is Light below RMH_HEAVY_DROP quarter hearts and Heavy from there. A Light or Heavy damage "
              "action takes the larger of its own kind and the HP drop's kind (Light < Heavy).");
    jw_str(w, "An Element damage action (shock, fire, ice) stays HIT_ELEMENT when its HP drop is Light-sized, whether the "
              "drop lands in the same frame or up to RMH_MERGE_MS later, and is feathered by the Element curve. Only a "
              "drop of 2 hearts or more turns it into HIT_HEAVY. Without an HP drop it plays at the 0.85 fallback.");
    jw_str(w, "A shield block (Guard) that still costs HP plays the HP drop's kind instead of GUARD.");
    jw_str(w, "A Light hit of 2 hearts or more is always resolved as Heavy, so the top of the Light curve is not reached "
              "through the observer.");
    jw_str(w, "The feathered gain needs the HP drop in the action's frame. If the HP drops a frame or more later, the "
              "action fires first at the fallback gain and the feathered replay cannot lower it.");
    jw_end_arr(w);
    kv_int(w, "RMH_HEAVY_DROP", RMH_HEAVY_DROP);
    kv_r(w, "RMH_MERGE_MS", RMH_MERGE_MS);
    kv_int(w, "hp", g.sample.hp);
    kv_int(w, "hp_max", g.hp_max);
    kv_bool(w, "use_edited", g.hooks_use_edited);
    jw_key(w, "kinds");
    jw_arr(w);
    for (int i = 0; i < CAL_DAMAGE_ROW_N; i++) {
        jw_obj(w);
        kv_str(w, "kind", CAL_DAMAGE_ROWS[i].key);
        kv_str(w, "label", CAL_DAMAGE_ROWS[i].label);
        jw_end(w);
    }
    jw_end_arr(w);
    if (preview) {
        jw_key(w, "preview");
        json_damage_cell(w, preview, preview_qh, 1);
    }
    jw_key(w, "matrix");
    json_damage_matrix(w);
    jw_end(w);
}

/* ---- gameplay moments */
static const CalMoment *cal_moment_find(const char *id) {
    for (int i = 0; id && i < CAL_MOMENT_N; i++)
        if (!strcmp(CAL_MOMENTS[i].id, id)) return &CAL_MOMENTS[i];
    return NULL;
}

static void json_moment_pred(JW *w, const CalMoment *m, const CalPred *pr) {
    jw_obj(w);
    kv_str(w, "id", m->id);
    kv_str(w, "group", m->group);
    kv_str(w, "title", m->title);
    kv_str(w, "note", m->note);
    jw_key(w, "stimuli");
    jw_obj(w);
    if (m->action >= 0) {
        const CalAction *ca = cal_action_find(m->action);
        char hex[8];
        snprintf(hex, sizeof hex, "0x%02X", (unsigned)m->action);
        kv_int(w, "action", m->action);
        kv_str(w, "action_hex", hex);
        kv_str(w, "state", ca ? ca->state : "");
    }
    if (m->hp == CAL_HP_KO) kv_bool(w, "ko", 1);
    else if (m->hp == CAL_HP_LOW_HOLD) {
        /* no drop: the HP is held at 1 heart; the heartbeat needs its switch on */
        kv_int(w, "low_hp", CAL_LOW_HP_QH);
        kv_int(w, "low_hp_max", g.hp_max);
        kv_bool(w, "low_hp_enabled", rumble_hooks_get_low_hp());
    } else if (m->hp > 0) kv_int(w, "quarter_hearts", m->hp);
    if (m->sfx) kv_str(w, "sfx", m->sfx);
    if (m->quake_p1 > 0) {
        kv_int(w, "quake_preset", m->quake_p1 - 1);
        kv_str(w, "quake_site", CAL_QUAKE_SITES[m->quake_p1 - 1]);
    }
    if (m->qhold_ms > 0) {
        kv_r(w, "quake_level", m->qlevel);
        kv_int(w, "quake_hold_ms", m->qhold_ms);
    }
    jw_end(w);
    json_pred(w, pr);
    jw_end(w);
}

static void json_moment(JW *w, const CalMoment *m) {
    CalPred pr;
    cal_moment_predict(m, &pr);
    json_moment_pred(w, m, &pr);
}

static void api_moments(JW *w) {
    jw_obj(w);
    kv_bool(w, "ok", 1);
    kv_int(w, "count", CAL_MOMENT_N);
    kv_u64(w, "tuning_rev", g.tuning_rev);
    kv_bool(w, "use_edited", g.hooks_use_edited);
    jw_key(w, "groups");
    jw_arr(w);
    for (int i = 0; i < CAL_MOMENT_N; i++)
        if (!i || strcmp(CAL_MOMENTS[i].group, CAL_MOMENTS[i - 1].group)) jw_str(w, CAL_MOMENTS[i].group);
    jw_end_arr(w);
    jw_key(w, "moments");
    jw_arr(w);
    for (int i = 0; i < CAL_MOMENT_N; i++) json_moment(w, &CAL_MOMENTS[i]);
    jw_end_arr(w);
    jw_end(w);
}

static void json_quake_presets(JW *w) {
    jw_arr(w);
    for (int i = 0; i < CAL_QUAKE_PRESETS; i++) {
        jw_obj(w);
        kv_int(w, "preset", i);
        kv_r(w, "amp", g.q_amp[i]);
        kv_int(w, "frames", g.q_frames[i]);
        kv_r(w, "level", cal_quake_preset_level(i));
        kv_int(w, "ms", (int)lrint(g.q_frames[i] * CAL_GAME_FRAME_MS));
        kv_str(w, "site", CAL_QUAKE_SITES[i]);
        jw_end(w);
    }
    jw_end_arr(w);
}

static void api_triggers(JW *w) {
    jw_obj(w);
    kv_bool(w, "ok", 1);
    kv_int(w, "count", CAL_ACTION_N);
    kv_str(w, "source",
           "native/platform/rumble_hooks.c (player action enum; rumble_hooks_action_hit_kind / _is_death / "
           "_action_event_cue)");
    kv_str(w, "action_source",
           "*(s16 *)(*(u32 *)(*data_0070FB60 + 0x14) + 0x42): PlayerData +0x14 action object, +0x42 action id "
           "(rows of data_007111A8, 178 rows)");
    jw_key(w, "actions");
    jw_arr(w);
    for (int i = 0; i < CAL_ACTION_N; i++) {
        const CalAction *a = &CAL_ACTIONS[i];
        char hex[8];
        snprintf(hex, sizeof hex, "0x%02X", (unsigned)a->id);
        float lgain = 0.0f;
        int lcue = rumble_hooks_action_event_cue(a->id, &lgain);
        int cue = a->ev_cue >= 0 ? a->ev_cue : cal_kind_cue(a->kind, a->death);
        jw_obj(w);
        kv_int(w, "id", a->id);
        kv_str(w, "hex", hex);
        kv_str(w, "state", a->state);
        kv_str(w, "ident", a->ident);
        kv_str(w, "group", cal_action_group(a));
        kv_str(w, "hit_kind", a->death ? "Death" : HIT_NAMES[a->kind]);
        kv_int(w, "live_hit_kind", rumble_hooks_action_hit_kind(a->id));
        kv_bool(w, "live_is_death", rumble_hooks_action_is_death(a->id));
        kv_int(w, "live_event_cue", lcue);
        kv_r(w, "live_event_gain", lgain);
        if (cue >= 0) kv_str(w, "cue", CUE_NAMES[cue]);
        else jw_key(w, "cue"), jw_null(w);
        /* gain with no HP drop in the frame: the feathering fallback for hits, the table gain for events */
        kv_r(w, "gain", a->death ? 1.0 : a->ev_cue >= 0 ? a->ev_gain : rumble_hooks_damage_gain(a->kind, 0));
        kv_str(w, "note", a->note);
        jw_end(w);
    }
    jw_end_arr(w);
    jw_key(w, "hp_rules");
    jw_obj(w);
    kv_int(w, "RMH_HEAVY_DROP", RMH_HEAVY_DROP);
    kv_str(w, "light", "HP drop < RMH_HEAVY_DROP quarter hearts (< 2 hearts) -> HIT_LIGHT");
    kv_str(w, "heavy", "HP drop >= RMH_HEAVY_DROP quarter hearts (>= 2 hearts at once) -> HIT_HEAVY");
    kv_str(w, "death",
           "HP reaching 0 -> DEATH, once per KO: the latch holds while the HP stays at 0 and clears when the HP rises "
           "above 0 again, or when a non-death, non-Resurge action is entered with the HP above 0 (or unknown). A second "
           "HP-only KO after a revive therefore fires again");
    kv_str(w, "merge",
           "an action hit and its HP drop within RMH_MERGE_MS merge (the stronger wins; an Element hit keeps a "
           "Light-sized HP drop and stays HIT_ELEMENT)");
    kv_str(w, "low_hp",
           "opt-in Low-HP heartbeat: LOW_HP x 1.00 every RMH_LOW_HP_INTERVAL_MS while 0 < HP <= the threshold for the "
           "max HP; muted while KO'd, in damage rows, stage transitions (0x58..0x60), the item-get demo (0x7C), "
           "dialogue / cutscene rows (0x91..0x97) and for RMH_LOW_HP_POST_HIT_MS after a hit; see /api/hook/low_hp");
    kv_str(w, "feather",
           "the gain of a hit is rumble_hooks_damage_gain(kind, quarter hearts lost in that frame); see /api/damage");
    kv_str(w, "albw_status",
           "live in ALBW: albw_rumble_player_hp() (rumble_hooks.c) reads the u8 at *(*data_0070FB60 + 0x10) + 0x598 "
           "every frame; the max-HP byte at +0x599 must be 0x0C..0x50 and HP <= max, else it reports unknown (-1). "
           "This tool writes those bytes into a fake guest image, so the value below is the real probe's reading.");
    kv_int(w, "probe_value", albw_rumble_player_hp());
    kv_int(w, "probe_max_value", albw_rumble_player_max_hp());
    jw_end(w);
    jw_key(w, "low_hp");
    json_low_hp(w, 1);
    jw_key(w, "quake_rules");
    jw_obj(w);
    kv_r(w, "RMH_QUAKE_MIN", RMH_QUAKE_MIN);
    kv_r(w, "RMH_QUAKE_IMPULSE_RISE", RMH_QUAKE_IMPULSE_RISE);
    kv_r(w, "RMH_QUAKE_IMPULSE_LEVEL", RMH_QUAKE_IMPULSE_LEVEL);
    kv_r(w, "RMH_QUAKE_TREMOR_LEVEL", RMH_QUAKE_TREMOR_LEVEL);
    kv_r(w, "RMH_QUAKE_TREMOR_HOLD_MS", RMH_QUAKE_TREMOR_HOLD_MS);
    kv_r(w, "RMH_QUAKE_TREMOR_MAX_MS", RMH_QUAKE_TREMOR_MAX_MS);
    kv_r(w, "RMH_PUSH_TREMOR_MIN_MS", RMH_PUSH_TREMOR_MIN_MS);
    kv_r(w, "RMH_QUAKE_AMP_REF", RMH_QUAKE_AMP_REF);
    kv_str(w, "poll",
           "albw_camera_quake_level() each frame: < 0.15 noise; a rise >= 0.15 in one frame to >= 0.2 -> QUAKE_IMPULSE "
           "at gain = level (suppressed during damage actions 0x0B..0x29 / 0x6A and for RMH_MERGE_MS after a hit); "
           ">= 0.3 held 250 ms -> QUAKE_TREMOR, which stops below 0.15 or exactly RMH_QUAKE_TREMOR_MAX_MS after it "
           "started, and does not restart until the level has dropped below 0.15");
    kv_str(w, "push",
           "rumble_hooks_camera_quake(magnitude, duration_ms): < 0.15 filtered; else QUAKE_IMPULSE at gain magnitude; "
           "duration > 400 ms adds a QUAKE_TREMOR at 0.8 x magnitude for the duration (max 4 s). No call site in the "
           "game; a live polled level of 0 stops a pushed tremor on the next frame, so this tool takes the polled "
           "source offline while you audition a push");
    kv_str(w, "albw_status",
           "live in ALBW: albw_camera_quake_level() (rumble_hooks.c) reads the CameraQuake at "
           "*(*(*data_00708998 + 0x18) + 0x184) every frame: level = max over the two slots of |amplitude| x "
           "remaining / total frames, divided by RMH_QUAKE_AMP_REF. This tool writes the slots into a fake guest "
           "image, so the value below is the real probe's reading.");
    kv_r(w, "probe_value", albw_camera_quake_level());
    kv_str(w, "preset_note",
           "Preset amplitudes and frame counts are ROM data that is not in the source tree (rumble_hooks.c only "
           "states the range 0.10..0.90). The values here are assumptions you can edit; call sites are from the "
           "Wave 3C trigger audit.");
    jw_key(w, "presets");
    json_quake_presets(w);
    jw_end(w);
    jw_key(w, "sfx");
    jw_obj(w);
    kv_str(w, "source", CAL_SFX_SOURCE);
    jw_key(w, "samples");
    json_sfx_samples(w);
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

/* ================================================================== API: handlers */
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

/* strength, curve, presets or quake assumptions changed: the UI refetches its computed views */
static void cal_tuning_changed(void) { g.tuning_rev++; }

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
            return api_fail(e, 400, "each batch entry needs a unique cue (0..%d or a name) and a preset", RUMBLE_CUE_COUNT - 1);
        if (cal_preset_apply(d, preset, &staged[cue], e)) return -1;
        seen |= 1u << cue;
    }
    if (!seen && floors < 0) return api_fail(e, 400, "empty preset batch");
    float lo = g.floor_lo, hi = g.floor_hi, gamma = g.gamma;
    if (floors >= 0 && cal_parse_floors(d, floors, &lo, &hi, &gamma, e)) return -1;
    memcpy(g.edited, staged, sizeof staged);
    g.floor_lo = lo, g.floor_hi = hi, g.gamma = gamma;
    cal_apply_floors();
    cal_tuning_changed();
    cal_ev("config", "preset batch imported");
    jw_obj(w);
    kv_bool(w, "ok", 1);
    jw_end(w);
    return 0;
}

/* the cues rumble_hooks.c asked for during the last cal_fire_frame() */
static void json_fired(JW *w) {
    jw_key(w, "fired");
    jw_arr(w);
    for (int i = 0; i < g.cap_n; i++) {
        int cue = g.cap[i].cue;
        jw_obj(w);
        kv_int(w, "cue", cue);
        kv_str(w, "cue_name", cue >= 0 && cue < RUMBLE_CUE_COUNT ? CUE_NAMES[cue] : "?");
        kv_r(w, "gain", g.cap[i].gain);
        kv_str(w, "outcome", cal_outcome_name(g.cap[i].outcome));
        kv_bool(w, "played", g.cap[i].outcome != CAL_OUT_REJECT);
        jw_end(w);
    }
    jw_end_arr(w);
    kv_str(w, "last_reason", g.cap_n ? g.last_reason : "");
}

/* after a fired frame: release the action after hold_ms and / or end a held quake level */
static void cal_followup(const char *id, int action, int hold_ms, int qhold_ms) {
    if (action < 0 && qhold_ms <= 0) return;
    cal_custom_begin(id, "");
    if (qhold_ms > 0 && (action < 0 || qhold_ms <= hold_ms)) cal_custom_add((float)qhold_ms, -1, 0, NULL, 0, 1.0f);
    if (action >= 0) cal_custom_add((float)hold_ms, CAL_NEUTRAL_ACTION, 0, NULL, 0, 0.0f);
    if (qhold_ms > 0 && action >= 0 && qhold_ms > hold_ms) cal_custom_add((float)qhold_ms, -1, 0, NULL, 0, 1.0f);
    cal_script_start(&g.custom_sc, 1);
}

static int api_strength_post(const JDoc *d, int root, JW *w, ApiErr *e) {
    double v;
    int r, have = 0, iv;
    float master = rumble_get_master(), sustain = rumble_get_sustain();
    if ((r = jenum(d, root, "level", LEVEL_NAMES, RUMBLE_LEVEL_COUNT, &iv)) != 0) {
        if (r < 0) return api_fail(e, 400, "level must be 0..3 or off|low|medium|high");
        master = rumble_level_gain(iv);
        have++;
    }
    if ((r = jnum(d, root, "percent", &v)) != 0) {
        if (r < 0 || !(v >= 0 && v <= 100)) return api_fail(e, 400, "percent must be 0..100");
        master = (float)(v / 100.0);
        have++;
    }
    if ((r = jnum(d, root, "master", &v)) != 0) {
        if (r < 0 || !(v >= 0 && v <= 1)) return api_fail(e, 400, "master must be 0..1");
        master = (float)v;
        have++;
    }
    if (have > 1) return api_fail(e, 400, "pass only one of level, percent, master");
    int have_s = 0;
    if ((r = jnum(d, root, "sustain_percent", &v)) != 0) {
        if (r < 0 || !(v >= 0 && v <= 100)) return api_fail(e, 400, "sustain_percent must be 0..100");
        sustain = (float)(v / 100.0);
        have_s++;
    }
    if ((r = jnum(d, root, "sustain", &v)) != 0) {
        if (r < 0 || !(v >= 0 && v <= 1)) return api_fail(e, 400, "sustain must be 0..1");
        sustain = (float)v;
        have_s++;
    }
    if (have_s > 1) return api_fail(e, 400, "pass only one of sustain, sustain_percent");
    if (!have && !have_s) return api_fail(e, 400, "pass level, percent or master, and / or sustain or sustain_percent");
    if (have && rumble_master_locked() && fabsf(master - rumble_get_master()) > 1e-6f)
        return api_fail(e, 409, "ALBW Rumble Strength is locked by the ALBW_RUMBLE environment variable");
    if (have) rumble_set_master(master);
    if (have_s) rumble_set_sustain(sustain);
    cal_tuning_changed();
    int level = cal_master_level();
    cal_ev("config", "ALBW Rumble Strength %s %.0f%%, Sustain %.0f%%", level >= 0 ? LEVEL_TITLES[level] : "custom",
           (double)rumble_get_master() * 100.0, (double)rumble_get_sustain() * 100.0);
    jw_obj(w);
    kv_bool(w, "ok", 1);
    jw_key(w, "strength");
    json_strength(w);
    jw_end(w);
    return 0;
}

static int api_damage_post(const JDoc *d, int root, JW *w, ApiErr *e) {
    static const char *const VIA[] = {"observe", "direct"};
    double v;
    int r, via = 0, qh = 4, lag = 0, stair = 0;
    const CalDamageRow *row = cal_damage_row(jstr(d, root, "kind"));
    if (!row) return api_fail(e, 400, "kind must be light, heavy, element, hp_only (or auto) or guard");
    if ((r = jnum(d, root, "quarter_hearts", &v)) != 0) {
        if (r < 0 || v != floor(v) || v < 0 || v > CAL_HP_MAX_MAX) return api_fail(e, 400, "quarter_hearts must be an integer 0..%d", CAL_HP_MAX_MAX);
        qh = (int)v;
    } else if (row->kind == RUMBLE_HIT_GUARD) qh = 0;
    if ((r = jenum(d, root, "via", VIA, 2, &via)) < 0) return api_fail(e, 400, "via must be \"observe\" or \"direct\"");
    if ((r = jnum(d, root, "hp_lag_ms", &v)) != 0) {
        if (r < 0 || v != floor(v) || v < 0 || v > 2000) return api_fail(e, 400, "hp_lag_ms must be an integer 0..2000");
        lag = (int)v;
    }
    if ((r = jnum(d, root, "staircase", &v)) != 0) {
        if (r < 0) return api_fail(e, 400, "staircase must be a bool");
        stair = v != 0;
    }
    if (stair && (via || lag)) return api_fail(e, 400, "staircase runs through the observer with no HP lag");
    if (via && lag) return api_fail(e, 400, "hp_lag_ms needs via \"observe\"");
    if (!stair && row->action < 0 && qh < 1) return api_fail(e, 400, "hp_only needs quarter_hearts >= 1");
    if (g.raw_active) cal_raw_stop(via ? "cue played" : "hook simulation");

    if (stair) {
        cal_sim_arm();
        if (g.hp_max <= CAL_FEATHER_QH[CAL_FEATHER_N - 1])
            cal_hp_max_apply(20, 0);
        cal_staircase_script(row);
        cal_script_start(&g.custom_sc, 0);
        jw_obj(w);
        kv_bool(w, "ok", 1);
        kv_str(w, "kind", row->key);
        kv_bool(w, "staircase", 1);
        kv_r(w, "gap_ms", CAL_STAIR_GAP_MS);
        kv_str(w, "expect", g.custom_sc.expect);
        jw_key(w, "steps");
        jw_arr(w);
        for (int i = 0; i < CAL_FEATHER_N; i++) {
            CalPred pr;
            cal_predict(row->action, CAL_FEATHER_QH[i], NULL, 0, 0.0f, 0, &pr);
            CalChain c = cal_pred_chain(&pr, rumble_get_master());
            jw_obj(w);
            kv_r(w, "at_ms", 100.0 + i * (double)CAL_STAIR_GAP_MS);
            kv_int(w, "quarter_hearts", CAL_FEATHER_QH[i]);
            kv_str(w, "hearts", CAL_FEATHER_HEARTS[i]);
            kv_str(w, "cue_name", CUE_NAMES[pr.src[0].cue]);
            kv_r(w, "gain", pr.src[0].gain);
            jw_key(w, "chain");
            json_chain(w, &c);
            jw_end(w);
        }
        jw_end_arr(w);
        jw_end(w);
        return 0;
    }

    char expect[400];
    cal_damage_expect(row, qh, lag, via, expect, sizeof expect);
    int kind;
    float gain;
    const RumblePreset *p = NULL;
    if (via) {                                   /* the formula alone, straight to the cue router */
        kind = cal_damage_row_kind(row, qh);
        gain = rumble_hooks_damage_gain(kind, qh);
        g.cap_n = 0;
        cal_ev("hook", "direct damage test: %s", expect);
        cal_rumble_play_cue((RumbleCue)cal_kind_cue(kind, 0), gain);
        p = cal_cue_preset((RumbleCue)cal_kind_cue(kind, 0), g.hooks_use_edited);
    } else {
        CalPred pr;
        cal_predict(row->action, lag > 0 ? 0 : qh, NULL, 0, 0.0f, 0, &pr);
        kind = pr.resolved_kind;
        gain = pr.n ? pr.src[0].gain : 0.0f;
        if (pr.n) p = cal_cue_preset((RumbleCue)pr.src[0].cue, g.hooks_use_edited);
        if (lag > 0 && qh > 0) {
            cal_sim_arm();
            if (qh < CAL_HP_MAX_MAX && g.hp_max <= qh)
                cal_hp_max_apply(((qh / 4) + 1) * 4, 0);
            if (cal_hp_needs_refill(qh)) {
                SimStep pre = {0, -1, CAL_HP_REFILL, NULL, 0, 0.0f};
                cal_step_apply(&pre);
                cal_sim_observe(0.0f);
            }
        }
        cal_fire_frame(row->action, lag > 0 ? 0 : qh, NULL, 0, 0.0f);
        if (lag > 0 && qh > 0) {                 /* the HP drop arrives later; then release the action */
            cal_custom_begin("damage_hp_lag", expect);
            cal_custom_add((float)lag, -1, qh, NULL, 0, 0.0f);
            if (row->action >= 0) cal_custom_add((float)lag + 400.0f, CAL_NEUTRAL_ACTION, 0, NULL, 0, 0.0f);
            cal_script_start(&g.custom_sc, 1);
        } else {
            cal_followup("damage_release", row->action, 400, 0);
        }
    }
    jw_obj(w);
    kv_bool(w, "ok", 1);
    kv_str(w, "kind", row->key);
    kv_int(w, "quarter_hearts", qh);
    kv_r(w, "hearts", qh / 4.0);
    kv_str(w, "via", VIA[via]);
    kv_int(w, "hp_lag_ms", lag);
    kv_str(w, "resolved_kind", HIT_NAMES[kind]);
    if (p) kv_str(w, "cue_name", CUE_NAMES[cal_kind_cue(kind, 0)]);
    else jw_key(w, "cue_name"), jw_null(w);
    kv_r(w, "gain", gain);
    kv_r(w, "kind_gain", rumble_hooks_damage_gain(cal_damage_row_kind(row, qh), qh));
    kv_str(w, "expect", expect);
    if (p) {
        CalChain c = cal_chain(p, gain, rumble_get_master());
        jw_key(w, "chain");
        json_chain(w, &c);
        jw_key(w, "tiers");
        json_tiers(w, p, gain);
    }
    json_fired(w);
    kv_int(w, "hp", g.sample.hp);
    jw_end(w);
    return 0;
}

static int api_sfx_post(const JDoc *d, int root, JW *w, ApiErr *e) {
    double v = 0;
    const char *label = jstr(d, root, "label");
    if (!cal_sfx_label_ok(label))
        return api_fail(e, 400, "label must be 1..%d characters of A-Z a-z 0-9 _ (an effect-sound name such as SE_BombL_EXPLOSION)",
                        RMH_SFX_LABEL_MAX - 1);
    if (jnum(d, root, "preview", &v) < 0) return api_fail(e, 400, "preview must be a bool");
    int preview = v != 0;
    if (!preview) {
        if (g.raw_active) cal_raw_stop("hook simulation");
        cal_fire_frame(-1, 0, label, 0, 0.0f);
    }
    jw_obj(w);
    kv_bool(w, "ok", 1);
    json_sfx_match(w, label, 1);
    kv_bool(w, "preview", preview);
    if (!preview) json_fired(w);
    jw_end(w);
    return 0;
}

static int api_moment_post(const JDoc *d, int root, JW *w, ApiErr *e) {
    const char *id = jstr(d, root, "id");
    const CalMoment *m = cal_moment_find(id);
    if (!m) return api_fail(e, 400, "unknown moment id '%.60s' (GET /api/moments lists them)", id ? id : "");
    if (g.raw_active) cal_raw_stop("hook simulation");
    /* the card's prediction is taken BEFORE the frame is fired: for the Low-HP heartbeat the fired
     * pulse itself restarts the interval clock the prediction reads */
    CalPred pr;
    cal_moment_predict(m, &pr);
    cal_moment_fire(m);
    cal_followup(m->id, m->action, 400, m->qhold_ms);
    jw_obj(w);
    kv_bool(w, "ok", 1);
    jw_key(w, "moment");
    json_moment_pred(w, m, &pr);
    json_fired(w);
    jw_end(w);
    return 0;
}

/* /api/action (alias /api/hook/action): one player action row entered now, or a multi-step scenario */
static int api_action_post(const JDoc *d, int root, JW *w, ApiErr *e) {
    const char *sc = jstr(d, root, "scenario");
    if (sc) {
        const Scenario *chosen = NULL;
        for (int i = 0; i < CAL_SCENARIO_N; i++)
            if (!strcmp(sc, SCENARIOS[i].id)) chosen = &SCENARIOS[i];
        if (!chosen) return api_fail(e, 400, "unknown scenario '%.60s'", sc);
        if (g.raw_active) cal_raw_stop("hook simulation");
        float ff = 0.0f;
        if (chosen->grace_test) {
            cal_sim_reset();
            g.sim_active = 1;
            cal_ev("hook", "rumble_hooks_reset(): baseline + %.0f ms grace window restarted", (double)RMH_GRACE_MS);
        } else {
            ff = cal_sim_arm();
        }
        cal_script_start(chosen, 0);
        jw_obj(w);
        kv_bool(w, "ok", 1);
        kv_str(w, "scenario", chosen->id);
        kv_str(w, "expect", chosen->expect);
        kv_int(w, "steps", chosen->n);
        kv_num(w, "fast_forward_ms", ff);
        jw_end(w);
        return 0;
    }
    double a, hold = 400, qd = 0;
    if (jnum(d, root, "action", &a) <= 0 || a != floor(a) || a < 0 || a >= RMH_ACTION_COUNT)
        return api_fail(e, 400, "action (a player action row 0..%d, e.g. 11 or \"0x0B\") or scenario required",
                        RMH_ACTION_COUNT - 1);
    if (jnum(d, root, "hold_ms", &hold) < 0) return api_fail(e, 400, "hold_ms must be a number");
    hold = cal_clampd(hold, 20, 10000, 400);
    int rq = jnum(d, root, "quarter_hearts", &qd);
    if (rq < 0 || (rq > 0 && (qd != floor(qd) || qd < 0 || qd > g.hp_max)))
        return api_fail(e, 400, "quarter_hearts (HP lost in the same frame) must be an integer 0..%d", g.hp_max);
    const char *sfx = jstr(d, root, "sfx");
    if (jget(d, root, "sfx") >= 0 && !cal_sfx_label_ok(sfx)) return api_fail(e, 400, "sfx must be an effect-sound label");
    int action = (int)a;
    const CalAction *ca = cal_action_find(action);
    float ev_gain = 0.0f;
    int ev_cue = rumble_hooks_action_event_cue(action, &ev_gain);
    char hex[8];
    snprintf(hex, sizeof hex, "0x%02X", (unsigned)action);
    CalPred pr;
    cal_predict(action, (int)qd, sfx, 0, 0.0f, 0, &pr);
    if (g.raw_active) cal_raw_stop("hook simulation");
    cal_fire_frame(action, (int)qd, sfx, 0, 0.0f);
    cal_followup("action_release", action, (int)hold, 0);
    jw_obj(w);
    kv_bool(w, "ok", 1);
    kv_int(w, "action", action);
    kv_str(w, "hex", hex);
    kv_str(w, "state", ca ? ca->state : "untracked action row (never a cue)");
    kv_str(w, "group", ca ? cal_action_group(ca) : "Untracked");
    kv_str(w, "hit_kind", HIT_NAMES[rumble_hooks_action_hit_kind(action)]);
    kv_bool(w, "is_death", rumble_hooks_action_is_death(action));
    kv_int(w, "event_cue", ev_cue);
    kv_str(w, "event_cue_name", ev_cue >= 0 ? CUE_NAMES[ev_cue] : "");
    kv_r(w, "event_gain", ev_gain);
    kv_num(w, "hold_ms", hold);
    json_pred(w, &pr);
    json_fired(w);
    jw_end(w);
    return 0;
}

static int api_post(const char *path, const JDoc *d, int root, JW *w, ApiErr *e) {
    double v;
    int r;
    if (!strcmp(path, "/api/strength")) return api_strength_post(d, root, w, e);
    if (!strcmp(path, "/api/damage")) return api_damage_post(d, root, w, e);
    if (!strcmp(path, "/api/sfx")) return api_sfx_post(d, root, w, e);
    if (!strcmp(path, "/api/moment")) return api_moment_post(d, root, w, e);
    if (!strcmp(path, "/api/action") || !strcmp(path, "/api/hook/action")) return api_action_post(d, root, w, e);
    if (!strcmp(path, "/api/presets/update")) {
        int batch = jget(d, root, "batch");
        if (batch >= 0) return cal_import_presets(d, batch, jget(d, root, "floors"), w, e);
        int cue = cal_parse_cue(d, root, "cue");
        if (cue < 0) return api_fail(e, 400, "cue must be 0..%d or a cue name", RUMBLE_CUE_COUNT - 1);
        int obj = jget(d, root, "preset");
        if (obj < 0) obj = root;
        if (cal_preset_apply(d, obj, &g.edited[cue], e)) return -1;
        cal_tuning_changed();
        cal_ev("config", "edited preset %s updated%s", CUE_NAMES[cue],
               cal_presets_equal(&g.edited[cue], rumble_preset((RumbleCue)cue)) ? " (equals stock)" : "");
        jw_obj(w);
        kv_bool(w, "ok", 1);
        kv_int(w, "cue", cue);
        kv_bool(w, "modified", !cal_presets_equal(&g.edited[cue], rumble_preset((RumbleCue)cue)));
        jw_key(w, "edited");
        json_preset(w, &g.edited[cue]);
        jw_key(w, "tiers");
        json_tiers(w, &g.edited[cue], 1.0f);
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
            if (cue < 0) return api_fail(e, 400, "cue must be 0..%d, a cue name or \"all\"", RUMBLE_CUE_COUNT - 1);
            g.edited[cue] = *rumble_preset((RumbleCue)cue);
            cal_ev("config", "edited preset %s reset to stock", CUE_NAMES[cue]);
        }
        cal_tuning_changed();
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
            if (cue < 0)
                return api_fail(e, 400, "cue must be 0..%d or a cue name (or pass custom:{...})", RUMBLE_CUE_COUNT - 1);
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
        CalChain c = cal_chain(&p, (float)gain, rumble_get_master());
        jw_obj(w);
        kv_bool(w, "ok", h != 0);
        kv_u64(w, "handle", h);
        kv_str(w, "reason", g.last_reason);
        kv_str(w, "outcome", cal_outcome_name(g.last_outcome));
        kv_bool(w, "loop", p.loop);
        jw_key(w, "chain");
        json_chain(w, &c);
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
        if (changed) {
            cal_tuning_changed();
            cal_ev("config", "master %.2f%s sustain %.2f floors %.3f/%.3f gamma %.2f %s %d Hz hooks->%s",
                   (double)rumble_get_master(), rumble_master_locked() ? " (locked)" : "", (double)rumble_get_sustain(),
                   (double)g.floor_lo, (double)g.floor_hi, (double)g.gamma, g.paused ? "PAUSED" : "running", g.sim_hz,
                   g.hooks_use_edited ? "edited" : "stock");
        }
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
    if (!strcmp(path, "/api/hook/hp")) {
        double set = 0, delta = 0, zero = 0, unknown = 0, refill = 0, maxv = 0;
        int rs = jnum(d, root, "hp", &set), rd = jnum(d, root, "delta", &delta), ru = jnum(d, root, "unknown", &unknown);
        int rz = jnum(d, root, "to_zero", &zero), rf = jnum(d, root, "refill", &refill), rm = jnum(d, root, "max_hp", &maxv);
        if (rs < 0 || rd < 0 || rz < 0 || ru < 0 || rf < 0)
            return api_fail(e, 400, "hp / delta must be numbers; to_zero / refill / unknown must be bools");
        if (rm < 0 || (rm > 0 && (maxv != floor(maxv) || maxv < CAL_HP_MAX_MIN || maxv > CAL_HP_MAX_MAX || fmod(maxv, 4.0) != 0.0)))
            return api_fail(e, 400, "max_hp must be whole hearts in quarter hearts: %d..%d in steps of 4", CAL_HP_MAX_MIN,
                            CAL_HP_MAX_MAX);
        int hp_op = rs > 0 || rd > 0 || (rz > 0 && zero) || (ru > 0 && unknown) || (rf > 0 && refill);
        int new_max = rm > 0 ? (int)maxv : g.hp_max;
        if (!hp_op && rm <= 0)
            return api_fail(e, 400, "pass hp (set, quarter hearts), delta (quarter hearts to drop), to_zero, refill, unknown "
                                    "or max_hp");
        if (rs > 0 && (set != floor(set) || set < 0 || set > new_max))
            return api_fail(e, 400, "hp must be an integer 0..%d quarter hearts", new_max);
        if (rd > 0 && (delta != floor(delta) || delta < 0 || delta > new_max))
            return api_fail(e, 400, "delta must be an integer 0..%d quarter hearts", new_max);
        if (g.raw_active) cal_raw_stop("hook simulation");
        cal_sim_arm();
        g.cap_n = 0;
        cal_hp_max_apply(new_max, !hp_op);
        int before = g.sample.hp;
        if (!hp_op) {
            /* max_hp alone: nothing else to do */
        } else if (ru > 0 && unknown) {
            g.sample.hp = -1;
            cal_sim_observe(0.0f);
            cal_ev("hp", "HP source offline: the max-HP byte is invalid, so albw_rumble_player_hp() reports -1 (unknown)");
        } else {
            if (g.sample.hp < 0) {
                g.sample.hp = g.hp_max;
                cal_sim_observe(0.0f);          /* the HP source appearing is seen before the drop */
                cal_ev("hp", "HP source online at %d quarter hearts (appearing is not a drop)", g.sample.hp);
                before = g.sample.hp;
                g.cap_n = 0;
            }
            int target;
            if (rs > 0) target = (int)set;
            else if (rz > 0 && zero) target = 0;
            else if (rf > 0 && refill) target = g.hp_max;
            else target = before - (int)delta;
            if (target < 0) target = 0;
            g.sample.hp = target;
            cal_sim_observe(0.0f);
            int drop = before - target;
            cal_ev("hp", "HP byte %d -> %d (%s%d quarter hearts: %s)", before, target, drop >= 0 ? "-" : "+",
                   drop >= 0 ? drop : -drop,
                   drop <= 0 ? "no cue" : target == 0 ? "KO" : drop >= RMH_HEAVY_DROP ? "heavy" : "light");
        }
        jw_obj(w);
        kv_bool(w, "ok", 1);
        kv_int(w, "hp_before", before);
        kv_int(w, "hp", g.sample.hp);
        kv_int(w, "hp_max", g.hp_max);
        kv_int(w, "probe_player_hp", albw_rumble_player_hp());
        json_fired(w);
        kv_int(w, "probe_player_max_hp", albw_rumble_player_max_hp());
        jw_key(w, "low_hp");
        json_low_hp(w, 0);
        jw_end(w);
        return 0;
    }
    if (!strcmp(path, "/api/hook/low_hp")) {
        double en = 0;
        if (jnum(d, root, "enabled", &en) <= 0) return api_fail(e, 400, "enabled must be a bool");
        int was = rumble_hooks_get_low_hp();
        rumble_hooks_set_low_hp(en != 0);
        if (was != rumble_hooks_get_low_hp())
            cal_ev("config", "Low-HP heartbeat %s: rumble_hooks_set_low_hp(%d) (the game: Esc > Controls > Low-HP rumble, "
                             "layout.cfg rumble_low_hp)",
                   en != 0 ? "ON" : "off", en != 0);
        jw_obj(w);
        kv_bool(w, "ok", 1);
        jw_key(w, "low_hp");
        json_low_hp(w, 1);
        jw_end(w);
        return 0;
    }
    if (!strcmp(path, "/api/hook/quake")) {
        const char *mode = jstr(d, root, "mode");
        int fired = 0;
        if (!mode) return api_fail(e, 400, "mode must be \"push\", \"poll\" or \"preset\"");
        if (!strcmp(mode, "push")) {
            double mag = 0.5, dur = 0;
            if (jnum(d, root, "magnitude", &mag) < 0 || jnum(d, root, "duration_ms", &dur) < 0)
                return api_fail(e, 400, "magnitude / duration_ms must be numbers");
            dur = cal_clampd(dur, 0, 20000, 0);
            cal_raw_stop("hook simulation");
            cal_sim_arm();
            if (g.sample.quake >= 0.0f || g.qslot.active) {
                /* Take the polled source offline (no CameraMgr): a calm polled frame otherwise cuts off even a
                 * newly pushed tremor, exactly as the live probe does in the game. */
                g.sample.quake = 0.0f;
                memset(&g.qslot, 0, sizeof g.qslot);
                cal_sim_observe(0.0f);
                g.sample.quake = -1.0f;
                g.quake_release_at = -1.0;
                cal_ev("quake", "polled quake source offline for the push test (CameraMgr pointer = 0)");
            }
            g.cap_n = 0;
            cal_ev("quake", "rumble_hooks_camera_quake(%.2f, %.0f ms)", mag, dur);
            rumble_hooks_camera_quake((float)mag, (float)dur);
            cal_stats_log();
            fired = 1;
        } else if (!strcmp(mode, "poll")) {
            double level = 0, hold = 0, off = 0;
            if (jnum(d, root, "level", &level) < 0 || jnum(d, root, "hold_ms", &hold) < 0 ||
                jnum(d, root, "off", &off) < 0)
                return api_fail(e, 400, "level / hold_ms must be numbers");
            cal_raw_stop("hook simulation");
            cal_sim_arm();
            if (off) {
                g.sample.quake = -1.0f;
                memset(&g.qslot, 0, sizeof g.qslot);
                g.quake_release_at = -1.0;
                cal_ev("quake", "polled quake source offline: no CameraMgr, albw_camera_quake_level() reports -1");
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
        } else if (!strcmp(mode, "preset")) {
            double pr = -1, amp = 0, frames = 0, fire = 1, reset = 0;
            int ra = jnum(d, root, "amp", &amp), rfr = jnum(d, root, "frames", &frames);
            if (jnum(d, root, "reset", &reset) < 0 || jnum(d, root, "fire", &fire) < 0)
                return api_fail(e, 400, "reset / fire must be bools");
            if (reset) {
                for (int i = 0; i < CAL_QUAKE_PRESETS; i++) {
                    g.q_amp[i] = 0.10f + 0.10f * (float)i;
                    g.q_frames[i] = CAL_QUAKE_DEF_FRAMES;
                }
                cal_tuning_changed();
                cal_ev("quake", "camera quake preset assumptions reset (amp 0.10..0.90, %d frames)", CAL_QUAKE_DEF_FRAMES);
            } else {
                if (jnum(d, root, "preset", &pr) <= 0 || pr != floor(pr) || pr < 0 || pr >= CAL_QUAKE_PRESETS)
                    return api_fail(e, 400, "preset must be 0..%d", CAL_QUAKE_PRESETS - 1);
                if (ra < 0 || (ra > 0 && !(amp >= 0 && amp <= 2))) return api_fail(e, 400, "amp must be 0..2");
                if (rfr < 0 || (rfr > 0 && (frames != floor(frames) || frames < 1 || frames > 600)))
                    return api_fail(e, 400, "frames must be an integer 1..600");
                int pi = (int)pr;
                if (ra > 0) g.q_amp[pi] = (float)amp;
                if (rfr > 0) g.q_frames[pi] = (int)frames;
                if (ra > 0 || rfr > 0) {
                    cal_tuning_changed();
                    cal_ev("quake", "camera quake preset %d assumption: amp %.2f, %d frames", pi, (double)g.q_amp[pi],
                           g.q_frames[pi]);
                }
                if (fire) {
                    cal_raw_stop("hook simulation");
                    cal_fire_frame(-1, 0, NULL, pi + 1, 0.0f);
                    fired = 1;
                }
            }
        } else {
            return api_fail(e, 400, "mode must be \"push\", \"poll\" or \"preset\"");
        }
        jw_obj(w);
        kv_bool(w, "ok", 1);
        kv_r(w, "quake", g.sample.quake);
        jw_key(w, "presets");
        json_quake_presets(w);
        if (fired) json_fired(w);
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

/* one value of an URL query string (no percent-decoding: every value this API takes is [A-Za-z0-9_]) */
static int cal_query_str(const char *q, const char *key, char *out, size_t n) {
    size_t kl = strlen(key);
    for (const char *p = q; p && *p;) {
        if (!strncmp(p, key, kl) && p[kl] == '=') {
            const char *v = p + kl + 1, *end = strchr(v, '&');
            size_t len = end ? (size_t)(end - v) : strlen(v);
            if (len >= n) return -1;
            memcpy(out, v, len);
            out[len] = 0;
            return 1;
        }
        p = strchr(p, '&');
        if (p) p++;
    }
    return 0;
}

static uint64_t cal_query_u64(const char *q, const char *key) {
    char v[32];
    return cal_query_str(q, key, v, sizeof v) > 0 ? strtoull(v, NULL, 10) : 0;
}

/* GET routes: 0 = answered, -1 = error in *e, 1 = not a GET route */
static int api_get(const char *path, const char *query, JW *w, ApiErr *e) {
    if (!strcmp(path, "/api/state")) {
        api_state(w, cal_query_u64(query, "since"), cal_query_u64(query, "esince"));
    } else if (!strcmp(path, "/api/presets")) {
        api_presets(w);
    } else if (!strcmp(path, "/api/triggers")) {
        api_triggers(w);
    } else if (!strcmp(path, "/api/moments")) {
        api_moments(w);
    } else if (!strcmp(path, "/api/config")) {
        jw_obj(w);
        kv_bool(w, "ok", 1);
        jw_key(w, "config");
        json_config(w);
        jw_end(w);
    } else if (!strcmp(path, "/api/strength")) {
        jw_obj(w);
        kv_bool(w, "ok", 1);
        jw_key(w, "strength");
        json_strength(w);
        jw_end(w);
    } else if (!strcmp(path, "/api/damage")) {
        char kind[24], qv[16];
        int rk = cal_query_str(query, "kind", kind, sizeof kind), rq = cal_query_str(query, "quarter_hearts", qv, sizeof qv);
        const CalDamageRow *row = NULL;
        long qh = 4;
        if (rk < 0 || rq < 0) return api_fail(e, 400, "kind / quarter_hearts too long");
        if (rk > 0 && !(row = cal_damage_row(kind)))
            return api_fail(e, 400, "kind must be light, heavy, element, hp_only (or auto) or guard");
        if (rq > 0) {
            char *end;
            qh = strtol(qv, &end, 10);
            if (end == qv || *end || qh < 0 || qh > g.hp_max)
                return api_fail(e, 400, "quarter_hearts must be an integer 0..%d", g.hp_max);
            if (!row) return api_fail(e, 400, "quarter_hearts needs kind");
        }
        api_damage(w, row, (int)qh);
    } else if (!strcmp(path, "/api/sfx")) {
        char label[RMH_SFX_LABEL_MAX + 8];
        int rl = cal_query_str(query, "label", label, sizeof label);
        if (rl < 0 || (rl > 0 && !cal_sfx_label_ok(label)))
            return api_fail(e, 400, "label must be 1..%d characters of A-Z a-z 0-9 _", RMH_SFX_LABEL_MAX - 1);
        api_sfx(w, rl > 0 ? label : NULL);
    } else if (!strcmp(path, "/api/hook/low_hp")) {
        jw_obj(w);
        kv_bool(w, "ok", 1);
        jw_key(w, "low_hp");
        json_low_hp(w, 1);
        jw_end(w);
    } else {
        return 1;
    }
    return 0;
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
    case 409: return "Conflict";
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
    ApiErr e = {0};
    if (is_get) {
        int got = api_get(path, query, &w, &e);
        if (got <= 0) {
            if (got < 0) cal_respond_err(c, e.status, e.err);
            else if (w.sb.oom) cal_respond_err(c, 500, "out of memory");
            else cal_respond(c, 200, "application/json; charset=utf-8", w.sb.d, w.sb.n);
            sb_free(&w.sb);
            return;
        }
    }
    if (!is_post) {
        static const char *const POST_ROUTES[] = {
            "/api/presets/update", "/api/presets/reset", "/api/play", "/api/stop_handle", "/api/select_pad",
            "/api/raw", "/api/stop", "/api/moment", "/api/action", "/api/hook/action", "/api/hook/hp",
            "/api/hook/quake", "/api/hook/reset"};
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
    for (int i = 0; i < CAL_QUAKE_PRESETS; i++) {
        g.q_amp[i] = 0.10f + 0.10f * (float)i;      /* "presets 0..8 = 0.10..0.90": assumed linear */
        g.q_frames[i] = CAL_QUAKE_DEF_FRAMES;
    }
}

/* ALBW_RUMBLE_HOOKS=0 turns the game's observers off. This tool exists to exercise them, so it
 * overrides an inherited 0 (before rumble_hooks.c first reads the variable) and says so. */
static void cal_hooks_env(void) {
    const char *v = getenv("ALBW_RUMBLE_HOOKS");
    g.hooks_env_off = v && !strcmp(v, "0");
    if (g.hooks_env_off) _putenv("ALBW_RUMBLE_HOOKS=1");
}

/* ================================================================== self-test */
static int st_pass, st_fail;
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
/* direct samples: rumble_hooks_observe() on a hand-built RumbleHooksSample */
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
    printf("%-66s %s\n", name, st_fail == fail0 ? "ok" : "FAILED");
    return st_fail;
}
static int st_near(double x, double y, double tol) { return fabs(x - y) <= tol; }
/* the value as a stored float (this is an x87 build: a float expression can carry excess precision) */
static float st_f(float x) {
    volatile float v = x;
    return v;
}

/* image-driven: the simulator loop (fake guest image -> rumble_hooks_tick -> real probes) */
static void st_calm(float ms) {
    for (float t = 0.0f; t < ms; t += 10.0f) cal_step(10.0f);
}
static void st_neutral(void) {
    SimStep n0 = {0, CAL_NEUTRAL_ACTION, 0, NULL, 0, 0.0f};
    cal_step_apply(&n0);
}
/* a calm, armed simulator: no voices, cooldowns expired, baseline taken, grace over */
static void st_sim_fresh(void) {
    rumble_hard_stop(true);
    cal_mixer_tick(2000.0f);
    cal_sim_reset();
    g.sim_active = 1;
    cal_sim_arm();
    st_calm(300.0f);
}
static int st_hits(const RumbleHooksStats *s) { return (int)(s->hits_light + s->hits_heavy + s->hits_element + s->guards); }

/* one API request, without the socket: json NULL = GET (path may carry ?query) */
static char *st_body;
static int st_status;
static const char *st_req(const char *path, const char *json) {
    free(st_body);
    st_body = NULL;
    JW w = {0};
    ApiErr e = {0};
    int rc;
    char p[160];
    snprintf(p, sizeof p, "%s", path);
    if (!json) {
        char *q = strchr(p, '?');
        if (q) *q++ = 0;
        rc = api_get(p, q, &w, &e);
        if (rc > 0) rc = api_fail(&e, 404, "not found");
    } else {
        char *txt = _strdup(json);
        int root = txt ? j_parse(&g_jdoc, txt) : -1;
        if (root < 0 || g_jdoc.n[root].t != J_OBJ) rc = api_fail(&e, 400, "invalid JSON body");
        else rc = api_post(p, &g_jdoc, root, &w, &e);
        free(txt);
    }
    st_status = rc ? e.status : 200;
    st_body = _strdup(rc ? e.err : w.sb.d ? w.sb.d : "");
    sb_free(&w.sb);
    return st_body ? st_body : "";
}
static int st_count(const char *hay, const char *needle) {
    int n = 0;
    size_t m = strlen(needle);
    for (const char *p = strstr(hay, needle); p; p = strstr(p + m, needle)) n++;
    return n;
}
#define ST_OK(path, json, has)                                                                        \
    do {                                                                                              \
        const char *st_b = st_req(path, json);                                                        \
        CHECK(st_status == 200 && strstr(st_b, has), "%s %s -> %d, expected 200 with %s: %.200s", path, \
              json ? json : "(GET)", st_status, has, st_b);                                           \
    } while (0)
#define ST_ERR(path, json, code)                                                                      \
    do {                                                                                              \
        const char *st_b = st_req(path, json);                                                        \
        CHECK(st_status == (code), "%s %s -> %d, expected %d: %.160s", path, json ? json : "(GET)", st_status, code, \
              st_b);                                                                                  \
    } while (0)

/* ---- cue / category names and the 20 presets */
static void st_names_and_presets(void) {
    static const char *const gen_cues[] = {CAL_GEN_CUE_NAMES};
    static const char *const gen_cats[] = {CAL_GEN_CAT_NAMES};
    int ncue = (int)(sizeof gen_cues / sizeof *gen_cues), ncat = (int)(sizeof gen_cats / sizeof *gen_cats);
    CHECK(ncue == RUMBLE_CUE_COUNT && RUMBLE_CUE_COUNT == 20, "rumble.h names %d cues, RUMBLE_CUE_COUNT is %d", ncue,
          (int)RUMBLE_CUE_COUNT);
    CHECK(!strcmp(CUE_NAMES[RUMBLE_CUE_LOW_HP], "LOW_HP") && !strcmp(CAT_NAMES[CAL_CAT_NAMED - 1], "LOW_HP") &&
              RUMBLE_CUE_LOW_HP == 19,
          "LOW_HP is cue 19, category %d", CAL_CAT_NAMED - 1);
    CHECK(ncat == CAL_CAT_NAMED, "rumble.c names %d categories, the tool %d", ncat, CAL_CAT_NAMED);
    for (int c = 0; c < RUMBLE_CUE_COUNT && c < ncue; c++)
        CHECK(!strcmp(gen_cues[c], CUE_NAMES[c]), "cue %d is RUMBLE_CUE_%s in rumble.h, %s in CUE_NAMES", c, gen_cues[c],
              CUE_NAMES[c]);
    for (int c = 0; c < CAL_CAT_NAMED && c < ncat; c++)
        CHECK(!strcmp(gen_cats[c], CAT_NAMES[c]), "category %d is RMB_CAT_%s in rumble.c, %s in CAT_NAMES", c, gen_cats[c],
              CAT_NAMES[c]);
    for (int c = 0; c < RUMBLE_CUE_COUNT; c++) {
        const RumblePreset *p = rumble_preset((RumbleCue)c);
        CHECK(p != NULL, "preset %d NULL", c);
        if (!p) continue;
        CHECK(CUE_LABELS[c] && CUE_LABELS[c][0], "%s has a label", CUE_NAMES[c]);
        CHECK(p->low >= 0 && p->low <= 1 && p->high >= 0 && p->high <= 1, "%s amplitudes", CUE_NAMES[c]);
        CHECK(p->dur_lo_ms > 0 || p->dur_hi_ms > 0, "%s has a duration", CUE_NAMES[c]);
        CHECK(p->env_lo < CAL_ENV_COUNT && p->env_hi < CAL_ENV_COUNT, "%s envelopes", CUE_NAMES[c]);
        CHECK(p->bus < RUMBLE_BUS_COUNT && p->tier < CAL_TIER_COUNT, "%s bus/tier", CUE_NAMES[c]);
        CHECK(p->cat == c + 1, "%s cat %u, expected %d (RMB_CAT_* order changed: update CAT_NAMES)", CUE_NAMES[c], p->cat,
              c + 1);
        CHECK(p->loop == (c == RUMBLE_CUE_QUAKE_TREMOR), "%s loop flag", CUE_NAMES[c]);
        /* the one loop is on the SUSTAIN bus, the Low-HP heartbeat on the AMBIENT bus, the rest are transients */
        CHECK(p->bus == (p->loop ? RUMBLE_BUS_SUSTAIN : c == RUMBLE_CUE_LOW_HP ? RUMBLE_BUS_AMBIENT : RUMBLE_BUS_TRANSIENT),
              "%s is on bus %u", CUE_NAMES[c], p->bus);
        CHECK(cal_presets_equal(p, &g.edited[c]), "%s edited copy starts equal to stock", CUE_NAMES[c]);
    }
    {   /* LOW_HP: what the heartbeat's timing and the tool's texts rely on (amplitudes stay free to tune) */
        const RumblePreset *lp = rumble_preset(RUMBLE_CUE_LOW_HP);
        CHECK(lp && lp->env_lo == RUMBLE_ENV_PULSES && lp->pulse_period_ms > 0.0f && lp->low > 0.0f && lp->dur_lo_ms > 0.0f,
              "LOW_HP is a low-motor pulse train");
        CHECK(lp && (lp->high == 0.0f || lp->dur_hi_ms == 0.0f), "LOW_HP leaves the high motor silent");
        CHECK(lp && lp->tier == RUMBLE_TIER_AMBIENT, "LOW_HP is tier AMBIENT: every other cue preempts it");
        CHECK(lp && (double)lp->cooldown_ms <= RMH_LOW_HP_INTERVAL_MS && (double)cal_preset_len(lp) < RMH_LOW_HP_INTERVAL_MS,
              "LOW_HP: cooldown %.0f ms and length %.0f ms fit inside RMH_LOW_HP_INTERVAL_MS (no pulse is swallowed)",
              lp ? (double)lp->cooldown_ms : 0.0, lp ? (double)cal_preset_len(lp) : 0.0);
    }
    CHECK(rumble_preset(RUMBLE_CUE_COUNT) == NULL, "preset out of range");
    CHECK(rumble_preset((RumbleCue)-1) == NULL, "preset -1");
    CHECK(rumble_preset((RumbleCue)1000) == NULL, "preset 1000");
    CHECK(cal_preset_len(rumble_preset(RUMBLE_CUE_HIT_LIGHT)) < cal_preset_len(rumble_preset(RUMBLE_CUE_HIT_HEAVY)) &&
              cal_preset_len(rumble_preset(RUMBLE_CUE_HIT_HEAVY)) < cal_preset_len(rumble_preset(RUMBLE_CUE_DEATH)),
          "light < heavy < death by length");
}

/* ---- action catalog: damage / death rows and the P1 + P2 action-edge rows */
static void st_actions(void) {
    int counts[5] = {0}, deaths = 0, events = 0, tracked = 0;
    for (int i = 0; i < CAL_ACTION_N; i++) {
        const CalAction *a = &CAL_ACTIONS[i];
        float eg = -1.0f;
        int ec = rumble_hooks_action_event_cue(a->id, &eg);
        CHECK(rumble_hooks_action_hit_kind(a->id) == a->kind, "%s 0x%02X hit kind %d want %d", a->state,
              (unsigned)a->id, rumble_hooks_action_hit_kind(a->id), a->kind);
        CHECK(rumble_hooks_action_is_death(a->id) == a->death, "%s death flag", a->state);
        CHECK(ec == a->ev_cue && st_near(eg, a->ev_cue >= 0 ? a->ev_gain : 0.0f, 1e-6),
              "%s 0x%02X action event: cue %d gain %.2f, catalog says %d / %.2f", a->state, (unsigned)a->id, ec, (double)eg,
              a->ev_cue, (double)a->ev_gain);
        CHECK(!(a->ev_cue >= 0 && (a->kind != RUMBLE_HIT_NONE || a->death)), "%s is both an event and a hit", a->state);
        CHECK(a->id >= 0 && a->id < RMH_ACTION_COUNT, "%s id in the action table", a->state);
        CHECK(i == 0 || CAL_ACTIONS[i - 1].id < a->id, "%s: catalog sorted by id, no duplicates", a->state);
        if (a->death) deaths++;
        else if (a->ev_cue >= 0) events++;
        else if (a->kind == RUMBLE_HIT_NONE) tracked++;
        else counts[a->kind]++;
    }
    for (int id = -2; id < 0x10000; id++) {
        int live = rumble_hooks_action_hit_kind(id) != RUMBLE_HIT_NONE || rumble_hooks_action_is_death(id) ||
                   rumble_hooks_action_event_cue(id, NULL) >= 0;
        if (live) CHECK(cal_action_find(id) != NULL, "action 0x%X fires a cue but is missing from the catalog", (unsigned)id);
    }
    CHECK(CAL_ACTION_N == 65, "catalog size %d", CAL_ACTION_N);
    CHECK(counts[RUMBLE_HIT_LIGHT] == 13 && counts[RUMBLE_HIT_HEAVY] == 11 && counts[RUMBLE_HIT_ELEMENT] == 4 &&
              counts[RUMBLE_HIT_GUARD] == 1 && deaths == 3 && tracked == 4,
          "group sizes L%d H%d E%d G%d D%d T%d", counts[3], counts[4], counts[2], counts[1], deaths, tracked);
    CHECK(events == CAL_ACTION_EVENT_N && events == 29, "%d action-event rows", events);
    /* the five P2 rows (Wave 4), pinned against the live classifier and the catalog */
    static const struct {
        int id, cue;
        float gain;
    } P2[] = {{0x34, RUMBLE_CUE_SHOT_KICK, 0.90f}, {0x4E, RUMBLE_CUE_CLANK, 0.85f}, {0x54, RUMBLE_CUE_SHOT_KICK, 0.90f},
              {0x57, RUMBLE_CUE_SHOT_KICK, 0.90f}, {0xAC, RUMBLE_CUE_SHOT_KICK, 1.00f}};
    for (int i = 0; i < (int)(sizeof P2 / sizeof *P2); i++) {
        float eg = -1.0f;
        const CalAction *ca = cal_action_find(P2[i].id);
        CHECK(rumble_hooks_action_event_cue(P2[i].id, &eg) == P2[i].cue && st_near(eg, P2[i].gain, 1e-6) && ca &&
                  ca->ev_cue == P2[i].cue && st_near(ca->ev_gain, P2[i].gain, 1e-6),
              "P2 action 0x%02X: %s x %.2f in the classifier and the catalog", (unsigned)P2[i].id, CUE_NAMES[P2[i].cue],
              (double)P2[i].gain);
    }
    /* never events: untracked rows, the SFX-driven shots (bow 0x36, boomerang 0x4B, hookshot 0x4D, RS
     * swings 0xAF / 0xB0) and the rows that only mute the Low-HP heartbeat */
    static const int quiet[] = {0x00, 0x05, 0x07, 0x08, 0x0A, 0x2A, 0x2C, 0x30, 0x36, 0x3C, 0x44, 0x4B, 0x4D, 0x58,
                                0x5C, 0x60, 0x6B, 0x74, 0x82, 0x89, 0x91, 0x96, 0x97, 0xAF, 0xB0, 0xB1};
    for (int i = 0; i < (int)(sizeof quiet / sizeof *quiet); i++) {
        float eg = 9.0f;
        CHECK(rumble_hooks_action_event_cue(quiet[i], &eg) == -1 && eg == 0.0f, "action 0x%02X is not an event",
              (unsigned)quiet[i]);
    }
    for (int i = 0; i < CAL_LOW_HP_MUTE_N; i++)
        CHECK(CAL_LOW_HP_MUTES[i].from <= CAL_LOW_HP_MUTES[i].to && CAL_LOW_HP_MUTES[i].to < RMH_ACTION_COUNT &&
                  (i == 0 || CAL_LOW_HP_MUTES[i - 1].to < CAL_LOW_HP_MUTES[i].from),
              "Low-HP mute range %d is ordered and inside the action table", i);
    RumbleHooksSample rs;
    CHECK(data_0070FB60 == 0 && data_00708998 == 0, "the game globals start at 0");
    CHECK(rumble_hooks_read_game(&rs) == 0 && rs.action == -1 && rs.hp == -1 && rs.quake < 0.0f && rs.max_hp == -1,
          "read_game: no player");
    CHECK(albw_rumble_player_hp() == -1 && albw_rumble_player_max_hp() == -1 && albw_camera_quake_level() == -1.0f,
          "rumble_hooks.c's probes report unknown without a game");
}

/* ---- the real probes against the fake guest image */
static void st_guest_image(void) {
    RumbleHooksSample rs;
    CalQuakeSlot q[2];
    memset(q, 0, sizeof q);
    cal_img_player(1, 0x0B, 37, 80);
    cal_img_camera(1, q);
    CHECK(rumble_hooks_read_game(&rs) == 1 && rs.valid && rs.action == 0x0B && rs.hp == 37 && rs.quake == 0.0f,
          "read_game through the image: valid %d action %d hp %d quake %f", rs.valid, rs.action, rs.hp, (double)rs.quake);
    CHECK(albw_rumble_player_hp() == 37, "HP byte at actor + RMH_HP_OFS");
    CHECK(rs.max_hp == 80 && albw_rumble_player_max_hp() == 80, "max-HP byte at actor + RMH_MAX_HP_OFS (sample %d, probe %d)",
          rs.max_hp, albw_rumble_player_max_hp());
    cal_img_player(1, 0, 12, 12);
    CHECK(albw_rumble_player_hp() == 12 && albw_rumble_player_max_hp() == 12, "max HP 0x0C (3 hearts) is valid");
    cal_img_player(1, 0, 80, 80);
    CHECK(albw_rumble_player_hp() == 80 && albw_rumble_player_max_hp() == 80, "max HP 0x50 (20 hearts) is valid");
    cal_img_player(1, 0, 0, 80);
    CHECK(albw_rumble_player_hp() == 0, "HP 0 reads as 0, not unknown");
    cal_img_player(1, 0, 3, 11);
    CHECK(albw_rumble_player_hp() == -1 && albw_rumble_player_max_hp() == -1, "max HP 0x0B is below the valid range: unknown");
    CHECK(rumble_hooks_read_game(&rs) == 1 && rs.hp == -1 && rs.max_hp == -1, "an invalid max-HP byte: HP and max HP unknown");
    cal_img_player(1, 0, 3, 81);
    CHECK(albw_rumble_player_hp() == -1 && albw_rumble_player_max_hp() == -1, "max HP 0x51 is above the valid range: unknown");
    cal_img_player(1, 0, 41, 40);
    CHECK(albw_rumble_player_hp() == -1, "HP above max HP: unknown");
    CHECK(rumble_hooks_read_game(&rs) == 1 && rs.hp == -1 && rs.max_hp == 40,
          "an unknown HP leaves the player valid and the max HP readable (%d)", rs.max_hp);
    cal_img_player(1, RMH_ACTION_COUNT - 1, 40, 80);
    CHECK(rumble_hooks_read_game(&rs) == 1 && rs.action == RMH_ACTION_COUNT - 1, "last action row is valid");
    cal_img_player(1, RMH_ACTION_COUNT, 40, 80);
    CHECK(rumble_hooks_read_game(&rs) == 0 && rs.hp == -1 && rs.max_hp == -1, "action id past the table: no player");
    cal_img_player(1, -1, 40, 80);
    CHECK(rumble_hooks_read_game(&rs) == 0, "negative action id: no player");
    cal_img_player(0, 0, 40, 80);
    CHECK(rumble_hooks_read_game(&rs) == 0 && albw_rumble_player_hp() == -1 && albw_rumble_player_max_hp() == -1,
          "PlayerData pointer 0: no player, HP and max HP unknown");

    q[0] = (CalQuakeSlot){1, 20, 20, 0, 0.25f};
    cal_img_camera(1, q);
    CHECK(st_near(albw_camera_quake_level(), 0.5, 1e-6), "level = amp / RMH_QUAKE_AMP_REF at onset (%f)",
          (double)albw_camera_quake_level());
    q[0].rem = 10;
    cal_img_camera(1, q);
    CHECK(st_near(albw_camera_quake_level(), 0.25, 1e-6), "level follows remaining / total");
    q[0] = (CalQuakeSlot){1, 20, 20, 0, -0.25f};
    cal_img_camera(1, q);
    CHECK(st_near(albw_camera_quake_level(), 0.5, 1e-6), "negative amplitude counts by magnitude");
    q[0].amp = 0.9f;
    cal_img_camera(1, q);
    CHECK(albw_camera_quake_level() == 1.0f, "level clamps at 1");
    q[0].delay_left = 3;
    cal_img_camera(1, q);
    CHECK(albw_camera_quake_level() == 0.0f, "a slot still in its start delay is silent");
    q[0] = (CalQuakeSlot){1, 20, 30, 0, 0.25f};
    cal_img_camera(1, q);
    CHECK(st_near(albw_camera_quake_level(), 0.5, 1e-6), "remaining > total clamps to total");
    q[0] = (CalQuakeSlot){1, 0, 5, 0, 0.25f};
    cal_img_camera(1, q);
    CHECK(albw_camera_quake_level() == 0.0f, "total 0 is ignored");
    q[0] = (CalQuakeSlot){1, 20, 0, 0, 0.25f};
    cal_img_camera(1, q);
    CHECK(albw_camera_quake_level() == 0.0f, "remaining 0 is ignored");
    q[0] = (CalQuakeSlot){1, 20, 20, 0, NAN};
    cal_img_camera(1, q);
    CHECK(albw_camera_quake_level() == 0.0f, "NaN amplitude is ignored");
    q[0] = (CalQuakeSlot){1, 20, 10, 0, 0.25f};
    q[1] = (CalQuakeSlot){1, 10, 10, 0, 0.40f};
    cal_img_camera(1, q);
    CHECK(st_near(albw_camera_quake_level(), 0.8, 1e-6), "two slots: the larger envelope wins");
    q[1].active = 0;
    cal_img_camera(1, q);
    CHECK(st_near(albw_camera_quake_level(), 0.25, 1e-6), "a slot whose mask bit is clear is ignored");
    q[0].active = 0;
    cal_img_camera(1, q);
    CHECK(albw_camera_quake_level() == 0.0f, "no active slot: calm (0), not unknown");
    CHECK(rumble_hooks_read_game(&rs) == 0 && rs.quake == 0.0f, "the quake level is read without a player");
    cal_img_camera(0, q);
    CHECK(albw_camera_quake_level() == -1.0f, "CameraMgr pointer 0: unknown");

    /* every hop is bounds-checked against the region albw_mem_ss_region() reports */
    cal_img_player(1, 0, 40, 80);
    data_0070FB60 = cal_img_va(CAL_IMG_SIZE - 4);
    CHECK(albw_rumble_player_hp() == -1 && albw_rumble_player_max_hp() == -1 && rumble_hooks_read_game(&rs) == 0,
          "PlayerData straddling the region end: rejected");
    data_0070FB60 = 0x10;
    CHECK(albw_rumble_player_hp() == -1 && albw_rumble_player_max_hp() == -1 && rumble_hooks_read_game(&rs) == 0,
          "PlayerData pointer outside the region: rejected");
    data_00708998 = 0x10;
    CHECK(albw_camera_quake_level() == -1.0f, "CameraMgr pointer outside the region: rejected");
    cal_img_off();
    CHECK(albw_rumble_player_hp() == -1 && albw_rumble_player_max_hp() == -1 && albw_camera_quake_level() == -1.0f &&
              rumble_hooks_read_game(&rs) == 0,
          "image off: back to the no-game state");
}

/* ---- damage-amount feathering: the formula, then every matrix cell through the real observer */
static void st_feathering(void) {
    static const struct {
        int kind, q;
        float want;
    } FV[] = {
        {RUMBLE_HIT_LIGHT, 0, 0.75f},   {RUMBLE_HIT_LIGHT, -3, 0.75f}, {RUMBLE_HIT_LIGHT, 1, 0.40f},
        {RUMBLE_HIT_LIGHT, 2, 0.50f},   {RUMBLE_HIT_LIGHT, 4, 0.70f},  {RUMBLE_HIT_LIGHT, 6, 0.90f},
        {RUMBLE_HIT_LIGHT, 7, 1.00f},   {RUMBLE_HIT_LIGHT, 16, 1.00f},
        {RUMBLE_HIT_HEAVY, 0, 0.75f},   {RUMBLE_HIT_HEAVY, 1, 0.55f},  {RUMBLE_HIT_HEAVY, 2, 0.55f},
        {RUMBLE_HIT_HEAVY, 8, 0.55f + 0.45f * 6.0f / 14.0f},           {RUMBLE_HIT_HEAVY, 12, 0.55f + 0.45f * 10.0f / 14.0f},
        {RUMBLE_HIT_HEAVY, 16, 1.00f},  {RUMBLE_HIT_HEAVY, 80, 1.00f},
        {RUMBLE_HIT_ELEMENT, 0, 0.85f}, {RUMBLE_HIT_ELEMENT, 1, 0.55f}, {RUMBLE_HIT_ELEMENT, 4, 0.55f + 0.45f * 3.0f / 7.0f},
        {RUMBLE_HIT_ELEMENT, 8, 1.00f}, {RUMBLE_HIT_ELEMENT, 16, 1.00f},
        {RUMBLE_HIT_GUARD, 0, 1.00f},   {RUMBLE_HIT_GUARD, 5, 1.00f},  {RUMBLE_HIT_NONE, 4, 0.00f},
        {99, 4, 0.00f},
    };
    for (int i = 0; i < (int)(sizeof FV / sizeof *FV); i++)
        CHECK(st_near(rumble_hooks_damage_gain(FV[i].kind, FV[i].q), FV[i].want, 1e-6), "damage_gain(%d, %d) = %f, want %f",
              FV[i].kind, FV[i].q, (double)rumble_hooks_damage_gain(FV[i].kind, FV[i].q), (double)FV[i].want);
    static const int kinds[] = {RUMBLE_HIT_LIGHT, RUMBLE_HIT_HEAVY, RUMBLE_HIT_ELEMENT};
    for (int k = 0; k < 3; k++) {
        int kind = kinds[k], mono = 1, audible = 1, distinct = 1;
        float prev = st_f(rumble_hooks_damage_gain(kind, 1));
        for (int q = 1; q <= 80; q++) {
            float gn = st_f(rumble_hooks_damage_gain(kind, q));
            if (gn < prev) mono = 0;
            if (!(gn > RMB_MIN_GAIN && gn <= 1.0f)) audible = 0;
            prev = gn;
        }
        CHECK(mono, "%s feathering never decreases with the damage amount", HIT_NAMES[kind]);
        CHECK(audible, "%s feathering stays in (RMB_MIN_GAIN, 1]: every hit plays", HIT_NAMES[kind]);
        CHECK(st_f(rumble_hooks_damage_gain(kind, 80)) == 1.0f, "%s feathering saturates at 1.00", HIT_NAMES[kind]);
        float fb = st_f(rumble_hooks_damage_gain(kind, 0));
        CHECK(fb >= st_f(rumble_hooks_damage_gain(kind, 1)) && fb <= 1.0f, "%s fallback gain inside the feathered range",
              HIT_NAMES[kind]);
        for (int i = 1; i < CAL_FEATHER_N; i++) {
            float lo = st_f(rumble_hooks_damage_gain(kind, CAL_FEATHER_QH[i - 1])),
                  hi = st_f(rumble_hooks_damage_gain(kind, CAL_FEATHER_QH[i]));
            CHECK(hi >= lo, "%s: %s hearts is not weaker than %s", HIT_NAMES[kind], CAL_FEATHER_HEARTS[i],
                  CAL_FEATHER_HEARTS[i - 1]);
            if (hi > lo) distinct++;
        }
        CHECK(distinct >= 5, "%s: the 7 tester amounts give %d distinct strengths", HIT_NAMES[kind], distinct);
        /* at one damage amount, a higher ALBW Rumble Strength is never weaker */
        const RumblePreset *p = rumble_preset((RumbleCue)cal_kind_cue(kind, 0));
        for (int i = 0; i < CAL_FEATHER_N; i++) {
            float gn = rumble_hooks_damage_gain(kind, CAL_FEATHER_QH[i]);
            CalChain off = cal_chain(p, gn, rumble_level_gain(RUMBLE_OFF)), lo = cal_chain(p, gn, rumble_level_gain(RUMBLE_LOW));
            CalChain me = cal_chain(p, gn, rumble_level_gain(RUMBLE_MEDIUM)), hi = cal_chain(p, gn, rumble_level_gain(RUMBLE_HIGH));
            CHECK(!off.plays && off.curve_lo == 0 && off.curve_hi == 0, "%s %d qh: Off is silent", HIT_NAMES[kind],
                  CAL_FEATHER_QH[i]);
            CHECK(lo.plays && lo.curve_lo < me.curve_lo && me.curve_lo < hi.curve_lo && lo.curve_hi < me.curve_hi &&
                      me.curve_hi < hi.curve_hi,
                  "%s %d qh: Low < Medium < High on both motors", HIT_NAMES[kind], CAL_FEATHER_QH[i]);
        }
    }

    st_sim_fresh();
    for (int r = 0; r < CAL_DAMAGE_MATRIX_ROWS; r++) {
        const CalDamageRow *row = &CAL_DAMAGE_ROWS[r];
        for (int i = 0; i < CAL_FEATHER_N; i++) {
            int q = CAL_FEATHER_QH[i];
            int hk = q >= RMH_HEAVY_DROP ? RUMBLE_HIT_HEAVY : RUMBLE_HIT_LIGHT;
            int want = cal_resolve_kind(row->kind, hk);
            if (row->kind == RUMBLE_HIT_ELEMENT)
                CHECK(want == (hk == RUMBLE_HIT_HEAVY ? RUMBLE_HIT_HEAVY : RUMBLE_HIT_ELEMENT),
                      "%s + %d qh: an Element action keeps a Light-sized drop, a Heavy-sized drop outranks it", row->key, q);
            st_calm(1300.0f);
            CalPred pr;
            cal_predict(row->action, q, NULL, 0, 0.0f, 0, &pr);
            RumbleHooksStats s0 = st_stats();
            cal_fire_frame(row->action, q, NULL, 0, 0.0f);
            RumbleHooksStats s1 = st_stats();
            float gain = rumble_hooks_damage_gain(want, q);
            CHECK(g.cap_n == 1 && g.cap[0].cue == cal_kind_cue(want, 0) && st_near(g.cap[0].gain, gain, 1e-6) &&
                      g.cap[0].outcome == CAL_OUT_NEW,
                  "%s + %d qh: observer fired %d cue(s), first %d x %f (%d), want %s x %f", row->key, q, g.cap_n,
                  g.cap_n ? g.cap[0].cue : -1, g.cap_n ? (double)g.cap[0].gain : 0.0, g.cap_n ? g.cap[0].outcome : 0,
                  CUE_NAMES[cal_kind_cue(want, 0)], (double)gain);
            CHECK(pr.n == 1 && pr.resolved_kind == want && pr.src[0].cue == cal_kind_cue(want, 0) &&
                      st_near(pr.src[0].gain, gain, 1e-6),
                  "%s + %d qh: prediction disagrees with the observer", row->key, q);
            CHECK((int)(s1.hits_light - s0.hits_light) == (want == RUMBLE_HIT_LIGHT) &&
                      (int)(s1.hits_heavy - s0.hits_heavy) == (want == RUMBLE_HIT_HEAVY) &&
                      (int)(s1.hits_element - s0.hits_element) == (want == RUMBLE_HIT_ELEMENT) && s1.deaths == s0.deaths,
                  "%s + %d qh: stats", row->key, q);
            CHECK(g.observed.hp == g.sample.hp && albw_rumble_player_hp() == g.sample.hp && g.sample.hp > 0,
                  "%s + %d qh: the HP probe reads the image (%d / %d)", row->key, q, g.observed.hp, g.sample.hp);
            cal_step(1.0f);
            RumbleDebug d;
            rumble_debug(&d);
            CalChain c = cal_chain(cal_cue_preset((RumbleCue)g.cap[0].cue, g.hooks_use_edited), gain, rumble_get_master());
            CHECK(st_near(d.mix_lo, c.mix_lo, 1e-5) && st_near(d.mix_hi, c.mix_hi, 1e-5),
                  "%s + %d qh: mixer %f / %f, chain %f / %f", row->key, q, (double)d.mix_lo, (double)d.mix_hi,
                  (double)c.mix_lo, (double)c.mix_hi);
            st_neutral();
        }
    }
    /* resolutions the UI documents */
    static const struct {
        int action, q, cue;
        float gain;
    } DOC[] = {
        {0x15, 0, RUMBLE_CUE_HIT_ELEMENT, 0.85f},                    /* element, no HP drop in the frame: fallback */
        {0x15, 4, RUMBLE_CUE_HIT_ELEMENT, 0.55f + 0.45f * 3.0f / 7.0f},  /* element + 1 heart: stays Element, feathered */
        {0x1F, 1, RUMBLE_CUE_HIT_ELEMENT, 0.55f},                    /* fire + 1/4 heart: stays Element */
        {0x15, 8, RUMBLE_CUE_HIT_HEAVY, 0.55f + 0.45f * 6.0f / 14.0f},
        {0x0B, 0, RUMBLE_CUE_HIT_LIGHT, 0.75f},
        {0x0B, 8, RUMBLE_CUE_HIT_HEAVY, 0.55f + 0.45f * 6.0f / 14.0f},   /* light action + 2 hearts: Heavy */
        {0x0D, 0, RUMBLE_CUE_HIT_HEAVY, 0.75f},
        {0x27, 0, RUMBLE_CUE_GUARD, 1.00f},
        {0x27, 2, RUMBLE_CUE_HIT_LIGHT, 0.50f},                      /* a block that still costs HP is a light hit */
        {-1, 7, RUMBLE_CUE_HIT_LIGHT, 1.00f},
        {-1, 8, RUMBLE_CUE_HIT_HEAVY, 0.55f + 0.45f * 6.0f / 14.0f},
    };
    for (int i = 0; i < (int)(sizeof DOC / sizeof *DOC); i++) {
        st_calm(1300.0f);
        cal_fire_frame(DOC[i].action, DOC[i].q, NULL, 0, 0.0f);
        CHECK(g.cap_n == 1 && g.cap[0].cue == DOC[i].cue && st_near(g.cap[0].gain, DOC[i].gain, 1e-6),
              "action 0x%02X + %d qh: %d cue(s), %s x %f, want %s x %f", (unsigned)DOC[i].action, DOC[i].q, g.cap_n,
              g.cap_n ? CUE_NAMES[g.cap[0].cue] : "-", g.cap_n ? (double)g.cap[0].gain : 0.0, CUE_NAMES[DOC[i].cue],
              (double)DOC[i].gain);
        st_neutral();
    }
    /* the HP drop landing after the action (same hit, inside RMH_MERGE_MS) */
    SimStep drop = {0, -1, 1, NULL, 0, 0.0f}, refill = {0, -1, CAL_HP_REFILL, NULL, 0, 0.0f};
    cal_step_apply(&refill);
    st_calm(1300.0f);
    RumbleHooksStats s0 = st_stats();
    cal_fire_frame(0x0B, 0, NULL, 0, 0.0f);
    CHECK(g.cap_n == 1 && st_near(g.cap[0].gain, 0.75, 1e-6), "action first: fallback gain");
    st_calm(100.0f);
    g.cap_n = 0;
    cal_step_apply(&drop);
    cal_sim_observe(0.0f);
    CHECK(g.cap_n == 1 && g.cap[0].cue == RUMBLE_CUE_HIT_LIGHT && st_near(g.cap[0].gain, 0.40, 1e-6) &&
              st_stats().hits_light == s0.hits_light + 1,
          "late 1/4-heart drop: HIT_LIGHT replayed at 0.40, one hit counted (%d cue(s), %u hits)", g.cap_n,
          st_stats().hits_light - s0.hits_light);
    st_neutral();
    st_calm(1300.0f);
    cal_fire_frame(0x0D, 0, NULL, 0, 0.0f);
    st_calm(100.0f);
    g.cap_n = 0;
    drop.hp = 4;
    cal_step_apply(&drop);
    cal_sim_observe(0.0f);
    CHECK(g.cap_n == 0, "late Light-sized drop after a Heavy action: swallowed inside RMH_MERGE_MS");
    st_neutral();
    st_calm(1300.0f);
    s0 = st_stats();
    cal_fire_frame(0x15, 0, NULL, 0, 0.0f);
    st_calm(100.0f);
    g.cap_n = 0;
    cal_step_apply(&drop);
    cal_sim_observe(0.0f);
    CHECK(g.cap_n == 1 && g.cap[0].cue == RUMBLE_CUE_HIT_ELEMENT &&
              st_near(g.cap[0].gain, 0.55 + 0.45 * 3.0 / 7.0, 1e-6) && st_stats().hits_element == s0.hits_element + 1 &&
              st_stats().hits_light == s0.hits_light,
          "late Light-sized drop after an Element action: HIT_ELEMENT replayed feathered, one Element hit, no Light "
          "(%d cue(s), %s x %f, element +%u, light +%u)",
          g.cap_n, g.cap_n ? CUE_NAMES[g.cap[0].cue] : "-", g.cap_n ? (double)g.cap[0].gain : 0.0,
          st_stats().hits_element - s0.hits_element, st_stats().hits_light - s0.hits_light);
    st_neutral();
    st_calm(1300.0f);
    s0 = st_stats();
    cal_fire_frame(0x15, 0, NULL, 0, 0.0f);
    st_calm(100.0f);
    g.cap_n = 0;
    drop.hp = 8;
    cal_step_apply(&drop);
    cal_sim_observe(0.0f);
    CHECK(g.cap_n == 1 && g.cap[0].cue == RUMBLE_CUE_HIT_HEAVY && st_stats().hits_heavy == s0.hits_heavy + 1,
          "late Heavy-sized drop after an Element action: the Heavy hit still outranks it");
    st_neutral();
    cal_step_apply(&refill);
    st_calm(1300.0f);
    s0 = st_stats();
    cal_fire_frame(0x15, 0, NULL, 0, 0.0f);
    st_calm(RMH_MERGE_MS + 60.0f);
    g.cap_n = 0;
    drop.hp = 4;
    cal_step_apply(&drop);
    cal_sim_observe(0.0f);
    CHECK(g.cap_n == 1 && g.cap[0].cue == RUMBLE_CUE_HIT_LIGHT && st_near(g.cap[0].gain, 0.70, 1e-6) &&
              st_stats().hits_light == s0.hits_light + 1,
          "a Light-sized drop outside RMH_MERGE_MS of the Element action is a separate Light hit");
    st_neutral();
    st_calm(1300.0f);
    s0 = st_stats();
    cal_fire_frame(0x0B, 0, NULL, 0, 0.0f);
    st_calm(300.0f);
    g.cap_n = 0;
    drop.hp = 2;
    cal_step_apply(&drop);
    cal_sim_observe(0.0f);
    CHECK(g.cap_n == 1 && st_near(g.cap[0].gain, 0.50, 1e-6) && st_stats().hits_light == s0.hits_light + 2,
          "drop outside RMH_MERGE_MS: a separate feathered hit");
    st_neutral();
}

/* ---- the fixed 4 s cap of a polled tremor, through the image and the simulator loop */
static void st_tremor_cap(void) {
    const float dt = 1000.0f / 60.0f;
    SimStep on = {0, -1, 0, NULL, 0, 1.45f}, off = {0, -1, 0, NULL, 0, 1.0f}, sag = {0, -1, 0, NULL, 0, 1.20f};
    st_sim_fresh();
    for (int pass = 0; pass < 2; pass++) {       /* 0: level held at 0.45; 1: sagging to 0.20 after 1 s */
        RumbleHooksStats s0 = st_stats();
        float t_start = -1.0f, t_stop = -1.0f;
        uint32_t th = 0;
        cal_step_apply(&on);
        for (float t = 0.0f; t < 6000.0f; t += dt) {
            if (pass == 1 && t_start >= 0.0f && t - t_start >= 1000.0f && g.sample.quake > 0.3f) cal_step_apply(&sag);
            cal_step(dt);
            if (t_start < 0.0f && st_stats().quake_tremors > s0.quake_tremors) {
                t_start = t;
                th = g.hook_handle[RUMBLE_CUE_QUAKE_TREMOR];
                CHECK(th && rumble_is_playing(th), "tremor handle is playing");
            }
            if (t_start >= 0.0f && t_stop < 0.0f && !rumble_is_playing(th)) t_stop = t;
        }
        RumbleHooksStats s1 = st_stats();
        CHECK(t_start >= 230.0f && t_start <= 290.0f, "pass %d: tremor started after %.0f ms of hold (RMH_QUAKE_TREMOR_HOLD_MS)",
              pass, (double)t_start);
        CHECK(t_stop >= 0.0f, "pass %d: the polled tremor is STILL PLAYING 6 s after it started: no 4 s cap", pass);
        CHECK(t_stop >= 0.0f && t_stop - t_start >= 3950.0f && t_stop - t_start <= 4100.0f,
              "pass %d: polled tremor ran %.0f ms, the cap is RMH_QUAKE_TREMOR_MAX_MS = 4000 (must stop within 4.1 s)", pass,
              (double)(t_stop - t_start));
        CHECK(s1.quake_tremors == s0.quake_tremors + 1 && s1.quake_impulses == s0.quake_impulses + 1,
              "pass %d: one impulse, one tremor, no restart while the level stays up (%u / %u)", pass,
              s1.quake_impulses - s0.quake_impulses, s1.quake_tremors - s0.quake_tremors);
        if (pass == 0)
            CHECK(st_near(g.observed.quake, 0.45, 1e-6) && st_near(albw_camera_quake_level(), 0.45, 1e-6),
                  "the quake probe reads the held level from the image (%f)", (double)g.observed.quake);
        cal_step(dt);
        RumbleDebug d;
        rumble_debug(&d);
        CHECK(d.mix_lo == 0.0f && d.mix_hi == 0.0f && d.active_voices == 0, "pass %d: silent after the cap", pass);
        if (pass == 1) {                         /* back up to 0.45: the spent tremor must not restart */
            cal_step_apply(&on);
            st_calm(600.0f);
            CHECK(st_stats().quake_tremors == s1.quake_tremors, "a spent tremor does not restart until the level drops below %.2f",
                  (double)RMH_QUAKE_MIN);
        }
        cal_step_apply(&off);
        st_calm(200.0f);
    }
    /* dropping below RMH_QUAKE_MIN re-arms it */
    RumbleHooksStats s0 = st_stats();
    cal_step_apply(&on);
    st_calm(400.0f);
    uint32_t th = g.hook_handle[RUMBLE_CUE_QUAKE_TREMOR];
    CHECK(st_stats().quake_tremors == s0.quake_tremors + 1 && rumble_is_playing(th), "re-armed after the level dropped");
    cal_step_apply(&off);
    st_calm(20.0f);
    CHECK(!rumble_is_playing(th), "a level below RMH_QUAKE_MIN stops the tremor at once");
}

/* ---- P1 action-edge triggers through the image */
static void st_action_events(void) {
    st_sim_fresh();
    for (int i = 0; i < CAL_ACTION_N; i++) {
        const CalAction *a = &CAL_ACTIONS[i];
        if (a->ev_cue < 0) continue;
        st_calm(700.0f);
        RumbleHooksStats s0 = st_stats();
        cal_fire_frame(a->id, 0, NULL, 0, 0.0f);
        RumbleHooksStats s1 = st_stats();
        CHECK(g.cap_n == 1 && g.cap[0].cue == a->ev_cue && st_near(g.cap[0].gain, a->ev_gain, 1e-6) &&
                  g.cap[0].outcome == CAL_OUT_NEW,
              "%s 0x%02X: %d cue(s), %s x %f, want %s x %.2f", a->state, (unsigned)a->id, g.cap_n,
              g.cap_n ? CUE_NAMES[g.cap[0].cue] : "-", g.cap_n ? (double)g.cap[0].gain : 0.0, CUE_NAMES[a->ev_cue],
              (double)a->ev_gain);
        CHECK(s1.action_events == s0.action_events + 1 && st_hits(&s1) == st_hits(&s0) && s1.deaths == s0.deaths,
              "%s: action_events +1 and no hit", a->state);
        CHECK(g.observed.valid && g.observed.action == a->id, "%s: read back from the image", a->state);
        st_calm(100.0f);
        CHECK(st_stats().action_events == s1.action_events, "%s: fires on the edge only, not while held", a->state);
        st_neutral();
    }
    st_calm(700.0f);
    RumbleHooksStats s0 = st_stats();
    cal_fire_frame(0x2E, 4, NULL, 0, 0.0f);
    CHECK(g.cap_n == 1 && g.cap[0].cue == RUMBLE_CUE_HIT_LIGHT && st_near(g.cap[0].gain, 0.70, 1e-6) &&
              st_stats().action_events == s0.action_events,
          "an HP drop in the same frame makes it a hit: the action event is skipped");
    st_neutral();
    static const int quiet[] = {0x00, 0x07, 0x1B, 0x28, 0x29, 0x2A, 0x44, 0x74, 0x9A, 0xB1};
    for (int i = 0; i < (int)(sizeof quiet / sizeof *quiet); i++) {
        st_calm(300.0f);
        cal_fire_frame(quiet[i], 0, NULL, 0, 0.0f);
        CHECK(g.cap_n == 0, "action 0x%02X fires nothing", (unsigned)quiet[i]);
        st_neutral();
    }
    st_calm(700.0f);
    s0 = st_stats();
    cal_fire_frame(0x06, 0, NULL, 0, 0.0f);
    cal_fire_frame(0x06, 0, NULL, 0, 0.0f);          /* re-entered at once: inside IMPACT_HEAVY's cooldown */
    CHECK(g.cap_n == 1 && g.cap[0].outcome == CAL_OUT_MERGED && st_stats().action_events == s0.action_events + 2,
          "re-entering the action inside the category cooldown refreshes the playing cue");
    st_neutral();
    /* grace window: an action entered right after a reset only re-baselines */
    rumble_hooks_reset();
    RumbleHooksSample s = {1, 0, -1, -1.0f, -1};
    st_step(&s, 16);
    s0 = st_stats();
    s.action = 0x06;
    st_step(&s, 16);
    CHECK(st_stats().action_events == s0.action_events, "grace window swallows an action event");
    s.action = 0;
    st_run(&s, RMH_GRACE_MS, 16);
    s.action = 0x06;
    st_step(&s, 16);
    CHECK(st_stats().action_events == s0.action_events + 1, "the same action after the grace window fires");
}

/* ---- effect-sound observer */
static void st_sfx(void) {
    static const char *const gen[] = {CAL_GEN_SFX_PREFIXES};
    static const struct {
        const char *label;
        int cue;
        float gain;
    } X[] = {
        {"SE_EN_BOSS_LAST_DAMAGE", RUMBLE_CUE_BOSS_FINAL_HIT, 1.00f}, {"SE_BombL_EXPLOSION", RUMBLE_CUE_EXPLOSION, 1.00f},
        {"SE_BombS_EXPLOSION", RUMBLE_CUE_EXPLOSION, 0.80f},          {"SE_BombIce_EXPLOSION", RUMBLE_CUE_EXPLOSION, 0.80f},
        {"SE_RockL_BREAK", RUMBLE_CUE_EXPLOSION, 0.95f},
        {"SE_EN_BOSS_DIE_FX", RUMBLE_CUE_QUAKE_IMPULSE, 0.85f},       {"SE_EN_BOSS_DIE_FX_LAST", RUMBLE_CUE_EXPLOSION, 1.00f},
        {"SE_EN_BOSS_DIE_EXPLODE", RUMBLE_CUE_EXPLOSION, 1.00f},      {"SE_PL_Hammer_HIT_GROUND", RUMBLE_CUE_QUAKE_IMPULSE, 0.85f},
        {"SE_PL_Sword_SWING_360", RUMBLE_CUE_SPIN_ATTACK, 1.00f},     {"SE_PL_Sword_POWER_CHARGE_FIN", RUMBLE_CUE_CHARGE_READY, 1.00f},
        {"SE_PL_Sword_HIT_EN_BOUNCE", RUMBLE_CUE_CLANK, 1.00f},       {"SE_EN_REFLECT_ARROW", RUMBLE_CUE_CLANK, 1.00f},
        {"SE_PL_Shield_GARD", RUMBLE_CUE_GUARD, 1.00f},               {"SE_EN_DAMAGE", RUMBLE_CUE_HIT_CONFIRM, 0.85f},
        {"SE_EN_DAMAGE_VOICE", -1, 0.00f},                            {"SE_TreasureBoxL_OPEN", RUMBLE_CUE_CHEST_OPEN, 1.00f},
        {"SE_TreasureBox_OPEN", RUMBLE_CUE_CHEST_OPEN, 0.75f},        {"SE_DoorBoss_OPEN", RUMBLE_CUE_HEAVY_DOOR, 1.00f},
        {"SE_PL_WALL_OUT_FORCE", RUMBLE_CUE_MERGE_TICK, 1.00f},       {"SE_PL_WALL_OUT", RUMBLE_CUE_MERGE_TICK, 0.75f},
        {"SE_PL_WALL_IN", RUMBLE_CUE_MERGE_TICK, 0.75f},              {"SE_S_URAOMOTE_START", RUMBLE_CUE_PORTAL_SWELL, 1.00f},
        {"SE_Rock_BREAK", RUMBLE_CUE_IMPACT_HEAVY, 0.85f},            {"SE_GoroIwa_ROLL", RUMBLE_CUE_IMPACT_HEAVY, 0.85f},
        {"SE_PL_Arrow_SHOT", RUMBLE_CUE_SHOT_KICK, 0.90f},            {"SE_PL_RS_SWING_L", RUMBLE_CUE_SHOT_KICK, 0.90f},
        {"SE_PL_DASH_FOOTSTEPS", -1, 0.00f},                          {"SE_PL_Sword_SWING", -1, 0.00f},
        {"se_bombl_explosion", -1, 0.00f},                            {"BombL_EXPLOSION", -1, 0.00f},
    };
    for (int i = 0; i < (int)(sizeof X / sizeof *X); i++) {
        float gn = 9.0f;
        int cue = rumble_hooks_sfx_match(X[i].label, &gn);
        CHECK(cue == X[i].cue && st_near(gn, X[i].gain, 1e-6), "sfx_match(%s) = %d x %f, want %d x %.2f", X[i].label, cue,
              (double)gn, X[i].cue, (double)X[i].gain);
    }
    float g0 = 9.0f;
    CHECK(rumble_hooks_sfx_match(NULL, &g0) == -1 && g0 == 0.0f, "NULL label");
    g0 = 9.0f;
    CHECK(rumble_hooks_sfx_match("", &g0) == -1 && g0 == 0.0f, "empty label");
    CHECK(rumble_hooks_sfx_match("SE_BombL_EXPLOSION", NULL) == RUMBLE_CUE_EXPLOSION, "NULL gain_out");
    int allow = 0;
    for (int i = 0; i < CAL_SFX_N; i++) {
        float gn = 9.0f;
        int cue = rumble_hooks_sfx_match(CAL_SFX[i].label, &gn);
        CHECK((cue >= 0) == CAL_SFX[i].allow, "%s: classifier says %s, the tool's table says %s", CAL_SFX[i].label,
              cue >= 0 ? "cue" : "ignored", CAL_SFX[i].allow ? "cue" : "ignored");
        CHECK(cue >= 0 ? (gn > RMB_MIN_GAIN && gn <= 1.0f && cue < RUMBLE_CUE_COUNT) : gn == 0.0f, "%s gain %f",
              CAL_SFX[i].label, (double)gn);
        CHECK(cal_sfx_label_ok(CAL_SFX[i].label), "%s is a valid label", CAL_SFX[i].label);
        allow += CAL_SFX[i].allow;
    }
    CHECK(allow == 39, "%d allowlisted sample labels", allow);
    /* every literal rumble_hooks_sfx_match() tests is exercised by a sample label */
    for (int k = 0; k < (int)(sizeof gen / sizeof *gen); k++) {
        int covered = 0, prefix = !strncmp(gen[k], "SE_", 3);
        for (int i = 0; i < CAL_SFX_N && !covered; i++) {
            const char *at = strstr(CAL_SFX[i].label, gen[k]);
            covered = prefix ? at == CAL_SFX[i].label : at != NULL;
        }
        CHECK(covered, "rumble_hooks_sfx_match tests \"%s\": no sample label in CAL_SFX covers it", gen[k]);
    }
    CHECK(!cal_sfx_label_ok("") && !cal_sfx_label_ok(NULL) && !cal_sfx_label_ok("SE BAD") && !cal_sfx_label_ok("SE-BAD") &&
              !cal_sfx_label_ok("0123456789012345678901234567890123456789012345678901234567890123") &&
              cal_sfx_label_ok("012345678901234567890123456789012345678901234567890123456789012"),
          "label validation: 1..63 characters of [A-Za-z0-9_]");

    /* the queue, with direct samples */
    rumble_hard_stop(true);
    cal_mixer_tick(2000.0f);
    rumble_hooks_reset();
    RumbleHooksSample s = {1, 0, -1, -1.0f, -1};
    st_step(&s, 16);
    RumbleHooksStats s0 = st_stats();
    rumble_hooks_sfx_name("SE_BombL_EXPLOSION");
    st_step(&s, 16);
    st_run(&s, RMH_GRACE_MS, 16);
    CHECK(st_stats().sfx_cues == s0.sfx_cues, "a label queued during the grace window is discarded");
    g.cap_n = 0;
    rumble_hooks_sfx_name("SE_BombL_EXPLOSION");
    rumble_hooks_sfx_name("SE_PL_DASH_FOOTSTEPS");
    rumble_hooks_sfx_name("SE_EN_DAMAGE");
    CHECK(st_stats().sfx_cues == s0.sfx_cues && g.cap_n == 0, "queued labels wait for the frame's drain");
    st_step(&s, 16);
    CHECK(st_stats().sfx_cues == s0.sfx_cues + 2 && g.cap_n == 2 && g.cap[0].cue == RUMBLE_CUE_EXPLOSION &&
              g.cap[1].cue == RUMBLE_CUE_HIT_CONFIRM && st_near(g.cap[1].gain, 0.85, 1e-6),
          "one drain per frame, in order: 2 cues, the denied label ignored (%d captured)", g.cap_n);
    st_step(&s, 16);
    CHECK(st_stats().sfx_cues == s0.sfx_cues + 2, "a drained label does not fire twice");
    st_run(&s, 600, 16);
    s0 = st_stats();
    g.cap_n = 0;
    rumble_hooks_sfx_name("SE_PL_Arrow_SHOT");
    rumble_hooks_sfx_name("SE_PL_Arrow_SHOT");
    st_step(&s, 16);
    CHECK(st_stats().sfx_cues == s0.sfx_cues + 2 && g.cap_n == 2 && g.cap[0].outcome == CAL_OUT_NEW &&
              g.cap[1].outcome == CAL_OUT_MERGED,
          "the same label twice in a frame: one voice, the second refreshes it");
    st_run(&s, 600, 16);
    s0 = st_stats();
    s.valid = 0;
    rumble_hooks_sfx_name("SE_BombL_EXPLOSION");
    st_step(&s, 16);
    s.valid = 1;
    st_step(&s, 16);
    st_run(&s, RMH_GRACE_MS, 16);
    CHECK(st_stats().sfx_cues == s0.sfx_cues, "a label queued with no player is discarded");
    s0 = st_stats();
    for (int i = 0; i < RMH_SFX_Q_CAP + 5; i++) rumble_hooks_sfx_name("SE_S_DECIDE");
    CHECK(st_stats().sfx_dropped == s0.sfx_dropped + 5, "queue of RMH_SFX_Q_CAP labels: %u dropped of 5 extra",
          st_stats().sfx_dropped - s0.sfx_dropped);
    st_step(&s, 16);
    g.cap_n = 0;
    rumble_hooks_sfx_name("SE_BombL_EXPLOSION_xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx");
    st_step(&s, 16);
    CHECK(st_stats().sfx_cues == s0.sfx_cues + 1 && g.cap_n == 1 && g.cap[0].cue == RUMBLE_CUE_EXPLOSION,
          "the queue accepts again after a drain; an over-long label is truncated, not dropped");
    rumble_hooks_sfx_name(NULL);
    rumble_hooks_sfx_name("");
    st_step(&s, 16);
    CHECK(st_stats().sfx_cues == s0.sfx_cues + 1, "NULL / empty labels are ignored");

    /* every sample label through the image-driven simulator */
    st_sim_fresh();
    for (int i = 0; i < CAL_SFX_N; i++) {
        float gn = 0.0f;
        int cue = rumble_hooks_sfx_match(CAL_SFX[i].label, &gn);
        st_calm(600.0f);
        s0 = st_stats();
        cal_fire_frame(-1, 0, CAL_SFX[i].label, 0, 0.0f);
        if (cue >= 0)
            CHECK(g.cap_n == 1 && g.cap[0].cue == cue && st_near(g.cap[0].gain, gn, 1e-6) && g.cap[0].outcome == CAL_OUT_NEW &&
                      st_stats().sfx_cues == s0.sfx_cues + 1,
                  "%s: %d cue(s) fired, want %s x %.2f", CAL_SFX[i].label, g.cap_n, CUE_NAMES[cue], (double)gn);
        else
            CHECK(g.cap_n == 0 && st_stats().sfx_cues == s0.sfx_cues, "%s: ignored label fired %d cue(s)", CAL_SFX[i].label,
                  g.cap_n);
    }
}

/* ---- 1-click gameplay moments: prediction == what the real observer does */
static void st_moments(void) {
    static const char *const groups[] = {"Damage Taken", "Sword & Combat", "Items & World", "Bosses & Quakes"};
    int per_group[4] = {0};
    uint32_t c0[RUMBLE_CUE_COUNT];
    memcpy(c0, g.cue_count, sizeof c0);
    st_sim_fresh();
    for (int i = 0; i < CAL_MOMENT_N; i++) {
        const CalMoment *m = &CAL_MOMENTS[i];
        int gi = -1;
        for (int k = 0; k < 4; k++)
            if (!strcmp(m->group, groups[k])) gi = k;
        CHECK(gi >= 0, "%s: group '%s'", m->id, m->group);
        if (gi >= 0) per_group[gi]++;
        CHECK(cal_moment_find(m->id) == m, "%s: duplicate moment id", m->id);
        CHECK(!m->sfx || cal_sfx_label_ok(m->sfx), "%s: sfx label", m->id);
        CHECK(m->action < 0 || cal_action_find(m->action), "%s: action 0x%02X is in the catalog", m->id, (unsigned)m->action);
        st_calm(1300.0f);
        CalPred pr;
        int low = m->hp == CAL_HP_LOW_HOLD;
        if (low) {                               /* the heartbeat is opt-in: off, the moment is predicted and stays silent */
            RumbleHooksStats z0 = st_stats();
            cal_moment_predict(m, &pr);
            cal_moment_fire(m);
            RumbleHooksStats z1 = st_stats();
            CHECK(pr.n == 0 && pr.n_silent >= 1 && strstr(pr.silent[0], "off") && pr.rule[0] && g.cap_n == 0 &&
                      z1.low_hp_pulses == z0.low_hp_pulses,
                  "%s: heartbeat off: predicted silent (%d source(s), '%s'), observer fired %d cue(s)", m->id, pr.n,
                  pr.n_silent ? pr.silent[0] : "", g.cap_n);
            CHECK(g.sample.hp == CAL_LOW_HP_QH && g.observed.hp == CAL_LOW_HP_QH &&
                      g.observed.action == CAL_NEUTRAL_ACTION && g.observed.max_hp == g.hp_max,
                  "%s: Link is at %d quarter hearts in the neutral action (image reads HP %d, max %d)", m->id,
                  CAL_LOW_HP_QH, g.observed.hp, g.observed.max_hp);
            CHECK(st_hits(&z1) == st_hits(&z0) && z1.deaths == z0.deaths,
                  "%s: reaching 1 heart through the re-baseline is neither a hit nor a KO", m->id);
            rumble_hooks_set_low_hp(1);
            st_neutral();
            SimStep refill = {0, -1, CAL_HP_REFILL, NULL, 0, 0.0f};
            cal_step_apply(&refill);
            st_calm(1300.0f);
        }
        cal_moment_predict(m, &pr);
        CHECK(pr.n >= 1 && pr.rule[0], "%s: predicts at least one cue and a cooldown rule", m->id);
        cal_moment_fire(m);
        int same = g.cap_n == pr.n;
        for (int k = 0; same && k < pr.n; k++)
            same = g.cap[k].cue == pr.src[k].cue && st_near(g.cap[k].gain, pr.src[k].gain, 1e-6) &&
                   g.cap[k].outcome != CAL_OUT_REJECT && pr.src[k].trace[0];
        CHECK(same, "%s: observer fired %d cue(s) [%s x %.3f ...], prediction has %d [%s x %.3f ...]", m->id, g.cap_n,
              g.cap_n ? CUE_NAMES[g.cap[0].cue] : "-", g.cap_n ? (double)g.cap[0].gain : 0.0, pr.n,
              pr.n ? CUE_NAMES[pr.src[0].cue] : "-", pr.n ? (double)pr.src[0].gain : 0.0);
        cal_followup(m->id, m->action, 400, m->qhold_ms);
        if (!m->quake_p1 && m->qhold_ms <= 0) {  /* peak of the real mix against the predicted chain */
            CalChain c = cal_pred_chain(&pr, rumble_get_master());
            float plo = 0.0f, phi = 0.0f;
            for (int k = 0; k < 350; k++) {
                cal_step(2.0f);
                RumbleDebug d;
                rumble_debug(&d);
                if (d.mix_lo > plo) plo = d.mix_lo;
                if (d.mix_hi > phi) phi = d.mix_hi;
            }
            CHECK(st_near(plo, c.mix_lo, 0.02) && st_near(phi, c.mix_hi, 0.02), "%s: mix peak %f / %f, chain %f / %f", m->id,
                  (double)plo, (double)phi, (double)c.mix_lo, (double)c.mix_hi);
        }
        if (m->qhold_ms > 0) st_calm((float)m->qhold_ms + 200.0f);
        if (low) {                               /* the pulse repeats while Link stays low; then back to the default */
            RumbleHooksStats z0 = st_stats();
            st_calm(RMH_LOW_HP_INTERVAL_MS);
            CHECK(st_stats().low_hp_pulses == z0.low_hp_pulses + 1, "%s: the heartbeat repeats every RMH_LOW_HP_INTERVAL_MS",
                  m->id);
            rumble_hooks_set_low_hp(0);
            SimStep refill = {0, -1, CAL_HP_REFILL, NULL, 0, 0.0f};
            cal_step_apply(&refill);
        }
    }
    for (int k = 0; k < 4; k++) CHECK(per_group[k] >= 5, "group '%s' has %d moments", groups[k], per_group[k]);
    for (int c = 0; c < RUMBLE_CUE_COUNT; c++)
        CHECK(g.cue_count[c] > c0[c], "no gameplay moment reaches cue %s", CUE_NAMES[c]);
}

/* ---- the signal-chain prediction against the real mixer: 20 presets x 4 strength levels x 3 Sustain settings */
static void st_chain(void) {
    static const float gains[] = {1.0f, 0.40f, RMB_MIN_GAIN};
    float sustain0 = rumble_get_sustain(), master0 = rumble_get_master();
    for (int pass = 0; pass < 3; pass++) {       /* Sustain: the default, 30 %, and 0 (rumble_sustain = 0) */
        rumble_set_sustain(pass == 0 ? sustain0 : pass == 1 ? 0.3f : 0.0f);
        for (int c = 0; c < RUMBLE_CUE_COUNT; c++)
            for (int lv = 0; lv < RUMBLE_LEVEL_COUNT; lv++)
                for (int gi = 0; gi < 3; gi++) {
                    const RumblePreset *p = rumble_preset((RumbleCue)c);
                    float gain = gains[gi], master = rumble_level_gain(lv);
                    rumble_hard_stop(true);
                    cal_mixer_tick(2000.0f);
                    rumble_set_master(master);
                    CalChain ch = cal_chain(p, gain, master);
                    uint32_t h = cal_play(p, gain, c, "test", 0);
                    CHECK((h != 0) == ch.plays, "%s x %.2f at %s: plays %d, chain says %d", CUE_NAMES[c], (double)gain,
                          LEVEL_TITLES[lv], h != 0, ch.plays);
                    RumbleDebug d;
                    rumble_debug(&d);
                    CHECK(d.kick_lo_ms == ch.kick_lo_ms && d.kick_hi_ms == ch.kick_hi_ms,
                          "%s x %.2f at %s: kick %.0f / %.0f ms, chain %.0f / %.0f", CUE_NAMES[c], (double)gain, LEVEL_TITLES[lv],
                          (double)d.kick_lo_ms, (double)d.kick_hi_ms, (double)ch.kick_lo_ms, (double)ch.kick_hi_ms);
                    float plo = 0.0f, phi = 0.0f;
                    uint16_t slo = 0, shi = 0;
                    int steps = (int)(p->loop ? 300.0f : cal_preset_len(p) + 20.0f);
                    for (int k = 0; k < steps; k++) {
                        cal_mixer_tick(1.0f);
                        rumble_debug(&d);
                        if (d.mix_lo > plo) plo = d.mix_lo;
                        if (d.mix_hi > phi) phi = d.mix_hi;
                        if (d.sent_lo > slo) slo = d.sent_lo;
                        if (d.sent_hi > shi) shi = d.sent_hi;
                    }
                    double tol_lo = p->env_lo == RUMBLE_ENV_RAMP_UP ? 0.02 : 1e-5, tol_hi = p->env_hi == RUMBLE_ENV_RAMP_UP ? 0.02 : 1e-5;
                    CHECK(st_near(plo, ch.mix_lo, tol_lo) && st_near(phi, ch.mix_hi, tol_hi),
                          "%s x %.2f at %s (sustain %.1f): mix peak %f / %f, chain %f / %f", CUE_NAMES[c], (double)gain,
                          LEVEL_TITLES[lv], (double)rumble_get_sustain(), (double)plo, (double)phi, (double)ch.mix_lo,
                          (double)ch.mix_hi);
                    /* the report: 100 % when a kick-start is armed (it always lands), else the curve of the
                     * mix peak. A RAMP_UP motor is never kick-started, so its report peak is the curve of
                     * the ramp's top (sampled at this test's 1 ms ticks: a looser tolerance). */
                    uint16_t want_lo = ch.kick_lo_lands ? 65535 : ch.curve_lo, want_hi = ch.kick_hi_lands ? 65535 : ch.curve_hi;
                    int tl = p->env_lo == RUMBLE_ENV_RAMP_UP ? 1400 : 2, tu = p->env_hi == RUMBLE_ENV_RAMP_UP ? 1400 : 2;
                    CHECK(abs((int)slo - (int)want_lo) <= tl && abs((int)shi - (int)want_hi) <= tu,
                          "%s x %.2f at %s: report peak %u / %u, chain %u / %u (kick lands %d / %d)", CUE_NAMES[c], (double)gain,
                          LEVEL_TITLES[lv], slo, shi, want_lo, want_hi, ch.kick_lo_lands, ch.kick_hi_lands);
                    CHECK(ch.kick_lo_lands == (ch.kick_lo_ms > 0.0f) && ch.kick_hi_lands == (ch.kick_hi_ms > 0.0f),
                          "%s x %.2f at %s: every armed kick-start lands", CUE_NAMES[c], (double)gain, LEVEL_TITLES[lv]);
                    CHECK((p->env_lo != RUMBLE_ENV_RAMP_UP || ch.kick_lo_ms == 0.0f) &&
                              (p->env_hi != RUMBLE_ENV_RAMP_UP || ch.kick_hi_ms == 0.0f),
                          "%s x %.2f at %s: a RAMP_UP motor is never kick-started (the mixer agreed above)", CUE_NAMES[c],
                          (double)gain, LEVEL_TITLES[lv]);
                    CHECK(!(ch.kick_lo_ramp && ch.kick_lo_ms > 0.0f) && !(ch.kick_hi_ramp && ch.kick_hi_ms > 0.0f) &&
                              ch.kick_lo_ramp <= (p->env_lo == RUMBLE_ENV_RAMP_UP) && ch.kick_hi_ramp <= (p->env_hi == RUMBLE_ENV_RAMP_UP),
                          "%s x %.2f at %s: kick_*_ramp marks only a withheld RAMP_UP kick", CUE_NAMES[c], (double)gain,
                          LEVEL_TITLES[lv]);
                    CHECK(ch.sustain_applies == (c == RUMBLE_CUE_QUAKE_TREMOR || c == RUMBLE_CUE_LOW_HP),
                          "%s: Sustain applies only to the SUSTAIN and AMBIENT buses", CUE_NAMES[c]);
                    if (pass == 2 && ch.sustain_applies)
                        CHECK(ch.plays == (h != 0) && plo == 0.0f && phi == 0.0f && slo == 0 && shi == 0 && ch.mix_lo == 0.0f &&
                                  ch.curve_lo == 0 && ch.curve_hi == 0,
                              "%s x %.2f at %s: Sustain 0 plays it silently (mix %f / %f, report %u / %u)", CUE_NAMES[c],
                              (double)gain, LEVEL_TITLES[lv], (double)plo, (double)phi, slo, shi);
                }
    }
    rumble_set_sustain(sustain0);
    rumble_set_master(master0);
    rumble_hard_stop(true);
    /* worked example the UI shows: HIT_LIGHT at gain 1.00 */
    const RumblePreset *hl = rumble_preset(RUMBLE_CUE_HIT_LIGHT);
    CalChain hi = cal_chain(hl, 1.0f, 1.0f), lo = cal_chain(hl, 1.0f, 0.4f);
    CHECK(st_near(hi.mix_lo, 0.45, 1e-6) && st_near(hi.mix_hi, 0.95, 1e-6) &&
              hi.curve_lo == (uint16_t)lrintf(65535.0f * (CAL_DEF_FLOOR_LO + (1.0f - CAL_DEF_FLOOR_LO) * powf(hi.mix_lo, CAL_DEF_GAMMA))) &&
              hi.curve_hi == (uint16_t)lrintf(65535.0f * (CAL_DEF_FLOOR_HI + (1.0f - CAL_DEF_FLOOR_HI) * powf(hi.mix_hi, CAL_DEF_GAMMA))) &&
              hi.kick_lo_ms == RMB_KICK_LO_MS && hi.kick_hi_ms == 0.0f && hi.kick_lo_lands && !hi.kick_hi_lands,
          "HIT_LIGHT at High: mix 0.45 / 0.95, curve by the formula, low motor kicked (0.45 < 0.60)");
    /* the RAMP_UP swell: both motors' targets (0.55 / 0.50) are under RMB_KICK_MAX_TARGET, so before
     * Wave 4 the swell opened with a 100 % kick. rumble_play() now withholds the kick from a RAMP_UP
     * motor at every strength: the swell starts from rest. */
    const RumblePreset *ps = rumble_preset(RUMBLE_CUE_PORTAL_SWELL);
    CalChain sw = cal_chain(ps, 1.0f, 1.0f), sq = cal_chain(ps, 0.4f, 0.4f);
    CHECK(ps->env_lo == RUMBLE_ENV_RAMP_UP && ps->env_hi == RUMBLE_ENV_RAMP_UP && sw.kick_lo_ms == 0.0f &&
              sw.kick_hi_ms == 0.0f && !sw.kick_lo_lands && !sw.kick_hi_lands && sw.kick_lo_ramp && sw.kick_hi_ramp,
          "PORTAL_SWELL at High: no kick-start on either RAMP_UP motor (kick %.0f / %.0f ms, withheld %d / %d)",
          (double)sw.kick_lo_ms, (double)sw.kick_hi_ms, sw.kick_lo_ramp, sw.kick_hi_ramp);
    CHECK(sq.kick_lo_ms == 0.0f && sq.kick_hi_ms == 0.0f && sq.kick_lo_ramp && sq.kick_hi_ramp,
          "PORTAL_SWELL x 0.40 at Low: no kick-start either");
    {                                    /* ... and through the real mixer: the report never jumps to 100 % */
        rumble_hard_stop(true);
        cal_mixer_tick(2000.0f);
        rumble_set_master(1.0f);
        uint32_t h = cal_play(ps, 1.0f, RUMBLE_CUE_PORTAL_SWELL, "test", 0);
        RumbleDebug d;
        rumble_debug(&d);
        uint16_t early_lo = 0, early_hi = 0;
        int rising = 1;
        float prev = 0.0f;
        for (int k = 0; k < 60; k++) {
            cal_mixer_tick(1.0f);
            RumbleDebug e;
            rumble_debug(&e);
            if (e.sent_lo > early_lo) early_lo = e.sent_lo;
            if (e.sent_hi > early_hi) early_hi = e.sent_hi;
            if (e.mix_lo + 1e-6f < prev) rising = 0;
            prev = e.mix_lo;
        }
        CHECK(h && d.kick_lo_ms == 0.0f && d.kick_hi_ms == 0.0f && early_lo < sw.curve_lo && early_hi < sw.curve_hi && rising,
              "PORTAL_SWELL through the mixer: no kick armed, the first 60 ms stay below the ramp's top (%u / %u of %u / %u)",
              early_lo, early_hi, sw.curve_lo, sw.curve_hi);
        rumble_hard_stop(true);
        cal_mixer_tick(2000.0f);
        rumble_set_master(master0);
    }
    /* CHEST_OPEN mixes the two: a RAMP_UP low motor (never kicked) and a SQUARE-family high motor whose
     * kick depends on the target (0.65 at gain 1.00 is over RMB_KICK_MAX_TARGET; x 0.75 is under it) */
    const RumblePreset *co = rumble_preset(RUMBLE_CUE_CHEST_OPEN);
    CalChain c1 = cal_chain(co, 1.0f, 1.0f), c2 = cal_chain(co, 0.75f, 1.0f);
    CHECK(co->env_lo == RUMBLE_ENV_RAMP_UP && co->env_hi != RUMBLE_ENV_RAMP_UP && c1.kick_lo_ms == 0.0f && c1.kick_lo_ramp &&
              c1.kick_hi_ms == (co->high < RMB_KICK_MAX_TARGET ? RMB_KICK_HI_MS : 0.0f) && !c1.kick_hi_ramp,
          "CHEST_OPEN at gain 1.00: the RAMP_UP low motor is not kicked; the high motor follows its target");
    CHECK(c2.kick_lo_ms == 0.0f && c2.kick_lo_ramp &&
              c2.kick_hi_ms == (co->high * 0.75f < RMB_KICK_MAX_TARGET ? RMB_KICK_HI_MS : 0.0f) && c2.kick_hi_lands == (c2.kick_hi_ms > 0.0f),
          "CHEST_OPEN x 0.75: the low motor still is not kicked; the high motor's kick lands when armed");
    /* LOW_HP: AMBIENT bus, so x Sustain x master before the curve, and never kick-started */
    const RumblePreset *lh = rumble_preset(RUMBLE_CUE_LOW_HP);
    CalChain l1 = cal_chain(lh, 1.0f, 1.0f), l2 = cal_chain(lh, 1.0f, rumble_level_gain(RUMBLE_LOW));
    CHECK(st_near(l1.mix_lo, (double)lh->low * (double)rumble_get_sustain(), 1e-6) && l1.mix_hi == 0.0f && l1.curve_hi == 0 &&
              l1.kick_lo_ms == 0.0f && l1.kick_hi_ms == 0.0f && !l1.kick_lo_ramp && l1.sustain_applies && l1.plays,
          "LOW_HP at High: mix = preset x Sustain (%f), high motor silent, no kick-start", (double)l1.mix_lo);
    CHECK(st_near(l2.mix_lo, (double)lh->low * (double)rumble_get_sustain() * (double)rumble_level_gain(RUMBLE_LOW), 1e-6) &&
              l2.curve_lo < l1.curve_lo && l2.curve_lo > 0,
          "LOW_HP at Low: ALBW Rumble Strength scales it before the curve (%f, report %u < %u)", (double)l2.mix_lo,
          l2.curve_lo, l1.curve_lo);
    CHECK(!cal_chain(lh, 1.0f, rumble_level_gain(RUMBLE_OFF)).plays, "LOW_HP at Off: refused");
    CHECK(st_near(lo.mix_lo, 0.18, 1e-6) && st_near(lo.mix_hi, 0.38, 1e-6) && lo.kick_lo_ms == RMB_KICK_LO_MS &&
              lo.kick_hi_ms == RMB_KICK_HI_MS,
          "HIT_LIGHT at Low: master scales the mix before the curve, both motors kicked");
    CalChain tr = cal_chain(rumble_preset(RUMBLE_CUE_QUAKE_TREMOR), 1.0f, 1.0f);
    CHECK(st_near(tr.mix_lo, 0.45 * (double)rumble_get_sustain(), 1e-6) && tr.kick_lo_ms == 0.0f && tr.sustain_applies,
          "QUAKE_TREMOR: Sustain scales the loop bus, no kick-start");
    CalChain none = cal_chain(NULL, 1.0f, 1.0f);
    CHECK(!none.plays && none.curve_lo == 0, "no preset: silent chain");
}

/* ---- every scripted scenario, at 60 Hz */
static void st_scenarios(void) {
    static const struct {
        const char *id;
        int light, heavy, element, guards, deaths, events, sfx, impulses, tremors;
        int pulses;                              /* Low-HP pulses with the heartbeat ON (OFF: always 0) */
    } EXP[] = {
        {"upgrade_light_to_heavy", 1, 1, 0, 0, 0, 0, 0, 0, 0, 0}, {"merge_200ms", 1, 1, 0, 0, 0, 0, 0, 0, 0, 0},
        {"death_flow", 1, 0, 0, 0, 1, 0, 0, 0, 0, 0},             {"shield_double_tap", 0, 0, 0, 2, 0, 0, 0, 0, 0, 0},
        {"grace_window", 1, 0, 0, 0, 0, 0, 0, 0, 0, 0},           {"feather_action_then_hp", 1, 0, 0, 0, 0, 0, 0, 0, 0, 0},
        {"spin_action_and_sfx", 0, 0, 0, 0, 0, 1, 1, 0, 0, 0},    {"hammer_sfx_and_quake", 0, 0, 0, 0, 0, 0, 1, 1, 0, 0},
        {"damage_blocks_quake", 0, 1, 0, 0, 0, 0, 0, 0, 0, 0},    {"tremor_cap_4s", 0, 0, 0, 0, 0, 0, 0, 1, 1, 0},
        {"element_same_frame", 0, 0, 1, 0, 0, 0, 0, 0, 0, 0},     {"element_then_hp", 0, 0, 1, 0, 0, 0, 0, 0, 0, 0},
        {"ko_hp_only_twice", 0, 0, 0, 0, 2, 0, 0, 0, 0, 0},       {"low_hp_heartbeat", 0, 1, 0, 0, 1, 1, 0, 0, 0, 4},
    };
    const float dt = 1000.0f / 60.0f;
    CHECK(CAL_SCENARIO_N == (int)(sizeof EXP / sizeof *EXP), "%d scenarios, %d expectations", CAL_SCENARIO_N,
          (int)(sizeof EXP / sizeof *EXP));
    for (int i = 0; i < CAL_SCENARIO_N; i++) {
        const Scenario *sc = &SCENARIOS[i];
        int ei = -1;
        for (int k = 0; k < (int)(sizeof EXP / sizeof *EXP); k++)
            if (!strcmp(EXP[k].id, sc->id)) ei = k;
        CHECK(ei >= 0, "scenario %s has no expectation", sc->id);
        CHECK(sc->n >= 1 && sc->n <= CAL_MAX_STEPS && sc->expect[0], "scenario %s: step count %d", sc->id, sc->n);
        for (int k = 1; k < sc->n; k++) CHECK(sc->steps[k].at > sc->steps[k - 1].at, "scenario %s: step %d out of order", sc->id, k);
        if (ei < 0) continue;
        /* heartbeat OFF (the default) for every scenario; ON as well for the ones that expect pulses */
        for (int on = 0; on <= (EXP[ei].pulses > 0); on++) {
            rumble_hooks_set_low_hp(on);
            st_sim_fresh();
            if (sc->grace_test) {
                cal_sim_reset();
                g.sim_active = 1;
            }
            RumbleHooksStats s0 = st_stats();
            cal_script_start(sc, 0);
            for (float t = 0.0f; t < sc->steps[sc->n - 1].at + 700.0f; t += dt) cal_step(dt);
            RumbleHooksStats s1 = st_stats();
            CHECK((int)(s1.hits_light - s0.hits_light) == EXP[ei].light && (int)(s1.hits_heavy - s0.hits_heavy) == EXP[ei].heavy &&
                      (int)(s1.hits_element - s0.hits_element) == EXP[ei].element && (int)(s1.guards - s0.guards) == EXP[ei].guards &&
                      (int)(s1.deaths - s0.deaths) == EXP[ei].deaths &&
                      (int)(s1.action_events - s0.action_events) == EXP[ei].events && (int)(s1.sfx_cues - s0.sfx_cues) == EXP[ei].sfx &&
                      (int)(s1.quake_impulses - s0.quake_impulses) == EXP[ei].impulses &&
                      (int)(s1.quake_tremors - s0.quake_tremors) == EXP[ei].tremors,
                  "scenario %s (heartbeat %s): light %u heavy %u element %u guards %u deaths %u events %u sfx %u impulses %u "
                  "tremors %u",
                  sc->id, on ? "on" : "off", s1.hits_light - s0.hits_light, s1.hits_heavy - s0.hits_heavy,
                  s1.hits_element - s0.hits_element, s1.guards - s0.guards, s1.deaths - s0.deaths,
                  s1.action_events - s0.action_events, s1.sfx_cues - s0.sfx_cues, s1.quake_impulses - s0.quake_impulses,
                  s1.quake_tremors - s0.quake_tremors);
            CHECK((int)(s1.low_hp_pulses - s0.low_hp_pulses) == (on ? EXP[ei].pulses : 0),
                  "scenario %s (heartbeat %s): %u Low-HP pulse(s), want %d", sc->id, on ? "on" : "off",
                  s1.low_hp_pulses - s0.low_hp_pulses, on ? EXP[ei].pulses : 0);
            CHECK(!g.script || g.script_i >= g.script->n, "scenario %s ran to its last step", sc->id);
        }
        rumble_hooks_set_low_hp(0);
    }
    /* at the assumed preset lengths no camera quake preset can hold the tremor threshold for 250 ms */
    for (int i = 0; i < CAL_QUAKE_PRESETS; i++)
        CHECK(cal_quake_preset_ms_above(i, RMH_QUAKE_TREMOR_LEVEL) < (int)RMH_QUAKE_TREMOR_HOLD_MS &&
                  st_near(g.q_amp[i], 0.10 + 0.10 * i, 1e-6) && g.q_frames[i] == CAL_QUAKE_DEF_FRAMES,
              "quake preset %d default assumption", i);
}

/* ---- API validation (handlers called directly, no socket) */
static void st_api(void) {
    const char *b;
    uint64_t rev;
    st_sim_fresh();

    /* strength + sustain */
    ST_OK("/api/strength", NULL, "\"levels\":[{\"level\":0,\"name\":\"Off\",\"master\":0,\"percent\":0}");
    b = st_req("/api/strength", NULL);
    CHECK(strstr(b, "\"name\":\"Low\",\"master\":0.4,\"percent\":40") && strstr(b, "\"name\":\"Medium\",\"master\":0.7,\"percent\":70") &&
              strstr(b, "\"name\":\"High\",\"master\":1,\"percent\":100"),
          "strength levels Off 0 / Low 40 / Medium 70 / High 100: %.200s", b);
    CHECK(strstr(b, "\"curve\":{\"floor_lo\":0.18,\"floor_hi\":0.12,\"gamma\":1.15") && strstr(b, "\"kick_max_target\":0.6") &&
              strstr(b, "\"kick_lo_ms\":30,\"kick_hi_ms\":16"),
          "strength reports the ERM curve and kick-start constants");
    rev = g.tuning_rev;
    ST_OK("/api/strength", "{\"level\":\"low\"}", "\"level_name\":\"Low\"");
    CHECK(st_near(rumble_get_master(), 0.4, 1e-6) && g.tuning_rev == rev + 1, "level low -> master 0.40");
    ST_OK("/api/strength", "{\"level\":2}", "\"percent\":70");
    CHECK(st_near(rumble_get_master(), 0.7, 1e-6), "level 2 -> master 0.70");
    ST_OK("/api/strength", "{\"level\":\"OFF\"}", "\"level_name\":\"Off\"");
    CHECK(rumble_get_master() == 0.0f, "level off -> master 0");
    ST_OK("/api/strength", "{\"percent\":55}", "\"level_name\":\"Custom\"");
    CHECK(st_near(rumble_get_master(), 0.55, 1e-6), "custom percent -> master 0.55");
    ST_OK("/api/strength", "{\"master\":1}", "\"level_name\":\"High\"");
    ST_OK("/api/strength", "{\"sustain_percent\":30}", "\"sustain_percent\":30");
    CHECK(st_near(rumble_get_sustain(), 0.3, 1e-6) && rumble_get_master() == 1.0f, "sustain 30 %% leaves the master alone");
    ST_OK("/api/strength", "{\"level\":\"high\",\"sustain\":0.6}", "\"sustain\":0.6");
    CHECK(st_near(rumble_get_sustain(), 0.6, 1e-6), "sustain restored");
    rev = g.tuning_rev;
    static const char *const bad_strength[] = {
        "{}",                 "{\"level\":4}",       "{\"level\":\"loud\"}",       "{\"level\":1.5}",       "{\"percent\":101}",
        "{\"percent\":-1}",   "{\"percent\":\"x\"}", "{\"master\":2}",             "{\"master\":-0.1}",     "{\"sustain\":1.5}",
        "{\"sustain_percent\":101}", "{\"sustain_percent\":[]}", "{\"level\":1,\"percent\":40}", "{\"sustain\":0.5,\"sustain_percent\":50}",
        "{\"volume\":3}"};
    for (int i = 0; i < (int)(sizeof bad_strength / sizeof *bad_strength); i++) ST_ERR("/api/strength", bad_strength[i], 400);
    CHECK(g.tuning_rev == rev && rumble_get_master() == 1.0f && st_near(rumble_get_sustain(), 0.6, 1e-6),
          "rejected strength requests change nothing");

    /* signal-chain telemetry */
    static const char *const chain_keys[] = {"\"preset_lo\":", "\"preset_hi\":", "\"event_gain\":", "\"albw_master\":",
                                             "\"sustain\":",   "\"sustain_applies\":", "\"mix_lo\":", "\"mix_hi\":",
                                             "\"curve_lo\":",  "\"curve_hi\":",  "\"curve_lo_pct\":", "\"curve_hi_pct\":",
                                             "\"kick_lo_ms\":", "\"kick_hi_ms\":", "\"kick_ms\":", "\"plays\":"};
    st_calm(1300.0f);
    b = st_req("/api/play", "{\"cue\":\"HIT_LIGHT\",\"gain\":1,\"use_edited\":0}");
    CHECK(st_status == 200 && strstr(b, "\"ok\":true") && strstr(b, "\"chain\":{\"plays\":true,\"preset_lo\":0.45,\"preset_hi\":0.95,"
                                                                  "\"event_gain\":1,\"albw_master\":1,\"sustain\":0.6,"
                                                                  "\"sustain_applies\":false,\"mix_lo\":0.45,\"mix_hi\":0.95"),
          "/api/play reports the chain: %.300s", b);
    CHECK(strstr(b, "\"kick_lo_lands\":true,\"kick_hi_lands\":false"), "chain kick-start lands flags: %.300s", b);
    for (int i = 0; i < (int)(sizeof chain_keys / sizeof *chain_keys); i++)
        CHECK(strstr(b, chain_keys[i]) != NULL, "chain telemetry is missing %s", chain_keys[i]);
    CHECK(strstr(b, "\"kick_lo_ms\":30,\"kick_hi_ms\":0,\"kick_ms\":30"), "chain kick-start: %.300s", b);
    b = st_req("/api/strength", NULL);
    CHECK(strstr(b, "\"last\":{") && strstr(b, "\"cue_name\":\"HIT_LIGHT\",\"source\":\"api\",\"set\":\"stock\",\"outcome\":\"new\"") &&
              st_count(b, "\"curve_lo_pct\":") == 5,
          "strength.last carries the last cue's chain and four tiers: %.300s", strstr(b, "\"last\"") ? strstr(b, "\"last\"") : b);
    ST_OK("/api/strength", "{\"level\":\"low\"}", "\"albw_master\":0.4,\"sustain\":0.6,\"sustain_applies\":false,\"mix_lo\":0.18,\"mix_hi\":0.38");
    ST_OK("/api/strength", "{\"level\":\"high\"}", "\"mix_lo\":0.45,\"mix_hi\":0.95");
    ST_ERR("/api/play", "{\"cue\":20}", 400);
    CHECK(strstr(st_body, "0..19"), "cue range message names 0..19: %s", st_body);
    ST_ERR("/api/play", "{\"cue\":\"NOPE\"}", 400);
    ST_OK("/api/play", "{\"cue\":18,\"gain\":0.5}", "\"event_gain\":0.5");
    b = st_req("/api/play", "{\"cue\":19,\"gain\":1,\"use_edited\":0}");
    CHECK(st_status == 200 && strstr(b, "\"chain\":{\"plays\":true,\"preset_lo\":0.25,\"preset_hi\":0,\"event_gain\":1,\"albw_master\":1,"
                                        "\"sustain\":0.6,\"sustain_applies\":true,\"mix_lo\":0.15,\"mix_hi\":0") &&
              strstr(b, "\"kick_lo_ms\":0,\"kick_hi_ms\":0,\"kick_ms\":0,\"kick_lo_lands\":false,\"kick_hi_lands\":false,"
                        "\"kick_lo_ramp\":false,\"kick_hi_ramp\":false"),
          "/api/play LOW_HP (cue 19): AMBIENT bus chain, x Sustain, no kick: %.400s", b);
    ST_OK("/api/play", "{\"cue\":\"LOW_HP\",\"gain\":1}", "\"ok\":true");
    rumble_hard_stop(true);
    cal_mixer_tick(2000.0f);
    b = st_req("/api/play", "{\"cue\":\"PORTAL_SWELL\",\"gain\":1,\"use_edited\":0}");
    CHECK(st_status == 200 && strstr(b, "\"kick_lo_ms\":0,\"kick_hi_ms\":0,\"kick_ms\":0,\"kick_lo_lands\":false,\"kick_hi_lands\":false,"
                                        "\"kick_lo_ramp\":true,\"kick_hi_ramp\":true"),
          "/api/play PORTAL_SWELL: both RAMP_UP motors report a withheld kick: %.400s", b);
    rumble_hard_stop(true);
    cal_mixer_tick(2000.0f);

    /* damage feathering */
    b = st_req("/api/damage", NULL);
    CHECK(st_status == 200 && strstr(b, "\"matrix\":{\"quarter_hearts\":[1,2,4,6,8,12,16],\"hearts\":[\"1/4\",\"1/2\",\"1\",\"1.5\","
                                         "\"2\",\"3\",\"4+\"],\"levels\":[{\"name\":\"Off\",\"percent\":0},{\"name\":\"Low\","
                                         "\"percent\":40},{\"name\":\"Medium\",\"percent\":70},{\"name\":\"High\",\"percent\":100}]"),
          "GET /api/damage: matrix header: %.200s", strstr(b, "\"matrix\"") ? strstr(b, "\"matrix\"") : b);
    CHECK(st_count(b, "\"kind_gain\":") == 28 && st_count(b, "\"tiers\":[") == 28 && st_count(b, "\"curve_lo_pct\":") == 112,
          "matrix: 4 rows x 7 heart amounts x 4 strength levels (%d cells, %d tier entries)", st_count(b, "\"kind_gain\":"),
          st_count(b, "\"curve_lo_pct\":"));
    CHECK(strstr(b, "\"kind\":\"light\"") && strstr(b, "\"kind\":\"heavy\"") && strstr(b, "\"kind\":\"element\"") &&
              strstr(b, "\"kind\":\"hp_only\"") && strstr(b, "\"kind\":\"guard\""),
          "matrix rows and kinds");
    CHECK(strstr(b, "{\"quarter_hearts\":4,\"hearts\":1,\"resolved_kind\":\"Light\",\"cue\":0,\"cue_name\":\"HIT_LIGHT\",\"gain\":0.7,"
                    "\"kind_gain\":0.7,\"reachable\":true"),
          "light row, 1 heart: HIT_LIGHT x 0.70");
    CHECK(strstr(b, "{\"quarter_hearts\":4,\"hearts\":1,\"resolved_kind\":\"Element\",\"cue\":2,\"cue_name\":\"HIT_ELEMENT\","
                    "\"gain\":0.742857,\"kind_gain\":0.742857,\"reachable\":true"),
          "element row, 1 heart: stays HIT_ELEMENT x 0.742857 (the formula value is reachable)");
    CHECK(strstr(b, "{\"quarter_hearts\":8,\"hearts\":2,\"resolved_kind\":\"Heavy\",\"cue\":1,\"cue_name\":\"HIT_HEAVY\",\"gain\":0.742857,"
                    "\"kind_gain\":1,\"reachable\":false"),
          "element row, 2 hearts: the Heavy-sized drop outranks the Element action");
    ST_OK("/api/damage?kind=light&quarter_hearts=4", NULL, "\"preview\":{\"quarter_hearts\":4");
    CHECK(strstr(st_body, "rumble_hooks_damage_gain(Light, 4) = 0.70") && strstr(st_body, "data_0070FB60+0x10)+0x598"),
          "damage preview carries the code / data trace");
    ST_OK("/api/damage?kind=auto&quarter_hearts=8", NULL, "\"cue_name\":\"HIT_HEAVY\",\"gain\":0.742857");
    ST_ERR("/api/damage?kind=bogus", NULL, 400);
    ST_ERR("/api/damage?kind=light&quarter_hearts=99", NULL, 400);
    ST_ERR("/api/damage?kind=light&quarter_hearts=abc", NULL, 400);
    ST_ERR("/api/damage?quarter_hearts=4", NULL, 400);

    st_calm(1300.0f);
    RumbleHooksStats s0 = st_stats();
    int hp0 = g.sample.hp;
    b = st_req("/api/damage", "{\"kind\":\"light\",\"quarter_hearts\":4}");
    CHECK(st_status == 200 && strstr(b, "\"resolved_kind\":\"Light\",\"cue_name\":\"HIT_LIGHT\",\"gain\":0.7") &&
              strstr(b, "\"fired\":[{\"cue\":0,\"cue_name\":\"HIT_LIGHT\",\"gain\":0.7,\"outcome\":\"new\",\"played\":true}]") &&
              strstr(b, "\"via\":\"observe\""),
          "POST /api/damage light 1 heart: %.300s", b);
    CHECK(st_stats().hits_light == s0.hits_light + 1 && g.sample.hp == hp0 - 4, "it went through the observer: hit counted, HP %d -> %d",
          hp0, g.sample.hp);
    st_calm(1300.0f);
    CHECK(g.sample.action == CAL_NEUTRAL_ACTION, "the damage action is released afterwards");
    ST_OK("/api/damage", "{\"kind\":\"heavy\",\"quarter_hearts\":16}", "\"fired\":[{\"cue\":1,\"cue_name\":\"HIT_HEAVY\",\"gain\":1,");
    st_calm(1300.0f);
    s0 = st_stats();
    ST_OK("/api/damage", "{\"kind\":\"element\",\"quarter_hearts\":4}",
          "\"fired\":[{\"cue\":2,\"cue_name\":\"HIT_ELEMENT\",\"gain\":0.742857,\"outcome\":\"new\",\"played\":true}]");
    CHECK(strstr(st_body, "keeps a Light-sized HP drop") && st_stats().hits_element == s0.hits_element + 1 &&
              st_stats().hits_light == s0.hits_light,
          "element + 1-heart drop in one frame: one Element hit, explained: %.300s", st_body);
    st_calm(1300.0f);
    s0 = st_stats();
    ST_OK("/api/damage", "{\"kind\":\"element\",\"quarter_hearts\":4,\"hp_lag_ms\":100}",
          "\"fired\":[{\"cue\":2,\"cue_name\":\"HIT_ELEMENT\",\"gain\":0.85,");
    st_calm(200.0f);
    CHECK(st_near(g.last_hook_gain, 0.55 + 0.45 * 3.0 / 7.0, 1e-6) && g.last_hook_cue == RUMBLE_CUE_HIT_ELEMENT &&
              st_stats().hits_element == s0.hits_element + 1 && st_stats().hits_light == s0.hits_light,
          "element, HP lag 100 ms: the late drop replays HIT_ELEMENT feathered, no Light hit (last hook %d x %f)",
          g.last_hook_cue, (double)g.last_hook_gain);
    st_calm(1300.0f);
    ST_OK("/api/damage", "{\"kind\":\"element\",\"quarter_hearts\":8}", "\"fired\":[{\"cue\":1,\"cue_name\":\"HIT_HEAVY\",\"gain\":0.742857,");
    st_calm(1300.0f);
    ST_OK("/api/damage", "{\"kind\":\"element\",\"quarter_hearts\":0}", "\"fired\":[{\"cue\":2,\"cue_name\":\"HIT_ELEMENT\",\"gain\":0.85,");
    st_calm(1300.0f);
    ST_OK("/api/damage", "{\"kind\":\"auto\",\"quarter_hearts\":8}", "\"fired\":[{\"cue\":1,\"cue_name\":\"HIT_HEAVY\",\"gain\":0.742857,");
    st_calm(1300.0f);
    ST_OK("/api/damage", "{\"kind\":\"guard\"}", "\"fired\":[{\"cue\":3,\"cue_name\":\"GUARD\",\"gain\":1,");
    st_calm(1300.0f);
    s0 = st_stats();
    hp0 = g.sample.hp;
    ST_OK("/api/damage", "{\"kind\":\"element\",\"quarter_hearts\":4,\"via\":\"direct\"}",
          "\"fired\":[{\"cue\":2,\"cue_name\":\"HIT_ELEMENT\",\"gain\":0.742857,\"outcome\":\"new\"");
    CHECK(st_hits(&s0) == st_hits((RumbleHooksStats[]){st_stats()}) && g.sample.hp == hp0, "a direct test bypasses the observer and the HP");
    st_calm(1300.0f);
    ST_OK("/api/damage", "{\"kind\":\"light\",\"quarter_hearts\":16,\"via\":\"direct\"}", "\"cue_name\":\"HIT_LIGHT\",\"gain\":1,");
    st_calm(1300.0f);
    s0 = st_stats();
    ST_OK("/api/damage", "{\"kind\":\"light\",\"quarter_hearts\":1,\"hp_lag_ms\":100}",
          "\"fired\":[{\"cue\":0,\"cue_name\":\"HIT_LIGHT\",\"gain\":0.75,");
    st_calm(200.0f);
    CHECK(st_near(g.last_hook_gain, 0.40, 1e-6) && g.last_hook_cue == RUMBLE_CUE_HIT_LIGHT && st_stats().hits_light == s0.hits_light + 1,
          "HP lag 100 ms: the late drop replays HIT_LIGHT at 0.40 (last hook gain %f)", (double)g.last_hook_gain);
    st_calm(1300.0f);
    s0 = st_stats();
    uint32_t cl = g.cue_count[RUMBLE_CUE_HIT_LIGHT], chv = g.cue_count[RUMBLE_CUE_HIT_HEAVY];
    b = st_req("/api/damage", "{\"kind\":\"light\",\"staircase\":true}");
    CHECK(st_status == 200 && st_count(b, "\"at_ms\":") == 7 && strstr(b, "\"quarter_hearts\":16,\"hearts\":\"4+\",\"cue_name\":\"HIT_HEAVY\",\"gain\":1"),
          "staircase: 7 steps predicted: %.200s", b);
    st_calm(100.0f + 7.0f * CAL_STAIR_GAP_MS + 500.0f);
    CHECK(st_stats().hits_light == s0.hits_light + 4 && st_stats().hits_heavy == s0.hits_heavy + 3 &&
              g.cue_count[RUMBLE_CUE_HIT_LIGHT] == cl + 4 && g.cue_count[RUMBLE_CUE_HIT_HEAVY] == chv + 3 && g.sample.hp == 80 - 49,
          "staircase ran: 4 light + 3 heavy hits, HP 80 -> %d", g.sample.hp);
    static const char *const bad_damage[] = {
        "{}",                                           "{\"kind\":\"bogus\"}",
        "{\"kind\":3}",                                 "{\"kind\":\"light\",\"quarter_hearts\":-1}",
        "{\"kind\":\"light\",\"quarter_hearts\":81}",   "{\"kind\":\"light\",\"quarter_hearts\":1.5}",
        "{\"kind\":\"light\",\"quarter_hearts\":\"x\"}", "{\"kind\":\"light\",\"via\":\"psychic\"}",
        "{\"kind\":\"hp_only\",\"quarter_hearts\":0}",  "{\"kind\":\"light\",\"hp_lag_ms\":5000}",
        "{\"kind\":\"light\",\"hp_lag_ms\":-5}",        "{\"kind\":\"light\",\"via\":\"direct\",\"hp_lag_ms\":50}",
        "{\"kind\":\"light\",\"staircase\":true,\"via\":\"direct\"}", "{\"kind\":\"light\",\"staircase\":\"yes\"}"};
    s0 = st_stats();
    for (int i = 0; i < (int)(sizeof bad_damage / sizeof *bad_damage); i++) ST_ERR("/api/damage", bad_damage[i], 400);
    CHECK(st_hits(&s0) == st_hits((RumbleHooksStats[]){st_stats()}), "rejected damage requests fire nothing");

    /* effect-sound observer */
    b = st_req("/api/sfx", NULL);
    CHECK(st_status == 200 && st_count(b, "\"expect_allow\":") == CAL_SFX_N && strstr(b, "\"queue_cap\":64,\"label_max\":63") &&
              strstr(b, "func_0040A7EC"),
          "GET /api/sfx: %d samples, queue size, source", st_count(b, "\"expect_allow\":"));
    ST_OK("/api/sfx?label=SE_BombL_EXPLOSION", NULL,
          "\"preview\":{\"label\":\"SE_BombL_EXPLOSION\",\"matched\":true,\"cue\":7,\"cue_name\":\"EXPLOSION\",\"gain\":1,");
    ST_OK("/api/sfx?label=SE_PL_JUMP", NULL, "\"preview\":{\"label\":\"SE_PL_JUMP\",\"matched\":false,\"cue\":null");
    ST_ERR("/api/sfx?label=bad-label", NULL, 400);
    ST_ERR("/api/sfx?label=", NULL, 400);
    st_calm(1300.0f);
    s0 = st_stats();
    ST_OK("/api/sfx", "{\"label\":\"SE_BombL_EXPLOSION\"}",
          "\"fired\":[{\"cue\":7,\"cue_name\":\"EXPLOSION\",\"gain\":1,\"outcome\":\"new\",\"played\":true}]");
    CHECK(st_stats().sfx_cues == s0.sfx_cues + 1 && strstr(st_body, "\"chain\":{") && strstr(st_body, "\"tiers\":["),
          "POST /api/sfx went through rumble_hooks_sfx_name and the frame drain");
    ST_OK("/api/sfx", "{\"label\":\"SE_PL_DASH_FOOTSTEPS\"}", "\"matched\":false");
    CHECK(strstr(st_body, "\"fired\":[]") && st_stats().sfx_cues == s0.sfx_cues + 1, "a denied label fires nothing: %.200s", st_body);
    ST_OK("/api/sfx", "{\"label\":\"SE_EN_DAMAGE\",\"preview\":true}", "\"cue_name\":\"HIT_CONFIRM\",\"gain\":0.85");
    CHECK(!strstr(st_body, "\"fired\"") && st_stats().sfx_cues == s0.sfx_cues + 1, "preview classifies without firing");
    static const char *const bad_sfx[] = {
        "{}", "{\"label\":\"\"}", "{\"label\":\"has space\"}", "{\"label\":7}", "{\"label\":\"SE_X\",\"preview\":\"yes\"}",
        "{\"label\":\"0123456789012345678901234567890123456789012345678901234567890123\"}", "{\"label\":\"SE_\\u00e9\"}"};
    for (int i = 0; i < (int)(sizeof bad_sfx / sizeof *bad_sfx); i++) ST_ERR("/api/sfx", bad_sfx[i], 400);
    CHECK(st_stats().sfx_cues == s0.sfx_cues + 1, "rejected SFX requests queue nothing");

    /* action edges */
    st_calm(1300.0f);
    s0 = st_stats();
    b = st_req("/api/action", "{\"action\":\"0x2E\"}");
    CHECK(st_status == 200 && strstr(b, "\"state\":\"State_SwordRolling\",\"group\":\"Action Event\"") &&
              strstr(b, "\"event_cue\":10,\"event_cue_name\":\"SPIN_ATTACK\",\"event_gain\":0.85") &&
              strstr(b, "\"fired\":[{\"cue\":10,\"cue_name\":\"SPIN_ATTACK\",\"gain\":0.85,\"outcome\":\"new\",\"played\":true}]") &&
              strstr(b, "action row 0x2E State_SwordRolling entered"),
          "POST /api/action 0x2E: %.300s", b);
    CHECK(st_stats().action_events == s0.action_events + 1, "action_events +1");
    st_calm(1300.0f);
    CHECK(g.sample.action == CAL_NEUTRAL_ACTION, "the action is released after hold_ms");
    ST_OK("/api/action", "{\"action\":11,\"quarter_hearts\":4,\"hold_ms\":100}", "\"fired\":[{\"cue\":0,\"cue_name\":\"HIT_LIGHT\",\"gain\":0.7,");
    st_calm(1300.0f);
    ST_OK("/api/action", "{\"action\":\"0x2E\",\"sfx\":\"SE_PL_Sword_SWING_360\"}", "\"outcome\":\"merged\"");
    CHECK(st_count(st_body, "\"cue_name\":\"SPIN_ATTACK\",\"gain\":") >= 2 && strstr(st_body, "2 sources, one voice"),
          "action + SFX on the same cue: one voice, the rule says so");
    st_calm(1300.0f);
    ST_OK("/api/action", "{\"action\":0}", "\"fired\":[]");
    ST_OK("/api/hook/action", "{\"action\":\"0x44\"}", "\"state\":\"untracked action row (never a cue)\"");
    st_calm(1300.0f);
    s0 = st_stats();
    ST_OK("/api/hook/action", "{\"scenario\":\"spin_action_and_sfx\"}", "\"scenario\":\"spin_action_and_sfx\"");
    st_calm(700.0f);
    CHECK(st_stats().action_events == s0.action_events + 1 && st_stats().sfx_cues == s0.sfx_cues + 1,
          "scenario through the /api/hook/action alias");
    static const char *const bad_action[] = {"{}", "{\"action\":178}", "{\"action\":-1}", "{\"action\":1.5}",
                                             "{\"action\":\"zz\"}", "{\"scenario\":\"nope\"}",
                                             "{\"action\":11,\"quarter_hearts\":99}", "{\"action\":11,\"sfx\":\"bad label\"}",
                                             "{\"action\":11,\"hold_ms\":\"x\"}"};
    s0 = st_stats();
    for (int i = 0; i < (int)(sizeof bad_action / sizeof *bad_action); i++) ST_ERR("/api/action", bad_action[i], 400);
    CHECK(st_hits(&s0) == st_hits((RumbleHooksStats[]){st_stats()}) && st_stats().action_events == s0.action_events,
          "rejected action requests fire nothing");

    /* gameplay moments */
    b = st_req("/api/moments", NULL);
    CHECK(st_status == 200 && st_count(b, "\"stimuli\":{") == CAL_MOMENT_N &&
              strstr(b, "\"groups\":[\"Damage Taken\",\"Sword & Combat\",\"Items & World\",\"Bosses & Quakes\"]"),
          "GET /api/moments: %d moments in four groups", st_count(b, "\"stimuli\":{"));
    CHECK(strstr(b, "data_0070FB60+0x10)+0x598") && strstr(b, "data_0070FB60+0x14)+0x42") && strstr(b, "data_00708998+0x18)+0x184") &&
              strstr(b, "func_0040A7EC") && strstr(b, "cooldown"),
          "moments carry the HP, action, camera-quake and SFX traces and the cooldown rule");
    st_calm(1300.0f);
    ST_OK("/api/moment", "{\"id\":\"bomb\"}", "\"fired\":[{\"cue\":7,\"cue_name\":\"EXPLOSION\",\"gain\":0.8,\"outcome\":\"new\",\"played\":true}]");
    st_calm(1300.0f);
    ST_OK("/api/moment", "{\"id\":\"dash_bonk\"}", "\"combined\":true");
    CHECK(st_count(strstr(st_body, "\"fired\"") ? strstr(st_body, "\"fired\"") : "", "\"cue_name\":\"QUAKE_IMPULSE\"") == 3,
          "dash bonk: action, camera quake and SFX all land on QUAKE_IMPULSE");
    st_calm(1300.0f);
    ST_ERR("/api/moment", "{}", 400);
    ST_ERR("/api/moment", "{\"id\":\"nope\"}", 400);
    ST_ERR("/api/moment", "{\"id\":5}", 400);

    /* HP and camera quake */
    ST_OK("/api/hook/hp", "{\"hp\":40}", "\"hp\":40,\"hp_max\":80,\"probe_player_hp\":40");
    st_calm(400.0f);
    ST_OK("/api/hook/hp", "{\"delta\":4}", "\"fired\":[{\"cue\":0,\"cue_name\":\"HIT_LIGHT\",\"gain\":0.7,");
    st_calm(1300.0f);
    ST_OK("/api/hook/hp", "{\"to_zero\":true}", "\"fired\":[{\"cue\":4,\"cue_name\":\"DEATH\",\"gain\":1,");
    ST_OK("/api/hook/hp", "{\"refill\":true}", "\"hp\":80,\"hp_max\":80,\"probe_player_hp\":80,\"fired\":[]");
    ST_OK("/api/hook/hp", "{\"unknown\":true}", "\"hp\":-1,\"hp_max\":80,\"probe_player_hp\":-1");
    ST_OK("/api/hook/hp", "{\"hp\":80}", "\"probe_player_hp\":80,\"fired\":[]");
    static const char *const bad_hp[] = {"{}", "{\"hp\":81}", "{\"hp\":-1}", "{\"hp\":2.5}", "{\"delta\":2.5}", "{\"delta\":-1}",
                                         "{\"delta\":\"x\"}", "{\"to_zero\":\"x\"}", "{\"max_hp\":11}", "{\"max_hp\":84}",
                                         "{\"max_hp\":13}", "{\"max_hp\":\"x\"}", "{\"max_hp\":12.5}", "{\"max_hp\":12,\"hp\":13}",
                                         "{\"max_hp\":16,\"delta\":17}"};
    for (int i = 0; i < (int)(sizeof bad_hp / sizeof *bad_hp); i++) ST_ERR("/api/hook/hp", bad_hp[i], 400);
    CHECK(g.hp_max == CAL_HP_INIT && g.sample.hp == 80 && albw_rumble_player_max_hp() == 80,
          "rejected HP requests leave the HP and the max HP alone (%d / %d)", g.sample.hp, g.hp_max);

    /* max HP and the opt-in Low-HP heartbeat */
    CHECK(rumble_hooks_get_low_hp() == 0, "the Low-HP heartbeat is off unless asked for");
    b = st_req("/api/hook/low_hp", NULL);
    CHECK(st_status == 200 && strstr(b, "{\"enabled\":false,\"state\":\"off\"") && strstr(b, "\"max_hp\":80,\"threshold\":12") &&
              strstr(b, "\"interval_ms\":1300,\"post_hit_ms\":1500,\"max_hp_min\":12,\"max_hp_max\":80,\"unknown_max_threshold\":4") &&
              st_count(b, "\"hearts\":") == 18 && strstr(b, "{\"max_hp\":12,\"hearts\":3,\"threshold\":4}") &&
              strstr(b, "{\"max_hp\":16,\"hearts\":4,\"threshold\":6}") && strstr(b, "{\"max_hp\":24,\"hearts\":6,\"threshold\":8}") &&
              strstr(b, "{\"max_hp\":32,\"hearts\":8,\"threshold\":10}") && strstr(b, "{\"max_hp\":40,\"hearts\":10,\"threshold\":12}") &&
              strstr(b, "\"probe_player_max_hp\":80"),
          "GET /api/hook/low_hp: switch, live threshold and the table for 3..20 hearts: %.300s", b);
    CHECK(strstr(b, "0x58..0x60") && strstr(b, "0x7C") && strstr(b, "0x91..0x97") && strstr(b, "0x0B..0x29") &&
              strstr(b, "\"sustain_applies\":true") && st_count(b, "\"curve_lo_pct\":") == 5,
          "Low-HP report lists the muting rows, the AMBIENT-bus chain and its four strength tiers");
    b = st_req("/api/hook/hp", "{\"max_hp\":12}");
    CHECK(st_status == 200 && strstr(b, "\"hp\":12,\"hp_max\":12,\"probe_player_hp\":12,\"fired\":[]") &&
              strstr(b, "\"probe_player_max_hp\":12") && strstr(b, "\"max_hp\":12,\"threshold\":4") && g.observed.max_hp == 12,
          "max_hp 12: the HP is clamped through a re-baseline, nothing fires, the probe reads 12: %.300s", b);
    ST_OK("/api/hook/low_hp", "{\"enabled\":true}", "{\"enabled\":true,\"state\":\"not_low\"");
    CHECK(rumble_hooks_get_low_hp() == 1, "POST /api/hook/low_hp drives rumble_hooks_set_low_hp");
    s0 = st_stats();
    b = st_req("/api/hook/hp", "{\"hp\":4}");
    CHECK(st_status == 200 && strstr(b, "\"fired\":[{\"cue\":1,\"cue_name\":\"HIT_HEAVY\"") &&
              strstr(b, "\"low_hp\":{\"enabled\":true,\"state\":\"muted\"") && strstr(b, "\"is_low\":true,\"wait_ms_est\":1500"),
          "dropping to 1 heart is a hit first: the heartbeat waits RMH_LOW_HP_POST_HIT_MS: %.400s", b);
    st_calm(RMH_LOW_HP_POST_HIT_MS - 100.0f);
    CHECK(st_stats().low_hp_pulses == s0.low_hp_pulses, "no pulse inside the post-hit quiet window");
    st_calm(200.0f);
    CHECK(st_stats().low_hp_pulses == s0.low_hp_pulses + 1 && g.last_hook_cue == RUMBLE_CUE_LOW_HP && g.last_hook_gain == 1.0f,
          "the first pulse fires when the quiet window ends (LOW_HP x 1.00)");
    ST_OK("/api/hook/low_hp", NULL, "{\"enabled\":true,\"state\":\"beating\"");
    ST_OK("/api/state", NULL, "\"low_hp_pulses\":");
    CHECK(strstr(st_body, "\"low_hp\":{\"enabled\":true,\"state\":\"beating\"") && strstr(st_body, "\"probe_player_max_hp\":12"),
          "/api/state carries the heartbeat status and the max-HP probe");
    /* the fields index.html's Low-HP panel reads from /api/state */
    CHECK(strstr(st_body, "\"RMH_LOW_HP_INTERVAL_MS\":1300") && strstr(st_body, "\"RMH_LOW_HP_POST_HIT_MS\":1500") &&
              strstr(st_body, "\"RMH_MAX_HP_OFS\":") && strstr(st_body, "\"status\":\"beating: HP 4 <= threshold 4") &&
              strstr(st_body, "\"hp\":4,\"max_hp\":12,\"threshold\":4,\"is_low\":true") && strstr(st_body, "\"pulses\":") &&
              strstr(st_body, "\"max_hp\":12,\"quake\":"),
          "/api/state: Low-HP constants, status text, threshold and the observed max HP: %.200s",
          strstr(st_body, "\"low_hp\":{") ? strstr(st_body, "\"low_hp\":{") : st_body);
    ST_OK("/api/hook/hp", "{\"max_hp\":80,\"hp\":13}", "\"hp\":13,\"hp_max\":80,\"probe_player_hp\":13,\"fired\":[]");
    CHECK(strstr(st_body, "\"state\":\"not_low\"") && strstr(st_body, "\"threshold\":12"), "HP 13 of 80 is above the threshold of 12");
    ST_OK("/api/hook/hp", "{\"max_hp\":12,\"hp\":6}", "\"hp\":6,\"hp_max\":12");
    st_calm(RMH_LOW_HP_POST_HIT_MS + RMH_LOW_HP_INTERVAL_MS);
    s0 = st_stats();
    ST_OK("/api/hook/hp", "{\"max_hp\":80,\"hp\":16}", "\"hp\":16,\"hp_max\":80,\"probe_player_hp\":16,\"fired\":[]");
    CHECK(st_stats().low_hp_pulses == s0.low_hp_pulses,
          "combined max_hp + hp update does not fire a spurious intermediate LOW_HP pulse");
    ST_OK("/api/hook/hp", "{\"refill\":true}", "\"hp\":80,\"hp_max\":80");
    st_calm(RMH_LOW_HP_POST_HIT_MS + 200.0f);
    ST_OK("/api/strength", "{\"sustain_percent\":0}", "\"sustain_percent\":0");
    s0 = st_stats();
    b = st_req("/api/moment", "{\"id\":\"low_hp\"}");
    CHECK(st_status == 200 && strstr(b, "\"fired\":[{\"cue\":19,\"cue_name\":\"LOW_HP\",\"gain\":1,\"outcome\":\"new\",\"played\":true}]") &&
              strstr(b, "\"sustain\":0,\"sustain_applies\":true,\"mix_lo\":0,\"mix_hi\":0,\"curve_lo\":0,\"curve_hi\":0") &&
              st_stats().low_hp_pulses == s0.low_hp_pulses + 1 && st_hits(&s0) == st_hits((RumbleHooksStats[]){st_stats()}),
          "Low-HP moment at Sustain 0: the pulse is counted and plays silently, no hit: %.400s", b);
    {
        float plo = 0.0f;
        uint16_t slo = 0;
        for (int k = 0; k < 300; k++) {
            cal_step(2.0f);
            RumbleDebug d;
            rumble_debug(&d);
            if (d.mix_lo > plo) plo = d.mix_lo;
            if (d.sent_lo > slo) slo = d.sent_lo;
        }
        CHECK(plo == 0.0f && slo == 0, "rumble_sustain = 0: the heartbeat never reaches the motor (mix %f, report %u)",
              (double)plo, slo);
    }
    ST_OK("/api/strength", "{\"sustain\":0.6}", "\"sustain\":0.6");
    ST_OK("/api/hook/low_hp", "{\"enabled\":false}", "{\"enabled\":false,\"state\":\"off\"");
    CHECK(rumble_hooks_get_low_hp() == 0, "heartbeat switched off again");
    ST_OK("/api/hook/hp", "{\"refill\":true}", "\"hp\":80,\"hp_max\":80");
    st_calm(RMH_LOW_HP_INTERVAL_MS + 100.0f);
    s0 = st_stats();
    b = st_req("/api/moment", "{\"id\":\"low_hp\"}");
    CHECK(st_status == 200 && strstr(b, "\"fired\":[]") && strstr(b, "Low-HP heartbeat off") &&
              st_stats().low_hp_pulses == s0.low_hp_pulses,
          "Low-HP moment with the heartbeat off: nothing fires and the response says why: %.300s", b);
    st_calm(RMH_LOW_HP_INTERVAL_MS * 2.0f);
    CHECK(st_stats().low_hp_pulses == s0.low_hp_pulses, "off: Link stays at 1 heart and the motor stays quiet");
    static const char *const bad_low[] = {"{}", "{\"enabled\":\"x\"}", "{\"enabled\":[]}", "{\"on\":true}"};
    for (int i = 0; i < (int)(sizeof bad_low / sizeof *bad_low); i++) ST_ERR("/api/hook/low_hp", bad_low[i], 400);
    CHECK(rumble_hooks_get_low_hp() == 0, "rejected Low-HP requests change nothing");
    ST_OK("/api/hook/hp", "{\"max_hp\":12,\"refill\":true}", "\"hp\":12,\"hp_max\":12");
    st_calm(1300.0f);
    s0 = st_stats();
    b = st_req("/api/moment", "{\"id\":\"dmg_heavy_four\"}");
    CHECK(st_status == 200 && strstr(b, "\"cue_name\":\"HIT_HEAVY\"") && !strstr(b, "\"DEATH\"") &&
              st_stats().deaths == s0.deaths,
          "dmg_heavy_four at max_hp 12 raises max_hp instead of firing DEATH: %.200s", b);
    st_calm(1300.0f);
    ST_OK("/api/hook/hp", "{\"max_hp\":12,\"refill\":true}", "\"hp\":12,\"hp_max\":12");
    st_calm(1300.0f);
    s0 = st_stats();
    ST_OK("/api/damage", "{\"kind\":\"heavy\",\"quarter_hearts\":16}", "\"cue_name\":\"HIT_HEAVY\",\"gain\":1");
    CHECK(st_stats().deaths == s0.deaths, "damage feathering 16 qh at max_hp 12 avoids HTTP 400 and DEATH");
    st_calm(1300.0f);
    ST_OK("/api/hook/hp", "{\"max_hp\":20,\"refill\":true}", "\"hp\":20,\"hp_max\":20");
    st_calm(1300.0f);
    s0 = st_stats();
    ST_OK("/api/damage", "{\"kind\":\"light\",\"staircase\":true}", "\"staircase\":true");
    st_calm(100.0f + 7.0f * CAL_STAIR_GAP_MS + 500.0f);
    CHECK(st_stats().deaths == s0.deaths && st_stats().hits_light == s0.hits_light + 4 &&
              st_stats().hits_heavy == s0.hits_heavy + 3,
          "staircase at max_hp 20 completes all 7 hits without KO (deaths %u)",
          (unsigned)(st_stats().deaths - s0.deaths));
    ST_OK("/api/hook/hp", "{\"max_hp\":80,\"refill\":true}", "\"hp\":80,\"hp_max\":80,\"probe_player_hp\":80");
    st_neutral();
    st_calm(1300.0f);
    ST_OK("/api/hook/quake", "{\"mode\":\"preset\",\"preset\":7}", "\"fired\":[{\"cue\":5,\"cue_name\":\"QUAKE_IMPULSE\",\"gain\":1,");
    st_calm(1300.0f);
    rev = g.tuning_rev;
    ST_OK("/api/hook/quake", "{\"mode\":\"preset\",\"preset\":0,\"amp\":0.3,\"frames\":30,\"fire\":false}",
          "{\"preset\":0,\"amp\":0.3,\"frames\":30,\"level\":0.6,\"ms\":500,");
    CHECK(g.tuning_rev == rev + 1 && !strstr(st_body, "\"fired\""), "editing a preset assumption bumps tuning_rev and fires nothing");
    ST_OK("/api/hook/quake", "{\"mode\":\"preset\",\"reset\":true}", "{\"preset\":0,\"amp\":0.1,\"frames\":12,");
    ST_OK("/api/hook/quake", "{\"mode\":\"poll\",\"level\":0.5,\"hold_ms\":100}", "\"quake\":0.5");
    st_calm(400.0f);
    ST_OK("/api/hook/quake", "{\"mode\":\"push\",\"magnitude\":0.6,\"duration_ms\":0}", "\"fired\":[{\"cue\":5,\"cue_name\":\"QUAKE_IMPULSE\",\"gain\":0.6,");
    CHECK(g.sample.quake < 0.0f, "a push test takes the polled source offline");
    ST_OK("/api/hook/quake", "{\"mode\":\"poll\",\"level\":0}", "\"quake\":0");
    static const char *const bad_quake[] = {"{}", "{\"mode\":\"bogus\"}", "{\"mode\":\"preset\"}", "{\"mode\":\"preset\",\"preset\":9}",
                                            "{\"mode\":\"preset\",\"preset\":-1}", "{\"mode\":\"preset\",\"preset\":1,\"amp\":3}",
                                            "{\"mode\":\"preset\",\"preset\":1,\"frames\":0}",
                                            "{\"mode\":\"preset\",\"preset\":1,\"frames\":2.5}", "{\"mode\":\"poll\",\"level\":\"x\"}"};
    for (int i = 0; i < (int)(sizeof bad_quake / sizeof *bad_quake); i++) ST_ERR("/api/hook/quake", bad_quake[i], 400);

    /* presets and the trigger catalog */
    b = st_req("/api/presets", NULL);
    CHECK(st_status == 200 && st_count(b, "\"stock\":{") == RUMBLE_CUE_COUNT && st_count(b, "\"stock_tiers\":[") == RUMBLE_CUE_COUNT &&
              strstr(b, "\"count\":20") && strstr(b, "\"name\":\"SHOT_KICK\"") && strstr(b, "\"name\":\"LOW_HP\""),
          "GET /api/presets: %d cues", st_count(b, "\"stock\":{"));
    b = st_req("/api/triggers", NULL);
    CHECK(st_status == 200 && st_count(b, "\"group\":\"Action Event\"") == CAL_ACTION_EVENT_N && strstr(b, "\"count\":65") &&
              st_count(b, "\"site\":") == CAL_QUAKE_PRESETS && st_count(b, "\"expect_allow\":") == CAL_SFX_N,
          "GET /api/triggers: 65 actions (%d events), quake presets, SFX samples", st_count(b, "\"group\":\"Action Event\""));
    CHECK(!strstr(b, "weak stub") && !strstr(b, "inactive in the game") && !strstr(b, "not identified") && strstr(b, "live in ALBW"),
          "the trigger catalog describes the HP / quake probes as live");
    CHECK(strstr(b, "State_FireShot") && strstr(b, "State_HookShotHooked") && strstr(b, "State_SandRodShot") &&
              strstr(b, "State_IceRodShot") && strstr(b, "State_BowLightShot"),
          "the trigger catalog lists the five P2 action rows");
    CHECK(strstr(b, "\"low_hp\":{\"enabled\":false,\"state\":\"off\"") && strstr(b, "\"table\":[{\"max_hp\":12,\"hearts\":3,\"threshold\":4}") &&
              strstr(b, "{\"max_hp\":80,\"hearts\":20,\"threshold\":12}") && strstr(b, "\"mutes\":[") && strstr(b, "0x599"),
          "the trigger catalog carries the Low-HP heartbeat: switch, threshold table, mutes, max-HP probe");
    rev = g.tuning_rev;
    ST_OK("/api/presets/update", "{\"cue\":18,\"preset\":{\"low\":0.5}}", "\"modified\":true");
    CHECK(g.edited[RUMBLE_CUE_SHOT_KICK].low == 0.5f && g.tuning_rev == rev + 1 && strstr(st_body, "\"tiers\":["),
          "cue 18 is editable and returns its strength tiers");
    ST_OK("/api/presets/update", "{\"cue\":\"SHOT_KICK\",\"preset\":{\"cat\":\"SHOT_KICK\"}}", "\"cat_name\":\"SHOT_KICK\"");
    ST_OK("/api/presets/update", "{\"cue\":19,\"preset\":{\"low\":0.3}}", "\"modified\":true");
    CHECK(g.edited[RUMBLE_CUE_LOW_HP].low == 0.3f && strstr(st_body, "\"tiers\":["), "cue 19 (LOW_HP) is editable");
    ST_OK("/api/presets/update", "{\"cue\":\"LOW_HP\",\"preset\":{\"cat\":\"LOW_HP\"}}", "\"cat_name\":\"LOW_HP\"");
    ST_ERR("/api/presets/update", "{\"cue\":20,\"preset\":{\"low\":0.5}}", 400);
    CHECK(strstr(st_body, "0..19"), "preset update range message: %s", st_body);
    ST_OK("/api/presets/update",
          "{\"batch\":[{\"cue\":\"HIT_LIGHT\",\"preset\":{\"low\":0.4}},{\"cue\":\"LOW_HP\",\"preset\":{\"low\":0.2}}]}", "\"ok\":true");
    CHECK(g.edited[RUMBLE_CUE_HIT_LIGHT].low == 0.4f && g.edited[RUMBLE_CUE_LOW_HP].low == 0.2f, "batch import reaches cue 19");
    ST_ERR("/api/presets/update", "{\"batch\":[{\"cue\":19,\"preset\":{}},{\"cue\":19,\"preset\":{}}]}", 400);
    ST_ERR("/api/presets/update", "{\"batch\":[{\"cue\":20,\"preset\":{}}]}", 400);
    ST_OK("/api/presets/reset", "{\"cue\":\"all\"}", "\"ok\":true");
    CHECK(cal_presets_equal(&g.edited[RUMBLE_CUE_SHOT_KICK], rumble_preset(RUMBLE_CUE_SHOT_KICK)) &&
              cal_presets_equal(&g.edited[RUMBLE_CUE_HIT_LIGHT], rumble_preset(RUMBLE_CUE_HIT_LIGHT)) &&
              cal_presets_equal(&g.edited[RUMBLE_CUE_LOW_HP], rumble_preset(RUMBLE_CUE_LOW_HP)),
          "reset all restores stock");
    ST_ERR("/api/presets/reset", "{\"cue\":20}", 400);
    ST_ERR("/api/nope", "{}", 404);
    ST_ERR("/api/nope", NULL, 404);
    ST_ERR("/api/moment", NULL, 404);                       /* POST-only route: api_get does not answer it */
    ST_OK("/api/config", NULL, "\"master\":1,");
    ST_OK("/api/hook/reset", "{}", "\"ok\":true");
    CHECK(!g.sim_active && data_0070FB60 == 0 && data_00708998 == 0 && albw_rumble_player_hp() == -1,
          "hook reset returns the tool to the no-game state");
    free(st_body);
    st_body = NULL;
}

/* ---- Wave 4, bug #1: an Element damage action and the HP drop of the same hit, with direct samples */
static void st_wave4_hits(void) {
    const double el4 = 0.55 + 0.45 * 3.0 / 7.0, hv8 = 0.55 + 0.45 * 6.0 / 14.0;
    RumbleHooksSample s = {1, 0, 80, -1.0f, 80};
    RumbleHooksStats a, b;
    rumble_hard_stop(true);
    cal_mixer_tick(2000.0f);
    rumble_hooks_reset();
    st_run(&s, RMH_GRACE_MS + 100.0f, 16);
#define ST_REST()                 \
    do {                          \
        s.action = 0;             \
        s.hp = 80;                \
        st_run(&s, 1300.0f, 16);  \
        a = st_stats();           \
        g.cap_n = 0;              \
    } while (0)
#define ST_CAP1(c, gn) (g.cap_n == 1 && g.cap[0].cue == (c) && st_near(g.cap[0].gain, (gn), 1e-6) && g.cap[0].outcome != CAL_OUT_REJECT)

    ST_REST();
    s.action = 0x15;
    s.hp = 76;
    st_step(&s, 16);
    b = st_stats();
    CHECK(ST_CAP1(RUMBLE_CUE_HIT_ELEMENT, el4) && b.hits_element == a.hits_element + 1 && b.hits_light == a.hits_light &&
              b.hits_heavy == a.hits_heavy,
          "Element action + 1-heart drop in one frame: one HIT_ELEMENT x 0.742857, no Light hit (%d cue(s), %s x %f)", g.cap_n,
          g.cap_n ? CUE_NAMES[g.cap[0].cue] : "-", g.cap_n ? (double)g.cap[0].gain : 0.0);

    ST_REST();
    s.action = 0x1F;
    s.hp = 79;
    st_step(&s, 16);
    b = st_stats();
    CHECK(ST_CAP1(RUMBLE_CUE_HIT_ELEMENT, 0.55) && b.hits_element == a.hits_element + 1 && b.hits_light == a.hits_light,
          "fire action + 1/4-heart drop in one frame: HIT_ELEMENT x 0.55");

    ST_REST();
    s.action = 0x15;
    s.hp = 72;
    st_step(&s, 16);
    b = st_stats();
    CHECK(ST_CAP1(RUMBLE_CUE_HIT_HEAVY, hv8) && b.hits_heavy == a.hits_heavy + 1 && b.hits_element == a.hits_element,
          "Element action + 2-heart drop in one frame: the Heavy hit outranks it (HIT_HEAVY x 0.742857)");

    ST_REST();
    s.action = 0x15;
    st_step(&s, 16);
    CHECK(ST_CAP1(RUMBLE_CUE_HIT_ELEMENT, 0.85), "Element action, HP not dropped yet: HIT_ELEMENT at the fallback gain 0.85");
    st_run(&s, 96.0f, 16);
    g.cap_n = 0;
    s.hp = 76;
    st_step(&s, 16);
    b = st_stats();
    CHECK(ST_CAP1(RUMBLE_CUE_HIT_ELEMENT, el4) && b.hits_element == a.hits_element + 1 && b.hits_light == a.hits_light,
          "the 1-heart drop 100 ms later is the same Element hit: HIT_ELEMENT replayed x 0.742857, one hit counted "
          "(%d cue(s), %s, element +%u, light +%u)",
          g.cap_n, g.cap_n ? CUE_NAMES[g.cap[0].cue] : "-", b.hits_element - a.hits_element, b.hits_light - a.hits_light);

    ST_REST();
    s.action = 0x15;
    st_step(&s, 16);
    st_run(&s, 96.0f, 16);
    g.cap_n = 0;
    s.hp = 72;
    st_step(&s, 16);
    b = st_stats();
    CHECK(ST_CAP1(RUMBLE_CUE_HIT_HEAVY, hv8) && b.hits_element == a.hits_element + 1 && b.hits_heavy == a.hits_heavy + 1,
          "a lagged 2-heart drop after an Element action: the Heavy hit still upgrades it");

    ST_REST();
    s.action = 0x15;
    st_step(&s, 16);
    st_run(&s, RMH_MERGE_MS + 48.0f, 16);
    g.cap_n = 0;
    s.hp = 76;
    st_step(&s, 16);
    b = st_stats();
    CHECK(ST_CAP1(RUMBLE_CUE_HIT_LIGHT, 0.70) && b.hits_element == a.hits_element + 1 && b.hits_light == a.hits_light + 1,
          "a 1-heart drop after RMH_MERGE_MS is a separate Light hit");

    ST_REST();
    s.action = 0x0B;
    st_step(&s, 16);
    st_run(&s, 96.0f, 16);
    g.cap_n = 0;
    s.hp = 76;
    st_step(&s, 16);
    b = st_stats();
    CHECK(ST_CAP1(RUMBLE_CUE_HIT_LIGHT, 0.70) && b.hits_light == a.hits_light + 1 && b.hits_element == a.hits_element,
          "a lagged drop after a Light action still replays HIT_LIGHT (the Element rule does not leak)");

    ST_REST();
    s.action = 0x0B;
    st_step(&s, 16);
    st_run(&s, RMH_MERGE_MS + 48.0f, 16);
    g.cap_n = 0;
    s.action = 0x15;
    st_step(&s, 16);
    b = st_stats();
    CHECK(ST_CAP1(RUMBLE_CUE_HIT_ELEMENT, 0.85) && b.hits_element == a.hits_element + 1,
          "an Element action entered from a Light damage action is an Element hit");
    st_run(&s, RMH_MERGE_MS + 48.0f, 16);
    g.cap_n = 0;
    s.action = 0x1F;
    st_step(&s, 16);
    CHECK(g.cap_n == 0 && st_stats().hits_element == b.hits_element, "Element -> Element (shock -> fire) is the same hit: silent");

    ST_REST();
    s.action = 0x15;
    s.hp = 0;
    st_step(&s, 16);
    b = st_stats();
    CHECK(ST_CAP1(RUMBLE_CUE_DEATH, 1.0) && b.deaths == a.deaths + 1 && st_hits(&b) == st_hits(&a),
          "an Element action whose drop reaches HP 0 is a KO, not a hit");
    ST_REST();
#undef ST_REST
#undef ST_CAP1
}

/* ---- the opt-in Low-HP heartbeat (Wave 4, P3) */
static void st_low_hp(void) {
    static const struct {
        int max, t;
    } TH[] = {{12, 4}, {16, 6}, {20, 6}, {24, 8}, {28, 8}, {32, 10}, {36, 10}, {40, 12},
              {44, 12}, {60, 12}, {80, 12}, {-1, 4}, {0, 4}};
    for (int i = 0; i < (int)(sizeof TH / sizeof *TH); i++) {
        int m = TH[i].max, t = TH[i].t, ok = 1;
        for (int hp = -1; hp <= 80; hp++)
            if (rumble_hooks_is_low_hp(hp, m) != (hp >= 1 && hp <= t)) ok = 0;
        CHECK(ok && cal_low_hp_threshold(m) == t, "low-HP threshold for max HP %d: %d quarter hearts (tool reads %d)", m, t,
              cal_low_hp_threshold(m));
    }
    const RumblePreset *lh = rumble_preset(RUMBLE_CUE_LOW_HP);
    float master0 = rumble_get_master(), sustain0 = rumble_get_sustain();
    RumbleHooksSample s = {1, 0, -1, -1.0f, 80};
    uint32_t p0;
#define ST_FRESH()                              \
    do {                                        \
        rumble_hard_stop(true);                 \
        cal_mixer_tick(2000.0f);                \
        rumble_hooks_reset();                   \
        st_run(&s, RMH_GRACE_MS + 20.0f, 10);   \
        p0 = st_stats().low_hp_pulses;          \
        g.cap_n = 0;                            \
    } while (0)
#define ST_P() ((int)(st_stats().low_hp_pulses - p0))

    /* off by default: Link at 1 heart, nothing */
    CHECK(rumble_hooks_get_low_hp() == 0, "heartbeat off at the start of the section");
    ST_FRESH();
    s.hp = 4;
    st_run(&s, 3000.0f, 10);
    CHECK(ST_P() == 0 && g.cap_n == 0, "heartbeat off: 3 s at 1 heart fire nothing (%d pulse(s), %d cue(s))", ST_P(), g.cap_n);

    /* on: the switch reads back and survives rumble_hooks_reset() */
    rumble_hooks_set_low_hp(1);
    CHECK(rumble_hooks_get_low_hp() == 1, "rumble_hooks_set_low_hp(1) reads back");
    rumble_hooks_set_low_hp(7);
    CHECK(rumble_hooks_get_low_hp() == 1, "any non-zero value turns it on (reads back 1)");
    rumble_hooks_reset();
    CHECK(rumble_hooks_get_low_hp() == 1, "the switch survives rumble_hooks_reset()");

    /* first pulse on the first armed low frame, then every RMH_LOW_HP_INTERVAL_MS */
    s = (RumbleHooksSample){1, 0, -1, -1.0f, 80};
    ST_FRESH();
    CHECK(ST_P() == 0, "HP unknown: silent");
    s.hp = 4;                                    /* the HP source appearing is not a drop */
    RumbleHooksStats h0 = st_stats();
    st_step(&s, 10);
    CHECK(ST_P() == 1 && g.cap_n == 1 && g.cap[0].cue == RUMBLE_CUE_LOW_HP && g.cap[0].gain == 1.0f &&
              g.cap[0].outcome == CAL_OUT_NEW && st_hits(&h0) == st_hits((RumbleHooksStats[]){st_stats()}),
          "first low frame: LOW_HP x 1.00, counted, not a hit (%d pulse(s), %d cue(s))", ST_P(), g.cap_n);
    {
        RumbleDebug d;
        rumble_debug(&d);
        CHECK(st_near(d.mix_lo, (double)lh->low * (double)rumble_get_sustain() * (double)rumble_get_master(), 1e-5) &&
                  d.mix_hi == 0.0f && d.kick_lo_ms == 0.0f && d.kick_hi_ms == 0.0f,
              "the pulse is low-motor only, x Sustain x master, never kick-started (mix %f / %f, kick %.0f / %.0f)",
              (double)d.mix_lo, (double)d.mix_hi, (double)d.kick_lo_ms, (double)d.kick_hi_ms);
    }
    st_run(&s, RMH_LOW_HP_INTERVAL_MS - 30.0f, 10);
    CHECK(ST_P() == 1, "no second pulse before RMH_LOW_HP_INTERVAL_MS");
    st_run(&s, 60.0f, 10);
    CHECK(ST_P() == 2, "second pulse after RMH_LOW_HP_INTERVAL_MS (%d)", ST_P());
    st_run(&s, 3.0f * RMH_LOW_HP_INTERVAL_MS + 200.0f, 10);
    CHECK(ST_P() == 5, "it keeps beating: 5 pulses in 4 intervals and a bit (%d)", ST_P());

    /* a hit mutes it for RMH_LOW_HP_POST_HIT_MS */
    p0 = st_stats().low_hp_pulses;
    h0 = st_stats();
    s.hp = 3;
    st_step(&s, 10);
    CHECK(st_stats().hits_light == h0.hits_light + 1, "a 1/4-heart drop while low is still a Light hit");
    st_run(&s, RMH_LOW_HP_POST_HIT_MS - 40.0f, 10);
    CHECK(ST_P() == 0, "no pulse for RMH_LOW_HP_POST_HIT_MS after a hit (%d)", ST_P());
    st_run(&s, 80.0f, 10);
    CHECK(ST_P() == 1, "the heartbeat resumes after the post-hit quiet window (%d)", ST_P());

    /* the threshold follows the max HP */
    s.hp = 5;
    s.max_hp = 12;
    st_run(&s, RMH_LOW_HP_INTERVAL_MS + 100.0f, 10);
    p0 = st_stats().low_hp_pulses;
    st_run(&s, RMH_LOW_HP_INTERVAL_MS + 100.0f, 10);
    CHECK(ST_P() == 0, "HP 5 of max 12 (threshold 4): silent");
    s.max_hp = 80;
    st_run(&s, 30.0f, 10);
    CHECK(ST_P() == 1, "HP 5 of max 80 (threshold 12): beats (%d)", ST_P());
    s.hp = 13;
    st_run(&s, RMH_LOW_HP_INTERVAL_MS + 100.0f, 10);
    CHECK(ST_P() == 1, "HP 13 of max 80: above the threshold, silent");
    s.max_hp = -1;
    s.hp = 4;                                    /* 13 -> 4 is a Heavy hit: wait out its quiet window */
    st_run(&s, RMH_LOW_HP_POST_HIT_MS + 100.0f, 10);
    CHECK(ST_P() == 2, "max HP unknown: the smallest threshold (4) still applies (%d)", ST_P());

    /* KO mutes it; HP rising from 0 (the HP-only unlatch) brings it back */
    s.max_hp = 80;
    s.hp = 0;
    st_step(&s, 10);
    p0 = st_stats().low_hp_pulses;
    st_run(&s, RMH_LOW_HP_INTERVAL_MS + 300.0f, 10);
    CHECK(ST_P() == 0, "KO'd at HP 0: silent");
    s.hp = 4;
    st_run(&s, 30.0f, 10);
    CHECK(ST_P() == 1, "HP back above 0 at 1 heart: the heartbeat returns without an action change (%d)", ST_P());
    s.action = 0x98;                             /* death action with HP left, then Resurge: latched */
    st_step(&s, 10);
    p0 = st_stats().low_hp_pulses;
    st_run(&s, RMH_LOW_HP_INTERVAL_MS + 300.0f, 10);
    s.action = 0x9A;
    st_run(&s, RMH_LOW_HP_INTERVAL_MS + 300.0f, 10);
    CHECK(ST_P() == 0, "death action and Resurge: silent while the KO latch holds (%d)", ST_P());
    s.action = 0;
    st_run(&s, 30.0f, 10);
    CHECK(ST_P() == 1, "back in a normal action: beats again (%d)", ST_P());

    /* a refused pulse is not counted and is retried: ALBW Rumble Strength Off */
    st_run(&s, RMH_LOW_HP_INTERVAL_MS + 100.0f, 10);
    rumble_set_master(0.0f);
    p0 = st_stats().low_hp_pulses;
    uint64_t ev0 = g.event_seq;
    st_run(&s, 2.0f * RMH_LOW_HP_INTERVAL_MS, 10);
    CHECK(ST_P() == 0, "strength Off: rumble_play() refuses the pulse, so none is counted (%d)", ST_P());
    CHECK(g.event_seq - ev0 <= 4, "a pulse refused on every frame is logged about once a second, not per frame (%u lines)",
          (unsigned)(g.event_seq - ev0));
    rumble_set_master(master0);
    st_run(&s, 30.0f, 10);
    CHECK(ST_P() == 1, "strength back on: the pulse fires at once (%d)", ST_P());

    /* AMBIENT bus: ducked to RMB_DUCK_LEVEL while a NORMAL-tier transient plays */
    {
        rumble_hard_stop(true);
        cal_mixer_tick(2000.0f);
        RumblePreset tr = {.low = 0.0f, .high = 0.5f, .dur_lo_ms = 0, .dur_hi_ms = 100, .bus = RUMBLE_BUS_TRANSIENT,
                           .tier = RUMBLE_TIER_NORMAL};
        uint32_t hl = rumble_play(lh, 1.0f), ht = rumble_play(&tr, 1.0f);
        cal_mixer_tick(1.0f);
        RumbleDebug d;
        rumble_debug(&d);
        CHECK(hl && ht && d.duck == RMB_DUCK_LEVEL &&
                  st_near(d.mix_lo, (double)lh->low * RMB_DUCK_LEVEL * (double)rumble_get_sustain() * (double)rumble_get_master(), 1e-5),
              "LOW_HP under a NORMAL-tier transient: ducked to RMB_DUCK_LEVEL (mix %f, duck %f)", (double)d.mix_lo,
              (double)d.duck);
        rumble_hard_stop(true);
        cal_mixer_tick(2000.0f);
    }

    /* every action row, through the image: the heartbeat beats unless the row is a death, damage or
     * CAL_LOW_HP_MUTES row (the tool's copy of rumble_hooks.c's static rmh_action_mutes_low_hp()), and
     * cal_low_hp_gate() (the UI's status line) agrees with the observer */
    int rows_beat = 0, rows_mute = 0;
    for (int act = 0; act < RMH_ACTION_COUNT; act++) {
        rumble_hard_stop(true);
        cal_mixer_tick(2000.0f);
        cal_sim_reset();
        g.sample.action = act;
        g.sample.hp = CAL_LOW_HP_QH;
        p0 = st_stats().low_hp_pulses;
        cal_sim_arm();
        cal_step(10.0f);
        cal_step(10.0f);
        int death = rumble_hooks_action_is_death(act), dmg = cal_action_in_damage(act);
        int want = !death && !dmg && !cal_action_mutes_low_hp(act);
        CalLowHp gt = cal_low_hp_gate(g.sample.valid, g.sample.hp, g.hp_max, g.sample.action, g.ko_est, 0.0);
        CHECK(ST_P() == want, "action row 0x%02X at 1 heart: %d pulse(s), want %d (death %d, damage %d, mute row %d)",
              (unsigned)act, ST_P(), want, death, dmg, cal_action_mutes_low_hp(act) != NULL);
        CHECK(gt.state == (want ? CAL_LHP_WAIT : CAL_LHP_MUTED) && gt.why[0] && gt.threshold == 12,
              "action row 0x%02X: the status line says '%s'", (unsigned)act, gt.why);
        if (want) rows_beat++;
        else rows_mute++;
    }
    CHECK(rows_mute >= 0x29 - 0x0B + 1 + 1 + 9 + 1 + 7 + 3 && rows_beat + rows_mute == RMH_ACTION_COUNT && rows_beat > 100,
          "%d of %d action rows mute the heartbeat", rows_mute, RMH_ACTION_COUNT);

    /* through the image and the simulator loop: level = preset x Sustain x master, matching cal_chain() */
    static const struct {
        float master, sustain;
    } CFG[] = {{1.0f, -1.0f}, {0.4f, -1.0f}, {0.7f, 0.3f}, {1.0f, 0.0f}};     /* sustain < 0 = the default */
    st_sim_fresh();
    cal_fire_low_hp();
    CHECK(g.cap_n == 1 && g.cap[0].cue == RUMBLE_CUE_LOW_HP && g.observed.hp == CAL_LOW_HP_QH && g.observed.max_hp == g.hp_max,
          "Low-HP stimulus through the image: Link at 1 heart, LOW_HP fired (%d cue(s))", g.cap_n);
    for (int i = 0; i < (int)(sizeof CFG / sizeof *CFG); i++) {
        rumble_set_master(CFG[i].master);
        rumble_set_sustain(CFG[i].sustain < 0.0f ? sustain0 : CFG[i].sustain);
        rumble_hard_stop(true);
        cal_mixer_tick(2000.0f);
        CalChain ch = cal_chain(lh, 1.0f, rumble_get_master());
        p0 = st_stats().low_hp_pulses;
        float plo = 0.0f, phi = 0.0f;
        uint16_t slo = 0, shi = 0;
        for (int k = 0; k < 750; k++) {
            cal_step(2.0f);
            RumbleDebug d;
            rumble_debug(&d);
            if (d.mix_lo > plo) plo = d.mix_lo;
            if (d.mix_hi > phi) phi = d.mix_hi;
            if (d.sent_lo > slo) slo = d.sent_lo;
            if (d.sent_hi > shi) shi = d.sent_hi;
        }
        CHECK(ST_P() >= 1 && st_near(plo, ch.mix_lo, 1e-5) && phi == 0.0f && abs((int)slo - (int)ch.curve_lo) <= 2 && shi == 0 &&
                  st_near(ch.mix_lo, (double)lh->low * (double)rumble_get_sustain() * (double)rumble_get_master(), 1e-6),
              "heartbeat at master %.2f, Sustain %.2f: %d pulse(s), mix peak %f (chain %f), report %u (chain %u)",
              (double)rumble_get_master(), (double)rumble_get_sustain(), ST_P(), (double)plo, (double)ch.mix_lo, slo,
              ch.curve_lo);
        if (rumble_get_sustain() == 0.0f)
            CHECK(ST_P() >= 1 && plo == 0.0f && slo == 0, "rumble_sustain = 0: pulses are counted (%d) but silent", ST_P());
    }
    rumble_set_master(master0);
    rumble_set_sustain(sustain0);
    rumble_hooks_set_low_hp(0);
    CHECK(rumble_hooks_get_low_hp() == 0, "heartbeat off again");
    p0 = st_stats().low_hp_pulses;
    st_calm(RMH_LOW_HP_INTERVAL_MS * 2.0f);
    CHECK(ST_P() == 0, "switched off while Link is still at 1 heart: it stops");
    rumble_hard_stop(true);
    cal_mixer_tick(2000.0f);
#undef ST_FRESH
#undef ST_P
}

static int cal_self_test(void) {
    int f0 = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("albw-rumble-cal self-test (rumble.c + rumble_hooks.c linked unmodified)\n\n");
    _putenv("ALBW_RUMBLE_HOOKS=1");                 /* an inherited 0 would make the observers dormant */
    _putenv("ALBW_RUMBLE_SFX_LOG=0");
    cal_init_presets();
    g.hooks_use_edited = 0;

    /* -- link sanity: rumble.h's weak functions must bind (PE weak definitions do not, see build.sh) */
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

    /* -- runtime defaults extracted by build.sh match the mixer's behaviour */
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
    CHECK(rumble_level_gain(RUMBLE_OFF) == 0.0f && st_near(rumble_level_gain(RUMBLE_LOW), 0.4, 1e-6) &&
              st_near(rumble_level_gain(RUMBLE_MEDIUM), 0.7, 1e-6) && rumble_level_gain(RUMBLE_HIGH) == 1.0f,
          "ALBW Rumble Strength levels are Off 0 / Low 40 / Medium 70 / High 100 %%");
    f0 = st_section("mixer defaults (build-extracted floor/gamma/sustain/master)", f0);

    st_names_and_presets();
    CHECK(rumble_hooks_get_low_hp() == 0, "the Low-HP heartbeat is opt-in: off by default");
    f0 = st_section("presets: 20 cues, names + categories vs rumble.h / rumble.c", f0);

    /* -- motor curve */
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

    st_actions();
    f0 = st_section("action catalog: 36 damage/death + 29 action-event rows, coverage", f0);

    st_guest_image();
    f0 = st_section("live probes vs fake guest image: HP, max HP, action, camera quake, bounds", f0);

    /* -- observers, with direct samples */
    RumbleHooksSample s = {1, 0, -1, -1.0f, -1};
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
    s.hp += 5;
    st_step(&s, 16);
    b = st_stats();
    CHECK(st_hits(&b) == st_hits(&a), "an HP rise (heart pickup) fires nothing");
    s.hp = 0;
    st_step(&s, 16);
    b = st_stats();
    CHECK(b.deaths == a.deaths + 1 && st_hits(&b) == st_hits(&a), "HP -> 0 is a KO, not a hit");
    /* the KO latch at HP 0: action changes do not clear it, so a death action after an HP KO is the same KO */
    s.action = 0x98;
    st_step(&s, 16);
    s.action = 0;
    st_step(&s, 16);
    s.action = 0x99;
    st_step(&s, 16);
    s.action = 0;
    st_step(&s, 16);
    a = st_stats();
    CHECK(a.deaths == b.deaths, "KO latch holds at HP 0 across action changes and death actions (%u extra)",
          a.deaths - b.deaths);
    /* HP-only unlatch (Wave 4): the HP rising from 0 re-arms the KO without any action change */
    s.hp = 40;
    st_step(&s, 16);
    b = st_stats();
    CHECK(b.deaths == a.deaths && st_hits(&b) == st_hits(&a), "an HP rise from 0 fires nothing");
    s.hp = 0;
    st_step(&s, 16);
    a = st_stats();
    CHECK(a.deaths == b.deaths + 1 && st_hits(&a) == st_hits(&b),
          "HP-only KO unlatch: HP 0 -> 40 -> 0 in one action is a second KO (%u)", a.deaths - b.deaths);
    s.hp = 0;
    st_run(&s, 300, 16);
    CHECK(st_stats().deaths == a.deaths, "HP held at 0: one KO, no repeats");
    f0 = st_section("observe: HP drop light (<8) / heavy (>=8) / KO (0) + HP-only unlatch", f0);

    /* a baseline taken at HP 0 is a KO already: its death action is not a second one, until the HP recovers */
    rumble_hooks_reset();
    s = (RumbleHooksSample){1, 0, 0, -1.0f, 80};
    st_run(&s, 600, 16);
    a = st_stats();
    s.action = 0x98;
    st_step(&s, 16);
    s.action = 0;
    st_step(&s, 16);
    CHECK(st_stats().deaths == a.deaths, "baseline at HP 0 latches the KO: a death action then fires nothing");
    s.hp = 12;
    st_step(&s, 16);
    s.action = 0x98;
    st_step(&s, 16);
    CHECK(st_stats().deaths == a.deaths + 1, "after the HP recovers, a death action is a KO again");

    rumble_hooks_reset();
    s = (RumbleHooksSample){1, 0, -1, -1.0f, -1};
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
    s = (RumbleHooksSample){1, 0, -1, 0.0f, -1};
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
    CHECK(rumble_is_playing(th), "tremor still playing 3.9 s after it started");
    st_run(&s, 200, 10);                                     /* 4.1 s after the start, level still held at 0.45 */
    CHECK(!rumble_is_playing(th),
          "a polled quake level held at 0.45 must stop its tremor RMH_QUAKE_TREMOR_MAX_MS (4 s) after it started: "
          "it is still playing at 4.1 s");
    {
        float ran = RMH_QUAKE_TREMOR_MAX_MS - 100.0f + 200.0f;
        while (rumble_is_playing(th) && ran < 20000.0f) {    /* only if the check above failed: report how long */
            st_step(&s, 10);
            ran += 10.0f;
        }
        if (ran > RMH_QUAKE_TREMOR_MAX_MS + 100.0f) printf("  (the tremor ran %.0f ms)\n", (double)ran);
    }
    st_run(&s, 500, 10);
    b = st_stats();
    CHECK(b.quake_tremors == a.quake_tremors, "no second tremor while the level stays held");
    s.quake = 0.0f;
    st_step(&s, 10);
    s.quake = 0.45f;
    st_run(&s, 300, 10);
    a = st_stats();
    CHECK(a.quake_tremors == b.quake_tremors + 1, "drop below 0.15 re-arms the tremor");
    th = g.hook_handle[RUMBLE_CUE_QUAKE_TREMOR];
    {
        float ran = 0.0f;                                    /* started 50 ms ago (hold reached at 250 of the 300) */
        while (rumble_is_playing(th) && ran < 20000.0f) {
            st_step(&s, 10);
            ran += 10.0f;
        }
        CHECK(ran >= RMH_QUAKE_TREMOR_MAX_MS - 100.0f && ran <= RMH_QUAKE_TREMOR_MAX_MS, "second tremor also capped: stopped %.0f ms later",
              (double)ran);
    }
    s.quake = 0.0f;
    st_step(&s, 10);
    s.quake = 0.45f;
    st_run(&s, 300, 10);
    th = g.hook_handle[RUMBLE_CUE_QUAKE_TREMOR];
    CHECK(rumble_is_playing(th), "third tremor playing");
    s.quake = 0.1f;
    st_step(&s, 10);
    CHECK(!rumble_is_playing(th), "level < 0.15 stops the tremor");
    f0 = st_section("observe: polled quake noise / impulse / tremor / fixed 4 s cap", f0);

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
    st_run(&s, 300, 10);
    rumble_hooks_camera_quake(0.7f, 9000);
    th = g.hook_handle[RUMBLE_CUE_QUAKE_TREMOR];
    st_run(&s, RMH_QUAKE_TREMOR_MAX_MS - 100, 10);
    CHECK(rumble_is_playing(th), "a 9 s push is still playing at 3.9 s");
    st_run(&s, 200, 10);
    CHECK(!rumble_is_playing(th), "a 9 s push is capped at RMH_QUAKE_TREMOR_MAX_MS");
    /* the reason the tool takes the polled source offline for a push test */
    s.quake = 0.0f;
    st_run(&s, 300, 10);
    rumble_hooks_camera_quake(0.7f, 1000);
    th = g.hook_handle[RUMBLE_CUE_QUAKE_TREMOR];
    CHECK(rumble_is_playing(th), "pushed tremor started");
    st_step(&s, 10);
    CHECK(!rumble_is_playing(th), "with the polled level live at 0, the next frame stops a pushed tremor (tool text relies on this)");
    f0 = st_section("rumble_hooks_camera_quake: filter, impulse, tremor duration + cap", f0);

    st_tremor_cap();
    f0 = st_section("fixed 4 s polled-tremor cap through the guest image (held + sag)", f0);

    st_feathering();
    f0 = st_section("damage feathering: formula, monotonic, 4x7 matrix via the observer", f0);

    st_action_events();
    f0 = st_section("P1 + P2 action-edge triggers: 29 rows, edge-only, grace, HP precedence", f0);

    st_sfx();
    f0 = st_section("SFX observer: allow/deny list, prefix coverage, queue, overflow", f0);

    st_wave4_hits();
    f0 = st_section("Wave 4: Element vs HP drop (same frame + lagged), direct samples", f0);

    st_low_hp();
    f0 = st_section("Low-HP heartbeat: opt-in, thresholds, interval, mutes, Sustain / master", f0);

    st_moments();
    f0 = st_section("gameplay moments: prediction == observer, all 20 cues reached", f0);

    st_scenarios();
    f0 = st_section("scripted scenarios: 14 scenarios at 60 Hz, heartbeat off + on", f0);

    /* -- routing edited vs stock */
    rumble_hooks_reset();
    rumble_hard_stop(true);
    cal_mixer_tick(2000);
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
    g.edited[RUMBLE_CUE_HIT_LIGHT] = *sl;
    CHECK(cal_rumble_play_cue((RumbleCue)RUMBLE_CUE_COUNT, 1.0f) == 0, "out-of-range cue rejected");
    rumble_hard_stop(true);
    cal_mixer_tick(2000);
    h = cal_rumble_play_cue(RUMBLE_CUE_SHOT_KICK, 0.9f);
    CHECK(h && g.last_hook_cue == RUMBLE_CUE_SHOT_KICK && g.last_hook_gain == 0.9f &&
              g.last_routed == rumble_preset(RUMBLE_CUE_SHOT_KICK),
          "cue 18 routes like the first");
    rumble_hard_stop(true);
    cal_mixer_tick(2000);
    h = cal_rumble_play_cue(RUMBLE_CUE_LOW_HP, 1.0f);
    CHECK(h && g.last_hook_cue == RUMBLE_CUE_LOW_HP && g.last_hook_gain == 1.0f &&
              g.last_routed == rumble_preset(RUMBLE_CUE_LOW_HP) && RUMBLE_CUE_LOW_HP == RUMBLE_CUE_COUNT - 1,
          "the last cue (19, LOW_HP) routes like the first");
    f0 = st_section("cal_rumble_play_cue: edited vs stock routing", f0);

    /* -- play outcome audit */
    rumble_hard_stop(true);
    cal_mixer_tick(2000);
    uint32_t n0 = g.cue_count[RUMBLE_CUE_HIT_LIGHT], ng = g.cue_count[RUMBLE_CUE_GUARD];
    h = cal_play(rumble_preset(RUMBLE_CUE_HIT_LIGHT), 1.0f, RUMBLE_CUE_HIT_LIGHT, "test", 0);
    CHECK(h && g.last_outcome == CAL_OUT_NEW, "new voice");
    CHECK(g.last_play.valid && g.last_play.cue == RUMBLE_CUE_HIT_LIGHT && g.last_play.outcome == CAL_OUT_NEW &&
              g.last_play.gain == 1.0f && !strcmp(g.last_play.src, "test") && g.cue_count[RUMBLE_CUE_HIT_LIGHT] == n0 + 1,
          "the last play is recorded for the signal-chain readout");
    CHECK(cal_play(rumble_preset(RUMBLE_CUE_HIT_LIGHT), 1.0f, RUMBLE_CUE_HIT_LIGHT, "test", 0) == h &&
              g.last_outcome == CAL_OUT_MERGED,
          "cooldown merge detected");
    CHECK(!cal_play(rumble_preset(RUMBLE_CUE_GUARD), 0.01f, RUMBLE_CUE_GUARD, "test", 0) && strstr(g.last_reason, "MIN_GAIN"),
          "min gain reason: %s", g.last_reason);
    CHECK(g.last_play.outcome == CAL_OUT_REJECT && g.cue_count[RUMBLE_CUE_GUARD] == ng, "a rejected play is recorded, not counted");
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

    st_chain();
    f0 = st_section("signal chain vs mixer: 20 presets x Off/Low/Medium/High x gain x Sustain", f0);

    /* -- JSON + HTTP helpers */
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
        kv_r(&w, "r", 0.45f);
        kv_r(&w, "t", 0.4f * 0.45f);
        jw_key(&w, "a");
        jw_arr(&w);
        jw_int(&w, 1);
        jw_str(&w, "x");
        jw_obj(&w);
        jw_end(&w);
        jw_end_arr(&w);
        jw_end(&w);
        CHECK(w.sb.d && !strcmp(w.sb.d, "{\"n\":0,\"i\":3,\"f\":0.449999988,\"r\":0.45,\"t\":0.18,\"a\":[1,\"x\",{}]}"), "writer: %s",
              w.sb.d);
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
        char p2[] = "{\"cat\":\"shot_kick\"}";
        root = j_parse(&g_jdoc, p2);
        CHECK(root >= 0 && cal_preset_apply(&g_jdoc, root, &pp, &e) == 0 && pp.cat == 19, "category by name reaches the last one (%u)",
              pp.cat);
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
        CHECK(cal_query_u64("a=1&since=42&esince=7", "since") == 42 && cal_query_u64("since=3", "esince") == 0 &&
                  cal_query_u64(NULL, "since") == 0,
              "query parsing");
        char qv[8];
        CHECK(cal_query_str("kind=light&quarter_hearts=4", "kind", qv, sizeof qv) == 1 && !strcmp(qv, "light") &&
                  cal_query_str("kind=light&quarter_hearts=4", "quarter_hearts", qv, sizeof qv) == 1 && !strcmp(qv, "4") &&
                  cal_query_str("akind=light", "kind", qv, sizeof qv) == 0 &&
                  cal_query_str("kind=toolongvalue", "kind", qv, sizeof qv) == -1,
              "query string values");
        CHECK(!strcmp(cal_status_text(409), "Conflict") && !strcmp(cal_status_text(400), "Bad Request"), "status text");
    }
    f0 = st_section("JSON escape / writer / parser, clamps, HTTP header parsing", f0);

    st_api();
    f0 = st_section("API: strength, chain, damage, sfx, action, moments, validation", f0);
    (void)f0;

    /* there is no known-issue allowance: anything that is wrong is a failure */
    printf("\n%d checks: %d passed, %d failed, 0 known issues -> %s\n", st_pass + st_fail, st_pass, st_fail,
           st_fail ? "FAIL" : "PASS");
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
    cal_hooks_env();
    cal_init_presets();
    cal_apply_floors();
    if (cal_http_listen(g.port)) {
        cal_cleanup();
        return 1;
    }
    cal_ev("info", "albw-rumble-cal listening on http://127.0.0.1:%d/ (sim %d Hz)", g.port, g.sim_hz);
    if (rumble_master_locked())
        cal_ev("info", "ALBW_RUMBLE is set: master locked at %.0f%%", (double)rumble_get_master() * 100.0);
    if (g.hooks_env_off)
        cal_ev("info", "ALBW_RUMBLE_HOOKS=0 is set (the game's observers would be off): ignored by this tool");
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
