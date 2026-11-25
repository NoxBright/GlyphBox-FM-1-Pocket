#pragma once

// WAV encoding for offline renders and golden audio (M1.8). Pure: no file access.

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tracker::engine::io {

// The most whole frames a WAV with a `headerBytes` header can declare: RIFF sizes are
// 32-bit, so a longer file is cut to this many frames (never to part of a frame).
std::uint64_t wavMaxFrames(std::size_t headerBytes, int channels, int bytesPerSample) noexcept;

// 16-bit PCM WAV of interleaved floats (-1..1, clamped, rounded to nearest).
// Deterministic: the same floats always give the same bytes.
std::vector<std::uint8_t> encodeWav16(std::span<const float> interleaved, int channels, int sampleRate);

// 32-bit float WAV (M4.1 export): the engine's samples exactly, nothing rounded.
// The header alone, for writers that stream the samples after it (and rewrite
// the header with the final frame count at the end); kFloatHeaderBytes long.
inline constexpr std::size_t kFloatHeaderBytes = 58;
std::vector<std::uint8_t> wavFloatHeader(std::uint64_t frames, int channels, int sampleRate);
std::vector<std::uint8_t> encodeWavFloat(std::span<const float> interleaved, int channels, int sampleRate);

// 16- or 24-bit PCM WAV for export (M5.D5): the header alone (kPcmHeaderBytes),
// and the samples, appended a block at a time. Each sample gets triangular
// (TPDF) dither of +-1 LSB before rounding, so quiet passages fade into noise
// instead of distorting. `rng` carries the dither between calls: the same
// floats and starting state always give the same bytes, however they are split.
inline constexpr std::size_t kPcmHeaderBytes = 44;
std::vector<std::uint8_t> wavPcmHeader(std::uint64_t frames, int channels, int sampleRate, int bits);
void appendPcm(std::span<const float> interleaved, int bits, std::uint32_t& rng, std::vector<std::uint8_t>& out);

// Appends a `cue ` chunk to a whole WAV file in `wav` (its data chunk last, as every
// encoder here writes it), one marker per frame in `frames`, and corrects the RIFF size.
// Audio editors show them as markers; the importer slices at them (decision 0063).
void appendCueChunk(std::vector<std::uint8_t>& wav, std::span<const std::uint32_t> frames);

} // namespace tracker::engine::io
