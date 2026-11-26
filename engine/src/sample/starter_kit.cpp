#include "tracker/engine/sample/starter_kit.hpp"

#include "tracker/engine/sample/sample_params.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <string>

namespace tracker::engine {

namespace {

constexpr double kTwoPi = 6.283185307179586;
constexpr int kLoopPeriod = 367; // frames per cycle of C-3 at 48 kHz (130.79 Hz, 0.3 cents flat)

// Deterministic noise in -1..1.
struct Noise {
    std::uint32_t state = 0x1234567u;
    float next() noexcept
    {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>(static_cast<std::int32_t>(state)) / 2147483648.0f;
    }
};

// The last 5 ms of a one-shot fade to silence, so it never stops on a click.
void fadeOut(std::vector<float>& s, int rate)
{
    const std::size_t n = std::min(s.size(), static_cast<std::size_t>(std::max(1, rate / 200)));
    for (std::size_t i = 0; i < n; ++i) {
        s[s.size() - 1 - i] *= static_cast<float>(i) / static_cast<float>(n); // 0 at the very end
    }
}

std::vector<float> kick(int rate)
{
    const int n = rate * 45 / 100;
    std::vector<float> s(static_cast<std::size_t>(n));
    double phase = 0.0;
    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / rate;
        const double freq = 45.0 + 105.0 * std::exp(-t / 0.035); // pitch sweeps 150 -> 45 Hz
        phase += freq / rate;
        const double amp = std::exp(-t / 0.12);
        s[static_cast<std::size_t>(i)] = static_cast<float>(0.95 * amp * std::sin(kTwoPi * phase));
    }
    fadeOut(s, rate);
    return s;
}

std::vector<float> snare(int rate)
{
    const int n = rate / 4;
    std::vector<float> s(static_cast<std::size_t>(n));
    Noise noise;
    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / rate;
        const double tone = 0.45 * std::exp(-t / 0.05) * std::sin(kTwoPi * 185.0 * t);
        const double hiss = 0.55 * std::exp(-t / 0.07) * noise.next();
        s[static_cast<std::size_t>(i)] = static_cast<float>(tone + hiss);
    }
    fadeOut(s, rate);
    return s;
}

std::vector<float> hat(int rate)
{
    const int n = rate * 8 / 100;
    std::vector<float> s(static_cast<std::size_t>(n));
    Noise noise;
    noise.state = 0xBEEFu;
    float prev = 0.0f;
    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / rate;
        const float x = noise.next();
        const float high = x - prev; // crude high-pass: keeps the hiss bright
        prev = x;
        s[static_cast<std::size_t>(i)] = static_cast<float>(0.35 * std::exp(-t / 0.02)) * high;
    }
    fadeOut(s, rate);
    return s;
}

// A looping tone made of `harmonics`, `cycles` cycles per kLoopPeriod frames.
std::vector<float> tone(int periods, int cycles, int harmonics, bool oddOnly, double gain)
{
    const int n = kLoopPeriod * periods;
    std::vector<float> s(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double phase = static_cast<double>(i) * cycles / kLoopPeriod; // whole cycles at the loop point
        double v = 0.0;
        for (int k = 1; k <= harmonics; ++k) {
            if (oddOnly && k % 2 == 0) {
                continue;
            }
            v += std::sin(kTwoPi * phase * k) / k;
        }
        s[static_cast<std::size_t>(i)] = static_cast<float>(gain * v);
    }
    return s;
}

} // namespace

std::vector<std::shared_ptr<const SampleData>> makeStarterKit(int sampleRate)
{
    std::vector<std::shared_ptr<const SampleData>> kit;
    for (std::string_view name : kStarterKitNames) {
        kit.push_back(makeKitSound(std::string(kKitPrefix) + std::string(name), sampleRate));
    }
    return kit;
}

std::shared_ptr<const SampleData> makeKitSound(std::string_view slotName, int sampleRate)
{
    if (slotName.substr(0, kKitPrefix.size()) != kKitPrefix) {
        return nullptr;
    }
    const std::string_view name = slotName.substr(kKitPrefix.size());
    // The looping tones are defined at 48 kHz (whole cycles per loop); they are
    // played back at their own rate, so this holds whatever the output rate is.
    if (name == "KICK") {
        return makeSample(kick(sampleRate), 1, sampleRate, name);
    }
    if (name == "SNARE") {
        return makeSample(snare(sampleRate), 1, sampleRate, name);
    }
    if (name == "HAT") {
        return makeSample(hat(sampleRate), 1, sampleRate, name);
    }
    if (name == "BASS") {
        return makeSample(tone(64, 1, 8, false, 0.35), 1, 48000, name); // saw-like, C-3
    }
    if (name == "LEAD") {
        return makeSample(tone(32, 2, 9, true, 0.4), 1, 48000, name); // square-like, C-4
    }
    return nullptr;
}

std::vector<model::EditOp> starterProjectEdits(const model::Song& song)
{
    using namespace model;
    // Apply edits to a scratch copy so each op's `before` matches the state the
    // previous ops leave behind.
    auto scratch = std::make_unique<Song>(song);
    std::vector<EditOp> ops;
    auto add = [&](const std::vector<EditOp>& more) {
        for (const EditOp& op : more) {
            apply(*scratch, op);
            ops.push_back(op);
        }
    };

    for (int i = 0; i < kStarterKitSize; ++i) {
        const std::string slotName = std::string(kKitPrefix) + std::string(kStarterKitNames[static_cast<std::size_t>(i)]);
        add(setSampleFile(*scratch, i, slotName));

        Instrument inst = makeSampleInstrument(static_cast<std::uint8_t>(i), kStarterKitNames[static_cast<std::size_t>(i)]);
        SampleParams p = readSampleParams(inst);
        if (i == 3 || i == 4) { // bass and lead loop
            p.loop = LoopMode::Forward;
            p.rootNote = i == 3 ? 36 : 48; // C-3, C-4
        }
        writeSampleParams(inst, p);
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(&inst);
        const auto offset = static_cast<std::uint32_t>(offsetof(Song, instruments) + static_cast<std::size_t>(i) * sizeof(Instrument));
        add(makeEdits(*scratch, offset, std::span<const std::uint8_t>(bytes, sizeof(Instrument))));
    }
    return ops;
}

} // namespace tracker::engine
