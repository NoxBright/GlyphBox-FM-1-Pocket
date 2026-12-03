/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the song, the sequencer and the chip voices, in C11 for the M-VAVE FM-1 (fm1/PLAN.md).
 * The same code builds on the desktop, where tests/fm1 checks it against GlyphBox's own engine.
 *
 * The rules are the desktop's (engine/include/tracker/engine/sequencer.hpp), with less of everything:
 *   Song rows hold a phrase per track (the Pocket has no chains: a song cell plays as a desktop chain of that one
 *   phrase would). A phrase is 16 steps of (note, instrument, volume, command). Every track walks its own column:
 *   after a phrase it takes the next row, and an empty cell (or the last row) sends it back to the top of its block
 *   of filled rows. A step lasts 6 ticks; a tick lasts rate * 60 / (tempo * 24) frames, exactly (the remainder
 *   carries). Notes are transposed by the song, clamped to C-0..B-9. The instrument column sets the track's
 *   instrument until changed; OFF releases; stopping releases every note.
 *   Commands (the desktop's ids, codes and meanings, decision 0019): 0A arpeggio, 0U / 0D slide, 0G glide,
 *   0V vibrato, 0I / 0O fade, 0T tremolo, 0C cut, 0Q delay, 0R retrigger, 0X kill, 0Y chance.
 *   Not yet: tables, grooves, the other commands, FX, phrase length, live mode, play once.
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
    PK_PHRASES = 128,       /* phrase ids 00-7F */
    PK_STEPS = 16,          /* steps in a phrase */
    PK_INSTRUMENTS = 32,    /* instrument ids 00-1F */
    PK_EMPTY = 0xFF,        /* an empty cell, instrument column */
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
    PK_SONG_NAME = 12,
};

/* Commands: the desktop's ids (engine/include/tracker/engine/model/commands.hpp). 0 = none. */
enum {
    PK_CMD_NONE = 0x00,
    PK_CMD_ARPEGGIO = 0x01,   /* 0A xy  note, +x, +y semitones, one a tick */
    PK_CMD_SLIDE_UP = 0x02,   /* 0U xx  pitch up xx/16 semitone a tick, this step */
    PK_CMD_SLIDE_DOWN = 0x03, /* 0D xx  down */
    PK_CMD_GLIDE = 0x04,      /* 0G xx  glide to this note, xx/16 semitone a tick, no retrigger */
    PK_CMD_VIBRATO = 0x05,    /* 0V xy  speed x, depth y */
    PK_CMD_FADE_IN = 0x06,    /* 0I xx  level up xx a tick, this step */
    PK_CMD_FADE_OUT = 0x07,   /* 0O xx  down */
    PK_CMD_TREMOLO = 0x08,    /* 0T xy  speed x, depth y */
    PK_CMD_CUT = 0x09,        /* 0C xy  level x/F at tick y (x 0: release) */
    PK_CMD_DELAY = 0x0A,      /* 0Q xx  the step xx ticks late */
    PK_CMD_RETRIGGER = 0x0B,  /* 0R xy  the note again every y ticks, level down x/16 each time */
    PK_CMD_CHANCE = 0x0C,     /* 0Y xx  the note with chance xx/FF */
    PK_CMD_KILL = 0x0D,       /* 0X xx  release and stop its effects at tick xx */
};
/* The Pocket's commands in the order the K3 knob steps through them, with their codes. */
enum { PK_COMMANDS = 14 };   /* none + 13 */
extern const uint8_t PK_COMMAND_ORDER[PK_COMMANDS];
const char *pk_command_code(uint8_t cmd);   /* "0A" ..; "--" for none, "??" for an unknown id */
const char *pk_command_name(uint8_t cmd);   /* "ARPEGGIO" .. */

/* Instrument types: the desktop's chip instruments. PULSE, WAVE and NOISE are the kinds of one engine, WAVES (its
 * WAVE control picks one): an instrument changes kind without changing engine. */
enum { PK_NONE = 0, PK_PULSE, PK_WAVE, PK_NOISE, PK_SHARK, PK_TIDAL, PK_BREAK, PK_GROVE, PK_CEPH, PK_WINDS, PK_DRUMS, PK_MIDI, PK_TYPES };
/* The engines, and an instrument type's engine */
enum { PK_ENG_NONE = 0, PK_ENG_WAVES, PK_ENG_SHARK, PK_ENG_TIDAL, PK_ENG_BREAK, PK_ENG_GROVE, PK_ENG_CEPH, PK_ENG_WINDS, PK_ENG_DRUMS, PK_ENG_MIDI, PK_ENGINES };
static inline uint8_t pk_engine_of(uint8_t type)
{
    /* (past WAVES' three kinds, an engine a type, in the same order) */
    return type >= PK_PULSE && type <= PK_NOISE ? PK_ENG_WAVES
           : type >= PK_SHARK && type < PK_TYPES ? (uint8_t)(type - PK_SHARK + PK_ENG_SHARK) : PK_ENG_NONE;
}
uint8_t pk_engine_type(uint8_t engine);       /* the type an engine starts as (WAVES: a pulse) */
const char *pk_engine_name(uint8_t engine);   /* "NONE", "WAVES", "SHARK", "TIDAL", "BREAK", "GROVE", "CEPH", "WINDS", "DRUMS", "MIDI OUT" */
/* An engine's own settings: a block of this many bytes in each instrument. WAVES': SUB (a square an octave down,
 * its level), DETUNE (a second oscillator, up to a semitone apart: PULSE and WAVE), FOLD (a sine wavefolder), and
 * the pulse's duty kept while another kind is chosen (00: never set). */
enum { PK_ENGINE_BYTES = 12 };
enum { PK_WV_SUB, PK_WV_DETUNE, PK_WV_FOLD, PK_WV_DUTY_KEPT };
/* SHARK's, the desktop's supersaw (its decision 0073): how many saws (1, 3, 5, 7, 9), DETUNE (the outer ones' way off,
 * (v/FF)^2 semitones; the rest evenly between), MIX (the side ones' level), SPREAD (how wide they stand) */
enum { PK_SH_SAWS, PK_SH_DETUNE, PK_SH_MIX, PK_SH_SPREAD };
enum { PK_SH_MAX = 9 };
/* TIDAL's, two sines, one moving the other's phase: RATIO (the modulator's pitch to the note's, one of 16), INDEX (how
 * much it moves it, (v/FF)^2 x 8 radians, less on high notes), FEEDBACK (the modulator into itself), DECAY (how fast
 * the index dies away; 00 it does not), FINE (the modulator a little off, signed, up to a semitone) */
enum { PK_TD_RATIO, PK_TD_INDEX, PK_TD_FEEDBACK, PK_TD_DECAY, PK_TD_FINE };
enum { PK_TD_RATIOS = 16 };
/* CEPH's, a wavetable synth: TABLE (one of 8), POSITION (00 its first frame, FF its last), WARP (how a frame is read:
 * PK_CW_*) and AMOUNT (how far; 00 as it is). Its tables (fm1/app/tools/gen_ceph.py) are the app's to give. */
enum { PK_CP_TABLE, PK_CP_POSITION, PK_CP_WARP, PK_CP_AMOUNT };
enum { PK_CW_BEND, PK_CW_RIP, PK_CW_SQUEEZE, PK_CW_SYNC, PK_CW_WARPS };
enum { PK_CP_TABLES = 8, PK_CP_FRAMES = 8, PK_CP_BANDS = 7, PK_CP_FRAME = 1216 };   /* (a frame: all its brightnesses) */
#define PK_CEPH_LEN ((uint32_t)PK_CP_TABLES * PK_CP_FRAMES * PK_CP_FRAME)
void pk_ceph_tables(const int16_t *tables);   /* PK_CEPH_LEN of them, kept by the caller (none: CEPH is silent) */
/* GROVE's, a struck body: what strikes it (PK_GV_*), how HARD (a soft one leaves out the high tones), DAMP (3 s .. 16 ms),
 * MATERIAL (its tones': a string's, 55 a bar's, AA a bell's, FF a drum's, and between) and PLACE (where: 00 the edge, all
 * its tones; FF the middle, every other one) */
enum { PK_GB_HIT, PK_GB_HARD, PK_GB_DAMP, PK_GB_MATERIAL, PK_GB_PLACE };
enum { PK_GV_MALLET, PK_GV_PLUCK, PK_GV_BRUSH, PK_GV_BREATH, PK_GV_HITS };
enum { PK_GROVE_TONES = 8 };
/* WINDS': SOUND (PK_WD_*), then TONE (how bright it is played), MUTE, BODY (its size; a string's MATERIAL, as GROVE's) and
 * PLACE (where it is struck or bowed, or how much breath is heard). FLUTE, SAX, VIOLIN and CELLO are held: the note's own
 * wave, as the player makes it, through a body's resonances; their LFO 1 comes in over the first half second. GUITAR and
 * PIANO are GROVE's way of ringing. A voice has them as these, past GROVE's hits: */
enum { PK_WD_SOUND, PK_WD_TONE, PK_WD_MUTE, PK_WD_BODY, PK_WD_PLACE };
enum { PK_WD_FLUTE, PK_WD_SAX, PK_WD_VIOLIN, PK_WD_CELLO, PK_WD_GUITAR, PK_WD_PIANO, PK_WD_SOUNDS };
enum { PK_GV_BOW = PK_GV_HITS, PK_GV_REED, PK_GV_AIR };
/* DRUMS': KIT (a drum machine's circuits), TUNE (80 as it was, an octave each way), DECAY, TONE and SNAP (80 as it was),
 * and DRUM: 0 a drum a key (pk_drum_of: from C, KICK, RIM, SNARE, CLAP, COWBELL, the low TOM, the closed HAT, the middle
 * TOM, the SHAKER, the high TOM, the OPEN HAT, the CYMBAL), else that drum (PK_DR_* + 1), the key its pitch (C-5 as it was).
 * A drum rings out when its key is let go or another note comes (a hat cuts the open hat); an OFF stops it. */
enum { PK_DM_KIT, PK_DM_TUNE, PK_DM_DECAY, PK_DM_TONE, PK_DM_SNAP, PK_DM_DRUM };
enum { PK_DK_808, PK_DK_909, PK_DK_606, PK_DK_CR78, PK_DK_SDS, PK_DRUM_KITS };
enum { PK_DR_KICK, PK_DR_SNARE, PK_DR_CLAP, PK_DR_RIM, PK_DR_COWBELL, PK_DR_TOM, PK_DR_HAT, PK_DR_OPEN, PK_DR_SHAKER,
       PK_DR_CYMBAL, PK_DRUM_SOUNDS };
const char *pk_drum_kit_name(int kit);
const char *pk_drum_name(int drum);
/* MIDI OUT's: no sound of its own, its notes sent on CHANNEL (0-15) */
enum { PK_MO_CHANNEL };
enum { PK_MIDI_CHANNELS = 16 };
/* BREAK's, phase distortion: one sine, read unevenly into a SHAPE (PK_BR_*), by AMOUNT (00 the sine; the RESOs, how many
 * cycles ring in each). DECAY (00 it stays) takes the amount down to FLOOR of itself. */
enum { PK_BK_SHAPE, PK_BK_AMOUNT, PK_BK_DECAY, PK_BK_FLOOR };
enum { PK_BR_SAW, PK_BR_SQUARE, PK_BR_PULSE, PK_BR_HALF, PK_BR_RESO1, PK_BR_RESO2, PK_BR_RESO3, PK_BR_SHAPES };
/* The modulation matrix: its sources (columns) and destinations (rows). At an amount of +7F a source at its top
 * moves PITCH 12 semitones (amount x |amount|: fine at small ones), CUTOFF 6 octaves, RESO all of it, VOLUME all of
 * it (full at the source's top; a negative amount: at its bottom), PAN all the way; ENG 1 and ENG 2 are the engine's
 * own (pk_engine_dest_name). LFOs, KEY and RAND go -1..1, ENV 2 0..1. */
enum { PK_SRC_LFO1, PK_SRC_LFO2, PK_SRC_ENV2, PK_SRC_KEY, PK_SRC_RAND, PK_MX_SOURCES };
enum { PK_DST_PITCH, PK_DST_CUTOFF, PK_DST_RESO, PK_DST_VOLUME, PK_DST_PAN, PK_DST_ENG1, PK_DST_ENG2, PK_MX_DESTS };
/* The name of an engine's own destination (`which` 0: ENG 1, 1: ENG 2), or 0 when the engine has none there. */
const char *pk_engine_dest_name(uint8_t type, int which);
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
    uint8_t cmd;            /* PK_CMD_*, PK_CMD_NONE */
    uint8_t cmd_value;
} PkStep;

typedef struct {
    PkStep steps[PK_STEPS];
} PkPhrase;

/* The desktop's chip settings and envelope (engine/include/tracker/engine/synth/chip_params.hpp), same meanings. */
typedef struct {
    uint8_t type;           /* PK_NONE, PK_PULSE, PK_WAVE, PK_NOISE (WAVES' three kinds) */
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
    /* LFO 1 (the LFO page): where it goes and how much is its column of the matrix */
    uint8_t lfo_shape;      /* SINE, TRIANGLE, SQUARE, SAW, RANDOM */
    uint8_t lfo_rate;       /* free: 0.05-30 Hz; synced: one of 12 note values */
    uint8_t lfo_sync;       /* 0 free, 1 a note value at the tempo */
    char name[PK_NAME];
    /* INS's EDIT page, what every engine shares: the voice filter, the pitch envelope, glide and pan */
    uint8_t flt_mode;       /* PK_FILTER_OFF, LOW, HIGH, BAND */
    uint8_t flt_cutoff;     /* 20 Hz .. 20 kHz; FF */
    uint8_t flt_reso;       /* 0-100 %; 00 */
    uint8_t flt_key;        /* key tracking: FF moves the cutoff an octave an octave (from C-5) */
    int8_t pitch_amt;       /* semitones at the note's start, -48..48 (the desktop's pitchAmount) */
    uint8_t pitch_time;     /* how fast it falls back: 5 ms .. 2 s */
    uint8_t glide;          /* a new note on a sounding one glides to it, xx/16 semitone a tick (0G's); 00 off */
    int8_t pan;             /* -127 left .. 127 right */
    /* DTL: the engine's own settings (their meaning the engine's; a new engine starts from its defaults), and the
     * two modulators the matrix adds to LFO 1 */
    uint8_t engine[PK_ENGINE_BYTES];
    uint8_t env2_a, env2_d, env2_s, env2_r;            /* ENV 2, as the main envelope's */
    uint8_t lfo2_shape, lfo2_rate, lfo2_sync;          /* LFO 2, as LFO 1's */
    /* DTL's EDIT page, the matrix: how much each source moves each destination, -127..127 (0: not at all) */
    int8_t matrix[PK_MX_SOURCES][PK_MX_DESTS];
} PkInstrument;
/* WINDS' SOUND chosen: its settings, and what every engine shares that makes it sound so: the envelope, LFO 1 (the vibrato)
 * and the pitch's start; the volume, the filter and the name stay. The second, for a new engine: `entering` WINDS, only on an
 * instrument whose envelope and LFO 1 are untouched; leaving it, they go back if they are the SOUND's still. */
const char *pk_winds_name(int sound);
void pk_winds_sound(PkInstrument *in, int sound);
void pk_winds_shared(PkInstrument *in, int entering);
uint8_t pk_winds_hit(const PkInstrument *in);
int pk_drum_of(const PkInstrument *in, uint8_t note);   /* the drum a note plays (PK_DR_*) */
uint8_t pk_shark_saws(const PkInstrument *in);   /* 1, 3, 5, 7 or 9 (a byte that is none of them: 7) */
float pk_tidal_ratio(const PkInstrument *in);    /* 0.25 .. 14 (FINE apart) */
enum { PK_LFO_SHAPES = 5 };

/* The mixer: each track's channel strip as the desktop's (volume (v/FF)^2, pan as a balance, 80 the centre), its
 * FX (the desktop's rack Filter and Drive, its delay send) and the delay bus (the desktop's send A). */
enum { PK_FILTER_OFF = 0, PK_FILTER_LOW, PK_FILTER_HIGH, PK_FILTER_BAND, PK_FILTER_MODES };
typedef struct {
    uint8_t volume[PK_TRACKS];  /* C0 */
    uint8_t pan[PK_TRACKS];     /* 80 */
    uint8_t mute;               /* a bit per track */
    uint8_t master;             /* FF = unity */
    uint8_t filter[PK_TRACKS];  /* PK_FILTER_* */
    uint8_t cutoff[PK_TRACKS];  /* 20 Hz .. 20 kHz, exponential; FF */
    uint8_t resonance[PK_TRACKS]; /* 0-100 %; 20 */
    uint8_t drive[PK_TRACKS];   /* 0-36 dB; 00 = no drive */
    uint8_t tone[PK_TRACKS];    /* the drive's lowpass, 500 Hz .. 20 kHz; FF */
    uint8_t send[PK_TRACKS];    /* to the delay, (v/FF)^2, after the strip; 00 */
    uint8_t delay_time;         /* 20 .. 500 ms, exponential (or a note value with delay_sync); C8 = 250 ms */
    uint8_t delay_feedback;     /* 0-95 %; 80 */
    uint8_t delay_tone;         /* 500 Hz .. 20 kHz; C0 */
    uint8_t delay_return;       /* (v/FF)^2; C0 */
    uint8_t drive_mix[PK_TRACKS];   /* the drive's wet share, 0-100 %; FF */
    uint8_t drive_out[PK_TRACKS];   /* the drive's output, -24 .. 0 dB; C0 */
    uint8_t delay_sync;             /* 0: delay_time in ms (20-500 across the byte); 1: a note value at the tempo */
} PkMix;

typedef struct {
    uint16_t tempo;         /* BPM, PK_MIN_TEMPO..PK_MAX_TEMPO */
    int8_t transpose;       /* semitones, every note */
    uint8_t theme;          /* the screens' colours (the desktop's palettes) */
    char name[PK_SONG_NAME];
    uint32_t seed;          /* seeds 0Y, as the desktop's project.randomSeed */
    uint8_t rows[PK_ROWS][PK_TRACKS];       /* phrase id per track, PK_EMPTY */
    PkPhrase phrases[PK_PHRASES];
    PkInstrument instruments[PK_INSTRUMENTS];
    PkMix mix;
} PkSong;

/* An empty song: every cell and phrase step empty, instruments NONE, tempo 128, the mixer at its defaults. */
void pk_song_clear(PkSong *s);
/* The demo song: four tracks (PULSE lead, PULSE bass, NOISE hat, WAVE pad), 140 BPM. */
void pk_song_demo(PkSong *s);
/* An empty song with the demo's four instruments and no notes: what a release starts with. */
void pk_song_starter(PkSong *s);
/* A chip instrument with the desktop's defaults: volume C0, duty 80 (PULSE), envelope off. */
PkInstrument pk_instrument(uint8_t type, const char *name);
/* An empty slot (all 0) given an engine: what every engine shares at its defaults too, else it is silent. One set up
 * already is left as it is. */
void pk_instrument_fill(PkInstrument *in);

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
    uint8_t level;          /* 00-FF multiplies the volume (fades, tremolo, cut, retrigger) */
    uint8_t legato;         /* ON without restarting the voice (0G): the pitch only */
    uint8_t retrigger;      /* ON: 0R's, not the step's own */
    uint8_t cmd, cmd_value;
    int16_t pitch;          /* 1/16 semitones on the sounding note (slides, glide, arpeggio, vibrato) */
} PkEvent;

typedef struct {
    uint8_t active, started, note_on;
    uint8_t instrument;
    uint8_t note_instrument;  /* the sounding note's */
    uint8_t row, phrase_step, phrase;
    int16_t ticks_left;
    int16_t preview_phrase;  /* >= 0: phrase preview */
    /* the commands' state (the desktop's Track) */
    int16_t tick_in_step;
    uint8_t base_note;
    int16_t pitch, level, slide, glide, fade;
    uint8_t arp_x, arp_y, arp_tick;
    uint8_t vib_speed, vib_depth, vib_phase;
    uint8_t trem_speed, trem_depth, trem_phase;
    int16_t delay_at, cut_at, cut_level, kill_at, retrig_every, retrig_fade;
    int16_t note_volume;     /* the sounding note's volume column, -1: none */
    int16_t sent_pitch;
    uint8_t sent_level;
    PkEvent delayed;
    int16_t rise;                   /* 0I on a new note: up from silence a tick, past the step, to full */
    uint8_t rise_fresh;
} PkTrack;

enum { PK_STOPPED = 0, PK_PLAY_SONG, PK_PLAY_PHRASE };

typedef struct {
    uint32_t rate;
    uint32_t num, den, remainder, until_tick;  /* the exact tick clock (engine tick_clock.hpp) */
    uint32_t rng;
    uint8_t mode;
    uint8_t release_pending;
    PkTrack tracks[PK_TRACKS];
    PkEvent *out;
    int out_count, out_max;
    uint32_t dropped;
    uint32_t ticks;
} PkSeq;

void pk_seq_init(PkSeq *q, uint32_t rate);
void pk_seq_play(PkSeq *q, const PkSong *s, int row);   /* every track from song row `row`; a row with no phrase stays stopped */
void pk_seq_play_phrase(PkSeq *q, const PkSong *s, int track, int phrase); /* one track loops a phrase */
void pk_seq_stop(PkSeq *q);                                               /* notes off at the next advance */
/* Runs `frames` frames and writes their events to out[0..max), in time order; returns how many. */
int pk_seq_advance(PkSeq *q, const PkSong *s, uint32_t frames, PkEvent *out, int max);
static inline int pk_seq_playing(const PkSeq *q) { return q->mode != PK_STOPPED; }

/* ---------------------------------------------------------------------- voices --- */

/* The WAVE instrument's band-limited tables: 8 shapes x 10 octave bands x 1024 points, 16-bit (160 KiB). Built
 * once by pk_waves_build into a buffer the caller owns (the FM-1 reads them from its flash: app/tools/gen_waves.py). */
enum { PK_WAVE_SIZE = 1024, PK_WAVE_LEVELS = 10 };
#define PK_WAVES_LEN ((uint32_t)PK_WAVE_SHAPES * PK_WAVE_LEVELS * PK_WAVE_SIZE)
#define PK_WAVE_ONE 16384.0f      /* a table's full scale (1.0) as stored */
void pk_waves_build(int16_t *tables);

typedef struct {
    uint8_t stage, repeat;
    float level, sustain, attack_step, decay_step, release_frames, release_step, repeat_step;
} PkEnvelope;

typedef struct {
    uint8_t active, type, shape, crush_levels;
    uint32_t rate;
    float note, fine, pitch, sweep, sweep_per_frame;
    uint32_t ph, dph;               /* the phase, a 32-bit fraction of a cycle, and its step */
    float inc, duty;
    const int16_t *table;           /* WAVE: the band for this pitch */
    const int16_t *tables;          /* every band (pk_waves_build) */
    uint16_t lfsr;
    float noise_phase, noise_inc, noise_prev, noise_cur, noise_next;
    uint32_t white;
    float lowpass, lowpass_coef, pink[3], brown, metal[6], crackle, crackle_decay;
    uint32_t tick16;
    float last[2], pop[2];          /* the last frame; what a note cut off by this one left, dying away (no click) */
    PkEnvelope env;
    float gain, gain_target, gain_step, fade, fade_step;
    float lfo_pitch, duty_base;     /* the pitch offset applied now (the shaper's and the matrix's); the duty set */
    /* WAVES: the detuned second oscillator, the sub, the folder */
    uint32_t ph2, dph2, ph_sub;
    float inc2, detune, sub, fold, mod_fold;
    float td_ratio, td_index, td_to, td_now, td_env, td_env_mul, td_fb, td_fb_now, td_m[2];
    float dc;                       /* the folded wave's average, taken out of it */
    uint8_t folds;                  /* FOLD set, or moved by the matrix */
    uint8_t wv_on;                  /* any of them on (or FOLD in the matrix): else none of their work is done */
    /* the filter (its state a channel: one unless `stereo`), the pitch envelope, the pan */
    uint8_t flt_mode;
    float flt_oct, flt_k, flt_a1, flt_a2, flt_a3, flt_ic[2][2];
    float penv, penv_mul, pan_base, flt_reso;
    /* the matrix: its sources, and its sums worked out every 16 frames (VOLUME and PAN ramp between them) */
    uint8_t mx_on, mx_used;         /* any amount; a bit per source with one */
    uint8_t lfo_shape, lfo2_shape;
    uint32_t lfo_ph, lfo_dph, lfo_rng, lfo2_ph, lfo2_dph, lfo2_rng;
    float lfo_held, lfo2_held;
    PkEnvelope env2;
    float key, rand;                /* the note (-1 .. 1 across 10 octaves from C-5); a value drawn at the note */
    uint32_t rand_state;            /* (kept from note to note) */
    float mx[PK_MX_SOURCES][PK_MX_DESTS];
    float mod_pitch, mod_oct, mod_reso, mod_duty, mod_vol, mod_vol_to, mod_vol_step, mod_pan, mod_pan_to,
        mod_pan_step;
    /* ---- the engines' own, last: what every note uses is nearest (a shorter instruction reaches it) ---- */
    /* SHARK: each saw's phase and step and its level in each channel; DETUNE, SPREAD and MIX as set (0..1) */
    uint8_t saws, stereo;           /* stereo: the two channels differ, so the filter runs on each */
    uint32_t sh_ph[PK_SH_MAX], sh_dph[PK_SH_MAX];
    float sh_out[2][16];            /* its (and GROVE's, CEPH's) next 16 frames, left and right (right: only in stereo) */
    float sh_l[PK_SH_MAX], sh_r[PK_SH_MAX], sh_detune, sh_spread, sh_mix, mod_eng1, mod_eng2;
    /* TIDAL (its modulator's phase: ph2): the ratio, the index as set (0..1), as it is to be and as it is (in turns:
     * it glides there), its envelope, the feedback and the modulator's last two values */
    /* CEPH: its table, the brightness read now (where in a frame, its size's bits); POSITION and WARP's bend as set, as they are
     * to be and as they are (they glide there); its offset, taken out (SYNC's) */
    const int16_t *cp_table;
    float cp_position, cp_amount, cp_pos_to, cp_pos, cp_bend_to, cp_bend, cp_dc;
    uint16_t cp_at;
    uint8_t cp_bits, cp_warp, cp_fresh;
    /* DRUMS: the drum; its tones' steps (Hz / rate), levels and decays, the pitch's fall at its start, the click; its noise or
     * metal (the phases: sh_ph) through a filter, and how that dies; CLAP's bursts left */
    const void *dr;
    float dr_f1, dr_f2, dr_a1, dr_a2, dr_m1, dr_m2, dr_bend, dr_bend_mul, dr_click, dr_pitch, dr_tune;
    float dr_noise, dr_metal, dr_env, dr_mul, dr_g1, dr_g2, dr_g3, dr_k, dr_ic1, dr_ic2, dr_gain, dr_drive;
    uint32_t dr_frames;
    uint8_t dr_drum, dr_kit, dr_fresh, dr_live, dr_key[3];
    /* GROVE: each tone's pitch to the note's, its part of a strike, its state (a decaying circle) and what turns and shrinks
     * it a frame, the noise let into it; a bit per tone still ringing. The noise's level and its step */
    float gv_ratio[PK_GROVE_TONES], gv_part[PK_GROVE_TONES], gv_x[PK_GROVE_TONES], gv_y[PK_GROVE_TONES];
    float gv_turn[PK_GROVE_TONES], gv_keep[PK_GROVE_TONES], gv_in[PK_GROVE_TONES];
    float gv_hard, gv_damp, gv_loss, gv_noise, gv_noise_mul, gv_damped;
    float gv_set1, gv_set2, gv_bright;   /* ... its brightness, and the matrix's sums it was worked out for */
    float gv_rise, gv_lp, gv_breath;   /* held (BOW ..): how far LFO 1 has come in, the wave's lowpass, its noise */
    uint8_t gv_hit, gv_live, gv_high, gv_fresh;   /* (high: a bit per tone past the top of hearing now) */
    /* BREAK (its amount's envelope: td_env): as set; then the cycle's own, worked out as it starts: the phase bends twice
     * (a slope up to y1, then from x2 another up to y2), or a RESO's rings and window; its average, taken out */
    uint32_t bk_at;
    float bk_amount, bk_floor, bk_m1, bk_y1, bk_x2, bk_m2, bk_y2, bk_rings, bk_w0, bk_w1, bk_w2, bk_mean, bk_dc;
    uint8_t bk_shape;
} PkVoice;

/* `beat_frames`: a beat at the tempo, for an LFO synced to it (rate * 60 / tempo). */
void pk_voice_start(PkVoice *v, const PkInstrument *in, uint8_t note, float gain, uint32_t rate,
                    const int16_t *tables, float beat_frames);
/* ... on a voice that may still be sounding (a zeroed one, or one started before): what it cuts off does not click */
void pk_voice_restart(PkVoice *v, const PkInstrument *in, uint8_t note, float gain, uint32_t rate,
                      const int16_t *tables, float beat_frames);
int pk_voice_silent(const PkVoice *v);  /* held, but died away: nothing more will be heard of it */
int pk_voice_position(const PkVoice *v);   /* CEPH: where in its wavetable it is now (with what moves it), 0-255; else -1 */
void pk_voice_release(PkVoice *v);      /* the envelope's release, or the 5 ms de-click */
void pk_voice_let_go(PkVoice *v);       /* ... a drum rings out (with a release set, it is released) */
void pk_voice_cut(PkVoice *v);          /* out in 1.5 ms, whatever its release */
void pk_voice_set_pitch(PkVoice *v, float semitones);   /* an offset on the note (commands) */
void pk_voice_set_note(PkVoice *v, uint8_t note);       /* a new note on the same voice (0G) */
void pk_voice_set_gain(PkVoice *v, float gain);         /* glides there in 5 ms */
static inline int pk_voice_active(const PkVoice *v) { return v->active; }
static inline int pk_voice_releasing(const PkVoice *v) { return v->fade_step > 0.0f || v->env.stage == 3; }
/* Adds `frames` stereo frames to out (L, R, ...), at the desktop's level (oscillator peak 0.5 x gain). */
void pk_voice_render(PkVoice *v, float *out, unsigned frames);
/* One cycle (two with WAVES' SUB) of the instrument's oscillator at a low note, `points` values -1..1, for drawing it. */
void pk_voice_cycle(const PkInstrument *in, const int16_t *tables, float *out, int points);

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

/* The sequencer and two voices a track (the sounding note, and the one before it fading out), mixed to stereo
 * through each track's strip (PkMix). */
enum { PK_ENGINE_BLOCK = 64, PK_ENGINE_EVENTS = 48 };

typedef struct {
    PkVoice voice[2];
    uint8_t main;           /* which of voice[] is the sounding note */
    uint8_t instrument;     /* ... and its instrument */
    uint8_t midi, midi_channel;   /* a MIDI OUT note held: 1 + its number (0: none), and where it was sent */
    float instrument_gain, column_gain;
    uint8_t level;
    float gain_l, gain_r;   /* the strip's gains reached, gliding to the mixer's */
    float send;             /* the delay send reached */
    /* the filter (a state-variable filter per channel) and the drive, their settings when last computed */
    float ic1[2], ic2[2], a1, a2, a3, k;
    uint8_t f_cut, f_res, f_set;
    float drive_gain, drive_coef, drive_lp[2];
    uint8_t d_amt, d_tone, d_mix, d_out, d_set;
    float drive_wet, drive_gain_out;
} PkTrackVoices;

/* The delay bus: a stereo line of 16-bit frames the caller owns (the FM-1: its RAM pool). */
typedef struct {
    int16_t *line;
    uint32_t size, pos;     /* frames in the line, the next to write */
    float lowpass[2];
    float time_frames, feedback, coef, ret;
    uint8_t t, f, tn, r, set;
    uint32_t quiet;         /* frames in a row written as silence: the whole line, and nothing sent, skips it */
    uint32_t filled;        /* frames written since the line was last emptied (at most size): older ones read as 0 */
} PkDelay;
enum { PK_DELAY_MAX_MS = 500 };
#define PK_DELAY_FRAMES(rate) ((uint32_t)(rate) / 2u + 8u)   /* 500 ms and a little */

typedef struct {
    PkSeq seq;
    PkTrackVoices tracks[PK_TRACKS];
    const int16_t *tables;
    uint32_t rate;
    float mix[2 * PK_ENGINE_BLOCK];
    float track[2 * PK_ENGINE_BLOCK];
    float bus[2 * PK_ENGINE_BLOCK];
    PkDelay delay;
    PkEvent events[PK_ENGINE_EVENTS];
    uint8_t peak[PK_TRACKS];  /* each track's peak since the mixer last looked, 0-255 */
    PkVoice keys;             /* a note played by hand, through a track's strip; its instrument */
    uint8_t keys_track, keys_instrument, keys_midi, keys_channel;
    void (*midi)(uint32_t packet);   /* MIDI OUT's way out: a USB-MIDI event packet (the app sets it; none: it is silent) */
    uint32_t lean;            /* frames left of the 10 s after an overload: a replaced note is cut, not released */
} PkEngine;

void pk_engine_init(PkEngine *e, uint32_t rate, const int16_t *tables);
/* A block took nearly all its time (the app's overload hook, in the audio interrupt): the notes already fading out
 * are cut in 1.5 ms, and for 10 s so is each note a new one replaces. Held notes are left alone. */
void pk_engine_overload(PkEngine *e);
/* A note played by hand (the keys'), heard through a track as the song's are: its filter, drive, volume, pan and send
 * (a muted track: without them, at its volume), until it is let go */
void pk_engine_key(PkEngine *e, const PkSong *s, int track, uint8_t instrument, uint8_t note);
void pk_engine_key_release(PkEngine *e);
/* Where in its wavetable a sounding note of this CEPH instrument is now (with what moves it), 0-255, or -1: none */
int pk_engine_position(const PkEngine *e, uint8_t instrument);
/* Renders `frames` stereo frames of the song as floats (full scale 1.0), adding nothing: out is overwritten. */
void pk_engine_render(PkEngine *e, const PkSong *s, float *out, uint32_t frames);
void pk_engine_panic(PkEngine *e);       /* silence at once, the delay's echoes too (the line is not cleared: it is
                                          * marked empty, what it held reading as silence until written again) */
/* The delay's line: `frames` stereo frames (PK_DELAY_FRAMES(rate)); without one there is no delay. */
void pk_engine_set_delay(PkEngine *e, int16_t *line, uint32_t frames);
/* The FX's units, for the screens: a cutoff or tone byte in Hz, a delay time in ms. */
float pk_fx_cutoff_hz(uint8_t v);
float pk_fx_tone_hz(uint8_t v);
float pk_fx_delay_ms(uint8_t v);          /* 20 .. 500 ms across the byte (the Pocket's: its line is 500 ms) */
/* The delay's time now, in ms: delay_time in ms, or with delay_sync its note value (1/1 .. 1/64, as the LFO's) at the
 * tempo, at most 500 ms; and the note value's index (0-11) for the screens. */
float pk_fx_delay_time_ms(const PkMix *m, uint16_t tempo);
int pk_fx_delay_note(uint8_t v);
float pk_fx_drive_out(uint8_t v);         /* the drive's output byte as a gain */
/* The strip's gains for volume v and pan p (the desktop's balance: centre leaves both sides at unity). */
void pk_strip_gains(uint8_t v, uint8_t p, float *left, float *right);

#ifdef __cplusplus
}
#endif

#endif
