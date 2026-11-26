#include "tracker/engine/io/wav_writer.hpp"

#include <algorithm>
#include <cmath>

namespace tracker::engine::io {

namespace {

void put16(std::vector<std::uint8_t>& b, std::uint16_t v)
{
    b.push_back(static_cast<std::uint8_t>(v));
    b.push_back(static_cast<std::uint8_t>(v >> 8));
}

void put32(std::vector<std::uint8_t>& b, std::uint32_t v)
{
    for (int i = 0; i < 4; ++i) {
        b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
}

void putId(std::vector<std::uint8_t>& b, const char* id) { b.insert(b.end(), id, id + 4); }

} // namespace

std::uint64_t wavMaxFrames(std::size_t headerBytes, int channels, int bytesPerSample) noexcept
{
    const std::uint64_t blockAlign = static_cast<std::uint64_t>(std::max(1, channels)) * static_cast<std::uint64_t>(std::max(1, bytesPerSample));
    const std::uint64_t room = 0xFFFFFFFFull - (static_cast<std::uint64_t>(headerBytes) - 8u); // RIFF size = header - 8 + data
    return room / blockAlign;
}

std::vector<std::uint8_t> encodeWav16(std::span<const float> interleaved, int channels, int sampleRate)
{
    // Past 4 GB a WAV cannot say how long it is: cut to the whole frames that fit.
    const std::size_t perFrame = static_cast<std::size_t>(std::max(1, channels));
    const std::uint64_t frames = std::min<std::uint64_t>(interleaved.size() / perFrame, wavMaxFrames(44, channels, 2));
    interleaved = interleaved.first(static_cast<std::size_t>(frames) * perFrame);
    const auto dataBytes = static_cast<std::uint32_t>(interleaved.size() * 2);
    const auto ch = static_cast<std::uint16_t>(channels);
    std::vector<std::uint8_t> out;
    out.reserve(std::size_t{44} + dataBytes);
    putId(out, "RIFF");
    put32(out, 36 + dataBytes);
    putId(out, "WAVE");
    putId(out, "fmt ");
    put32(out, 16);
    put16(out, 1); // PCM
    put16(out, ch);
    put32(out, static_cast<std::uint32_t>(sampleRate));
    put32(out, static_cast<std::uint32_t>(sampleRate) * ch * 2u);
    put16(out, static_cast<std::uint16_t>(ch * 2u));
    put16(out, 16);
    putId(out, "data");
    put32(out, dataBytes);
    for (float f : interleaved) {
        const float c = std::isfinite(f) ? std::clamp(f, -1.0f, 1.0f) : 0.0f;
        const auto s = static_cast<std::int16_t>(std::lround(c * 32767.0f));
        put16(out, static_cast<std::uint16_t>(s));
    }
    return out;
}

std::vector<std::uint8_t> wavFloatHeader(std::uint64_t frames, int channels, int sampleRate)
{
    const auto ch = static_cast<std::uint16_t>(channels);
    frames = std::min(frames, wavMaxFrames(kFloatHeaderBytes, channels, 4)); // whole frames that RIFF can count
    const auto dataBytes = static_cast<std::uint32_t>(frames * ch * 4u);
    std::vector<std::uint8_t> out;
    out.reserve(kFloatHeaderBytes);
    putId(out, "RIFF");
    put32(out, static_cast<std::uint32_t>(kFloatHeaderBytes - 8) + dataBytes);
    putId(out, "WAVE");
    putId(out, "fmt ");
    put32(out, 18);
    put16(out, 3); // IEEE float
    put16(out, ch);
    put32(out, static_cast<std::uint32_t>(sampleRate));
    put32(out, static_cast<std::uint32_t>(sampleRate) * ch * 4u);
    put16(out, static_cast<std::uint16_t>(ch * 4u));
    put16(out, 32);
    put16(out, 0); // no extension
    putId(out, "fact");
    put32(out, 4);
    put32(out, static_cast<std::uint32_t>(frames));
    putId(out, "data");
    put32(out, dataBytes);
    return out;
}

std::vector<std::uint8_t> wavPcmHeader(std::uint64_t frames, int channels, int sampleRate, int bits)
{
    const auto ch = static_cast<std::uint16_t>(channels);
    const auto bytesPerSample = static_cast<std::uint32_t>(bits / 8);
    frames = std::min(frames, wavMaxFrames(kPcmHeaderBytes, channels, static_cast<int>(bytesPerSample))); // whole frames that RIFF can count
    const auto dataBytes = static_cast<std::uint32_t>(frames * ch * bytesPerSample);
    std::vector<std::uint8_t> out;
    out.reserve(kPcmHeaderBytes);
    putId(out, "RIFF");
    put32(out, static_cast<std::uint32_t>(kPcmHeaderBytes - 8) + dataBytes);
    putId(out, "WAVE");
    putId(out, "fmt ");
    put32(out, 16);
    put16(out, 1); // PCM
    put16(out, ch);
    put32(out, static_cast<std::uint32_t>(sampleRate));
    put32(out, static_cast<std::uint32_t>(sampleRate) * ch * bytesPerSample);
    put16(out, static_cast<std::uint16_t>(ch * bytesPerSample));
    put16(out, static_cast<std::uint16_t>(bits));
    putId(out, "data");
    put32(out, dataBytes);
    return out;
}

void appendPcm(std::span<const float> interleaved, int bits, std::uint32_t& rng, std::vector<std::uint8_t>& out)
{
    const double full = bits == 24 ? 8388607.0 : 32767.0;
    if (rng == 0) {
        rng = 0x9E3779B9u; // xorshift stays at 0 forever: the dither would be a fixed -1 LSB
    }
    const auto uniform = [&rng]() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return static_cast<double>(rng >> 8) / 16777216.0 - 0.5; // -0.5 .. 0.5 LSB
    };
    out.reserve(out.size() + interleaved.size() * static_cast<std::size_t>(bits / 8));
    for (float f : interleaved) {
        const double c = std::isfinite(f) ? std::clamp(static_cast<double>(f), -1.0, 1.0) : 0.0;
        const double dither = uniform() + uniform(); // triangular, -1 .. 1 LSB
        const auto s = static_cast<std::int32_t>(std::clamp(std::lround(c * full + dither), -static_cast<long>(full) - 1L,
                                                            static_cast<long>(full)));
        const auto u = static_cast<std::uint32_t>(s);
        out.push_back(static_cast<std::uint8_t>(u));
        out.push_back(static_cast<std::uint8_t>(u >> 8));
        if (bits == 24) {
            out.push_back(static_cast<std::uint8_t>(u >> 16));
        }
    }
}

void appendCueChunk(std::vector<std::uint8_t>& wav, std::span<const std::uint32_t> frames)
{
    if (wav.size() < 12 || frames.empty()) {
        return;
    }
    // No room in a RIFF's 4 GB for the markers: the WAV stays as it is, unmarked, rather than
    // saying it is shorter than it is.
    const std::uint64_t grown = wav.size() + (wav.size() % 2) + 12 + 24ull * frames.size();
    if (grown - 8 > 0xFFFFFFFFull) {
        return;
    }
    if (wav.size() % 2 != 0) {
        wav.push_back(0); // RIFF chunks start on even bytes
    }
    const auto count = static_cast<std::uint32_t>(frames.size());
    wav.insert(wav.end(), {'c', 'u', 'e', ' '});
    put32(wav, 4 + 24 * count);
    put32(wav, count);
    for (std::uint32_t i = 0; i < count; ++i) {
        put32(wav, i + 1);     // id
        put32(wav, frames[i]); // position (play order)
        wav.insert(wav.end(), {'d', 'a', 't', 'a'});
        put32(wav, 0);         // chunk start
        put32(wav, 0);         // block start
        put32(wav, frames[i]); // sample offset: the frame
    }
    const auto riff = static_cast<std::uint32_t>(std::min<std::size_t>(wav.size() - 8, 0xFFFFFFFFu));
    for (int b = 0; b < 4; ++b) {
        wav[static_cast<std::size_t>(4 + b)] = static_cast<std::uint8_t>(riff >> (8 * b));
    }
}

std::vector<std::uint8_t> encodeWavFloat(std::span<const float> interleaved, int channels, int sampleRate)
{
    const std::size_t perFrame = static_cast<std::size_t>(std::max(1, channels));
    const std::uint64_t frames = std::min<std::uint64_t>(interleaved.size() / perFrame, wavMaxFrames(kFloatHeaderBytes, channels, 4));
    std::vector<std::uint8_t> out = wavFloatHeader(frames, channels, sampleRate);
    const auto* raw = reinterpret_cast<const std::uint8_t*>(interleaved.data());
    out.insert(out.end(), raw, raw + static_cast<std::size_t>(frames) * perFrame * sizeof(float)); // little-endian hosts only (Windows, macOS)
    return out;
}

} // namespace tracker::engine::io
