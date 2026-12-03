/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the engine. The sequencer's events start, change and release voices at their exact frames, as
 * the desktop engine's chip path does (engine/src/engine.cpp): a new note moves the sounding one to the track's
 * tail, where it fades out; 0G changes the note on the same voice; OFF releases; the gain is instrument volume x
 * column volume x level, volumes (v/FF)^2; the commands' pitch reaches the voice from a note's first sample. Each
 * track then goes through its FX (PkMix: the desktop rack's Filter, then its Drive), its channel strip (volume,
 * balance pan, mute), and sends post-fader to the delay bus (the desktop's send A: BusDelay), whose return joins the
 * master. Every parameter is the desktop's, on the same byte curves. */
#include "pocket.h"
#include "pk_math.h"

/* ---- the units (the desktop's parameter curves) ---- */

float pk_fx_cutoff_hz(uint8_t v) { return 20.0f * pk_exp2f(9.9657843f * (float)v / 255.0f); }   /* 20 .. 20000 */
float pk_fx_tone_hz(uint8_t v) { return 500.0f * pk_exp2f(5.3219281f * (float)v / 255.0f); }    /* 500 .. 20000 */
/* The delay's TIME: 20 ms .. 500 ms (the line's length) across the whole byte. (The desktop's goes on to 1000 ms,
 * 20 x 50^(v/FF); the Pocket's 500 ms took its top 40 values, so its own curve spreads the 500 ms over all of them.) */
float pk_fx_delay_ms(uint8_t v) { return 20.0f * pk_exp2f(4.6438562f * (float)v / 255.0f); }   /* 20 x 25^(v/FF) */

/* SYNC's note values, in beats, slowest to fastest: the LFO's (the desktop's kTremoloBeats) */
static const float DELAY_BEATS[12] = {4.0f, 2.0f, 1.5f, 1.0f, 0.75f, 2.0f / 3.0f, 0.5f, 1.0f / 3.0f, 0.25f,
                                      1.0f / 6.0f, 0.125f, 0.0625f};

int pk_fx_delay_note(uint8_t v) { return ((int)v * 11 * 2 + 255) / 510; }   /* the nearest of 12 */

float pk_fx_delay_time_ms(const PkMix *m, uint16_t tempo)
{
    if (!m->delay_sync)
        return pk_fx_delay_ms(m->delay_time);
    const float ms = DELAY_BEATS[pk_fx_delay_note(m->delay_time)] * 60000.0f / (float)(tempo ? tempo : 120);
    return ms < (float)PK_DELAY_MAX_MS ? ms : (float)PK_DELAY_MAX_MS;
}

static float one_pole(float hz, uint32_t rate)
{
    const float top = 0.45f * (float)rate;
    return 1.0f - pk_expf(-2.0f * PK_PI * (hz < top ? hz : top) / (float)rate);
}

/* The desktop's Filter: a state-variable filter (the Cytomic form), LOW / HIGH / BAND. */
static void filter(PkTrackVoices *tv, const PkMix *m, int t, float *x, uint32_t n, uint32_t rate)
{
    const uint8_t mode = m->filter[t];
    if (mode == PK_FILTER_OFF) {
        tv->f_set = 0;
        return;
    }
    if (!tv->f_set || tv->f_cut != m->cutoff[t] || tv->f_res != m->resonance[t]) {
        if (!tv->f_set)
            tv->ic1[0] = tv->ic1[1] = tv->ic2[0] = tv->ic2[1] = 0.0f;
        tv->f_set = 1;
        tv->f_cut = m->cutoff[t];
        tv->f_res = m->resonance[t];
        float hz = pk_fx_cutoff_hz(tv->f_cut);
        const float top = 0.45f * (float)rate;
        hz = hz < top ? hz : top;
        tv->k = 2.0f - 1.9f * (float)tv->f_res / 255.0f;
        const float g = pk_tanf(PK_PI * hz / (float)rate);
        tv->a1 = 1.0f / (1.0f + g * (g + tv->k));
        tv->a2 = g * tv->a1;
        tv->a3 = g * tv->a2;
    }
    const float k = tv->k, a1 = tv->a1, a2 = tv->a2, a3 = tv->a3;
    for (uint32_t i = 0; i < 2u * n; i++) {
        const int c = (int)(i & 1u);
        const float in = x[i], s1 = tv->ic1[c], s2 = tv->ic2[c];
        const float v3 = in - s2;
        const float v1 = a1 * s1 + a2 * v3;
        const float v2 = s2 + a2 * s1 + a3 * v3;
        tv->ic1[c] = 2.0f * v1 - s1;
        tv->ic2[c] = 2.0f * v2 - s2;
        x[i] = mode == PK_FILTER_LOW ? v2 : mode == PK_FILTER_HIGH ? in - k * v1 - v2 : k * v1;
    }
}

/* The desktop's Drive: tanh at 0..36 dB, a one-pole tone after it, then the dry and wet mixed and the output. */
float pk_fx_drive_out(uint8_t v) { return pk_exp2f((-24.0f + 24.0f * (float)v / 255.0f) * 0.16609640f); }
static void drive(PkTrackVoices *tv, const PkMix *m, int t, float *x, uint32_t n, uint32_t rate)
{
    if (m->drive[t] == 0) {
        tv->d_set = 0;
        return;
    }
    if (!tv->d_set || tv->d_amt != m->drive[t] || tv->d_tone != m->tone[t] || tv->d_mix != m->drive_mix[t] ||
        tv->d_out != m->drive_out[t]) {
        if (!tv->d_set)
            tv->drive_lp[0] = tv->drive_lp[1] = 0.0f;
        tv->d_set = 1;
        tv->d_amt = m->drive[t];
        tv->d_tone = m->tone[t];
        tv->d_mix = m->drive_mix[t];
        tv->d_out = m->drive_out[t];
        tv->drive_wet = (float)tv->d_mix / 255.0f;
        tv->drive_gain_out = pk_fx_drive_out(tv->d_out);
        tv->drive_gain = pk_exp2f(36.0f * (float)tv->d_amt / 255.0f * 0.16609640f);   /* 10^(dB / 20) */
        tv->drive_coef = one_pole(pk_fx_tone_hz(tv->d_tone), rate);
    }
    const float g = tv->drive_gain, coef = tv->drive_coef, wet = tv->drive_wet, out = tv->drive_gain_out;
    for (uint32_t i = 0; i < 2u * n; i++) {
        const int c = (int)(i & 1u);
        const float dry = x[i];
        tv->drive_lp[c] += coef * (pk_tanhf(dry * g) - tv->drive_lp[c]);
        x[i] = (dry * (1.0f - wet) + tv->drive_lp[c] * wet) * out;
    }
}

/* The delay line holds 16-bit frames at half scale (headroom for feedback). */
#define LINE_SCALE 16384.0f
static inline int16_t to_line(float v)
{
    v *= LINE_SCALE;
    v = v > 32767.0f ? 32767.0f : v < -32768.0f ? -32768.0f : v;
    return (int16_t)(v < 0.0f ? v - 0.5f : v + 0.5f);
}

void pk_engine_set_delay(PkEngine *e, int16_t *line, uint32_t frames)
{
    PkDelay *d = &e->delay;
    pk_zero(d, sizeof *d);
    if (!line || frames < 4)
        return;
    d->line = line;
    d->size = frames;
    d->quiet = frames;                  /* zeroed below */
    d->filled = frames;
    for (uint32_t i = 0; i < 2u * frames; i++)
        line[i] = 0;
}

/* The desktop's BusDelay: the bus into a line, read back with linear interpolation, a one-pole tone in the feedback,
 * the wet returned at RETURN's (v/FF)^2. Adds the return to mix. */
static void delay_bus(PkDelay *d, const PkMix *m, uint16_t tempo, const float *bus, int fed, float *mix, uint32_t n,
                      uint32_t rate)
{
    if (!d->line)
        return;
    /* nothing in the line, its tone settled and nothing coming: the frames would be silence, so skip them */
    if (!fed && d->quiet >= d->size && d->lowpass[0] == 0.0f && d->lowpass[1] == 0.0f) {
        d->set = 0;                              /* (woken again: straight to its time, there is nothing to bend) */
        return;
    }
    if (!d->set || d->f != m->delay_feedback || d->tn != m->delay_tone || d->r != m->delay_return) {
        d->f = m->delay_feedback;
        d->tn = m->delay_tone;
        d->r = m->delay_return;
        d->feedback = 0.95f * (float)d->f / 255.0f;
        d->coef = one_pole(pk_fx_tone_hz(d->tn), rate);
        d->ret = pk_volume_gain(d->r);
    }
    float target = pk_fx_delay_time_ms(m, tempo) * (float)rate / 1000.0f;
    const float top = (float)(d->size - 2u);
    target = target < 1.0f ? 1.0f : target > top ? top : target;
    if (!d->set)
        d->time_frames = target;
    d->t = m->delay_time;
    d->set = 1;
    /* a new time glides as a tape delay's would: toward it in about 60 ms, never faster than a quarter of the
     * playback speed (the echoes bend in pitch a little; a jump would chirp) */
    const float follow = 1.0f / (0.06f * (float)rate), fastest = 0.25f, slowest = 1.0f / 256.0f;
    const uint32_t size = d->size;
    for (uint32_t i = 0; i < n; i++) {
        const float gap = target - d->time_frames;
        float step = gap * follow;
        step = step > fastest ? fastest : step < -fastest ? -fastest : step;
        if (step < slowest && step > -slowest)                     /* the last frame or two: steadily, and there */
            step = gap > slowest ? slowest : gap < -slowest ? -slowest : gap;
        d->time_frames += step;
        const float del = d->time_frames;
        const uint32_t k = (uint32_t)del;
        const float f = del - (float)k;
        const uint32_t i0 = d->pos >= k ? d->pos - k : d->pos + size - k;   /* k <= size - 2 */
        const uint32_t i1 = i0 ? i0 - 1u : size - 1u;
        float wet[2];
        for (int c = 0; c < 2; c++) {
            /* k frames ago, and k + 1: written since the line was emptied, or silence */
            const float a = k <= d->filled ? (float)d->line[2u * i0 + (uint32_t)c] / LINE_SCALE : 0.0f;
            const float b = k < d->filled ? (float)d->line[2u * i1 + (uint32_t)c] / LINE_SCALE : 0.0f;
            wet[c] = a + (b - a) * f;
            d->lowpass[c] += d->coef * (wet[c] - d->lowpass[c]);
        }
        const int16_t wl = to_line(bus[2u * i] + d->feedback * d->lowpass[0]);
        const int16_t wr = to_line(bus[2u * i + 1u] + d->feedback * d->lowpass[1]);
        d->line[2u * d->pos] = wl;
        d->line[2u * d->pos + 1u] = wr;
        d->quiet = (wl | wr) ? 0u : d->quiet + 1u;
        d->filled += d->filled < size ? 1u : 0u;
        d->pos = d->pos + 1u == size ? 0u : d->pos + 1u;
        mix[2u * i] += wet[0] * d->ret;
        mix[2u * i + 1u] += wet[1] * d->ret;
    }
}

void pk_strip_gains(uint8_t v, uint8_t p, float *left, float *right)
{
    const float g = pk_volume_gain(v);
    /* the desktop's panGains: a balance, the centre (80) unity both sides */
    if (p <= 0x80) {
        *left = g;
        *right = g * (float)p / 128.0f;
    } else {
        *left = g * (float)(0xFF - p) / 127.0f;
        *right = g;
    }
}

void pk_engine_init(PkEngine *e, uint32_t rate, const int16_t *tables)
{
    pk_zero(e, sizeof *e);
    e->rate = rate;
    e->tables = tables;
    for (int t = 0; t < PK_TRACKS; t++) {
        e->tracks[t].level = 0xFF;
        e->tracks[t].column_gain = 1.0f;
        pk_strip_gains(0xC0, 0x80, &e->tracks[t].gain_l, &e->tracks[t].gain_r);
    }
    pk_seq_init(&e->seq, rate);
}

/* MIDI OUT: a note let go, and one sent (its number 12 above ours: A-4 is 57 here, 69 there). `level` 0..1 is its velocity */
static void midi_off(const PkEngine *e, uint8_t *held, uint8_t channel)
{
    if (*held && e->midi)
        e->midi(0x08u | (uint32_t)(0x80u | channel) << 8 | (uint32_t)(*held - 1u) << 16);
    *held = 0;
}

static void midi_on(const PkEngine *e, const PkInstrument *in, uint8_t note, float level, uint8_t *held, uint8_t *channel)
{
    midi_off(e, held, *channel);
    const uint32_t n = note + 12u, v = (uint32_t)(127.0f * level + 0.5f);
    if (n > 127u || !v || !e->midi)
        return;
    *channel = in->engine[PK_MO_CHANNEL] & 15u;
    *held = (uint8_t)(n + 1u);
    e->midi(0x09u | (uint32_t)(0x90u | *channel) << 8 | n << 16 | (v < 127u ? v : 127u) << 24);
}

void pk_engine_panic(PkEngine *e)
{
    for (int t = 0; t < PK_TRACKS; t++)
        midi_off(e, &e->tracks[t].midi, e->tracks[t].midi_channel);
    midi_off(e, &e->keys_midi, e->keys_channel);
    for (int t = 0; t < PK_TRACKS; t++) {
        for (int k = 0; k < 2; k++) {
            PkVoice *const v = &e->tracks[t].voice[k];
            v->active = 0;
            v->pop[0] = v->pop[1] = 0.0f;
        }
        e->tracks[t].send = 0.0f;
        e->tracks[t].f_set = e->tracks[t].d_set = 0;   /* the filter and drive start from rest */
    }
    e->keys.active = 0;
    e->keys.pop[0] = e->keys.pop[1] = 0.0f;
    /* the delay: emptied in O(1) (a 500 ms line is too much to clear in the audio interrupt) */
    PkDelay *d = &e->delay;
    d->filled = 0;
    d->quiet = d->size;
    d->lowpass[0] = d->lowpass[1] = 0.0f;
}

void pk_engine_overload(PkEngine *e)
{
    e->lean = 10u * e->rate;
    for (int t = 0; t < PK_TRACKS; t++)
        for (int k = 0; k < 2; k++)
            if (pk_voice_releasing(&e->tracks[t].voice[k]))
                pk_voice_cut(&e->tracks[t].voice[k]);
}

static float level_gain(uint8_t level) { return level == 0xFF ? 1.0f : (float)level / 255.0f; }

void pk_engine_key(PkEngine *e, const PkSong *s, int track, uint8_t instrument, uint8_t note)
{
    if (track < 0 || track >= PK_TRACKS || instrument >= PK_INSTRUMENTS || note >= PK_NOTES)
        return;
    const PkInstrument *const in = &s->instruments[instrument];
    e->keys_track = (uint8_t)track;
    e->keys_instrument = instrument;
    midi_off(e, &e->keys_midi, e->keys_channel);
    if (in->type == PK_MIDI)
        midi_on(e, in, note, (float)in->volume / 255.0f, &e->keys_midi, &e->keys_channel);
    pk_voice_restart(&e->keys, in, note, pk_volume_gain(in->volume), e->rate, e->tables,
                     (float)e->rate * 60.0f / (float)(s->tempo ? s->tempo : 120));
}

void pk_engine_key_release(PkEngine *e)
{
    midi_off(e, &e->keys_midi, e->keys_channel);
    pk_voice_let_go(&e->keys);
}

int pk_engine_position(const PkEngine *e, uint8_t instrument)
{
    if (e->keys_instrument == instrument && pk_voice_position(&e->keys) >= 0)
        return pk_voice_position(&e->keys);              /* (the keys' first) */
    for (int t = 0; t < PK_TRACKS; t++) {
        const PkTrackVoices *const tv = &e->tracks[t];
        const PkVoice *const v = &tv->voice[tv->main];
        if (tv->instrument == instrument && pk_voice_position(v) >= 0)
            return pk_voice_position(v);
    }
    return -1;
}

static void apply(PkEngine *e, const PkSong *s, const PkEvent *ev)
{
    PkTrackVoices *tv = &e->tracks[ev->track];
    PkVoice *main = &tv->voice[tv->main];
    switch (ev->action) {
    case PK_ACT_ON:
        midi_off(e, &tv->midi, tv->midi_channel);
        if (ev->instrument < PK_INSTRUMENTS && s->instruments[ev->instrument].type == PK_MIDI && !(s->mix.mute & (1u << ev->track)))
            midi_on(e, &s->instruments[ev->instrument], ev->note,
                    (float)s->instruments[ev->instrument].volume / 255.0f * (ev->has_volume ? (float)ev->volume / 255.0f : 1.0f) *
                        (float)ev->level / 255.0f, &tv->midi, &tv->midi_channel);
        if (ev->legato && main->active && !pk_voice_releasing(main) && !pk_voice_silent(main) && main->type != PK_DRUMS) {
            pk_voice_set_note(main, ev->note);     /* 0G: the same voice, the new note */
            if (ev->has_volume)
                tv->column_gain = pk_volume_gain(ev->volume);
            break;
        }
        if (ev->instrument < PK_INSTRUMENTS && s->instruments[ev->instrument].type == PK_DRUMS) {
            const int drum = pk_drum_of(&s->instruments[ev->instrument], ev->note);
            for (int k = 0; k < 2 && (drum == PK_DR_HAT || drum == PK_DR_OPEN); k++)   /* a hat cuts the open one */
                if (tv->voice[k].type == PK_DRUMS && tv->voice[k].dr_drum == PK_DR_OPEN)
                    pk_voice_cut(&tv->voice[k]);
        }
        if (main->active) {                      /* the old note becomes the tail and fades: no click */
            tv->main ^= 1u;
            if (e->lean)
                pk_voice_cut(main);
            else
                pk_voice_let_go(main);               /* (a drum rings on) */
            main = &tv->voice[tv->main];
        }
        if (ev->instrument >= PK_INSTRUMENTS) {
            pk_voice_restart(main, 0, 0, 0.0f, e->rate, 0, 0.0f);
            break;                               /* no instrument chosen yet: silence */
        }
        {
            const PkInstrument *in = &s->instruments[ev->instrument];
            if (ev->has_volume || !ev->legato)       /* (a glide's: the line's own volume goes on) */
                tv->column_gain = ev->has_volume ? pk_volume_gain(ev->volume) : 1.0f;
            tv->level = ev->level;
            tv->instrument = ev->instrument;
            tv->instrument_gain = pk_volume_gain(in->volume);
            pk_voice_restart(main, in, ev->note, tv->instrument_gain * tv->column_gain * level_gain(ev->level),
                             e->rate, e->tables, (float)e->rate * 60.0f / (float)(s->tempo ? s->tempo : 120));
        }
        break;
    case PK_ACT_OFF:
        midi_off(e, &tv->midi, tv->midi_channel);
        pk_voice_release(main);
        return;
    default:
        if (ev->has_volume)
            tv->column_gain = pk_volume_gain(ev->volume);
        break;
    }
    if (!main->active)
        return;
    pk_voice_set_pitch(main, (float)ev->pitch / 16.0f);
    if (ev->action == PK_ACT_NONE || ev->legato) {
        if (ev->has_volume || ev->level != tv->level) {
            tv->level = ev->level;
            pk_voice_set_gain(main, tv->instrument_gain * tv->column_gain * level_gain(ev->level));
        }
    }
}

static void render_voices(PkEngine *e, float *mix, uint32_t frames, int track)
{
    pk_voice_render(&e->tracks[track].voice[0], mix, frames);
    pk_voice_render(&e->tracks[track].voice[1], mix, frames);
}

void pk_engine_render(PkEngine *e, const PkSong *s, float *out, uint32_t frames)
{
    const float master = pk_volume_gain(s->mix.master);
    while (frames) {
        const uint32_t n = frames < PK_ENGINE_BLOCK ? frames : PK_ENGINE_BLOCK;
        const int count = pk_seq_advance(&e->seq, s, n, e->events, PK_ENGINE_EVENTS);
        for (uint32_t i = 0; i < 2u * n; i++)
            e->mix[i] = e->bus[i] = 0.0f;
        int fed = 0;
        for (int t = 0; t < PK_TRACKS; t++) {
            PkTrackVoices *tv = &e->tracks[t];
            for (uint32_t i = 0; i < 2u * n; i++)
                e->track[i] = 0.0f;
            int keys = e->keys_track == t && (e->keys.active || e->keys.pop[0] != 0.0f || e->keys.pop[1] != 0.0f);
            if (keys && (s->mix.mute & (1u << t))) {     /* a muted track: what is played by hand is heard, as it is */
                float l, r;
                pk_strip_gains(s->mix.volume[t], s->mix.pan[t], &l, &r);
                pk_voice_render(&e->keys, e->track, n);
                for (uint32_t i = 0; i < n; i++) {
                    e->mix[2u * i] += e->track[2u * i] * l;
                    e->mix[2u * i + 1u] += e->track[2u * i + 1u] * r;
                    e->track[2u * i] = e->track[2u * i + 1u] = 0.0f;
                }
                keys = 0;
            }
            /* each of this track's events at its frame: the voices render up to it, then it applies */
            uint32_t at = 0;
            int sounds = tv->voice[0].active || tv->voice[1].active || keys;
            for (int k = 0; k < count; k++) {
                if (e->events[k].track != t)
                    continue;
                const uint32_t f = e->events[k].frame;
                if (f > at) {
                    render_voices(e, e->track + 2u * at, f - at, t);
                    at = f;
                }
                apply(e, s, &e->events[k]);
                sounds = sounds || tv->voice[0].active || tv->voice[1].active;
            }
            if (!sounds && s->mix.filter[t] == PK_FILTER_OFF && s->mix.drive[t] == 0) {
                /* silence, with nothing left to ring: straight to where the block would end */
                pk_strip_gains(s->mix.volume[t], s->mix.pan[t], &tv->gain_l, &tv->gain_r);
                if (s->mix.mute & (1u << t))
                    tv->gain_l = tv->gain_r = 0.0f;
                tv->send = pk_volume_gain(s->mix.send[t]);
                tv->f_set = tv->d_set = 0;
                continue;
            }
            if (at < n)
                render_voices(e, e->track + 2u * at, n - at, t);
            if (keys)
                pk_voice_render(&e->keys, e->track, n);
            filter(tv, &s->mix, t, e->track, n, e->rate);
            drive(tv, &s->mix, t, e->track, n, e->rate);
            /* the strip, gliding over the block to the mixer's gains (no zipper as they change) */
            float to_l, to_r;
            pk_strip_gains(s->mix.volume[t], s->mix.pan[t], &to_l, &to_r);
            if (s->mix.mute & (1u << t))
                to_l = to_r = 0.0f;
            const float to_send = pk_volume_gain(s->mix.send[t]);
            const float dl = (to_l - tv->gain_l) / (float)n, dr = (to_r - tv->gain_r) / (float)n;
            const float ds = (to_send - tv->send) / (float)n;
            const int sends = e->delay.line && (to_send > 0.0f || tv->send > 0.0f);
            fed |= sends;
            float peak = 0.0f;
            for (uint32_t i = 0; i < n; i++) {
                tv->gain_l += dl;
                tv->gain_r += dr;
                const float l = e->track[2u * i] * tv->gain_l, r = e->track[2u * i + 1u] * tv->gain_r;
                e->mix[2u * i] += l;
                e->mix[2u * i + 1u] += r;
                if (sends) {                             /* post-fader */
                    tv->send += ds;
                    e->bus[2u * i] += l * tv->send;
                    e->bus[2u * i + 1u] += r * tv->send;
                }
                const float a = (l < 0.0f ? -l : l) > (r < 0.0f ? -r : r) ? (l < 0.0f ? -l : l) : (r < 0.0f ? -r : r);
                peak = a > peak ? a : peak;
            }
            tv->gain_l = to_l;
            tv->gain_r = to_r;
            tv->send = to_send;
            const int p = (int)(peak * 255.0f * 2.0f);   /* a voice peaks at 0.5: full is 255 */
            const uint8_t pk = (uint8_t)(p > 255 ? 255 : p);
            if (pk > e->peak[t])
                e->peak[t] = pk;
        }
        e->lean = e->lean > n ? e->lean - n : 0;
        delay_bus(&e->delay, &s->mix, s->tempo, e->bus, fed, e->mix, n, e->rate);
        for (uint32_t i = 0; i < 2u * n; i++)
            out[i] = e->mix[i] * master;
        out += 2u * n;
        frames -= n;
    }
}
