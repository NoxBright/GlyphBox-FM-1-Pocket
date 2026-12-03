/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the sequencer. The desktop's rules (engine/src/sequencer.cpp) for what the Pocket has: note,
 * instrument, volume and the core commands, OFF, the exact tick clock. The song walk is the Pocket's own: every track
 * moves down the song together, a row at a time (a cell plays as a desktop chain of that one phrase; an empty cell is
 * a rest as long as a phrase), and after the last row of a block of rows with phrases, back to the block's top. That
 * is the desktop's walk with an empty phrase in each empty cell of the block. */
#include "pocket.h"

static int valid_phrase(uint8_t id) { return id < PK_PHRASES; }
static uint8_t cell(const PkSong *s, int row, int track) { return s->rows[row][track]; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

enum { MAX_PITCH = PK_NOTES * 16 };   /* 1/16 semitones */

/* One cycle of a sine, -127..127, in 64 steps (the desktop's kSine). */
static const int8_t SINE[64] = {
    0,    12,   25,   37,   49,   60,   71,   81,   90,   98,   106,  112,  117,  122,  125,  126,
    127,  126,  125,  122,  117,  112,  106,  98,   90,   81,   71,   60,   49,   37,   25,   12,
    0,    -12,  -25,  -37,  -49,  -60,  -71,  -81,  -90,  -98,  -106, -112, -117, -122, -125, -126,
    -127, -126, -125, -122, -117, -112, -106, -98,  -90,  -81,  -71,  -60,  -49,  -37,  -25,  -12};

/* A song row with a phrase on any track. */
static int row_used(const PkSong *s, int row)
{
    for (int t = 0; t < PK_TRACKS; t++)
        if (valid_phrase(cell(s, row, t)))
            return 1;
    return 0;
}

/* First row of the block of used rows that contains `row` (row must be used). */
static int block_start(const PkSong *s, int row)
{
    while (row > 0 && row_used(s, row - 1))
        row--;
    return row;
}

/* ---- the tick clock: tick k starts at floor(k * rate * 60 / (tempo * 24)) frames, in integers ---- */
static void clock_tempo(PkSeq *q, int bpm)
{
    if (bpm < 1)
        bpm = 1;
    q->num = q->rate * 60u;
    q->den = (uint32_t)bpm * PK_TICKS_PER_BEAT;
    if (q->remainder >= q->den)
        q->remainder = 0;
}

static void clock_start_tick(PkSeq *q)
{
    const uint32_t total = q->remainder + q->num;   /* < 2^32: rate * 60 + 999 * 24 */
    q->until_tick = total / q->den;
    q->remainder = total % q->den;
}

static void track_reset(PkTrack *t)
{
    pk_zero(t, sizeof *t);
    t->instrument = PK_EMPTY;
    t->phrase = PK_EMPTY;
    t->preview_phrase = -1;
    t->level = 0xFF;
    t->sent_level = 0xFF;
    t->note_volume = -1;
    t->delay_at = t->cut_at = t->kill_at = -1;
}

void pk_seq_init(PkSeq *q, uint32_t rate)
{
    pk_zero(q, sizeof *q);
    q->rate = rate < 8000u ? 8000u : rate;
    clock_tempo(q, PK_DEFAULT_TEMPO);
    for (int i = 0; i < PK_TRACKS; i++)
        track_reset(&q->tracks[i]);
}

/* Every track's position cleared; a sounding note keeps its flag, released at frame 0 of the next advance. */
static void reset_tracks(PkSeq *q, const PkSong *s)
{
    int sounding = 0;
    q->remainder = 0;
    q->until_tick = 0;
    clock_tempo(q, s->tempo);
    q->rng = s->seed != 0 ? s->seed : 0x9E3779B9u;
    for (int i = 0; i < PK_TRACKS; i++) {
        PkTrack *t = &q->tracks[i];
        const uint8_t was = t->note_on;
        track_reset(t);
        t->note_on = was;
        sounding |= was;
    }
    q->release_pending = (uint8_t)sounding;
}

/* Points the track at the start of song row `row` (its cell's phrase, or a rest). */
static void enter_row(PkTrack *t, int row)
{
    t->row = (uint8_t)row;
    t->phrase_step = 0;
}

void pk_seq_play(PkSeq *q, const PkSong *s, int row)
{
    row = clampi(row, 0, PK_ROWS - 1);
    reset_tracks(q, s);                          /* (what sounded is released, playing or not) */
    const int any = row_used(s, row);
    for (int i = 0; i < PK_TRACKS; i++) {
        PkTrack *t = &q->tracks[i];
        enter_row(t, row);                       /* every track, its cell empty or not: they move down together */
        t->active = (uint8_t)any;
    }
    q->mode = any ? PK_PLAY_SONG : PK_STOPPED;   /* an empty row: nothing to play, so the transport stays stopped */
}

void pk_seq_play_phrase(PkSeq *q, const PkSong *s, int track, int phrase)
{
    reset_tracks(q, s);
    if (track < 0 || track >= PK_TRACKS || phrase < 0 || phrase >= PK_PHRASES) {
        q->mode = PK_STOPPED;
        return;
    }
    q->tracks[track].preview_phrase = (int16_t)phrase;
    q->tracks[track].active = 1;
    q->mode = PK_PLAY_PHRASE;
}

void pk_seq_stop(PkSeq *q)
{
    if (q->mode != PK_STOPPED)
        q->release_pending = 1;
    q->mode = PK_STOPPED;
}

static uint32_t random_next(PkSeq *q)
{
    uint32_t x = q->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    q->rng = x;
    return x;
}

static void emit(PkSeq *q, const PkEvent *e)
{
    /* the note's volume: a new note sets it (none = full), a volume alone changes it */
    if (e->track < PK_TRACKS) {
        int16_t *v = &q->tracks[e->track].note_volume;
        if (e->action == PK_ACT_ON && !e->legato)
            *v = e->has_volume ? e->volume : -1;
        else if (e->has_volume)
            *v = e->volume;
    }
    if (q->out_count < q->out_max)
        q->out[q->out_count++] = *e;
    else
        q->dropped++;
}

static void event_init(PkEvent *e, uint32_t frame, int track, uint8_t instrument)
{
    pk_zero(e, sizeof *e);
    e->frame = frame;
    e->track = (uint8_t)track;
    e->instrument = instrument;
    e->level = 0xFF;
}

/* Phrase -> song row, with looping: every track the same way, so they stay together. */
static void advance_step(const PkSong *s, PkTrack *t)
{
    if (++t->phrase_step < PK_STEPS)
        return;
    t->phrase_step = 0;
    if (t->preview_phrase >= 0)
        return;                                 /* phrase preview: the same phrase again */
    /* The row is done: the next song row, or back to the top of this block of used rows. */
    const int next = t->row + 1;
    int row = next;
    if (next >= PK_ROWS || !row_used(s, next)) {
        /* If our own row was emptied by an edit, the block is the used run just above it. */
        const int from = row_used(s, t->row) ? t->row : t->row - 1;
        row = (from >= 0 && row_used(s, from)) ? block_start(s, from) : -1;
    }
    if (row < 0)
        t->active = 0;                          /* edited away: nothing left to play */
    else
        enter_row(t, row);
}

/* Fills e from the track's current phrase step; 0 if the step asks for nothing. */
static int read_step(const PkSong *s, int track, PkTrack *t, PkEvent *e)
{
    const uint8_t phrase = t->preview_phrase >= 0 ? (uint8_t)t->preview_phrase : cell(s, t->row, track);
    t->phrase = phrase;
    if (!valid_phrase(phrase))
        return 0;
    const PkStep *ps = &s->phrases[phrase].steps[t->phrase_step];
    if (ps->instrument != PK_EMPTY)
        t->instrument = ps->instrument;
    e->instrument = t->instrument;
    e->has_volume = (uint8_t)((ps->flags & PK_HAS_VOLUME) != 0);
    e->volume = ps->volume;
    e->cmd = ps->cmd;
    e->cmd_value = ps->cmd_value;
    if (ps->note < PK_NOTES) {
        e->action = PK_ACT_ON;
        e->note = (uint8_t)clampi(ps->note + s->transpose, 0, PK_NOTES - 1);
    } else if (ps->note == PK_NOTE_OFF) {
        e->action = PK_ACT_OFF;
    }
    return e->action != PK_ACT_NONE || e->has_volume || e->cmd != PK_CMD_NONE || ps->instrument != PK_EMPTY;
}

/* A new note: pitch and level fresh; arpeggio, vibrato and tremolo stop unless the step starts them again. */
static void start_note(PkTrack *t, const PkEvent *e)
{
    t->note_instrument = e->instrument;
    t->base_note = e->note;
    t->pitch = 0;
    t->level = 0xFF;
    t->rise = 0;
    t->glide = 0;
    t->arp_x = t->arp_y = t->arp_tick = 0;
    t->vib_speed = t->vib_depth = t->vib_phase = 0;
    t->trem_speed = t->trem_depth = t->trem_phase = 0;
    t->note_on = 1;
}

static void apply_command(PkTrack *t, uint8_t cmd, uint8_t v)
{
    const int x = v >> 4, y = v & 0x0F;
    switch (cmd) {
    case PK_CMD_ARPEGGIO: t->arp_x = (uint8_t)x; t->arp_y = (uint8_t)y; t->arp_tick = 0; break;
    case PK_CMD_SLIDE_UP: t->slide = v; break;
    case PK_CMD_SLIDE_DOWN: t->slide = (int16_t)-v; break;
    case PK_CMD_VIBRATO: t->vib_speed = (uint8_t)x; t->vib_depth = (uint8_t)y; t->vib_phase = 0; break;
    case PK_CMD_FADE_IN: t->fade = v; break;
    case PK_CMD_FADE_OUT: t->fade = (int16_t)-v; t->rise = 0; break;
    case PK_CMD_TREMOLO: t->trem_speed = (uint8_t)x; t->trem_depth = (uint8_t)y; t->trem_phase = 0; break;
    case PK_CMD_CUT: t->cut_level = (int16_t)(x * 17); t->cut_at = (int16_t)y; break;
    case PK_CMD_RETRIGGER: t->retrig_every = (int16_t)y; t->retrig_fade = (int16_t)(x * 16); break;
    case PK_CMD_KILL: t->kill_at = v; break;
    default: break;   /* glide, delay and chance act on the note itself */
    }
}

/* Effects that fire at a tick of the step; 1 if e changed. */
static int tick_commands(PkTrack *t, PkEvent *e)
{
    int any = 0;
    if (t->retrig_every > 0 && t->tick_in_step > 0 && t->tick_in_step % t->retrig_every == 0 && t->note_on &&
        e->action == PK_ACT_NONE) {
        e->action = PK_ACT_ON;
        e->retrigger = 1;
        e->note = t->base_note;
        e->instrument = t->note_instrument = t->instrument;
        if (!e->has_volume && t->note_volume >= 0) {
            e->has_volume = 1;               /* the step's volume column, not full volume again */
            e->volume = (uint8_t)t->note_volume;
        }
        t->level = (int16_t)(t->level - t->retrig_fade < 0 ? 0 : t->level - t->retrig_fade);
        any = 1;
    }
    if (t->tick_in_step == t->cut_at) {
        if (t->cut_level == 0) {
            if (t->note_on) {
                e->action = PK_ACT_OFF;
                t->note_on = 0;
                any = 1;
            }
        } else {
            t->level = t->cut_level;
        }
        t->rise = 0;
    }
    if (t->tick_in_step == t->kill_at) {
        if (t->note_on) {
            e->action = PK_ACT_OFF;
            t->note_on = 0;
            any = 1;
        }
        t->slide = t->fade = t->glide = t->retrig_every = t->rise = 0;
        t->arp_x = t->arp_y = 0;
        t->vib_depth = t->trem_depth = 0;
    }
    return any;
}

/* The track's pitch and level for this tick (slides, fades, glide, arpeggio, vibrato, tremolo); 1 if they
 * changed since the last event. */
static int modulate(PkTrack *t, PkEvent *e)
{
    if (t->tick_in_step > 0) {
        t->pitch = (int16_t)clampi(t->pitch + t->slide, -MAX_PITCH, MAX_PITCH);
        t->level = (int16_t)clampi(t->level + t->fade, 0, 0xFF);
    }
    if (t->rise > 0) {                          /* 0I on a new note: silent on its first tick, then up to full */
        if (t->rise_fresh) {
            t->rise_fresh = 0;
        } else {
            t->level = (int16_t)(t->level + t->rise > 0xFF ? 0xFF : t->level + t->rise);
            if (t->level == 0xFF)
                t->rise = 0;
        }
    }
    if (t->glide > 0 && !e->legato) {
        t->pitch = (int16_t)(t->pitch > 0 ? (t->pitch - t->glide < 0 ? 0 : t->pitch - t->glide)
                                          : (t->pitch + t->glide > 0 ? 0 : t->pitch + t->glide));
        if (t->pitch == 0)
            t->glide = 0;
    }
    int pitch = t->pitch;
    if (t->arp_x != 0 || t->arp_y != 0) {
        const int arp[3] = {0, t->arp_x, t->arp_y};
        pitch += arp[t->arp_tick] * 16;
        t->arp_tick = (uint8_t)(t->arp_tick == 2 ? 0 : t->arp_tick + 1);   /* kept 0-2: a byte never wraps out of step */
    }
    if (t->vib_depth != 0) {
        pitch += SINE[t->vib_phase & 63] * t->vib_depth / 64;
        t->vib_phase = (uint8_t)(t->vib_phase + t->vib_speed);
    }
    int level = t->level;
    if (t->trem_depth != 0) {
        const int dip = (SINE[t->trem_phase & 63] + 127) * t->trem_depth * 8 / 254;
        level = level - dip < 0 ? 0 : level - dip;
        t->trem_phase = (uint8_t)(t->trem_phase + t->trem_speed);
    }
    e->pitch = (int16_t)clampi(pitch, -MAX_PITCH, MAX_PITCH);
    e->level = (uint8_t)level;
    return e->pitch != t->sent_pitch || e->level != t->sent_level;
}

static void tick(PkSeq *q, const PkSong *s, uint32_t frame)
{
    /* Tracks whose step ends on this tick move on first. */
    for (int i = 0; i < PK_TRACKS; i++) {
        PkTrack *t = &q->tracks[i];
        if (t->active && t->ticks_left == 0 && t->started)
            advance_step(s, t);
    }
    /* A track that just stopped (an edit left it nothing) releases its note. */
    for (int i = 0; i < PK_TRACKS; i++) {
        PkTrack *t = &q->tracks[i];
        if (!t->active && t->note_on) {
            PkEvent e;
            event_init(&e, frame, i, t->instrument);
            e.action = PK_ACT_OFF;
            emit(q, &e);
            t->note_on = 0;
        }
    }
    for (int i = 0; i < PK_TRACKS; i++) {
        PkTrack *t = &q->tracks[i];
        if (!t->active)
            continue;
        PkEvent e;
        event_init(&e, frame, i, t->instrument);
        int play_now = 0;
        if (t->ticks_left == 0) {
            t->started = 1;
            t->ticks_left = PK_TICKS_PER_STEP;
            t->tick_in_step = 0;
            t->slide = t->fade = 0;
            t->delay_at = t->cut_at = t->kill_at = -1;
            t->retrig_every = 0;
            if (read_step(s, i, t, &e)) {
                /* 0Y: decided now whether the note plays (the same every time, from the song's seed) */
                if (e.cmd == PK_CMD_CHANCE && e.action == PK_ACT_ON && e.cmd_value != 0xFF &&
                    (random_next(q) & 0xFFu) >= e.cmd_value)
                    e.action = PK_ACT_NONE;
                if (e.cmd == PK_CMD_DELAY && e.cmd_value > 0) {
                    t->delayed = e;          /* 0Q: the whole step waits (past the step's end: never plays) */
                    t->delay_at = e.cmd_value;
                    event_init(&e, frame, i, t->instrument);
                } else {
                    play_now = 1;
                }
            }
        } else if (t->tick_in_step == t->delay_at) {
            e = t->delayed;
            e.frame = frame;
            play_now = 1;
        }
        int any = play_now;
        if (play_now) {
            if (e.action == PK_ACT_ON) {
                /* 0G, or the instrument's own glide (from a note of its own) when the step has no 0G */
                const uint8_t glide = e.cmd == PK_CMD_GLIDE ? e.cmd_value
                                      : t->instrument < PK_INSTRUMENTS && t->instrument == t->note_instrument
                                            ? s->instruments[t->instrument].glide : 0;
                if (glide > 0 && t->note_on) {
                    /* the voice stays; its pitch moves from the old note to the new one */
                    t->pitch = (int16_t)clampi((t->base_note - e.note) * 16 + t->pitch, -MAX_PITCH, MAX_PITCH);
                    t->base_note = e.note;
                    t->glide = glide;
                    e.legato = 1;
                } else {
                    start_note(t, &e);
                }
            } else if (e.action == PK_ACT_OFF) {
                t->note_on = 0;
            }
            if (e.cmd == PK_CMD_FADE_IN && e.cmd_value > 0 && e.action == PK_ACT_ON && !e.legato) {
                t->level = 0;                       /* 0I on a new note: it starts silent and rises xx a tick */
                t->rise = e.cmd_value;
                t->rise_fresh = 1;
            } else {
                apply_command(t, e.cmd, e.cmd_value);
            }
        }
        any = tick_commands(t, &e) || any;
        any = modulate(t, &e) || any;
        if (any) {
            t->sent_pitch = e.pitch;
            t->sent_level = e.level;
            emit(q, &e);
        }
        t->tick_in_step++;
        t->ticks_left--;
    }
    q->ticks++;
}

int pk_seq_advance(PkSeq *q, const PkSong *s, uint32_t frames, PkEvent *out, int max)
{
    q->out = out;
    q->out_count = 0;
    q->out_max = max;
    if (q->release_pending) {
        for (int i = 0; i < PK_TRACKS; i++) {
            PkTrack *t = &q->tracks[i];
            if (t->note_on) {
                PkEvent e;
                event_init(&e, 0, i, t->instrument);
                e.action = PK_ACT_OFF;
                emit(q, &e);
                t->note_on = 0;
            }
        }
        q->release_pending = 0;
    }
    if (q->mode == PK_STOPPED)
        return q->out_count;
    uint32_t done = 0;
    while (done < frames) {
        if (q->until_tick == 0) {
            clock_tempo(q, s->tempo);           /* tempo edits apply from this tick on */
            clock_start_tick(q);
            tick(q, s, done);
        }
        uint32_t step = frames - done;
        if (q->until_tick < step)
            step = q->until_tick;
        q->until_tick -= step;
        done += step;
    }
    return q->out_count;
}
