#pragma once

// The sequencer (DESIGN.md §4, decision 0013): walks every track through
// Song -> Chain -> Phrase on its own, one tick at a time, and reports what each
// step asks for as sample-accurate events. It makes no sound; voices consume
// the events (M1.5).
//
// Rules:
// - A tick lasts sampleRate * 60 / (tempo * 24) samples, exactly (TickClock).
// - A step lasts N ticks from groove 00: its non-zero entries in order, from the
//   start of each phrase; an all-zero groove means 6.
// - A chain ends at its first empty step or after step F.
// - After a chain, a track moves to the next song row. An empty cell, or running
//   past row FF, loops back to the first row of that track's block of filled rows.
// - Notes are transposed by the chain step and the project transpose, then
//   clamped to C-0..B-9. The Instrument column sets the track's instrument
//   until changed. OFF releases the note. Stopping releases every note.
// - Tables (decision 0020): 0Z starts one on a track; it plays one row per
//   tick, or every N ticks with its RATE (decision 0044) (volume, transpose,
//   FX, CMD), loops after row F (ZB in a row jumps),
//   and stops at the next note that does not start it again. An instrument can
//   name a table that every one of its notes starts (decision 0042); 0Z on the
//   note replaces it, and 0Z with no such table (80-FF) plays the note without one.
// - Commands (CMD column, decision 0019) are resolved here, tick by tick: the
//   voices only ever see note on/off and the track's current pitch offset and
//   level. At most one event per track per tick (plus one release at a stop).
//
// Audio thread only (except construction): no allocation, no locks.

#include "tracker/engine/model/song.hpp"
#include "tracker/engine/tick_clock.hpp"

#include <array>
#include <cstdint>
#include <span>

namespace tracker::engine {

// What one step of one track asks for, at an exact sample.
struct StepEvent {
    enum class NoteAction : std::uint8_t { None, NoteOn, NoteOff };

    std::uint32_t frame = 0;          // offset from the start of the advance() call
    std::uint8_t track = 0;
    NoteAction action = NoteAction::None;
    std::uint8_t note = 0;            // transposed, 0-119 (NoteOn only)
    std::uint8_t instrument = model::kEmpty; // the track's current instrument
    std::uint8_t volume = 0;
    bool hasVolume = false;
    std::uint8_t fxAddress = model::kEmpty;
    std::uint8_t fxValue = 0;
    std::uint8_t cmd = model::kCmdNone;
    std::uint8_t cmdValue = 0;

    // Track modulation from commands, sent with every event. Voices apply it to
    // the sounding note (NoteOn: from its first sample).
    std::int16_t pitch = 0;           // offset in 1/16 semitones (slides, glide, arpeggio, vibrato)
    std::uint8_t level = 0xFF;        // 00-FF multiplies the volume (fades, tremolo, cut, retrigger)
    std::uint8_t sampleOffset = 0;    // NoteOn: start xx/256 into the sample region (0S)
    bool legato = false;              // NoteOn without restarting the voice (0G): change pitch only
    std::int16_t midiCc = -1;         // 0M: a MIDI instrument sets its CC to this (0-127); -1 = none
    std::int16_t midiProgram = -1;    // ZP: this track's MIDI program from here (0-127); -1 = none (decision 0047)
    bool retrigger = false;           // NoteOn: a 0R retrigger within the step, not the step's own note
};

// What the sequencer is playing (M2.6, decision 0024).
// Live (M4.4, decision 0036): tracks loop their chains and change when told to.
enum class PlayMode : std::uint8_t { Stopped, Song, Chain, Phrase, Table, Live };

// A live queue entry: a song row, or one of these.
inline constexpr std::int16_t kLiveNone = -1;
inline constexpr std::int16_t kLiveStop = -2;

// Where a track is, for the UI's play markers.
struct TrackPosition {
    bool playing = false;
    std::uint8_t songRow = 0;
    std::uint8_t chainStep = 0;
    std::uint8_t phraseStep = 0;
    std::uint8_t phrase = model::kEmpty; // phrase id of the current step
    std::uint8_t chain = model::kEmpty;  // chain being walked (song or chain mode), or kEmpty
    std::uint8_t table = model::kEmpty;  // table running on the track, or kEmpty
    std::uint8_t tableRow = 0;
    std::int16_t queued = kLiveNone;     // live mode: the song row queued next, kLiveStop, or kLiveNone
    bool queuedAtPhrase = false;         // ... taking effect at the next phrase, not the chain's end
};

class Sequencer {
public:
    explicit Sequencer(int sampleRate) noexcept;

    // Start every track at song row `row` (tracks whose cell there is empty stay silent).
    // With `once` (export, M4.1) the song plays one pass and stops: when every
    // track that started has finished its block once, at the tick the last one
    // would loop, every note is released and songEnded() turns true. Tracks
    // with shorter blocks loop meanwhile, as in normal playback.
    void play(const model::Song& song, int row, bool once = false) noexcept;
    bool songEnded() const noexcept { return songEnded_; }
    // Frames a beat lasts at the playing tempo (ZT, or the followed clock), for tempo-synced effects.
    double beatFrames() const noexcept { return clock_.tickFrames() * kTicksPerBeat; }
    // The frame of the last advance() where the pass ended.
    std::uint32_t endFrame() const noexcept { return endFrame_; }

    // Phrase preview: only `track` plays, looping phrase `phrase` (no chain or
    // song walk, no chain transpose). Used by START on the Phrase screen.
    // With `once` (BOUNCE, decision 0063) it plays one pass and ends like a
    // play-once song: notes released, songEnded() true.
    void playPhrase(const model::Song& song, int track, int phrase, bool once = false) noexcept;

    // Chain preview: only `track` plays, looping chain `chain` (with its
    // transposes; no song walk). Used by START on the Chain screen.
    void playChain(const model::Song& song, int track, int chain) noexcept;

    // Table preview: only `track` plays, one `note` with `instrument` and table
    // `table` running (no phrase). Used by START on the Table screen.
    void playTable(const model::Song& song, int track, int instrument, int note, int table) noexcept;

    // Live mode (M4.4, decision 0036): every track loops the chain it plays.
    // queueLive() asks `track` to play the chain in song row `row` next
    // (kLiveStop: to stop; kLiveNone: forget the request). A playing track
    // changes at the end of its chain; an idle one starts at the next phrase
    // start of the lowest-numbered playing track, or at once if none plays.
    // Not playing live yet: live play starts first, with every track idle.
    // `atPhrase` (decision 0043): a playing track changes at the end of its
    // current phrase instead of its chain.
    void queueLive(const model::Song& song, int track, int row, bool atPhrase = false) noexcept;
    // Queues song row `row` on every track: its chains, and stops for empty cells.
    void queueLiveRow(const model::Song& song, int row) noexcept;

    // Stop. Sounding notes get a NoteOff at frame 0 of the next advance().
    void stop() noexcept;

    bool playing() const noexcept { return playing_; }
    PlayMode mode() const noexcept { return playing_ ? mode_ : PlayMode::Stopped; }

    // Runs `frames` samples of time and writes the events that fall in them to
    // `out`, in time order. Returns how many were written. If `out` is too small
    // the rest are dropped and droppedEvents() grows: callers advance in small
    // chunks (at most 8 tracks x ticks in the chunk + 8 events).
    int advance(const model::Song& song, int frames, std::span<StepEvent> out) noexcept;

    // Clock in (M4.2): every tick lasts `length256` / 256 samples (0: the tempo
    // decides again). Takes effect from the next tick.
    void setExternalTickLength(std::uint64_t length256) noexcept { externalLength256_ = length256; }
    // Holds back the first tick of a play just started (clock in: the master's downbeat).
    void delayFirstTick(std::uint32_t frames) noexcept { clock_.delay(frames); }

    // The ticks that started in the last advance(): frames from its start (clock out).
    std::span<const std::uint32_t> tickFrames() const noexcept
    {
        return {tickFrames_.data(), static_cast<std::size_t>(tickCount_)};
    }

    TrackPosition position(int track) const noexcept;
    std::uint64_t ticksElapsed() const noexcept { return ticks_; }
    std::uint64_t droppedEvents() const noexcept { return dropped_; }

private:
    struct Track {
        bool active = false;   // has something to play
        bool inSong = false;   // started with the song (play once: must finish a pass)
        bool wrapped = false;  // has looped back to the top of its block at least once
        bool started = false;  // its first step has been processed
        int songRow = 0;
        int chainStep = 0;
        int phraseStep = 0;
        int ticksLeft = 0;     // ticks remaining in the current step
        int grooveStep = 0;
        std::uint8_t instrument = model::kEmpty;
        bool noteOn = false;
        int previewPhrase = -1;              // >= 0: phrase preview mode
        int previewChain = -1;               // >= 0: chain preview mode
        std::uint8_t phrase = model::kEmpty; // phrase of the current step
        int groove = 0;                      // ZG
        int hopTo = -1;                      // ZB: the next phrase starts at this step
        int table = -1;                      // running table, or -1
        int tableRow = 0;
        int tableJump = -1;                  // ZB in a table row: the next row
        int tableTranspose = 0;              // semitones from the current row
        bool tableFresh = false;             // started this tick: play row 0, do not advance
        int tableWait = 0;                   // ticks the current row still holds (table rate, decision 0044)
        int previewNote = -1;                // >= 0: table preview of this note
        int previewTable = -1;               // ... with this table
        int queued = kLiveNone;              // live mode: song row next, kLiveStop, or kLiveNone
        bool queuedAtPhrase = false;         // ... at the end of this phrase instead of the chain

        // Command state (decision 0019).
        int tickInStep = 0;
        std::uint8_t baseNote = 0;   // last note started, transposed
        int pitch = 0;               // 1/16 semitones from slides and glide
        int level = 0xFF;
        int slide = 0;               // per tick, this step only
        int glide = 0;               // per tick toward 0, until reached
        int fade = 0;                // per tick, this step only
        int rise = 0;                // 0I on a new note: per tick up from silence, past the step, to full (0076)
        bool riseFresh = false;      // ... from the tick after the note's first
        int arpX = 0, arpY = 0, arpTick = 0;
        int vibSpeed = 0, vibDepth = 0, vibPhase = 0;
        int tremSpeed = 0, tremDepth = 0, tremPhase = 0;
        int delayAt = -1;            // tick of this step the note is held back to
        StepEvent delayed{};
        int retrigEvery = 0, retrigFade = 0;
        int noteVolume = -1;         // the sounding note's volume column (-1: none, full); a retrigger keeps it
        int cutAt = -1, cutLevel = 0;
        int killAt = -1;
        std::int16_t sentPitch = 0;
        std::uint8_t sentLevel = 0xFF;
    };

    void resetTracks(const model::Song& song) noexcept;
    void startLive(const model::Song& song) noexcept;
    void liveStarts(const model::Song& song) noexcept;
    void takeLiveQueue(const model::Song& song, Track& t) noexcept;
    void tick(const model::Song& song, std::uint32_t frame) noexcept;
    void endSong(std::uint32_t frame) noexcept;
    void advanceStep(const model::Song& song, Track& t) noexcept;
    void advanceStepInner(const model::Song& song, Track& t) noexcept;
    bool enterChainAt(const model::Song& song, Track& t, int row) noexcept;
    int stepTicks(const model::Song& song, Track& t) noexcept;
    bool readStep(const model::Song& song, int index, Track& t, StepEvent& e) noexcept;
    void startNote(const model::Song& song, Track& t, StepEvent& e) noexcept;
    void applyCommand(Track& t, StepEvent& e, std::uint8_t cmd, std::uint8_t value) noexcept;
    bool tickCommands(Track& t, StepEvent& e) noexcept;
    bool tickTable(const model::Song& song, Track& t, StepEvent& e) noexcept;
    bool modulate(Track& t, StepEvent& e) noexcept;
    std::uint32_t random() noexcept;
    void emit(const StepEvent& e) noexcept;

    int sampleRate_;
    TickClock clock_;
    bool playing_ = false;
    bool once_ = false;       // play(): stop at the end of the song's first pass
    bool songEnded_ = false;
    std::uint64_t externalLength256_ = 0;
    std::array<std::uint32_t, 32> tickFrames_{};
    int tickCount_ = 0;
    std::uint32_t endFrame_ = 0;
    bool releasePending_ = false;
    std::array<Track, model::kTrackCount> tracks_{};
    std::uint64_t ticks_ = 0;
    std::uint64_t dropped_ = 0;
    PlayMode mode_ = PlayMode::Stopped;
    std::array<std::uint8_t, model::kTrackCount> chainAt_{}; // chain of each track's current step
    int tempoOverride_ = 0;   // ZT: playback tempo, 0 = the song's
    std::uint32_t rng_ = 1;   // 0Y: seeded from the project at play, so renders repeat

    // Output of the current advance() call.
    std::span<StepEvent> out_;
    int outCount_ = 0;
};

} // namespace tracker::engine
