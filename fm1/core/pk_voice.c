/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the chip voices and the envelope, the desktop's (engine/src/synth/chip_voice.cpp,
 * engine/include/tracker/engine/synth/envelope.hpp, engine/src/synth/wave_tables.cpp) in single precision. */
#include "pocket.h"

#include "pk_math.h"

#if defined(_MSC_VER) && !defined(__clang__)
#define PK_INLINE __forceinline
#define PK_NOINLINE __declspec(noinline)
#else
#define PK_INLINE inline __attribute__((always_inline))
#define PK_NOINLINE __attribute__((noinline))
#endif

#ifndef PK_WAVES_READY              /* (the FM-1 has the tables made: fm1/app/tools/gen_waves.py) */
/* sin(2 pi k / n) for the table builder: by quadrant, a Taylor series on [0, pi/2]. */
static float pk_sin_turn(uint32_t k, uint32_t n)
{
    k %= n;
    const uint32_t q = (k * 4u) / n, r = k * 4u - q * n;           /* quadrant, and the place in it (of n) */
    const uint32_t within = (q & 1u) ? n - r : r;                  /* mirror quadrants 1 and 3 */
    const float x = (float)within / (float)n * (PK_PI * 0.5f);
    const float x2 = x * x;
    const float s = x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f * (1.0f - x2 / 72.0f *
                    (1.0f - x2 / 110.0f)))));
    return q >= 2u ? -s : s;
}

/* ---- the WAVE tables ---- */

/* Amplitude of harmonic h of a shape, as a sine term and a cosine term (the desktop's harmonic()). */
static void harmonic(int shape, int h, float *s, float *c)
{
    const float hd = (float)h;
    *s = 0.0f;
    *c = 0.0f;
    switch (shape) {
    case 0: *s = h == 1 ? 1.0f : 0.0f; break;                                            /* sine */
    case 1: *s = (h % 2 == 1) ? ((h / 2) % 2 == 0 ? 1.0f : -1.0f) / (hd * hd) : 0.0f; break; /* triangle */
    case 2: *s = 1.0f / hd; break;                                                       /* saw */
    case 3: *s = (h % 2 == 1) ? 1.0f / hd : 0.0f; break;                                 /* square */
    case 4: *c = pk_sin_turn((uint32_t)h, 8u) / hd; break;                               /* pulse 25 %: sin(pi h / 4) */
    case 5: *c = pk_sin_turn((uint32_t)h, 16u) / hd; break;                              /* pulse 12.5 %: sin(pi h / 8) */
    case 6: *s = h == 1 ? 1.0f : h == 2 ? 0.5f : h == 4 ? 0.3f : h == 8 ? 0.2f : 0.0f; break;  /* organ */
    default: *s = h == 1 ? 1.0f : h == 2 ? 0.2f : h == 3 ? 0.5f : h == 5 ? 0.35f : 0.0f; break; /* hollow */
    }
}

void pk_waves_build(int16_t *tables)
{
    enum { N = PK_WAVE_SIZE };
    static float sine[N], sum[N];
    for (uint32_t k = 0; k < N; k++)
        sine[k] = pk_sin_turn(k, N);
    for (int shape = 0; shape < PK_WAVE_SHAPES; shape++) {
        /* The richest level first, for the scale every level shares (so octaves do not jump in loudness). */
        int done = 0;
        for (int n = 0; n < N; n++)
            sum[n] = 0.0f;
        for (int h = 1; h <= (1 << (PK_WAVE_LEVELS - 1)); h++) {
            float s, c;
            harmonic(shape, h, &s, &c);
            if (s == 0.0f && c == 0.0f)
                continue;
            for (int n = 0; n < N; n++) {
                const int k = (h * n) & (N - 1);
                sum[n] += s * sine[k] + c * sine[(k + N / 4) & (N - 1)];
            }
        }
        float mean = 0.0f, peak = 1e-9f;
        for (int n = 0; n < N; n++)
            mean += sum[n];
        mean /= (float)N;
        for (int n = 0; n < N; n++) {
            const float a = sum[n] - mean;
            peak = (a > peak) ? a : (-a > peak) ? -a : peak;
        }
        /* Then every level, harmonics 1 .. 2^level, with that scale. */
        for (int n = 0; n < N; n++)
            sum[n] = 0.0f;
        for (int level = 0; level < PK_WAVE_LEVELS; level++) {
            const int top = 1 << level;
            for (int h = done + 1; h <= top; h++) {
                float s, c;
                harmonic(shape, h, &s, &c);
                if (s == 0.0f && c == 0.0f)
                    continue;
                for (int n = 0; n < N; n++) {
                    const int k = (h * n) & (N - 1);
                    sum[n] += s * sine[k] + c * sine[(k + N / 4) & (N - 1)];
                }
            }
            done = top;
            int16_t *out = tables + ((uint32_t)shape * PK_WAVE_LEVELS + (uint32_t)level) * N;
            for (int n = 0; n < N; n++) {
                /* 1.0 is 16384: the bands below the richest overshoot it (Gibbs), up to ~1.1, and must not clip */
                float v = (sum[n] - mean) / peak * PK_WAVE_ONE;
                v = v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v;
                out[n] = (int16_t)pk_roundf(v);
            }
        }
    }
}
#endif

/* ---- the envelope ---- */
enum { ENV_ATTACK, ENV_DECAY, ENV_SUSTAIN, ENV_RELEASE, ENV_DONE, ENV_RISE };
#define DECLICK_SECONDS 0.005f

static float env_seconds(uint8_t v)
{
    const float x = (float)v / 255.0f;
    return x * x * 10.0f;
}

static float maxf(float a, float b) { return a > b ? a : b; }

static void env_adsr(PkEnvelope *e, uint8_t attack, uint8_t decay, uint8_t sustain, uint8_t release, uint8_t repeat,
                     uint32_t rate)
{
    const float r = (float)rate;
    e->sustain = sustain == 0xFF ? 1.0f : (float)sustain / 255.0f;
    e->attack_step = attack == 0 ? 0.0f : 1.0f / maxf(1.0f, env_seconds(attack) * r);
    const float decay_s = decay != 0 ? env_seconds(decay) : attack != 0 ? DECLICK_SECONDS : 0.0f;
    e->decay_step = decay_s <= 0.0f || e->sustain >= 1.0f ? 0.0f : (1.0f - e->sustain) / maxf(1.0f, decay_s * r);
    e->release_frames = release == 0 ? 0.0f : maxf(1.0f, env_seconds(release) * r);
    e->release_step = 0.0f;
    e->repeat = (uint8_t)(repeat && e->decay_step > 0.0f);
    e->repeat_step = !e->repeat ? 0.0f : e->attack_step > 0.0f ? e->attack_step : 1.0f / maxf(1.0f, DECLICK_SECONDS * r);
    e->stage = attack != 0 ? ENV_ATTACK : e->decay_step > 0.0f ? ENV_DECAY : ENV_SUSTAIN;
    e->level = attack == 0 ? 1.0f : 0.0f;
    if (e->stage == ENV_SUSTAIN)
        e->level = e->sustain;
}

static void env_start(PkEnvelope *e, const PkInstrument *in, uint32_t rate)
{
    env_adsr(e, in->attack, in->decay, in->sustain, in->release, in->repeat, rate);
}

static void env_release(PkEnvelope *e)
{
    if (e->stage == ENV_DONE || e->stage == ENV_RELEASE)
        return;
    e->stage = ENV_RELEASE;
    if (e->release_frames > 0.0f) {
        if (e->level <= 0.0f) {
            e->level = 0.0f;
            e->stage = ENV_DONE;
            return;
        }
        e->release_step = e->level / e->release_frames;
    }
}

static float env_next(PkEnvelope *e)
{
    const float out = e->level;
    switch (e->stage) {
    case ENV_ATTACK:
        e->level += e->attack_step;
        if (e->level >= 1.0f) {
            e->level = 1.0f;
            e->stage = e->decay_step > 0.0f ? ENV_DECAY : ENV_SUSTAIN;
            if (e->stage == ENV_SUSTAIN)
                e->level = e->sustain;
        }
        break;
    case ENV_DECAY:
        e->level -= e->decay_step;
        if (e->level <= e->sustain) {
            e->level = e->sustain;
            e->stage = e->repeat ? ENV_RISE : ENV_SUSTAIN;
        }
        break;
    case ENV_RISE:
        e->level += e->repeat_step;
        if (e->level >= 1.0f) {
            e->level = 1.0f;
            e->stage = ENV_DECAY;
        }
        break;
    case ENV_RELEASE:
        if (e->release_step > 0.0f) {
            e->level -= e->release_step;
            if (e->level <= 0.0f) {
                e->level = 0.0f;
                e->stage = ENV_DONE;
            }
        }
        break;
    default: break;
    }
    return out;
}

/* ---- the chip voice ---- */
#define LEVEL 0.5f          /* the oscillator's peak, before gain (the desktop's kLevel) */

/* PolyBLEP residual for a rising step of height 2 at phase 0. */
static float poly_blep(float t, float dt)
{
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

static void step_lfsr(PkVoice *v)
{
    const uint16_t bit = (uint16_t)((v->lfsr ^ (v->lfsr >> 1)) & 1u);
    v->lfsr = (uint16_t)((v->lfsr >> 1) | (bit << 14));
    if (v->shape == PK_NOISE_SHORT)
        v->lfsr = (uint16_t)((v->lfsr & ~(1u << 6)) | (bit << 6));
    v->noise_next = (v->lfsr & 1u) ? -1.0f : 1.0f;
}

static float clamp_inc(float inc) { return inc < 1.0e-6f ? 1.0e-6f : inc > 0.49f ? 0.49f : inc; }

uint8_t pk_shark_saws(const PkInstrument *in)
{
    const uint8_t n = in->engine[PK_SH_SAWS];
    return n <= PK_SH_MAX && (n & 1u) ? n : 7;
}

static float unit(float x) { return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; }

/* SHARK's steps: the middle saw on the note, the others evenly spaced up to DETUNE each way (a ratio apart) */
static void shark_tune(PkVoice *v)
{
    const int mid = v->saws / 2;
    const float d = unit(v->sh_detune + v->mod_eng1);
    const float q = mid ? pk_exp2f(d * d / (12.0f * (float)mid)) : 1.0f, iq = 1.0f / q;
    float up = v->inc, down = v->inc;
    v->sh_dph[mid] = v->dph;
    for (int k = 1; k <= mid; k++) {
        up *= q;
        down *= iq;
        v->sh_dph[mid + k] = (uint32_t)(int32_t)((up < 0.48f ? up : 0.48f) * 4294967296.0f);
        v->sh_dph[mid - k] = (uint32_t)(int32_t)(down * 4294967296.0f);
    }
}

/* their levels in each channel: the side ones at MIX's, panned out by SPREAD */
static void shark_levels(PkVoice *v)
{
    const int mid = v->saws / 2;
    const float norm = 1.4f / (1.0f + (float)mid * v->sh_mix), width = unit(v->sh_spread + v->mod_eng2);
    for (int k = 0; k < v->saws; k++) {
        const float at = mid ? (float)(k - mid) / (float)mid : 0.0f, g = norm * (k == mid ? 1.0f : v->sh_mix);
        v->sh_l[k] = g * (0.5f - 0.5f * at * width);
        v->sh_r[k] = g * (0.5f + 0.5f * at * width);
    }
}

static const float TIDAL_RATIO[PK_TD_RATIOS] = {0.25f, 0.5f, 1.0f, 1.41f, 1.5f, 2.0f, 3.0f, 3.5f,
                                                4.0f,  5.0f, 6.0f, 7.0f,  8.0f, 9.0f, 11.0f, 14.0f};

float pk_tidal_ratio(const PkInstrument *in) { return TIDAL_RATIO[in->engine[PK_TD_RATIO] & (PK_TD_RATIOS - 1)]; }

/* TIDAL's modulator's step, its feedback and its index. The sidebands lie a modulator's frequency apart above the note;
 * `room` of them fit below half the rate, and both are held to what keeps the ones past it some 40 dB down (measured) */
static void tidal_tune(PkVoice *v)
{
    const float m0 = v->inc * v->td_ratio * (v->mod_eng2 != 0.0f ? pk_exp2f(v->mod_eng2) : 1.0f);
    const float m = m0 < 0.45f ? m0 : 0.45f, t = unit(v->td_index + v->mod_eng1);
    const float room = (0.5f - v->inc) / m, most = room / (room + 14.0f), fb = v->td_fb < most ? v->td_fb : most;
    const float top = 0.72f * room / (1.0f + 1.5f * fb) - 1.4f, rad = 8.0f * t * t;
    v->td_fb_now = fb * (0.5f / (2.0f * PK_PI));           /* (of the last two values' sum, in turns) */
    v->dph2 = (uint32_t)(int32_t)(m * 4294967296.0f);
    v->td_to = (top <= 0.0f ? 0.0f : rad < top ? rad : top) * (1.0f / (2.0f * PK_PI));
}

/* GROVE's tones' turn a frame, at this pitch; those past the top of hearing are out until it is lower */
static void grove_tune(PkVoice *v)
{
    if (v->gv_hit >= PK_GV_BOW)
        return;                                            /* (a body's resonances stay where they are) */
    for (int k = 0; k < PK_GROVE_TONES; k++) {
        const float f = v->inc * v->gv_ratio[k];
        if (f < 0.42f) {
            v->gv_turn[k] = 2.0f * pk_sin_quarter(PK_PI * f);
            v->gv_high &= (uint8_t)~(1u << k);
        } else {
            v->gv_high |= (uint8_t)(1u << k);
        }
    }
}

static const int16_t *ceph_tables;
void pk_ceph_tables(const int16_t *tables) { ceph_tables = tables; }

/* CEPH's position and bend now, and the brightest of a frame's that stays clean: a warp reads parts of the frame faster than
 * the note, by up to `steep`, which is held to what high notes have room for */
static void ceph_tune(PkVoice *v)
{
    static const uint16_t at[PK_CP_BANDS] = {0, 512, 768, 896, 1024, 1088, 1152};
    static const uint8_t bits[PK_CP_BANDS] = {9, 8, 7, 7, 6, 6, 6};
    const float a = unit(v->cp_amount + v->mod_eng2), most = 0.1f / v->inc;
    float steep = 1.0f + a * (v->cp_warp == PK_CW_BEND ? 1.0f : v->cp_warp == PK_CW_RIP ? 2.0f : v->cp_warp == PK_CW_SQUEEZE ? 5.0f : 7.0f);
    steep = steep < most ? steep : most > 1.0f ? most : 1.0f;
    v->cp_bend_to = steep;
    v->cp_pos_to = unit(v->cp_position + v->mod_eng1) * (float)(PK_CP_FRAMES - 1);
    const float room = steep < 2.0f ? 0.7f - 0.25f * steep : 0.2f;   /* (a warp's own overtones need some) */
    int band = 0;
    while (band < PK_CP_BANDS - 1 && (float)(128 >> band) * v->inc * steep >= room)
        band++;
    v->cp_at = at[band];
    v->cp_bits = bits[band];
}

static void update_increment(PkVoice *v)
{
    const float semis = v->note + v->pitch + v->sweep + v->lfo_pitch;
    float inc = 440.0f * pk_exp2f((semis - 57.0f - 0.5f * v->detune) / 12.0f) / (float)v->rate;
    inc = clamp_inc(inc);
    v->inc = inc;
    v->dph = (uint32_t)(int32_t)(inc * 4294967296.0f);   /* < 2^31: inc < 0.5 */
    if (v->type == PK_SHARK) {
        shark_tune(v);
        return;
    }
    if (v->type == PK_TIDAL) {
        tidal_tune(v);
        return;
    }
    if (v->type == PK_GROVE) {
        grove_tune(v);
        return;
    }
    if (v->type == PK_CEPH) {
        ceph_tune(v);
        return;
    }
    if (v->type == PK_DRUMS) {
        v->dr_pitch = pk_exp2f((semis - 60.0f + v->dr_tune) / 12.0f);
        return;
    }
    float top = inc;
    if (v->detune != 0.0f) {
        v->inc2 = clamp_inc(inc * pk_exp2f(v->detune / 12.0f));
        v->dph2 = (uint32_t)(int32_t)(v->inc2 * 4294967296.0f);
        top = v->inc2;
    }
    if (v->type == PK_WAVE && v->tables) {
        int level = PK_WAVE_LEVELS - 1;
        while (level > 0 && (float)(1 << level) * top >= 0.45f)
            level--;
        v->table = v->tables + ((uint32_t)v->shape * PK_WAVE_LEVELS + (uint32_t)level) * PK_WAVE_SIZE;
    } else if (v->type == PK_NOISE) {
        const float n8 = inc * 8.0f;
        v->noise_inc = n8 < 0.5f ? n8 : 0.5f;
        v->lowpass_coef = 1.0f - pk_expf(-2.0f * PK_PI * (n8 < 0.45f ? n8 : 0.45f));
    }
}

static uint32_t xorshift(uint32_t x)
{
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}

/* The desktop's sync note values, in beats, slowest to fastest (rack/effect_info.hpp kTremoloBeats). */
static const float LFO_BEATS[12] = {4.0f, 2.0f, 1.5f, 1.0f, 0.75f, 2.0f / 3.0f, 0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f,
                                    0.125f, 0.0625f};

static uint32_t lfo_step(uint8_t rate, uint8_t sync, uint32_t frames, float beat_frames);

/* -1..1 at an LFO's phase (the desktop's lfoValue) */
static float lfo_shape_at(uint8_t shape, uint32_t ph, float held)
{
    const float p = (float)(ph >> 8) * (1.0f / 16777216.0f);
    switch (shape) {
    case 1: return p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;    /* triangle */
    case 2: return p < 0.5f ? 1.0f : -1.0f;                         /* square */
    case 3: return 1.0f - 2.0f * p;                                 /* saw, falling */
    case 4: return held;                                            /* random, held a cycle */
    default: return pk_sin_turnf(p);
    }
}

/* an LFO's step a frame, free (0.05-30 Hz) or synced to a note value */
static uint32_t lfo_step(uint8_t rate, uint8_t sync, uint32_t frames, float beat_frames)
{
    float hz = 0.05f * pk_exp2f(9.2288187f * (float)rate / 255.0f);   /* 0.05 .. 30 Hz */
    if (sync) {
        const int i = ((int)rate * 11 * 2 + 255) / 510;                 /* the nearest of 12 */
        hz = (float)frames / (LFO_BEATS[i] * (beat_frames > 1.0f ? beat_frames : 1.0f));
    }
    return (uint32_t)(int32_t)(hz / (float)frames * 4294967296.0f);   /* < 2^31: an LFO is far under rate / 2 */
}

static uint32_t next_rng(uint32_t x)
{
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}

const char *pk_engine_name(uint8_t engine)
{
    static const char *const names[PK_ENGINES] = {"NONE", "WAVES", "SHARK", "TIDAL", "BREAK", "GROVE", "CEPH", "WINDS", "DRUMS", "MIDI OUT"};
    return names[engine < PK_ENGINES ? engine : 0];
}

uint8_t pk_engine_type(uint8_t engine)
{
    static const uint8_t types[PK_ENGINES] = {PK_NONE, PK_PULSE, PK_SHARK, PK_TIDAL, PK_BREAK, PK_GROVE, PK_CEPH, PK_WINDS, PK_DRUMS, PK_MIDI};
    return types[engine < PK_ENGINES ? engine : 0];
}

const char *pk_engine_dest_name(uint8_t type, int which)
{
    if (type == PK_SHARK)
        return which ? "SPREAD" : "DETUNE";
    if (type == PK_TIDAL)
        return which ? "RATIO" : "INDEX";
    if (type == PK_BREAK)
        return which ? "SHAPE" : "AMOUNT";
    if (type == PK_GROVE)
        return which ? "DAMP" : "HARD";
    if (type == PK_CEPH)
        return which ? "WARP" : "POSITION";
    if (type == PK_WINDS)
        return which ? "MUTE" : "TONE";
    if (type == PK_DRUMS)
        return which ? "TONE" : "DECAY";
    if (pk_engine_of(type) != PK_ENG_WAVES)
        return 0;
    if (which == 0)
        return type == PK_PULSE ? "DUTY" : 0;          /* (a pulse's: the other kinds have no duty) */
    return "FOLD";
}

/* The voice filter, pitch envelope and pan (INS's EDIT page), and the matrix with its sources (DTL and its EDIT
 * page). Called at the start. */
#define LOG2_1000 9.9657843f
static void shaper_start(PkVoice *v, const PkInstrument *in, uint8_t note, float beat_frames)
{
    v->flt_mode = (uint8_t)(in->flt_mode <= PK_FILTER_BAND ? in->flt_mode : PK_FILTER_OFF);
    v->flt_oct = (float)in->flt_cutoff / 255.0f * LOG2_1000 + (float)in->flt_key / 255.0f * ((float)note - 60.0f) / 12.0f;
    v->flt_reso = (float)in->flt_reso / 255.0f;
    v->flt_k = 2.0f - 1.9f * v->flt_reso;
    const int pa = in->pitch_amt < -48 ? -48 : in->pitch_amt > 48 ? 48 : in->pitch_amt;
    v->penv = (float)pa;
    const float x = (float)in->pitch_time / 255.0f, tau = 0.005f + x * x * 2.0f;   /* 5 ms .. 2 s */
    v->penv_mul = pk_expf(-1.0f / (tau * (float)v->rate));
    v->pan_base = (float)(in->pan < -127 ? -127 : in->pan) / 127.0f;
    /* the matrix: a destination this voice has not (the filter off, the engine's own) is no route */
    v->mx_used = 0;
    for (int d = 0; d < PK_MX_DESTS; d++) {
        const int live = (d != PK_DST_CUTOFF && d != PK_DST_RESO) || v->flt_mode != PK_FILTER_OFF;
        const int own = d < PK_DST_ENG1 || pk_engine_dest_name(in->type, d - PK_DST_ENG1);
        for (int k = 0; k < PK_MX_SOURCES; k++) {
            const int a = in->matrix[k][d] < -127 ? -127 : in->matrix[k][d];
            v->mx[k][d] = live && own ? (float)a / 127.0f : 0.0f;
            if (v->mx[k][d] != 0.0f)
                v->mx_used |= (uint8_t)(1u << k);
        }
    }
    v->mx_on = v->mx_used != 0;
    v->lfo_shape = (uint8_t)(in->lfo_shape < PK_LFO_SHAPES ? in->lfo_shape : 0);
    v->lfo_dph = lfo_step(in->lfo_rate, in->lfo_sync, v->rate, beat_frames);
    v->lfo_rng = 0x2545F491u;
    v->lfo2_shape = (uint8_t)(in->lfo2_shape < PK_LFO_SHAPES ? in->lfo2_shape : 0);
    v->lfo2_dph = lfo_step(in->lfo2_rate, in->lfo2_sync, v->rate, beat_frames);
    v->lfo2_rng = 0x9E3779B9u;
    env_adsr(&v->env2, in->env2_a, in->env2_d, in->env2_s, in->env2_r, 0, v->rate / 16u);   /* (run every 16 frames) */
    const float key = ((float)note - 60.0f) / 60.0f;
    v->key = key < -1.0f ? -1.0f : key > 1.0f ? 1.0f : key;
    v->rand_state = next_rng(v->rand_state ? v->rand_state : 0x6C8E9CF5u);
    v->rand = (float)(v->rand_state >> 8) / 8388608.0f - 1.0f;
    v->mod_vol = v->mod_vol_to = 1.0f;
    /* the first sample's pitch, as the desktop's (pitchNow_ = the envelope's start) */
    v->lfo_pitch = v->penv;
    update_increment(v);
}

static void start_dc(PkVoice *v);
static uint32_t turns(float x);

/* Fixed, uneven starting phases (the desktop's), so the saws never start in step and a note sounds the same each time */
static const float SHARK_PHASE[PK_SH_MAX] = {0.0f, 0.19f, 0.43f, 0.67f, 0.83f, 0.11f, 0.31f, 0.55f, 0.93f};

/* an envelope's step a frame: 20 ms .. 4 s to a third (TIDAL's index, BREAK's amount); 00 it stays */
static float decay_step(uint8_t decay, uint32_t rate)
{
    const float d = (float)decay / 255.0f;
    return decay ? pk_expf(-1.0f / ((0.02f + 4.0f * d * d) * (float)rate)) : 1.0f;
}

static void break_start(PkVoice *v, const PkInstrument *in)
{
    v->bk_shape = (uint8_t)(in->engine[PK_BK_SHAPE] < PK_BR_SHAPES ? in->engine[PK_BK_SHAPE] : 0);
    v->bk_amount = (float)in->engine[PK_BK_AMOUNT] / 255.0f;
    v->bk_floor = (float)in->engine[PK_BK_FLOOR] / 255.0f;
    v->td_env = 1.0f;
    v->td_env_mul = decay_step(in->engine[PK_BK_DECAY], v->rate);
    v->bk_at = 0u - 32u;                                   /* (its first cycle works itself out) */
}

/* GROVE's materials: their tones' pitches to the lowest, and how much sooner the higher ones die */
static const float GROVE_TONES[4][PK_GROVE_TONES] = {
    {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f},                     /* a string */
    {1.0f, 2.756f, 5.404f, 8.933f, 13.34f, 18.64f, 24.81f, 31.87f},       /* a free bar */
    {1.0f, 1.2f, 1.5f, 2.0f, 2.5f, 2.67f, 3.0f, 4.0f},                    /* a bell */
    {1.0f, 1.594f, 2.136f, 2.296f, 2.653f, 2.918f, 3.156f, 3.501f}};      /* a drum's skin */
static const float GROVE_LOSS[4] = {0.25f, 0.45f, 0.15f, 0.8f};

enum { HELD_TONES = 4 };                                   /* a held one's body (WINDS') */
static void grove_start(PkVoice *v, const PkInstrument *in)
{
    const float m = (float)in->engine[PK_GB_MATERIAL] * (3.0f / 255.0f), place = 0.05f + 0.45f * (float)in->engine[PK_GB_PLACE] / 255.0f;
    const int a = m < 2.999f ? (int)m : 2;
    const float t = m - (float)a;
    for (int k = 0; k < PK_GROVE_TONES; k++) {
        const float lo = GROVE_TONES[a][k], hi = GROVE_TONES[a + 1][k];
        v->gv_ratio[k] = lo * pk_exp2f(t * pk_log2f(hi / lo));
        const float s = pk_sin_turnf(0.5f * place * (float)(k + 1));       /* how much a tone moves where it is struck */
        v->gv_part[k] = s < 0.0f ? -s : s;
    }
    v->gv_ratio[0] = 1.0f;
    v->gv_loss = GROVE_LOSS[a] + t * (GROVE_LOSS[a + 1] - GROVE_LOSS[a]);
    v->gv_hit = in->type == PK_WINDS ? pk_winds_hit(in) : (uint8_t)(in->engine[PK_GB_HIT] < PK_GV_HITS ? in->engine[PK_GB_HIT] : 0);
    v->gv_hard = (float)in->engine[PK_GB_HARD] / 255.0f;
    v->gv_damp = (float)in->engine[PK_GB_DAMP] / 255.0f;
    v->gv_live = 0xFF;
    v->gv_fresh = 1;
    if (v->gv_hit < PK_GV_BOW)
        return;
    /* held: the body's resonances instead, Hz and how strong, for a small one: a violin's, a sax's, a flute's */
    static const float hz[3][HELD_TONES] = {{290.0f, 520.0f, 1100.0f, 2700.0f},
                                            {600.0f, 1200.0f, 2100.0f, 3400.0f},
                                            {700.0f, 1500.0f, 3000.0f, 5000.0f}};
    static const float gain[3][HELD_TONES] = {{0.4f, 0.7f, 0.8f, 2.8f},
                                              {0.6f, 1.2f, 1.0f, 0.8f},
                                              {0.15f, 0.12f, 0.1f, 0.05f}};
    const int body = v->gv_hit - PK_GV_BOW;
    const float size = pk_exp2f(1.9f * (0.125f - (float)in->engine[PK_GB_MATERIAL] / 255.0f));
    for (int k = 0; k < HELD_TONES; k++) {
        const float f = hz[body][k] * size / (float)v->rate;
        v->gv_turn[k] = 2.0f * pk_sin_quarter(PK_PI * f);
        v->gv_keep[k] = pk_expf(-2.0f * PK_PI * 0.22f * f);
        v->gv_in[k] = gain[body][k] * (1.0f - v->gv_keep[k]);
    }
    v->gv_fresh = 0;
    v->gv_set1 = -9.0f;                                    /* (its brightness: worked out at the first block) */
    v->td_env = 1.0f;                                      /* the start's scratch or chiff: gone in a tenth of a second */
    v->td_env_mul = pk_expf(-16.0f / (0.04f * (float)v->rate));
    const float spot = (float)in->engine[PK_GB_PLACE] / 255.0f, level = v->gv_hit == PK_GV_BOW ? 0.7f : v->gv_hit == PK_GV_REED ? 0.55f : 1.0f;
    v->gv_breath = v->gv_hit == PK_GV_AIR ? 0.03f + 0.25f * spot : level * (v->gv_hit == PK_GV_REED ? 0.01f + 0.12f * spot
                                                                                                     : 0.02f + 0.05f * v->gv_hard);
    /* a bow's saw, less itself from where it is bowed (it lacks the tones still there); a reed's, open part of the cycle */
    v->saws = 2;
    v->sh_l[0] = level;
    v->sh_l[1] = v->gv_hit == PK_GV_BOW ? -0.4f * level : -level;
    v->sh_ph[1] = turns(v->gv_hit == PK_GV_BOW ? 0.04f + 0.3f * spot : 0.5f - 0.32f * v->gv_hard);
}

static void drum_start(PkVoice *v, const PkInstrument *in, uint8_t note)
{
    static const signed char toms[12] = {0, 0, 0, 0, 0, -5, 0, 0, 0, 5, 0, 0};
    const int keyed = in->engine[PK_DM_DRUM] == 0 || in->engine[PK_DM_DRUM] > PK_DRUM_SOUNDS;
    v->dr_drum = (uint8_t)pk_drum_of(in, note);
    v->dr_kit = (uint8_t)(in->engine[PK_DM_KIT] < PK_DRUM_KITS ? in->engine[PK_DM_KIT] : 0);
    v->note = v->fine + (keyed ? 60.0f + (v->dr_drum == PK_DR_TOM ? (float)toms[note % 12u] : 0.0f) : (float)note);
    v->dr_tune = ((float)in->engine[PK_DM_TUNE] - 128.0f) * (12.0f / 127.0f);
    for (int k = 0; k < 3; k++)
        v->dr_key[k] = in->engine[PK_DM_DECAY + k];
    v->dr_fresh = v->dr_live = 1;
}

static void ceph_start(PkVoice *v, const PkInstrument *in)
{
    const uint32_t t = in->engine[PK_CP_TABLE] & (PK_CP_TABLES - 1u);
    v->cp_table = ceph_tables ? ceph_tables + t * PK_CP_FRAMES * PK_CP_FRAME : 0;
    v->cp_position = (float)in->engine[PK_CP_POSITION] / 255.0f;
    v->cp_amount = (float)in->engine[PK_CP_AMOUNT] / 255.0f;
    v->cp_warp = (uint8_t)(in->engine[PK_CP_WARP] < PK_CW_WARPS ? in->engine[PK_CP_WARP] : 0);
    v->cp_fresh = 1;
}

static void tidal_start(PkVoice *v, const PkInstrument *in)
{
    v->td_ratio = pk_tidal_ratio(in) * pk_exp2f((float)(int8_t)in->engine[PK_TD_FINE] / (127.0f * 12.0f));
    v->td_index = (float)in->engine[PK_TD_INDEX] / 255.0f;
    v->td_fb = (float)in->engine[PK_TD_FEEDBACK] / 255.0f;   /* radians: 1 is a saw, more is noise */
    v->td_env = 1.0f;
    v->td_env_mul = decay_step(in->engine[PK_TD_DECAY], v->rate);
    v->td_now = -1.0f;                                     /* (from the note's first frame: no glide to it) */
}

static void shark_start(PkVoice *v, const PkInstrument *in)
{
    v->saws = pk_shark_saws(in);
    v->sh_detune = (float)in->engine[PK_SH_DETUNE] / 255.0f;
    v->sh_mix = (float)in->engine[PK_SH_MIX] / 255.0f;
    v->sh_spread = (float)in->engine[PK_SH_SPREAD] / 255.0f;
    v->stereo = in->engine[PK_SH_SPREAD] != 0;
    for (int k = 0; k < PK_MX_SOURCES; k++)
        v->stereo |= (uint8_t)(in->matrix[k][PK_DST_ENG2] != 0);
    v->stereo = v->stereo && v->saws > 1;
    for (int k = 0; k < v->saws; k++)
        v->sh_ph[k] = (uint32_t)(SHARK_PHASE[k] * 16777216.0f) << 8;
    shark_levels(v);
}

void pk_voice_start(PkVoice *v, const PkInstrument *in, uint8_t note, float gain, uint32_t rate,
                    const int16_t *tables, float beat_frames)
{
    const uint32_t rand_state = v->rand_state;            /* RAND: a new value each note, the same each play */
    pk_zero(v, sizeof *v);
    v->rand_state = rand_state;
    if (!in || in->type == PK_NONE || in->type == PK_MIDI || in->type >= PK_TYPES)
        return;
    v->type = in->type == PK_WINDS ? PK_GROVE : in->type;   /* (WINDS is played as a GROVE: pk_winds_hit; its settings lie the same) */
    v->rate = rate ? rate : 44100u;
    v->tables = tables;
    v->fine = (float)in->fine / 128.0f;
    v->note = (float)note + v->fine;
    v->sweep_per_frame = (float)in->sweep / 4.0f / (float)v->rate;   /* every kind of WAVES */
    if (in->type == PK_SHARK) {
        shark_start(v, in);
    } else if (in->type == PK_TIDAL) {
        tidal_start(v, in);
    } else if (in->type == PK_BREAK) {
        break_start(v, in);
    } else if (v->type == PK_GROVE) {
        grove_start(v, in);
    } else if (in->type == PK_CEPH) {
        ceph_start(v, in);
    } else if (in->type == PK_DRUMS) {
        drum_start(v, in, note);
    } else {
        v->sub = (float)in->engine[PK_WV_SUB] / 255.0f;
        const float det = (float)in->engine[PK_WV_DETUNE] / 255.0f;
        v->detune = in->type == PK_NOISE ? 0.0f : det * det;          /* up to a semitone, fine at the bottom */
        v->fold = (float)in->engine[PK_WV_FOLD] / 255.0f;
        v->folds = in->engine[PK_WV_FOLD] != 0;
        for (int k = 0; k < PK_MX_SOURCES; k++)
            v->folds |= (uint8_t)(in->matrix[k][PK_DST_ENG2] != 0);
        v->wv_on = (uint8_t)(v->detune != 0.0f || in->engine[PK_WV_SUB] || v->folds);
    }
    v->duty = (float)(in->shape < 1 ? 1 : in->shape) / 256.0f;
    v->shape = in->type == PK_WAVE ? (uint8_t)(in->shape < PK_WAVE_SHAPES ? in->shape : PK_WAVE_SHAPES - 1)
               : in->type == PK_NOISE ? (uint8_t)(in->shape < PK_NOISE_MODES ? in->shape : PK_NOISE_MODES - 1)
               : in->shape;
    v->lfsr = 0x7FFF;
    v->white = 0x12345678u;
    v->crackle_decay = pk_expf(-1.0f / (0.0005f * (float)v->rate));
    v->noise_prev = v->noise_cur = 1.0f;
    step_lfsr(v);
    v->noise_cur = v->noise_next;
    v->noise_prev = v->noise_cur;
    step_lfsr(v);
    update_increment(v);
    env_start(&v->env, in, v->rate);
    v->gain = gain;
    v->gain_target = gain;
    v->fade = 1.0f;
    v->active = 1;
    /* CRUSH c (1-F) keeps 2^(16 - c) levels, F two (the sign): crush_levels holds c itself (see render) */
    v->crush_levels = (uint8_t)(in->crush > 15 ? 15 : in->crush);
    v->duty_base = v->duty;
    shaper_start(v, in, note, beat_frames);
    start_dc(v);
}

void pk_voice_restart(PkVoice *v, const PkInstrument *in, uint8_t note, float gain, uint32_t rate,
                      const int16_t *tables, float beat_frames)
{
    const float l = v->pop[0] + (v->active ? v->last[0] : 0.0f), r = v->pop[1] + (v->active ? v->last[1] : 0.0f);
    pk_voice_start(v, in, note, gain, rate, tables, beat_frames);
    v->pop[0] = l;
    v->pop[1] = r;
}

int pk_voice_silent(const PkVoice *v)
{
    return !v->active || (v->env.stage == ENV_SUSTAIN && v->env.level <= 0.0f) ||
           (v->type == PK_GROVE && !v->gv_fresh && !v->gv_live) || (v->type == PK_DRUMS && !v->dr_live);
}

/* ... and its filter has rung out too: the voice can stop. (A crush to two levels is never 0, GROVE's neither.) */
static int voice_over(const PkVoice *v)
{
    const float *const a = v->flt_ic[0], *const b = v->flt_ic[1];
    return pk_voice_silent(v) && !(v->type == PK_GROVE && v->crush_levels == 15) &&
           a[0] * a[0] + a[1] * a[1] + b[0] * b[0] + b[1] * b[1] < 1.0e-10f;
}

int pk_voice_position(const PkVoice *v)
{
    return v->type == PK_CEPH && !pk_voice_silent(v) ? (int)(v->cp_pos * (255.0f / (float)(PK_CP_FRAMES - 1)) + 0.5f) : -1;
}

void pk_voice_let_go(PkVoice *v)
{
    if (v->active && v->type == PK_DRUMS && v->env.release_frames <= 0.0f && v->env.stage != ENV_RELEASE)
        v->env.stage = ENV_RELEASE;                        /* (with no release: as loud as it is, until it has died away) */
    else
        pk_voice_release(v);
}

void pk_voice_release(PkVoice *v)
{
    if (!v->active || v->env.stage == ENV_RELEASE || v->fade_step > 0.0f)
        return;
    env_release(&v->env2);
    if (v->env2.release_frames <= 0.0f) {                  /* (no release: down at once) */
        v->env2.level = 0.0f;
        v->env2.stage = ENV_DONE;
    }
    if (v->env.release_frames > 0.0f) {
        env_release(&v->env);
    } else {
        env_release(&v->env);
        v->fade_step = 1.0f / maxf(1.0f, DECLICK_SECONDS * (float)v->rate);
    }
}

void pk_voice_cut(PkVoice *v)
{
    const float step = 1.0f / maxf(1.0f, 0.0015f * (float)v->rate);
    if (v->active && v->fade_step < step)
        v->fade_step = step;
}

void pk_voice_set_pitch(PkVoice *v, float semitones)
{
    if (v->active && semitones != v->pitch) {
        v->pitch = semitones;
        update_increment(v);
    }
}

void pk_voice_set_note(PkVoice *v, uint8_t note)
{
    if (v->active && v->type != PK_DRUMS) {                /* (a drum has no other note) */
        v->note = (float)note + v->fine;
        update_increment(v);
    }
}

void pk_voice_set_gain(PkVoice *v, float gain)
{
    v->gain_target = gain;
    const float frames = maxf(1.0f, DECLICK_SECONDS * (float)v->rate);   /* the desktop's 5 ms glide */
    const float d = gain - v->gain;
    v->gain_step = (d < 0.0f ? -d : d) / frames;
}

/* a pulse or a WAVE table at a phase (a 32-bit fraction of a cycle) and its step */
static float pitched(const PkVoice *v, uint32_t ph, float inc)
{
    if (v->type == PK_PULSE) {
        const float phase = (float)(ph >> 8) * (1.0f / 16777216.0f);   /* 0..1, exact to 24 bits */
        const float d = v->duty;
        float y = phase < d ? 1.0f : -1.0f;
        y += poly_blep(phase, inc);
        float fall = phase - d;
        if (fall < 0.0f)
            fall += 1.0f;
        y -= poly_blep(fall, inc);
        return y - (2.0f * d - 1.0f);               /* every duty centred on zero */
    }
    if (!v->table)
        return 0.0f;
    const uint32_t i = ph >> 22;                                       /* of 1024 */
    const float t = (float)((ph >> 6) & 0xFFFFu) * (1.0f / 65536.0f);
    const float a = (float)v->table[i], b = (float)v->table[(i + 1u) & (PK_WAVE_SIZE - 1u)];
    return (a + (b - a) * t) * (1.0f / PK_WAVE_ONE);
}

/* the folder's curve, sin(pi/2 x) for any x: a parabola per half wave, refined (within 0.1 %; a folder needs no
 * more, and it runs every frame of every voice that folds) */
static float fold_sin(float x)
{
    float q = 0.25f * x;                                   /* in turns */
    q -= (float)(int32_t)(q + (q >= 0.0f ? 0.5f : -0.5f)); /* -0.5 .. 0.5 */
    const float u = 2.0f * q, s = 4.0f * u * (1.0f - (u < 0.0f ? -u : u));   /* ~ sin(pi u) */
    return s * (0.775f + 0.225f * (s < 0.0f ? -s : s));
}

/* WAVES after its oscillator: the detuned second one, the sub, then the folder */
static float waves_extra(PkVoice *v, float y)
{
    if (v->detune != 0.0f) {
        y = 0.6f * (y + pitched(v, v->ph2, v->inc2));
        v->ph2 += v->dph2;
    }
    if (v->sub > 0.0f) {
        const float phase = (float)(v->ph_sub >> 8) * (1.0f / 16777216.0f), dt = 0.5f * v->inc;
        float sq = phase < 0.5f ? 1.0f : -1.0f;
        sq += poly_blep(phase, dt);
        float fall = phase - 0.5f;
        if (fall < 0.0f)
            fall += 1.0f;
        sq -= poly_blep(fall, dt);
        y = (y + v->sub * sq) / (1.0f + 0.5f * v->sub);
    }
    v->ph_sub += v->dph >> 1;
    float f = v->fold + v->mod_fold;
    f = f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
    if (f > 0.0f)
        y = fold_sin((1.0f + 7.0f * f) * y);               /* sin(pi/2 x g): folds back past g x |y| = 1 */
    if (v->folds) {                                        /* a lopsided wave (a pulse) folds to one side of zero: */
        v->dc += 0.003f * (y - v->dc);                     /* its average out again (20 Hz) */
        y -= v->dc;
    }
    return y;
}

/* The folded wave's average, from 32 places in its cycle (with the sub up, and down): where `dc` starts, so a note
 * starts without the offset's thump. */
static void start_dc(PkVoice *v)
{
    if (!v->folds || v->type == PK_NOISE)
        return;
    const float g = 1.0f + 7.0f * v->fold, norm = 1.0f / (1.0f + 0.5f * v->sub);
    float sum = 0.0f;
    for (uint32_t k = 0; k < 32u; k++) {
        const float y = pitched(v, (2u * k + 1u) << 26, 1.0e-6f);
        for (int down = 0; down < 2; down++) {
            const float x = (y + (down ? -v->sub : v->sub)) * norm;
            sum += v->fold > 0.0f ? fold_sin(g * x) : x;
        }
    }
    v->dc = sum * (1.0f / 64.0f);
}

/* SHARK's next 16 frames. Between its jumps a saw is a straight line, and so is a sum of them: one ramp for them all,
 * with each saw's jumps (down by 2) and their polyBLEP, a frame either side, put in where they fall. So a frame costs
 * the same for nine saws as for one, and a jump comes once a cycle. */
static PK_INLINE void saws_block(PkVoice *v, const int stereo)
{
    float l0 = 0.0f, r0 = 0.0f, dl = 0.0f, dr = 0.0f;       /* the ramps: where they start, their step */
    float drop[2][16], *const l = v->sh_out[0], *const r = v->sh_out[1];
    for (int i = 0; i < 16; i++)
        drop[0][i] = l[i] = 0.0f;
    for (int i = 0; stereo && i < 16; i++)
        drop[1][i] = r[i] = 0.0f;
    for (int k = 0; k < v->saws; k++) {
        const uint32_t d = v->sh_dph[k];
        const float gl = v->sh_l[k], gr = v->sh_r[k], inv = 1.0f / (float)d;
        uint32_t ph = v->sh_ph[k];
        v->sh_ph[k] = ph + (d << 4);
        const float y = (float)(int32_t)(ph ^ 0x80000000u) * (1.0f / 2147483648.0f);   /* 2t - 1 */
        const float step = (float)d * (1.0f / 2147483648.0f);
        l0 += y * gl;
        if (stereo)
            r0 += y * gr;
        dl += step * gl;
        if (stereo)
            dr += step * gr;
        uint32_t at = 0;
        if (ph < d) {                                        /* the frame after a jump */
            const float x = (float)ph * inv, b = 1.0f - x - x + x * x;
            l[0] += b * gl;
            if (stereo)
                r[0] += b * gr;
        }
        for (;;) {
            const uint32_t left = ph ? 0u - ph : 0xFFFFFFFFu;
            if ((left >> 4) > d)
                break;                                       /* no jump within 16 frames */
            const uint32_t n = (left - 1u) / d;              /* frames from `at` to the one before the jump */
            if (at + n > 15u)
                break;
            at += n;
            ph += n * d;
            const float x = (float)(0u - ph) * inv, b = x + x - x * x - 1.0f;
            l[at] += b * gl;
            if (stereo)
                r[at] += b * gr;
            if (++at > 15u)
                break;
            ph += d;
            const float z = (float)ph * inv, c = 1.0f - z - z + z * z;
            l[at] += c * gl;
            if (stereo)
                r[at] += c * gr;
            drop[0][at] += 2.0f * gl;
            if (stereo)
                drop[1][at] += 2.0f * gr;
        }
    }
    for (int i = 0; i < 16; i++) {
        l0 -= drop[0][i];
        l[i] += l0;
        l0 += dl;
        if (stereo) {
            r0 -= drop[1][i];
            r[i] += r0;
            r0 += dr;
        }
    }
}

static void shark_block(PkVoice *v)
{
    if (v->stereo)
        saws_block(v, 1);
    else
        saws_block(v, 0);
}

/* CRUSH: fewer levels; F, two (the sign) */
static float crushed(const PkVoice *v, float y)
{
    if (v->crush_levels == 15)
        return y >= 0.0f ? 0.5f : -0.5f;
    if (!v->crush_levels)
        return y;
    const float half = (float)(1u << (16 - v->crush_levels)) * 0.5f;
    return pk_roundf(y * half) / half;
}

/* sin at a 32-bit phase (a fraction of a cycle): the half it lies in folded to a quarter each side of 0 */
static float sin_phase(uint32_t ph)
{
    const int32_t q = (int32_t)((ph + 0x40000000u) & 0x80000000u ? 0x80000000u - ph : ph);
    const float x = (float)q * (1.0f / 1073741824.0f), x2 = x * x;                     /* -1 .. 1: a quarter turn */
    return x * (1.5707963f + x2 * (-0.6459641f + x2 * (0.0796926f + x2 * (-0.0046818f + x2 * 0.0001604f))));
}

/* turns as a phase */
static uint32_t turns(float x) { return (uint32_t)(int32_t)(x * 16777216.0f) << 8; }

/* TIDAL, a frame: the modulator (fed back as the mean of its last two values), into the note's phase */
static float tidal(PkVoice *v)
{
    const float m = sin_phase(v->ph2 + turns(v->td_fb_now * (v->td_m[0] + v->td_m[1])));
    v->td_m[1] = v->td_m[0];
    v->td_m[0] = m;
    v->ph2 += v->dph2;
    if (v->td_now < 0.0f)
        v->td_now = v->td_to;
    v->td_now += 0.05f * (v->td_to - v->td_now);           /* (the matrix moves it every 16 frames: no steps) */
    v->td_env = v->td_env * v->td_env_mul + 1.0e-20f;      /* (never so small that it slows) */
    return sin_phase(v->ph + turns(v->td_now * v->td_env * m));
}

/* 16 frames of CEPH's wave from a phase: warped, then the two frames around its position, mixed. Position and bend step to
 * `pos` (within the two) and `bend` */
static void ceph_fill(const PkVoice *v, uint32_t ph, uint32_t dph, float pos, float bend, float *out)
{
    uint32_t at[16];
    float w[16];
    const int fades = v->cp_warp >= PK_CW_SQUEEZE && v->cp_bend + bend > 2.0002f;
    for (int i = 0; i < 16; i++, ph += dph)
        at[i] = ph;
    if (v->cp_bend + bend > 2.0002f) {
        const float step = (bend - v->cp_bend) * (1.0f / 16.0f);
        float b = v->cp_bend;
        for (int i = 0; i < 16; i++) {
            const uint32_t p = at[i];
            b += step;
            if (v->cp_warp == PK_CW_BEND) {
                at[i] = p + turns((b - 1.0f) * 0.1591549f * sin_phase(p));
            } else if (v->cp_warp == PK_CW_RIP) {
                at[i] = p + turns((b - 1.0f) * 0.0530516f * sin_phase(3u * p));
            } else {
                const uint64_t q = (uint64_t)p * (uint32_t)(b * 65536.0f) >> 16;
                at[i] = (uint32_t)q;
                if (v->cp_warp == PK_CW_SYNC) {                                /* several of it, faded into the next start */
                    const float f = 6.0f - 6.0f / 4294967296.0f * (float)p, s = 8.0f * (b - 1.0f);
                    w[i] = f < 1.0f ? 1.0f - (s < 1.0f ? s : 1.0f) * (1.0f - f) : 1.0f;
                } else if (q >> 32) {                      /* SQUEEZE: the whole of it sooner, then at rest (a frame starts at 0) */
                    at[i] = 0;
                    w[i] = 0.0f;
                } else {                                   /* (a smooth start and stop, the more it is squeezed) */
                    const float x = 2.0f / 4294967296.0f * (float)at[i] - 1.0f;
                    w[i] = 1.0f - (b < 2.0f ? b - 1.0f : 1.0f) * x * x;
                }
            }
        }
    }
    int f = (int)(v->cp_pos < pos ? v->cp_pos : pos);
    f = f < PK_CP_FRAMES - 2 ? f : PK_CP_FRAMES - 2;
    const int16_t *const a = v->cp_table + (uint32_t)f * PK_CP_FRAME + v->cp_at, *const b = a + PK_CP_FRAME;
    const uint32_t bits = v->cp_bits, last = (1u << bits) - 1u;
    const float step = (pos - v->cp_pos) * (1.0f / 16.0f);
    float mix = v->cp_pos - (float)f;
    for (int i = 0; i < 16; i++) {
        const uint32_t k = at[i] >> (32u - bits), n = (k + 1u) & last;
        const float t = (float)((at[i] << bits) >> 16) * (1.0f / 65536.0f);
        const float y = (float)a[k] + (float)(a[n] - a[k]) * t, z = (float)b[k] + (float)(b[n] - b[k]) * t;
        mix += step;
        out[i] = (y + (z - y) * mix) * (1.0f / 16384.0f);
    }
    if (fades)
        for (int i = 0; i < 16; i++)
            out[i] *= w[i];
}

static void ceph_block(PkVoice *v)
{
    float *const out = v->sh_out[0];
    if (!v->cp_table) {
        for (int i = 0; i < 16; i++)
            out[i] = 0.0f;
        return;
    }
    if (v->cp_fresh) {                                     /* (no glide into the note, nor its offset's thump) */
        v->cp_fresh = 0;
        v->cp_pos = v->cp_pos_to;
        v->cp_bend = v->cp_bend_to;
        v->cp_dc = 0.0f;
        if (v->cp_warp == PK_CW_SYNC)
            for (uint32_t k = 0; k < 4u; k++) {
                ceph_fill(v, k << 30, 1u << 26, v->cp_pos, v->cp_bend, out);
                for (int i = 0; i < 16; i++)
                    v->cp_dc += out[i] * (1.0f / 64.0f);
            }
    }
    float pos = v->cp_pos + 0.3f * (v->cp_pos_to - v->cp_pos);
    const float below = pk_floorf(v->cp_pos), least = below < v->cp_pos ? below : below - 1.0f;
    pos = pos > below + 1.0f ? below + 1.0f : pos < least ? least : pos;   /* (no further than the next frame of the table) */
    const float bend = v->cp_bend + 0.3f * (v->cp_bend_to - v->cp_bend);
    ceph_fill(v, v->ph, v->dph, pos, bend, out);
    v->ph += v->dph << 4;
    v->cp_pos = pos;
    v->cp_bend = bend;
    if (v->cp_warp == PK_CW_SYNC)
        for (int i = 0; i < 16; i++) {
            v->cp_dc += 0.003f * (out[i] - v->cp_dc);
            out[i] -= v->cp_dc;
        }
}

/* GROVE's losses a frame, at its DAMP now: each tone's own, the higher the sooner */
static void grove_damp(PkVoice *v)
{
    const float d = unit(v->gv_damp + v->mod_eng2), frames = 3.0f * pk_exp2f(-7.5f * d) * (float)v->rate;
    v->gv_damped = v->mod_eng2;
    for (int k = 0; k < PK_GROVE_TONES; k++)
        v->gv_keep[k] = pk_expf(-2.0f * (1.0f + v->gv_loss * (v->gv_ratio[k] - 1.0f)) / frames);
}

/* GROVE struck: the tones set going (MALLET, PLUCK), or a noise let into them (BRUSH a burst, BREATH while it is held) */
static PK_NOINLINE void grove_strike(PkVoice *v)
{
    const float h = unit(v->gv_hard + v->mod_eng1), soft = 1.6f * (1.0f - h) * (1.0f - h) + 0.03f;
    /* the tones the note itself has (the pitch may only be starting high) */
    const float inc = 440.0f * pk_exp2f((v->note - 57.0f) / 12.0f) / (float)v->rate;
    float part[PK_GROVE_TONES], sum = 1.0e-6f;
    v->gv_fresh = 0;
    grove_damp(v);
    for (int k = 0; k < PK_GROVE_TONES; k++) {
        const float r = v->gv_ratio[k];
        const float p = v->gv_part[k] * (v->gv_hit == PK_GV_PLUCK ? pk_exp2f(-(0.2f + 1.4f * (1.0f - h)) * pk_log2f(r))
                                                                  : pk_expf(-soft * (r - 1.0f)));
        part[k] = inc * r < 0.42f ? p : 0.0f;
        sum += part[k];
    }
    const float burst = (0.003f + 0.06f * (1.0f - h)) * (float)v->rate;       /* BRUSH's: 3 .. 63 ms */
    for (int k = 0; k < PK_GROVE_TONES; k++) {
        const float a = 1.2f * part[k] / sum;
        if (v->gv_hit < PK_GV_BRUSH)
            v->gv_x[k] = a;
        else if (v->gv_hit == PK_GV_BRUSH)
            v->gv_in[k] = a * 1.9f * pk_sqrtf(1.0f / burst);
        else                                               /* as loud whatever it loses */
            v->gv_in[k] = a * 1.73f * pk_sqrtf(1.0f - v->gv_keep[k]);
    }
    v->gv_noise = v->gv_hit >= PK_GV_BRUSH ? 1.0f : 0.0f;
    v->gv_noise_mul = v->gv_hit == PK_GV_BRUSH ? pk_expf(-1.0f / burst) : 1.0f;
}

/* WINDS held (BOW, REED, AIR), its next 16 frames: the note's wave, as bright as it is played, and through the body. A
 * bow's and a reed's are two saws apart (SHARK's way of making them, nearly free between their jumps) */
static PK_NOINLINE void held_block(PkVoice *v)
{
    float *const out = v->sh_out[0];
    const float h = unit(v->gv_hard + v->mod_eng1);
    if (v->gv_set1 != v->mod_eng1 || v->gv_set2 != v->mod_eng2) {
        v->gv_set1 = v->mod_eng1;
        v->gv_set2 = v->mod_eng2;
        v->gv_bright = 2.0f * PK_PI * pk_exp2f(2.2f + 4.5f * h - 3.5f * unit(v->gv_damp + v->mod_eng2));
    }
    const float cut = v->inc * v->gv_bright, c = cut / (1.0f + cut);
    float dry = 0.42f;
    if (v->gv_hit == PK_GV_AIR) {                          /* nearly a sine: its second and third overtones by its powers */
        const float a = 0.35f * h, b = 0.5f * h * h;
        for (int i = 0; i < 16; i++) {
            const float s = sin_phase(v->ph);
            out[i] = s + a * (s * s - 0.5f) - b * s * (s * s - 0.75f);
            v->ph += v->dph;
        }
        dry = 0.65f;
    } else {
        v->sh_dph[0] = v->sh_dph[1] = v->dph;
        shark_block(v);
    }
    const float breath = v->gv_breath * (1.0f + 3.0f * v->td_env) * (1.0f / 2147483648.0f);
    v->td_env *= v->td_env_mul;
    float lp = v->gv_lp;
    uint32_t white = v->white;
    if (!v->gv_live) {                                     /* (the picture: no body) */
        for (int i = 0; i < 16; i++) {
            lp += c * (out[i] - lp);
            out[i] = lp;
        }
        v->gv_lp = lp;
        return;
    }
    const float t0 = v->gv_turn[0], t1 = v->gv_turn[1], t2 = v->gv_turn[2], t3 = v->gv_turn[3];
    const float k0 = v->gv_keep[0], k1 = v->gv_keep[1], k2 = v->gv_keep[2], k3 = v->gv_keep[3];
    const float g0 = v->gv_in[0], g1 = v->gv_in[1], g2 = v->gv_in[2], g3 = v->gv_in[3];
    float x0 = v->gv_x[0], x1 = v->gv_x[1], x2 = v->gv_x[2], x3 = v->gv_x[3];
    float y0 = v->gv_y[0], y1 = v->gv_y[1], y2 = v->gv_y[2], y3 = v->gv_y[3];
    for (int i = 0; i < 16; i++) {
        lp += c * (out[i] - lp);
        white = white * 1664525u + 1013904223u;
        const float u = lp + (float)(int32_t)white * breath;
        x0 = (x0 - t0 * y0) * k0 + g0 * u;
        x1 = (x1 - t1 * y1) * k1 + g1 * u;
        x2 = (x2 - t2 * y2) * k2 + g2 * u;
        x3 = (x3 - t3 * y3) * k3 + g3 * u;
        y0 += t0 * x0;
        y1 += t1 * x1;
        y2 += t2 * x2;
        y3 += t3 * x3;
        out[i] = dry * u + x0 + x1 + x2 + x3;
    }
    v->gv_x[0] = x0, v->gv_x[1] = x1, v->gv_x[2] = x2, v->gv_x[3] = x3;
    v->gv_y[0] = y0, v->gv_y[1] = y1, v->gv_y[2] = y2, v->gv_y[3] = y3;
    v->gv_lp = lp;
    v->white = white;
}

/* GROVE's next 16 frames: each tone a point going round a circle that shrinks (as exact at 30 Hz as at 10 kHz). A tone
 * that has died away is passed over from then on */
static void grove_block(PkVoice *v)
{
    float *const out = v->sh_out[0], noise[16];
    if (v->gv_hit >= PK_GV_BOW) {
        held_block(v);
        return;
    }
    if (v->gv_fresh)
        grove_strike(v);
    else if (v->gv_damped != v->mod_eng2)
        grove_damp(v);
    const int driven = v->gv_noise > 1.0e-4f;
    for (int i = 0; i < 16; i++) {
        out[i] = 0.0f;
        if (driven) {
            v->white = xorshift(v->white);
            noise[i] = (float)(int32_t)v->white * (1.0f / 2147483648.0f) * v->gv_noise;
            v->gv_noise *= v->gv_noise_mul;
        }
    }
    for (int k = 0; k < PK_GROVE_TONES; k++) {
        if (!(v->gv_live >> k & 1u))
            continue;
        const float turn = v->gv_turn[k], keep = v->gv_keep[k], in = v->gv_in[k];
        float x = v->gv_x[k], y = v->gv_y[k];
        if (v->gv_high >> k & 1u) {                        /* (unheard, but dying away all the same) */
            float over = keep * keep;
            over *= over;
            over *= over;                                  /* 8 frames' loss: both x and y, half of it each */
            x *= over;
            y *= over;
        } else if (driven) {
            for (int i = 0; i < 16; i++) {
                x = (x - turn * y) * keep + in * noise[i];
                y += turn * x;
                out[i] += y;
            }
        } else {
            for (int i = 0; i < 16; i++) {
                x = (x - turn * y) * keep;
                y += turn * x;
                out[i] += y;
            }
        }
        if (!driven && x * x + y * y < 1.0e-9f)
            v->gv_live &= (uint8_t)~(1u << k);
        v->gv_x[k] = x;
        v->gv_y[k] = y;
    }
}

/* DRUMS: each machine's drums, from how its circuits make them. Two tones (Hz, level, seconds to die away: 60 dB), their
 * pitch starting `bend` times higher and falling in `fall` ms; then noise or six squares' metal (levels, seconds) through a
 * filter (Hz; + high-pass, - band-pass); a click, how far it is driven, and its level. `wave`: 0 sines, 1 triangles, 2 the
 * two tones are squares, through the filter (a cowbell). */
typedef struct {
    float f1, f2, a1, a2, t1, t2, bend, fall, noise, metal, tn, filter, click, drive, gain;
    uint8_t wave, clap;
} Drum;
static const Drum DRUMS[PK_DRUM_KITS][PK_DRUM_SOUNDS] = {
    {   /* 808: bridged-T resonators, long and round; six squares for its metal */
        {52, 0, 1.0f, 0, 0.95f, 0, 1.3f, 6, 0, 0, 0.01f, 1000, 0.25f, 0.15f, 1.04f, 0, 0},
        {180, 332, 0.6f, 0.4f, 0.17f, 0.11f, 0.25f, 4, 0.55f, 0, 0.24f, 1900, 0.1f, 0, 0.67f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 1.9f, 0, 0.26f, -1000, 0, 0, 1.50f, 0, 1},
        {456, 1667, 0.5f, 0.8f, 0.035f, 0.03f, 0, 1, 0, 0, 0.01f, 1000, 0.2f, 0.4f, 0.80f, 0, 0},
        {540, 800, 0.5f, 0.5f, 0.3f, 0, 0, 1, 0, 0, 0.32f, -2640, 0, 0, 1.76f, 2, 0},
        {118, 0, 1.0f, 0, 0.5f, 0, 0.35f, 22, 0.03f, 0, 0.12f, -700, 0.08f, 0, 0.98f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 0, 2.2f, 0.06f, 8200, 0, 0, 1.47f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 0, 2.2f, 0.5f, 8000, 0, 0, 1.08f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 1.0f, 0, 0.045f, 5200, 0, 0, 0.52f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 0, 1.6f, 1.5f, 5200, 0, 0, 0.91f, 0, 0},
    },
    {   /* 909: harder: the kick falls from high up into a driven tone, a click on it; its hats were samples, brighter */
        {50, 0, 1.0f, 0, 0.5f, 0, 4.2f, 13, 0.25f, 0, 0.012f, -3000, 0.5f, 0.6f, 1.00f, 0, 0},
        {186, 330, 0.65f, 0.4f, 0.14f, 0.1f, 0.7f, 9, 0.7f, 0, 0.22f, 1500, 0.2f, 0.25f, 0.96f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 1.8f, 0, 0.3f, -1250, 0, 0.2f, 1.00f, 0, 1},
        {500, 1120, 0.8f, 0.6f, 0.03f, 0.025f, 0.2f, 2, 0, 0, 0.01f, 1000, 0.3f, 0.8f, 0.80f, 0, 0},
        {562, 845, 0.5f, 0.5f, 0.2f, 0, 0, 1, 0, 0, 0.2f, -2900, 0, 0.2f, 1.43f, 2, 0},
        {124, 0, 1.0f, 0, 0.42f, 0, 0.9f, 20, 0.07f, 0, 0.1f, -1400, 0.2f, 0.25f, 0.96f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 0.5f, 1.6f, 0.085f, 8600, 0, 0.1f, 0.88f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 0.5f, 1.6f, 0.55f, 8300, 0, 0.1f, 0.68f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 1.2f, 0, 0.07f, -7400, 0, 0, 0.61f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 0.55f, 1.1f, 1.7f, 5600, 0, 0, 0.59f, 0, 0},
    },
    {   /* 606: small, dry and thin */
        {60, 0, 1.0f, 0, 0.28f, 0, 1.0f, 5, 0, 0, 0.01f, 1000, 0.35f, 0.1f, 1.09f, 0, 0},
        {224, 0, 0.6f, 0, 0.1f, 0, 0.3f, 4, 0.65f, 0, 0.15f, 3000, 0.1f, 0, 0.81f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 1.7f, 0, 0.13f, -1500, 0, 0, 1.20f, 0, 1},
        {880, 2100, 0.6f, 0.6f, 0.022f, 0.018f, 0, 1, 0, 0, 0.01f, 1000, 0.2f, 0.2f, 0.80f, 0, 0},
        {587, 870, 0.5f, 0.5f, 0.14f, 0, 0, 1, 0, 0, 0.14f, -3200, 0, 0, 2.14f, 2, 0},
        {150, 0, 1.0f, 0, 0.24f, 0, 0.4f, 12, 0.02f, 0, 0.06f, -1200, 0.15f, 0, 0.98f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 0, 2.6f, 0.045f, 9200, 0, 0, 0.97f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 0, 2.6f, 0.28f, 9000, 0, 0, 0.82f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 1.0f, 0, 0.03f, 7000, 0, 0, 0.60f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 0, 2.0f, 0.8f, 7000, 0, 0, 0.94f, 0, 0},
    },
    {   /* CR-78: soft and short, a rhythm box: woody tones, a whisper of a snare, pinging metal */
        {66, 0, 1.0f, 0, 0.2f, 0, 0.35f, 4, 0, 0, 0.01f, 1000, 0.1f, 0, 1.11f, 0, 0},
        {262, 0, 0.5f, 0, 0.07f, 0, 0, 1, 0.8f, 0, 0.11f, -3600, 0, 0, 1.00f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 1.2f, 0, 0.09f, -2200, 0, 0, 1.56f, 0, 1},
        {2150, 0, 1.0f, 0, 0.02f, 0, 0, 1, 0, 0, 0.01f, 1000, 0.1f, 0, 0.77f, 0, 0},
        {800, 1185, 0.6f, 0.4f, 0.22f, 0, 0, 1, 0, 0, 0.22f, -2200, 0, 0, 1.30f, 2, 0},
        {238, 0, 1.0f, 0, 0.15f, 0, 0.15f, 8, 0, 0, 0.01f, 1000, 0.05f, 0, 1.00f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 0.3f, 1.8f, 0.04f, -6800, 0, 0, 1.00f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 0.2f, 1.9f, 0.2f, -6400, 0, 0, 0.72f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 1.1f, 0, 0.04f, -6000, 0, 0, 0.78f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 0.2f, 1.8f, 0.7f, -5200, 0, 0, 0.80f, 0, 0},
    },
    {   /* SDS-V: pads: triangles that fall a long way, and noise */
        {56, 0, 1.0f, 0, 0.42f, 0, 2.6f, 34, 0.3f, 0, 0.03f, -2400, 0.4f, 0.3f, 1.00f, 1, 0},
        {190, 0, 0.9f, 0, 0.26f, 0, 1.1f, 42, 0.8f, 0, 0.28f, -2600, 0.3f, 0.3f, 0.96f, 1, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 1.7f, 0, 0.2f, -1700, 0, 0.3f, 0.93f, 0, 1},
        {760, 0, 1.0f, 0, 0.05f, 0, 1.0f, 10, 0.2f, 0, 0.02f, -3000, 0.2f, 0.3f, 0.80f, 1, 0},
        {620, 930, 0.6f, 0.5f, 0.28f, 0.2f, 0, 1, 0, 0, 0.01f, 1000, 0.1f, 0.2f, 0.60f, 1, 0},
        {112, 0, 1.0f, 0, 0.75f, 0, 1.5f, 80, 0.22f, 0, 0.1f, -1500, 0.3f, 0.2f, 0.96f, 1, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 1.3f, 0.4f, 0.07f, 7200, 0, 0, 0.44f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 1.2f, 0.4f, 0.4f, 7000, 0, 0, 0.38f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 1.2f, 0, 0.06f, -5200, 0, 0, 0.68f, 0, 0},
        {0, 0, 0, 0, 0.01f, 0, 0, 1, 1.1f, 0.5f, 1.3f, 4600, 0, 0, 0.42f, 0, 0},
    },
};
/* each machine's six squares, Hz */
static const float DRUM_METAL[PK_DRUM_KITS][6] = {{205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f},
                                                  {263.0f, 400.0f, 421.0f, 474.0f, 587.0f, 845.0f},
                                                  {245.0f, 306.0f, 365.0f, 415.0f, 437.0f, 619.0f},
                                                  {317.0f, 465.0f, 689.0f, 1040.0f, 1398.0f, 1811.0f},
                                                  {238.0f, 347.0f, 512.0f, 641.0f, 783.0f, 1021.0f}};

const char *pk_drum_kit_name(int kit)
{
    static const char *const names[PK_DRUM_KITS] = {"808", "909", "606", "CR78", "SDS"};
    return names[(unsigned)kit % PK_DRUM_KITS];
}

const char *pk_drum_name(int drum)
{
    static const char *const names[PK_DRUM_SOUNDS] = {"KICK", "SNARE", "CLAP", "RIM", "COWBELL", "TOM", "HAT", "OPENHAT", "SHAKER", "CYMBAL"};
    return names[(unsigned)drum % PK_DRUM_SOUNDS];
}

int pk_drum_of(const PkInstrument *in, uint8_t note)
{
    static const uint8_t keys[12] = {PK_DR_KICK, PK_DR_RIM, PK_DR_SNARE, PK_DR_CLAP, PK_DR_COWBELL, PK_DR_TOM,
                                     PK_DR_HAT,  PK_DR_TOM, PK_DR_SHAKER, PK_DR_TOM, PK_DR_OPEN, PK_DR_CYMBAL};
    const int d = in->engine[PK_DM_DRUM];
    return d >= 1 && d <= PK_DRUM_SOUNDS ? d - 1 : keys[note % 12u];
}

/* what a step a frame leaves of it after `seconds` (60 dB down) */
static float drum_decay(const PkVoice *v, float seconds)
{
    return pk_expf(-6.9f / ((seconds > 0.004f ? seconds : 0.004f) * (float)v->rate));
}

/* the drum as it is hit: its machine's, with the knobs (and the matrix) */
static PK_NOINLINE void drum_strike(PkVoice *v)
{
    const Drum *const d = &DRUMS[v->dr_kit][v->dr_drum];
    const float longer = pk_exp2f(5.0f * (unit((float)v->dr_key[0] / 255.0f + v->mod_eng1) - 0.502f));
    const float tone = unit((float)v->dr_key[1] / 255.0f + v->mod_eng2) - 0.502f, snap = (float)v->dr_key[2] / 128.0f;
    const float step = 1.0f / (float)v->rate;
    v->dr_fresh = 0;
    v->dr = d;
    v->dr_f1 = d->f1 * step;
    v->dr_f2 = d->f2 * step;
    v->dr_a1 = d->wave == 2 ? 0.0f : d->a1;                /* (squares die away with the filter's) */
    v->dr_a2 = d->a2;
    v->dr_m1 = drum_decay(v, d->t1 * longer);
    v->dr_m2 = drum_decay(v, d->t2 * longer);
    v->dr_bend = d->bend * snap;
    v->dr_bend_mul = pk_expf(-16.0f * 1000.0f / (d->fall * (float)v->rate));
    v->dr_click = d->click * snap;
    v->dr_noise = d->noise * (d->a1 > 0.0f ? snap : 1.0f);
    v->dr_metal = d->metal;
    v->dr_env = d->noise > 0.0f || d->metal > 0.0f || d->wave == 2 ? 1.0f : 0.0f;
    v->dr_mul = drum_decay(v, d->clap ? 0.03f : d->tn * longer);
    v->dr_drive = unit(d->drive + (d->drive > 0.0f ? 1.2f * tone : 0.0f));
    v->dr_gain = d->gain;
    const float hz = (d->filter < 0.0f ? -d->filter : d->filter) * pk_exp2f(3.0f * tone), top = 0.42f * (float)v->rate;
    const float g = pk_tanf(PK_PI * (hz < top ? hz : top) * step);
    v->dr_k = d->filter < 0.0f ? 0.8f : 1.2f;
    v->dr_g1 = 1.0f / (1.0f + g * (g + v->dr_k));
    v->dr_g2 = g * v->dr_g1;
    v->dr_g3 = g * v->dr_g2;
    for (int k = 0; k < 6; k++)
        v->sh_ph[k] = (uint32_t)(k * 0x2A3B4C5Du);
}

/* DRUMS' next 16 frames */
static PK_NOINLINE void drum_block(PkVoice *v)
{
    float *const out = v->sh_out[0];
    if (v->dr_fresh)
        drum_strike(v);
    for (int i = 0; i < 16; i++)
        out[i] = 0.0f;
    if (!v->dr_live)
        return;
    const Drum *const d = (const Drum *)v->dr;
    const float b0 = v->dr_pitch * (1.0f + v->dr_bend);
    v->dr_bend *= v->dr_bend_mul;
    const float b1 = v->dr_pitch * (1.0f + v->dr_bend), most = 0.45f;
    float a1 = v->dr_a1, a2 = v->dr_a2, env = v->dr_env;
    if (d->wave < 2 && a1 > 1.0e-4f) {
        float s = b0 * v->dr_f1, r = b0 * v->dr_f2;
        const float ds = (b1 - b0) * v->dr_f1 * (1.0f / 16.0f), dr = (b1 - b0) * v->dr_f2 * (1.0f / 16.0f);
        const int two = a2 > 1.0e-4f;
        for (int i = 0; i < 16; i++) {
            float y = sin_phase(v->ph);
            if (d->wave)                                   /* nearer a triangle: its third overtone, upside down */
                y -= 0.11f * sin_phase(3u * v->ph);
            y *= a1;
            a1 *= v->dr_m1;
            v->ph += (uint32_t)((s < most ? s : most) * 4294967296.0f);
            s += ds;
            if (two) {
                y += a2 * sin_phase(v->ph2);
                a2 *= v->dr_m2;
                v->ph2 += (uint32_t)((r < most ? r : most) * 4294967296.0f);
                r += dr;
            }
            out[i] = y;
        }
        v->dr_a1 = a1;
        v->dr_a2 = a2;
    }
    if (v->dr_click > 1.0e-3f)
        for (int i = 0; i < 16; i++) {
            out[i] += v->dr_click;
            v->dr_click *= 0.94f;
        }
    if (env > 1.0e-4f) {
        uint32_t step[6];
        const int squares = d->wave == 2 ? 2 : d->metal > 0.0f ? 6 : 0;
        for (int k = 0; k < squares; k++) {
            const float f = (squares == 2 ? (k ? d->f2 : d->f1) : DRUM_METAL[v->dr_kit][k]) * v->dr_pitch / (float)v->rate;
            step[k] = (uint32_t)((f < most ? f : most) * 4294967296.0f);
        }
        const float metal = squares == 2 ? d->a1 : v->dr_metal * (1.0f / 3.0f), noise = v->dr_noise * (1.0f / 2147483648.0f);
        const int high = d->filter >= 0.0f;
        for (int i = 0; i < 16; i++) {
            float x = 0.0f;
            if (squares) {
                uint32_t up = 0;
                for (int k = 0; k < squares; k++) {
                    v->sh_ph[k] += step[k];
                    up += v->sh_ph[k] >> 31;
                }
                x = metal * ((float)up - 0.5f * (float)squares);
            }
            if (noise > 0.0f) {
                v->white = v->white * 1664525u + 1013904223u;
                x += (float)(int32_t)v->white * noise;
            }
            x *= env;
            env *= v->dr_mul;
            const float v3 = x - v->dr_ic2, v1 = v->dr_g1 * v->dr_ic1 + v->dr_g2 * v3;
            const float v2 = v->dr_ic2 + v->dr_g2 * v->dr_ic1 + v->dr_g3 * v3;
            v->dr_ic1 = 2.0f * v1 - v->dr_ic1;
            v->dr_ic2 = 2.0f * v2 - v->dr_ic2;
            out[i] += high ? x - v->dr_k * v1 - v2 : v->dr_k * v1;
        }
        /* CLAP: three quick bursts, 10 ms apart, then the one that rings */
        if (d->clap) {
            const uint32_t was = v->dr_frames / (v->rate / 100u), now = (v->dr_frames + 16u) / (v->rate / 100u);
            if (now != was && now <= 3u) {
                env = 1.0f;
                if (now == 3u)
                    v->dr_mul = drum_decay(v, d->tn * pk_exp2f(5.0f * ((float)v->dr_key[0] / 255.0f - 0.502f)));
            }
        }
        v->dr_env = env;
    }
    const float g = v->dr_gain, drive = 1.0f + 2.0f * v->dr_drive;
    float loud = 0.0f;
    for (int i = 0; i < 16; i++) {
        float y = out[i];
        if (v->dr_drive > 0.0f) {                          /* a soft clip, flat from 1.5 */
            y *= drive;
            y = y > 1.5f ? 1.5f : y < -1.5f ? -1.5f : y;
            y -= y * y * y * 0.148f;
        }
        out[i] = y * g;
        loud = y * y > loud ? y * y : loud;
    }
    v->dr_frames += 16u;
    if (v->dr_frames > v->rate / 20u && v->dr_env < 1.0e-3f && v->dr_a1 < 1.0e-3f && loud < 1.0e-6f)
        v->dr_live = 0;                                    /* (died away) */
}

#define BREAK_RING 0.18f                                  /* a RESO rings at most at this share of the rate */
#define BREAK_STEEP 3.0f                                  /* a half turn of the sine takes at least so many frames */

/* BREAK's next cycle: its shape and how far it bends (held to what stays clean at this pitch), and its average */
static void break_cycle(PkVoice *v)
{
    const float a = unit(v->bk_amount + v->mod_eng1) * (v->bk_floor + (1.0f - v->bk_floor) * v->td_env);
    const float s = pk_roundf((float)v->bk_shape + v->mod_eng2 * (float)(PK_BR_SHAPES - 1));
    const int shape = s < 0.0f ? 0 : s > (float)(PK_BR_SHAPES - 1) ? PK_BR_SHAPES - 1 : (int)s;
    v->bk_rings = 0.0f;
    if (shape < PK_BR_RESO1) {
        float least = BREAK_STEEP * v->inc, h = 0.5f * (1.0f - a);     /* a half turn's share of the cycle */
        least = least < 0.5f ? least : 0.5f;
        h = h > least ? h : least;
        v->bk_m1 = v->bk_m2 = 0.5f / h;
        v->bk_y1 = v->bk_y2 = v->bk_x2 = 0.5f;
        v->bk_mean = 0.0f;
        if (shape == PK_BR_SAW) {
            v->bk_x2 = h;
            v->bk_m2 = 0.5f / (1.0f - h);
        } else if (shape == PK_BR_PULSE) {                             /* the whole turn at once, then at rest */
            v->bk_y1 = 1.0f;
            v->bk_x2 = 1.0f;
            v->bk_mean = 2.0f * h - 1.0f;
        } else if (shape == PK_BR_HALF) {                              /* a sine's half, the other at once */
            v->bk_m1 = 1.0f;
            v->bk_mean = h - 0.5f;
        }
        return;
    }
    /* RESO: a sine of `rings` cycles in each of the note's, under a window that closes as it starts again */
    const float most = BREAK_RING / v->inc, r = 1.0f + 15.0f * a;
    v->bk_rings = r < most ? r : most > 1.0f ? most : 1.0f;
    if (v->inc > 0.015f) {                                             /* high: none cut off at the cycle's end, nor at the */
        const float by = shape == PK_BR_RESO1 ? 1.0f : 2.0f;           /* window's corner half way (an edge would fold back) */
        v->bk_rings = by * pk_roundf(v->bk_rings / by);
        v->bk_rings = v->bk_rings < by ? by : v->bk_rings;
    }
    v->bk_w0 = shape == PK_BR_RESO2 ? 0.0f : 1.0f;                     /* the window: falling, a triangle, held then falling */
    v->bk_w1 = shape == PK_BR_RESO2 ? 2.0f : 0.0f;
    v->bk_w2 = shape == PK_BR_RESO1 ? 1.0f : 2.0f;
    const float k = 2.0f * PK_PI * v->bk_rings, k2 = 1.0f / (k * k);
    const float ch = sin_phase(turns(0.5f * v->bk_rings) + 0x40000000u), c1 = sin_phase(turns(v->bk_rings) + 0x40000000u);
    v->bk_mean = shape == PK_BR_RESO1   ? -0.5f - (1.0f - c1) * k2
                 : shape == PK_BR_RESO2 ? -0.5f - 2.0f * (2.0f * ch - 1.0f - c1) * k2
                                        : -0.25f - 2.0f * (ch - c1) * k2;
}

/* BREAK, a frame. Every shape starts its cycle at the sine's lowest point, so a new one, or a new amount, comes in there
 * without a click */
static float phase_break(PkVoice *v)
{
    if (v->ph < v->dph && v->tick16 - v->bk_at >= 16u) {
        const int first = v->bk_at == 0u - 32u;
        v->bk_at = v->tick16;
        break_cycle(v);
        if (first)
            v->bk_dc = v->bk_mean;
    }
    v->td_env = v->td_env * v->td_env_mul + 1.0e-20f;
    v->bk_dc += 0.02f * (v->bk_mean - v->bk_dc);
    const float p = (float)(v->ph >> 8) * (1.0f / 16777216.0f);
    if (v->bk_rings > 0.0f) {
        const float up = v->bk_w0 + v->bk_w1 * p, down = v->bk_w2 * (1.0f - p), w = up < down ? up : down;
        return w * (1.0f - sin_phase(turns(v->bk_rings * p) + 0x40000000u)) - 1.0f - v->bk_dc;
    }
    const float a = p * v->bk_m1, b = (p - v->bk_x2) * v->bk_m2;
    const float turn = (a < v->bk_y1 ? a : v->bk_y1) + (b < 0.0f ? 0.0f : b < v->bk_y2 ? b : v->bk_y2);
    return sin_phase(turns(turn) - 0x40000000u) - v->bk_dc;
}

static float oscillator(PkVoice *v)
{
    float y = 0.0f;
    switch (v->type) {
    case PK_PULSE:
    case PK_WAVE:
        y = pitched(v, v->ph, v->inc);
        break;
    case PK_TIDAL: y = tidal(v); break;
    case PK_BREAK: y = phase_break(v); break;
    case PK_NOISE:
        if (v->shape == PK_NOISE_METAL) {
            static const float ratios[6] = {1.0f, 1.4827f, 1.8003f, 2.5460f, 2.6303f, 3.8968f};
            float sum = 0.0f;
            for (int k = 0; k < 6; k++) {
                v->metal[k] += v->inc * 4.0f * ratios[k];
                v->metal[k] -= pk_floorf(v->metal[k]);
                sum += v->metal[k] < 0.5f ? 1.0f : -1.0f;
            }
            y = sum / 6.0f;
        } else if (v->shape == PK_NOISE_CRACKLE) {
            v->white = xorshift(v->white);
            const float chance = v->inc * 0.25f < 0.2f ? v->inc * 0.25f : 0.2f;
            if ((float)(v->white >> 8) / 16777216.0f < chance) {
                v->white = xorshift(v->white);
                v->crackle = (float)v->white / 2147483648.0f - 1.0f;
            }
            y = v->crackle;
            v->crackle *= v->crackle_decay;
        } else if (v->shape == PK_NOISE_WHITE || v->shape == PK_NOISE_PINK || v->shape == PK_NOISE_BROWN) {
            v->white = xorshift(v->white);
            float x = (float)v->white / 2147483648.0f - 1.0f;
            if (v->shape == PK_NOISE_PINK) {
                v->pink[0] = 0.99765f * v->pink[0] + x * 0.0990460f;
                v->pink[1] = 0.96300f * v->pink[1] + x * 0.2965164f;
                v->pink[2] = 0.57000f * v->pink[2] + x * 1.0526913f;
                x = (v->pink[0] + v->pink[1] + v->pink[2] + x * 0.1848f) * 0.25f;
            } else if (v->shape == PK_NOISE_BROWN) {
                v->brown = (v->brown + 0.02f * x) / 1.02f;
                x = v->brown * 3.5f;
            }
            v->lowpass += v->lowpass_coef * (x - v->lowpass);
            y = v->lowpass;
        } else {
            y = v->noise_cur;
            const float dt = v->noise_inc;
            if (v->noise_phase < dt)
                y += 0.5f * (v->noise_cur - v->noise_prev) * poly_blep(v->noise_phase, dt);
            else if (v->noise_phase > 1.0f - dt)
                y += 0.5f * (v->noise_next - v->noise_cur) * poly_blep(v->noise_phase, dt);
            v->noise_phase += dt;
            if (v->noise_phase >= 1.0f) {
                v->noise_phase -= 1.0f;
                v->noise_prev = v->noise_cur;
                v->noise_cur = v->noise_next;
                step_lfsr(v);
            }
        }
        break;
    default: break;
    }
    if (v->wv_on)
        y = waves_extra(v, y);
    v->ph += v->dph;                                       /* wraps at one cycle: exact, no drift */
    return y;
}

/* The desktop's voice filter: its coefficients when asked (every 16 frames), then one sample. */
static float voice_filter(PkVoice *v, float x, int coefs, int channel)
{
    if (coefs) {
        const float oct = v->flt_oct + v->mod_oct;
        float hz = 20.0f * pk_exp2f(oct > 0.0f ? oct : 0.0f);
        const float top = 0.45f * (float)v->rate;
        hz = hz < top ? hz : top;
        const float g = pk_tanf(PK_PI * hz / (float)v->rate);
        v->flt_a1 = 1.0f / (1.0f + g * (g + v->flt_k));
        v->flt_a2 = g * v->flt_a1;
        v->flt_a3 = g * v->flt_a2;
    }
    float *ic = v->flt_ic[channel];
    const float s1 = ic[0], s2 = ic[1];
    const float v3 = x - s2;
    const float v1 = v->flt_a1 * s1 + v->flt_a2 * v3;
    const float v2 = s2 + v->flt_a2 * s1 + v->flt_a3 * v3;
    ic[0] = 2.0f * v1 - s1;
    ic[1] = 2.0f * v2 - s2;
    return v->flt_mode == PK_FILTER_HIGH ? x - v->flt_k * v1 - v2 : v->flt_mode == PK_FILTER_BAND ? v1 : v2;
}

/* an LFO a frame: its phase on, RANDOM's next value at a new cycle */
static void lfo_advance(uint32_t *ph, uint32_t dph, uint32_t *rng, float *held)
{
    const uint32_t was = *ph;
    *ph += dph;
    if (*ph < was) {
        *rng = next_rng(*rng);
        *held = (float)(*rng >> 8) / 8388608.0f - 1.0f;
    }
}

/* The matrix, every 16 frames: its sources (LFO 1 and 2 and ENV 2 run at that rate: a step of 16 frames each time,
 * nothing a frame) and their sums (VOLUME and PAN then ramp to theirs over the 16). */
static void voice_modulate(PkVoice *v)
{
    const uint8_t used = v->mx_used;
    const float env2 = (used & (1u << PK_SRC_ENV2)) ? env_next(&v->env2) : 0.0f;
    {
        float src[PK_MX_SOURCES];
        src[PK_SRC_LFO1] = lfo_shape_at(v->lfo_shape, v->lfo_ph, v->lfo_held);
        if (v->type == PK_GROVE && v->gv_hit >= PK_GV_BOW) {   /* (a player's vibrato: not from the first moment) */
            src[PK_SRC_LFO1] *= v->gv_rise;
            v->gv_rise += 32.0f / (float)v->rate;
            v->gv_rise = v->gv_rise < 1.0f ? v->gv_rise : 1.0f;
        }
        src[PK_SRC_LFO2] = lfo_shape_at(v->lfo2_shape, v->lfo2_ph, v->lfo2_held);
        src[PK_SRC_ENV2] = env2;
        src[PK_SRC_KEY] = v->key;
        src[PK_SRC_RAND] = v->rand;
        float pitch = 0.0f, oct = 0.0f, reso = 0.0f, vol = 1.0f, pan = 0.0f, eng1 = 0.0f, eng2 = 0.0f;
        for (int k = 0; k < PK_MX_SOURCES; k++) {
            if (!(used & (1u << k)))
                continue;
            const float sv = src[k], unit = k == PK_SRC_ENV2 ? sv : 0.5f + 0.5f * sv;   /* 0..1 */
            const float *a = v->mx[k];
            pitch += sv * 12.0f * a[PK_DST_PITCH] * (a[PK_DST_PITCH] < 0.0f ? -a[PK_DST_PITCH] : a[PK_DST_PITCH]);
            oct += sv * 6.0f * a[PK_DST_CUTOFF];
            reso += sv * a[PK_DST_RESO];
            if (a[PK_DST_VOLUME] != 0.0f) {                   /* full at the source's top (negative: its bottom) */
                const float m = a[PK_DST_VOLUME], u = m >= 0.0f ? unit : 1.0f - unit;
                vol *= 1.0f - (m >= 0.0f ? m : -m) * (1.0f - u);
            }
            pan += sv * a[PK_DST_PAN];
            eng1 += sv * a[PK_DST_ENG1];
            eng2 += sv * a[PK_DST_ENG2];
        }
        v->mod_pitch = pitch;
        v->mod_oct = oct;
        if (reso != v->mod_reso) {
            v->mod_reso = reso;
            v->flt_k = 2.0f - 1.9f * (v->flt_reso + reso < 0.0f ? 0.0f : v->flt_reso + reso > 1.0f ? 1.0f : v->flt_reso + reso);
        }
        v->mod_duty = 0.5f * eng1;                             /* WAVES' ENG 1: half a pulse's duty at full */
        v->mod_fold = eng2;                                    /* ENG 2: all of FOLD */
        if (v->type == PK_SHARK) {                             /* SHARK's: all of DETUNE, all of SPREAD */
            v->mod_eng1 = eng1;
            v->mod_eng2 = eng2;
            shark_tune(v);
            shark_levels(v);
        } else if (v->type == PK_TIDAL) {                      /* TIDAL's: all of INDEX; RATIO an octave */
            v->mod_eng1 = eng1;
            v->mod_eng2 = eng2;
            tidal_tune(v);
        } else if (v->type == PK_BREAK) {                      /* BREAK's: all of AMOUNT; SHAPE through them all */
            v->mod_eng1 = eng1;
            v->mod_eng2 = eng2;
        } else if (v->type == PK_CEPH) {                       /* CEPH's: all of POSITION, all of WARP's amount */
            v->mod_eng1 = eng1;
            v->mod_eng2 = eng2;
            ceph_tune(v);
        } else if (v->type == PK_DRUMS) {                      /* DRUMS': all of DECAY, all of TONE, as it is hit */
            v->mod_eng1 = eng1;
            v->mod_eng2 = eng2;
        } else if (v->type == PK_GROVE) {                      /* GROVE's: all of HARD (as it is struck), all of DAMP */
            v->mod_eng1 = eng1;
            v->mod_eng2 = eng2;
        }
        v->mod_vol_to = vol;
        v->mod_vol_step = (vol - v->mod_vol) * (1.0f / 16.0f);
        v->mod_pan_to = pan;
        v->mod_pan_step = (pan - v->mod_pan) * (1.0f / 16.0f);
    }
    if (used & (1u << PK_SRC_LFO1))
        lfo_advance(&v->lfo_ph, v->lfo_dph << 4, &v->lfo_rng, &v->lfo_held);   /* (16 frames: < 2^32 below 1 kHz) */
    if (used & (1u << PK_SRC_LFO2))
        lfo_advance(&v->lfo2_ph, v->lfo2_dph << 4, &v->lfo2_rng, &v->lfo2_held);
    if (v->type == PK_PULSE) {                                 /* DUTY: set here, it changes only here */
        const float d = v->duty_base + v->mod_duty;
        v->duty = d < 1.0f / 256.0f ? 1.0f / 256.0f : d > 255.0f / 256.0f ? 255.0f / 256.0f : d;
    }
}

/* the engines that work 16 frames at a time. Out of line: the others' notes then run in less of the flash's cache */
static PK_NOINLINE void engine_block(PkVoice *v)
{
    switch (v->type) {
    case PK_SHARK: shark_block(v); break;
    case PK_GROVE: grove_block(v); break;
    case PK_CEPH: ceph_block(v); break;
    default: drum_block(v); break;
    }
}

void pk_voice_render(PkVoice *v, float *out, unsigned frames)
{
    if (v->pop[0] != 0.0f || v->pop[1] != 0.0f)
        for (unsigned i = 0; i < frames; i++) {
            v->pop[0] *= 0.98f;                                /* (a third of it left after 1 ms) */
            v->pop[1] *= 0.98f;
            if (v->pop[0] * v->pop[0] + v->pop[1] * v->pop[1] < 1.0e-12f) {
                v->pop[0] = v->pop[1] = 0.0f;
                break;
            }
            out[2 * i] += v->pop[0];
            out[2 * i + 1] += v->pop[1];
        }
    if (!v->active)
        return;
    float last_l = 0.0f, last_r = 0.0f;
    const int blocks = v->type == PK_SHARK || v->type == PK_GROVE || v->type == PK_CEPH || v->type == PK_DRUMS;
    for (unsigned i = 0; i < frames; i++) {
        /* every 16th frame of the note, whatever the blocks: the same sound in any block size */
        const int every16 = (v->tick16++ & 15u) == 0;
        if (every16 && voice_over(v)) {
            v->active = 0;
            return;
        }
        int repitch = 0;
        if (v->sweep_per_frame != 0.0f) {
            v->sweep += v->sweep_per_frame;
            repitch = every16;
            if (every16)                                       /* (twice the keyboard: past it, the pitch's sums end) */
                v->sweep = v->sweep > 240.0f ? 240.0f : v->sweep < -240.0f ? -240.0f : v->sweep;
        }
        float pitch = 0.0f;                                    /* the shaper's: the desktop's pitchNow_ */
        if (v->penv != 0.0f) {
            pitch = v->penv;
            v->penv *= v->penv_mul;
            if (v->penv < 1.0e-4f && v->penv > -1.0e-4f)
                v->penv = 0.0f;
        }
        if (v->mx_on) {
            if (every16)
                voice_modulate(v);
            pitch += v->mod_pitch;
            /* VOLUME and PAN: a step a frame toward the sums, exactly there on the 16th */
            v->mod_vol += v->mod_vol_step;
            v->mod_pan += v->mod_pan_step;
            if ((v->tick16 & 15u) == 0) {
                v->mod_vol = v->mod_vol_to;
                v->mod_pan = v->mod_pan_to;
            }
        }
        if (every16 && pitch != v->lfo_pitch) {
            v->lfo_pitch = pitch;
            repitch = 1;
        }
        if (repitch)
            update_increment(v);
        float yr = 0.0f;
        float y;
        if (blocks) {
            if (every16)
                engine_block(v);
            y = v->sh_out[0][(v->tick16 - 1u) & 15u];
            yr = v->sh_out[1][(v->tick16 - 1u) & 15u];     /* (heard only in stereo) */
        } else {
            y = oscillator(v);
        }
        y = crushed(v, y);
        if (v->gain != v->gain_target) {
            if (v->gain < v->gain_target) {
                v->gain += v->gain_step;
                if (v->gain > v->gain_target)
                    v->gain = v->gain_target;
            } else {
                v->gain -= v->gain_step;
                if (v->gain < v->gain_target)
                    v->gain = v->gain_target;
            }
        }
        const float env = env_next(&v->env);
        const float amp = v->gain * v->fade * env * LEVEL;
        float l = y * amp;
        if (v->flt_mode)
            l = voice_filter(v, l, every16, 0);       /* (every16 is the note's first frame too) */
        l *= v->mod_vol;
        float r = l;
        if (v->stereo) {
            r = crushed(v, yr) * amp;
            if (v->flt_mode)
                r = voice_filter(v, r, 0, 1);
            r *= v->mod_vol;
        }
        float pan = v->pan_base + v->mod_pan;
        if (pan != 0.0f) {
            pan = pan > 1.0f ? 1.0f : pan < -1.0f ? -1.0f : pan;
            if (pan > 0.0f)
                l *= 1.0f - pan;
            else
                r *= 1.0f + pan;
        }
        out[2 * i] += l;
        out[2 * i + 1] += r;
        last_l = l;
        last_r = r;
        if (v->env.stage == ENV_DONE) {
            v->active = 0;
            return;
        }
        if (v->fade_step > 0.0f) {
            v->fade -= v->fade_step;
            if (v->fade <= 0.0f) {
                v->fade = 0.0f;
                v->active = 0;
                return;
            }
        }
    }
    if (frames) {
        v->last[0] = last_l;
        v->last[1] = last_r;
    }
}

void pk_voice_cycle(const PkInstrument *in, const int16_t *tables, float *out, int points)
{
    /* the oscillator itself, no envelope: a note whose cycle is exactly `points` frames long */
    PkInstrument flat = *in;
    flat.attack = flat.decay = flat.release = flat.repeat = 0;
    flat.sustain = 0xFF;
    flat.sweep = 0;
    PkVoice v;
    v.rand_state = 0;
    flat.flt_mode = PK_FILTER_OFF;
    flat.pitch_amt = 0;
    flat.pan = 0;
    pk_zero(flat.matrix, sizeof flat.matrix);
    pk_voice_start(&v, &flat, 24, 1.0f, 44100u, tables, 24000.0f);
    if (!v.active) {
        for (int i = 0; i < points; i++)
            out[i] = 0.0f;
        return;
    }
    if (v.type == PK_SHARK) {                              /* its saws, their detune four times over so it shows */
        const int mid = v.saws / 2;
        for (int i = 0; i < points; i++) {
            float y = 0.0f;
            for (int k = 0; k < v.saws; k++) {
                const float at = mid ? (float)(k - mid) / (float)mid : 0.0f;
                const float off = 4.0f / 12.0f * 0.693147f * at * v.sh_detune * v.sh_detune;   /* 2^x ~ 1 + x ln 2 */
                float p = (float)i / (float)points * (1.0f + off) + SHARK_PHASE[k];
                p -= pk_floorf(p);
                y += (2.0f * p - 1.0f) * (v.sh_l[k] + v.sh_r[k]);
            }
            out[i] = crushed(&v, y);
        }
        return;
    }
    if (v.type == PK_DRUMS) {                              /* a hit's first fifth of a second: the farthest of every 2 ms */
        float block[2 * 8];
        pk_voice_start(&v, &flat, 60, 1.0f, 44100u, tables, 24000.0f);
        for (int i = 0; i < points; i++) {
            out[i] = 0.0f;
            for (int at = 0; at < 8820 / points; at += 8) {
                for (int k = 0; k < 16; k++)
                    block[k] = 0.0f;
                pk_voice_render(&v, block, 8);
                for (int k = 0; k < 16; k += 2)
                    if (block[k] * block[k] > out[i] * out[i])
                        out[i] = block[k];
            }
        }
        return;
    }
    if (v.type == PK_GROVE && v.gv_hit >= PK_GV_BOW) {     /* held: its wave, without the body or the breath */
        v.inc = 2.0f / (float)points;
        v.dph = (uint32_t)(int32_t)(v.inc * 4294967296.0f);
        v.gv_live = 0;
        v.gv_lp = v.gv_breath = 0.0f;
        for (int i = -points; i < points; i += 16) {       /* (two cycles first, for the lowpass to settle) */
            held_block(&v);
            for (int k = 0; k < 16; k++)
                if (i + k >= 0 && i + k < points)
                    out[i + k] = crushed(&v, v.sh_out[0][k]);
        }
        return;
    }
    if (v.type == PK_GROVE) {                              /* struck: five cycles, dying away over the picture */
        v.inc = 5.0f / (float)points;
        grove_tune(&v);
        for (int i = 0; i < points; i++) {
            if ((i & 15) == 0) {
                if (i == 0)
                    grove_strike(&v);
                for (int k = 0; k < PK_GROVE_TONES; k++)
                    v.gv_keep[k] = pk_expf(-6.0f * (1.0f + v.gv_loss * (v.gv_ratio[k] - 1.0f)) / (float)points);
                grove_block(&v);
            }
            out[i] = crushed(&v, v.sh_out[0][i & 15]);
        }
        return;
    }
    /* (SUB, and a TIDAL's half ratios, repeat every second one) */
    const float cycles = v.sub > 0.0f || (v.type == PK_TIDAL && pk_floorf(v.td_ratio) != v.td_ratio) ? 2.0f : 1.0f;
    v.inc = cycles / (float)points;
    v.dph = (uint32_t)(int32_t)(v.inc * 4294967296.0f);
    v.dph2 = (uint32_t)(int32_t)(v.inc * v.td_ratio * 4294967296.0f);   /* (TIDAL's modulator) */
    v.td_env_mul = 1.0f;
    if (v.type == PK_CEPH) {                               /* (as a low note has it: all its overtones, all of its warp) */
        v.inc = 0.0003f;
        ceph_tune(&v);
    }
    v.detune = 0.0f;                                       /* (a cycle: the second oscillator would not repeat) */
    if (v.type == PK_WAVE && v.tables) {
        int level = PK_WAVE_LEVELS - 1;
        while (level > 0 && (float)(1 << level) * v.inc >= 0.45f)
            level--;
        v.table = v.tables + ((uint32_t)v.shape * PK_WAVE_LEVELS + (uint32_t)level) * PK_WAVE_SIZE;
    } else if (v.type == PK_NOISE) {
        v.noise_inc = 0.5f;
        v.lowpass_coef = 1.0f;
    }
    for (int i = 0; i < points; i++) {
        if (v.type == PK_CEPH && (i & 15) == 0)
            ceph_block(&v);
        out[i] = crushed(&v, v.type == PK_CEPH ? v.sh_out[0][i & 15] : oscillator(&v));
    }
}
