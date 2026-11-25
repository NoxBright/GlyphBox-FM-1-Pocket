#pragma once

// What the screens may know about playback, as a plain snapshot taken once per
// UI frame (DESIGN.md §5.2: the UI never reads audio-thread state directly).
// The app fills it from the engine; tests fill it by hand.

#include "tracker/engine/model/constants.hpp"
#include "tracker/engine/sequencer.hpp"

#include <array>
#include <cstdint>
#include <span>

namespace tracker::ui {

struct TrackTelemetry {
    bool playing = false;
    std::uint8_t songRow = 0;
    std::uint8_t chainStep = 0;
    std::uint8_t phraseStep = 0;
    std::uint8_t phrase = engine::model::kEmpty; // phrase id being played
    std::uint8_t note = engine::model::kEmpty;   // note sounding, or kEmpty
    std::uint8_t chain = engine::model::kEmpty;  // chain being walked, or kEmpty
    std::uint8_t table = engine::model::kEmpty;  // table running, or kEmpty
    std::uint8_t tableRow = 0;
    std::int16_t queued = engine::kLiveNone; // live mode: song row queued next, kLiveStop or kLiveNone
    bool queuedAtPhrase = false;              // ... at the end of the current phrase, not the chain
    float peak = 0.0f; // output level after the strip since the last frame, linear
};

// Live audio information for the side panels. When `live` is false the panels
// show a flat scope and empty meters.
struct AudioView {
    bool live = false;
    float peakLeft = 0.0f;  // linear 0..1
    float peakRight = 0.0f;
    std::span<const std::int8_t> scope; // empty = flat line
    int cpuPercent = 0;
    int bufferFrames = 0;
    std::uint32_t xruns = 0;
    std::uint32_t rtAllocations = 0; // allocations on the audio thread: must stay 0
};

// Live rack values as playing: [track][slot 0 strip, 1-8][param]. `valid` is
// false when nothing filled them (tests, no engine): screens then show the
// stored values only.
struct RackLive {
    bool valid = false;
    std::array<std::array<std::array<std::uint8_t, engine::model::kRackParams>, engine::model::kRackSlots + 1>,
               engine::model::kTrackCount>
        values{};
};

struct MixerLive {
    bool valid = false;
    std::array<std::array<std::uint8_t, engine::model::kRackParams>, engine::model::kMixerSlots> values{};
    float limiterDb = 0.0f; // master limiter gain reduction
};

// MIDI clock (M4.2): what the app is doing with it.
struct SyncView {
    bool clockOut = false;  // sending clock to a MIDI output
    bool clockIn = false;   // following clock from a MIDI input
    float externalBpm = 0;  // the followed clock's tempo, 0 = none heard yet
};

struct Telemetry {
    std::array<TrackTelemetry, engine::model::kTrackCount> tracks{};
    RackLive rack;
    MixerLive mixer;
    engine::PlayMode mode = engine::PlayMode::Stopped;
    AudioView audio;
    SyncView sync;

    bool anyPlaying() const noexcept
    {
        for (const TrackTelemetry& t : tracks) {
            if (t.playing) {
                return true;
            }
        }
        return false;
    }

    // Playing, or a note still sounding (e.g. an instrument preview).
    bool anySound() const noexcept
    {
        for (const TrackTelemetry& t : tracks) {
            if (t.playing || t.note != engine::model::kEmpty) {
                return true;
            }
        }
        return false;
    }
};

// Playback requests from the screens. The app implements it with engine
// commands; tests record the calls.
class Transport {
public:
    virtual ~Transport() = default;
    virtual void playSong(int row) = 0;
    virtual void playPhrase(int track, int phrase) = 0;
    // Loop one chain on one track.
    virtual void playChain(int /*track*/, int /*chain*/) {}
    virtual void stop() = 0;
    // Audition one note of an instrument on a track, held until stop().
    virtual void previewNote(int /*track*/, int /*instrument*/, int /*note*/) {}
    // Audition the WAV the File screen loaded (ProjectStore::loadAudition) on a track, until stop().
    virtual void auditionSample(int /*track*/) {}
    // Audition a table: one note of an instrument with the table running, until stop().
    virtual void playTable(int /*track*/, int /*instrument*/, int /*note*/, int /*table*/) {}
    // Live mode (M4.4): queue song row `row` on `track` (kLiveStop: stop it;
    // kLiveNone: cancel), or a whole row on every track. Starts live play if needed.
    // `atPhrase` (decision 0043): a playing track changes at its next phrase, not its chain's end.
    virtual void queueLive(int /*track*/, int /*row*/, bool /*atPhrase*/) {}
    virtual void queueLiveRow(int /*row*/) {}
};

} // namespace tracker::ui
