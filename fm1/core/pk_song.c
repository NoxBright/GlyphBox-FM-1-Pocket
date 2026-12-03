/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the empty song, default instruments, the commands' names, the demo. */
#include "pocket.h"

const uint8_t PK_COMMAND_ORDER[PK_COMMANDS] = {
    PK_CMD_NONE, PK_CMD_ARPEGGIO, PK_CMD_CUT, PK_CMD_SLIDE_DOWN, PK_CMD_GLIDE, PK_CMD_FADE_IN, PK_CMD_FADE_OUT,
    PK_CMD_DELAY, PK_CMD_RETRIGGER, PK_CMD_TREMOLO, PK_CMD_SLIDE_UP, PK_CMD_VIBRATO, PK_CMD_KILL, PK_CMD_CHANCE,
};

const char *pk_command_code(uint8_t cmd)
{
    static const char *const codes[] = {"--", "0A", "0U", "0D", "0G", "0V", "0I", "0O", "0T", "0C", "0Q", "0R", "0Y", "0X"};
    return cmd < sizeof codes / sizeof codes[0] ? codes[cmd] : "??";
}

const char *pk_command_name(uint8_t cmd)
{
    static const char *const names[] = {"",         "ARPEGGIO", "SLIDE UP", "SLIDE DOWN", "GLIDE",
                                        "VIBRATO",  "FADE IN",  "FADE OUT", "TREMOLO",    "CUT",
                                        "DELAY",    "RETRIGGER", "CHANCE",  "KILL"};
    return cmd < sizeof names / sizeof names[0] ? names[cmd] : "";
}

void pk_song_clear(PkSong *s)
{
    pk_zero(s, sizeof *s);
    s->tempo = PK_DEFAULT_TEMPO;
    s->seed = 0x00C0FFEEu;                       /* the desktop's default */
    for (int r = 0; r < PK_ROWS; r++)
        for (int t = 0; t < PK_TRACKS; t++)
            s->rows[r][t] = PK_EMPTY;
    for (int p = 0; p < PK_PHRASES; p++)
        for (int i = 0; i < PK_STEPS; i++) {
            s->phrases[p].steps[i].note = PK_NOTE_EMPTY;
            s->phrases[p].steps[i].instrument = PK_EMPTY;
        }
    for (int t = 0; t < PK_TRACKS; t++) {
        s->mix.volume[t] = 0xC0;
        s->mix.pan[t] = 0x80;
        s->mix.filter[t] = PK_FILTER_OFF;          /* the desktop rack's defaults */
        s->mix.cutoff[t] = 0xFF;
        s->mix.resonance[t] = 0x20;
        s->mix.tone[t] = 0xFF;
        s->mix.drive_mix[t] = 0xFF;
        s->mix.drive_out[t] = 0xC0;
    }
    s->mix.master = 0xFF;
    s->mix.delay_time = 0xC8;                    /* 250 ms */
    s->mix.delay_feedback = 0x80;
    s->mix.delay_tone = 0xC0;
    s->mix.delay_return = 0xC0;
}

PkInstrument pk_instrument(uint8_t type, const char *name)
{
    PkInstrument in;
    pk_zero(&in, sizeof in);
    in.type = type;
    in.volume = 0xC0;
    in.shape = type == PK_PULSE ? 0x80 : 0;
    if (type == PK_CEPH)
        in.engine[PK_CP_POSITION] = 0x60;
    if (type == PK_DRUMS)
        for (int k = PK_DM_TUNE; k <= PK_DM_SNAP; k++)
            in.engine[k] = 0x80;
    if (type == PK_GROVE) {                      /* a marimba, or near it */
        in.engine[PK_GB_HARD] = 0x60;
        in.engine[PK_GB_DAMP] = 0x60;
        in.engine[PK_GB_MATERIAL] = 0x55;
        in.engine[PK_GB_PLACE] = 0x60;
    }
    if (type == PK_BREAK) {                      /* a saw that closes to half */
        in.engine[PK_BK_AMOUNT] = 0xC0;
        in.engine[PK_BK_DECAY] = 0x60;
        in.engine[PK_BK_FLOOR] = 0x80;
    }
    if (type == PK_TIDAL) {                      /* a soft electric piano */
        in.engine[PK_TD_RATIO] = 2;
        in.engine[PK_TD_INDEX] = 0x70;
        in.engine[PK_TD_DECAY] = 0x60;
    }
    if (type == PK_SHARK) {                      /* the desktop's defaults */
        in.engine[PK_SH_SAWS] = 7;
        in.engine[PK_SH_DETUNE] = 0x70;
        in.engine[PK_SH_MIX] = 0xB0;
        in.engine[PK_SH_SPREAD] = 0xC0;
    }
    in.sustain = 0xFF;
    /* the filter open, a pluck for ENV 2, LFO 2 at 1.2 Hz; the matrix empty */
    in.flt_cutoff = 0xFF;
    in.env2_d = 0x40;
    in.env2_r = 0x20;
    in.lfo2_rate = 0x80;
    in.pitch_time = 0x40;
    if (type == PK_WINDS)
        pk_winds_sound(&in, PK_WD_FLUTE);
    for (int i = 0; i < PK_NAME && name && name[i]; i++)
        in.name[i] = name[i];
    return in;
}

/* (PIANO's BODY is a hair off a string's: its tones a little sharp, as a piano's are) */
static const struct {
    char name[7];
    uint8_t hit, engine[4];                      /* how it is played; TONE, MUTE, BODY, PLACE */
    uint8_t attack, release, lfo_rate;
    int8_t vibrato, tremolo, key_mute, pitch;    /* LFO 1 > PITCH and VOLUME, KEY > MUTE, the pitch's start */
} WINDS[PK_WD_SOUNDS] = {
    {"FLUTE", PK_GV_AIR, {0x58, 0x00, 0x40, 0x50}, 0x18, 0x18, 0xB7, 0x09, 0x20, 0, 0},
    {"SAX", PK_GV_REED, {0x98, 0x10, 0x80, 0x30}, 0x12, 0x18, 0xB5, 0x0D, 0, 0, -1},
    {"VIOLIN", PK_GV_BOW, {0x98, 0x10, 0x20, 0x30}, 0x15, 0x24, 0xBB, 0x10, 0, 0, 0},
    {"CELLO", PK_GV_BOW, {0x80, 0x18, 0xB0, 0x38}, 0x1C, 0x2A, 0xB5, 0x10, 0, 0, 0},
    {"GUITAR", PK_GV_PLUCK, {0xA0, 0x28, 0x00, 0x48}, 0, 0x28, 0, 0, 0, 0x28, 0},
    {"PIANO", PK_GV_MALLET, {0xB0, 0x18, 0x01, 0x28}, 0, 0x24, 0, 0, 0, 0x38, 0},
};

static int winds_sound(const PkInstrument *in) { return in->engine[PK_WD_SOUND] % PK_WD_SOUNDS; }
const char *pk_winds_name(int sound) { return WINDS[(unsigned)sound % PK_WD_SOUNDS].name; }
uint8_t pk_winds_hit(const PkInstrument *in) { return WINDS[winds_sound(in)].hit; }

void pk_winds_sound(PkInstrument *in, int sound)
{
    if (in->type != PK_WINDS || sound < 0 || sound >= PK_WD_SOUNDS)
        return;
    in->engine[PK_WD_SOUND] = (uint8_t)sound;
    for (int k = 0; k < 4; k++)
        in->engine[PK_WD_TONE + k] = WINDS[sound].engine[k];
    in->attack = WINDS[sound].attack;
    in->decay = in->repeat = 0;
    in->sustain = 0xFF;
    in->release = WINDS[sound].release;
    in->lfo_shape = in->lfo_sync = 0;
    in->lfo_rate = WINDS[sound].lfo_rate;
    for (int d = 0; d < PK_MX_DESTS; d++)
        in->matrix[PK_SRC_LFO1][d] = 0;
    in->matrix[PK_SRC_LFO1][PK_DST_PITCH] = WINDS[sound].vibrato;
    in->matrix[PK_SRC_LFO1][PK_DST_VOLUME] = WINDS[sound].tremolo;
    in->matrix[PK_SRC_KEY][PK_DST_ENG2] = WINDS[sound].key_mute;
    in->pitch_amt = WINDS[sound].pitch;
    in->pitch_time = 0x20;
}

void pk_winds_shared(PkInstrument *in, int entering)
{
    const int k = winds_sound(in);
    const int8_t *const lfo = in->matrix[PK_SRC_LFO1];
    int clear = 1;
    for (int d = 0; d < PK_MX_DESTS; d++)
        clear = clear && (d == PK_DST_PITCH || d == PK_DST_VOLUME || !lfo[d]);
    if (entering) {
        if (clear && !lfo[PK_DST_PITCH] && !lfo[PK_DST_VOLUME] && !in->attack && !in->decay && in->sustain == 0xFF &&
            !in->release && !in->pitch_amt)
            pk_winds_sound(in, k);
    } else if (clear && lfo[PK_DST_PITCH] == WINDS[k].vibrato && lfo[PK_DST_VOLUME] == WINDS[k].tremolo &&
               in->attack == WINDS[k].attack && !in->decay && in->sustain == 0xFF && in->release == WINDS[k].release &&
               in->pitch_amt == WINDS[k].pitch) {
        in->matrix[PK_SRC_LFO1][PK_DST_PITCH] = in->matrix[PK_SRC_LFO1][PK_DST_VOLUME] = 0;
        in->attack = in->release = in->lfo_rate = 0;
        in->pitch_amt = 0;
        in->pitch_time = 0x40;
    }
}

void pk_instrument_fill(PkInstrument *in)
{
    if (in->type == PK_NONE || in->flt_cutoff || in->pitch_time || in->lfo2_rate || in->env2_d || in->env2_r)
        return;                                  /* (none of them is 0 on an instrument made with pk_instrument) */
    const PkInstrument fresh = pk_instrument(in->type, 0);
    in->volume = in->volume ? in->volume : fresh.volume;
    in->sustain = in->sustain || in->decay ? in->sustain : fresh.sustain;
    in->flt_cutoff = fresh.flt_cutoff;
    in->pitch_time = fresh.pitch_time;
    in->lfo2_rate = fresh.lfo2_rate;
    in->env2_d = fresh.env2_d;
    in->env2_r = fresh.env2_r;
}

static void transposed(PkSong *s, int to, int from, int semitones)
{
    s->phrases[to] = s->phrases[from];
    for (int i = 0; i < PK_STEPS; i++) {
        PkStep *st = &s->phrases[to].steps[i];
        if (st->note < PK_NOTES)
            st->note = (uint8_t)(st->note + semitones);
    }
}

/* Four instruments to start from: LEAD and BASS (PULSE), HAT (NOISE), PAD (WAVE). */
static void starter_instruments(PkSong *s)
{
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
}

void pk_song_starter(PkSong *s)
{
    pk_song_clear(s);
    starter_instruments(s);
}

/* The demo: lead, bass, hat and pad at 140 BPM; row 01 plays the lead, bass and pad a fifth up. */
void pk_song_demo(PkSong *s)
{
    static const uint8_t lead[16] = {72, PK_NOTE_EMPTY, 75, PK_NOTE_EMPTY, 79, PK_NOTE_EMPTY, 77, 75,
                                     PK_NOTE_EMPTY, 72, PK_NOTE_EMPTY, 70, 72, PK_NOTE_EMPTY, PK_NOTE_OFF, PK_NOTE_EMPTY};
    static const uint8_t bass[16] = {36, PK_NOTE_EMPTY, PK_NOTE_EMPTY, 36, PK_NOTE_EMPTY, PK_NOTE_EMPTY, 43,
                                     PK_NOTE_EMPTY, 34, PK_NOTE_EMPTY, PK_NOTE_EMPTY, 34, PK_NOTE_EMPTY, 41,
                                     PK_NOTE_EMPTY, 43};
    pk_song_clear(s);
    s->tempo = 140;
    const char name[] = "DEMO";
    for (int i = 0; name[i]; i++)
        s->name[i] = name[i];
    starter_instruments(s);
    for (int i = 0; i < 16; i++) {
        s->phrases[0].steps[i].note = lead[i];
        s->phrases[1].steps[i].note = bass[i];
        s->phrases[2].steps[i].note = (i & 1) ? PK_NOTE_EMPTY : 72;
    }
    s->phrases[0].steps[0].instrument = 0;
    s->phrases[0].steps[4].cmd = PK_CMD_VIBRATO;         /* a held note sings */
    s->phrases[0].steps[4].cmd_value = 0x43;
    s->phrases[0].steps[9].cmd = PK_CMD_SLIDE_UP;        /* and one bends up */
    s->phrases[0].steps[9].cmd_value = 0x04;
    s->phrases[1].steps[0].instrument = 1;
    s->phrases[2].steps[0].instrument = 2;
    s->phrases[2].steps[14].cmd = PK_CMD_RETRIGGER;      /* a roll into the next bar */
    s->phrases[2].steps[14].cmd_value = 0x22;
    s->phrases[3].steps[0].note = 55;
    s->phrases[3].steps[0].instrument = 3;
    s->phrases[3].steps[0].cmd = PK_CMD_ARPEGGIO;        /* a major chord, arpeggiated */
    s->phrases[3].steps[0].cmd_value = 0x47;
    s->phrases[3].steps[8].note = PK_NOTE_OFF;
    transposed(s, 4, 0, 7);
    transposed(s, 5, 1, 7);
    transposed(s, 6, 3, 7);
    const uint8_t row0[4] = {0, 1, 2, 3}, row1[4] = {4, 5, 2, 6};
    for (int t = 0; t < 4; t++) {
        s->rows[0][t] = row0[t];
        s->rows[1][t] = row1[t];
    }
}
