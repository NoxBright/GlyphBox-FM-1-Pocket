#pragma once

// Decoded sample audio (DESIGN.md §5.3, decision 0014). Immutable once built:
// shared between the UI thread and the audio thread by pointer, never copied,
// and freed only on the UI thread (see SampleLibrary).

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tracker::engine {

// The engine's sample bank: the song's slots (model::kSampleSlots, 00-7F), then one the
// File screen auditions WAVs in (decision 0065). No song can name it: instruments read only
// slots below model::kSampleSlots.
inline constexpr int kAuditionSlot = 128;
// Auditions take turns between two slots: the one before can fade out while the next plays
// (a sample is dropped, cut dead, only when its slot is filled again).
inline constexpr int kAuditionSlots = 2;
inline constexpr int kSampleBankSlots = kAuditionSlot + kAuditionSlots;
// The largest WAV file read for a sample: 1 GB, about 93 minutes of 16-bit stereo at
// 48 kHz. Decoding needs about three times the file in memory at once.
inline constexpr std::uint64_t kMaxWavFileBytes = std::uint64_t{1} << 30;

struct SampleData {
    int channels = 1;            // 1 (mono) or 2 (stereo)
    int sampleRate = 48000;      // of the source file
    std::uint32_t frames = 0;
    float peak = 0.0f;           // largest absolute value (NORMALISE, decision 0032)
    std::vector<float> pcm;      // interleaved, frames * channels, -1..1
    std::string name;
    std::vector<std::uint32_t> cues; // the file's markers (cue points), frames in order, each < frames (decision 0063)

    float at(std::uint32_t frame, int channel) const noexcept
    {
        return pcm[static_cast<std::size_t>(frame) * static_cast<std::size_t>(channels) +
                   static_cast<std::size_t>(channel)];
    }
};

struct DecodeResult {
    std::shared_ptr<const SampleData> sample; // null on failure
    std::string error;
};

// Decodes a WAV file held in memory (any PCM bit depth or float; files with
// more than two channels keep the first two), with its cue points. Pure: no file access, so the
// engine stays free of OS calls; the caller reads the file. Not real-time safe.
DecodeResult decodeWav(std::span<const std::uint8_t> bytes, std::string_view name);

// Builds a sample from floats already in memory (tests, generated waveforms).
std::shared_ptr<const SampleData> makeSample(std::vector<float> interleaved, int channels, int sampleRate,
                                             std::string_view name);

} // namespace tracker::engine
