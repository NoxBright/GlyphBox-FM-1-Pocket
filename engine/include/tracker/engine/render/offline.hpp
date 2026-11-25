#pragma once

// Offline rendering (M1.8, DESIGN.md §5.5): the same engine as live playback,
// driven without an audio device, as fast as the CPU allows. Used by
// tracker-render, WAV export (later) and golden-audio tests.
// Not real-time code: it allocates.

#include "tracker/engine/engine.hpp"
#include "tracker/engine/model/song.hpp"
#include "tracker/engine/sample/sample_data.hpp"

#include <array>
#include <atomic>
#include <span>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tracker::engine {

using SampleBank = std::array<std::shared_ptr<const SampleData>, model::kSampleSlots>;

// The samples a song's slots call for that can be made without files: every
// "KIT:<NAME>" slot gets its starter kit sound. Other slots stay empty, and
// each non-empty one adds a line to `missing` (if given).
SampleBank kitSamplesFor(const model::Song& song, int sampleRate, std::vector<std::string>* missing = nullptr);

struct RenderResult {
    std::vector<float> stereo;  // interleaved L R, frames * 2
    std::uint64_t events = 0;   // sequencer events played
    float peak = 0.0f;          // largest absolute sample
};

// Plays `song` from song row `startRow` for `frames` frames at `sampleRate`.
// Deterministic: the same inputs give bit-identical output on one platform.
RenderResult renderSong(const model::Song& song, const SampleBank& samples, int sampleRate, std::uint64_t frames,
                        int startRow = 0);

// --- Export (M4.1, decision 0033) ------------------------------------------------------

// Where an export's audio goes, a block at a time (files, in the app). Stream 0
// is the mix; stream 1 + i is stem i, in StemTaps order (tracks 1-8, send A,
// send B). Return false to abort (a write failed).
class ExportSink {
public:
    virtual ~ExportSink() = default;
    virtual bool write(int stream, std::span<const float> stereo) = 0;
};

struct ExportOptions {
    int startRow = 0;
    bool stems = false;          // also the per-track and send-return streams
    double maxTailSeconds = 20.0; // after the song ends: until silent, at most this long
    double maxSongSeconds = 3600.0;
    static constexpr float kSilence = 1.0e-5f;        // about -100 dB
    static constexpr double kSilentSeconds = 0.25;    // this long under kSilence ends the tail
};

struct ExportReport {
    std::uint64_t songFrames = 0; // the song itself: to the frame its pass ended (or where it was cut)
    std::uint64_t frames = 0;     // written, tail included
    bool ended = false;           // the song reached its end (false: cut, cancelled or failed)
    bool cancelled = false;
    bool failed = false;          // the sink refused a write
    float peak = 0.0f;            // of the mix
    std::array<float, StemTaps::kCount> stemPeaks{};
    std::uint64_t events = 0;
};

// Plays `song` once from `startRow` (Command PlaySongOnce: the song's first
// pass, then its tail), as fast as the CPU allows, through the same engine as
// live playback. Bit-identical to playing the song live from a stop, on the
// same platform. `framesDone` (if given) counts progress for another thread;
// setting `cancel` stops it early.
ExportReport exportSong(const model::Song& song, const SampleBank& samples, int sampleRate, const ExportOptions& options,
                        ExportSink& sink, std::atomic<std::uint64_t>* framesDone = nullptr,
                        const std::atomic<bool>* cancel = nullptr);

// --- Bounce (decision 0063) -------------------------------------------------------------

struct BounceOptions {
    double maxTailSeconds = 10.0;   // after the phrase: until silent, at most this long
    double maxPhraseSeconds = 120.0; // a phrase longer than this (a very slow groove) is cut
};

struct BounceResult {
    std::vector<float> stereo;          // interleaved L R: the phrase once and its tail
    std::vector<std::uint32_t> hits;    // frames where a step's note starts, in order, no repeats
    std::uint64_t phraseFrames = 0;     // to the frame the pass ended
    bool ended = false;                 // the pass reached its end (false: cut)
    float peak = 0.0f;
};

// Plays phrase `phrase` once on `track`, alone, from a stop, through the same engine as
// live playback (the track's rack, the shared delay and reverb, the master), then lets it
// ring until silent. Retriggers (0R) and legato notes (0G) are not hits.
BounceResult bouncePhrase(const model::Song& song, const SampleBank& samples, int sampleRate, int track, int phrase,
                          const BounceOptions& options = {});

} // namespace tracker::engine
