#pragma once

// WAV encoding for offline renders and golden audio (M1.8). Pure: no file access.

#include <cstdint>
#include <span>
#include <vector>

namespace tracker::engine::io {

// 16-bit PCM WAV of interleaved floats (-1..1, clamped, rounded to nearest).
// Deterministic: the same floats always give the same bytes.
std::vector<std::uint8_t> encodeWav16(std::span<const float> interleaved, int channels, int sampleRate);

} // namespace tracker::engine::io
