// Decision 0067: TREMOLO, GATE, RESONATOR and PHASER in the rack; 0B, beat repeat.

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/rack/effect_info.hpp"
#include "tracker/engine/rack/effects.hpp"
#include "tracker/engine/rack/rack_host.hpp"
#include "tracker/engine/render/offline.hpp"
#include "tracker/engine/sample/sample_data.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/engine/synth/chip_params.hpp"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

using namespace tracker;
using namespace tracker::engine;
using namespace tracker::engine::model;

namespace {

constexpr int kRate = 48000;

template <class T>
std::unique_ptr<T> made(EffectType type, std::initializer_list<std::pair<int, std::uint8_t>> overrides = {})
{
    RackSlot s = defaultSlot(type);
    for (const auto& [i, v] : overrides) {
        s.params[static_cast<std::size_t>(i)] = v;
    }
    auto e = std::make_unique<T>();
    e->reset(kRate, s.params.data());
    return e;
}

std::vector<float> constant(int frames, float v = 0.5f) { return std::vector<float>(static_cast<std::size_t>(frames) * 2, v); }

// The byte that shows step `k` of a stepped parameter with `count` values.
std::uint8_t stepByte(int k, int count) { return static_cast<std::uint8_t>(std::lround(255.0 * k / (count - 1))); }

} // namespace

TEST_CASE("tremolo: LEVEL rises and falls once per RATE at the tempo; PAN swaps the sides; DEPTH 0 is a wire")
{
    // 1/4 at 120 BPM (a beat of 24000 frames): one cycle a beat, from full level.
    auto t = made<Tremolo>(EffectType::Tremolo, {{1, stepByte(3, 12)}, {2, 0xFF}});
    t->setBeatFrames(24000.0);
    std::vector<float> x = constant(48000);
    t->process(x.data(), 48000);
    CHECK(x[2 * 100] > 0.45f);                       // starts at the top
    CHECK(x[2 * 12000] < 0.02f);                     // the bottom half a beat on
    CHECK(x[2 * 24000] == doctest::Approx(0.5f).epsilon(0.02)); // the top again a beat on
    CHECK(x[2 * 36000] < 0.02f);

    // PAN: at the bottom of the cycle the sound is all on one side.
    auto p = made<Tremolo>(EffectType::Tremolo, {{0, 0xFF}, {1, stepByte(3, 12)}, {2, 0xFF}});
    p->setBeatFrames(24000.0);
    std::vector<float> y = constant(24000);
    p->process(y.data(), 24000);
    CHECK(y[2 * 100] < 0.02f);        // the top of the cycle: all right...
    CHECK(y[2 * 100 + 1] > 0.48f);
    CHECK(y[2 * 12000] > 0.48f);      // ...half a beat on, all left
    CHECK(y[2 * 12000 + 1] < 0.02f);

    auto still = made<Tremolo>(EffectType::Tremolo, {{2, 0x00}});
    std::vector<float> z = constant(4800);
    const std::vector<float> before = z;
    still->process(z.data(), 4800);
    CHECK(z == before);
}

TEST_CASE("gate: a wire at its defaults; ATTACK lifts a sound's start; THRESHOLD closes on quiet sound")
{
    std::vector<float> hit(2 * 9600, 0.0f);
    for (int i = 4800; i < 9600; ++i) {
        hit[static_cast<std::size_t>(2 * i)] = hit[static_cast<std::size_t>(2 * i + 1)] = 0.25f;
    }
    auto wire = made<Gate>(EffectType::Gate);
    std::vector<float> a = hit;
    wire->process(a.data(), 9600);
    CHECK(a == hit);

    auto punch = made<Gate>(EffectType::Gate, {{1, 0xFF}}); // ATTACK +12 dB
    std::vector<float> b = hit;
    punch->process(b.data(), 9600);
    CHECK(b[2 * 4810] > 0.25f * 2.5f);                        // the onset, lifted
    CHECK(b[2 * 9500] == doctest::Approx(0.25f).epsilon(0.05)); // the body, about as it was

    // THRESHOLD -24 dB: a -40 dB tone is gated away once RELEASE has passed.
    auto gate = made<Gate>(EffectType::Gate, {{0, 0xAA}, {3, 0x00}});
    std::vector<float> quiet = constant(9600, 0.01f);
    gate->process(quiet.data(), 9600);
    CHECK(std::fabs(quiet[2 * 9599]) < 1e-4f);
}

TEST_CASE("gate: on a hit that decays, ATTACK shapes only its start and SUSTAIN the body after it")
{
    // A drum-like hit at frame 4800: 0.5, gone within a few tens of ms (a 10 ms time constant).
    std::vector<float> hit(2 * 48000, 0.0f);
    for (int i = 4800; i < 48000; ++i) {
        const float v = 0.5f * std::exp(-static_cast<float>(i - 4800) / 480.0f);
        hit[static_cast<std::size_t>(2 * i)] = hit[static_cast<std::size_t>(2 * i + 1)] = v;
    }
    const auto gain = [&](const std::vector<float>& y, int frame) {
        return y[static_cast<std::size_t>(2 * frame)] / hit[static_cast<std::size_t>(2 * frame)];
    };
    // SUSTAIN -12 dB: the onset as it was, the tail 60 ms on down by about 12 dB.
    auto body = made<Gate>(EffectType::Gate, {{2, 0x00}});
    std::vector<float> a = hit;
    body->process(a.data(), 48000);
    CHECK(gain(a, 4800 + 24) > 0.7f);                   // 0.5 ms into the hit
    CHECK(gain(a, 4800 + 2880) < 0.3f);                 // 60 ms on: the sustain's -12 dB (0.25)
    CHECK(gain(a, 4800 + 2880) > 0.2f);
    // ATTACK +12 dB: the onset lifted, the tail 60 ms on about as it was.
    auto punch = made<Gate>(EffectType::Gate, {{1, 0xFF}});
    std::vector<float> b = hit;
    punch->process(b.data(), 48000);
    CHECK(gain(b, 4800 + 24) > 2.5f);
    CHECK(gain(b, 4800 + 2880) == doctest::Approx(1.0f).epsilon(0.1));
}

TEST_CASE("resonator: an impulse rings at NOTE, or at the track's note with FOLLOW; MIX 0 is the dry sound")
{
    // The ring's period: the lag (20-400 frames) where the left channel best matches itself.
    // (A comb rings as a train of pulses, not a sine: zero crossings would not find it.)
    auto measuredHz = [](const std::vector<float>& x) {
        int best = 0;
        double bestScore = -1.0;
        for (int lag = 20; lag <= 400; ++lag) {
            double score = 0.0;
            for (int i = 2000; i < 20000; ++i) {
                score += static_cast<double>(x[static_cast<std::size_t>(2 * i)]) * x[static_cast<std::size_t>(2 * (i + lag))];
            }
            if (score > bestScore) {
                bestScore = score;
                best = lag;
            }
        }
        return static_cast<double>(kRate) / best;
    };
    // A-4 (57: 440 Hz), long decay, bright, all wet.
    const std::uint8_t a4 = static_cast<std::uint8_t>(std::lround(57.0 * 255.0 / 119.0));
    auto r = made<Resonator>(EffectType::Resonator, {{0, a4}, {2, 0xFF}, {3, 0xFF}, {4, 0xFF}});
    std::vector<float> x(2 * 24000, 0.0f);
    x[0] = x[1] = 1.0f;
    r->process(x.data(), 24000);
    CHECK(measuredHz(x) == doctest::Approx(440.0).epsilon(0.01)); // 109 frames, to the nearest

    // FOLLOW: the track's note (A-5, 880 Hz) instead.
    auto f = made<Resonator>(EffectType::Resonator, {{1, 0xFF}, {2, 0xFF}, {3, 0xFF}, {4, 0xFF}});
    CHECK(f->follows());
    f->setTrackNote(69);
    std::vector<float> y(2 * 24000, 0.0f);
    y[0] = y[1] = 1.0f;
    f->process(y.data(), 24000);
    CHECK(measuredHz(y) == doctest::Approx(880.0).epsilon(0.015)); // 54.5 frames: whole lags are 1 % apart

    auto dry = made<Resonator>(EffectType::Resonator, {{4, 0x00}});
    std::vector<float> z = constant(4800, 0.3f);
    const std::vector<float> before = z;
    dry->process(z.data(), 4800);
    CHECK(z == before);
}

TEST_CASE("resonator FOLLOW: a click too short to outlast its first stretch still tunes it")
{
    // A 64-frame click played at A-5: it ends within the first render stretch, before the
    // rack runs. The resonator must still take its note (880 Hz), not keep its default.
    auto s = std::make_unique<Song>();
    auto put = [&](const EditOp& op) { REQUIRE(apply(*s, op)); };
    std::vector<float> click(64, 0.0f);
    click[0] = 1.0f;
    SampleBank bank{};
    bank[0] = makeSample(click, 1, kRate, "CLICK");
    for (const EditOp& op : setSampleFile(*s, 0, "CLICK")) {
        put(op);
    }
    for (const EditOp& op : setInstrument(*s, 0, makeSampleInstrument(0, "CLICK"))) {
        put(op);
    }
    put(setRackEffect(*s, 0, 1, EffectType::Resonator));
    put(setRackParam(*s, 0, 1, 1, 0xFF)); // FOLLOW
    put(setRackParam(*s, 0, 1, 2, 0xFF)); // DECAY: long
    put(setRackParam(*s, 0, 1, 3, 0xFF)); // TONE: bright
    put(setRackParam(*s, 0, 1, 4, 0xFF)); // MIX: all wet
    PhraseStep step;
    step.note = 69;
    step.instrument = 0;
    put(setPhraseStep(*s, 0, 0, step));
    put(setChainStep(*s, 0, 0, ChainStep{0, 0}));
    put(setSongCell(*s, 0, 0, 0));

    const RenderResult r = renderSong(*s, bank, kRate, 24000);
    int best = 0;
    double bestScore = -1.0;
    for (int lag = 20; lag <= 400; ++lag) {
        double score = 0.0;
        for (int i = 2000; i < 20000; ++i) {
            score += static_cast<double>(r.stereo[static_cast<std::size_t>(2 * i)]) * r.stereo[static_cast<std::size_t>(2 * (i + lag))];
        }
        if (score > bestScore) {
            bestScore = score;
            best = lag;
        }
    }
    CHECK(static_cast<double>(kRate) / best == doctest::Approx(880.0).epsilon(0.015));
}

TEST_CASE("phaser: PHASER and FLANGER change the sound, each its own way, finite; MIX 0 is the dry sound")
{
    std::vector<float> noise(2 * 9600);
    std::uint32_t rng = 1;
    for (float& v : noise) {
        rng = rng * 1664525u + 1013904223u;
        v = static_cast<float>(rng >> 8) / 16777216.0f - 0.5f;
    }
    auto ph = made<Phaser>(EffectType::Phaser, {{2, 0xFF}, {3, 0x80}});
    auto fl = made<Phaser>(EffectType::Phaser, {{0, 0xFF}, {2, 0xFF}, {3, 0x80}});
    std::vector<float> a = noise, b = noise;
    ph->process(a.data(), 9600);
    fl->process(b.data(), 9600);
    CHECK(a != noise);
    CHECK(b != noise);
    CHECK(a != b);
    for (float v : a) {
        REQUIRE(std::isfinite(v));
    }
    for (float v : b) {
        REQUIRE(std::isfinite(v));
    }
    auto dry = made<Phaser>(EffectType::Phaser, {{4, 0x00}});
    std::vector<float> c = noise;
    dry->process(c.data(), 9600);
    CHECK(c == noise);
}

namespace {

struct Stems : ExportSink {
    std::vector<std::vector<float>> streams = std::vector<std::vector<float>>(1 + StemTaps::kCount);
    bool write(int stream, std::span<const float> stereo) override
    {
        auto& s = streams[static_cast<std::size_t>(stream)];
        s.insert(s.end(), stereo.begin(), stereo.end());
        return true;
    }
};

} // namespace

TEST_CASE("0B: the slice from the step is heard again in place of the track, then the track carries on")
{
    // Track 1: a noise note that keeps changing, with 0B 33 on step 0 (1/16, heard 3 times).
    auto s = std::make_unique<Song>();
    auto put = [&](const EditOp& op) { REQUIRE(apply(*s, op)); };
    put(setTempo(*s, 125)); // a tick is 960 frames, a step (1/16) 5760
    Instrument noise = makeChipInstrument(InstrumentType::Noise, "NOISE");
    writeEnvelope(noise, EnvelopeParams{0, 0, 0xFF, 0});
    for (const EditOp& op : setInstrument(*s, 0, noise)) {
        put(op);
    }
    PhraseStep step;
    step.note = 48;
    step.instrument = 0;
    step.cmd = kCmdBeatRepeat;
    step.cmdValue = 0x33;
    put(setPhraseStep(*s, 0, 0, step));
    put(setChainStep(*s, 0, 0, ChainStep{0, 0}));
    put(setSongCell(*s, 0, 0, 0));

    Stems sink;
    ExportOptions o;
    o.stems = true;
    o.maxTailSeconds = 0.2;
    exportSong(*s, SampleBank{}, kRate, o, sink);
    const std::vector<float>& t = sink.streams[1];
    constexpr std::size_t L = 5760;
    REQUIRE(t.size() >= 2 * 4 * L);
    auto same = [&](std::size_t a, std::size_t b) { // frames a.. and b.., away from the faded edges
        for (std::size_t f = 100; f < L - 100; ++f) {
            if (t[2 * (a + f)] != t[2 * (b + f)]) {
                return false;
            }
        }
        return true;
    };
    CHECK(same(0, L));     // the second time: the first slice again
    CHECK(same(0, 2 * L)); // the third
    CHECK_FALSE(same(0, 3 * L)); // then the noise itself, which never repeats
    float peak = 0.0f;
    for (std::size_t f = 3 * L + 100; f < 4 * L; ++f) {
        peak = std::max(peak, std::fabs(t[2 * f]));
    }
    CHECK(peak > 0.05f);
}

TEST_CASE("0B's value: slice x, heard y times, and how the screen spells it")
{
    CHECK(repeatSlice(0x00) == 0);
    CHECK(kRepeatSliceNames[static_cast<std::size_t>(repeatSlice(0x00))] == "1/16");
    CHECK(kRepeatSliceTicks[static_cast<std::size_t>(repeatSlice(0x10))] == 24.0f);
    CHECK(repeatSlice(0xF0) == kRepeatSliceCount - 1);
    CHECK(repeatTimes(0x00) == 2);
    CHECK(repeatTimes(0x01) == 2);
    CHECK(repeatTimes(0x0F) == 15);
    const CommandInfo* info = commandInfo(kCmdBeatRepeat);
    REQUIRE(info != nullptr);
    CHECK(std::string_view(info->code, 2) == "0B");
}

TEST_CASE("0B: Stop ends a beat repeat at once; it does not stutter on after the song stops")
{
    // Track 1: a held noise note with 0B 3F (heard 15 times: well over a second).
    auto song = std::make_unique<Song>();
    auto put = [&](const EditOp& op) { REQUIRE(apply(*song, op)); };
    put(setTempo(*song, 125));
    Instrument noise = makeChipInstrument(InstrumentType::Noise, "NOISE");
    writeEnvelope(noise, EnvelopeParams{0, 0, 0xFF, 0});
    for (const EditOp& op : setInstrument(*song, 0, noise)) {
        put(op);
    }
    PhraseStep step;
    step.note = 48;
    step.instrument = 0;
    step.cmd = kCmdBeatRepeat;
    step.cmdValue = 0x3F;
    put(setPhraseStep(*song, 0, 0, step));
    put(setChainStep(*song, 0, 0, ChainStep{0, 0}));
    put(setSongCell(*song, 0, 0, 0));

    auto engine = std::make_unique<Engine>(kRate);
    SampleLibrary library(engine.get());
    Document doc(engine.get());
    doc.replaceSong(*song);
    std::vector<float> buf(4096 * 2);
    do {
        doc.flush();
        engine->process(buf.data(), 64);
    } while (doc.pending() > 0);

    engine->post({Command::Type::Play, 0.0f});
    for (int b = 0; b < 30; ++b) { // 0.3 s: the repeat is replaying
        engine->process(buf.data(), 480);
    }
    float playing = 0.0f;
    for (int f = 0; f < 480; ++f) {
        playing = std::max(playing, std::fabs(buf[static_cast<std::size_t>(2 * f)]));
    }
    REQUIRE(playing > 0.01f);

    engine->post({Command::Type::Stop});
    for (int b = 0; b < 20; ++b) { // 0.2 s for the release and any fade
        engine->process(buf.data(), 480);
    }
    float after = 0.0f;
    for (int b = 0; b < 10; ++b) {
        engine->process(buf.data(), 480);
        for (int f = 0; f < 480; ++f) {
            after = std::max(after, std::fabs(buf[static_cast<std::size_t>(2 * f)]));
        }
    }
    CHECK(after < 1e-4f);
}

namespace {

// The largest change between two neighbouring samples of the left channel: a click shows up
// as one big step.
float largestStep(const std::vector<float>& x)
{
    float most = 0.0f;
    for (std::size_t i = 2; i < x.size(); i += 2) {
        most = std::max(most, std::fabs(x[i] - x[i - 2]));
    }
    return most;
}

} // namespace

TEST_CASE("resonator: a new note or DECAY never bursts out of what the loop holds; reset starts it as new")
{
    // A tone at A-5 rings a FOLLOW resonator tuned to it (long DECAY), then the track's note
    // drops two octaves. Scaled on the output, the loop's stored ring came out 4x louder.
    auto r = made<Resonator>(EffectType::Resonator, {{1, 0xFF}, {2, 0xFF}, {3, 0xFF}, {4, 0xFF}});
    r->setTrackNote(69);
    std::vector<float> x(2 * 24000);
    for (int i = 0; i < 24000; ++i) {
        x[static_cast<std::size_t>(2 * i)] = x[static_cast<std::size_t>(2 * i + 1)] =
            0.05f * std::sin(6.2831853f * 880.0f * static_cast<float>(i) / kRate);
    }
    r->process(x.data(), 24000);
    float before = 0.0f;
    for (int i = 20000; i < 24000; ++i) {
        before = std::max(before, std::fabs(x[static_cast<std::size_t>(2 * i)]));
    }
    REQUIRE(before > 0.01f);
    r->setTrackNote(45); // A-3
    std::vector<float> y(2 * 2400, 0.0f);
    r->process(y.data(), 2400);
    float after = 0.0f;
    for (float v : y) {
        after = std::max(after, std::fabs(v));
    }
    CHECK(after < before * 1.5f);

    // reset: the same as a new resonator, whatever note the track played before.
    auto fresh = made<Resonator>(EffectType::Resonator, {{1, 0xFF}, {2, 0xFF}, {3, 0xFF}, {4, 0xFF}});
    RackSlot slot = defaultSlot(EffectType::Resonator);
    slot.params[1] = slot.params[2] = slot.params[3] = slot.params[4] = 0xFF;
    r->reset(kRate, slot.params.data());
    std::vector<float> a(2 * 4800, 0.0f), b(2 * 4800, 0.0f);
    a[0] = a[1] = b[0] = b[1] = 1.0f;
    r->process(a.data(), 4800);
    fresh->process(b.data(), 4800);
    CHECK(a == b);
}

TEST_CASE("gate: starts closed; turning THRESHOLD off and on glides instead of clicking")
{
    // THRESHOLD -24 dB, a quiet -40 dB tone: nothing gets through, from the first sample on.
    auto gate = made<Gate>(EffectType::Gate, {{0, 0xAA}});
    std::vector<float> quiet = constant(4800, 0.01f);
    gate->process(quiet.data(), 4800);
    for (int i = 0; i < 4800; ++i) {
        REQUIRE(std::fabs(quiet[static_cast<std::size_t>(2 * i)]) < 1e-3f);
    }
    // Off (00): the gate opens over a moment; on again: it closes over its RELEASE.
    std::vector<float> run = constant(3 * 4800, 0.01f);
    gate->setParam(0, 0x00, false);
    gate->process(run.data(), 4800);
    CHECK(run[2 * 4799] == doctest::Approx(0.01f).epsilon(0.01));
    gate->setParam(0, 0xAA, false);
    gate->process(run.data() + 2 * 4800, 2 * 4800);
    CHECK(largestStep(run) < 0.002f);
    CHECK(std::fabs(run[2 * (3 * 4800 - 1)]) < 1e-3f);
}

TEST_CASE("tremolo and phaser: a MODE change fades over, and the phaser never replays old sound")
{
    // TREMOLO at the bottom of a LEVEL cycle (both sides near silence), switched to PAN (the
    // left side whole there): it used to jump straight from one to the other.
    auto t = made<Tremolo>(EffectType::Tremolo, {{1, stepByte(3, 12)}, {2, 0xFF}});
    t->setBeatFrames(24000.0);
    std::vector<float> x = constant(24000);
    t->process(x.data(), 12000);
    t->setParam(0, 0xFF, false); // PAN
    t->process(x.data() + 2 * 12000, 12000);
    CHECK(largestStep(x) < 0.02f);
    CHECK(x[2 * 12600] > 0.4f); // PAN, 10 ms on: near the bottom of the cycle the left side is all there

    // FLANGER on noise, PHASER over silence, FLANGER again: the flanger's old sound is gone.
    std::vector<float> noise(2 * 4800);
    std::uint32_t rng = 7;
    for (float& v : noise) {
        rng = rng * 1664525u + 1013904223u;
        v = static_cast<float>(rng >> 8) / 16777216.0f - 0.5f;
    }
    auto ph = made<Phaser>(EffectType::Phaser, {{0, 0xFF}, {2, 0xFF}, {3, 0x80}, {4, 0xFF}});
    ph->process(noise.data(), 4800);
    std::vector<float> silence(2 * 4800, 0.0f);
    ph->setParam(0, 0x00, false);
    ph->process(silence.data(), 4800);
    std::vector<float> later(2 * 4800, 0.0f);
    ph->setParam(0, 0xFF, false);
    ph->process(later.data(), 4800);
    float most = 0.0f;
    for (std::size_t i = 2 * 800; i < later.size(); ++i) {
        most = std::max(most, std::fabs(later[i]));
    }
    CHECK(most < 1e-4f);
}

TEST_CASE("0B in a table row: the repeat plays, as from a phrase step")
{
    // Track 1: a noise note running table 0, whose row 0 is 0B 33 and row 1 holds (hop to 1).
    auto s = std::make_unique<Song>();
    auto put = [&](const EditOp& op) { REQUIRE(apply(*s, op)); };
    put(setTempo(*s, 125)); // a step (1/16) is 5760 frames
    Instrument noise = makeChipInstrument(InstrumentType::Noise, "NOISE");
    writeEnvelope(noise, EnvelopeParams{0, 0, 0xFF, 0});
    for (const EditOp& op : setInstrument(*s, 0, noise)) {
        put(op);
    }
    TableStep repeat;
    repeat.cmd = kCmdBeatRepeat;
    repeat.cmdValue = 0x33;
    put(setTableStep(*s, 0, 0, repeat));
    TableStep hold;
    hold.cmd = kCmdHop;
    hold.cmdValue = 0x01;
    put(setTableStep(*s, 0, 1, hold));
    PhraseStep step;
    step.note = 48;
    step.instrument = 0;
    step.cmd = kCmdTable;
    step.cmdValue = 0x00;
    put(setPhraseStep(*s, 0, 0, step));
    put(setChainStep(*s, 0, 0, ChainStep{0, 0}));
    put(setSongCell(*s, 0, 0, 0));

    Stems sink;
    ExportOptions o;
    o.stems = true;
    o.maxTailSeconds = 0.2;
    exportSong(*s, SampleBank{}, kRate, o, sink);
    const std::vector<float>& tr = sink.streams[1];
    constexpr std::size_t L = 5760;
    REQUIRE(tr.size() >= 2 * 4 * L);
    auto same = [&](std::size_t a, std::size_t b) {
        for (std::size_t f = 100; f < L - 100; ++f) {
            if (tr[2 * (a + f)] != tr[2 * (b + f)]) {
                return false;
            }
        }
        return true;
    };
    CHECK(same(0, L));
    CHECK(same(0, 2 * L));
    CHECK_FALSE(same(0, 3 * L));
}

namespace {

// A song of one long 220 Hz sine on track 1 (a Sample instrument at its own pitch), with the
// given commands on its first steps.
std::unique_ptr<Song> sineSong(SampleBank& bank, std::initializer_list<std::pair<int, std::uint8_t>> repeats)
{
    auto s = std::make_unique<Song>();
    auto put = [&](const EditOp& op) { REQUIRE(apply(*s, op)); };
    put(setTempo(*s, 125)); // a step (1/16) is 5760 frames
    std::vector<float> sine(static_cast<std::size_t>(kRate) * 3);
    for (std::size_t i = 0; i < sine.size(); ++i) {
        sine[i] = 0.5f * std::sin(6.2831853f * 220.0f * static_cast<float>(i) / kRate);
    }
    bank[0] = makeSample(sine, 1, kRate, "SINE");
    for (const EditOp& op : setSampleFile(*s, 0, "SINE")) {
        put(op);
    }
    const Instrument inst = makeSampleInstrument(0, "SINE");
    for (const EditOp& op : setInstrument(*s, 0, inst)) {
        put(op);
    }
    PhraseStep first;
    first.note = readSampleParams(inst).rootNote;
    first.instrument = 0;
    put(setPhraseStep(*s, 0, 0, first));
    for (const auto& [step, value] : repeats) {
        PhraseStep ps = s->phrases[0].steps[static_cast<std::size_t>(step)];
        ps.cmd = kCmdBeatRepeat;
        ps.cmdValue = value;
        put(setPhraseStep(*s, 0, step, ps));
    }
    put(setChainStep(*s, 0, 0, ChainStep{0, 0}));
    put(setSongCell(*s, 0, 0, 0));
    return s;
}

} // namespace

TEST_CASE("0B: no clicks where a slice starts replaying, nor where a new 0B cuts a replay short")
{
    // 0B 33 on step 0 (recorded on step 0, heard on steps 1 and 2) and again on step 2,
    // in the middle of a replay. Every edge should be no sharper than the sine itself.
    SampleBank plainBank{}, bank{};
    const auto plain = sineSong(plainBank, {});
    const auto s = sineSong(bank, {{0, 0x33}, {2, 0x33}});
    const RenderResult a = renderSong(*plain, plainBank, kRate, 6 * 5760);
    const RenderResult b = renderSong(*s, bank, kRate, 6 * 5760);
    const float natural = largestStep(a.stereo);
    REQUIRE(natural > 0.001f);
    CHECK(largestStep(b.stereo) < natural * 3.0f);
    CHECK(b.stereo != a.stereo); // the repeats are there
}

TEST_CASE("TREMOLO while stopped follows the song's tempo, not the last play's")
{
    // TEMPO 60: a 1/4 tremolo on a held preview note is one cycle a second (48000 frames).
    // The clock, never played, still runs at its default 128 BPM: half a cycle every 11250.
    auto engine = std::make_unique<Engine>(kRate);
    SampleLibrary library(engine.get());
    Document doc(engine.get());
    auto song = std::make_unique<Song>();
    auto put = [&](const EditOp& op) { REQUIRE(apply(*song, op)); };
    put(setTempo(*song, 60));
    Instrument pulse = makeChipInstrument(InstrumentType::Pulse, "PULSE");
    writeEnvelope(pulse, EnvelopeParams{0, 0, 0xFF, 0});
    for (const EditOp& op : setInstrument(*song, 0, pulse)) {
        put(op);
    }
    put(setRackEffect(*song, 0, 1, EffectType::Tremolo));
    put(setRackParam(*song, 0, 1, 1, stepByte(3, 12))); // 1/4
    put(setRackParam(*song, 0, 1, 2, 0xFF));            // DEPTH 100
    doc.replaceSong(*song);
    std::vector<float> buf(2 * 480);
    do {
        doc.flush();
        engine->process(buf.data(), 64);
    } while (doc.pending() > 0);
    RackHost racks(engine.get());
    racks.sync(doc.song());
    engine->process(buf.data(), 64);

    Command preview{Command::Type::PreviewNote, 48.0f, 0, 0x00};
    engine->post(preview);
    std::vector<float> peaks;
    for (int b = 0; b < 60; ++b) { // 28800 frames, a peak per 480
        engine->process(buf.data(), 480);
        float p = 0.0f;
        for (float v : buf) {
            p = std::max(p, std::fabs(v));
        }
        peaks.push_back(p);
    }
    const float top = *std::max_element(peaks.begin(), peaks.end());
    REQUIRE(top > 0.05f);
    CHECK(peaks[11250 / 480] > 0.3f * top); // 60 BPM: still well up a quarter of a second in
    CHECK(peaks[24000 / 480] < 0.1f * top); // half a second: the bottom of the cycle
}

TEST_CASE("a sample rate far too low is raised, so nothing hangs or overruns")
{
    // 999 BPM at 100 Hz would be ticks shorter than a frame; 0B's slice would be shorter than
    // its fades. The engine runs at its lowest rate instead.
    SampleBank bank{};
    auto s = sineSong(bank, {{0, 0x00}});
    REQUIRE(apply(*s, setTempo(*s, 999)));
    const RenderResult r = renderSong(*s, bank, 100, 2000);
    CHECK(r.stereo.size() == 2 * 2000);
    CHECK(usableSampleRate(100) == kMinSampleRate);
    CHECK(usableSampleRate(48000) == 48000);
    // Names from an empty view: nothing copied from a null pointer.
    CHECK(makeSampleInstrument(0, std::string_view{}).name[0] == '\0');
    CHECK_FALSE(setInstrumentName(*s, 0, std::string_view{}).empty());
}

TEST_CASE("review fixes: TREMOLO's RATE runs slowest to fastest; GATE THRESHOLD 00 reads OFF")
{
    for (std::size_t i = 1; i < kTremoloBeats.size(); ++i) {
        CHECK(kTremoloBeats[i] < kTremoloBeats[i - 1]);
    }
    const ParamInfo& rate = effectInfo(EffectType::Tremolo).params[1];
    CHECK(rate.steps[4] == "1/8.");
    CHECK(rate.steps[5] == "1/4T");
    const ParamInfo& threshold = effectInfo(EffectType::Gate).params[0];
    CHECK(threshold.zeroText == "OFF");
}

TEST_CASE("0B: no click when a new 0B lands as a replay begins, nor when Stop cuts a replay")
{
    SampleBank plainBank{}, bank{};
    const auto plain = sineSong(plainBank, {});
    const float natural = largestStep(renderSong(*plain, plainBank, kRate, 4 * 5760).stereo);
    REQUIRE(natural > 0.001f);

    // 0B 33 on steps 0 and 1: the second arrives on the very frame the first starts replaying.
    const auto twice = sineSong(bank, {{0, 0x33}, {1, 0x33}});
    CHECK(largestStep(renderSong(*twice, bank, kRate, 6 * 5760).stereo) < natural * 3.0f);

    // Stop in the middle of a replay.
    SampleBank liveBank{};
    const auto song = sineSong(liveBank, {{0, 0x33}});
    auto engine = std::make_unique<Engine>(kRate);
    SampleLibrary library(engine.get());
    REQUIRE(library.assign(0, liveBank[0]));
    Document doc(engine.get());
    doc.replaceSong(*song);
    std::vector<float> buf(2 * 480), heard;
    do {
        doc.flush();
        engine->process(buf.data(), 64);
    } while (doc.pending() > 0);
    engine->post({Command::Type::Play, 0.0f});
    for (int b = 0; b < 30; ++b) { // 14400 frames: in the first replay (5760..11520) and on
        engine->process(buf.data(), 480);
        heard.insert(heard.end(), buf.begin(), buf.end());
    }
    engine->post({Command::Type::Stop});
    for (int b = 0; b < 10; ++b) {
        engine->process(buf.data(), 480);
        heard.insert(heard.end(), buf.begin(), buf.end());
    }
    CHECK(largestStep(heard) < natural * 3.0f);
}

TEST_CASE("at the lowest sample rate and the highest tempo, no sequencer event is dropped")
{
    // Every track plays a note on every step at 999 BPM: the same stretch of music has the
    // same events at 8 kHz as at 48 kHz.
    auto s = std::make_unique<Song>();
    auto put = [&](const EditOp& op) { REQUIRE(apply(*s, op)); };
    put(setTempo(*s, 999));
    Instrument pulse = makeChipInstrument(InstrumentType::Pulse, "PULSE");
    for (const EditOp& op : setInstrument(*s, 0, pulse)) {
        put(op);
    }
    for (int step = 0; step < 16; ++step) {
        PhraseStep ps;
        ps.note = static_cast<std::uint8_t>(48 + step % 12);
        ps.instrument = 0;
        ps.cmd = kCmdArpeggio; // a new pitch every tick: an event from every track on every tick
        ps.cmdValue = 0x47;
        put(setPhraseStep(*s, 0, step, ps));
    }
    put(setChainStep(*s, 0, 0, ChainStep{0, 0}));
    for (int t = 0; t < kTrackCount; ++t) {
        put(setSongCell(*s, 0, t, 0));
    }
    // 1.024 s at both: whole 256-frame sub-blocks at either rate (8192 and 49152 frames).
    static_assert(kRate == 6 * kMinSampleRate);
    const RenderResult low = renderSong(*s, SampleBank{}, kMinSampleRate, 32 * 256);
    const RenderResult high = renderSong(*s, SampleBank{}, kRate, 6 * 32 * 256);
    CHECK(low.events == high.events);
}
