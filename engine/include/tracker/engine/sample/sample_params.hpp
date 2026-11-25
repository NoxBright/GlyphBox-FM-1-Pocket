#pragma once

// The Sample instrument's settings, as a typed view of Instrument::params
// (DESIGN.md §6, decision 0014). Byte layout inside the 48-byte block:
//
//   0      sample slot 00-7F
//   1      volume 00-FF            (gain = (v / FF)^2, see volumeGain())
//   2      root note 00-77         (this note plays the sample at its own speed; default C-4)
//   3      fine tune, signed       (1/128 semitone per step: -128..127)
//   4-5    start      0000-FFFF    (fraction of the sample's length, little-endian)
//   6-7    end        0000-FFFF    (FFFF = the very end)
//   8-9    loop start 0000-FFFF
//   10     loop mode               (0 off, 1 forward)
//   11     resampler               (0 cubic, 1 windowed sinc; decision 0031)
//   12-23  other types' settings (chip_params.hpp)
//   24     reverse                 (0 off, 1 plays the region backwards; decision 0032)
//   25     normalise               (0 off, 1 scales the sample so its peak is 0 dB)
//   26     slices                  (0 off, 2-40h: the region in equal slices, one per note)
//   32-36  the envelope (chip_params.hpp)

#include "tracker/engine/model/song.hpp"

#include <cstdint>
#include <span>
#include <string_view>

namespace tracker::engine {

enum class LoopMode : std::uint8_t { Off = 0, Forward = 1 };
enum class Resampler : std::uint8_t { Cubic = 0, Sinc = 1 };

struct SampleParams {
    std::uint8_t sampleSlot = 0;
    std::uint8_t volume = 0xC0;
    std::uint8_t rootNote = 48; // C-4
    std::int8_t fineTune = 0;
    std::uint16_t start = 0x0000;
    std::uint16_t end = 0xFFFF;
    std::uint16_t loopStart = 0x0000;
    LoopMode loop = LoopMode::Off;
    Resampler resampler = Resampler::Cubic;
    bool reverse = false;
    bool normalise = false;
    std::uint8_t slices = 0; // 0 or 1: off; 2-64 equal slices

    bool operator==(const SampleParams&) const = default;
};

namespace sample_param {
inline constexpr int kSlot = 0;
inline constexpr int kVolume = 1;
inline constexpr int kRootNote = 2;
inline constexpr int kFineTune = 3;
inline constexpr int kStart = 4;     // 2 bytes
inline constexpr int kEnd = 6;       // 2 bytes
inline constexpr int kLoopStart = 8; // 2 bytes
inline constexpr int kLoopMode = 10;
inline constexpr int kResampler = 11;
inline constexpr int kReverse = 24;
inline constexpr int kNormalise = 25;
inline constexpr int kSlices = 26;
inline constexpr int kMaxSlices = model::kSliceCount;
} // namespace sample_param

SampleParams readSampleParams(const model::Instrument& inst) noexcept;

// Where slice `k` (0 to n) of the region [startFrame, endFrame) of an n-slice sample begins (k = n:
// where the last one ends). A slice start of 0000 (or none: `starts` null) is where n equal
// slices would put it; a set one is a point into the sample's `frames`. Starts never go back
// before the previous one or past the end (decision 0056).
std::uint32_t sliceStartFrame(std::uint32_t startFrame, std::uint32_t endFrame, int n, int k,
                              const model::SliceStarts* starts, std::uint32_t frames) noexcept;
void writeSampleParams(model::Instrument& inst, const SampleParams& p) noexcept;

// A Sample instrument with default settings, playing `slot`.
model::Instrument makeSampleInstrument(std::uint8_t slot, std::string_view name) noexcept;

// Volume byte -> linear gain. Squared, so the scale feels even to the ear:
// FF = 1.0 (0 dB), C0 = 0.57 (-5 dB), 80 = 0.25 (-12 dB), 40 = 0.06 (-24 dB), 00 = silence.
constexpr float volumeGain(std::uint8_t v) noexcept
{
    const float x = static_cast<float>(v) / 255.0f;
    return x * x;
}

// A 16-bit point (0000-FFFF) -> frame index in a sample of `frames` frames.
// 0000 = the first frame, FFFF = one past the last frame.
constexpr std::uint32_t pointToFrame(std::uint16_t point, std::uint32_t frames) noexcept
{
    return static_cast<std::uint32_t>((static_cast<std::uint64_t>(point) + (point == 0xFFFF ? 1u : 0u)) * frames /
                                      0x10000u);
}

} // namespace tracker::engine
