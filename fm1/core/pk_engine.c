/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the engine. The sequencer's events start and release voices at their exact frames, as the
 * desktop engine's chip path does (engine/src/engine.cpp): a new note moves the sounding one to the track's tail,
 * where it fades out in 5 ms; OFF releases; the gain is instrument volume x column volume, both (v/FF)^2. Each
 * track at the desktop's default channel strip: volume C0, centre (unity both sides). */
#include "pocket.h"

void pk_engine_init(PkEngine *e, uint32_t rate, const int16_t *tables)
{
    pk_zero(e, sizeof *e);
    e->rate = rate;
    e->tables = tables;
    e->track_gain = pk_volume_gain(0xC0);
    pk_seq_init(&e->seq, rate);
}

void pk_engine_panic(PkEngine *e)
{
    for (int t = 0; t < PK_TRACKS; t++) {
        e->tracks[t].voice[0].active = 0;
        e->tracks[t].voice[1].active = 0;
    }
}

static void apply(PkEngine *e, const PkSong *s, const PkEvent *ev)
{
    PkTrackVoices *tv = &e->tracks[ev->track];
    PkVoice *main = &tv->voice[tv->main];
    if (ev->action == PK_ACT_ON) {
        if (main->active) {                      /* the old note becomes the tail and fades: no click */
            tv->main ^= 1u;
            pk_voice_release(main);
            main = &tv->voice[tv->main];
        }
        main->active = 0;
        if (ev->instrument >= PK_INSTRUMENTS)
            return;                              /* no instrument chosen yet: silence */
        const PkInstrument *in = &s->instruments[ev->instrument];
        const float column = ev->has_volume ? pk_volume_gain(ev->volume) : 1.0f;
        pk_voice_start(main, in, ev->note, pk_volume_gain(in->volume) * column, e->rate, e->tables);
    } else if (ev->action == PK_ACT_OFF) {
        pk_voice_release(main);
    }
}

static void render_voices(PkEngine *e, float *mix, uint32_t frames)
{
    for (int t = 0; t < PK_TRACKS; t++) {
        pk_voice_render(&e->tracks[t].voice[0], mix, frames);
        pk_voice_render(&e->tracks[t].voice[1], mix, frames);
    }
}

void pk_engine_render(PkEngine *e, const PkSong *s, float *out, uint32_t frames)
{
    while (frames) {
        const uint32_t n = frames < PK_ENGINE_BLOCK ? frames : PK_ENGINE_BLOCK;
        const int count = pk_seq_advance(&e->seq, s, n, e->events, PK_ENGINE_EVENTS);
        for (uint32_t i = 0; i < 2u * n; i++)
            e->mix[i] = 0.0f;
        /* each event at its frame: the voices render up to it, then it applies */
        uint32_t at = 0;
        for (int k = 0; k < count; k++) {
            const uint32_t f = e->events[k].frame;
            if (f > at) {
                render_voices(e, e->mix + 2u * at, f - at);
                at = f;
            }
            apply(e, s, &e->events[k]);
        }
        if (at < n)
            render_voices(e, e->mix + 2u * at, n - at);
        for (uint32_t i = 0; i < 2u * n; i++)
            out[i] = e->mix[i] * e->track_gain;
        out += 2u * n;
        frames -= n;
    }
}
