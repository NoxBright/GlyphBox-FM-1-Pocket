/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the sequencer. The desktop's rules (engine/src/sequencer.cpp) for what the Pocket has: the song
 * walk, chains with transpose, phrases with note, instrument and volume, OFF, the exact tick clock. */
#include "pocket.h"

static int valid_chain(uint8_t id) { return id < PK_CHAINS; }
static int valid_phrase(uint8_t id) { return id < PK_PHRASES; }
static uint8_t cell(const PkSong *s, int row, int track) { return s->rows[row][track]; }

/* First row of the block of filled cells that contains `row` (row must be filled). */
static int block_start(const PkSong *s, int row, int track)
{
    while (row > 0 && valid_chain(cell(s, row - 1, track)))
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

void pk_seq_init(PkSeq *q, uint32_t rate)
{
    pk_zero(q, sizeof *q);
    q->rate = rate < 8000u ? 8000u : rate;
    clock_tempo(q, PK_DEFAULT_TEMPO);
    for (int i = 0; i < PK_TRACKS; i++) {
        q->tracks[i].instrument = PK_EMPTY;
        q->tracks[i].phrase = PK_EMPTY;
        q->tracks[i].preview_phrase = q->tracks[i].preview_chain = -1;
    }
}

/* Every track's position cleared; a sounding note keeps its flag, released at frame 0 of the next advance. */
static void reset_tracks(PkSeq *q, const PkSong *s)
{
    int sounding = 0;
    q->remainder = 0;
    q->until_tick = 0;
    clock_tempo(q, s->tempo);
    for (int i = 0; i < PK_TRACKS; i++) {
        PkTrack *t = &q->tracks[i];
        const uint8_t was = t->note_on;
        pk_zero(t, sizeof *t);
        t->instrument = PK_EMPTY;
        t->phrase = PK_EMPTY;
        t->preview_phrase = t->preview_chain = -1;
        t->note_on = was;
        sounding |= was;
    }
    q->release_pending = (uint8_t)sounding;
}

/* Points the track at the first step of the chain in song row `row`; 0 if that chain has nothing to play. */
static int enter_chain_at(const PkSong *s, PkTrack *t, int track, int row)
{
    const uint8_t id = cell(s, row, track);
    if (!valid_chain(id) || !valid_phrase(s->chains[id].steps[0].phrase))
        return 0;
    t->row = (uint8_t)row;
    t->chain_step = 0;
    t->phrase_step = 0;
    return 1;
}

void pk_seq_play(PkSeq *q, const PkSong *s, int row)
{
    if (row < 0)
        row = 0;
    if (row >= PK_ROWS)
        row = PK_ROWS - 1;
    reset_tracks(q, s);
    for (int i = 0; i < PK_TRACKS; i++) {
        PkTrack *t = &q->tracks[i];
        t->row = (uint8_t)row;
        t->active = (uint8_t)(valid_chain(cell(s, row, i)) && enter_chain_at(s, t, i, row));
    }
    q->mode = PK_PLAY_SONG;
}

void pk_seq_play_chain(PkSeq *q, const PkSong *s, int track, int chain)
{
    reset_tracks(q, s);
    if (track < 0 || track >= PK_TRACKS || chain < 0 || chain >= PK_CHAINS ||
        !valid_phrase(s->chains[chain].steps[0].phrase)) {
        q->mode = PK_STOPPED;
        return;
    }
    q->tracks[track].preview_chain = (int16_t)chain;
    q->tracks[track].active = 1;
    q->mode = PK_PLAY_CHAIN;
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

static void emit(PkSeq *q, const PkEvent *e)
{
    if (q->out_count < q->out_max)
        q->out[q->out_count++] = *e;
    else
        q->dropped++;
}

/* Phrase -> chain -> song row, with looping. */
static void advance_step(const PkSong *s, PkTrack *t, int track)
{
    if (++t->phrase_step < PK_STEPS)
        return;
    t->phrase_step = 0;
    if (t->preview_phrase >= 0)
        return;                                 /* phrase preview: the same phrase again */
    if (t->preview_chain >= 0) {
        const PkChain *c = &s->chains[t->preview_chain];
        const int next = t->chain_step + 1;
        t->chain_step = (uint8_t)(next < PK_STEPS && valid_phrase(c->steps[next].phrase) ? next : 0);
        return;
    }
    const uint8_t id = cell(s, t->row, track);
    if (valid_chain(id)) {
        const int next = t->chain_step + 1;
        if (next < PK_STEPS && valid_phrase(s->chains[id].steps[next].phrase)) {
            t->chain_step = (uint8_t)next;
            return;
        }
    }
    /* The chain is done: the next song row, or back to the top of this block. */
    const int next = t->row + 1;
    int row = next;
    if (next >= PK_ROWS || !valid_chain(cell(s, next, track))) {
        /* If our own cell was emptied by an edit, the block is the filled run just above it. */
        const int from = valid_chain(cell(s, t->row, track)) ? t->row : t->row - 1;
        row = (from >= 0 && valid_chain(cell(s, from, track))) ? block_start(s, from, track) : -1;
    }
    if (row < 0 || !enter_chain_at(s, t, track, row))
        t->active = 0;                          /* edited away: nothing left to play */
}

/* Fills e from the track's current phrase step; 0 if the step asks for nothing. */
static int read_step(const PkSong *s, int track, PkTrack *t, PkEvent *e)
{
    uint8_t phrase;
    int transpose = 0;
    if (t->preview_phrase >= 0) {
        phrase = (uint8_t)t->preview_phrase;
    } else {
        const uint8_t id = t->preview_chain >= 0 ? (uint8_t)t->preview_chain : cell(s, t->row, track);
        if (!valid_chain(id))
            return 0;
        const PkChainStep *cs = &s->chains[id].steps[t->chain_step];
        phrase = cs->phrase;
        transpose = cs->transpose;
    }
    t->phrase = phrase;
    if (!valid_phrase(phrase))
        return 0;
    const PkStep *ps = &s->phrases[phrase].steps[t->phrase_step];
    if (ps->instrument != PK_EMPTY)
        t->instrument = ps->instrument;
    e->instrument = t->instrument;
    e->has_volume = (uint8_t)((ps->flags & PK_HAS_VOLUME) != 0);
    e->volume = ps->volume;
    if (ps->note < PK_NOTES) {
        int note = ps->note + transpose + s->transpose;
        e->action = PK_ACT_ON;
        e->note = (uint8_t)(note < 0 ? 0 : note >= PK_NOTES ? PK_NOTES - 1 : note);
    } else if (ps->note == PK_NOTE_OFF) {
        e->action = PK_ACT_OFF;
    }
    return e->action != PK_ACT_NONE || e->has_volume || ps->instrument != PK_EMPTY;
}

static void tick(PkSeq *q, const PkSong *s, uint32_t frame)
{
    /* Tracks whose step ends on this tick move on first. */
    for (int i = 0; i < PK_TRACKS; i++) {
        PkTrack *t = &q->tracks[i];
        if (t->active && t->ticks_left == 0 && t->started)
            advance_step(s, t, i);
    }
    /* A track that just stopped (an edit left it nothing) releases its note. */
    for (int i = 0; i < PK_TRACKS; i++) {
        PkTrack *t = &q->tracks[i];
        if (!t->active && t->note_on) {
            PkEvent e = {0};
            e.frame = frame;
            e.track = (uint8_t)i;
            e.action = PK_ACT_OFF;
            e.instrument = t->instrument;
            emit(q, &e);
            t->note_on = 0;
        }
    }
    for (int i = 0; i < PK_TRACKS; i++) {
        PkTrack *t = &q->tracks[i];
        if (!t->active)
            continue;
        if (t->ticks_left == 0) {
            PkEvent e = {0};
            e.frame = frame;
            e.track = (uint8_t)i;
            e.instrument = t->instrument;
            t->started = 1;
            t->ticks_left = PK_TICKS_PER_STEP;
            if (read_step(s, i, t, &e)) {
                if (e.action == PK_ACT_ON)
                    t->note_on = 1;
                else if (e.action == PK_ACT_OFF)
                    t->note_on = 0;
                emit(q, &e);
            }
        }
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
                PkEvent e = {0};
                e.track = (uint8_t)i;
                e.action = PK_ACT_OFF;
                e.instrument = t->instrument;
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
