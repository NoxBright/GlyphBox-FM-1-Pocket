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

std::vector<std::uint8_t> encodeWav16(std::span<const float> interleaved, int channels, int sampleRate)
{
    const auto dataBytes = static_cast<std::uint32_t>(interleaved.size() * 2);
    const auto ch = static_cast<std::uint16_t>(channels);
    std::vector<std::uint8_t> out;
    out.reserve(44 + dataBytes);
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
    const std::uint64_t bytes64 = frames * ch * 4u;
    const auto dataBytes = static_cast<std::uint32_t>(std::min<std::uint64_t>(bytes64, 0xFFFFFFFFu - kFloatHeaderBytes));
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
    put32(out, static_cast<std::uint32_t>(std::min<std::uint64_t>(frames, 0xFFFFFFFFu)));
    putId(out, "data");
    put32(out, dataBytes);
    return out;
}

std::vector<std::uint8_t> wavPcmHeader(std::uint64_t frames, int channels, int sampleRate, int bits)
{
    const auto ch = static_cast<std::uint16_t>(channels);
    const auto bytesPerSample = static_cast<std::uint32_t>(bits / 8);
    const std::uint64_t bytes64 = frames * ch * bytesPerSample;
    const auto dataBytes = static_cast<std::uint32_t>(std::min<std::uint64_t>(bytes64, 0xFFFFFFFFu - kPcmHeaderBytes));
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

std::vector<std::uint8_t> encodeWavFloat(std::span<const float> interleaved, int channels, int sampleRate)
{
    std::vector<std::uint8_t> out = wavFloatHeader(interleaved.size() / static_cast<std::size_t>(std::max(1, channels)), channels, sampleRate);
    const auto* raw = reinterpret_cast<const std::uint8_t*>(interleaved.data());
    out.insert(out.end(), raw, raw + interleaved.size() * sizeof(float)); // little-endian hosts only (Windows, macOS)
    return out;
}

} // namespace tracker::engine::io
