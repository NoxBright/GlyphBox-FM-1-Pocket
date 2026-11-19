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
};

// Where a track is, for the UI's play markers.
struct TrackPosition {
    bool playing = false;
    std::uint8_t songRow = 0;
    std::uint8_t chainStep = 0;
    std::uint8_t phraseStep = 0;
    std::uint8_t phrase = model::kEmpty; // phrase id of the current step
};

class Sequencer {
public:
    explicit Sequencer(int sampleRate) noexcept;

    // Start every track at song row `row` (tracks whose cell there is empty stay silent).
    void play(const model::Song& song, int row) noexcept;

    // Phrase preview: only `track` plays, looping phrase `phrase` (no chain or
    // song walk, no chain transpose). Used by START on the Phrase screen.
    void playPhrase(const model::Song& song, int track, int phrase) noexcept;

    // Stop. Sounding notes get a NoteOff at frame 0 of the next advance().
    void stop() noexcept;

    bool playing() const noexcept { return playing_; }

    // Runs `frames` samples of time and writes the events that fall in them to
    // `out`, in time order. Returns how many were written. If `out` is too small
    // the rest are dropped and droppedEvents() grows: callers advance in small
    // chunks (at most 8 tracks x ticks in the chunk + 8 events).
    int advance(const model::Song& song, int frames, std::span<StepEvent> out) noexcept;

    TrackPosition position(int track) const noexcept;
    std::uint64_t ticksElapsed() const noexcept { return ticks_; }
    std::uint64_t droppedEvents() const noexcept { return dropped_; }

private:
    struct Track {
        bool active = false;   // has something to play
        bool started = false;  // its first step has been processed
        int songRow = 0;
        int chainStep = 0;
        int phraseStep = 0;
        int ticksLeft = 0;     // ticks remaining in the current step
        int grooveStep = 0;
        std::uint8_t instrument = model::kEmpty;
        bool noteOn = false;
        int previewPhrase = -1;              // >= 0: phrase preview mode
        std::uint8_t phrase = model::kEmpty; // phrase of the current step
    };

    void resetTracks(const model::Song& song) noexcept;
    void tick(const model::Song& song, std::uint32_t frame) noexcept;
    void advanceStep(const model::Song& song, Track& t) noexcept;
    bool enterChainAt(const model::Song& song, Track& t, int row) noexcept;
    int stepTicks(const model::Song& song, Track& t) noexcept;
    void emitStep(const model::Song& song, int index, Track& t, std::uint32_t frame) noexcept;
    void emit(const StepEvent& e) noexcept;

    int sampleRate_;
    TickClock clock_;
    bool playing_ = false;
    bool releasePending_ = false;
    std::array<Track, model::kTrackCount> tracks_{};
    std::uint64_t ticks_ = 0;
    std::uint64_t dropped_ = 0;

    // Output of the current advance() call.
    std::span<StepEvent> out_;
    int outCount_ = 0;
};

} // namespace tracker::engine
