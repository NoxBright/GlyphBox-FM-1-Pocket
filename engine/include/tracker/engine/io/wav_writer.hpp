#pragma once

// WAV encoding for offline renders and golden audio (M1.8). Pure: no file access.

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tracker::engine::io {

// 16-bit PCM WAV of interleaved floats (-1..1, clamped, rounded to nearest).
// Deterministic: the same floats always give the same bytes.
std::vector<std::uint8_t> encodeWav16(std::span<const float> interleaved, int channels, int sampleRate);

// 32-bit float WAV (M4.1 export): the engine's samples exactly, nothing rounded.
// The header alone, for writers that stream the samples after it (and rewrite
// the header with the final frame count at the end); kFloatHeaderBytes long.
inline constexpr std::size_t kFloatHeaderBytes = 58;
std::vector<std::uint8_t> wavFloatHeader(std::uint64_t frames, int channels, int sampleRate);
std::vector<std::uint8_t> encodeWavFloat(std::span<const float> interleaved, int channels, int sampleRate);

} // namespace tracker::engine::io
