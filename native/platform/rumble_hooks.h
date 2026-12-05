/* Rumble observers, phase 1: player damage / KO and camera quakes (feeding rumble.h).
 *
 * The game never asks for rumble (the 3DS has no motor), so these watch game state once per frame
 * and turn transitions into cues. Nothing here writes game memory or changes game behaviour.
 *
 * ================================================================== player
 * Source: the player's current action id, *(s16 *)(*(u32 *)(*data_0070FB60 + 0x14) + 0x42)
 * - data_0070FB60 = PlayerData instance pointer (native/GLOBALS.md; 00520FC0 reads its +0x1C);
 * - its +0x14 object holds the action id at +0x42: the accessor 005568C8 returns exactly that
 *   s16, and 005569BC / 00556A5C / 00556B3C / 00556B7C compare it with action ids;
 *   002906B8 indexes the player action table data_007111A8 (178 rows) with the same +0x42 field;
 * - ids = rows of data_007111A8, named by 005C88D4: State_DamageNormalF 0x0B .. State_DamageLayerChange
 *   0x29, State_DieBefore 0x98, State_DieAnm 0x99, State_Resurge 0x9A, State_DieRental 0x9B
 *   (cross-checked with BOOT_LOG: DashWait 0x44, Grab 0x6B, AnmFromFlow 0x96, FlowRailMove 0x97).
 * Entering a damage action fires a hit by its kind (light: Normal, stun, grabs; heavy: Middle, Big,
 * pits, drowning, lava, hammer, tornado, fire pillar; element: shock, fire, ice; shield block:
 * guard); entering a death action fires the KO fade. A hit landing while Link is already in a
 * lighter damage action upgrades. Two hits within 200 ms merge (the stronger one wins).
 * Optional HP source: a strong albw_rumble_player_hp() (quarter hearts, < 0 = unknown) adds HP-drop
 * detection (>= 2 hearts at once = heavy; reaching 0 = KO). Nothing defines it yet: the live HP
 * field is not identified in this tree (only the save file's 0xC0 byte, tools/item_save.py).
 *
 * ================================================================== camera quake
 * The tree has no camera quake / screen-shake symbol (no "quake" anywhere; "shake" only as
 * animation names), so quakes come in through an explicit call, rumble_hooks_camera_quake(), meant
 * for gameplay-driven shake sites, or a strong albw_camera_quake_level() (0..1) polled each frame.
 * Never from the final camera offsets: walking bob and idle sway must stay silent. Magnitudes
 * below 0.15 are ignored; an impulse is a rise of >= 0.15 in one frame to >= 0.2; a level held at
 * >= 0.3 for 250 ms becomes a SUSTAIN tremor (stops below 0.15, at most 4 s).
 *
 * ================================================================== resets
 * rumble_hooks_reset() on state load, scene change and teleport: the next valid sample (and
 * everything during the following 500 ms) only re-baselines, so an HP or action jump from loading
 * a save never fires. A frame without a player (title, loading) also re-baselines.
 *
 * ALBW_RUMBLE_HOOKS=0 turns the observers off (cues already playing finish).
 * Threading: main thread only. */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void rumble_hooks_reset(void);
void rumble_hooks_tick(float real_dt_ms);       /* once per frame, before rumble_tick() */
/* An explicit, gameplay-driven screen shake: magnitude 0..1, duration_ms of the shake. */
void rumble_hooks_camera_quake(float magnitude, float duration_ms);

/* Live guest memory probes (implemented in rumble_hooks.c; return < 0 when unavailable). */
int albw_rumble_player_hp(void);
float albw_camera_quake_level(void);

/* Feathered per-hit gain scalar (quarter_hearts <= 0 falls back when HP source is unavailable). */
float rumble_hooks_damage_gain(int hit_kind, int quarter_hearts);

/* Wave 3C P1 action-edge and effect-sound cue classifiers (returns RumbleCue or -1). */
int rumble_hooks_action_event_cue(int action, float *gain_out);
int rumble_hooks_sfx_match(const char *label, float *gain_out);
void rumble_hooks_sfx_name(const char *label);  /* SPSC enqueue (safe from sound wrapper) */

/* One frame of observed state (rumble_hooks_read_game fills it from game memory). */
typedef struct RumbleHooksSample {
    int valid;          /* a player exists */
    int action;         /* player action id (data_007111A8 row), -1 = unknown */
    int hp;             /* quarter hearts, -1 = unknown */
    float quake;        /* camera quake level 0..1, < 0 = unknown */
} RumbleHooksSample;
int rumble_hooks_read_game(RumbleHooksSample *out);     /* returns out->valid */
void rumble_hooks_observe(const RumbleHooksSample *s, float real_dt_ms);
void rumble_hooks_set_quake_probe(float (*fn)(void));  /* overrides albw_camera_quake_level */

enum { RUMBLE_HIT_NONE, RUMBLE_HIT_GUARD, RUMBLE_HIT_ELEMENT, RUMBLE_HIT_LIGHT, RUMBLE_HIT_HEAVY };
int rumble_hooks_action_hit_kind(int action);   /* RUMBLE_HIT_* for a damage action id */
int rumble_hooks_action_is_death(int action);

typedef struct RumbleHooksStats {
    uint32_t hits_light, hits_heavy, hits_element, guards, deaths;
    uint32_t quake_impulses, quake_tremors, quakes_filtered;
    uint32_t action_events, sfx_cues, sfx_dropped;
    uint32_t rebaselines;
} RumbleHooksStats;
void rumble_hooks_stats(RumbleHooksStats *out);

#ifdef __cplusplus
}
#endif
