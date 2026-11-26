// M3.3: the v1 rack effects, measured.

#include "tracker/engine/denormals.hpp"
#include "tracker/engine/rack/bus_effects.hpp"
#include "tracker/engine/rack/effect_info.hpp"
#include "tracker/engine/rack/effects.hpp"
#include "tracker/engine/sample/starter_kit.hpp"

#include <doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <vector>

using namespace tracker::engine;
using namespace tracker::engine::model;

namespace {

constexpr int kRate = 48000;
constexpr double kPi = 3.14159265358979323846;

std::vector<float> sine(double hz, int frames, float amp = 0.5f)
{
    std::vector<float> x(static_cast<std::size_t>(frames) * 2);
    for (int i = 0; i < frames; ++i) {
        const float v = amp * static_cast<float>(std::sin(2.0 * kPi * hz * i / kRate));
        x[static_cast<std::size_t>(2 * i)] = v;
        x[static_cast<std::size_t>(2 * i + 1)] = v;
    }
    return x;
}

float rms(const std::vector<float>& x, int from)
{
    double s = 0.0;
    int n = 0;
    for (std::size_t i = static_cast<std::size_t>(from) * 2; i < x.size(); i += 2) {
        s += static_cast<double>(x[i]) * x[i];
        ++n;
    }
    return static_cast<float>(std::sqrt(s / std::max(1, n)));
}

float peakOf(const std::vector<float>& x, int from)
{
    float p = 0.0f;
    for (std::size_t i = static_cast<std::size_t>(from) * 2; i < x.size(); i += 2) {
        p = std::max(p, std::fabs(x[i]));
    }
    return p;
}

double gainDb(const std::vector<float>& out, const std::vector<float>& in, int from)
{
    return 20.0 * std::log10(rms(out, from) / rms(in, from));
}

// An effect of `type` at its defaults, with some parameters overridden.
std::unique_ptr<Effect> make(EffectType type, std::initializer_list<std::pair<int, std::uint8_t>> overrides = {})
{
    RackSlot s = defaultSlot(type);
    for (const auto& [i, v] : overrides) {
        s.params[static_cast<std::size_t>(i)] = v;
    }
    auto e = createEffect(type);
    REQUIRE(e != nullptr);
    e->reset(kRate, s.params.data());
    return e;
}

std::vector<float> run(Effect& e, std::vector<float> x)
{
    e.process(x.data(), static_cast<int>(x.size() / 2));
    return x;
}

// Byte for an exponential parameter value.
std::uint8_t expByte(float min, float max, float v)
{
    return static_cast<std::uint8_t>(std::lround(255.0 * std::log(v / min) / std::log(max / min)));
}

} // namespace

TEST_CASE("filter: low-pass, high-pass and band-pass at 1 kHz do what they say")
{
    const std::uint8_t cut = expByte(20.0f, 20000.0f, 1000.0f);
    const auto low = sine(100.0, 9600);
    const auto high = sine(8000.0, 9600);
    auto lp = make(EffectType::Filter, {{0, 0x00}, {1, cut}, {2, 0x00}});
    CHECK(gainDb(run(*lp, low), low, 4800) > -1.0);
    lp = make(EffectType::Filter, {{0, 0x00}, {1, cut}, {2, 0x00}});
    CHECK(gainDb(run(*lp, high), high, 4800) < -30.0); // 3 octaves above: 12 dB/octave

    auto hp = make(EffectType::Filter, {{0, 0x80}, {1, cut}, {2, 0x00}});
    CHECK(gainDb(run(*hp, high), high, 4800) > -1.0);
    hp = make(EffectType::Filter, {{0, 0x80}, {1, cut}, {2, 0x00}});
    CHECK(gainDb(run(*hp, low), low, 4800) < -30.0);

    const auto mid = sine(1000.0, 9600);
    auto bp = make(EffectType::Filter, {{0, 0xFF}, {1, cut}, {2, 0x00}});
    CHECK(std::fabs(gainDb(run(*bp, mid), mid, 4800)) < 1.0); // unity at the centre

    // Resonance lifts the cutoff frequency.
    auto res = make(EffectType::Filter, {{0, 0x00}, {1, cut}, {2, 0xFF}});
    CHECK(gainDb(run(*res, mid), mid, 4800) > 15.0);
}

TEST_CASE("filter: a full-range cutoff sweep has no zipper (M3 exit criterion, measured)")
{
    // The cutoff jumps 00 -> FF in 16 steps of 16, one every 256 frames, over a 440 Hz tone.
    // Zipper noise shows up as spikes in the second difference; compare with the same sweep un-smoothed.
    auto sweep = [](bool snap) {
        auto f = make(EffectType::Filter, {{0, 0x00}, {1, 0x00}, {2, 0x40}});
        std::vector<float> x = sine(440.0, 256 * 17);
        for (int step = 0; step < 17; ++step) {
            f->setParam(1, static_cast<std::uint8_t>(std::min(255, step * 16)), snap);
            f->process(x.data() + static_cast<std::ptrdiff_t>(step) * 512, 256);
        }
        float worst = 0.0f;
        for (std::size_t i = 4; i < x.size(); i += 2) {
            worst = std::max(worst, std::fabs(x[i] - 2.0f * x[i - 2] + x[i - 4]));
        }
        return worst;
    };
    const float smooth = sweep(false);
    const float stepped = sweep(true);
    MESSAGE("largest second difference: smoothed ", smooth, ", stepped ", stepped);
    CHECK(smooth < stepped * 0.5f);
    CHECK(smooth < 0.05f); // a 0.5-amplitude 440 Hz sine alone has a second difference of 0.0042
}

TEST_CASE("bit crush: 1 bit leaves two levels, the sign, however quiet; silence stays silent; a low rate holds samples")
{
    const auto x = sine(220.0, 4800, 0.9f);
    auto c = make(EffectType::BitCrush, {{0, 0x00}});
    const auto y = run(*c, x);
    for (std::size_t i = 0; i < y.size(); ++i) {
        if (std::fabs(x[i]) < 1e-5f) {
            CHECK(y[i] == 0.0f); // the sine's own zero crossings
            continue;
        }
        CHECK((y[i] == -0.5f || y[i] == 0.5f)); // decision 0051: two levels while there is sound
        CHECK((y[i] > 0.0f) == (x[i] > 0.0f));
    }
    // Silence in, silence out: no +0.5 DC on a quiet track.
    auto s = make(EffectType::BitCrush, {{0, 0x00}});
    const auto quietTrack = run(*s, std::vector<float>(2 * 4800, 0.0f));
    CHECK(*std::max_element(quietTrack.begin(), quietTrack.end()) == 0.0f);
    CHECK(*std::min_element(quietTrack.begin(), quietTrack.end()) == 0.0f);
    // A quiet signal (-14 dB, under half scale) still comes through as the same square wave.
    auto q = make(EffectType::BitCrush, {{0, 0x00}});
    const auto quiet = run(*q, sine(220.0, 4800, 0.2f));
    CHECK(*std::max_element(quiet.begin(), quiet.end()) == 0.5f);
    CHECK(*std::min_element(quiet.begin(), quiet.end()) == -0.5f);
    auto h = make(EffectType::BitCrush, {{1, 0x00}}); // 300 Hz
    const auto z = run(*h, x);
    int changes = 0;
    for (std::size_t i = 2; i < z.size(); i += 2) {
        changes += z[i] != z[i - 2] ? 1 : 0;
    }
    CHECK(changes == doctest::Approx(4800.0 * 300.0 / kRate).epsilon(0.1));
    auto clean = make(EffectType::BitCrush); // defaults: 16 bits, full rate
    const auto w = run(*clean, x);
    for (std::size_t i = 0; i < w.size(); ++i) {
        CHECK(std::fabs(w[i] - x[i]) < 1.0f / 32768.0f);
    }
}

TEST_CASE("EQ: flat at 80s; each band lifts its own frequencies by about 15 dB")
{
    const auto x = sine(440.0, 4800);
    auto flat = make(EffectType::Eq);
    const auto y = run(*flat, x);
    for (std::size_t i = 0; i < y.size(); ++i) {
        CHECK(std::fabs(y[i] - x[i]) < 1e-4f);
    }
    const auto low = sine(50.0, 19200);
    auto l = make(EffectType::Eq, {{0, 0xFF}});
    CHECK(gainDb(run(*l, low), low, 9600) > 13.0);
    const auto mid = sine(1006.0, 9600);
    auto m = make(EffectType::Eq, {{1, 0xFF}});
    CHECK(gainDb(run(*m, mid), mid, 4800) == doctest::Approx(14.9).epsilon(0.05));
    const auto high = sine(14000.0, 9600);
    auto h = make(EffectType::Eq, {{3, 0x00}}); // cut
    CHECK(gainDb(run(*h, high), high, 4800) < -13.0);
}

TEST_CASE("EQ: a glide ends exactly where a jump to the same value would (M5.B3)")
{
    // The coefficients follow a glide every 8 frames. A 5 ms glide (240 frames) that starts at frame 0
    // ends on frame 239, between two of those, so before the fix the last design was 7 frames short and
    // the low shelf stayed about 0.4 dB under its target until the next change.
    const auto low = sine(50.0, 19200);
    auto glided = make(EffectType::Eq);
    glided->setParam(0, 0xFF, false);
    auto jumped = make(EffectType::Eq, {{0, 0xFF}});
    const auto a = run(*glided, low);
    const auto b = run(*jumped, low);
    float largest = 0.0f;
    for (std::size_t i = 2 * 14400; i < a.size(); ++i) { // long after the glide and its transient
        largest = std::max(largest, std::fabs(a[i] - b[i]));
    }
    CHECK(largest < 1e-4f);
}

TEST_CASE("a filter's decaying tail never turns into denormal numbers on the audio thread (M5.B3)")
{
    // One click into a resonant low-pass, then ten seconds of silence: the tail decays exponentially.
    // Plain floats pass through the denormal range (slow on x86) before reaching zero; with
    // the engine's flush-to-zero they go straight to zero.
    auto f = make(EffectType::Filter, {{2, 0xC0}});
    std::vector<float> x(static_cast<std::size_t>(kRate) * 10 * 2, 0.0f);
    x[0] = x[1] = 1.0f;
    int subnormal = 0;
    {
        const ScopedFlushDenormals flush;
        f->process(x.data(), kRate * 10);
        for (float v : x) {
            subnormal += std::fpclassify(v) == FP_SUBNORMAL ? 1 : 0;
        }
    }
    CHECK(subnormal == 0);
    CHECK(x.back() == 0.0f);
    // And the mode comes back afterwards: outside the scope a denormal is kept.
    volatile float tiny = std::numeric_limits<float>::min();
    CHECK(std::fpclassify(tiny * 0.5f) == FP_SUBNORMAL);
}

TEST_CASE("compressor: a loud tone settles at threshold + over/ratio; a quiet one passes")
{
    // Threshold about -24 dB, ratio 4:1, fast attack.
    const std::uint8_t t = 0x80;
    const std::uint8_t r = expByte(1.0f, 20.0f, 4.0f);
    const float threshold = paramValue(effectInfo(EffectType::Compressor).params[0], t);
    const float ratio = paramValue(effectInfo(EffectType::Compressor).params[1], r);
    const auto loud = sine(200.0, 48000, 1.0f);
    auto c = make(EffectType::Compressor, {{0, t}, {1, r}, {2, 0x40}, {3, 0x80}});
    const auto y = run(*c, loud);
    const double expected = threshold + (0.0 - threshold) / ratio; // dB peak
    CHECK(20.0 * std::log10(peakOf(y, 24000)) == doctest::Approx(expected).epsilon(0.08));

    const auto quiet = sine(200.0, 24000, 0.01f); // -40 dB
    auto q = make(EffectType::Compressor, {{0, t}, {1, r}});
    CHECK(std::fabs(gainDb(run(*q, quiet), quiet, 12000)) < 0.1);
}

TEST_CASE("chorus: no mix leaves the sound alone; mixed in it changes it, within bounds")
{
    const auto x = sine(330.0, 9600);
    auto none = make(EffectType::Chorus, {{2, 0x00}});
    CHECK(run(*none, x) == x);
    auto c = make(EffectType::Chorus, {{1, 0xFF}, {2, 0x80}, {3, 0x80}});
    const auto y = run(*c, x);
    CHECK(y != x);
    CHECK(peakOf(y, 0) < 2.0f);
    CHECK(rms(y, 4800) > 0.1f);
}

TEST_CASE("delay: an impulse echoes at TIME, again at twice TIME, quieter")
{
    const std::uint8_t time = expByte(10.0f, 500.0f, 100.0f);
    const float ms = paramValue(effectInfo(EffectType::Delay).params[0], time);
    auto d = make(EffectType::Delay, {{0, time}, {1, 0x86}, {2, 0xFF}, {3, 0xFF}});
    std::vector<float> x(static_cast<std::size_t>(14000) * 2, 0.0f);
    x[0] = x[1] = 1.0f;
    const auto y = run(*d, x);
    auto argmax = [&](int from, int to) {
        int best = from;
        for (int i = from; i < to; ++i) {
            if (std::fabs(y[static_cast<std::size_t>(2 * i)]) > std::fabs(y[static_cast<std::size_t>(2 * best)])) {
                best = i;
            }
        }
        return best;
    };
    const int frames = static_cast<int>(std::lround(ms * kRate / 1000.0f));
    const int first = argmax(10, frames + frames / 2);
    const int second = argmax(frames + frames / 2, 14000);
    CHECK(std::abs(first - frames) <= 1);
    CHECK(std::abs(second - 2 * frames) <= 2);
    CHECK(std::fabs(y[static_cast<std::size_t>(2 * second)]) < std::fabs(y[static_cast<std::size_t>(2 * first)]));
}

TEST_CASE("every effect: random input and random parameter changes stay finite; reset clears state")
{
    std::uint32_t rng = 99;
    auto rnd = [&] {
        rng = rng * 1664525u + 1013904223u;
        return rng;
    };
    for (EffectType t : kEffectTypes) {
        if (t == EffectType::None) {
            continue;
        }
        CAPTURE(effectInfo(t).name);
        auto e = make(t);
        std::vector<float> x(512 * 2);
        for (int block = 0; block < 200; ++block) {
            for (float& v : x) {
                v = static_cast<float>(rnd() >> 8) / 8388608.0f - 1.0f;
            }
            if (block % 3 == 0) {
                e->setParam(static_cast<int>(rnd() % 16), static_cast<std::uint8_t>(rnd() >> 24), (rnd() & 1) != 0);
            }
            e->process(x.data(), 512);
            for (float v : x) {
                REQUIRE(std::isfinite(v));
                REQUIRE(std::fabs(v) < 100.0f);
            }
        }
        const RackSlot d = defaultSlot(t);
        e->reset(kRate, d.params.data());
        std::vector<float> silence(4096 * 2, 0.0f);
        e->process(silence.data(), 4096);
        CHECK(peakOf(silence, 0) == 0.0f);
    }
}

namespace {

// The reverb's tail, 0.4-0.8 s after a 0.3 s sine at `hz` stops, as RMS.
double reverbTail(int rate, double hz)
{
    Reverb rv;
    const std::uint8_t params[3] = {0xC0, 0xFF, 0x00}; // big room, full damping, no predelay
    rv.reset(rate, params);
    const int frames = rate; // 1 s
    std::vector<float> x(static_cast<std::size_t>(frames) * 2, 0.0f);
    for (int i = 0; i < rate * 3 / 10; ++i) {
        const auto v = static_cast<float>(0.5 * std::sin(2.0 * kPi * hz * i / rate));
        x[static_cast<std::size_t>(2 * i)] = v;
        x[static_cast<std::size_t>(2 * i + 1)] = v;
    }
    rv.process(x.data(), frames);
    double s = 0.0;
    int n = 0;
    for (int i = rate * 4 / 10; i < rate * 8 / 10; ++i) {
        s += static_cast<double>(x[static_cast<std::size_t>(2 * i)]) * x[static_cast<std::size_t>(2 * i)];
        ++n;
    }
    return std::sqrt(s / n);
}

} // namespace

TEST_CASE("reverb damping sounds the same at 48, 96 and 192 kHz")
{
    // How much darker a 6 kHz tail is than a 300 Hz one: set by DAMP, not by the rate.
    auto darkness = [](int rate) { return 20.0 * std::log10(reverbTail(rate, 300.0) / reverbTail(rate, 6000.0)); };
    const double at48 = darkness(48000);
    MESSAGE("6 kHz tail below 300 Hz: 48k ", at48, " dB, 96k ", darkness(96000), " dB, 192k ", darkness(192000), " dB");
    CHECK(at48 > 6.0); // full damping does darken it
    CHECK(std::fabs(darkness(96000) - at48) < 3.0);
    CHECK(std::fabs(darkness(192000) - at48) < 3.0);
}

TEST_CASE("bit crush RATE at its top takes every sample, at any engine rate")
{
    for (int rate : {48000, 96000, 192000}) {
        RackSlot s = defaultSlot(EffectType::BitCrush);
        s.params[0] = 0xFF; // as many bits as it has
        s.params[2] = 0xFF; // all wet
        REQUIRE(s.params[1] == 0xFF); // RATE's default: the top
        auto e = createEffect(EffectType::BitCrush);
        e->reset(rate, s.params.data());
        std::vector<float> x(2000);
        for (std::size_t i = 0; i < x.size(); ++i) {
            x[i] = static_cast<float>(i / 2) / 2000.0f; // a slow ramp: every frame differs
        }
        const std::vector<float> in = x;
        e->process(x.data(), static_cast<int>(x.size() / 2));
        float worst = 0.0f;
        for (std::size_t i = 0; i < x.size(); ++i) {
            worst = std::max(worst, std::fabs(x[i] - in[i]));
        }
        INFO("rate ", rate);
        CHECK(worst <= 1.0f / 32768.0f); // only the bit depth's rounding: no held samples
    }
}

TEST_CASE("filter: changing MODE while it plays cross-fades instead of jumping")
{
    // Byte for HIGH: the first whose value is 1.
    int high = 0;
    while (high < 256 && static_cast<int>(paramValue(effectInfo(EffectType::Filter).params[0], static_cast<std::uint8_t>(high))) != 1) {
        ++high;
    }
    REQUIRE(high < 256);
    auto e = make(EffectType::Filter, {{1, 0xA0}}); // a cutoff the 200 Hz tone passes as low
    std::vector<float> x = sine(200.0, 4800);
    e->process(x.data(), 2400);
    e->setParam(0, static_cast<std::uint8_t>(high), false); // as an FX command would
    e->process(x.data() + 4800, 2400);
    float worst = 0.0f;
    for (int i = 2400 - 50; i < 2400 + 400; ++i) {
        worst = std::max(worst, std::fabs(x[static_cast<std::size_t>(2 * i)] - x[static_cast<std::size_t>(2 * (i - 1))]));
    }
    // A 200 Hz sine at 0.5 moves at most 0.013 a sample; a switch in one sample jumps by ~0.5.
    CHECK(worst < 0.03f);
}

TEST_CASE("the starter kit's drums fade to silence at their end, so they never click off")
{
    const auto kit = makeStarterKit(48000);
    for (int i : {0, 1, 2}) { // KICK, SNARE, HAT: one-shots (BASS and LEAD loop)
        const SampleData& d = *kit[static_cast<std::size_t>(i)];
        float tail = 0.0f;
        for (std::uint32_t f = d.frames - 8; f < d.frames; ++f) {
            tail = std::max(tail, std::fabs(d.at(f, 0)));
        }
        INFO("sound ", kStarterKitNames[static_cast<std::size_t>(i)]);
        CHECK(tail < 1.0e-3f); // under -60 dB
    }
}
