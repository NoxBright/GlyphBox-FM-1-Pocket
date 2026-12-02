/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the chip voices and the envelope, the desktop's (engine/src/synth/chip_voice.cpp,
 * engine/include/tracker/engine/synth/envelope.hpp, engine/src/synth/wave_tables.cpp) in single precision. */
#include "pocket.h"

#include "pk_math.h"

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

static void update_increment(PkVoice *v)
{
    const float semis = v->note + v->pitch + v->sweep + v->lfo_pitch;
    float inc = 440.0f * pk_exp2f((semis - 57.0f) / 12.0f) / (float)v->rate;
    inc = inc < 1.0e-6f ? 1.0e-6f : inc > 0.49f ? 0.49f : inc;
    v->inc = inc;
    v->dph = (uint32_t)(int32_t)(inc * 4294967296.0f);   /* < 2^31: inc < 0.5 */
    if (v->type == PK_WAVE && v->tables) {
        int level = PK_WAVE_LEVELS - 1;
        while (level > 0 && (float)(1 << level) * inc >= 0.45f)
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

static void lfo_start(PkVoice *v, const PkInstrument *in, float beat_frames)
{
    const uint8_t t = in->lfo_target;
    v->lfo_target = (t == PK_LFO_PITCH || t == PK_LFO_VOLUME || t == PK_LFO_PAN || t == PK_LFO_CUTOFF ||
                     (t == PK_LFO_DUTY && in->type == PK_PULSE)) ? t : PK_LFO_OFF;
    v->lfo_depth = (float)in->lfo_depth / 255.0f;
    if (v->lfo_depth <= 0.0f)
        v->lfo_target = PK_LFO_OFF;
    v->lfo_shape = (uint8_t)(in->lfo_shape < PK_LFO_SHAPES ? in->lfo_shape : 0);
    v->lfo_dph = lfo_step(in->lfo_rate, in->lfo_sync, v->rate, beat_frames);
    v->lfo_dph_base = v->lfo_dph;
    v->lfo_ph = 0;
    v->lfo_held = 0.0f;
    v->lfo_now = 0.0f;
    v->lfo_pitch = 0.0f;
    v->lfo_rng = 0x2545F491u;
}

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

static float lfo_value(const PkVoice *v) { return lfo_shape_at(v->lfo_shape, v->lfo_ph, v->lfo_held); }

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

/* The desktop's voice filter (VoiceShaper: a state-variable filter, its coefficients every 16 frames), pitch envelope
 * and pan, from the instrument's EDIT page; and the Pocket's modulator. Called at the start, after the LFO's. */
#define LOG2_1000 9.9657843f
static void shaper_start(PkVoice *v, const PkInstrument *in, uint8_t note, float beat_frames)
{
    v->flt_mode = (uint8_t)(in->flt_mode <= PK_FILTER_BAND ? in->flt_mode : PK_FILTER_OFF);
    v->flt_oct = (float)in->flt_cutoff / 255.0f * LOG2_1000 + (float)in->flt_key / 255.0f * ((float)note - 60.0f) / 12.0f;
    v->flt_k = 2.0f - 1.9f * (float)in->flt_reso / 255.0f;
    v->flt_ic1 = v->flt_ic2 = 0.0f;
    const int pa = in->pitch_amt < -48 ? -48 : in->pitch_amt > 48 ? 48 : in->pitch_amt;
    v->penv = (float)pa;
    const float x = (float)in->pitch_time / 255.0f, tau = 0.005f + x * x * 2.0f;   /* 5 ms .. 2 s */
    v->penv_mul = pk_expf(-1.0f / (tau * (float)v->rate));
    v->pan_base = (float)(in->pan < -127 ? -127 : in->pan) / 127.0f;
    /* the modulator: on only if a route goes somewhere with an amount */
    v->mod_on = 0;
    for (int r = 0; r < 2; r++) {
        uint8_t d = in->route_dest[r] < PK_DESTS ? in->route_dest[r] : PK_DEST_OFF;
        if (d == PK_DEST_TIMBRE && in->type != PK_PULSE)
            d = PK_DEST_OFF;                                /* (a pulse's duty: the only timbre yet) */
        if (d == PK_DEST_CUTOFF && v->flt_mode == PK_FILTER_OFF)
            d = PK_DEST_OFF;
        v->mod_dest[r] = in->route_amt[r] ? d : PK_DEST_OFF;
        v->mod_amt[r] = (float)(in->route_amt[r] < -127 ? -127 : in->route_amt[r]) / 127.0f;
        v->mod_on |= (uint8_t)(v->mod_dest[r] != PK_DEST_OFF);
    }
    v->mod_type = in->mod_type == PK_MOD_LFO ? PK_MOD_LFO : PK_MOD_ENV;
    env_adsr(&v->env2, in->env2_a, in->env2_d, in->env2_s, in->env2_r, 0, v->rate);
    v->lfo2_shape = (uint8_t)(in->lfo2_shape < PK_LFO_SHAPES ? in->lfo2_shape : 0);
    v->lfo2_depth = (float)in->lfo2_depth / 255.0f;
    v->lfo2_dph = lfo_step(in->lfo2_rate, in->lfo2_sync, v->rate, beat_frames);
    v->lfo2_ph = 0;
    v->lfo2_held = 0.0f;
    v->lfo2_rng = 0x9E3779B9u;
    v->mod_pitch = v->mod_oct = v->mod_pan = v->mod_duty = 0.0f;
    v->mod_vol = 1.0f;
    /* the first sample's pitch, as the desktop's (pitchNow_ = the envelope's start) */
    v->lfo_pitch = v->penv;
    update_increment(v);
}

void pk_voice_start(PkVoice *v, const PkInstrument *in, uint8_t note, float gain, uint32_t rate,
                    const int16_t *tables, float beat_frames)
{
    pk_zero(v, sizeof *v);
    if (!in || in->type == PK_NONE || in->type > PK_NOISE)
        return;
    v->type = in->type;
    v->rate = rate ? rate : 44100u;
    v->tables = tables;
    v->fine = (float)in->fine / 128.0f;
    v->note = (float)note + v->fine;
    v->sweep_per_frame = in->type == PK_PULSE ? (float)in->sweep / 4.0f / (float)v->rate : 0.0f;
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
    lfo_start(v, in, beat_frames);
    shaper_start(v, in, note, beat_frames);
}

void pk_voice_release(PkVoice *v)
{
    if (!v->active || v->env.stage == ENV_RELEASE || v->fade_step > 0.0f)
        return;
    env_release(&v->env2);
    if (v->env.release_frames > 0.0f) {
        env_release(&v->env);
    } else {
        env_release(&v->env);
        v->fade_step = 1.0f / maxf(1.0f, DECLICK_SECONDS * (float)v->rate);
    }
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
    if (v->active) {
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

static float oscillator(PkVoice *v)
{
    float y = 0.0f;
    const float phase = (float)(v->ph >> 8) * (1.0f / 16777216.0f);   /* 0..1, exact to 24 bits */
    switch (v->type) {
    case PK_PULSE: {
        const float d = v->duty;
        y = phase < d ? 1.0f : -1.0f;
        y += poly_blep(phase, v->inc);
        float fall = phase - d;
        if (fall < 0.0f)
            fall += 1.0f;
        y -= poly_blep(fall, v->inc);
        y -= 2.0f * d - 1.0f;                       /* every duty centred on zero */
        break;
    }
    case PK_WAVE:
        if (v->table) {
            const uint32_t i = v->ph >> 22;                                   /* of 1024 */
            const float t = (float)((v->ph >> 6) & 0xFFFFu) * (1.0f / 65536.0f);
            const float a = (float)v->table[i], b = (float)v->table[(i + 1u) & (PK_WAVE_SIZE - 1u)];
            y = (a + (b - a) * t) * (1.0f / PK_WAVE_ONE);
        }
        break;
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
    v->ph += v->dph;                                       /* wraps at one cycle: exact, no drift */
    return y;
}

/* The desktop's voice filter: its coefficients when asked (every 16 frames), then one sample. */
static float voice_filter(PkVoice *v, float x, int coefs)
{
    if (coefs) {
        float oct = v->flt_oct + v->mod_oct;
        if (v->lfo_target == PK_LFO_CUTOFF)
            oct += v->lfo_now * 4.0f * v->lfo_depth;              /* the desktop's kLfoCutoffOctaves */
        float hz = 20.0f * pk_exp2f(oct > 0.0f ? oct : 0.0f);
        const float top = 0.45f * (float)v->rate;
        hz = hz < top ? hz : top;
        const float g = pk_tanf(PK_PI * hz / (float)v->rate);
        v->flt_a1 = 1.0f / (1.0f + g * (g + v->flt_k));
        v->flt_a2 = g * v->flt_a1;
        v->flt_a3 = g * v->flt_a2;
    }
    const float s1 = v->flt_ic1, s2 = v->flt_ic2;
    const float v3 = x - s2;
    const float v1 = v->flt_a1 * s1 + v->flt_a2 * v3;
    const float v2 = s2 + v->flt_a2 * s1 + v->flt_a3 * v3;
    v->flt_ic1 = 2.0f * v1 - s1;
    v->flt_ic2 = 2.0f * v2 - s2;
    return v->flt_mode == PK_FILTER_HIGH ? x - v->flt_k * v1 - v2 : v->flt_mode == PK_FILTER_BAND ? v1 : v2;
}

/* The modulator: ENV 2 or LFO 2 a frame, its routes worked out every 16 frames. */
static void voice_modulate(PkVoice *v, int every16)
{
    float src, unit;                                            /* -1..1 (LFO) or 0..1 (ENV); and 0..1 */
    if (v->mod_type == PK_MOD_ENV) {
        src = env_next(&v->env2);
        unit = src;
    } else {
        const uint32_t was = v->lfo2_ph;
        v->lfo2_ph += v->lfo2_dph;
        if (v->lfo2_ph < was) {
            v->lfo2_rng = next_rng(v->lfo2_rng);
            v->lfo2_held = (float)(v->lfo2_rng >> 8) / 8388608.0f - 1.0f;
        }
        if (!every16)
            return;
        src = lfo_shape_at(v->lfo2_shape, v->lfo2_ph, v->lfo2_held) * v->lfo2_depth;
        unit = 0.5f + 0.5f * src;
    }
    if (!every16)
        return;
    float pitch = 0.0f, oct = 0.0f, vol = 1.0f, pan = 0.0f, duty = 0.0f, rate = 0.0f;
    for (int r = 0; r < 2; r++) {
        const float a = v->mod_amt[r], m = src * a;
        switch (v->mod_dest[r]) {
        case PK_DEST_PITCH: pitch += m * 12.0f; break;
        case PK_DEST_CUTOFF: oct += m * 6.0f; break;
        case PK_DEST_VOLUME: {                                  /* full at the source's top (a negative amount: bottom) */
            const float u = a >= 0.0f ? unit : 1.0f - unit, mag = a >= 0.0f ? a : -a;
            vol *= 1.0f - mag * (1.0f - u);
            break;
        }
        case PK_DEST_PAN: pan += m; break;
        case PK_DEST_TIMBRE: duty += 0.5f * m; break;
        case PK_DEST_LFO_RATE: rate += 2.0f * m; break;
        default: break;
        }
    }
    v->mod_pitch = pitch;
    v->mod_oct = oct;
    v->mod_vol = vol;
    v->mod_pan = pan;
    v->mod_duty = duty;
    if (rate != 0.0f) {
        const float d = (float)v->lfo_dph_base * pk_exp2f(rate);
        v->lfo_dph = (uint32_t)(int32_t)(d < 2147483000.0f ? d : 2147483000.0f);
    }
}

void pk_voice_render(PkVoice *v, float *out, unsigned frames)
{
    if (!v->active)
        return;
    for (unsigned i = 0; i < frames; i++) {
        /* every 16th frame of the note, whatever the blocks: the same sound in any block size */
        const int every16 = (v->tick16++ & 15u) == 0;
        int repitch = 0;
        if (v->sweep_per_frame != 0.0f) {
            v->sweep += v->sweep_per_frame;
            repitch = every16;
        }
        float pitch = 0.0f;                                    /* the shaper's: the desktop's pitchNow_ */
        if (v->penv != 0.0f) {
            pitch = v->penv;
            v->penv *= v->penv_mul;
            if (v->penv < 1.0e-4f && v->penv > -1.0e-4f)
                v->penv = 0.0f;
        }
        if (v->lfo_target) {
            v->lfo_now = lfo_value(v);
            const uint32_t was = v->lfo_ph;
            v->lfo_ph += v->lfo_dph;
            if (v->lfo_ph < was) {                             /* a new cycle: RANDOM's next value */
                v->lfo_rng = next_rng(v->lfo_rng);
                v->lfo_held = (float)(v->lfo_rng >> 8) / 8388608.0f - 1.0f;
            }
            if (v->lfo_target == PK_LFO_PITCH)
                pitch += v->lfo_now * 12.0f * v->lfo_depth * v->lfo_depth;   /* fine at small depths */
        }
        if (v->mod_on)
            voice_modulate(v, every16);
        pitch += v->mod_pitch;
        if (v->lfo_target == PK_LFO_DUTY || v->mod_duty != 0.0f) {
            float d = v->duty_base + v->mod_duty;
            if (v->lfo_target == PK_LFO_DUTY)
                d += 0.5f * v->lfo_depth * v->lfo_now;
            v->duty = d < 1.0f / 256.0f ? 1.0f / 256.0f : d > 255.0f / 256.0f ? 255.0f / 256.0f : d;
        }
        if (every16 && pitch != v->lfo_pitch) {
            v->lfo_pitch = pitch;
            repitch = 1;
        }
        if (repitch)
            update_increment(v);
        float y = oscillator(v);
        if (v->crush_levels == 15) {
            y = y >= 0.0f ? 0.5f : -0.5f;                   /* CRUSH F: two levels, the sign */
        } else if (v->crush_levels) {
            const float half = (float)(1u << (16 - v->crush_levels)) * 0.5f;
            y = pk_roundf(y * half) / half;
        }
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
        float s = y * v->gain * v->fade * env * LEVEL;
        if (v->flt_mode)
            s = voice_filter(v, s, every16);          /* (every16 is the note's first frame too) */
        s *= v->mod_vol;
        float l = s, r = s;
        if (v->lfo_target == PK_LFO_VOLUME) {
            const float g = 1.0f - v->lfo_depth * (0.5f - 0.5f * v->lfo_now);   /* full at the LFO's top */
            l *= g;
            r *= g;
        }
        float pan = v->pan_base + v->mod_pan;
        if (v->lfo_target == PK_LFO_PAN)
            pan += v->lfo_now * v->lfo_depth;
        if (pan != 0.0f) {
            pan = pan > 1.0f ? 1.0f : pan < -1.0f ? -1.0f : pan;
            if (pan > 0.0f)
                l *= 1.0f - pan;
            else
                r *= 1.0f + pan;
        }
        out[2 * i] += l;
        out[2 * i + 1] += r;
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
}

void pk_voice_cycle(const PkInstrument *in, const int16_t *tables, float *out, int points)
{
    /* the oscillator itself, no envelope: a note whose cycle is exactly `points` frames long */
    PkInstrument flat = *in;
    flat.attack = flat.decay = flat.release = flat.repeat = 0;
    flat.sustain = 0xFF;
    flat.sweep = 0;
    PkVoice v;
    flat.lfo_target = PK_LFO_OFF;
    flat.flt_mode = PK_FILTER_OFF;
    flat.pitch_amt = 0;
    flat.pan = 0;
    flat.route_dest[0] = flat.route_dest[1] = PK_DEST_OFF;
    pk_voice_start(&v, &flat, 24, 1.0f, 44100u, tables, 24000.0f);
    if (!v.active) {
        for (int i = 0; i < points; i++)
            out[i] = 0.0f;
        return;
    }
    v.inc = 1.0f / (float)points;
    v.dph = (uint32_t)(4294967296.0f / (float)points);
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
        float y = oscillator(&v);
        if (v.crush_levels == 15) {
            y = y >= 0.0f ? 0.5f : -0.5f;
        } else if (v.crush_levels) {
            const float half = (float)(1u << (16 - v.crush_levels)) * 0.5f;
            y = pk_roundf(y * half) / half;
        }
        out[i] = y;
    }
}
