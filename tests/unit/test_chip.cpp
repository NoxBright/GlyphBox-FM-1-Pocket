// M3.1: chip instruments (Pulse, Wave, Noise) and the shared envelope.

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/realtime.hpp"
#include "tracker/engine/render/offline.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/engine/sample/sample_voice.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/engine/synth/chip_voice.hpp"
#include "tracker/engine/synth/envelope.hpp"
#include "tracker/engine/synth/wave_tables.hpp"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

using namespace tracker::engine;
using namespace tracker::engine::model;

namespace {

constexpr double kPi = 3.14159265358979323846;

// Mono render of a chip voice.
std::vector<float> renderChip(InstrumentType type, ChipParams p, int note, int frames, int rate = 48000,
                              EnvelopeParams env = {})
{
    ChipVoice v;
    v.start(type, p, env, static_cast<std::uint8_t>(note), 1.0f, rate);
    std::vector<float> stereo(static_cast<std::size_t>(frames) * 2, 0.0f);
    v.render(stereo.data(), frames);
    std::vector<float> mono(static_cast<std::size_t>(frames));
    for (int i = 0; i < frames; ++i) {
        mono[static_cast<std::size_t>(i)] = stereo[static_cast<std::size_t>(2 * i)];
    }
    return mono;
}

// Fraction of the signal's energy that sits on multiples of `cycles` (DFT bins
// of an N-sample window holding a whole number of cycles). 1.0 = no aliasing.
double harmonicFraction(const std::vector<float>& x, int cycles)
{
    const int n = static_cast<int>(x.size());
    double total = 0.0;
    double mean = 0.0;
    for (float v : x) {
        mean += v;
    }
    mean /= n;
    for (float v : x) {
        total += (v - mean) * (v - mean);
    }
    double harmonic = 0.0;
    for (int k = cycles; k < n / 2; k += cycles) {
        double re = 0.0;
        double im = 0.0;
        for (int i = 0; i < n; ++i) {
            const double a = 2.0 * kPi * k * i / n;
            re += (x[static_cast<std::size_t>(i)] - mean) * std::cos(a);
            im -= (x[static_cast<std::size_t>(i)] - mean) * std::sin(a);
        }
        harmonic += 2.0 * (re * re + im * im) / n; // Parseval: one-sided bin energy
    }
    return harmonic / total;
}

} // namespace

TEST_CASE("envelope: the default is exactly 1; attack, decay, sustain and release take their times")
{
    Envelope d;
    d.start(EnvelopeParams{}, 48000);
    for (int i = 0; i < 1000; ++i) {
        REQUIRE(d.next() == 1.0f);
    }
    CHECK_FALSE(d.ownsRelease());

    EnvelopeParams p;
    p.attack = 0x10;  // (16/255)^2 x 10 s = 39 ms
    p.decay = 0x10;
    p.sustain = 0x80;
    p.release = 0x10;
    Envelope e;
    e.start(p, 48000);
    const int t = static_cast<int>(envelopeSeconds(0x10) * 48000);
    CHECK(e.next() == 0.0f);
    for (int i = 1; i < t; ++i) {
        e.next();
    }
    CHECK(e.next() == doctest::Approx(1.0f).epsilon(0.01));
    for (int i = 0; i < t + 10; ++i) {
        e.next();
    }
    CHECK(e.next() == doctest::Approx(128.0f / 255.0f));
    e.release();
    CHECK(e.releasing());
    int n = 0;
    while (!e.finished() && n < 10 * t) {
        e.next();
        ++n;
    }
    CHECK(e.finished());
    // RELEASE is the fade's length from whatever level the note is at (decision 0041). Before, it was
    // timed from full level, so this release from sustain 80 took only about half of it.
    CHECK(n == doctest::Approx(t).epsilon(0.02));

    // Released during the attack, at a low level, it still takes the RELEASE time.
    Envelope early;
    early.start(p, 48000);
    for (int i = 0; i < t / 4; ++i) {
        early.next();
    }
    early.release();
    int m = 0;
    while (!early.finished() && m < 10 * t) {
        early.next();
        ++m;
    }
    CHECK(m == doctest::Approx(t).epsilon(0.02));
}

TEST_CASE("envelope repeat: attack and decay cycle while held; release still ends it (decision 0046)")
{
    EnvelopeParams p;
    p.attack = 0x10;
    p.decay = 0x10;
    p.sustain = 0x80;
    p.release = 0x10;
    p.repeat = true;
    Envelope e;
    e.start(p, 48000);
    const int t = static_cast<int>(envelopeSeconds(0x10) * 48000);
    // Count the times the level comes back to full over five attack-and-decay lengths.
    int peaks = 0;
    float lowest = 1.0f;
    float previous = 0.0f;
    bool rising = true;
    for (int i = 0; i < 10 * t; ++i) {
        const float v = e.next();
        if (rising && v < previous) {
            ++peaks; // turned down: a peak
            rising = false;
        } else if (!rising && v > previous) {
            rising = true;
        }
        if (i > 2 * t) {
            lowest = std::min(lowest, v);
        }
        previous = v;
    }
    CHECK(peaks >= 4);
    CHECK(lowest == doctest::Approx(128.0f / 255.0f).epsilon(0.01)); // never below the sustain level
    e.release();
    int n = 0;
    while (!e.finished() && n < 10 * t) {
        e.next();
        ++n;
    }
    CHECK(e.finished());

    // Stored in byte 38; off by default, and without a decay to sustain it changes nothing.
    Instrument inst = makeChipInstrument(InstrumentType::Pulse, "P");
    CHECK_FALSE(readEnvelope(inst).repeat);
    writeEnvelope(inst, p);
    CHECK(inst.params[instrument_param::kEnvRepeat] == 1);
    CHECK(readEnvelope(inst) == p);
    EnvelopeParams flat;
    flat.repeat = true;
    Envelope d;
    d.start(flat, 48000);
    for (int i = 0; i < 1000; ++i) {
        REQUIRE(d.next() == 1.0f);
    }
}

TEST_CASE("chip params: regions per type, envelope stored so zeros mean none")
{
    Instrument inst;
    CHECK(readEnvelope(inst) == EnvelopeParams{});
    Instrument pulse = makeChipInstrument(InstrumentType::Pulse, "LEAD");
    CHECK(readChipParams(pulse).shape == 0x80);
    CHECK(readChipParams(pulse).volume == 0xC0);
    CHECK_FALSE(chipRegionEmpty(pulse, InstrumentType::Pulse));
    CHECK(chipRegionEmpty(pulse, InstrumentType::Wave));
    ChipParams p = readChipParams(pulse);
    p.sweep = -12;
    p.crush = 4;
    writeChipParams(pulse, p);
    CHECK(readChipParams(pulse) == p);
    EnvelopeParams e{1, 2, 3, 4};
    writeEnvelope(pulse, e);
    CHECK(readEnvelope(pulse) == e);
    // Switching type keeps the other region intact.
    pulse.type = InstrumentType::Wave;
    CHECK(readChipParams(pulse).volume == 0); // the Wave region is unused
    pulse.type = InstrumentType::Pulse;
    CHECK(readChipParams(pulse).sweep == -12);
    // Sample settings do not overlap the chip regions.
    Instrument s = makeSampleInstrument(0x05, "S");
    CHECK(chipRegionEmpty(s, InstrumentType::Pulse));
    CHECK(chipRegionEmpty(s, InstrumentType::Noise));
}

TEST_CASE("pulse: PolyBLEP keeps a high note almost free of aliasing, far cleaner than a naive pulse")
{
    // A-7 (3520 Hz) at 48 kHz: 4800 samples hold exactly 352 cycles.
    ChipParams p;
    p.shape = 0x40; // 25 %
    const auto blep = renderChip(InstrumentType::Pulse, p, 93, 4800);
    std::vector<float> naive(4800);
    for (int i = 0; i < 4800; ++i) {
        const double ph = std::fmod(i * 3520.0 / 48000.0, 1.0);
        naive[static_cast<std::size_t>(i)] = ph < 0.25 ? 1.0f : -1.0f;
    }
    const double clean = harmonicFraction(blep, 352);
    const double dirty = harmonicFraction(naive, 352);
    CHECK(clean > 0.995);
    CHECK((1.0 - clean) < (1.0 - dirty) / 8.0); // at least 9 dB less aliased energy
}

TEST_CASE("wave: band-limited tables put all the energy on harmonics; the eight shapes differ")
{
    ChipParams p;
    p.shape = 2; // saw
    const auto saw = renderChip(InstrumentType::Wave, p, 93, 4800);
    CHECK(harmonicFraction(saw, 352) > 0.999);
    p.shape = 0;
    const auto sine = renderChip(InstrumentType::Wave, p, 93, 4800);
    CHECK(std::memcmp(saw.data(), sine.data(), saw.size() * sizeof(float)) != 0);
    // The low octave uses the richest table, the top octave a thinner one.
    const WaveTables& t = WaveTables::instance();
    CHECK(t.table(2, 100.0 / 48000.0) != t.table(2, 10000.0 / 48000.0));
}

TEST_CASE("noise: the short LFSR repeats every 127 steps, the long one does not")
{
    // At 7040 Hz output, A-4 clocks the LFSR at 3520 Hz: one step every 2 samples.
    ChipParams p;
    p.shape = static_cast<std::uint8_t>(NoiseMode::Short);
    const auto s = renderChip(InstrumentType::Noise, p, 57, 2000, 7040);
    for (int i = 100; i < 1000; ++i) {
        REQUIRE(s[static_cast<std::size_t>(i)] == s[static_cast<std::size_t>(i + 254)]);
    }
    p.shape = static_cast<std::uint8_t>(NoiseMode::Long);
    const auto l = renderChip(InstrumentType::Noise, p, 57, 2000, 7040);
    int same = 0;
    for (int i = 100; i < 1000; ++i) {
        same += l[static_cast<std::size_t>(i)] == l[static_cast<std::size_t>(i + 254)] ? 1 : 0;
    }
    CHECK(same < 800);
    p.shape = static_cast<std::uint8_t>(NoiseMode::White);
    const auto w = renderChip(InstrumentType::Noise, p, 57, 2000);
    CHECK(w == renderChip(InstrumentType::Noise, p, 57, 2000)); // deterministic
}

TEST_CASE("chip voice: crush quantises; sweep bends the pitch; release ends the note")
{
    ChipParams p;
    p.shape = 3; // square table
    p.crush = 14; // 4 levels
    const auto c = renderChip(InstrumentType::Wave, p, 48, 2000);
    std::vector<float> levels;
    for (float v : c) {
        if (std::find(levels.begin(), levels.end(), v) == levels.end()) {
            levels.push_back(v);
        }
    }
    CHECK(levels.size() <= 5);

    ChipVoice v;
    ChipParams sw;
    sw.sweep = 48; // +12 semitones per second
    v.start(InstrumentType::Pulse, sw, {}, 48, 1.0f, 48000);
    const double before = v.increment();
    std::vector<float> buf(48000 * 2);
    v.render(buf.data(), 48000);
    CHECK(v.increment() == doctest::Approx(before * 2.0).epsilon(0.01)); // an octave up after a second

    EnvelopeParams env;
    env.release = 0x20;
    v.start(InstrumentType::Pulse, ChipParams{}, env, 48, 1.0f, 48000);
    v.render(buf.data(), 100);
    v.release();
    CHECK(v.releasing());
    int frames = 0;
    while (v.active() && frames < 48000 * 2) {
        v.render(buf.data(), 64);
        frames += 64;
    }
    CHECK_FALSE(v.active());
    CHECK(frames == doctest::Approx(envelopeSeconds(0x20) * 48000).epsilon(0.05));
}

TEST_CASE("sample voice: an attack fades the start in; the default envelope changes nothing")
{
    std::vector<float> pcm(4800, 0.5f);
    const auto data = makeSample(pcm, 1, 48000, "DC");
    SampleParams sp;
    SampleVoice a;
    a.start(data.get(), sp, sp.rootNote, 1.0f, 48000);
    SampleVoice b;
    EnvelopeParams env;
    env.attack = 0x08;
    b.start(data.get(), sp, sp.rootNote, 1.0f, 48000, 0, env);
    std::vector<float> oa(200, 0.0f), ob(200, 0.0f);
    a.render(oa.data(), 100);
    b.render(ob.data(), 100);
    CHECK(oa[0] == 0.5f);
    CHECK(ob[0] == 0.0f);
    CHECK(ob[198] > 0.0f);
    CHECK(ob[198] < 0.5f);
}

TEST_CASE("engine: chip instruments play through a song")
{
    auto s = std::make_unique<Song>();
    for (const EditOp& op : setInstrument(*s, 0, makeChipInstrument(InstrumentType::Pulse, "P"))) {
        apply(*s, op);
    }
    for (const EditOp& op : setInstrument(*s, 1, makeChipInstrument(InstrumentType::Wave, "W"))) {
        apply(*s, op);
    }
    for (const EditOp& op : setInstrument(*s, 2, makeChipInstrument(InstrumentType::Noise, "N"))) {
        apply(*s, op);
    }
    for (int t = 0; t < 3; ++t) {
        PhraseStep st;
        st.note = static_cast<std::uint8_t>(48 + t * 5);
        st.instrument = static_cast<std::uint8_t>(t);
        apply(*s, setPhraseStep(*s, t, 0, st));
        apply(*s, setChainStep(*s, t, 0, ChainStep{static_cast<std::uint8_t>(t), 0}));
        apply(*s, setSongCell(*s, 0, t, static_cast<std::uint8_t>(t)));
    }
    const SampleBank none{};
    const RenderResult r = renderSong(*s, none, 48000, 24000);
    CHECK(r.peak > 0.1f);
    CHECK(r.peak < 1.0f);
    CHECK(r.events == 3);
    const RenderResult again = renderSong(*s, none, 48000, 24000);
    CHECK(std::memcmp(r.stereo.data(), again.stereo.data(), r.stereo.size() * sizeof(float)) == 0);
}

TEST_CASE("chip voices allocate nothing on the audio thread")
{
    auto engine = std::make_unique<Engine>(48000);
    Document doc(engine.get());
    for (int t = 0; t < 3; ++t) {
        const InstrumentType type = t == 0 ? InstrumentType::Pulse : t == 1 ? InstrumentType::Wave : InstrumentType::Noise;
        for (const EditOp& op : setInstrument(doc.song(), t, makeChipInstrument(type, "C"))) {
            REQUIRE(doc.edit(op));
        }
        PhraseStep st;
        st.note = 60;
        st.instrument = static_cast<std::uint8_t>(t);
        st.cmd = kCmdVibrato;
        st.cmdValue = 0x44;
        REQUIRE(doc.edit(setPhraseStep(doc.song(), t, 0, st)));
        REQUIRE(doc.edit(setChainStep(doc.song(), t, 0, ChainStep{static_cast<std::uint8_t>(t), 0})));
        REQUIRE(doc.edit(setSongCell(doc.song(), 0, t, static_cast<std::uint8_t>(t))));
    }
    std::vector<float> buf(512 * 2);
    while (doc.pending() > 0) {
        doc.flush();
        engine->process(buf.data(), 0);
    }
    engine->post({Command::Type::Play, 0.0f});
    const std::uint32_t before = rt::allocationsInRealtime();
    {
        rt::ScopedRealtime realtime;
        for (int i = 0; i < 200; ++i) {
            engine->process(buf.data(), 512);
        }
    }
    CHECK(rt::allocationsInRealtime() == before);
}

TEST_CASE("envelope: after an attack, decay 00 reaches a lower sustain in 5 ms, not in one sample (review fix)")
{
    EnvelopeParams p;
    p.attack = 0x10; // about 39 ms
    p.decay = 0;
    p.sustain = 0x80;
    Envelope e;
    e.start(p, 48000);
    const float sustain = 128.0f / 255.0f;
    float prev = e.next();
    float largestDrop = 0.0f;
    int peakAt = -1;
    int sustainAt = -1;
    for (int i = 1; i < 48000 && sustainAt < 0; ++i) {
        const float v = e.next();
        largestDrop = std::max(largestDrop, prev - v);
        if (peakAt < 0 && v >= 1.0f) {
            peakAt = i;
        }
        if (peakAt >= 0 && v <= sustain) {
            sustainAt = i;
        }
        prev = v;
    }
    REQUIRE(peakAt > 0);
    REQUIRE(sustainAt > peakAt);
    CHECK(largestDrop < 0.003f);                           // was a 0.5 jump in one sample
    CHECK(sustainAt - peakAt == doctest::Approx(240).epsilon(0.02)); // 5 ms at 48 kHz

    // Without an attack the note still starts straight at the sustain level.
    p.attack = 0;
    e.start(p, 48000);
    CHECK(e.next() == doctest::Approx(sustain));
}
