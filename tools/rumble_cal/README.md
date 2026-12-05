# albw-rumble-cal

A small standalone Windows tool for calibrating controller rumble and auditing the triggers that fire it. It
drives a real controller through ALBW's **own** rumble code:

- `native/platform/rumble.c` (the mixer, motor curve and HID throttle), compiled unmodified;
- `native/platform/rumble_hooks.c` (the player-damage and camera-quake observers), compiled unmodified with
  one rename, `-Drumble_play_cue=cal_rumble_play_cue`. Every cue its state machines fire lands in
  `cal_rumble_play_cue()` (in `rumble_cal.c`), which logs it and plays either your **edited** preset or
  the **stock** ALBW preset through the real `rumble_play()`. The header's A/B switch picks which.

The UI is one self-contained dark page (`index.html`, no CDNs) served on `127.0.0.1` only.

## Build

From Windows, inside WSL:

```sh
wsl -d mac-recomp -u root -- bash /mnt/c/<path-to-checkout>/tools/rumble_cal/build.sh
```

- Compiler: `i686-w64-mingw32-gcc` (32-bit PE, the same ABI as ALBW's `SDL3.dll`).
- SDL3: `/root/albw-work/build/win-deps/SDL3-3.4.20/i686-w64-mingw32` (override with `SDL3_PREFIX=`).
- Output (gitignored): `tools/rumble_cal/build/albw-rumble-cal.exe`, `SDL3.dll`, `index.html`, and
  `gen/rumble_consts.h`. You can run it straight from `build/`.

### Zero drift

`build.sh` generates `build/gen/rumble_consts.h` on every build. It copies every private `#define RMB_*`
and `#define RMH_*` from `rumble.c` / `rumble_hooks.c`, records each one's `file:line` (`CALSRC_*`), and
takes the runtime defaults (`floor_lo`, `floor_hi`, `gamma`, `sustain`, `master`) from `rumble.c`'s
initializer. The compiler supplies the active macro values for the Windows build. The constants table in the UI and `GET /api/state` comes from
that header, and the self-test checks that the extracted defaults match the mixer's real output.

The player action catalog (the ids, `State_*` names and hit kinds) is written out in `rumble_cal.c`
because `rumble_hooks.c` keeps its enum private. The self-test runs every catalog entry through the real
`rumble_hooks_action_hit_kind()` / `_is_death()`. It also scans action ids -2..0xFFFF, so any id that
fires a cue but is missing from the catalog fails the test.

### Toolchain notes (why the extra flags)

- The build copies `rumble.c` and generates a private `rumble.h` under `build/gen/`. It
  removes weak attributes from the two exact gamepad declarations in that header so MinGW binds
  the mixer entry points. The rest of the header and the mixer source are copied as-is. The build
  checks the expected declarations, and the self-test calls both mixer functions.
- For the same reason, `rumble_cal.c` gives strong definitions of `albw_rumble_player_hp()` (returns -1)
  and `albw_camera_quake_level()` (returns -1.0f). They return exactly `rumble_hooks.c`'s weak defaults,
  which is ALBW's status quo. It also defines `data_0070FB60 = 0` and an `albw_mem_ss_region()` stub that
  returns -1, so `rumble_hooks_read_game()` always reports "no player".
- ALBW itself is unaffected: its game program is a Linux ELF loaded by `windows/loader.c`, where weak
  symbols work.

## Run

```
albw-rumble-cal.exe [--port N] [--no-open] [--verbose] [--self-test]
```

- Default port `18492`, bound to `127.0.0.1` only. The browser opens to `http://127.0.0.1:<port>/`
  unless you pass `--no-open`.
- The tool sets `SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1` before `SDL_Init(SDL_INIT_GAMEPAD)`, so
  input and rumble keep working while the browser has focus.
- Ctrl+C or closing the console stops cleanly: the console handler asks the main thread (rumble is
  main-thread only) to call `rumble_hard_stop(true)` and `SDL_RumbleGamepad(pad, 0, 0, 0)`, close the
  pad and quit SDL. An `atexit` hook backs this up. If the process is killed, every non-zero report
  still carries a 200 ms SDL duration, so the motors stop on their own.
- `ALBW_RUMBLE=off|low|medium|high|0..100` locks the master level (as in the game), and the UI shows it
  as locked.
- Hotplug is handled. With several pads connected, choose one in the header.

### Self-test

`albw-rumble-cal.exe --self-test` runs deterministic checks and exits 0 on pass. It covers:

- the link, and the defaults extracted at build time against the mixer's output;
- all 7 presets and the out-of-range NULL;
- `rumble_motor_curve` (the ≤ 0.01 off threshold, floor/gamma math, NaN and bounds);
- the 36 player actions plus the coverage scan;
- the 500 ms grace window, upgrades, the 200 ms merge, and non-triggers;
- HP drops (< 8 light, ≥ 8 heavy, reaching 0 is a KO, and the KO latch);
- death actions, Resurge and the latch;
- polled quake noise (< 0.15), the impulse rise, the 250 ms tremor and its 4 s cap;
- pushed quakes: the filter, impulse, and tremor duration;
- `cal_rumble_play_cue` routing to the edited or stock preset;
- the play audit: new, merged, preempted, and every reject reason;
- the JSON escaper, writer and parser, preset validation, clamps, and HTTP header parsing.

**Known upstream issue (reported, not failed):** a *polled* quake level held at ≥ 0.3 is never capped at
4 s. `rmh_quake_level()` calls `rmh_tremor(q, RMH_QUAKE_TREMOR_MAX_MS)` on every frame of the hold, and
`rmh_tremor()` restores `tremor_left_ms` to 4000 each time. Dropping below 0.15 stops it immediately.
Between 0.15 and 0.3, or with the probe off, the timer can count down. An isolated pushed quake
(`rumble_hooks_camera_quake`) is capped. If `rumble_hooks.c` is
fixed, the check passes on its own.

## Simulator model

The tool's hook simulator holds one `RumbleHooksSample` (`valid`, `action`, `hp`, `quake`). Once any hook
endpoint has been used, every tick feeds that sample to `rumble_hooks_observe()` and then calls
`rumble_tick()` at the chosen rate (30, 60 or 120 Hz).

- **Auto-arm:** before a single action, HP change or quake, the tool steps `rumble_hooks_observe()`
  through the baseline / 500 ms grace window in 50 ms steps if needed (logged as "auto-arm"), so one
  click demonstrates one trigger. The grace scenario is the exception: it calls
  `rumble_hooks_reset()` and shows the window swallowing a hit.
- **Scripts** change at most one action per observed frame, so `rumble_hooks_observe()` sees every step.
  A single action pulse goes neutral (0x00), then the action, then neutral again after `hold_ms`.
- **HP** starts out unknown (-1, the ALBW weak stub). The first drop sets a baseline of 80 quarter
  hearts.
- **Push** switches off the polled source so calm poll frames cannot cut a pushed tremor short.
- **Polled quake** starts out unknown (-1). The first poll feeds one calm frame (0.0) first, as a live
  probe would.
- **Grace / baseline:** the UI's grace and baseline values are mirrored estimates, because
  `rumble_hooks.c` keeps that state file-static.

## HTTP API

API bodies and responses use JSON (`{"ok":false,"error":...}` on 4xx/5xx). Requests are
limited to 64 KB, sent with `Content-Length` (chunked bodies get 411) and served one per connection
(`Connection: close`). A single loopback `Host` header is required. If a POST has an `Origin` header, it must match that host.

| Method | Path | Body / query | Notes |
|---|---|---|---|
| GET | `/` | | `index.html` from the exe's folder (`GetModuleFileNameW`) |
| GET | `/api/state` | `?since=<frame seq>&esince=<event seq>` | `session`, `pad`, `debug`, `config`, `constants` + `constants_source`, `hooks`, `frames[]` (seq > since, ring of 512), `events[]` (seq > esince, ring of 256) |
| GET | `/api/presets` | | 7 cues: `id`, `name`, `label`, `cat_name`, `modified`, `stock{}`, `edited{}` plus enum names |
| GET | `/api/triggers` | | the 36 actions (hex, `State_*`, group, hit kind, cue, live kind, notes), `hp_rules`, `quake_rules`, `scenarios` |
| GET | `/api/config` | | the `config` object |
| POST | `/api/presets/update` | `{cue, <fields>}` or `{cue, preset:{…}}` | `low`/`high` clamped to 0..1; durations, `cooldown_ms` and `pulse_period_ms` must be finite and are clamped (10 s / 10 s / 5 s); enums take an index or a name; `cat` 0..31; `loop` 0 or 1 |
| POST | `/api/presets/update` | `{batch:[{cue,preset},...], floors?}` | Validates and applies the entire import together |
| POST | `/api/presets/reset` | `{cue}` or `{cue:"all"}` | |
| POST | `/api/play` | `{cue, use_edited?, gain?, force_loop?}` or `{custom:{…}, gain?}` | `{ok, handle, reason, outcome: new\|merged\|preempted\|rejected}` |
| POST | `/api/stop_handle` | `{handle}` | `rumble_stop()` |
| POST | `/api/select_pad` | `{instance_id}` | |
| POST | `/api/config` | `master`, `level` (0..3), `sustain`, `floor_lo`, `floor_hi`, `gamma` (0.1..4, exclusive), `paused`, `sim_hz` (30/60/120), `hooks_use_edited` | |
| POST | `/api/raw` | `{active, lo, hi, timeout_ms}` | `SDL_RumbleGamepad` directly, bypassing the mixer; `timeout_ms` is clamped to 100..5000 ms of wall time and reaching it stops the motors; `active:false` sends (0, 0) at once |
| POST | `/api/stop` | `{kill_loops?}` (default 1) | turns raw mode off and calls `rumble_hard_stop()`. With `kill_loops:1`, cancels pending hook simulation too |
| POST | `/api/hook/action` | `{action, hold_ms?}` or `{scenario}` | scenarios: `upgrade_light_to_heavy`, `merge_200ms`, `death_flow`, `shield_double_tap`, `grace_window` |
| POST | `/api/hook/hp` | `{delta}` / `{hp}` / `{to_zero:1}` / `{unknown:1}` (+ `init`) | |
| POST | `/api/hook/quake` | `{mode:"push", magnitude, duration_ms}` / `{mode:"poll", level, hold_ms?}` / `{mode:"poll", off:1}` | |
| POST | `/api/hook/reset` | | `rumble_hooks_reset()`; the simulator goes idle |

## Status in ALBW today (what the trigger panel shows)

- **Player actions:** live in the game through `rumble_hooks_tick()`, which reads PlayerData
  `+0x14 -> +0x42`.
- **HP drops:** inactive in the game. `albw_rumble_player_hp()` is the weak stub that returns -1,
  because the live HP field has not been identified.
- **Camera quakes:** inactive in the game. Nothing calls `rumble_hooks_camera_quake()`, and
  `albw_camera_quake_level()` is the weak stub that returns -1.

## Copy C snippet

**Copy C snippet** in the preset matrix generates `rmb_presets[]` initializers in `rumble.c`'s own
layout with float values that round-trip to the mixer, plus the matching `rumble_set_floors(floor_lo, floor_hi, gamma)` call (and the equivalent
`rmb` initializer values). It uses the edited presets and the current curve settings.
