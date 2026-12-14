/* Host test: non-finite voice parameters from game code must not poison the mix.
 *
 * User report (2026-12-10): loud popping / crackling, "almost like a buffer overrun", when Link
 * walks between rooms. ALBW_MIX_DIAG showed an ADPCM voice whose nn::snd::Voice::SetVolume
 * (func_003E176C) got volume = NaN from nw::snd; the NaN reached the main mix (and the out clamp
 * passed it on) and the aux bus, where to_i32(NaN) = lrintf(NaN) = INT_MIN went into the reverb
 * feedback and rang out at full scale for seconds.
 *
 * The mixer treats a non-finite volume / mix gain like 0 (that voice is silent), so the output
 * must equal a run where the bad voice has volume 0: finite, within [-1, 1], and no reverb tail.
 *
 * Build: see tools/run_host_tests.sh (suite native/audio): mixer.c + fx.c, no SDL. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../audio.h"

#define TEST_PI 3.14159265358979323846f   /* M_PI is not in every libm header (MSVC, mingw strict) */

#define N 2048
static int16_t g_sine[N];
/* the mixer registers its voices for save states (weak in mixer.c): a state restored from a run that
 * had a NaN volume writes the raw bytes back, bypassing the setters */
static uint8_t *g_voices;
static size_t g_voices_size;
void albw_ss_add_range(const char *name, void *p, size_t n) {
    if (!strcmp(name, "mixer voices")) { g_voices = p; g_voices_size = n; }
}
static int g_fail;

static void check(int ok, const char *what) {
    if (!ok) {
        fprintf(stderr, "FAIL: %s\n", what);
        g_fail = 1;
    }
}

static void voice_setup(int v, float volume, const float mix[12]) {
    aud_voice_reset(v);
    aud_voice_set_format(v, AUD_FMT_PCM16);
    aud_voice_set_rate(v, AUD_RATE);
    aud_voice_set_volume(v, volume);
    aud_voice_set_mix(v, mix);
    AudWaveBuf wb = {.data = g_sine, .length = N, .loop = true};
    aud_voice_append(v, &wb);
    aud_voice_set_state(v, AUD_STATE_PLAY);
}

/* frames x AUD_FRAME stereo samples: voice 0 a clean sine (dry + aux A), voice 1 the same sine
 * with the given volume / mix; aux A runs a reverb */
static void render(float *out, int frames, float bad_volume, const float bad_mix[12]) {
    static const float good_mix[12] = {0.7f, 0.7f, 0, 0, 0.3f, 0.3f, 0, 0, 0, 0, 0, 0};
    for (int v = 0; v < AUD_VOICES; v++) aud_voice_reset(v);
    AudFxConfig rv = {.type = AUD_FX_REVERB, .early_ms = 60, .fused_ms = 4000, .predelay_ms = 20,
                      .coloration = 0.6f, .rv_damping = 0.4f, .early_gain = 0.6f, .fused_gain = 0.8f,
                      .filter_size = {3040, 3680, 2080}};
    aud_set_aux_fx(0, 0, NULL);   /* fresh effect state for every run */
    aud_set_aux_fx(0, 0, &rv);
    aud_set_aux_return(0, 1.0f);
    voice_setup(0, 0.25f, good_mix);
    voice_setup(1, bad_volume, bad_mix);
    for (int f = 0; f < frames; f++) {
        if (f == frames / 4) aud_voice_set_state(1, AUD_STATE_STOP);   /* the bad sound ends */
        aud_mix_frame(out + (size_t)f * AUD_FRAME * 2);
    }
}

static int same(const float *a, const float *b, size_t n, size_t *bad_at) {
    for (size_t i = 0; i < n; i++)
        if (!(a[i] == b[i])) { *bad_at = i; return 0; }
    return 1;
}

static int finite_bounded(const float *a, size_t n, size_t *bad_at) {
    for (size_t i = 0; i < n; i++)
        if (!isfinite(a[i]) || a[i] > 1.0f || a[i] < -1.0f) { *bad_at = i; return 0; }
    return 1;
}

int main(void) {
    for (int i = 0; i < N; i++) g_sine[i] = (int16_t)lrintf(8000.0f * sinf(2.0f * TEST_PI * 8.0f * i / N));
    aud_init();
    const int frames = 400;   /* ~2 s */
    size_t n = (size_t)frames * AUD_FRAME * 2, at = 0;
    float *ref = calloc(n, sizeof *ref), *got = calloc(n, sizeof *got);
    static const float mix_ok[12] = {0.2f, 0.9f, 0, 0, 0.06f, 0.06f, 0, 0, 0, 0, 0, 0};
    float mix_nan[12];
    memcpy(mix_nan, mix_ok, sizeof mix_nan);
    mix_nan[4] = NAN;   /* aux A front left */
    float mix_inf[12];
    memcpy(mix_inf, mix_ok, sizeof mix_inf);
    mix_inf[0] = INFINITY;

    render(ref, frames, 0.0f, mix_ok);   /* the bad voice silent */
    check(finite_bounded(ref, n, &at), "reference run finite");

    render(got, frames, NAN, mix_ok);
    if (!finite_bounded(got, n, &at)) {
        fprintf(stderr, "  NaN volume: sample %zu (frame %zu) = %g\n", at, at / (AUD_FRAME * 2), got[at]);
        check(0, "NaN voice volume: output finite and within [-1, 1]");
    }
    if (!same(ref, got, n, &at)) {
        fprintf(stderr, "  NaN volume: sample %zu (frame %zu) %g, silent voice gives %g\n", at,
                at / (AUD_FRAME * 2), got[at], ref[at]);
        check(0, "NaN voice volume: same output as volume 0");
    }

    render(got, frames, INFINITY, mix_ok);
    if (!same(ref, got, n, &at)) {
        fprintf(stderr, "  inf volume: sample %zu %g, silent voice gives %g\n", at, got[at], ref[at]);
        check(0, "infinite voice volume: same output as volume 0");
    }

    /* a NaN / inf gain: that gain is 0; with volume 0.5 the voice's other gains still play, so
     * compare against the same mix with the bad entry 0 */
    float mix_zero[12];
    memcpy(mix_zero, mix_ok, sizeof mix_zero);
    mix_zero[4] = 0.0f;
    render(ref, frames, 0.5f, mix_zero);
    render(got, frames, 0.5f, mix_nan);
    if (!same(ref, got, n, &at)) {
        fprintf(stderr, "  NaN aux gain: sample %zu %g, gain 0 gives %g\n", at, got[at], ref[at]);
        check(0, "NaN mix gain: same output as gain 0");
    }
    memcpy(mix_zero, mix_ok, sizeof mix_zero);
    mix_zero[0] = 0.0f;
    render(ref, frames, 0.5f, mix_zero);
    render(got, frames, 0.5f, mix_inf);
    if (!same(ref, got, n, &at)) {
        fprintf(stderr, "  inf main gain: sample %zu %g, gain 0 gives %g\n", at, got[at], ref[at]);
        check(0, "infinite mix gain: same output as gain 0");
    }

    /* a NaN volume restored by a save state (raw voice bytes, no setter): find voice 1's volume by a
     * sentinel value and overwrite it */
    {
        const float sentinel = 0.123456f;
        render(ref, frames, 0.0f, mix_ok);
        for (int v = 0; v < AUD_VOICES; v++) aud_voice_reset(v);
        aud_set_aux_fx(0, 0, NULL);
        AudFxConfig rv = {.type = AUD_FX_REVERB, .early_ms = 60, .fused_ms = 4000, .predelay_ms = 20,
                          .coloration = 0.6f, .rv_damping = 0.4f, .early_gain = 0.6f, .fused_gain = 0.8f,
                          .filter_size = {3040, 3680, 2080}};
        aud_set_aux_fx(0, 0, &rv);
        static const float good_mix[12] = {0.7f, 0.7f, 0, 0, 0.3f, 0.3f, 0, 0, 0, 0, 0, 0};
        voice_setup(0, 0.25f, good_mix);
        voice_setup(1, sentinel, mix_ok);
        size_t vsz = g_voices_size / AUD_VOICES, hits = 0;
        check(g_voices != NULL && vsz > 0, "mixer registers its voices for save states");
        for (size_t o = 0; g_voices && o + sizeof(float) <= vsz; o += 4) {
            float x;
            memcpy(&x, g_voices + vsz + o, sizeof x);
            if (x == sentinel) { const float q = NAN; memcpy(g_voices + vsz + o, &q, sizeof q); hits++; }
        }
        check(hits == 1, "found voice 1's volume in the save-state range");
        for (int f = 0; f < frames; f++) {
            if (f == frames / 4) aud_voice_set_state(1, AUD_STATE_STOP);
            aud_mix_frame(got + (size_t)f * AUD_FRAME * 2);
        }
        if (!same(ref, got, n, &at)) {
            fprintf(stderr, "  restored NaN volume: sample %zu (frame %zu) %g, silent voice gives %g\n", at,
                    at / (AUD_FRAME * 2), got[at], ref[at]);
            check(0, "NaN volume from a save state: same output as volume 0 (dry mix and reverb)");
        }
    }

    /* a NaN aux return volume (nn::snd SetAuxReturnVolume): the bus returns nothing */
    render(ref, frames, 0.0f, mix_ok);
    aud_set_aux_return(0, 0.0f);
    for (int f = 0; f < frames; f++) aud_mix_frame(ref + (size_t)f * AUD_FRAME * 2);
    render(got, frames, 0.0f, mix_ok);
    aud_set_aux_return(0, NAN);
    for (int f = 0; f < frames; f++) aud_mix_frame(got + (size_t)f * AUD_FRAME * 2);
    if (!same(ref, got, n, &at)) {
        fprintf(stderr, "  NaN aux return: sample %zu %g, return 0 gives %g\n", at, got[at], ref[at]);
        check(0, "NaN aux return volume: same output as return 0");
    }
    aud_set_aux_return(0, 1.0f);

    /* review (PR #107): finite gains whose product overflows. Silent PCM, volume 2, aux send FLT_MAX:
     * vol * send = inf, 0 * inf = NaN on the aux bus. The output must stay finite, bounded and free
     * of the INT_MIN reverb tail, i.e. the same as the run with that send 0. */
    {
        static int16_t silence[N];
        float mix_big[12], mix_z[12];
        memcpy(mix_big, mix_ok, sizeof mix_big);
        mix_big[4] = 3.4e38f;
        memcpy(mix_z, mix_ok, sizeof mix_z);
        mix_z[4] = 0.0f;
        int16_t keep[N];
        memcpy(keep, g_sine, sizeof keep);
        memcpy(g_sine, silence, sizeof g_sine);
        render(ref, frames, 2.0f, mix_z);
        render(got, frames, 2.0f, mix_big);
        memcpy(g_sine, keep, sizeof g_sine);
        if (!same(ref, got, n, &at)) {
            fprintf(stderr, "  overflowing aux send: sample %zu %g, send 0 gives %g\n", at, got[at], ref[at]);
            check(0, "silent voice with an overflowing aux gain: same output as gain 0");
        }
    }

    /* review: an infinite master volume with nothing playing is silence, not NaN */
    {
        for (int v = 0; v < AUD_VOICES; v++) aud_voice_reset(v);
        aud_set_aux_fx(0, 0, NULL);
        aud_set_master_volume(INFINITY);
        aud_mix_frame(got);
        aud_set_master_volume(1.0f);
        int ok = 1;
        for (int i = 0; i < AUD_FRAME * 2; i++) ok &= got[i] == 0.0f;
        check(ok, "infinite master volume, no voices: silent output");
    }

    /* review: NaN effect parameters (the CPU-effect attach path copies the game's object fields
     * unchecked) act like 0, not as a reverb whose lines fill with NaN -> INT_MIN */
    {
        AudFxConfig good = {.type = AUD_FX_REVERB, .early_ms = 60, .fused_ms = 4000, .predelay_ms = 20,
                            .filter_size = {3040, 3680, 2080}};
        AudFxConfig bad = good;
        bad.coloration = bad.rv_damping = bad.early_gain = bad.fused_gain = NAN;
        static const float dry_aux[12] = {0.5f, 0.5f, 0, 0, 0.5f, 0.5f, 0, 0, 0, 0, 0, 0};
        float *runs[2] = {ref, got};
        const AudFxConfig *cfgs[2] = {&good, &bad};
        for (int r = 0; r < 2; r++) {
            for (int v = 0; v < AUD_VOICES; v++) aud_voice_reset(v);
            aud_set_aux_fx(0, 0, NULL);
            aud_set_aux_fx(0, 0, cfgs[r]);
            aud_set_aux_return(0, 1.0f);
            voice_setup(0, 0.25f, dry_aux);
            for (int f = 0; f < frames; f++) aud_mix_frame(runs[r] + (size_t)f * AUD_FRAME * 2);
        }
        if (!same(ref, got, n, &at)) {
            fprintf(stderr, "  NaN reverb parameters: sample %zu %g, parameters 0 give %g\n", at, got[at], ref[at]);
            check(0, "NaN effect parameters: same output as parameters 0");
        }
    }

    /* review: a NaN in the one-pole filter history (restored by a save state) must not leak into
     * the mix through a zero gain (0 * NaN = NaN). mono_y follows mono_a in the voice; find mono_a
     * as the one float that changes with the cut-off. */
    {
        static const float mix_z[12] = {0};
        render(ref, frames, 0.0f, mix_z);
        for (int v = 0; v < AUD_VOICES; v++) aud_voice_reset(v);
        aud_set_aux_fx(0, 0, NULL);
        voice_setup(1, 0.0f, mix_z);
        size_t vsz = g_voices_size / AUD_VOICES, hits = 0, off = 0;
        uint8_t *v1 = g_voices + vsz, *snap = malloc(vsz);
        aud_voice_set_mono_filter(1, true, 1000);
        memcpy(snap, v1, vsz);
        aud_voice_set_mono_filter(1, true, 3000);
        for (size_t o = 0; o + 2 * sizeof(float) <= vsz; o += 4)
            if (memcmp(snap + o, v1 + o, 4)) { off = o; hits++; }
        free(snap);
        check(hits == 1, "found the one-pole coefficient in the save-state range");
        if (hits == 1) {
            const float q = NAN;
            memcpy(v1 + off + sizeof(float), &q, sizeof q);   /* mono_y */
            int ok = 1;
            for (int f = 0; f < 8; f++) {
                aud_mix_frame(got);
                for (int i = 0; i < AUD_FRAME * 2; i++) ok &= got[i] == 0.0f;
            }
            check(ok, "NaN one-pole history behind a zero gain: silent output");
        }
    }

    free(ref);
    free(got);
    if (!g_fail) printf("mixer_nonfinite_test: ok\n");
    return g_fail;
}
