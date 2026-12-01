/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the empty song and default instruments. */
#include "pocket.h"

void pk_song_clear(PkSong *s)
{
    uint8_t *p = (uint8_t *)s;
    for (uint32_t i = 0; i < sizeof *s; i++)
        p[i] = 0;
    s->tempo = PK_DEFAULT_TEMPO;
    for (int r = 0; r < PK_ROWS; r++)
        for (int t = 0; t < PK_TRACKS; t++)
            s->rows[r][t] = PK_EMPTY;
    for (int c = 0; c < PK_CHAINS; c++)
        for (int i = 0; i < PK_STEPS; i++)
            s->chains[c].steps[i].phrase = PK_EMPTY;
    for (int p2 = 0; p2 < PK_PHRASES; p2++)
        for (int i = 0; i < PK_STEPS; i++) {
            s->phrases[p2].steps[i].note = PK_NOTE_EMPTY;
            s->phrases[p2].steps[i].instrument = PK_EMPTY;
        }
}

PkInstrument pk_instrument(uint8_t type, const char *name)
{
    PkInstrument in = {0};
    in.type = type;
    in.volume = 0xC0;
    in.shape = type == PK_PULSE ? 0x80 : 0;
    in.sustain = 0xFF;
    for (int i = 0; i < PK_NAME && name && name[i]; i++)
        in.name[i] = name[i];
    return in;
}

/* The demo: lead, bass, hat and pad at 140 BPM, each chain twice, the second time a fifth up. */
void pk_song_demo(PkSong *s)
{
    static const uint8_t lead[16] = {72, PK_NOTE_EMPTY, 75, PK_NOTE_EMPTY, 79, PK_NOTE_EMPTY, 77, 75,
                                     PK_NOTE_EMPTY, 72, PK_NOTE_EMPTY, 70, 72, PK_NOTE_EMPTY, PK_NOTE_OFF, PK_NOTE_EMPTY};
    static const uint8_t bass[16] = {36, PK_NOTE_EMPTY, PK_NOTE_EMPTY, 36, PK_NOTE_EMPTY, PK_NOTE_EMPTY, 43,
                                     PK_NOTE_EMPTY, 34, PK_NOTE_EMPTY, PK_NOTE_EMPTY, 34, PK_NOTE_EMPTY, 41,
                                     PK_NOTE_EMPTY, 43};
    pk_song_clear(s);
    s->tempo = 140;
    s->instruments[0] = pk_instrument(PK_PULSE, "LEAD");
    s->instruments[0].shape = 0x40;
    s->instruments[0].decay = 0x50;
    s->instruments[0].sustain = 0xA0;
    s->instruments[1] = pk_instrument(PK_PULSE, "BASS");
    s->instruments[2] = pk_instrument(PK_NOISE, "HAT");
    s->instruments[2].shape = PK_NOISE_SHORT;
    s->instruments[2].decay = 0x18;
    s->instruments[2].sustain = 0x00;
    s->instruments[2].volume = 0x90;
    s->instruments[3] = pk_instrument(PK_WAVE, "PAD");
    s->instruments[3].shape = 1;
    s->instruments[3].attack = 0x40;
    s->instruments[3].release = 0x60;
    s->instruments[3].volume = 0x80;
    for (int i = 0; i < 16; i++) {
        s->phrases[0].steps[i].note = lead[i];
        s->phrases[1].steps[i].note = bass[i];
        s->phrases[2].steps[i].note = (i & 1) ? PK_NOTE_EMPTY : 72;
    }
    s->phrases[0].steps[0].instrument = 0;
    s->phrases[1].steps[0].instrument = 1;
    s->phrases[2].steps[0].instrument = 2;
    s->phrases[3].steps[0].note = 55;
    s->phrases[3].steps[0].instrument = 3;
    s->phrases[3].steps[8].note = PK_NOTE_OFF;
    s->chains[0].steps[0].phrase = 0;            /* each part, then again a fifth up */
    s->chains[0].steps[1].phrase = 0;
    s->chains[0].steps[1].transpose = 7;
    s->chains[1].steps[0].phrase = 1;
    s->chains[1].steps[1].phrase = 1;
    s->chains[1].steps[1].transpose = 7;
    s->chains[2].steps[0].phrase = 2;
    s->chains[3].steps[0].phrase = 3;
    s->chains[3].steps[1].phrase = 3;
    s->chains[3].steps[1].transpose = 7;
    for (int t = 0; t < 4; t++)
        s->rows[0][t] = (uint8_t)t;
}
