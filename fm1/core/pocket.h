/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the song, the sequencer and the chip voices, in C11 for the M-VAVE FM-1 (fm1/PLAN.md, P1).
 * The same code builds on the desktop, where tests/fm1 checks it against GlyphBox's own engine.
 *
 * The rules are the desktop's (engine/include/tracker/engine/sequencer.hpp), with less of everything:
 *   Song rows hold a chain per track; a chain is 16 steps of (phrase, transpose); a phrase is 16 steps of
 *   (note, instrument, volume). Every track walks its own column: after a chain it takes the next row, and an
 *   empty cell (or the last row) sends it back to the top of its block of filled rows. A step lasts 6 ticks; a
 *   tick lasts rate * 60 / (tempo * 24) frames, exactly (the remainder carries). Notes are transposed by the chain
 *   step and the song, clamped to C-0..B-9. The instrument column sets the track's instrument until changed; OFF
 *   releases; stopping releases every note.
 *   Not yet (later milestones): tables, grooves, commands, FX, phrase length, live mode, play once.
 *
 * No heap, no floats in the song, no doubles anywhere (the FM-1's FPU is single precision). */
#ifndef GLYPHBOX_POCKET_H
#define GLYPHBOX_POCKET_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    PK_TRACKS = 8,
    PK_ROWS = 64,           /* song rows 00-3F */
    PK_CHAINS = 64,         /* chain ids 00-3F */
    PK_PHRASES = 128,       /* phrase ids 00-7F */
    PK_STEPS = 16,          /* steps in a chain and in a phrase */
    PK_INSTRUMENTS = 32,    /* instrument ids 00-1F */
    PK_EMPTY = 0xFF,        /* an empty cell, chain step, instrument column */
    PK_NOTES = 120,         /* C-0 .. B-9; note 57 is A-4, 440 Hz */
    PK_NOTE_OFF = 0xFE,
    PK_NOTE_EMPTY = 0xFF,
    PK_HAS_VOLUME = 0x01,   /* PkStep.flags: the volume column is set */
    PK_TICKS_PER_STEP = 6,
    PK_TICKS_PER_BEAT = 24,
    PK_DEFAULT_TEMPO = 128,
    PK_MIN_TEMPO = 20,
    PK_MAX_TEMPO = 999,
    PK_NAME = 8,
};

/* Instrument types: the desktop's chip instruments. */
enum { PK_NONE = 0, PK_PULSE, PK_WAVE, PK_NOISE };
/* PkInstrument.shape for WAVE: SINE, TRIANGLE, SAW, SQUARE, PULSE 25, PULSE 12, ORGAN, HOLLOW */
enum { PK_WAVE_SHAPES = 8 };
/* PkInstrument.shape for NOISE */
enum { PK_NOISE_LONG = 0, PK_NOISE_SHORT, PK_NOISE_WHITE, PK_NOISE_PINK, PK_NOISE_BROWN, PK_NOISE_METAL,
       PK_NOISE_CRACKLE, PK_NOISE_MODES };

typedef struct {
    uint8_t note;           /* 0-119, PK_NOTE_OFF, PK_NOTE_EMPTY */
    uint8_t instrument;     /* 00-1F, PK_EMPTY = keep the track's */
    uint8_t volume;         /* 00-FF, with PK_HAS_VOLUME */
    uint8_t flags;
} PkStep;

typedef struct {
    PkStep steps[PK_STEPS];
} PkPhrase;

typedef struct {
    uint8_t phrase;         /* phrase id, PK_EMPTY ends the chain */
    int8_t transpose;       /* semitones */
} PkChainStep;

typedef struct {
    PkChainStep steps[PK_STEPS];
} PkChain;

/* The desktop's chip settings and envelope (engine/include/tracker/engine/synth/chip_params.hpp), same meanings. */
typedef struct {
    uint8_t type;           /* PK_NONE, PK_PULSE, PK_WAVE, PK_NOISE */
    uint8_t volume;         /* 00-FF, gain (v/FF)^2 */
    uint8_t shape;          /* PULSE: duty (80 = 50 %); WAVE: shape 0-7; NOISE: mode 0-6 */
    int8_t sweep;           /* PULSE: semitones per second x 4 */
    int8_t fine;            /* 1/128 semitone */
    uint8_t crush;          /* 0 clean, 1-F fewer levels */
    uint8_t attack;         /* 00-FF: (v/FF)^2 x 10 s */
    uint8_t decay;
    uint8_t sustain;        /* FF = full */
    uint8_t release;        /* 00 = the 5 ms de-click */
    uint8_t repeat;         /* 01: attack and decay cycle while held */
    uint8_t reserved;
    char name[PK_NAME];
} PkInstrument;

typedef struct {
    uint16_t tempo;         /* BPM, PK_MIN_TEMPO..PK_MAX_TEMPO */
    int8_t transpose;       /* semitones, every note */
    uint8_t reserved;
    uint8_t rows[PK_ROWS][PK_TRACKS];       /* chain id per track, PK_EMPTY */
    PkChain chains[PK_CHAINS];
    PkPhrase phrases[PK_PHRASES];
    PkInstrument instruments[PK_INSTRUMENTS];
} PkSong;

/* An empty song: every cell, chain step and phrase step empty, instruments NONE, tempo 128. */
void pk_song_clear(PkSong *s);
/* The demo song: four tracks (PULSE lead, PULSE bass, NOISE hat, WAVE pad), 140 BPM. */
void pk_song_demo(PkSong *s);
/* A chip instrument with the desktop's defaults: volume C0, duty 80 (PULSE), envelope off. */
PkInstrument pk_instrument(uint8_t type, const char *name);

/* ------------------------------------------------------------------ sequencer --- */

enum { PK_ACT_NONE = 0, PK_ACT_ON, PK_ACT_OFF };

/* What one step of one track asks for, at an exact frame of an advance() call. */
typedef struct {
    uint32_t frame;
    uint8_t track;
    uint8_t action;         /* PK_ACT_* */
    uint8_t note;           /* transposed (ON only) */
    uint8_t instrument;     /* the track's current instrument, PK_EMPTY: none yet */
    uint8_t volume;
    uint8_t has_volume;
} PkEvent;

typedef struct {
    uint8_t active, started, note_on;
    uint8_t instrument;
    uint8_t row, chain_step, phrase_step, phrase;
    int16_t ticks_left;
    int16_t preview_phrase;  /* >= 0: phrase preview */
    int16_t preview_chain;   /* >= 0: chain preview */
} PkTrack;

enum { PK_STOPPED = 0, PK_PLAY_SONG, PK_PLAY_CHAIN, PK_PLAY_PHRASE };

typedef struct {
    uint32_t rate;
    uint32_t num, den, remainder, until_tick;  /* the exact tick clock (engine tick_clock.hpp) */
    uint8_t mode;
    uint8_t release_pending;
    PkTrack tracks[PK_TRACKS];
    PkEvent *out;
    int out_count, out_max;
    uint32_t dropped;
    uint32_t ticks;
} PkSeq;

void pk_seq_init(PkSeq *q, uint32_t rate);
void pk_seq_play(PkSeq *q, const PkSong *s, int row);                   /* every track from song row `row` */
void pk_seq_play_chain(PkSeq *q, const PkSong *s, int track, int chain); /* one track loops a chain */
void pk_seq_play_phrase(PkSeq *q, const PkSong *s, int track, int phrase); /* one track loops a phrase */
void pk_seq_stop(PkSeq *q);                                             /* notes off at the next advance */
/* Runs `frames` frames and writes their events to out[0..max), in time order; returns how many. */
int pk_seq_advance(PkSeq *q, const PkSong *s, uint32_t frames, PkEvent *out, int max);
static inline int pk_seq_playing(const PkSeq *q) { return q->mode != PK_STOPPED; }

/* ---------------------------------------------------------------------- voices --- */

/* The WAVE instrument's band-limited tables: 8 shapes x 10 octave bands x 1024 points, 16-bit (160 KiB). Built
 * once by pk_waves_build into a buffer the caller owns (the FM-1: its RAM pool). */
enum { PK_WAVE_SIZE = 1024, PK_WAVE_LEVELS = 10 };
#define PK_WAVES_LEN ((uint32_t)PK_WAVE_SHAPES * PK_WAVE_LEVELS * PK_WAVE_SIZE)
void pk_waves_build(int16_t *tables);

typedef struct {
    uint8_t stage, repeat;
    float level, sustain, attack_step, decay_step, release_frames, release_step, repeat_step;
} PkEnvelope;

typedef struct {
    uint8_t active, type, shape, crush_levels;
    uint32_t rate;
    float note, fine, sweep, sweep_per_frame;
    uint32_t ph, dph;               /* the phase, a 32-bit fraction of a cycle, and its step */
    float inc, duty;
    const int16_t *table;           /* WAVE: the band for this pitch */
    const int16_t *tables;          /* every band (pk_waves_build) */
    uint16_t lfsr;
    float noise_phase, noise_inc, noise_prev, noise_cur, noise_next;
    uint32_t white;
    float lowpass, lowpass_coef, pink[3], brown, metal[6], crackle, crackle_decay;
    uint32_t tick16;
    PkEnvelope env;
    float gain, fade, fade_step;
} PkVoice;

void pk_voice_start(PkVoice *v, const PkInstrument *in, uint8_t note, float gain, uint32_t rate,
                    const int16_t *tables);
void pk_voice_release(PkVoice *v);      /* the envelope's release, or the 5 ms de-click */
static inline int pk_voice_active(const PkVoice *v) { return v->active; }
/* Adds `frames` stereo frames to out (L, R, ...), at the desktop's level (oscillator peak 0.5 x gain). */
void pk_voice_render(PkVoice *v, float *out, unsigned frames);

/* Zeroes n bytes (no libc in the FM-1's audio path). */
static inline void pk_zero(void *p, uint32_t n)
{
    uint8_t *b = (uint8_t *)p;
    while (n--)
        *b++ = 0;
}

/* The desktop's volume law: (v / FF)^2. */
static inline float pk_volume_gain(uint8_t v)
{
    const float x = (float)v / 255.0f;
    return x * x;
}

/* ---------------------------------------------------------------------- engine --- */

/* The sequencer and two voices a track (the sounding note, and the one before it fading out), mixed to stereo. */
enum { PK_ENGINE_BLOCK = 64, PK_ENGINE_EVENTS = 32 };

typedef struct {
    PkVoice voice[2];
    uint8_t main;           /* which of voice[] is the sounding note */
} PkTrackVoices;

typedef struct {
    PkSeq seq;
    PkTrackVoices tracks[PK_TRACKS];
    const int16_t *tables;
    uint32_t rate;
    float track_gain;       /* each track's level: the desktop's default channel strip, (C0 / FF)^2 */
    float mix[2 * PK_ENGINE_BLOCK];
    PkEvent events[PK_ENGINE_EVENTS];
} PkEngine;

void pk_engine_init(PkEngine *e, uint32_t rate, const int16_t *tables);
/* Renders `frames` stereo frames of the song as floats (full scale 1.0), adding nothing: out is overwritten. */
void pk_engine_render(PkEngine *e, const PkSong *s, float *out, uint32_t frames);
void pk_engine_panic(PkEngine *e);       /* silence at once */

#ifdef __cplusplus
}
#endif

#endif
