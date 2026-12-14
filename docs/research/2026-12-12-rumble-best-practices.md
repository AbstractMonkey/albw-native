# Controller rumble: best practices, prior art and a damage-tier redesign

Date: 2026-12-12. Scope: the albw-native rumble stack as of `origin/master` 1ad40974, i.e.
[`native/platform/rumble.c`](../../native/platform/rumble.c) (mixer, presets, motor curve, report
throttle), [`native/platform/rumble_hooks.c`](../../native/platform/rumble_hooks.c) (damage / action /
quake / SFX observers), [`native/sdk/rumble_sfx.c`](../../native/sdk/rumble_sfx.c) (SFX label tap) and
[`tools/rumble_cal/`](../../tools/rumble_cal/README.md) (calibration tool).

The problem: Sean reports that a 1/4-heart chip, a 1/2-heart hit and a 1-heart hit feel almost the same
in the hand. The light tiers need a buff in strength, duration or both. This document collects the
hardware facts, the perception research, prior art and platform guidance that bear on that, and ends with
a concrete tier design mapped to code lines.

Confidence tags: **[H]** = primary source opened (code at a pinned commit, an official doc, or a
peer-reviewed paper's full text or abstract); **[M]** = primary source partly read, or a sound inference
from primary sources; **[L]** = search summary or secondary source only, not opened. Numbers in `[n]`
point to section 8. Statements tagged **(derived)** are my own arithmetic on albw's code or on a cited
source, not something a source says.

---

## 1. Executive summary

1. **The tiers blur mainly because of albw's own signal chain, not the SDL path.** On Sean's GameSir pad
   on Windows, SDL's XInput driver hands the 16-bit values straight to `XInputSetState` [1][2] **[H]**
   for the code; that the pad is opened by the XInput driver (SDL's default for XInput devices on
   Windows) is an inference, not traced on the pad. The blur comes
   from three things in our code **(derived, [H] for the code facts)**:
   - Every light tier opens with the same 30 ms 100% low-motor kick
     ([`rumble.c:17`](../../native/platform/rumble.c#L17), [`:400`](../../native/platform/rumble.c#L400)).
     That kick is the strongest part of the cue, and it is identical across tiers.
   - After the kick, the `expf(-4u)` decay ([`rumble.c:162`](../../native/platform/rumble.c#L162)) brings
     the low motor to 22.6% / 23.9% / 26.7% of full scale for 1/4, 1/2 and 1 heart. By the middle of the
     cue (75 ms) it is at 19.1% / 19.5% / 20.2%, all on the 18% stall floor
     ([`rumble.c:55`](../../native/platform/rumble.c#L55)).
   - The high-motor peaks are 40.9% / 49.4% / 67.0% of the command range: steps of 1.6 dB and 2.6 dB
     of *command*. These are unboosted command ratios, not measured motor output or perceptual units: an
     ERM changes amplitude and frequency together as the command changes, so they cannot be counted in
     JNDs. For scale only, the lab amplitude JND is a Weber fraction of about 20% (≈ 1.6 dB) at 230 Hz on
     the arm [23] **[H]**. Comparing separate bursts is harder than detecting an
     increment on an ongoing vibration [26] **[H]**, and absolute identification is coarser still [27]
     **[H]**.
2. **A latent bug may erase the tiers entirely (code-confirmed logic; real-game frame order not yet
   measured).** When the damage action edge arrives one frame before the HP drop:
   - The first `rmh_hit()` plays HIT_LIGHT at the "no HP drop" fallback gain of 0.75
     ([`rumble_hooks.c:223`](../../native/platform/rumble_hooks.c#L223)).
   - The HP drop that follows is merged into the playing voice with `gain = max(old, new)`
     ([`rumble.c:359-369`](../../native/platform/rumble.c#L359-L369)).
   - The 1/4, 1/2 and 1-heart hits then all play at 0.75.

   This needs a frame trace from the real game first (section 7). If it holds, it is the single largest
   cause.
3. **A heavier hit can start softer than a lighter one (derived).** Kick-start only fires when the target
   is below 0.60 ([`rumble.c:19`](../../native/platform/rumble.c#L19), [`:400-401`](../../native/platform/rumble.c#L400-L401)):
   - The 1-heart light hit's high motor (target 0.665) gets no 16 ms kick, while 1/4 and 1/2 do.
   - A 2-heart HIT_HEAVY (gain 0.743) starts at 76% with no low kick at all.

   Its first 30 ms on the big motor are therefore weaker than a 1/4-heart chip's. Published ERM rise
   times are ~50 ms for phone-class parts [19], 40 ms in Immersion's worked example [22] and "on the
   order of 100 ms" per Mortimer et al. [21] **[H]** (all for motors smaller than a gamepad's grip
   motor). That a gamepad's big motor is slower, and that overdrive therefore matters for strong cues too,
   is **(derived)**, not measured.
4. **Amplitude alone cannot carry four tiers.** People absolutely identify about 3 vibration intensity
   levels at best (75% correct for 3 levels on a phone ERM). Three rhythms are identified 93-99% of the
   time [27][28] **[H]**. Gaps of 100 ms or more are detectable even at low intensity (Van Doren et al.
   via [27]) **[M]**, so a double knock with a clear gap should be countable **(derived)**.

   Recommendation: separate the tiers on three axes:
   - motor balance and duration class (chip = short, small-motor-led tap; 1/2 = one full pulse on both
     motors);
   - pulse count (1 heart = a double knock);
   - length (2+ hearts = a long full drive).
5. **Nintendo's ordinary Zelda damage rumble holds about 1/3 s.** In OoT and MM a grounded hit holds
   for 20 frames (the freeze reaction is a shorter exception: 255 held 10 frames, decay 40, under
   0.3 s [40a]), and tiers differ in duty cycle (texture) and tail shape [39][40] **[H]**. albw's damage cues
   run 150 ms (light) and most of that time is spent on the floor. Every damage tier should give the big
   motor at least about 80-120 ms of real drive per pulse.
6. **Shape per device class.** ERM pads (Xbox family, GameSir, DS4, most 8BitDo) need a stall floor and
   a long kick. LRA and voice-coil pads (Switch Pro, DualSense in improved mode, Steam Deck haptics) need
   neither. On the Switch Pro, SDL puts both motor values on one ~150 Hz carrier and limits writes to one
   per 30 ms, so only total amplitude and duration carry [5][11] **[H]**. Select a profile with
   `SDL_GetGamepadType` / VID:PID; [`rumble_set_gamepad()`](../../native/platform/rumble.c#L311-L338)
   already switches on the type for the report rate.
7. **Validate with a blind identification test, not the ordered staircase.** The rumble_cal "Play damage
   staircase" is a paired, ordered comparison, which is the easy case. Players judge single hits from
   memory. Add a randomized blind-label mode and aim for at least 80% correct per tier [27] **[H]**
   (target is a recommendation).
8. **Keep the ecosystem guardrails.** Players need an off switch and a wide intensity range, and haptics
   must never be the only channel for information [47][53] **[H]**. Use a priority mixer, not summing
   [52] **[H]** (albw already ducks lower tiers). Optionally split gains per category (Damage / Effects /
   Ambient) [53] **[H]**.

---

## 2. The hardware stack

### 2.1 What SDL does for every device

Source: SDL `release-3.4.20` (commit `f00dc919`), the version the Windows build bundles [1] **[H]**.

- `SDL_RumbleGamepad` forwards to `SDL_RumbleJoystick`. If low/high equal the last values sent, SDL only
  pushes the expiry back and does not call the driver. Duration is capped at 0xFFFF ms, and SDL re-sends
  to the driver every 2000 ms.
- albw sends a keepalive every 100 ms with a 200 ms duration
  ([`rumble.c:23-24`](../../native/platform/rumble.c#L23-L24), [`:208-210`](../../native/platform/rumble.c#L208-L210)).
  When the values are identical to the last report, SDL deduplicates them and they cost no USB traffic.
  A keepalive carries the *current* mix, though, so if the mix has drifted by less than the 1/64
  quantum since the last report it does reach the driver. They act mostly as a watchdog. The shape of
  the envelope depends only on how often albw sends *changed* values: every ≥16 ms on USB, ≥30 ms on
  wireless, and only when a motor moves by more than 1/64
  ([`rumble.c:20-25`](../../native/platform/rumble.c#L20-L25)).
- SDL has no global rumble-gain or rumble-curve hint [10] **[H]**. Every curve, floor and envelope lives
  in albw's mixer, which is also the common denominator in emulator frontends [46] **[H]**.

### 2.2 Per device class

| Class | Actuator | SDL path (default) | What reaches the motor | Quirks | Recommended compensation |
|---|---|---|---|---|---|
| Xbox 360 / One / Series and XInput clones, incl. GameSir 3537:103e, on Windows | 2 ERMs: large-mass low motor, small-mass high motor [36]; left "rough, high-amplitude", right "gentler" [13] | XInput (WGI, GameInput and RawInput are off by default outside GDK); 3537:103e is listed as an Xbox 360-type pad [2] **[H]** | Raw 16-bit, left = low, right = high [2][12] **[H]** | Speed command only, so no active braking: each cue gets a 40-100 ms coast tail [20][22] **[M]** | ERM profile: floor, long kick (≈ rise time), ≥80-120 ms big-motor pulses |
| Xbox One / Series over Bluetooth (HIDAPI) or wired GIP via libusb | 2 ERMs (+ triggers) | HIDAPI Xbox One / GIP [3] **[H]** | `value/655` → 0..100 integer, so commands below ~1% become 0. One update per 10 ms (USB) or 50 ms (BT); only the latest pending value goes out [3] **[H]** | A kick or envelope step shorter than 50 ms on BT collapses. Whether Windows BT pads reach this path or XInput was not traced | Envelope segments ≥50 ms; pulse gaps ≥60 ms |
| Linux evdev (xpad, Steam Input uinput pads) | ERM | One FF_RUMBLE effect, strong = low, weak = high [7] **[H]** | Scaled by the user's FF_GAIN, then xpad 360 `/256`, xpad One `strong/512` → 0..127 [7] **[M]** | A system gain below 100% silently compresses the range. On xpad Xbox One the top ~22% may saturate (inferred, not measured) | Do not rely on commands above ~0.8 to separate tiers |
| DualShock 4 | 2 ERMs | HIDAPI PS4: top 8 bits per motor [4] **[H]** | 8-bit | Bluetooth rumble needs `SDL_HINT_JOYSTICK_ENHANCED_REPORTS` (default 1), and it cannot be undone without a power cycle [10] **[H]** | ERM profile |
| DualSense / Edge | Voice-coil actuators emulating 2 motors | HIDAPI PS5. Firmware ≥ 0x0224, Edge, or firmware reading 0: "improved" emulation at full value; otherwise legacy emulation with both values `>>1` [4] **[H]** | 8-bit; halved on old firmware | No ERM stall, so a 0.18 floor becomes a constant felt buzz rather than a stall fix [4] **[M]** (inference). Audio haptics are off while rumbling | LRA/VC profile: no floor, no kick; ×2 on legacy firmware if we can detect it (`SDL_GetGamepadFirmwareVersion`; mapping to SDL's check unverified) |
| Switch Pro (and Joy-Con) | 2 LRAs (HD Rumble) | HIDAPI Switch [5] **[H]** | Both values become amplitudes at one fixed ~150 Hz carrier and are sent to both actuators. The table is about linear in LRA amplitude up to code 0xC8 [5][15] **[H]** | Writes limited to 1 per 30 ms; within a window the strongest wins (low dominates) [5] **[H]**. An SDL comment says the controllers its authors tested "seem to disregard" the frequency/amplitude encoding and treat any nonzero value as a binary on flag [5][11] **[H]** for the comment; which controllers (genuine or clone) is not stated, so "clones are on/off" is an inference **[M]** | No floor, no kick. Segments ≥30 ms, on/off texture periods ≥60 ms. Tiers can only differ in total amplitude and duration; use a wider amplitude spread |
| Steam Deck | "HD haptics" (actuator type not stated by Valve) | HIDAPI Steam Deck [6] **[M]** | Raw 16-bit, scaled by the user's system haptic intensity, with +2 gain (probably dB) on the left [6] **[M]** | Steam re-synthesizes rumble into haptics [14] **[H]** | Non-ERM profile: no floor; let duration carry the difference |
| Xbox 360 wired (HIDAPI, non-Windows), 8BitDo | ERMs | HIDAPI: top 8 bits [9] **[H]** | 8-bit | none | ERM profile |
| Generic DirectInput / Linux FF_SINE-only | 1 effect | SDL averages the motors: `(low/2 + high/2)/2` [8] **[H]** | One magnitude | A cue that is mostly high motor is halved | Tiers must also differ in the *sum* of the two motors |

### 2.3 ERM physics that matter here

- **Force and frequency are locked together.** Force goes as m·r·ω², so frequency rises with speed and
  force with its square [17][18] **[H]**. Precision Microdrives also warn that doubling the voltage does
  not necessarily double the speed [17], so the command-to-force mapping of a given pad is unknown until
  measured. Lowering gain on the big motor lowers both amplitude and frequency; whether that pushes light
  hits into the low-frequency "flutter" range (section 3.3) is unverified for any gamepad.
- **There is a start threshold.** A motor below its minimum start voltage may not spin at all [17] **[H]**.
  That is what `floor_lo 0.18` / `floor_hi 0.12` work around
  ([`rumble.c:55`](../../native/platform/rumble.c#L55), [`:185-190`](../../native/platform/rumble.c#L185-L190)).
- **Rise and stop times:**
  - TI gives ~50 ms typical ERM response vs ~30 ms for an LRA, for phone-class parts [19] **[H]**.
  - Immersion's US 9710065 quotes "10 ms and 60 ms, but can be up to 200 ms for slow, high inertia
    motors" [20] **[M]**. That range is the *increment* its rise-time calibration loop adds per step, not
    a measured rise time, so it is only indirect evidence that high-inertia motors are slow.
  - Mortimer et al. put eccentric-mass spin-up "on the order of 100 ms or so" [21] **[H]**.
  - A 6 mm PMD motor: 14 ms lag, 42 ms to 50% amplitude, 104 ms coast stop, 27 ms braked stop [17] **[L]**
    (datasheet numbers seen in a search snippet only).

  A gamepad's grip ERM is much heavier than any of these, so expect the slow end. No published
  accelerometer data for real gamepad motors was found (section 7).
- **Overdrive is the standard fix.** In Immersion's worked example, a motor has a 40 ms rated rise and
  40 ms decay. A 50 ms effect becomes 30 ms of overdrive (60% of the effect), 20 ms at rated voltage,
  then 20 ms of reverse-voltage braking; it reaches maximum 10 ms sooner and stops 20 ms sooner [22]
  **[H]**. albw's 30 ms low kick on a much larger motor is short by comparison **(derived)**, and it is
  skipped for strong cues.
- **Games cannot brake.** XInput and the HID reports carry speed only. The coast-down tail is whatever
  the motor does unpowered: 40 ms decay in [22]'s example, likely longer for a heavy grip motor
  (unmeasured). A gap between pulses must be longer than that tail to be felt as a gap **(derived)**.

---

## 3. Perception

### 3.1 Amplitude discrimination (JND / Weber)

- Mid-range vibrotactile amplitude JND: median Weber fraction 20% (IQR 7%), the same at every arm site
  tested. Prior forearm values were 17-30% [23] **[H]**. 20% ≈ 1.6 dB.
- The JND shrinks as intensity rises: 3.5 → 1.2 dB from 20 to 46 dB above threshold (60 Hz, chest),
  approaching 0.4 dB above 35-40 dB SL in another study; Tan sums the range as 0.4-3.5 dB, roughly
  independent of frequency [24] **[H]**.
- Near the absolute threshold the JND balloons: 18-41 dB at the fingertip [25] **[L]**. The 18% stall floor
  is an electrical threshold of the motor, not a measured human detection threshold, so whether albw's
  floor-hugging cues sit in this near-threshold zone is a hypothesis until motor output is measured
  (6.6-2) **(derived)**.
- Two separate bursts are harder to compare than an increment on an ongoing vibration (thresholds
  "consistently lower" for the continuous pedestal; bursts 100 ms apart in that test) [26] **[H]**.
  Damage hits are isolated bursts seconds apart, which is harder still **(derived)**.
- With phone-alert ERMs, going from 50% to 100% drive raised mean perceived intensity 47.9% [37]
  **[H]**. Classic
  magnitude exponents are ~0.6 at 250 Hz and ~0.95 at 60 Hz [38] **[L]**. Either way, a 2x drive step
  feels like only about 1.5x.

### 3.2 Absolute identification and rhythm

- About 15 intensity levels can be told apart side by side, but use at most 3 widely separated levels
  for absolute identification. People often reliably name only "low" and "high" [27] **[H]**.
- On a phone ERM, 3 intensity levels were identified 75% of the time, and 3 rhythms 93-95% [27] **[H]**.
  With C2 tactors, rhythm reached 96.7-99.1% [28] **[H]**. Brown recommends putting the most important
  dimension in rhythm and the less important one in intensity [27] **[H]**.
- Stimuli under ~100 ms read as taps or jabs; longer ones as flowing vibration (Gunther via [29])
  **[H]**. The transition from a pulse to a vibration sensation needs a minimum of about 25-30 ms
  [33] **[H]**.
- Gap detection: a 100 ms gap is detected at only ~8 dB SL, while a 10 ms gap needs ~25 dB SL (Van
  Doren et al. via [27]) **[M]**. Gaps of ≥100 ms are therefore the safe choice for countable knocks
  **(derived)**.
- Ng et al. found that adding pulses within one burst (up to four, at constant perceived frequency) had
  "only a minimal and inconsistent effect" on perceived intensity, while amplitude did raise it [34]
  **[H]** (abstract). This is about sub-cycle mechanical pulse trains at the fingertip, so its bearing
  on gamepad knocks is indirect. An earlier draft quoted a "1.16x" figure from a search summary; it is
  not in the abstract and has been removed.
- Duration JNDs are coarse: about 100 ms (longer first) to 200-300 ms (shorter first) against a 500 ms
  reference (Cui & Mousas via [33]) **[M]**. Duration classes should differ by about 1.5-2x or more
  **(derived)**.

### 3.3 Frequency channels and temporal summation

- Four tactile channels (P, NP I, NP II, NP III); suprathreshold stimuli are likely to drive two or
  more at once [32] **[H]** (abstract). The usual frequency split, P (Pacinian, above ~40 Hz,
  "vibration") and NP I (RA/Meissner, roughly 3-40 Hz, "flutter"), is textbook background not stated in
  the abstract **[M]**.
- Temporal summation (longer feels stronger) is a Pacinian-channel property [31] **[H]**. For 80 and
  200 Hz, thresholds drop by up to about 8 dB as duration rises from 30 to 1000 ms [31] **[H]**
  (Fontana et al. summarising Gescheider & Joelson [30]). The claims that the effect shrinks at higher
  intensity and is absent at 25 Hz come from the [30] abstract, which could not be opened (Springer
  login redirect) **[L]**. One cited study reports the opposite trend for perceived amplitude of pink
  noise at 100-700 ms (Bochereau et al. via [33]) **[M]**.
- The operating frequency of a gamepad's big motor is not documented anywhere we found. (An earlier
  draft cited [36] for "dual-ERM controllers sit in the sub-200 Hz range"; [36] actually says games
  generate *events* in the 15-150 Hz range and that eccentric-mass actuators "may not be suitable" to
  render them, so that claim was removed.) Whether the big motor runs in the flutter or the Pacinian
  range is an open question (section 7).

**Implication (hypothesis, depends on the motor's unmeasured frequency):**
- If the big low motor runs below ~40 Hz, making it run longer adds weight but little felt strength,
  and its strength has to come from amplitude, which is where the stall floor and spin-up limit it.
- If the small high motor runs in the Pacinian range, making it run longer raises felt strength,
  mainly at low-to-moderate levels.
- Working rule until measured: duration buffs on the high motor; amplitude, kick and a minimum on-time
  on the low motor.

### 3.4 Adaptation and masking

- Under sustained vibration, threshold rises exponentially with a time constant of 1.5-2 min. Adaptation
  is specific to each channel, and recovery takes minutes [35] **[H]**.
- Brief hits will not adapt the hand. A long Sustain-bus tremor or ambient bed could dull one motor's
  channel over minutes. albw's tremor cap of 4 s
  ([`rumble_hooks.c:55`](../../native/platform/rumble_hooks.c#L55)) and opt-in low-HP heartbeat
  ([`rumble_hooks.c:624-632`](../../native/platform/rumble_hooks.c#L624-L632)) are fine.
- Backward masking (a stimulus right after the target) is stronger than forward masking [27] **[H]**.
  Keep the 100-200 ms after a damage cue free of other cues. Ducking at
  [`rumble.c:455-460`](../../native/platform/rumble.c#L455-L460) only partly does this: it lowers the
  sustain and ambient buses to 0.3 × Sustain while a Normal+ transient plays, then releases over 120 ms
  ([`rumble_test.c:229-238`](../../native/platform/test/rumble_test.c#L229-L238)), and other transients
  still mix at full level by per-motor max
  ([`rumble.c:448-467`](../../native/platform/rumble.c#L448-L467)). A held quake can still start a
  tremor while its impulse is suppressed
  ([`rumble_hooks.c:527-538`](../../native/platform/rumble_hooks.c#L527-L538)). A truly quiet window
  needs explicit mixer priority (6.2).

### 3.5 Why 1/4, 1/2 and 1 heart blur today (derived from the code)

The chain is: `mix = preset × damage_gain × master`, then `report = floor + (1 − floor) × mix^1.15`
([`rumble.c:466-480`](../../native/platform/rumble.c#L466-L480)). HIT_LIGHT is 0.45 low / 0.95 high,
150 ms, exp decay on both motors ([`rumble.c:68-71`](../../native/platform/rumble.c#L68-L71)). The gain is
`0.40 + 0.60·(qh−1)/6` ([`rumble_hooks.c:223`](../../native/platform/rumble_hooks.c#L223)). Values below
are at master 1.0 (High).

| Hit (path) | damage gain | low mix → report | high mix → report | Kick low / high | Low report at 30 ms (kick ends) | Low report at 75 ms |
|---|---|---|---|---|---|---|
| 1/4 heart, HP drop same frame | 0.40 | 0.180 → 29.4% | 0.380 → 40.9% | 30 ms / 16 ms | 22.6% | 19.1% |
| 1/2 heart, same frame | 0.50 | 0.225 → 32.8% | 0.475 → 49.4% | 30 / 16 | 23.9% | 19.5% |
| 1 heart, `DMG_NORMAL`, same frame | 0.70 | 0.315 → 39.7% | 0.665 → 67.0% | 30 / **none** | 26.7% | 20.2% |
| any light hit, action one frame before HP | 0.75 (fallback, then `max`) | 0.338 → 41.5% | 0.713 → 71.6% | 30 / none | 27.4% | 20.4% |
| 1 heart, if the game uses `DMG_MIDDLE` (same frame; 0.75 if the action leads) | HIT_HEAVY 0.614 | 0.614 → 64.8% | 0.614 → 62.2% | **none / none** | (400 ms decay) | |
| 2 hearts (`qh ≥ RMH_HEAVY_DROP`) | HIT_HEAVY 0.743 | 0.743 → 76.3% | 0.743 → 74.5% | **none / none** | (400 ms decay) | |

What the table shows:

- **The onset is the same for every light tier.** The low motor gets 30 ms at 100%. That is less than
  the big motor's spin-up, so it never reaches the speed the tier's amplitude implies. 1/4 and 1/2 also
  get the same 16 ms 100% high kick.
- **The low motor carries almost no tier information.** Its tier difference only exists after the kick,
  where it is 1.4 dB (22.6 → 26.7%). By the middle of the cue it is 0.5 dB (19.1 → 20.2%), on the floor.
- **The high motor carries what tier information there is,** at 1.6 dB (1/4 → 1/2) and 2.6 dB
  (1/2 → 1) of command. How many JNDs that is cannot be said from command values alone (frequency moves
  with amplitude on an ERM), but steps this small are a weak basis for absolute identification [27].
- **Some tiers are inverted.** The 1-heart high motor loses its kick (0.665 ≥ 0.60). A 2-heart or
  `DMG_MIDDLE` hit gets no low kick, so its first 30-50 ms of big-motor drive (76%, or 65% for
  `DMG_MIDDLE`) is weaker than a 1/4-heart chip's (100%).
- **Possible collapse to 0.75.** If the action edge lands a frame ahead of the HP byte, all tiers up to
  1 heart play at 0.75: the first `rmh_hit()` uses the fallback gain, then the merge at
  [`rumble.c:359-369`](../../native/platform/rumble.c#L359-L369) keeps the max (and restarts the voice at
  t = 0 without re-arming the kick). This holds for Light-class actions (`DMG_NORMAL` etc.); a leading
  `DMG_MIDDLE` instead plays HIT_HEAVY at 0.75 and the late Light-sized drop is swallowed
  ([`rumble_hooks.c:477-479`](../../native/platform/rumble_hooks.c#L477-L479)). rumble_cal's self-test
  ("HP lag 100 ms") confirms that the late drop re-fires HIT_LIGHT with a hook gain of 0.40. Past the
  80 ms category cooldown (`cooldown_ms = 80`, [`rumble.c:71`](../../native/platform/rumble.c#L71)), that
  starts a second voice on top of the fading 0.75 one. Inside the cooldown, it merges into the 0.75 voice
  **(derived)**.

---

## 4. Prior art

| Project / platform | How rumble strength is expressed | Tiering technique | Worth borrowing? |
|---|---|---|---|
| OoT / MM rumble manager (decomp, in SoH and 2S2H) [39][40] **[H]** | On/off motor; a u8 accumulator overflows at the request's intensity, giving duty ≈ I/256 at a 60 Hz tick. The strongest request wins | Damage < 5: (120, hold 20 frames, decay 10), about 47% duty with a ~530 ms soft tail. Otherwise (180, 20, 100), about 70% duty, ~360 ms with a hard stop. Knockback (255, 20, 150) is solid | **Yes**: an ordinary-hit hold of about 1/3 s (freeze is shorter, 10 frames [40a]), and tiers built from texture (duty) plus tail shape, not amplitude alone |
| libultraship / Ship of Harkinian [41] **[H]** | Every tick sends `SDL_RumbleGamepad(low%, high%, 0)` on or off; defaults 50% / 50%; separate low and high sliders | Keeps the N64 on/off bitstream; motor inertia smooths it | **Partly**: proof that 60 Hz on/off through SDL3 works on real pads; per-motor balance sliders |
| Zelda64Recomp [42] **[H]**, analysis **[M]** | First-order ramp (+0.17 on, ×0.92−0.01 off), then smoothstep, high motor only, default 25% | My equilibrium arithmetic: saturates at duty ≥ ~33%, so OoT's 47% light and 70% medium hits would both pin at 1.0 | **No, it is a warning**: smoothing plus an early-saturating curve merges tiers |
| yuzu-derived (Eden) [43] **[H]** | `(a + a^0.35)/2` on non-HD pads; frequency-dependent attenuation (`sdl_driver.cpp:201-218`); per-player strength; 15 ms rate limit; at strength ≤ 0.7 a flatter `(a + a^0.5)/2` curve (labelled "Linear") | none | **Partly**: a concave lift squeezes tiers (0.25 → 0.43, 0.5 → 0.64), which albw's floor + x^1.15 also does. Borrow "curve depends on user strength" |
| Dolphin [44] **[H]** | GC on/off motor → one value to both SDL motors (or L/R); 10 s duration refreshed on change | None (the game's own timing) | Per-motor and combined mapping UI only |
| Cemu [45] **[H]** | Wii U `VPADControlMotor` bit patterns replayed at 60 Hz; on = both motors at the user's strength | Tiers are on/off patterns | **Yes, conceptually**: the Wii U GamePad API only expresses rumble as on/off patterns, so Wii U games (BotW included, which skips HD Rumble on Switch [50]) tier by pattern **(derived)** |
| RetroArch / libretro [46] **[H]** | STRONG / WEAK u16 per port, one global gain | None | Confirms envelopes must live in the game |
| Steam Input [14] **[H]** | Two motor speeds; Deck and Steam Controller re-synthesize them as haptics; a repeated pulse with on/off µs "changes the texture" | none | Supports on/off duty as a texture axis |
| Immersion 2010 best practices [52] **[H]** | none | Priority scheme, one effect at a time; players want to "gauge how bad you are damaged" | Priority mixer (albw has this) |
| Silent Hill 3 etc. (DiGRA 2019 typology) [57] **[H]** | none | Low-health heartbeat in two strength steps (Silent Hill 3); "taking hits" recurs as a common rumble type across the titles surveyed | Keep status cues (low HP) distinct from damage cues |

**Best ideas to borrow, ranked:**
1. A minimum damage hold of ≥250-350 ms total for anything above a chip (OoT [40]).
2. Tiers built from texture plus envelope, not gain alone (OoT duty; Cemu and Wii U patterns [45]).
3. Pulse count as a countable rhythm (Apple doubles strikes for contrast [55]; XAG's "3 quick pulses"
   example [47] **[L]** for that specific example).
4. Per-device / per-motor balance (libultraship sliders [41]; Sega and Square Enix per-controller
   alignment talks [56] **[M]**).
5. A user-strength-aware curve (Eden [43]).

---

## 5. Platform design guidance

No public guideline gives millisecond numbers for damage tiers. The concrete rules that do exist:

- **Strength should follow importance and frequency.** Frequent events subtle, important events strong;
  prefer no haptics to "buzzy" haptics; a phone LRA may ring 20-50 ms past a 20 ms input [48] **[H]**.
  Apple: a bigger impact (a jump from a tree) can be stronger than a small one, a hit should feel very
  different from a subtle cue, and haptic intensity and sharpness should match the accompanying animation
  [54] **[H]**. "Bigger hits differ in texture as well as strength" is our reading of that, not a quote.
- **Work in perceptual units.** Android's envelope API treats intensity as dB above threshold and keeps
  effects ≥10 dB above detection [49] **[H]**. Android's reference is the human detection
  threshold at the same frequency, which albw has not measured. For albw: spacing tiers in dB rather than
  linearly in command is a reasonable starting rule, but the stall floor is only a stand-in for that
  threshold until the accelerometer and quiz data (6.6) exist **(derived)**.
- **One effect at a time, with priorities**; drop low-priority effects under high-priority ones [52]
  **[H]**. albw: transient bus max plus ducking at
  [`rumble.c:448-467`](../../native/platform/rumble.c#L448-L467).
- **Causality and harmony.** Rumble in sync with the sound and the hit frame [52][55] **[H]**. Lofelt
  suggests keeping video-to-haptic latency under 20 ms [58] **[M]**. That argues against delaying a hit
  cue to wait for data, and for an immediate kick.
- **Accessibility.** Off switch plus a wide-range strength setting; haptics never the only channel
  [47] **[H]**. Per-purpose sliders where haptics serve different purposes [53] **[H]**.
- **The two Xbox motors differ.** The left is rough and strong, the right gentle and higher-frequency;
  the same value does not feel the same on both [13] **[H]**.
- **Cross-device consistency.** Sega (CEDEC 2026) and Square Enix (CEDEC 2023) present per-controller
  alignment of vibration [56] **[M]** (abstract and press report only, no numbers).

---

## 6. Recommendations for albw-native

### 6.1 Fix the signal-chain defects first (small, testable)

1. **Make damage tiers immune to HP-vs-action ordering**
   ([`rumble_hooks.c:471-483`](../../native/platform/rumble_hooks.c#L471-L483),
   [`rumble.c:359-369`](../../native/platform/rumble.c#L359-L369)). Steps:
   - First instrument: add an opt-in `ALBW_RUMBLE_HOOK_LOG` that prints `action`, `hp`, `drop` and the
     chosen kind and gain per frame, next to the existing `ALBW_RUMBLE_SFX_LOG`
     ([`rumble_hooks.c:379-385`](../../native/platform/rumble_hooks.c#L379-L385)).
   - If the action edge does lead the HP drop: play the action-only provisional hit as the **chip**
     pattern, which is the smallest tier.
   - When the HP drop arrives inside `RMH_MERGE_MS`, *retarget* the provisional voice in place, by
     handle, to the HP-derived tier preset at its own gain. Do not take `max()`. If HP confirms the chip,
     keep the provisional voice as is. Do **not** implement this as `rumble_stop()` then `rumble_play()`:
     the stop clears the voice ([`rumble.c:408-411`](../../native/platform/rumble.c#L408-L411)), and a
     replay inside the category cooldown with no active voice to merge into is swallowed
     ([`rumble.c:359-369`](../../native/platform/rumble.c#L359-L369); the existing test asserts exactly
     this at [`rumble_test.c:273-275`](../../native/platform/test/rumble_test.c#L273-L275)). The retarget
     path must run before the normal cooldown merge.
   - This adds no latency. The chip's onset is the start of every larger tier anyway.
   - Red test in `native/platform/test/rumble_test.c`: action at frame N, HP drop 1/2/4 qh at N+1 must
     yield three distinct presets or gains.
2. **Stop scaling the tier presets a second time.** Today the tier shows up twice: the preset amplitude
   ×, and `rumble_hooks_damage_gain()` ([`rumble_hooks.c:216-229`](../../native/platform/rumble_hooks.c#L216-L229))
   compresses it to 0.40-1.0 before the curve. Pick the tier preset from `drop` and play it at gain 1.0.
   Keep `damage_gain` only for the element and guard flavours.
3. **Select the tier from the HP drop, not the action name.** The 1-heart outcome should not depend on
   whether the game used `DMG_NORMAL` or `DMG_MIDDLE`
   ([`rumble_hooks.c:192-210`](../../native/platform/rumble_hooks.c#L192-L210), [`:594`](../../native/platform/rumble_hooks.c#L594), [`:604`](../../native/platform/rumble_hooks.c#L604)).
   The action still decides element vs guard vs physical. With no HP drop (invincible or unknown HP), use
   the action as the fallback.
4. **Change when the kick fires.** Replace `target < RMB_KICK_MAX_TARGET (0.60)`
   ([`rumble.c:19`](../../native/platform/rumble.c#L19), [`:400-401`](../../native/platform/rumble.c#L400-L401))
   with "the motor is at rest or near the floor and the target is above the floor". Today the kick
   overwrites the motor with 1.0 *after* master gain
   ([`rumble.c:468-480`](../../native/platform/rumble.c#L468-L480)), so a kick at any target would send
   a Low-setting heavy hit at 100% for 80 ms. Scale the kick amplitude by the master gain (or cap it at
   a profile-specific value times master) so the Intensity setting still bounds the peak. Immersion's scheme
   overdrives regardless of target [22]; that strong cues on a heavy motor gain most from it is
   **(derived)**. Make the kick length a per-profile parameter (6.4) and lengthen the low kick toward the
   measured rise time; 50-80 ms is a starting guess to confirm with 6.6-2 (Immersion overdrives for 30
   of 50 ms on a 40 ms-rise motor [22]; Mortimer gives ~100 ms spin-up [21]).
5. **Re-kick each pulse** of a multi-pulse cue when the motor has coasted below about half speed. Today
   the kick is armed only in `rumble_play()`.

### 6.2 Proposed damage-tier design (ERM profile, master = 1.0)

Design rules from sections 3-5:
- at most 3 amplitude classes;
- each tier differs on at least two axes;
- every low-motor pulse has ≥80-120 ms of real drive;
- commanded pulse gaps of at least the measured coast-to-10% time plus ~100 ms (the low-intensity
  gap-detection point, section 3.2). With [22]'s 40 ms decay that is ~140 ms; a heavier motor may need
  ~200 ms. The table uses 120 ms as a placeholder that is probably too short and must be set after the
  6.6-2 measurement **(derived)**;
- the lightest tier sits well above the floor and is made "small" by brevity and by leaning on the
  small motor.

Amplitudes below are mixer inputs. The report after the ERM curve is in brackets.

| Tier (qh lost) | Character | Pulses | Low amp [report] | High amp [report] | Low on-time | High on-time | Gap | Envelope | Kick low / high | Total incl. tail |
|---|---|---|---|---|---|---|---|---|---|---|
| **Chip** 1/4 (1) | crisp single tap, small-motor led | 1 | 0.30 [38.5%] | 0.80 [80.1%] | 90 ms | 110 ms | none | hold 70%, then 30 ms release | 50 ms / 20 ms | ~150 ms |
| **Light** 1/2 (2-3) | one full knock, both motors | 1 | 0.60 [63.6%] | 1.00 [100%] | 180 ms | 160 ms | none | hold 60%, then exp release | 60 / 20 | ~250 ms |
| **Medium** 1 (4-7) | double knock | 2 | 0.85 [86.0%] | 1.00 [100%] | 2 × 140 ms | 2 × 110 ms | 120 ms placeholder (≥140-200 ms after measuring coast) | square pulses, short release on the second | 60 + re-kick 30 / 20 each | ~460-540 ms |
| **Heavy** 2+ (8+) | long full slam | 1 long (optional third knock at ≥16 qh) | 1.00 [100%] | 1.00 [100%] | 400 ms | 120 ms | (150 ms before the optional knock) | hold 150 ms, then exp decay | 80 / 0 | ~450-700 ms |

Why these numbers:
- Low-motor reports step 38.5 → 63.6 → 86.0%: +4.4 dB, then +2.6 dB. If speed were proportional to
  the command, force ∝ ω² would roughly double those dB [17], but [17] warns speed is not linear in
  voltage, so this is an upper-bound guess **(derived)**.
- Chip vs Light differs on duration class (tap < 100 ms vs flowing > 150 ms [29]), motor balance, and
  6 dB of low-motor mix input (4.4 dB after the curve).
- Light vs Medium differs on pulse count, the most reliable channel [27][28].
- Medium vs Heavy differs on length and envelope (a slam with a tail vs knocks), as OoT does [40].

Sanity checks:
- The chip's commanded length (110 ms) is under the old HIT_LIGHT's 150 ms, and its felt length with
  tail (~150 ms) is about 1/3 of HIT_HEAVY's 400 ms.
- The Medium double knock overlaps DiGRA's heartbeat pattern [57]. Keep the low-HP heartbeat
  ([`rumble.c:144-147`](../../native/platform/rumble.c#L144-L147)) clearly different: it uses the low
  motor only, at 0.25, with a 190 ms period.

Element and guard keep their own presets (texture-coded via `PULSES`) but should take the same minimum
on-time rule.

**Code shape:**
- `RumblePreset` ([`rumble.h:68-76`](../../native/platform/rumble.h#L68-L76)) needs three things:
  - `hold_frac` (or `hold_ms`), for a new `RUMBLE_ENV_HOLD_DECAY`;
  - `pulse_count` + `pulse_on_ms` (the existing `RUMBLE_ENV_PULSES` is a fixed 35% duty loop,
    [`rumble.c:165-167`](../../native/platform/rumble.c#L165-L167));
  - a per-voice re-kick flag.
- New cues `RUMBLE_CUE_HIT_CHIP` and `RUMBLE_CUE_HIT_MEDIUM`. HIT_LIGHT becomes the 1/2 tier.
- rumble_cal's "20 cues" counts, catalog and self-test must be updated in the same PR. Its
  `rumble_consts.h` zero-drift extraction will pick up the new `RMB_*` defines automatically.

### 6.3 Minimum big-motor times (ERM)

- Any cue that uses the low motor and is meant to be felt as "weight": ≥80 ms commanded drive after the
  kick ends, ≥120 ms preferred. Medium's knocks are 140 ms so each leaves 80 ms after its 60 ms kick.
  The Chip is an explicit exception: it is small-motor led and its 90 ms low pulse (40 ms after the kick)
  is background, not weight; if the quiz shows it too thin, lengthen it rather than raise the high motor.
- Short cues under ~60 ms (CLANK 45 ms low, SHOT_KICK 35 ms low, HIT_CONFIRM 55 ms low:
  [`rumble.c:116-123`](../../native/platform/rumble.c#L116-L123), [`:140-143`](../../native/platform/rumble.c#L140-L143))
  should drop the low motor or lean on the high motor. Below spin-up, a low motor adds only a mushy
  start and a coast tail [20][22]. This is also what Immersion's "sword: light, feathery" means [52].
- Gaps meant to be felt: on ERM, measured coast tail plus ~100 ms (probably 140-200 ms; 120 ms is a
  floor, not a target); ≥60 ms on Switch Pro (2 SDL write windows); ≥50 ms segments on Bluetooth Xbox
  HIDAPI.

### 6.4 Per-device compensation

Add a profile table chosen in [`rumble_set_gamepad()`](../../native/platform/rumble.c#L311-L338) from
`SDL_GetGamepadType()` plus VID:PID overrides:

| Profile | Match | floor_lo / floor_hi | gamma | kick low / high | min segment | Notes |
|---|---|---|---|---|---|---|
| `erm` (default) | XBOX360, XBOXONE, PS3, PS4, STANDARD, unknown | 0.18 / 0.12 (re-measure) | 1.15 | 60 / 20 ms (re-measure) | 16 ms USB, 30 ms BT, 50 ms if HIDAPI Xbox BT | Current behaviour, longer kick |
| `lra_switch` | NINTENDO_SWITCH_PRO | 0 / 0 | ~1.0 | off | 30 ms | Low and high share one carrier, so motor balance gives no texture: compensate by amplitude sum (hypothesis, Pro only). Tier spread e.g. 0.30 / 0.55 / 0.80 / 1.0 |
| `lra_joycon_pair` | JOYCON_PAIR (combined device) | 0 / 0 | ~1.0 | off | 30 ms | Keep the two channels distinct: SDL sends low only to the left Joy-Con and high only to the right ([SDL 3.4.20 `SDL_hidapi_switch.c:1783-1790`](https://github.com/libsdl-org/SDL/blob/release-3.4.20/src/joystick/hidapi/SDL_hidapi_switch.c#L1783-L1790), forwarded per child by [`SDL_hidapi_combined.c:109-119`](https://github.com/libsdl-org/SDL/blob/release-3.4.20/src/joystick/hidapi/SDL_hidapi_combined.c#L109-L119)), so folding them into a sum would move the cue between hands. Single Joy-Cons get only one channel |
| `vc_dualsense` | PS5 | 0 / 0 | ~1.0 | off | 16 ms | ×2 on legacy firmware if detectable (unverified) |
| `deck` | VID:PID 28DE:1205 | 0 / 0 | 1.0 | off | 16 ms | User haptic setting applies on top; duration carries tiers |

The pattern structure (pulse count, duration class) is the part that survives every profile. Keep it
identical across profiles and vary only amplitude, floor and kick. `rumble_set_floors()` already exists
([`rumble.c:267-271`](../../native/platform/rumble.c#L267-L271)); profiles extend it with kick lengths.
Profiles also need a `layout.cfg` override for users whose pad is misclassified.

### 6.5 Settings and accessibility

- **Intensity.** Off / Low 0.4 / Medium 0.7 / High 1.0
  ([`rumble.c:238-241`](../../native/platform/rumble.c#L238-L241)) is applied *before* the curve
  ([`rumble.c:468-469`](../../native/platform/rumble.c#L468-L469)). At Low, the proposed tiers' low-motor
  reports become 25.2 / 33.9 / 41.7 / 46.6%, which compresses toward the floor. Two options:
  - accept it, because pulse count and duration still separate the tiers at Low (the main point of the
    structural design); or
  - follow Eden [43] and use a gentler curve at low user strength.

  These figures are the post-kick drive only. With today's kick code
  ([`rumble.c:468-480`](../../native/platform/rumble.c#L468-L480)) every kicking motor reads 100% for the
  kick window regardless of the setting, so the kick must be scaled by master (6.1-4) before these
  numbers describe what Low feels like. Do not let a tier buff or a kick bypass the master gain [47].
- **Off is real.** Level 0 zeroes the reports ([`rumble.c:433-437`](../../native/platform/rumble.c#L433-L437)).
  Meets XAG 110 [47].
- **Sustain slider.** Scales only the SUSTAIN / AMBIENT buses
  ([`rumble.c:465-467`](../../native/platform/rumble.c#L465-L467)). Optional, per GAG [53]: rename it, or
  add a third control, so there are separate "Damage & combat" and "World effects" gains.
- **Keep haptics redundant.** Every damage tier already has audio and visual feedback in the game. No
  change needed.

### 6.6 Calibrating and testing with tools/rumble_cal

The tool already drives the real mixer and hooks ([README](../../tools/rumble_cal/README.md)). Protocol:

1. **Stall floor per motor and pad.** Use the raw deadzone finder (`/api/raw`, which bypasses the mixer)
   and step each motor up from 0. Record the lowest command that reliably starts it from rest and the
   lowest that keeps it spinning. Use these for `floor_lo` / `floor_hi` per profile. Do it on the GameSir
   and the Switch Pro at least.
2. **Spin-up and coast with an accelerometer.** Tape a phone running an accelerometer logger to the grip.
   Use raw steps 0 → 100%, 0 → 60% and 0 → 30%, holding each for 500 ms, then 0. Read t50 / t90 and the
   coast-to-10% time. Set kick low ≈ t50 at 100%. Set the knock gap to coast-to-10% + ~100 ms (replacing the 120 ms placeholder). Read the dominant
   vibration frequency of each motor from the same log (it settles the section 3.3 hypothesis), but only
   if the logger's verified sample rate is above twice the highest frequency of interest. Android caps
   ordinary apps at 200 Hz without `HIGH_SAMPLING_RATE_SENSORS`
   ([Android sensor rate limiting](https://developer.android.com/develop/sensors-and-location/sensors/sensors_overview#sensors-rate-limiting)),
   so a 150 Hz component would alias to about 50 Hz. Check the app's reported rate and use a higher-rate
   sensor if it falls short. Timing (t50, t90, coast) from the envelope is fine at 200 Hz. This also
   fills the "no published gamepad ERM data" gap.
3. **Audition the tier table.** Enter the 6.2 presets in the preset matrix (Edited vs Stock A/B). Fire
   them through the damage card with "Through observer" at HP lag 0, 16, 33 and 100 ms, to confirm the
   6.1-1 retarget.
4. **Blind identification (new feature).** Add a "tier quiz" mode: random order, at least 3-6 s apart,
   with the player labeling chip / light / medium / heavy. 20 trials per tier, at each of Low, Medium and
   High, on each test pad. Pass: ≥80% per tier and no tier confused with a neighbour more than 15% of the
   time. Run it with at least one person other than the designer. The ordered staircase (900 ms apart)
   stays as a quick paired check only.
5. **Self-test.** Extend `--self-test` to cover the new cues, the retarget rule, kick-at-any-target, and
   the per-profile floors. Mirror the red tests in `native/platform/test/rumble_test.c`
   (`tools/run_host_tests.sh`).
6. **In game.** Run with `ALBW_RUMBLE_HOOK_LOG=1` (proposed), take 1/4, 1/2 and 1-heart hits from known
   enemies, and confirm the logged tier matches the hearts lost.

---

## 7. Open questions (and what needs a physical controller)

| Question | Why it matters | How to settle it |
|---|---|---|
| Does the damage action edge lead the HP byte by a frame in the real game? | It decides whether all light tiers collapse to 0.75 (section 3.5) | `ALBW_RUMBLE_HOOK_LOG` trace in game (no controller needed beyond an active target, per AGENTS.md) |
| Which actions (`DMG_NORMAL` vs `DMG_MIDDLE`) go with which heart amounts? | Today it changes the cue for the same 1-heart loss | Same trace |
| Real spin-up (t50, t90) and coast of the GameSir 3537:103e and an Xbox Series pad | Sets the kick length and the gap; no published data found | Accelerometer protocol in 6.6-2 (**needs pad**) |
| Vibration frequency of each motor across the command range (flutter < ~40 Hz or Pacinian?) | Decides whether duration buffs on the big motor add felt strength (section 3.3) | Same accelerometer log, FFT (**needs pad**) |
| Real stall floor per motor (is 0.18 / 0.12 right for each pad?) | Floors set the bottom of every tier | Raw deadzone finder (**needs pad**) |
| Does the Switch Pro in SDL feel any difference between "low" and "high"? (Same carrier per SDL source) | Decides whether motor balance can encode tiers on the Pro | Raw A/B on the Pro (**needs pad**) |
| Do Windows Bluetooth Xbox pads go through XInput or HIDAPI Xbox One (50 ms limit)? | Envelope granularity | Log `SDL_GetGamepadPath` / driver; trace `SDL_hidapi_xboxone.c:380-385` (**needs pad**) |
| DualSense firmware detection for the legacy ×0.5 emulation | Light tiers halved on old firmware | Compare `SDL_GetGamepadFirmwareVersion` to SDL's 0x0224 check (**needs pad**) |
| Steam Deck actuator type and how Steam Input scales rumble outside the Deck | Profile choice | Valve docs or teardown; test on a Deck (**needs device**) |
| Does xpad (Linux) saturate Xbox One strong above ~78%? | Top of the curve may be flat on Linux | Linux test with an accelerometer (**needs pad**) |
| Do Switch-protocol clones (8BitDo in Switch mode) treat amplitude as on/off? | Only pattern-based tiers would survive | Test (**needs pad**) |
| Is the proposed tier table identifiable at ≥80%? | The goal | Blind quiz in 6.6-4 (**needs pad and testers**) |

Research gaps carried from the investigation:
- Primary psychophysics papers seen only via abstract or snippet: Verrillo 1965, Gescheider & Joelson
  1983 full text, Kaaresoja & Linjama 2005, the 18-41 dB near-threshold JND paper, and the Stevens
  exponents.
- No GDC-grade source for commercial damage-rumble tiers (Returnal, Astro, Forza, Halo/Gears, Nintendo
  HD Rumble). Sony and GDK haptics docs are under NDA.
- DS4Windows PR #2572 (claim that legacy DualSense emulation is non-linear) could not be opened.

---

## 8. Sources

Accessed 2026-12-12 unless noted. "(not opened)" = seen via search summary only. SDL links are pinned
to `release-3.4.20` (`f00dc919ca35b9756316e86c4777392de442f9b2`) unless stated.

1. SDL `SDL_joystick.c` L2045-2085 (rumble dedup, expiry, resend). https://github.com/libsdl-org/SDL/blob/f00dc919ca35b9756316e86c4777392de442f9b2/src/joystick/SDL_joystick.c#L2045-L2085 (source code)
2. SDL `SDL_xinputjoystick.c` L367-380 (+ WGI/GameInput/RawInput defaults, `controller_list.h:332`). https://github.com/libsdl-org/SDL/blob/f00dc919ca35b9756316e86c4777392de442f9b2/src/joystick/windows/SDL_xinputjoystick.c#L367-L380 (source code)
3. SDL `SDL_hidapi_xboxone.c` L533-603 (+ `SDL_hidapi_gip.c:2906-2908`). https://github.com/libsdl-org/SDL/blob/f00dc919ca35b9756316e86c4777392de442f9b2/src/joystick/hidapi/SDL_hidapi_xboxone.c#L533-L603 (source code)
4. SDL `SDL_hidapi_ps5.c` L718-745 (+ `SDL_hidapi_ps4.c:892-903`; Linux v6.12 `hid-playstation.c`). https://github.com/libsdl-org/SDL/blob/f00dc919ca35b9756316e86c4777392de442f9b2/src/joystick/hidapi/SDL_hidapi_ps5.c#L718-L745 (source code)
5. SDL `SDL_hidapi_switch.c` L1715-1738 and L50-58. https://github.com/libsdl-org/SDL/blob/f00dc919ca35b9756316e86c4777392de442f9b2/src/joystick/hidapi/SDL_hidapi_switch.c#L1715-L1738 , https://github.com/libsdl-org/SDL/blob/f00dc919ca35b9756316e86c4777392de442f9b2/src/joystick/hidapi/SDL_hidapi_switch.c#L50-L58 (source code)
6. SDL `SDL_hidapi_steamdeck.c` L428-446 (+ Linux v6.12 `hid-steam.c:513-541`). https://github.com/libsdl-org/SDL/blob/f00dc919ca35b9756316e86c4777392de442f9b2/src/joystick/hidapi/SDL_hidapi_steamdeck.c#L428-L446 (source code)
7. SDL `linux/SDL_sysjoystick.c` L1642-1683 (+ Linux v6.12 `ff-memless.c:268-288`, `xpad.c:1519-1520, 1554-1555`, `Documentation/input/ff.rst`). https://github.com/libsdl-org/SDL/blob/f00dc919ca35b9756316e86c4777392de442f9b2/src/joystick/linux/SDL_sysjoystick.c#L1642-L1683 ; kernel tree https://github.com/torvalds/linux/tree/v6.12/drivers/input (source code; kernel URL reconstructed from the tag the investigation read)
8. SDL `SDL_dinputjoystick.c` L892-925. https://github.com/libsdl-org/SDL/blob/f00dc919ca35b9756316e86c4777392de442f9b2/src/joystick/windows/SDL_dinputjoystick.c#L892-L925 (source code)
9. SDL `SDL_hidapi_8bitdo.c` L384-405 (+ `SDL_hidapi_xbox360.c:253-256`). https://github.com/libsdl-org/SDL/blob/f00dc919ca35b9756316e86c4777392de442f9b2/src/joystick/hidapi/SDL_hidapi_8bitdo.c#L384-L405 (source code)
10. SDL `SDL_hints.h` L1381-1404 (ENHANCED_REPORTS; no rumble-gain hint). https://github.com/libsdl-org/SDL/blob/f00dc919ca35b9756316e86c4777392de442f9b2/include/SDL3/SDL_hints.h#L1381-L1404 (header docs)
11. SDL `release-3.4.22` `SDL_hidapi_switch.c` L1726-1741 (binary-flag comment). https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/joystick/hidapi/SDL_hidapi_switch.c#L1726-L1741 (source code; the same comment is in the bundled 3.4.20 at L1716-1718 inside [5]'s range, so this newer pin is redundant)
12. Microsoft, `XINPUT_VIBRATION`. https://learn.microsoft.com/en-us/windows/win32/api/xinput/ns-xinput-xinput_vibration (official docs)
13. Microsoft, Gamepad and vibration (UWP). https://learn.microsoft.com/en-us/windows/uwp/gaming/gamepad-and-vibration (official docs)
14. Valve, Steamworks ISteamInput. https://partner.steamgames.com/doc/api/isteaminput (official docs; first ~100k characters read)
15. dekuNukem, Nintendo Switch reverse engineering, `rumble_data_table.md`. https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering/blob/master/rumble_data_table.md (reverse-engineering doc; content read in the investigation, URL not pinned to a commit)
16. Linux v6.12 `drivers/hid/hid-nintendo.c` (default bands 160/320 Hz, :300-301; actuator mapping :1935-1981). https://github.com/torvalds/linux/blob/v6.12/drivers/hid/hid-nintendo.c (source code; URL reconstructed from the tag)
17. Precision Microdrives AB-029, vibration motors: voltage vs frequency vs amplitude. https://www.precisionmicrodrives.com/content/ab-029-vibration-motors-voltage-vs-frequency-vs-amplitude/ (manufacturer bulletin; 306-109 datasheet figures via search snippet only, not opened)
18. Precision Microdrives AB-004. https://www.precisionmicrodrives.com/ab-004 (manufacturer application note)
19. Texas Instruments SLOA194A, Haptic Energy Consumption. https://www.ti.com/lit/an/sloa194/sloa194.pdf (vendor app note)
20. US 9710065 (Immersion), ERM control. https://patents.google.com/patent/US9710065 (patent; the "10-60 ms, up to 200 ms" range is the calibration step increment, not a measured rise time)
21. US 9607491 B1 (Mortimer, Zets, Morcos). https://patents.google.com/patent/US9607491B1/en (patent)
22. US 8791799 B2 (Immersion), overdrive and braking worked example. https://patents.google.com/patent/US8791799B2/en (patent)
23. Frontiers in Neuroscience 2022, vibrotactile amplitude Weber fraction on the arm. https://www.frontiersin.org/articles/10.3389/fnins.2022.958415/full (peer-reviewed)
24. H. Z. Tan, PhD thesis (MIT 1996), chapter 1 review. https://engineering.purdue.edu/~hongtan/pubs/PhDThesis/tan.chap1.pdf (thesis review)
25. Just noticeable differences of low-intensity vibrotactile forces at the fingertip. https://www.researchgate.net/publication/262241747_Just_Noticeable_Differences_of_Low-Intensity_Vibrotactile_Forces_at_the_Fingertip (peer-reviewed; not opened)
26. Gescheider, Bolanowski, Verrillo et al. 1990, JASA 87:330-338. https://pubmed.ncbi.nlm.nih.gov/2299043/ (abstract)
27. L. M. Brown, PhD thesis (Glasgow 2007), Tactons. https://www.dcs.gla.ac.uk/~stephen/papers/theses/lorna_brown_thesis.pdf (thesis)
28. Brown, Brewster & Purchase, MobileHCI 2006. http://www.cs.columbia.edu/~coms6998-11/papers/Brown_MobHCI06.pdf (peer-reviewed conference)
29. Brewster & Brown, Tactons, CHI 2004. https://eprints.gla.ac.uk/3444/1/tactons_nonvis.pdf (peer-reviewed short paper)
30. Gescheider & Joelson 1983, Perception & Psychophysics 33:156-162. https://link.springer.com/article/10.3758/BF03202833 (abstract)
31. Fontana et al. 2018, open-access chapter (summary of temporal summation). https://link.springer.com/content/pdf/10.1007/978-3-319-58316-7_4.pdf (book chapter)
32. Bolanowski et al. 1988, JASA 84:1680-1694, four-channel model. https://pubmed.ncbi.nlm.nih.gov/3209773/ (abstract)
33. Remache-Vinueza, Trujillo-León & Vidal-Verdú 2025, Sci. Rep. 15:5057. https://www.ncbi.nlm.nih.gov/pmc/articles/PMC11814341/ (peer-reviewed)
34. Ng, Birznieks & Vickery 2026, J Physiol (doi 10.1113/JP290236). https://pubmed.ncbi.nlm.nih.gov/42329899/ (abstract, read via NCBI E-utilities; the earlier 1.16x figure is not in it and was removed)
35. Hollins et al. 1990, https://pubmed.ncbi.nlm.nih.gov/2378193/ ; Goble & Hollins 1993, https://pubmed.ncbi.nlm.nih.gov/8423258/ ; Leung, Bensmaia et al. 2005, https://pubmed.ncbi.nlm.nih.gov/16222071/ (abstracts)
36. US 11203041 B2 (General Vibration / SIE), dual-ERM controllers. https://patents.google.com/patent/US11203041B2/en (patent; supports "one large, one small rotating mass" only, not a controller frequency range)
37. MDPI Sensors 2023, 23(12):5651, ERM alert perceived intensity. https://www.mdpi.com/1424-8220/23/12/5651 (peer-reviewed)
38. Stevens's power law (exponent table). https://en.wikipedia.org/wiki/Stevens%27s_power_law (secondary; primary not opened)
39. 2 Ship 2 Harkinian `mm/src/code/sys_rumble.c` L68-109. https://github.com/HarbourMasters/2ship2harkinian/blob/99a989d7a697ee551b2ba8bcc12f6624ad2eabf0/mm/src/code/sys_rumble.c#L68-L109 (source code)
40. Shipwright `z_player.c` L4638-4642 (damage rumble tiers). https://github.com/HarbourMasters/Shipwright/blob/df7c32a8bac3f2435283f8e40e8c90281404969e/soh/src/overlays/actors/ovl_player_actor/z_player.c#L4638-L4642 (source code)
40a. Shipwright `z_player.c` L4552-4559 (freeze reaction: `Player_RequestRumble(this, 255, 10, 40, 0)`). https://github.com/HarbourMasters/Shipwright/blob/df7c32a8bac3f2435283f8e40e8c90281404969e/soh/src/overlays/actors/ovl_player_actor/z_player.c#L4552-L4559 (source code; added after the Codex review)
41. libultraship `SDLRumbleMapping.cpp` L20-42. https://github.com/Kenix3/libultraship/blob/759b13401cd6903daa67a00a753066f791622e78/src/ship/controller/controldevice/controller/mapping/sdl/SDLRumbleMapping.cpp#L20-L42 (source code)
42. Zelda64Recomp `src/game/input.cpp` L537-563. https://github.com/Zelda64Recomp/Zelda64Recomp/blob/b65c482ed672258eb684ab94a4e8c8aa662615ee/src/game/input.cpp#L537-L563 (source code)
43. Eden (yuzu-derived) `sdl_driver.cpp` L1001-1033 (+ `emulated_controller.cpp:1256-1285`). https://github.com/eden-emulator/mirror/blob/e6bedeeef9934bb639294124d77bb8c50a64b37e/src/input_common/drivers/sdl_driver.cpp#L1001-L1033 (source code)
44. Dolphin `SDLGamepad.h` L174-191. https://github.com/dolphin-emu/dolphin/blob/cfa6508ddd165946d6b75140d314aace21ae35db/Source/Core/InputCommon/ControllerInterface/SDL/SDLGamepad.h#L174-L191 (source code)
45. Cemu `VPADController.cpp` L156-185. https://github.com/cemu-project/Cemu/blob/fa7a265e0370d7d740917b1b5a23bae7978133c4/src/input/emulated/VPADController.cpp#L156-L185 (source code)
46. RetroArch `libretro.h` L7837-7869. https://github.com/libretro/RetroArch/blob/65dc02da739f3a1cb9a87be21ff2362c6193b3a2/libretro-common/include/libretro.h#L7837-L7869 (source code)
47. Xbox Accessibility Guideline 110. https://learn.microsoft.com/en-us/xbox/accessibility/xbox-accessibility-guidelines/110 (official guideline; XAG 103/123 and the "3 quick pulses" example not opened)
48. Android haptics design principles. https://developer.android.com/develop/ui/views/haptics/haptics-principles (official docs)
49. Android haptics actuators. https://developer.android.com/develop/ui/views/haptics/actuators (official docs)
50. Nintendo Life, BotW will not feature HD Rumble (Jan 2017). https://www.nintendolife.com/news/2017/01/the_legend_of_zelda_breath_of_the_wild_will_not_feature_hd_rumble (press report of interview; says only that BotW skips HD Rumble, nothing about patterns)
51. The Ringer, haptic feedback (2021). https://www.theringer.com/2021/09/15/video-games/video-games-controllers-haptic-feedback-ps5-returnal (journalism)
52. Immersion, console rumble best practices (2010), via the Wayback Machine. https://web.archive.org/web/20121024191210/http://immersion.com/docs/Best-Practices_jun10v2.pdf (industry whitepaper)
53. Game Accessibility Guidelines, include toggle/slider for any haptics. https://gameaccessibilityguidelines.com/include-toggle-slider-for-any-haptics/ (industry guideline)
54. Apple HIG, Playing haptics. https://developer.apple.com/design/human-interface-guidelines/playing-haptics (official guideline; read through the HIG JSON endpoint)
55. Apple WWDC19 session 810, Designing Audio-Haptic Experiences. https://developer.apple.com/videos/play/wwdc2019/810/ (conference talk)
56. CEDEC 2026 (Sega, Sonic Racing CrossWorlds) session abstract, https://cedec.cesa.or.jp/2026/timetable/detail/s698356a5c49e4/ ; 4Gamer report of the CEDEC 2023 Square Enix talk, https://www.4gamer.net/games/999/G999905/20230829052/ (abstract and press report)
57. Willumsen & Jacevic, A Typology of Rumble, DiGRA 2019. https://dl.digra.org/index.php/dl/article/download/1069/1069/1066 (peer-reviewed conference)
58. Lofelt, Integrating realistic vibrotactile haptics (whitepaper, ca. 2020). https://assets.ctfassets.net/qku6b8nf1d79/3qKznbn7lytpEDKWsrdOEw/c85981b99fe61907af95f1ebe6ef4d26/lofelt-integrating-realistic-vibrotactile-haptics.pdf (industry whitepaper)
59. Amplitude JND summary (Hatzfeld & Werthschützky 2012; Sensors 2021 wrist). https://www.ncbi.nlm.nih.gov/pmc/articles/PMC9650933/ (not opened)

---

## Verification (adversarial pass, 2026-12-12)

**Checked against albw-native code (1ad40974):** every `rumble.c`, `rumble_hooks.c` and `rumble.h` line
reference in sections 1-6, the `tools/rumble_cal` README features cited in 6.6 (raw deadzone finder at
`/api/raw`, staircase 900 ms apart, HP-lag selector, Edited / Stock A/B, 20 cues, `rumble_consts.h`
extraction) and the self-test string "HP lag 100 ms: the late drop replays HIT_LIGHT at 0.40". The
0.75 collapse was re-traced through `rumble_hooks_observe()` → `rmh_hit()` → `rumble_play()` and holds
for Light-class actions. All motor-curve numbers in 3.5, 6.2 and 6.5 were recomputed (floor + (1 − floor)
· x^1.15) and match to ±0.1 point.

**Checked against pinned sources:** SDL 3.4.20 (tag resolves to `f00dc919`) for [1]-[10] including
`controller_list.h:332` (3537:103e = Xbox 360, "Gamesir Xbox Controller"), the Xbox One `/655` and 10/50 ms
busy time, PS5 firmware 0x0224 / `>>1`, Switch 30 ms write limit, both bands at 150 Hz (codes 0x74/0x3D
per [15]), and the max-pending rule; Linux v6.12 `xpad.c:1519-1520, 1554-1555`, `ff-memless.c`,
`hid-steam.c`; prior-art code [39]-[46] at their pinned commits (OoT damage rumble 120/20/10 vs 180/20/100,
libultraship 50/50 defaults, Zelda64Recomp ramp and 25% default, Eden curve and 15 ms filter, Dolphin,
Cemu, libretro). Opened and checked: [12][13][14][19][21][22][23][24][26][27][28][29][32][33][34][35][36]
[37][47][48][49][50][52][53][54][55][56][57][58] and the CEDEC 2023 report.

**Corrected:**
- [36] does not say dual-ERM controllers run below 200 Hz (it says ERMs may be unsuited to 15-150 Hz
  events); claim removed and the 3.3 "implication" downgraded to a hypothesis with a new section 7 item.
- [34]: the "1.16x" figure is not in the abstract; removed. The study's relevance (sub-cycle pulse
  trains) is now stated, and the inference "pulse count only works as countable knocks" dropped.
- Van Doren via [27] is a gap-*detection* result (100 ms gap detectable at ~8 dB SL), not a rule that
  knocks "must" have ≥100 ms gaps; reworded.
- Pulse-gap arithmetic contradicted itself (120 ms called "longer than coast tail + 100 ms"); 6.2, 6.3
  and 6.6 now treat 120 ms as a placeholder to be set from the measured coast time (likely 140-200 ms).
- [20]'s 10-60 / 200 ms range is a calibration step size, not a measured rise time; downgraded.
- [22] overdrive example restated exactly (30 ms overdrive, 20 ms rated, 20 ms brake).
- "Overdrive matters most for strong cues" and the force-doubles-dB claim marked derived, with
  [17]'s caveat that speed is not linear in voltage.
- [50] does not describe BotW rumble patterns; the Cemu row now marks the pattern point as derived.
- [11]/[5]: the SDL "binary flag" comment names no controllers; "clones are on/off" marked as inference.
- Mid-cue low-motor tier spread is 0.5 dB, not 1 dB; high-motor steps given as 1.6 / 2.6 dB instead of
  "about 2 dB"; chip-vs-light low-motor spread is 6 dB of mix but 4.4 dB after the curve.
- Lagged `DMG_MIDDLE` case (HIT_HEAVY at 0.75, late drop swallowed) and the merge's voice restart added.
- Keepalive: SDL dedups only identical values; sub-quantum drift still reaches the driver.
- Duration-JND and pink-noise points in [33] are secondhand (Cui & Mousas; Bochereau et al.); tags
  lowered. [37] (47.9%) and [21] raised to [H] after opening. Apple HIG [54] paraphrase narrowed;
  DiGRA [57] "most common use" softened to "recurring type"; Eden "linear" mode clarified; [13] no
  longer cited for motor mass.

**Left unverified:** [25] (18-41 dB near-threshold JND), [30] full abstract (25 Hz and high-intensity
claims), [31]'s underlying primary, [38] Stevens exponents, [59], the Precision Microdrives 306-109
datasheet numbers in 2.3, XAG 103/123 and the "3 quick pulses" example, [51], DS4Windows PR #2572, and
the Linux xpad top-22% saturation (inferred from `/512` vs GIP's 0-100 range, not measured). Whether the
game's action edge really leads the HP byte, and every hardware timing, remain open (section 7).

## Cross-family review (Codex gpt-6.2-sol, medium)

Codex reviewed this report at medium effort. All eight findings were checked against the code and the
sources and confirmed; the fixes are in place above.

1. Retargeting by `rumble_stop()` + `rumble_play()` would be swallowed by the category cooldown
   (`rumble.c:359-369,408-411`, `rumble_test.c:273-275`). 6.1-1 now says to retarget in place by handle.
2. Ducking only lowers the sustain and ambient buses to 0.3 × Sustain, and other transients mix at full
   level, so the gap in the double knock is not guaranteed quiet. 3.4 is corrected, and a quiet window
   now needs explicit mixer priority.
3. The kick writes 1.0 after master gain (`rumble.c:468-480`), so "kick at any target" would override
   Low. 6.1-4 and 6.5 now scale the kick by master.
4. Command dB were being read as JNDs and the stall floor as a perceptual threshold. Both are now labelled
   command ratios or hypotheses ([23] is 230 Hz on the arm).
5. A phone logger capped at 200 Hz aliases a 150 Hz motor. 6.6-2 now requires a verified sample rate.
6. Paired Joy-Cons split low to the left and high to the right (SDL 3.4.20 `SDL_hidapi_switch.c:1783-1790`).
   There is now a separate `lra_joycon_pair` profile, and the amplitude-sum idea is scoped to the Pro.
7. The Chip and the first Medium knock broke the ≥80 ms post-kick rule. Medium knocks are now 140 ms
   (total ~460-540 ms), and the Chip is a stated exception.
8. The OoT/MM freeze reaction holds only 10 frames [40a]. The "never under 1/3 s" claim is now about
   ordinary hits.
