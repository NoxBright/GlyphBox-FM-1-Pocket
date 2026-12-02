/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the chip voices and the envelope, the desktop's (engine/src/synth/chip_voice.cpp,
 * engine/include/tracker/engine/synth/envelope.hpp, engine/src/synth/wave_tables.cpp) in single precision. */
#include "pocket.h"

/* ---- small maths: no libm (the FM-1's build has none it may call from the audio path) ---- */
#define PK_PI 3.14159265358979f

static float pk_floorf(float x)
{
    const float t = (float)(int32_t)x;
    return t > x ? t - 1.0f : t;
}

static float pk_roundf(float x) { return x >= 0.0f ? pk_floorf(x + 0.5f) : -pk_floorf(-x + 0.5f); }

/* 2^x, |x| < 126: the integer part by the exponent bits, the fraction by a polynomial (rel. error < 2e-7). */
static float pk_exp2f(float x)
{
    const float fl = pk_floorf(x);
    const float f = x - fl;
    const float p = 1.0f + f * (0.69314718f + f * (0.24022650f + f * (0.05550411f + f * (0.00961813f +
                     f * (0.00133336f + f * (0.00015404f + f * 0.00001525f))))));
    union { float f; uint32_t u; } b;
    b.u = (uint32_t)((int32_t)fl + 127) << 23;
    return p * b.f;
}

static float pk_expf(float x) { return pk_exp2f(x * 1.44269504f); }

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

static void env_start(PkEnvelope *e, const PkInstrument *in, uint32_t rate)
{
    const float r = (float)rate;
    e->sustain = in->sustain == 0xFF ? 1.0f : (float)in->sustain / 255.0f;
    e->attack_step = in->attack == 0 ? 0.0f : 1.0f / maxf(1.0f, env_seconds(in->attack) * r);
    const float decay_s = in->decay != 0 ? env_seconds(in->decay) : in->attack != 0 ? DECLICK_SECONDS : 0.0f;
    e->decay_step = decay_s <= 0.0f || e->sustain >= 1.0f ? 0.0f : (1.0f - e->sustain) / maxf(1.0f, decay_s * r);
    e->release_frames = in->release == 0 ? 0.0f : maxf(1.0f, env_seconds(in->release) * r);
    e->release_step = 0.0f;
    e->repeat = (uint8_t)(in->repeat && e->decay_step > 0.0f);
    e->repeat_step = !e->repeat ? 0.0f : e->attack_step > 0.0f ? e->attack_step : 1.0f / maxf(1.0f, DECLICK_SECONDS * r);
    e->stage = in->attack != 0 ? ENV_ATTACK : e->decay_step > 0.0f ? ENV_DECAY : ENV_SUSTAIN;
    e->level = in->attack == 0 ? 1.0f : 0.0f;
    if (e->stage == ENV_SUSTAIN)
        e->level = e->sustain;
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
    const float semis = v->note + v->pitch + v->sweep;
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

void pk_voice_start(PkVoice *v, const PkInstrument *in, uint8_t note, float gain, uint32_t rate,
                    const int16_t *tables)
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
}

void pk_voice_release(PkVoice *v)
{
    if (!v->active || v->env.stage == ENV_RELEASE || v->fade_step > 0.0f)
        return;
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

void pk_voice_render(PkVoice *v, float *out, unsigned frames)
{
    if (!v->active)
        return;
    for (unsigned i = 0; i < frames; i++) {
        /* every 16th frame of the note, whatever the blocks: the same sound in any block size */
        const int every16 = (v->tick16++ & 15u) == 0;
        if (v->sweep_per_frame != 0.0f) {
            v->sweep += v->sweep_per_frame;
            if (every16)
                update_increment(v);
        }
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
        const float s = y * v->gain * v->fade * env * LEVEL;
        out[2 * i] += s;
        out[2 * i + 1] += s;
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
    pk_voice_start(&v, &flat, 24, 1.0f, 44100u, tables);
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
