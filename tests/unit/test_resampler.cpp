// M3.6: the windowed-sinc resampler option for sample instruments (decision 0031).

#include "tracker/engine/model/song.hpp"
#include "tracker/engine/realtime.hpp"
#include "tracker/engine/sample/sample_data.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/engine/sample/sample_voice.hpp"
#include "tracker/engine/sample/sinc_tables.hpp"

#include <doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace tracker::engine;

namespace {

constexpr double kTwoPi = 6.283185307179586;

std::vector<float> sine(double hz, int rate, int frames, float amp = 0.5f)
{
    std::vector<float> s(static_cast<std::size_t>(frames));
    for (int i = 0; i < frames; ++i) {
        s[static_cast<std::size_t>(i)] = amp * static_cast<float>(std::sin(kTwoPi * hz * i / rate));
    }
    return s;
}

SampleParams params(Resampler r)
{
    SampleParams p;
    p.resampler = r;
    return p;
}

std::vector<float> play(const SampleData* s, Resampler r, int note, int frames)
{
    SampleVoice v;
    v.start(s, params(r), static_cast<std::uint8_t>(note), 1.0f, 48000);
    std::vector<float> out(static_cast<std::size_t>(frames) * 2, 0.0f);
    v.render(out.data(), frames);
    return out;
}

double energy(const std::vector<float>& stereo, int from, int to)
{
    double e = 0.0;
    for (int i = from; i < to; ++i) {
        e += static_cast<double>(stereo[static_cast<std::size_t>(2 * i)]) * stereo[static_cast<std::size_t>(2 * i)];
    }
    return e;
}

// What is left of the left channel after removing the best-fitting sine at
// `hz` (least squares), as a fraction of the signal's energy: noise, images and
// aliases that the resampler added.
double residualRatio(const std::vector<float>& stereo, double hz, int from, int to)
{
    double ss = 0.0;
    double cc = 0.0;
    double sc = 0.0;
    double xs = 0.0;
    double xc = 0.0;
    for (int i = from; i < to; ++i) {
        const double x = stereo[static_cast<std::size_t>(2 * i)];
        const double s = std::sin(kTwoPi * hz * i / 48000.0);
        const double c = std::cos(kTwoPi * hz * i / 48000.0);
        ss += s * s;
        cc += c * c;
        sc += s * c;
        xs += x * s;
        xc += x * c;
    }
    const double det = ss * cc - sc * sc;
    const double a = (xs * cc - xc * sc) / det;
    const double b = (xc * ss - xs * sc) / det;
    double res = 0.0;
    double total = 0.0;
    for (int i = from; i < to; ++i) {
        const double x = stereo[static_cast<std::size_t>(2 * i)];
        const double fit = a * std::sin(kTwoPi * hz * i / 48000.0) + b * std::cos(kTwoPi * hz * i / 48000.0);
        res += (x - fit) * (x - fit);
        total += x * x;
    }
    return res / total;
}

double db(double powerRatio) { return 10.0 * std::log10(std::max(powerRatio, 1e-30)); }

} // namespace

TEST_CASE("sinc tables: rows sum to 1, the full band at phase 0 is an impulse, levels follow the speed")
{
    const SincTables& t = SincTables::instance();
    for (int level = 0; level < SincTables::kLevels; ++level) {
        for (int phase = 0; phase <= SincTables::kPhases; phase += 17) {
            double sum = 0.0;
            for (int j = 0; j < SincTables::kTaps; ++j) {
                sum += t.row(level, phase)[j];
            }
            REQUIRE(sum == doctest::Approx(1.0).epsilon(1e-5));
        }
    }
    for (int j = 0; j < SincTables::kTaps; ++j) {
        CHECK(t.row(0, 0)[j] == (j == SincTables::kHalf - 1 ? 1.0f : 0.0f));
        CHECK(t.row(0, SincTables::kPhases)[j] == (j == SincTables::kHalf ? 1.0f : 0.0f));
    }
    const auto blend = [](double inc) { return SincTables::blendFor(inc); };
    CHECK(blend(0.5).level == 0);
    CHECK(blend(0.5).next == 0.0f);
    CHECK(blend(1.0).level == 0);
    CHECK(blend(1.0).next == 0.0f);
    CHECK(blend(2.0).level == 4); // exactly a quarter octave: one table
    CHECK(blend(2.0).next == 0.0f);
    CHECK(blend(32.0).level == 20);
    CHECK(blend(32.0).next == 0.0f);
    CHECK(blend(1.01).level == 0); // just above normal speed: almost all the full-band table
    CHECK(blend(1.01).next == doctest::Approx(4.0 * std::log2(1.01)));
    CHECK(SincTables::cutoff(4) == doctest::Approx(0.5));
    // The blend sits exactly where the speed is, in tables, so the cutoff moves with it continuously.
    for (double inc = 1.0; inc <= 32.0; inc *= 1.07) {
        const auto b = blend(inc);
        CHECK(b.level + static_cast<double>(b.next) == doctest::Approx(4.0 * std::log2(inc)).epsilon(1e-5));
    }
}

TEST_CASE("sinc: the cutoff follows a pitch change smoothly, without a step at each table (review fix)")
{
    // A 16 kHz tone sits in the band the cutoff moves through as the pitch rises. Its level, played
    // at offsets 1/16 semitone apart over six semitones, must change a little at a time: before the
    // fix it dropped at each quarter-octave table, e.g. from 1.0 to 0.12 for a 6-cent rise.
    const auto s = makeSample(sine(16000.0, 48000, 48000), 1, 48000, "bright");
    SampleParams p = params(Resampler::Sinc);
    const auto rms = [&](double offset) {
        SampleVoice v;
        v.start(s.get(), p, p.rootNote, 1.0f, 48000);
        v.setPitch(offset);
        std::vector<float> out(4000 * 2, 0.0f);
        v.render(out.data(), 4000);
        return std::sqrt(energy(out, 1000, 3000) / 2000.0);
    };
    double previous = rms(0.0);
    double largest = 0.0;
    for (int step = 1; step <= 6 * 16; ++step) {
        const double now = rms(step / 16.0);
        largest = std::max(largest, std::fabs(now - previous));
        previous = now;
    }
    MESSAGE("largest level change per 1/16 semitone: " << largest);
    CHECK(largest < 0.02); // of a 0.354 RMS tone
}

TEST_CASE("the resampler is byte 11 of a sample instrument; cubic is the default")
{
    model::Instrument inst = makeSampleInstrument(0, "S");
    CHECK(inst.params[sample_param::kResampler] == 0);
    CHECK(readSampleParams(inst).resampler == Resampler::Cubic);
    SampleParams p = readSampleParams(inst);
    p.resampler = Resampler::Sinc;
    writeSampleParams(inst, p);
    CHECK(inst.params[sample_param::kResampler] == 1);
    CHECK(readSampleParams(inst) == p);
}

TEST_CASE("sinc: at the root note and equal rates the source frames come out unchanged")
{
    const auto s = makeSample(sine(1000.0, 48000, 4800), 1, 48000, "sine");
    const auto out = play(s.get(), Resampler::Sinc, 48, 4800);
    for (std::uint32_t i = 0; i < 4800; ++i) {
        REQUIRE(out[2 * i] == s->at(i, 0));
        REQUIRE(out[2 * i + 1] == s->at(i, 0));
    }
}

TEST_CASE("sinc: pitching down adds far fewer images than cubic")
{
    // A 10 kHz sine played 4 semitones down: ~7.94 kHz. Everything else is error.
    const auto s = makeSample(sine(10000.0, 48000, 48000), 1, 48000, "sine");
    const double hz = 10000.0 * std::exp2(-4.0 / 12.0);
    const double cubic = residualRatio(play(s.get(), Resampler::Cubic, 44, 12000), hz, 1000, 11000);
    const double sinc = residualRatio(play(s.get(), Resampler::Sinc, 44, 12000), hz, 1000, 11000);
    MESSAGE("images: cubic " << db(cubic) << " dB, sinc " << db(sinc) << " dB");
    CHECK(db(sinc) < -55.0);
    CHECK(db(sinc) < db(cubic) - 25.0);
}

TEST_CASE("sinc: pitching up keeps the band clean; what would alias is filtered out")
{
    // In band: 2 kHz up a fifth stays at full level and pure.
    const auto low = makeSample(sine(2000.0, 48000, 48000), 1, 48000, "low");
    const double hz = 2000.0 * std::exp2(7.0 / 12.0);
    const auto clean = play(low.get(), Resampler::Sinc, 55, 12000);
    CHECK(db(residualRatio(clean, hz, 1000, 11000)) < -55.0);
    const double level = std::sqrt(2.0 * energy(clean, 1000, 11000) / 10000.0);
    CHECK(level == doctest::Approx(0.5).epsilon(0.01));

    // Above the new Nyquist: 20 kHz up a fifth is 30 kHz, which would fold to 18 kHz.
    const auto high = makeSample(sine(20000.0, 48000, 48000), 1, 48000, "high");
    const double cubic = energy(play(high.get(), Resampler::Cubic, 55, 12000), 1000, 11000) / (0.125 * 10000.0);
    const double sinc = energy(play(high.get(), Resampler::Sinc, 55, 12000), 1000, 11000) / (0.125 * 10000.0);
    MESSAGE("alias: cubic " << db(cubic) << " dB, sinc " << db(sinc) << " dB");
    CHECK(db(sinc) < -50.0);
    CHECK(db(sinc) < db(cubic) - 30.0);
}

TEST_CASE("sinc: loops and edges stay finite and continuous; nothing allocates")
{
    std::vector<float> lr;
    for (int i = 0; i < 2000; ++i) {
        lr.push_back(0.5f * static_cast<float>(std::sin(kTwoPi * i / 100.0)));
        lr.push_back(0.5f * static_cast<float>(std::cos(kTwoPi * i / 100.0)));
    }
    const auto s = makeSample(lr, 2, 44100, "loop");
    SampleParams p = params(Resampler::Sinc);
    p.loop = LoopMode::Forward;
    p.loopStart = 0x8000; // 1000 frames: ten whole cycles, so the loop is seamless
    std::vector<float> out(48000 * 2, 0.0f);
    const auto before = rt::allocationsInRealtime();
    {
        rt::ScopedRealtime realtime;
        SampleVoice v;
        v.start(s.get(), p, 60, 1.0f, 48000);
        v.render(out.data(), 48000);
        CHECK(v.active());
    }
    CHECK(rt::allocationsInRealtime() == before);
    float largestStep = 0.0f;
    for (std::size_t i = 2; i < out.size(); ++i) {
        REQUIRE(std::isfinite(out[i]));
        largestStep = std::max(largestStep, std::fabs(out[i] - out[i - 2]));
    }
    // One octave up a 441 Hz tone at 48 kHz moves at most ~0.058 per frame; a click would jump.
    CHECK(largestStep < 0.07f);
}

TEST_CASE("sinc: eight voices fit easily in real time")
{
    const auto s = makeSample(sine(440.0, 44100, 441000), 1, 44100, "long");
    std::vector<SampleVoice> voices(8);
    for (int i = 0; i < 8; ++i) {
        voices[static_cast<std::size_t>(i)].start(s.get(), params(Resampler::Sinc), static_cast<std::uint8_t>(50 + i), 1.0f, 48000);
    }
    std::vector<float> out(512 * 2, 0.0f);
    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < 94; ++b) { // ~1 s of audio
        for (SampleVoice& v : voices) {
            v.render(out.data(), 512);
        }
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    MESSAGE("8 sinc voices, 1 s of audio: " << seconds * 1000.0 << " ms");
    CHECK(seconds < 1.0); // faster than real time even in an unoptimised Debug build
}

TEST_CASE("a loop never reaches back into the audio before it, once it has come round (review fix)")
{
    // Frames 0-999 are loud (an attack); the loop, frames 1000-1999, is silent. After the first pass
    // every frame played is silent, so the output must be too, with either interpolation.
    std::vector<float> mono(2000, 0.0f);
    std::fill(mono.begin(), mono.begin() + 1000, 1.0f);
    const auto s = makeSample(mono, 1, 44100, "attack+loop");
    for (Resampler r : {Resampler::Cubic, Resampler::Sinc}) {
        CAPTURE(static_cast<int>(r));
        SampleParams p = params(r);
        p.loop = LoopMode::Forward;
        p.loopStart = 0x8000; // frame 1000
        std::vector<float> out(48000 * 2, 0.0f);
        SampleVoice v;
        v.start(s.get(), p, p.rootNote, 1.0f, 48000);
        v.render(out.data(), 48000);
        // The first pass takes 2000 / 44100 s = 2177 output frames; leave room for the kernel.
        float loudest = 0.0f;
        for (std::size_t i = 2 * 2300; i < out.size(); ++i) {
            loudest = std::max(loudest, std::fabs(out[i]));
        }
        CHECK(loudest < 1.0e-6f); // before the fix the attack leaked in at every wrap
    }
}
