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
