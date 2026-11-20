// M1.5: sequencer events -> voices -> channel strips -> master bus.

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/realtime.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/engine/sample/sample_params.hpp"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

using namespace tracker::engine;
using namespace tracker::engine::model;

namespace {

constexpr int kRate = 48000;
constexpr int kStep = 5760; // one step at 125 BPM, groove 6

// A playable rig: engine + document + sample library, tempo 125, one sample
// in slot 0 and a Sample instrument 00 that plays it.
struct Rig {
    std::unique_ptr<Engine> engine = std::make_unique<Engine>(kRate);
    Document doc{engine.get()};
    SampleLibrary lib{engine.get()};

    explicit Rig(std::vector<float> sample, int channels = 1)
    {
        REQUIRE(lib.assign(0, makeSample(std::move(sample), channels, kRate, "s")));
        doc.edit(setTempo(doc.song(), 125));
        Instrument inst = makeSampleInstrument(0x00, "S");
        SampleParams p = readSampleParams(inst);
        p.volume = 0xFF; // unity, so tests can predict levels
        writeSampleParams(inst, p);
        setInstrument(0, inst);
        for (int t = 0; t < kTrackCount; ++t) {
            doc.edit(setRackParam(doc.song(), t, 0, kStripVolume, 0xFF));
        }
    }

    void setInstrument(int id, const Instrument& inst)
    {
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(&inst);
        const auto offset = static_cast<std::uint32_t>(offsetof(Song, instruments) + id * sizeof(Instrument));
        REQUIRE(doc.edit(makeEdits(doc.song(), offset, std::span<const std::uint8_t>(bytes, sizeof(Instrument)))));
    }

    // Track `track` plays chain 00 -> phrase `phrase` from song row 0.
    void route(int track, int phrase = 0)
    {
        doc.edit(setSongCell(doc.song(), 0, track, static_cast<std::uint8_t>(phrase)));
        doc.edit(setChainStep(doc.song(), phrase, 0, ChainStep{static_cast<std::uint8_t>(phrase), 0}));
    }

    void step(int phrase, int index, PhraseStep s) { REQUIRE(doc.edit(setPhraseStep(doc.song(), phrase, index, s))); }

    std::vector<float> play(int frames, int block = 256)
    {
        REQUIRE(engine->post({Command::Type::Play, 0.0f}));
        return render(frames, block);
    }

    std::vector<float> render(int frames, int block = 256)
    {
        std::vector<float> out(static_cast<std::size_t>(frames) * 2);
        for (int done = 0; done < frames;) {
            const int n = std::min(block, frames - done);
            engine->process(out.data() + static_cast<std::ptrdiff_t>(done) * 2, n);
            done += n;
        }
        return out;
    }
};

PhraseStep noteStep(std::uint8_t note, std::uint8_t inst = 0x00)
{
    PhraseStep s;
    s.note = note;
    s.instrument = inst;
    return s;
}

std::vector<float> dc(float level, int frames) { return std::vector<float>(static_cast<std::size_t>(frames), level); }

float maxStep(const std::vector<float>& stereo, int channel, int from, int to)
{
    float m = 0.0f;
    for (int i = from + 1; i < to; ++i) {
        m = std::max(m, std::fabs(stereo[static_cast<std::size_t>(2 * i + channel)] -
                                  stereo[static_cast<std::size_t>(2 * (i - 1) + channel)]));
    }
    return m;
}

} // namespace

TEST_CASE("a note plays its sample on the exact frame, at the predicted level")
{
    std::vector<float> ramp(2000);
    for (int i = 0; i < 2000; ++i) {
        ramp[static_cast<std::size_t>(i)] = 0.5f * static_cast<float>(i) / 2000.0f;
    }
    Rig rig(ramp);
    rig.route(0);
    rig.step(0, 0, noteStep(48)); // root note: the sample at its own speed
    const auto out = rig.play(3000);

    // Instrument FF, strip volume FF, centre pan: the sample comes out unchanged.
    for (int i = 0; i < 2000; ++i) {
        REQUIRE(out[static_cast<std::size_t>(2 * i)] == doctest::Approx(ramp[static_cast<std::size_t>(i)]));
        REQUIRE(out[static_cast<std::size_t>(2 * i + 1)] == doctest::Approx(ramp[static_cast<std::size_t>(i)]));
    }
    CHECK(out[2 * 2500] == 0.0f); // the sample ended
}

TEST_CASE("notes start on their step boundaries")
{
    Rig rig(dc(0.25f, 100));
    rig.route(0);
    rig.step(0, 0, noteStep(48));
    rig.step(0, 2, noteStep(48));
    const auto out = rig.play(3 * kStep);
    CHECK(out[2 * (2 * kStep - 1)] == 0.0f);
    CHECK(out[2 * (2 * kStep)] == doctest::Approx(0.25f));
    CHECK(out[2 * (2 * kStep + 50)] == doctest::Approx(0.25f));
}

TEST_CASE("Volume column, instrument volume and strip volume all apply the volume curve")
{
    Rig rig(dc(0.5f, 50000));
    rig.route(0);
    PhraseStep s = noteStep(48);
    s.volume = 0x80;
    s.flags = kStepHasVolume;
    rig.step(0, 0, s);
    Instrument inst = makeSampleInstrument(0x00, "S");
    SampleParams p = readSampleParams(inst);
    p.volume = 0xC0;
    writeSampleParams(inst, p);
    rig.setInstrument(0, inst);
    rig.doc.edit(setRackParam(rig.doc.song(), 0, 0, kStripVolume, 0x80));
    const auto out = rig.play(1000);
    CHECK(out[100] == doctest::Approx(0.5f * volumeGain(0x80) * volumeGain(0xC0) * volumeGain(0x80)));
}

TEST_CASE("pan: 00 is hard left, FF hard right, 80 centre at unity")
{
    struct Case {
        std::uint8_t pan;
        float left;
        float right;
    };
    for (const Case c : {Case{0x00, 0.5f, 0.0f}, Case{0xFF, 0.0f, 0.5f}, Case{0x80, 0.5f, 0.5f},
                         Case{0x40, 0.5f, 0.25f}}) {
        CAPTURE(static_cast<int>(c.pan));
        Rig rig(dc(0.5f, 5000));
        rig.route(0);
        rig.step(0, 0, noteStep(48));
        rig.doc.edit(setRackParam(rig.doc.song(), 0, 0, kStripPan, c.pan));
        const auto out = rig.play(1000);
        CHECK(out[2 * 500] == doctest::Approx(c.left));
        CHECK(out[2 * 500 + 1] == doctest::Approx(c.right));
    }
}

TEST_CASE("retriggering and OFF fade instead of clicking")
{
    Rig rig(dc(0.8f, 100000)); // a long flat sample: any jump would be a click
    rig.route(0);
    rig.step(0, 0, noteStep(48));
    PhraseStep off;
    off.note = kNoteOff;
    rig.step(0, 1, off);
    const auto out = rig.play(2 * kStep);

    // OFF at kStep: from 0.8 to silence over 5 ms (240 frames), in small steps.
    CHECK(out[2 * (kStep - 1)] == doctest::Approx(0.8f));
    CHECK(maxStep(out, 0, kStep - 10, kStep + 300) <= 0.8f / 240.0f + 1e-5f);
    CHECK(out[2 * (kStep + 245)] == 0.0f);

    // Retrigger: the old note becomes a fading tail under the new one.
    Rig re(dc(0.4f, 100000));
    re.route(0);
    re.step(0, 0, noteStep(48));
    re.step(0, 1, noteStep(48));
    const auto r = re.play(2 * kStep);
    CHECK(r[2 * (kStep - 1)] == doctest::Approx(0.4f));
    CHECK(r[2 * kStep] == doctest::Approx(0.8f).epsilon(0.01)); // tail just starting to fade + new note
    CHECK(r[2 * (kStep + 300)] == doctest::Approx(0.4f));        // tail gone, new note continues
}

TEST_CASE("a volume-only step glides the playing note to its new level")
{
    Rig rig(dc(0.5f, 100000));
    rig.route(0);
    rig.step(0, 0, noteStep(48));
    PhraseStep v;
    v.volume = 0x00;
    v.flags = kStepHasVolume;
    rig.step(0, 1, v);
    const auto out = rig.play(2 * kStep);
    CHECK(out[2 * (kStep - 1)] == doctest::Approx(0.5f));
    CHECK(maxStep(out, 0, kStep - 5, kStep + 300) <= 0.5f / 240.0f + 1e-5f);
    CHECK(out[2 * (kStep + 260)] == 0.0f);
}

TEST_CASE("missing instruments and empty sample slots stay silent")
{
    Rig rig(dc(0.5f, 1000));
    rig.route(0);
    rig.step(0, 0, noteStep(48, kEmpty)); // no instrument chosen
    rig.step(0, 1, noteStep(48, 0x05));   // instrument 05 is type None
    Instrument inst = makeSampleInstrument(0x40, "EMPTY");   // slot 40 holds no sample
    rig.setInstrument(6, inst);
    rig.step(0, 2, noteStep(48, 0x06));
    const auto out = rig.play(4 * kStep);
    CHECK(std::all_of(out.begin(), out.end(), [](float x) { return x == 0.0f; }));
}

TEST_CASE("eight loud tracks never exceed full scale")
{
    Rig rig(dc(1.0f, 20000));
    for (int t = 0; t < kTrackCount; ++t) {
        rig.route(t, 0);
    }
    rig.route(0, 0);
    rig.step(0, 0, noteStep(48));
    const auto out = rig.play(4000);
    float peak = 0.0f;
    for (float x : out) {
        REQUIRE(std::isfinite(x));
        peak = std::max(peak, std::fabs(x));
    }
    CHECK(peak <= 1.0f);
    // The master limiter (M3.5) holds 8 x 1.0 at its 0 dB ceiling; the safety
    // clipper after it only rounds the top. Loud, never over.
    CHECK(peak > 0.95f);
    CHECK(rig.engine->limiterReductionDb() > 1.0f);
}

TEST_CASE("audio output is identical whatever the device block size")
{
    auto render = [](int block) {
        std::vector<float> s(30000);
        for (std::size_t i = 0; i < s.size(); ++i) {
            s[i] = 0.3f * std::sin(static_cast<float>(i) * 0.05f);
        }
        Rig rig(s);
        rig.doc.edit(setTempo(rig.doc.song(), 128)); // fractional tick length
        rig.route(0);
        rig.route(3);
        for (int i = 0; i < 16; i += 2) {
            rig.step(0, i, noteStep(static_cast<std::uint8_t>(40 + i)));
        }
        rig.doc.edit(setRackParam(rig.doc.song(), 3, 0, kStripPan, 0x20));
        return rig.play(4 * kRate, block);
    };
    const auto a = render(256);
    CHECK(render(64) == a);
    CHECK(render(1000) == a);
    CHECK(render(4096) == a);
    CHECK(render(37) == a);
}

TEST_CASE("the whole render path makes no allocations on the audio thread")
{
    Rig rig(dc(0.5f, 100000));
    for (int t = 0; t < kTrackCount; ++t) {
        rig.route(t);
    }
    for (int i = 0; i < 16; ++i) {
        rig.step(0, i, noteStep(static_cast<std::uint8_t>(36 + i)));
    }
    REQUIRE(rig.engine->post({Command::Type::Play, 0.0f}));
    std::vector<float> out(512 * 2);
    const auto before = tracker::engine::rt::allocationsInRealtime();
    {
        tracker::engine::rt::ScopedRealtime realtime;
        for (int i = 0; i < 400; ++i) {
            rig.engine->process(out.data(), 512);
        }
    }
    CHECK(tracker::engine::rt::allocationsInRealtime() == before);
}
