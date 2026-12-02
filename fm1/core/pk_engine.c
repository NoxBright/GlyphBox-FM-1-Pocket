/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the engine. The sequencer's events start, change and release voices at their exact frames, as
 * the desktop engine's chip path does (engine/src/engine.cpp): a new note moves the sounding one to the track's
 * tail, where it fades out; 0G changes the note on the same voice; OFF releases; the gain is instrument volume x
 * column volume x level, volumes (v/FF)^2; the commands' pitch reaches the voice from a note's first sample. Each
 * track then goes through its channel strip (PkMix: volume, balance pan, mute), and the master. */
#include "pocket.h"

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
        pk_strip_gains(0xC0, 0x80, &e->tracks[t].gain_l, &e->tracks[t].gain_r);
    }
    pk_seq_init(&e->seq, rate);
}

void pk_engine_panic(PkEngine *e)
{
    for (int t = 0; t < PK_TRACKS; t++) {
        e->tracks[t].voice[0].active = 0;
        e->tracks[t].voice[1].active = 0;
    }
}

static float level_gain(uint8_t level) { return level == 0xFF ? 1.0f : (float)level / 255.0f; }

static void apply(PkEngine *e, const PkSong *s, const PkEvent *ev)
{
    PkTrackVoices *tv = &e->tracks[ev->track];
    PkVoice *main = &tv->voice[tv->main];
    switch (ev->action) {
    case PK_ACT_ON:
        if (ev->legato && main->active && !pk_voice_releasing(main)) {
            pk_voice_set_note(main, ev->note);     /* 0G: the same voice, the new note */
            if (ev->has_volume)
                tv->column_gain = pk_volume_gain(ev->volume);
            break;
        }
        if (main->active) {                      /* the old note becomes the tail and fades: no click */
            tv->main ^= 1u;
            pk_voice_release(main);
            main = &tv->voice[tv->main];
        }
        main->active = 0;
        if (ev->instrument >= PK_INSTRUMENTS)
            break;                               /* no instrument chosen yet: silence */
        {
            const PkInstrument *in = &s->instruments[ev->instrument];
            tv->column_gain = ev->has_volume ? pk_volume_gain(ev->volume) : 1.0f;
            tv->level = ev->level;
            tv->instrument_gain = pk_volume_gain(in->volume);
            pk_voice_start(main, in, ev->note, tv->instrument_gain * tv->column_gain * level_gain(ev->level),
                           e->rate, e->tables);
        }
        break;
    case PK_ACT_OFF:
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
            e->mix[i] = 0.0f;
        for (int t = 0; t < PK_TRACKS; t++) {
            PkTrackVoices *tv = &e->tracks[t];
            for (uint32_t i = 0; i < 2u * n; i++)
                e->track[i] = 0.0f;
            /* each of this track's events at its frame: the voices render up to it, then it applies */
            uint32_t at = 0;
            for (int k = 0; k < count; k++) {
                if (e->events[k].track != t)
                    continue;
                const uint32_t f = e->events[k].frame;
                if (f > at) {
                    render_voices(e, e->track + 2u * at, f - at, t);
                    at = f;
                }
                apply(e, s, &e->events[k]);
            }
            if (at < n)
                render_voices(e, e->track + 2u * at, n - at, t);
            /* the strip, gliding over the block to the mixer's gains (no zipper as they change) */
            float to_l, to_r;
            pk_strip_gains(s->mix.volume[t], s->mix.pan[t], &to_l, &to_r);
            if (s->mix.mute & (1u << t))
                to_l = to_r = 0.0f;
            const float dl = (to_l - tv->gain_l) / (float)n, dr = (to_r - tv->gain_r) / (float)n;
            float peak = 0.0f;
            for (uint32_t i = 0; i < n; i++) {
                tv->gain_l += dl;
                tv->gain_r += dr;
                const float l = e->track[2u * i] * tv->gain_l, r = e->track[2u * i + 1u] * tv->gain_r;
                e->mix[2u * i] += l;
                e->mix[2u * i + 1u] += r;
                const float a = (l < 0.0f ? -l : l) > (r < 0.0f ? -r : r) ? (l < 0.0f ? -l : l) : (r < 0.0f ? -r : r);
                peak = a > peak ? a : peak;
            }
            tv->gain_l = to_l;
            tv->gain_r = to_r;
            const int p = (int)(peak * 255.0f * 2.0f);   /* a voice peaks at 0.5: full is 255 */
            const uint8_t pk = (uint8_t)(p > 255 ? 255 : p);
            if (pk > e->peak[t])
                e->peak[t] = pk;
        }
        for (uint32_t i = 0; i < 2u * n; i++)
            out[i] = e->mix[i] * master;
        out += 2u * n;
        frames -= n;
    }
}
