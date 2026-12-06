# albw-rumble-cal

A small standalone Windows tool for tuning controller rumble by feel and auditing the triggers that fire
it. It drives a real controller through ALBW's **own** rumble code:

- `native/platform/rumble.c` (the mixer, the 20 cue presets, motor curve and HID throttle), compiled
  unmodified;
- `native/platform/rumble_hooks.c` (damage / KO observer, damage feathering, action-edge and effect-sound
  classifiers, camera-quake observer, and the live HP / quake probes), compiled unmodified with one
  rename, `-Drumble_play_cue=cal_rumble_play_cue`. Every cue its state machines fire lands in
  `cal_rumble_play_cue()` (in `rumble_cal.c`), which logs it and plays either your **edited** preset or
  the **stock** ALBW preset through the real `rumble_play()`. The header's A/B switch picks which.

The UI is one self-contained dark page (`index.html`, no CDNs) served on `127.0.0.1` only.

## Build

From Windows, inside WSL:

```sh
wsl -d mac-recomp -u root -- bash /mnt/c/<path-to-checkout>/tools/rumble_cal/build.sh
```

- Compiler: `i686-w64-mingw32-gcc` (32-bit PE, the same ABI as ALBW's `SDL3.dll`). `rumble_cal.c` builds
  warning-free with `-Wall -Wextra -Wshadow -Wpointer-arith -Wstrict-prototypes -Wmissing-prototypes
  -Wformat=2`.
- SDL3: `/root/albw-work/build/win-deps/SDL3-3.4.20/i686-w64-mingw32` (override with `SDL3_PREFIX=`).
- Output (gitignored): `tools/rumble_cal/build/albw-rumble-cal.exe`, `SDL3.dll`, `index.html`, and
  `gen/rumble_consts.h`. You can run it straight from `build/`.

### Zero drift

`build.sh` generates `build/gen/rumble_consts.h` on every build. It copies every private `#define RMB_*`
and `#define RMH_*` from `rumble.c` / `rumble_hooks.c` with its `file:line` (`CALSRC_*`), the cue and
category names from `rumble.h` / `rumble.c`, the effect-sound prefixes `rumble_hooks_sfx_match()` names,
and the runtime defaults (`floor_lo`, `floor_hi`, `gamma`, `sustain`, `master`) from `rumble.c`'s
initializer. The self-test checks the extracted values against the linked code.

The UI has no copy of the mixer's arithmetic: every gain, mix and report percentage it prints comes from
the server, which runs the real functions. Two things are written out in `rumble_cal.c` because the
sources keep them private, and the self-test pins both to the real code:

- the player action catalog (65 rows: 36 damage / guard / death rows and 29 action-event rows). Every row
  goes through `rumble_hooks_action_hit_kind()`, `_is_death()` and `_action_event_cue()`, and a scan of
  ids -2..0xFFFF fails the test if an id fires a cue but is missing from the catalog;
- the trigger prediction shown on each gameplay card. Every card and every damage-matrix cell is fired
  through the real `rumble_hooks_tick()` and must match its prediction.

### Toolchain notes

- The build copies `rumble.c` and generates a private `rumble.h` under `build/gen/`, removing the weak
  attribute from the two gamepad declarations so MinGW binds the mixer entry points.
- `rumble_hooks.c` references `data_0070FB60`, `data_00708998` and `albw_mem_ss_region()` as weak
  externals. PE/COFF does not resolve those reliably on i686 MinGW, so `rumble_cal.c` defines them. The
  probes `albw_rumble_player_hp()`, `albw_rumble_player_max_hp()` and `albw_camera_quake_level()` are
  `rumble_hooks.c`'s own.
- ALBW itself is unaffected: its game program is a Linux ELF loaded by `windows/loader.c`.

## Run

```
albw-rumble-cal.exe [--port N] [--no-open] [--verbose] [--self-test]
```

- Default port `18492`, bound to `127.0.0.1` only. The browser opens unless you pass `--no-open`.
- `SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1` is set, so rumble keeps working while the browser has
  focus. Hotplug is handled; with several pads connected, choose one in the header.
- Ctrl+C or closing the console stops cleanly (`rumble_hard_stop(true)`, zero report, close the pad).
  If the process is killed, every non-zero report still carries a 200 ms SDL duration, so the motors
  stop on their own.
- `ALBW_RUMBLE=off|low|medium|high|0..100` locks the strength as it does in the game; the UI shows the
  lock. An inherited `ALBW_RUMBLE_HOOKS=0` is ignored here (and reported), because it would silence
  every trigger test.

## What the page does

**ALBW Rumble Strength** (always visible under the header). Off 0 % / Low 40 % / Medium 70 % / High 100 %
are the game's menu levels (`rumble_set_level()`, the mixer's master gain); the slider sets any
percentage. **Sustain** is `layout.cfg rumble_sustain` (default 60 %, Esc > Controls > Rumble sustain) and scales
loop/ambient cues on the `SUSTAIN` / `AMBIENT` buses only (`QUAKE_TREMOR` and `LOW_HP`). The bar shows the
last cue's signal chain, per motor:

```
mix    = preset amplitude x gameplay gain x strength [x sustain]
report = mix <= 0.01 ? off : floor + (1 - floor) x mix^gamma     (floor 0.18 low / 0.12 high, gamma 1.15)
```

and the same cue's report percentage at Low, Medium and High side by side. A transient that starts a
resting motor at a target below 0.60 gets a 100 % kick-start first (30 ms low, 16 ms high), unless its
envelope is `RUMBLE_ENV_RAMP_UP` (`CHEST_OPEN`, `PORTAL_SWELL`), which suppresses the kick-start so swells
never open with a 100 % spike; the bar notes when kick-start is suppressed on `RAMP_UP`.

**Test by gameplay moment.** 60 one-click cards in four groups (Damage Taken, Sword & Combat, Items &
World, Bosses & Quakes). A click puts that frame's stimuli (action row, HP drop, effect-sound label,
camera quake) through the real observer. Each card states what happens in the game, the cue and gain,
the output at the current strength and at each level, and the code trace: the pointer chain or `SE_*`
prefix that fires it, what stays silent, and the cooldown / dedup rule.

**Damage feathering.** `rumble_hooks_damage_gain(kind, quarter_hearts)` scales a hit by the hearts lost:

| Kind | Gain | Without an HP drop |
|---|---|---|
| Light | 0.40 + 0.60 x clamp((qh - 1) / 6) | 0.75 |
| Heavy | 0.55 + 0.45 x clamp((qh - 2) / 14) | 0.75 |
| Element | 0.55 + 0.45 x clamp((qh - 1) / 7) | 0.85 |
| Guard | 1.00 | 1.00 |

The card charts gain and per-level output across ¼, ½, 1, 1.5, 2, 3 and 4+ hearts, fires any column with
one click, and **Play damage staircase** runs all seven in order, 900 ms apart. "Through observer" sends
the damage action and HP drop through `rumble_hooks_tick()`; "Direct formula" plays the row's own curve.
They differ because the observer takes the stronger of the action's kind and the HP drop's kind (an HP
drop is Light below 8 quarter hearts, Heavy from there, except an Element damage action keeps a
Light-sized HP drop as `HIT_ELEMENT` feathered by the Element curve): cells marked `*` resolve to
another kind than the row's action. The HP-lag selector shows what happens when the HP byte drops after
the action.

**Sound-effect trigger tester.** Type or pick an `SE_*` label to see how `rumble_hooks_sfx_match()`
classifies it (denylist first, then the first allowlist prefix, default deny) and fire it through
`rumble_hooks_sfx_name()` and the per-frame queue.

**Preset matrix.** All 20 cues with envelope preview, per-level output, Edited / Stock audition, loop
toggle, JSON export / import and **Copy C rmb_presets[]**, which writes initializers in `rumble.c`'s own
layout with float values that round-trip, plus the matching `rumble_set_floors()` call.

**Hook simulator, motor calibration, action catalog.** Scenarios, `RumbleHooksStats`, manual HP and
camera-quake controls, the ERM curve editor, the raw deadzone finder (bypasses the mixer), the generated
constants table, and every catalog row as a one-click action edge.

## Simulator model

The simulator builds a 4 KB fake guest image and points `data_0070FB60` (PlayerData) and `data_00708998`
(CameraMgr) into it, so the **real** `rumble_hooks_read_game()` and both live probes walk their real
pointer chains every tick:

```
action  *(s16 *)(*(u32 *)(*data_0070FB60 + 0x14) + 0x42)
HP      *(u8  *)(*(u32 *)(*data_0070FB60 + 0x10) + 0x598)     max HP at +0x599, valid 0x0C..0x50
quake   *(u32 *)(*(u32 *)(*data_00708998 + 0x18) + 0x184)     CameraQuake: mask +0x10, two slots +0x14
```

- Until the first trigger test the simulator is idle and both probes report unknown (-1), as they do
  before a player exists. Once armed it starts as the game does: HP known (80 quarter hearts) and the
  quake source live at 0. "HP unknown" and "Source off" take a probe offline again.
- **Auto-arm:** before a test the tool steps the observer through the baseline and 500 ms grace window if
  needed (logged), so one click demonstrates one trigger. The grace scenario is the exception.
- **Polled quake:** below 0.15 is noise; a one-frame rise of 0.15 to at least 0.2 fires `QUAKE_IMPULSE`
  at gain = level; 0.3 held for 250 ms starts `QUAKE_TREMOR`. The tremor stops below 0.15 or **exactly
  4 s after it started**, and does not restart until the level has dropped below 0.15. The self-test
  asserts the cap (held level, sagging level, direct samples and through the guest image).
- **Camera quake presets** (0..8, the `func_004ED46C` call sites) are written into the image as real
  slots. Their amplitudes and frame counts are ROM data that is not in the source tree: the defaults
  (0.10..0.90, 12 frames) are assumptions, and the simulator panel lets you change them.
- **Push** (`rumble_hooks_camera_quake()`) has no call site in the game. A live polled level of 0 stops a
  pushed tremor on the next frame, so the tool takes the polled source offline while you audition one.
- The grace / baseline readouts are mirrored estimates; `rumble_hooks.c` keeps that state file-static.

## Self-test

`albw-rumble-cal.exe --self-test` runs deterministic checks without a controller and exits 0 only when
every check passes. There is no known-issue allowance. It covers the link and extracted defaults; all 20
presets and their categories; the motor curve; the 65-row action catalog and coverage scan; the guest
image and live probes (`HP`, `max_hp`, `quake`); feathering (range, monotonicity, fallbacks, the matrix);
grace, upgrade, Low-HP muting and merge rules; HP drops, KO and the death latch; polled and pushed quakes
including the 4 s tremor cap; every action-edge trigger; the effect-sound allowlist, denylist and queue;
all 60 gameplay moments and all scenarios against the real observer; the signal chain against the mixer's
sent reports at every level; cue routing and the play audit; and the JSON / HTTP layer with every
endpoint's validation.

## HTTP API

Bodies and responses are JSON (`{"ok":false,"error":...}` on 4xx/5xx). Requests are limited to 64 KB,
sent with `Content-Length`, and served one per connection. A loopback `Host` header is required; a POST
with an `Origin` header must match it.

| Method | Path | Body / query | Notes |
|---|---|---|---|
| GET | `/` | | `index.html` from the exe's folder |
| GET | `/api/state` | `?since=<frame seq>&esince=<event seq>` | `pad`, `debug`, `config`, `strength` (levels, curve, last cue's `chain` and `tiers`), `tuning_rev`, `constants`, `hooks`, `frames[]`, `events[]` |
| GET | `/api/presets` | | 20 cues: `stock{}`, `edited{}`, `tiers[]`, `stock_tiers[]`, enum names |
| POST | `/api/presets/update` | `{cue, <fields>}`, `{cue, preset:{…}}` or `{batch:[…], floors?}` | validated and clamped; a batch applies as a whole |
| POST | `/api/presets/reset` | `{cue}` or `{cue:"all"}` | |
| POST | `/api/play` | `{cue, use_edited?, gain?, force_loop?}` or `{custom:{…}, gain?}` | `{ok, handle, reason, outcome, chain}` |
| POST | `/api/stop_handle` | `{handle}` | `rumble_stop()` |
| GET/POST | `/api/strength` | `{level}` (0..3 or name), `{percent}` or `{master}`; `{sustain}` or `{sustain_percent}` | 409 when locked by `ALBW_RUMBLE` |
| GET | `/api/damage` | `?kind=&quarter_hearts=` | formulas, rules, the feathering `matrix` (4 rows x 7 heart amounts x 4 levels), optional `preview` |
| POST | `/api/damage` | `{kind, quarter_hearts?, via?, hp_lag_ms?}` or `{kind, staircase:true}` | `kind`: `light`, `heavy`, `element`, `hp_only`, `guard`; `via`: `observe` (default) or `direct` |
| GET | `/api/sfx` | `?label=` | sample labels with their live classification, optional `preview` |
| POST | `/api/sfx` | `{label, preview?}` | classify and (unless `preview`) fire through the observer |
| GET | `/api/moments` | | the gameplay cards: `stimuli`, `sources[]` with traces, `silent[]`, `rule`, `chain`, `tiers` |
| POST | `/api/moment` | `{id}` | fires it; returns `fired[]` |
| GET | `/api/triggers` | | the 65 actions, `hp_rules`, `low_hp`, `quake_rules` (with `presets[]`), `sfx`, `scenarios` |
| POST | `/api/action` | `{action, hold_ms?, quarter_hearts?, sfx?}` or `{scenario}` | `action` 0..177 (number or `"0x2E"`); alias `/api/hook/action` |
| POST | `/api/hook/hp` | `{delta}` / `{hp}` / `{to_zero}` / `{refill}` / `{unknown}` / `{max_hp}` | `max_hp` is 12..80 quarter hearts (step 4) |
| GET/POST | `/api/hook/low_hp` | `{enabled}` | opt-in Low-HP heartbeat toggle, live threshold table and muting rules |
| POST | `/api/hook/quake` | `{mode:"poll", level, hold_ms?}` / `{mode:"poll", off}` / `{mode:"preset", preset, amp?, frames?, fire?}` / `{mode:"preset", reset}` / `{mode:"push", magnitude, duration_ms}` | |
| POST | `/api/hook/reset` | | `rumble_hooks_reset()` |
| GET/POST | `/api/config` | `level`, `master`, `sustain`, `floor_lo`, `floor_hi`, `gamma`, `paused`, `sim_hz`, `hooks_use_edited` | |
| POST | `/api/select_pad` | `{instance_id}` | |
| POST | `/api/raw` | `{active, lo, hi, timeout_ms}` | `SDL_RumbleGamepad` directly; times out by itself (100..5000 ms) |
| POST | `/api/stop` | `{kill_loops?}` | raw off + `rumble_hard_stop()` |
