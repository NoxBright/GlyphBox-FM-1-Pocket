#include "tracker/engine/engine.hpp"
#include "tracker/engine/realtime.hpp"
#include "tracker/engine/sample/sample_data.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/engine/sample/sample_voice.hpp"

#include <doctest.h>

#include <cmath>
#include <limits>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

using namespace tracker::engine;

namespace {

constexpr double kTwoPi = 6.283185307179586;

// --- A minimal WAV writer, so tests can decode real WAV bytes -----------------

void put32(std::vector<std::uint8_t>& b, std::uint32_t v)
{
    for (int i = 0; i < 4; ++i) {
        b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
}
void put16(std::vector<std::uint8_t>& b, std::uint16_t v)
{
    b.push_back(static_cast<std::uint8_t>(v));
    b.push_back(static_cast<std::uint8_t>(v >> 8));
}

enum class Fmt { Pcm16, Pcm24, Float32 };

std::vector<std::uint8_t> makeWav(const std::vector<float>& interleaved, int channels, int rate, Fmt fmt)
{
    const int bytesPerSample = fmt == Fmt::Pcm16 ? 2 : (fmt == Fmt::Pcm24 ? 3 : 4);
    std::vector<std::uint8_t> data;
    for (float s : interleaved) {
        if (fmt == Fmt::Float32) {
            std::uint32_t bits;
            std::memcpy(&bits, &s, 4);
            put32(data, bits);
        } else if (fmt == Fmt::Pcm16) {
            put16(data, static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(s * 32767.0f))));
        } else {
            const auto v = static_cast<std::int32_t>(std::lround(s * 8388607.0f));
            data.push_back(static_cast<std::uint8_t>(v));
            data.push_back(static_cast<std::uint8_t>(v >> 8));
            data.push_back(static_cast<std::uint8_t>(v >> 16));
        }
    }
    std::vector<std::uint8_t> w = {'R', 'I', 'F', 'F'};
    put32(w, static_cast<std::uint32_t>(36 + data.size()));
    for (char c : std::string("WAVEfmt ")) {
        w.push_back(static_cast<std::uint8_t>(c));
    }
    put32(w, 16);
    put16(w, fmt == Fmt::Float32 ? 3 : 1);
    put16(w, static_cast<std::uint16_t>(channels));
    put32(w, static_cast<std::uint32_t>(rate));
    put32(w, static_cast<std::uint32_t>(rate * channels * bytesPerSample));
    put16(w, static_cast<std::uint16_t>(channels * bytesPerSample));
    put16(w, static_cast<std::uint16_t>(bytesPerSample * 8));
    for (char c : std::string("data")) {
        w.push_back(static_cast<std::uint8_t>(c));
    }
    put32(w, static_cast<std::uint32_t>(data.size()));
    w.insert(w.end(), data.begin(), data.end());
    return w;
}

std::vector<float> sine(double hz, int rate, int frames, float amp = 0.5f)
{
    std::vector<float> s(static_cast<std::size_t>(frames));
    for (int i = 0; i < frames; ++i) {
        s[static_cast<std::size_t>(i)] = amp * static_cast<float>(std::sin(kTwoPi * hz * i / rate));
    }
    return s;
}

std::vector<float> renderVoice(SampleVoice& v, int frames)
{
    std::vector<float> out(static_cast<std::size_t>(frames) * 2, 0.0f);
    v.render(out.data(), frames);
    return out;
}

int risingCrossings(const std::vector<float>& stereo, std::size_t fromFrame = 0)
{
    int n = 0;
    for (std::size_t i = (fromFrame + 1) * 2; i < stereo.size(); i += 2) {
        n += (stereo[i - 2] < 0.0f && stereo[i] >= 0.0f) ? 1 : 0;
    }
    return n;
}

} // namespace

// --- Decoding --------------------------------------------------------------------

TEST_CASE("WAV decoding: 16-bit, 24-bit and float, mono and stereo")
{
    const std::vector<float> src = {0.0f, 0.5f, -0.5f, 0.25f, -1.0f, 0.75f};
    for (Fmt fmt : {Fmt::Pcm16, Fmt::Pcm24, Fmt::Float32}) {
        CAPTURE(static_cast<int>(fmt));
        const auto mono = decodeWav(makeWav(src, 1, 44100, fmt), "mono");
        REQUIRE_MESSAGE(mono.sample, mono.error);
        CHECK(mono.sample->channels == 1);
        CHECK(mono.sample->sampleRate == 44100);
        CHECK(mono.sample->frames == 6);
        const float tolerance = fmt == Fmt::Pcm16 ? 1.0f / 32000.0f : 1.0e-6f;
        for (std::uint32_t i = 0; i < 6; ++i) {
            CHECK(std::fabs(mono.sample->at(i, 0) - src[i]) <= tolerance);
        }

        const auto stereo = decodeWav(makeWav(src, 2, 48000, fmt), "stereo");
        REQUIRE(stereo.sample);
        CHECK(stereo.sample->channels == 2);
        CHECK(stereo.sample->frames == 3);
        CHECK(std::fabs(stereo.sample->at(1, 0) - src[2]) <= tolerance);
        CHECK(std::fabs(stereo.sample->at(1, 1) - src[3]) <= tolerance);
    }
}

TEST_CASE("WAV decoding keeps the first two of many channels and rejects junk")
{
    const std::vector<float> quad = {0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f};
    const auto r = decodeWav(makeWav(quad, 4, 48000, Fmt::Float32), "quad");
    REQUIRE(r.sample);
    CHECK(r.sample->channels == 2);
    CHECK(r.sample->frames == 2);
    CHECK(r.sample->at(1, 1) == doctest::Approx(0.6f));

    const std::vector<std::uint8_t> junk = {'n', 'o', 't', ' ', 'a', ' ', 'w', 'a', 'v'};
    const auto bad = decodeWav(junk, "junk");
    CHECK_FALSE(bad.sample);
    CHECK_FALSE(bad.error.empty());
    CHECK_FALSE(decodeWav({}, "empty").sample);
}

TEST_CASE("NaN and infinity in a float WAV become silence, and the peak stays true")
{
    const float inf = std::numeric_limits<float>::infinity();
    const std::vector<float> src = {0.25f, std::numeric_limits<float>::quiet_NaN(), -0.5f, inf, -inf, 0.125f};
    const auto r = decodeWav(makeWav(src, 1, 48000, Fmt::Float32), "bad floats");
    REQUIRE_MESSAGE(r.sample, r.error);
    for (float v : r.sample->pcm) {
        REQUIRE(std::isfinite(v));
    }
    CHECK(r.sample->at(1, 0) == 0.0f);
    CHECK(r.sample->at(3, 0) == 0.0f);
    CHECK(r.sample->at(4, 0) == 0.0f);
    CHECK(r.sample->peak == 0.5f); // NORMALISE scales by the real peak, not by infinity (or a NaN it skipped)
}

TEST_CASE("WAV decoding trusts the data, not a header that claims more")
{
    const std::vector<float> src = {0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f};
    auto patch32 = [](std::vector<std::uint8_t>& w, std::size_t at, std::uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            w[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
        }
    };
    // An AIFF file (dr_wav reads those too) with three frames of 64 channels whose
    // COMM chunk claims 268 million. dr_wav takes that count as given, so read whole
    // it would need 64 GB of floats before a byte was read.
    auto be32 = [](std::vector<std::uint8_t>& b, std::uint32_t v) {
        for (int i = 3; i >= 0; --i) {
            b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
        }
    };
    std::vector<std::uint8_t> sound;
    for (int f = 0; f < 3; ++f) {
        for (int c = 0; c < 64; ++c) {
            const std::uint16_t v = (f == 1 && c == 0) ? 0x4000 : 0x2000; // 0.5 : 0.25
            sound.push_back(static_cast<std::uint8_t>(v >> 8));
            sound.push_back(static_cast<std::uint8_t>(v));
        }
    }
    std::vector<std::uint8_t> lying = {'F', 'O', 'R', 'M', 0, 0, 0, 0, 'A', 'I', 'F', 'F', 'C', 'O', 'M', 'M'};
    be32(lying, 18);
    lying.insert(lying.end(), {0, 64});   // channels
    be32(lying, 0x0FFFFFFFu);             // frames: the lie
    lying.insert(lying.end(), {0, 16});   // bits
    lying.insert(lying.end(), {0x40, 0x0E, 0xBB, 0x80, 0, 0, 0, 0, 0, 0}); // 48000 Hz, 80-bit float
    lying.insert(lying.end(), {'S', 'S', 'N', 'D'});
    be32(lying, static_cast<std::uint32_t>(8 + sound.size()));
    be32(lying, 0); // offset
    be32(lying, 0); // block size
    lying.insert(lying.end(), sound.begin(), sound.end());
    const auto formSize = static_cast<std::uint32_t>(lying.size() - 8);
    for (int i = 0; i < 4; ++i) {
        lying[4 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(formSize >> (8 * (3 - i)));
    }
    const auto r = decodeWav(lying, "lying");
    REQUIRE_MESSAGE(r.sample, r.error);
    CHECK(r.sample->frames == 3); // what is really there
    CHECK(r.sample->channels == 2);
    CHECK(r.sample->at(1, 0) == doctest::Approx(0.5f).epsilon(0.001));
    CHECK(r.sample->pcm.capacity() < 4096);

    // 65535 channels: refused before anything is set aside for them.
    auto wide = makeWav(src, 1, 48000, Fmt::Pcm16);
    wide[22] = 0xFF;
    wide[23] = 0xFF;
    wide[32] = 0xFE; // block align: 65535 * 2 bytes, as far as 16 bits go
    wide[33] = 0xFF;
    patch32(wide, 40, 0x7FFFFFF0u);
    const auto w = decodeWav(wide, "wide");
    CHECK_FALSE(w.sample);
    CHECK_FALSE(w.error.empty());
}

// --- Parameters --------------------------------------------------------------------

TEST_CASE("sample parameters round-trip through the instrument's bytes")
{
    tracker::engine::model::Instrument inst = makeSampleInstrument(0x05, "KICK");
    CHECK(inst.type == tracker::engine::model::InstrumentType::Sample);
    CHECK(readSampleParams(inst) == SampleParams{0x05});

    SampleParams p{0x7F, 0x40, 60, -64, 0x1234, 0xABCD, 0x2000, LoopMode::Forward};
    writeSampleParams(inst, p);
    CHECK(readSampleParams(inst) == p);
    CHECK(inst.params[sample_param::kStart] == 0x34); // little-endian
    CHECK(inst.params[sample_param::kStart + 1] == 0x12);
}

TEST_CASE("volume curve and point mapping")
{
    CHECK(volumeGain(0xFF) == 1.0f);
    CHECK(volumeGain(0x00) == 0.0f);
    CHECK(volumeGain(0x80) == doctest::Approx(0.252).epsilon(0.01));
    CHECK(pointToFrame(0x0000, 1000) == 0);
    CHECK(pointToFrame(0xFFFF, 1000) == 1000);
    CHECK(pointToFrame(0x8000, 1000) == 500);
}

// --- Voice -----------------------------------------------------------------------

TEST_CASE("at the root note and equal rates the source frames come out unchanged")
{
    const auto s = makeSample(sine(1000.0, 48000, 4800), 1, 48000, "sine");
    SampleVoice v;
    v.start(s.get(), SampleParams{}, 48, 1.0f, 48000);
    CHECK(v.increment() == 1.0);
    const auto out = renderVoice(v, 4800);
    for (std::uint32_t i = 0; i < 4800; ++i) {
        REQUIRE(out[2 * i] == s->at(i, 0));
        REQUIRE(out[2 * i + 1] == s->at(i, 0)); // mono -> both channels
    }
    CHECK_FALSE(v.active()); // reached the end
}

TEST_CASE("pitch follows the note, fine tune and the sample-rate ratio")
{
    const auto s = makeSample(sine(1000.0, 48000, 48000), 1, 48000, "sine");
    SampleVoice v;
    v.start(s.get(), SampleParams{}, 48 + 12, 1.0f, 48000); // one octave up: 2000 Hz for 0.5 s
    CHECK(v.increment() == doctest::Approx(2.0));
    const auto up = renderVoice(v, 24000);
    CHECK(risingCrossings(up) == doctest::Approx(1000).epsilon(0.003));

    v.start(s.get(), SampleParams{}, 48 - 12, 1.0f, 48000); // octave down: 500 Hz
    const auto down = renderVoice(v, 48000);
    CHECK(risingCrossings(down) == doctest::Approx(500).epsilon(0.003));

    SampleParams fine;
    fine.fineTune = 64; // half a semitone
    v.start(s.get(), fine, 48, 1.0f, 48000);
    CHECK(v.increment() == doctest::Approx(std::exp2(0.5 / 12.0)));

    // A 44.1 kHz sample played on a 48 kHz output keeps its pitch.
    const auto s441 = makeSample(sine(1000.0, 44100, 44100), 1, 44100, "sine441");
    v.start(s441.get(), SampleParams{}, 48, 1.0f, 48000);
    CHECK(v.increment() == doctest::Approx(44100.0 / 48000.0));
    const auto conv = renderVoice(v, 48000);
    CHECK(risingCrossings(conv) == doctest::Approx(1000).epsilon(0.003));
}

TEST_CASE("start and end points limit the region, and the voice stops at the end")
{
    std::vector<float> ramp(1000);
    for (int i = 0; i < 1000; ++i) {
        ramp[static_cast<std::size_t>(i)] = static_cast<float>(i) / 1000.0f;
    }
    const auto s = makeSample(ramp, 1, 48000, "ramp");
    SampleParams p;
    p.start = 0x4000; // frame 250
    p.end = 0x8000;   // frame 500
    SampleVoice v;
    v.start(s.get(), p, 48, 1.0f, 48000);
    const auto out = renderVoice(v, 400);
    CHECK(out[0] == doctest::Approx(0.250f));
    CHECK(out[2 * 249] == doctest::Approx(0.499f));
    CHECK(out[2 * 250] == 0.0f); // after the end: silence
    CHECK_FALSE(v.active());

    p.start = 0x8000;
    p.end = 0x4000; // empty region
    v.start(s.get(), p, 48, 1.0f, 48000);
    CHECK_FALSE(v.active());
}

TEST_CASE("a forward loop repeats loop start .. end until released")
{
    std::vector<float> ramp(100);
    for (int i = 0; i < 100; ++i) {
        ramp[static_cast<std::size_t>(i)] = static_cast<float>(i);
    }
    const auto s = makeSample(ramp, 1, 48000, "ramp");
    SampleParams p;
    p.loop = LoopMode::Forward;
    p.loopStart = 0x8000; // frame 50 of 100
    SampleVoice v;
    v.start(s.get(), p, 48, 1.0f, 48000);
    const auto out = renderVoice(v, 1000);
    CHECK(v.active());
    CHECK(out[2 * 99] == 99.0f);
    CHECK(out[2 * 100] == 50.0f); // wrapped to the loop start
    CHECK(out[2 * 150] == 50.0f); // and again
    CHECK(out[2 * 999] == static_cast<float>(50 + (999 - 100) % 50));

    v.release();
    const auto tail = renderVoice(v, 300);
    CHECK_FALSE(v.active()); // 5 ms at 48 kHz = 240 frames
    CHECK(tail[2 * 260] == 0.0f);
}

TEST_CASE("stereo samples keep their channels; gain scales the output")
{
    std::vector<float> lr = {0.5f, -0.25f, 0.5f, -0.25f, 0.5f, -0.25f, 0.5f, -0.25f};
    const auto s = makeSample(lr, 2, 48000, "lr");
    SampleVoice v;
    v.start(s.get(), SampleParams{}, 48, volumeGain(0x80), 48000);
    const auto out = renderVoice(v, 4);
    CHECK(out[0] == doctest::Approx(0.5f * volumeGain(0x80)));
    CHECK(out[1] == doctest::Approx(-0.25f * volumeGain(0x80)));
}

TEST_CASE("render adds to the buffer, and never allocates")
{
    const auto s = makeSample(sine(440.0, 48000, 48000), 1, 48000, "sine");
    std::vector<float> out(512 * 2, 1.0f);
    SampleVoice a;
    SampleVoice b;
    const auto before = rt::allocationsInRealtime();
    float firstAfterTwoVoices = 0.0f;
    float tenthAfterTwoVoices = 0.0f;
    {
        rt::ScopedRealtime realtime;
        a.start(s.get(), SampleParams{}, 48, 0.5f, 48000);
        b.start(s.get(), SampleParams{}, 48, 0.5f, 48000); // same note: the two add up
        a.render(out.data(), 512);
        b.render(out.data(), 512);
        firstAfterTwoVoices = out[0];
        tenthAfterTwoVoices = out[20];
        a.release();
        a.render(out.data(), 512);
    }
    CHECK(rt::allocationsInRealtime() == before);
    CHECK(firstAfterTwoVoices == doctest::Approx(1.0f)); // sin(0) = 0, added to 1.0
    CHECK(tenthAfterTwoVoices == doctest::Approx(1.0f + s->at(10, 0)).epsilon(1e-5)); // 0.5 + 0.5
}

TEST_CASE("extreme notes stay finite")
{
    const auto s = makeSample(sine(440.0, 48000, 4800), 1, 48000, "sine");
    SampleVoice v;
    v.start(s.get(), SampleParams{}, 119, 1.0f, 8000); // far above: increment clamped
    CHECK(v.increment() <= SampleVoice::kMaxIncrement);
    auto out = renderVoice(v, 1000);
    v.start(s.get(), SampleParams{}, 0, 1.0f, 192000); // far below
    auto low = renderVoice(v, 1000);
    for (float x : out) {
        REQUIRE(std::isfinite(x));
    }
    for (float x : low) {
        REQUIRE(std::isfinite(x));
    }
}

// --- Hand-off to the audio thread -------------------------------------------------

TEST_CASE("sample library: the engine sees new samples and hands old ones back; only the UI frees")
{
    auto engine = std::make_unique<Engine>(48000);
    SampleLibrary lib(engine.get());
    std::vector<float> buffer(64 * 2);

    auto first = makeSample({0.1f, 0.2f}, 1, 48000, "first");
    std::weak_ptr<const SampleData> firstWatch = first;
    REQUIRE(lib.assign(3, first));
    first.reset(); // the library is now the only owner on the UI side
    CHECK(engine->sample(3) == nullptr); // not applied until the next block
    engine->process(buffer.data(), 64);
    CHECK(engine->sample(3) == lib.get(3));

    REQUIRE(lib.assign(3, makeSample({0.3f}, 1, 48000, "second")));
    CHECK(lib.inFlight() == 1);
    CHECK_FALSE(firstWatch.expired()); // the engine may still be playing it
    lib.collect();
    CHECK_FALSE(firstWatch.expired()); // not handed back yet

    engine->process(buffer.data(), 64); // swap: "first" comes back
    CHECK(engine->sample(3)->name == "second");
    CHECK_FALSE(firstWatch.expired()); // still alive: the audio thread does not free
    lib.collect();
    CHECK(firstWatch.expired()); // freed here, on the "UI" thread
    CHECK(lib.inFlight() == 0);

    REQUIRE(lib.assign(3, nullptr)); // clearing a slot
    engine->process(buffer.data(), 64);
    CHECK(engine->sample(3) == nullptr);
    lib.collect();
    CHECK(lib.inFlight() == 0);
    CHECK_FALSE(lib.assign(200, nullptr)); // out of range
}

TEST_CASE("sample library limits replacements in flight")
{
    auto engine = std::make_unique<Engine>(48000);
    SampleLibrary lib(engine.get());
    auto s = makeSample({0.0f}, 1, 48000, "s");
    REQUIRE(lib.assign(0, s));
    // Without the engine running, every replacement stays in flight.
    std::size_t accepted = 0;
    for (int i = 0; i < 300; ++i) {
        if (lib.assign(0, makeSample({0.0f}, 1, 48000, "r"))) {
            ++accepted;
        }
    }
    CHECK(lib.inFlight() == SampleLibrary::kMaxInFlight);
    CHECK(accepted == SampleLibrary::kMaxInFlight);

    std::vector<float> buffer(64 * 2);
    engine->process(buffer.data(), 64);
    lib.collect();
    CHECK(lib.inFlight() == 0);
}
