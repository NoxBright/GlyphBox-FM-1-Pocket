#pragma once

// Offline rendering (M1.8, DESIGN.md §5.5): the same engine as live playback,
// driven without an audio device, as fast as the CPU allows. Used by
// tracker-render, WAV export (later) and golden-audio tests.
// Not real-time code: it allocates.

#include "tracker/engine/model/song.hpp"
#include "tracker/engine/sample/sample_data.hpp"

#include <array>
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

} // namespace tracker::engine
