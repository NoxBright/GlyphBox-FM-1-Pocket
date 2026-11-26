// M3.7: drawn waves (Wave screen) and the sample settings of the Sample screen (decision 0032).

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/io/project_format.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/realtime.hpp"
#include "tracker/engine/sample/sample_data.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/engine/sample/sample_voice.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/engine/synth/drawn_waves.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/shell/app_shell.hpp"

#include <doctest.h>

#include <cmath>
#include <memory>
#include <vector>

using namespace tracker;
using namespace tracker::engine;
using namespace tracker::engine::model;

namespace {

constexpr double kTwoPi = 6.283185307179586;

DrawnWave sineWave(int harmonic = 1, double amp = 100.0)
{
    DrawnWave w;
    w.frameCount = 1;
    for (int i = 0; i < kWaveLength; ++i) {
        w.frames[0][static_cast<std::size_t>(i)] = static_cast<std::int8_t>(std::lround(amp * std::sin(kTwoPi * harmonic * i / kWaveLength)));
    }
    return w;
}

// Track 0 holds one note of a Wave instrument playing DRAWN 0.
struct WaveRig {
    std::unique_ptr<Engine> engine = std::make_unique<Engine>(48000);
    Document doc{engine.get()};
    WaveHost waves{engine.get()};
    std::vector<float> buf = std::vector<float>(512 * 2);

    explicit WaveRig(std::uint8_t morph = 0, int note = 48)
    {
        Instrument inst = makeChipInstrument(InstrumentType::Wave, "W");
        ChipParams p = readChipParams(inst);
        p.shape = static_cast<std::uint8_t>(kWaveDrawnFirst);
        p.volume = 0xFF;
        p.morph = morph;
        writeChipParams(inst, p);
        for (const EditOp& op : setInstrument(doc.song(), 0, inst)) {
            REQUIRE(doc.edit(op));
        }
        PhraseStep on;
        on.note = static_cast<std::uint8_t>(note);
        on.instrument = 0;
        REQUIRE(doc.edit(setPhraseStep(doc.song(), 0, 0, on)));
        REQUIRE(doc.edit(setChainStep(doc.song(), 0, 0, ChainStep{0, 0})));
        REQUIRE(doc.edit(setSongCell(doc.song(), 0, 0, 0)));
    }
    void drawFrame(int frame, const DrawnWave& from)
    {
        for (const EditOp& op : setWaveFrame(doc.song(), 0, frame, from.frames[0])) {
            REQUIRE(doc.edit(op));
        }
    }
    void settle()
    {
        while (doc.pending() > 0) {
            doc.flush();
            engine->process(buf.data(), 0);
        }
        waves.sync(doc.song());
        engine->process(buf.data(), 0);
        waves.collect();
    }
    std::vector<float> render(int blocks)
    {
        std::vector<float> out;
        for (int b = 0; b < blocks; ++b) {
            engine->process(buf.data(), 512);
            out.insert(out.end(), buf.begin(), buf.end());
        }
        return out;
    }
};

double rmsLeft(const std::vector<float>& x, std::size_t from, std::size_t to)
{
    double e = 0.0;
    for (std::size_t i = from; i < to; ++i) {
        e += static_cast<double>(x[2 * i]) * x[2 * i];
    }
    return std::sqrt(e / static_cast<double>(to - from));
}

// Correlation with a sine and cosine at `hz`: the amplitude of that partial.
double partial(const std::vector<float>& x, double hz, std::size_t from, std::size_t to)
{
    double s = 0.0;
    double c = 0.0;
    for (std::size_t i = from; i < to; ++i) {
        s += x[2 * i] * std::sin(kTwoPi * hz * static_cast<double>(i) / 48000.0);
        c += x[2 * i] * std::cos(kTwoPi * hz * static_cast<double>(i) / 48000.0);
    }
    return 2.0 * std::sqrt(s * s + c * c) / static_cast<double>(to - from);
}

} // namespace

TEST_CASE("drawn waves: pool, edit builders, classification and the WAVE chunk")
{
    auto s = std::make_unique<Song>();
    CHECK(s->waves[3].framesInUse() == 1); // 0 reads as 1
    const EditOp point = setWavePoint(*s, 3, 2, 63, -100);
    REQUIRE(isValid(point));
    CHECK(classify(point.offset).pool == Pool::Waves);
    CHECK(classify(point.offset).index == 3);
    REQUIRE(apply(*s, point));
    CHECK(s->waves[3].frames[2][63] == -100);
    REQUIRE(apply(*s, setWaveFrameCount(*s, 3, 16)));
    CHECK(s->waves[3].framesInUse() == 16);
    CHECK_FALSE(isValid(setWaveFrameCount(*s, 3, 17)));
    CHECK_FALSE(isValid(setWavePoint(*s, 16, 0, 0, 0)));
    CHECK(setWaveFrame(*s, 0, 0, std::span<const std::int8_t>(s->waves[0].frames[0].data(), 10)).empty());

    const auto bytes = io::encodeProject(*s);
    const io::DecodeResult back = io::decodeProject(bytes);
    REQUIRE(back.song);
    CHECK(back.song->waves == s->waves);
    CHECK(back.warnings.empty());
}

TEST_CASE("drawn-wave tables pass through the drawn points and drop harmonics for high notes")
{
    DrawnWave w;
    w.frameCount = 2;
    for (int i = 0; i < kWaveLength; ++i) {
        w.frames[0][static_cast<std::size_t>(i)] = static_cast<std::int8_t>(i < 32 ? 90 : -90); // a square
        w.frames[1][static_cast<std::size_t>(i)] = static_cast<std::int8_t>(2 * i - 63);         // a ramp
    }
    const auto t = DrawnWaveTables::build(w);
    REQUIRE(t->frames == 2);
    const int full = DrawnWaveTables::kLevels - 1;
    for (int f = 0; f < 2; ++f) {
        double mean = 0.0;
        for (int i = 0; i < kWaveLength; ++i) {
            mean += w.frames[static_cast<std::size_t>(f)][static_cast<std::size_t>(i)] / 127.0;
        }
        mean /= kWaveLength;
        for (int i = 0; i < kWaveLength; ++i) {
            const double want = w.frames[static_cast<std::size_t>(f)][static_cast<std::size_t>(i)] / 127.0 - mean; // DC removed
            REQUIRE(t->table(f, full)[i * (DrawnWaveTables::kSize / kWaveLength)] == doctest::Approx(want).epsilon(1e-4));
        }
    }
    // Level 0 is the fundamental alone: one sinusoid (whatever its phase).
    const float* l0 = t->table(0, 0);
    constexpr int K = DrawnWaveTables::kSize;
    double sn = 0.0;
    double cs = 0.0;
    for (int i = 0; i < K; ++i) {
        sn += l0[i] * std::sin(kTwoPi * i / K);
        cs += l0[i] * std::cos(kTwoPi * i / K);
    }
    CHECK(std::sqrt(sn * sn + cs * cs) * 2.0 / K > 0.5);
    for (int i = 0; i < K; ++i) {
        const double fit = (sn * std::sin(kTwoPi * i / K) + cs * std::cos(kTwoPi * i / K)) * 2.0 / K;
        REQUIRE(l0[i] == doctest::Approx(fit).epsilon(1e-4));
    }
    CHECK(DrawnWaveTables::levelFor(261.6 / 48000.0) == 5);   // C-4: all 32 harmonics fit
    CHECK(DrawnWaveTables::levelFor(4186.0 / 48000.0) == 2);  // C-8: only 4 do
    CHECK(DrawnWaveTables::levelFor(0.3) == 0);
}

TEST_CASE("a Wave instrument plays a drawn wave at the note's pitch; an empty wave is silent")
{
    WaveRig silent;
    silent.settle();
    silent.engine->post({Command::Type::Play, 0.0f});
    CHECK(rmsLeft(silent.render(20), 2000, 10000) < 1e-7);

    WaveRig r(0, 57); // A-4
    r.drawFrame(0, sineWave());
    r.settle();
    r.engine->post({Command::Type::Play, 0.0f});
    const auto out = r.render(20);
    CHECK(partial(out, 440.0, 2000, 10000) > 0.1);
    CHECK(partial(out, 880.0, 2000, 10000) < partial(out, 440.0, 2000, 10000) * 0.01);
}

TEST_CASE("MORPH sweeps from frame 0 to the last frame; editing a wave changes playing notes")
{
    WaveRig r(0x30, 57); // (30/FF)^2 x 10 s = 0.14 s
    r.drawFrame(0, sineWave(1));
    r.drawFrame(1, sineWave(3));
    REQUIRE(r.doc.edit(setWaveFrameCount(r.doc.song(), 0, 2)));
    r.settle();
    r.engine->post({Command::Type::Play, 0.0f});
    const auto out = r.render(40);
    // At the start the fundamental; after the sweep the third harmonic.
    CHECK(partial(out, 440.0, 0, 2400) > partial(out, 1320.0, 0, 2400) * 4.0);
    CHECK(partial(out, 1320.0, 12000, 18000) > partial(out, 440.0, 12000, 18000) * 4.0);

    // Edit frame 1 while the note holds on it: the note follows, and nothing allocates on the audio thread.
    r.drawFrame(1, sineWave(2));
    while (r.doc.pending() > 0) {
        r.doc.flush();
    }
    r.waves.sync(r.doc.song());
    std::vector<float> after;
    after.reserve(20 * 512 * 2); // the test's own buffer must not grow inside the real-time scope
    const auto before = rt::allocationsInRealtime();
    {
        rt::ScopedRealtime realtime;
        for (int b = 0; b < 20; ++b) {
            r.engine->process(r.buf.data(), 512);
            after.insert(after.end(), r.buf.begin(), r.buf.end());
        }
    }
    CHECK(rt::allocationsInRealtime() == before);
    r.waves.collect();
    CHECK(r.waves.inFlight() == 0);
    CHECK(partial(after, 880.0, 1000, 9000) > partial(after, 1320.0, 1000, 9000) * 4.0);
}

TEST_CASE("Wave instrument bytes: shape 8-23 picks a drawn wave, byte 19 is MORPH")
{
    Instrument inst = makeChipInstrument(InstrumentType::Wave, "W");
    ChipParams p = readChipParams(inst);
    CHECK(p.morph == 0);
    p.shape = static_cast<std::uint8_t>(kWaveChoices - 1);
    p.morph = 0x42;
    writeChipParams(inst, p);
    CHECK(inst.params[instrument_param::kWave + 3] == 0x42);
    CHECK(readChipParams(inst) == p);
    CHECK(isDrawnWave(readChipParams(inst).shape));
    inst.params[instrument_param::kWave + 1] = 0xFF; // out of range: the last drawn wave
    CHECK(readChipParams(inst).shape == kWaveChoices - 1);
}

// --- Sample settings --------------------------------------------------------------

namespace {

std::vector<float> renderSample(const SampleData* s, const SampleParams& p, int note, int frames,
                                const SliceStarts* slices = nullptr)
{
    SampleVoice v;
    v.start(s, p, static_cast<std::uint8_t>(note), 1.0f, 48000, 0, {}, slices);
    std::vector<float> out(static_cast<std::size_t>(frames) * 2, 0.0f);
    v.render(out.data(), frames);
    return out;
}

std::shared_ptr<const SampleData> ramp(int frames, float scale = 1.0f)
{
    std::vector<float> r(static_cast<std::size_t>(frames));
    for (int i = 0; i < frames; ++i) {
        r[static_cast<std::size_t>(i)] = scale * static_cast<float>(i) / static_cast<float>(frames);
    }
    return makeSample(r, 1, 48000, "ramp");
}

} // namespace

TEST_CASE("sample settings round-trip: reverse 24, normalise 25, slices 26; defaults change nothing")
{
    Instrument inst = makeSampleInstrument(0, "S");
    SampleParams p = readSampleParams(inst);
    CHECK_FALSE(p.reverse);
    CHECK_FALSE(p.normalise);
    CHECK(p.slices == 0);
    p.reverse = true;
    p.normalise = true;
    p.slices = 8;
    writeSampleParams(inst, p);
    CHECK(inst.params[sample_param::kReverse] == 1);
    CHECK(inst.params[sample_param::kNormalise] == 1);
    CHECK(inst.params[sample_param::kSlices] == 8);
    CHECK(readSampleParams(inst) == p);
    inst.params[sample_param::kSlices] = 0xFF;
    CHECK(readSampleParams(inst).slices == sample_param::kMaxSlices);
}

TEST_CASE("reverse plays the region backwards, frame for frame")
{
    const auto s = ramp(1000);
    SampleParams p;
    p.reverse = true;
    p.start = 0x4000; // frames 250 .. 749
    p.end = 0xC000;
    const auto out = renderSample(s.get(), p, 48, 500);
    for (int i = 0; i < 500; ++i) {
        REQUIRE(out[static_cast<std::size_t>(2 * i)] == s->at(static_cast<std::uint32_t>(749 - i), 0));
    }
}

TEST_CASE("slices: the root plays slice 0, each semitone up the next, at the root's pitch")
{
    const auto s = ramp(800);
    SampleParams p;
    p.slices = 4; // 200 frames each
    for (int k = 0; k < 6; ++k) {
        CAPTURE(k);
        const auto out = renderSample(s.get(), p, 48 + k, 260);
        const int slice = k % 4;
        for (int i = 0; i < 200; ++i) {
            REQUIRE(out[static_cast<std::size_t>(2 * i)] == s->at(static_cast<std::uint32_t>(slice * 200 + i), 0));
        }
        CHECK(out[2 * 210] == 0.0f); // the slice ended
    }
    // Below the root wraps backwards: B-3 plays the last slice.
    CHECK(renderSample(s.get(), p, 47, 1)[0] == s->at(600, 0));
}

TEST_CASE("slices with moved starts: each plays from its own start to the next (decision 0056)")
{
    const auto s = ramp(800);
    SampleParams p;
    p.slices = 4; // even: 0, 200, 400, 600
    // Slice 1 starts at 0x2000 (frame 100), slice 3 at 0xD000 (frame 650); slice 2 stays even (400).
    Song song;
    apply(song, setSliceStart(song, 0, 1, 0x2000));
    apply(song, setSliceStart(song, 0, 3, 0xD000));
    const SliceStarts& starts = song.slices[0];
    const int expectFrom[4] = {0, 100, 400, 650};
    const int expectTo[4] = {100, 400, 650, 800};
    for (int k = 0; k < 4; ++k) {
        CAPTURE(k);
        CHECK(sliceStartFrame(0, 800, 4, k, &starts, 800) == static_cast<std::uint32_t>(expectFrom[k]));
        const auto out = renderSample(s.get(), p, 48 + k, 400, &starts);
        const int length = expectTo[k] - expectFrom[k];
        for (int i = 0; i < length; ++i) {
            REQUIRE(out[static_cast<std::size_t>(2 * i)] == s->at(static_cast<std::uint32_t>(expectFrom[k] + i), 0));
        }
        CHECK(out[static_cast<std::size_t>(2 * (length + 10))] == 0.0f); // and stops at the next start
    }
    // None set (or no table) is exactly the even slices of before.
    const SliceStarts none{};
    for (int k = 0; k <= 4; ++k) {
        CHECK(sliceStartFrame(0, 800, 4, k, &none, 800) == static_cast<std::uint32_t>(200 * k));
        CHECK(sliceStartFrame(0, 800, 4, k, nullptr, 800) == static_cast<std::uint32_t>(200 * k));
    }
    // A start that would go back before the one before it (say, after SLICES changed) is held there.
    Song back;
    apply(back, setSliceStart(back, 0, 2, 0x1000)); // frame 50, before slice 1's even 200
    CHECK(sliceStartFrame(0, 800, 4, 2, &back.slices[0], 800) == 200);
}

TEST_CASE("slice starts: one edit op each, an instrument's for undo, saved in their own optional chunk")
{
    Song song;
    const EditOp op = setSliceStart(song, 7, 5, 0xBEEF);
    REQUIRE(op.length == 2);
    CHECK(classify(op.offset).pool == Pool::Instruments);
    CHECK(classify(op.offset).index == 7);
    apply(song, op);
    CHECK(song.slices[7].at(5) == 0xBEEF);
    CHECK(setSliceStart(song, 7, 0, 1).length == 0);           // slice 0 starts at START
    CHECK(setSliceStart(song, 7, kSliceCount, 1).length == 0); // out of range
    apply(song, invert(op));
    CHECK(song.slices[7].at(5) == 0);

    apply(song, op);
    const auto file = io::encodeProject(song);
    const auto back = io::decodeProject(file);
    REQUIRE(back.song);
    CHECK(back.song->slices[7].at(5) == 0xBEEF);
    CHECK(back.warnings.empty());
}

TEST_CASE("normalise scales the sample's peak to full scale; off is exact")
{
    const auto s = ramp(1000, 0.25f);
    SampleParams p;
    const auto plain = renderSample(s.get(), p, 48, 1000);
    p.normalise = true;
    const auto loud = renderSample(s.get(), p, 48, 1000);
    CHECK(s->peak == doctest::Approx(0.25f * 999.0f / 1000.0f));
    for (int i = 0; i < 1000; ++i) {
        REQUIRE(plain[static_cast<std::size_t>(2 * i)] == s->at(static_cast<std::uint32_t>(i), 0));
        REQUIRE(loud[static_cast<std::size_t>(2 * i)] == doctest::Approx(s->at(static_cast<std::uint32_t>(i), 0) / s->peak));
    }
}

TEST_CASE("replacing a sample in its slot stops voices still playing the old one")
{
    auto engine = std::make_unique<Engine>(48000);
    Document doc{engine.get()};
    SampleLibrary library{engine.get()};
    std::vector<float> buf(512 * 2);
    REQUIRE(library.assign(0, ramp(48000)));
    for (const EditOp& op : setInstrument(doc.song(), 0, makeSampleInstrument(0, "R"))) {
        REQUIRE(doc.edit(op));
    }
    while (doc.pending() > 0) {
        doc.flush();
        engine->process(buf.data(), 0);
    }
    engine->post({Command::Type::PreviewNote, 48.0f, 0, 0});
    engine->process(buf.data(), 512);
    CHECK(buf[2 * 511] != 0.0f);
    REQUIRE(library.assign(0, ramp(10)));
    engine->process(buf.data(), 512); // the swap stops the voice: nothing reads the old sample
    library.collect();
    CHECK(library.inFlight() == 0);
    engine->process(buf.data(), 512);
    CHECK(buf[2 * 511] == 0.0f);
}

// --- Screens ------------------------------------------------------------------------

namespace {

struct ScreenRig {
    Document doc;
    SampleLibrary library;
    struct T : ui::Transport {
        int previews = 0;
        int lastNote = -1;
        void playSong(int) override {}
        void playPhrase(int, int) override {}
        void stop() override {}
        void previewNote(int, int, int note) override
        {
            ++previews;
            lastNote = note;
        }
    } transport;
    ui::Telemetry telemetry;
    ui::ScreenContext ctx{doc, transport, telemetry, &library};
    ui::AppShell shell;
    ui::Framebuffer fb;
    ScreenRig()
    {
        const auto kit = makeStarterKit();
        for (std::size_t i = 0; i < kit.size(); ++i) {
            library.assign(static_cast<int>(i), kit[i]);
        }
        for (const EditOp& op : starterProjectEdits(doc.song())) {
            REQUIRE(doc.edit(op));
        }
    }
    void act(ui::ActionType t, ui::Direction d = ui::Direction::Up, int times = 1)
    {
        for (int i = 0; i < times; ++i) {
            ui::ActionList l;
            l.push({t, d});
            shell.update(l, 0, ctx);
            shell.draw(fb, ctx);
        }
    }
};

} // namespace

TEST_CASE("wave screen: the WAVE instrument's own page; nothing below other types (decision 0055)")
{
    using ui::ActionType;
    using ui::Direction;
    using W = ui::WaveScreen;
    ScreenRig r;
    // Instrument 05: a WAVE playing the basic SINE. Instrument 06: NONE.
    for (const EditOp& op : setInstrument(r.doc.song(), 5, makeChipInstrument(InstrumentType::Wave, "SINEY"))) {
        REQUIRE(r.doc.edit(op));
    }
    auto shape = [&] { return readChipParams(r.doc.song().instruments[5]).shape; };
    REQUIRE(shape() == 0); // SINE
    r.shell.setScreen(ui::AppShell::Instrument);
    r.act(ActionType::NextItem, Direction::Up, 6); // 06: NONE
    r.act(ActionType::NavScreen, Direction::Down);
    CHECK(r.shell.screen() == ui::AppShell::Instrument); // nothing below a NONE
    r.act(ActionType::PrevItem); // 05
    r.act(ActionType::NavScreen, Direction::Down);
    REQUIRE(r.shell.screen() == ui::AppShell::WaveEdit);
    W& w = r.shell.waveScreen();
    CHECK(w.instrument() == 5);
    CHECK(w.field() == W::Graph);

    // The first edit of a basic shape copies it into a free drawn wave (0) and switches the
    // instrument to it, in one undo step.
    const std::size_t steps = r.doc.undoSteps();
    r.act(ActionType::Move, Direction::Up); // TOOL: SINE
    REQUIRE(w.field() == W::Tool);
    r.act(ActionType::Confirm);
    const auto& wave = r.doc.song().waves[0];
    CHECK(shape() == kWaveDrawnFirst + 0);
    CHECK(wave.frames[0][16] == 127); // a quarter cycle in: the top
    CHECK(wave.frames[0][48] == -127);
    CHECK(r.doc.undoSteps() == steps + 1);
    r.act(ActionType::Undo);
    CHECK(shape() == 0); // back on the basic SINE ...
    CHECK(wave.frames[0][16] == 0); // ... and drawn wave 0 blank again
    r.act(ActionType::Redo);
    CHECK(shape() == kWaveDrawnFirst + 0);

    // Four frames; the last one inverted; tween fills the middle.
    r.act(ActionType::Move, Direction::Up);
    r.act(ActionType::Move, Direction::Right, 2);
    REQUIRE(w.field() == W::Frames);
    r.act(ActionType::ValueChange, Direction::Right, 3);
    CHECK(wave.framesInUse() == 4);
    r.act(ActionType::NextItem, Direction::Up, 3);
    CHECK(w.frame() == 3);
    r.act(ActionType::Move, Direction::Down); // TWEEN
    r.act(ActionType::Move, Direction::Left); // TOOL
    r.act(ActionType::ValueChange, Direction::Right, 15); // clamps at the last tool: COPY PREV
    CHECK(w.tool() == W::kToolCount - 1);
    r.act(ActionType::ValueChange, Direction::Left, 14); // SINE
    r.act(ActionType::Confirm);
    r.act(ActionType::ValueChange, Direction::Right, 10); // INVERT
    REQUIRE(W::kToolNames[static_cast<std::size_t>(w.tool())] == "INVERT");
    r.act(ActionType::Confirm);
    CHECK(wave.frames[3][16] == -127);
    r.act(ActionType::Move, Direction::Right); // TWEEN
    r.act(ActionType::Confirm);
    CHECK(wave.frames[1][16] == 42); // 127 x 2/3 - 127 x 1/3
    CHECK(wave.frames[2][16] == -42);

    // A point: A+Up +16, B+A zero; one undo step per action.
    r.act(ActionType::Move, Direction::Down);
    REQUIRE(w.field() == W::Graph);
    r.act(ActionType::PageJump, Direction::Right, 2);
    CHECK(w.point() == 16);
    r.act(ActionType::ValueChange, Direction::Down);
    CHECK(wave.frames[3][16] == -127); // clamped
    r.act(ActionType::Cut);
    CHECK(wave.frames[3][16] == 0);
    r.act(ActionType::Undo);
    CHECK(wave.frames[3][16] == -127);

    // WAVE is what the instrument plays: one list, basic shapes then DRAWN 0-F.
    r.act(ActionType::PageJump, Direction::Up); // B+Up: to the WAVE row
    REQUIRE(w.field() == W::Wave);
    r.act(ActionType::ValueChange, Direction::Right);
    CHECK(shape() == kWaveDrawnFirst + 1); // DRAWN 1
    r.act(ActionType::ValueChange, Direction::Left, 3);
    CHECK(shape() == 6); // ORGAN, a basic shape

    // START plays this instrument, so what is heard is what is shown.
    r.act(ActionType::PlayStop);
    CHECK(r.transport.previews == 1);
    r.act(ActionType::NavScreen, Direction::Up);
    CHECK(r.shell.screen() == ui::AppShell::Instrument);
}

TEST_CASE("wave screen: a drawn wave in use, or with a drawing, is never taken for a copy")
{
    using ui::ActionType;
    using ui::Direction;
    ScreenRig r;
    // Drawn wave 0 has a drawing no instrument plays; wave 1 is played by instrument 07.
    REQUIRE(r.doc.edit(setWavePoint(r.doc.song(), 0, 0, 5, 40)));
    Instrument other = makeChipInstrument(InstrumentType::Wave, "OTHER");
    other.params[static_cast<std::size_t>(chipParamOffset(InstrumentType::Wave, 1))] = static_cast<std::uint8_t>(kWaveDrawnFirst + 1);
    for (const EditOp& op : setInstrument(r.doc.song(), 7, other)) {
        REQUIRE(r.doc.edit(op));
    }
    for (const EditOp& op : setInstrument(r.doc.song(), 5, makeChipInstrument(InstrumentType::Wave, "BASIC"))) {
        REQUIRE(r.doc.edit(op));
    }
    r.shell.setScreen(ui::AppShell::Instrument);
    r.act(ActionType::NextItem, Direction::Up, 5);
    r.act(ActionType::NavScreen, Direction::Down);
    REQUIRE(r.shell.screen() == ui::AppShell::WaveEdit);
    r.act(ActionType::ValueChange, Direction::Up); // a point of the basic SINE: copies it first
    CHECK(readChipParams(r.doc.song().instruments[5]).shape == kWaveDrawnFirst + 2); // the first free one
    CHECK(r.doc.song().waves[0].frames[0][5] == 40); // the drawing kept

    // With every drawn wave taken, an edit of a basic shape says so and changes nothing.
    for (int wv = 3; wv < kWaveCount; ++wv) {
        REQUIRE(r.doc.edit(setWavePoint(r.doc.song(), wv, 0, 0, 1)));
    }
    REQUIRE(r.doc.edit(setInstrumentParam(r.doc.song(), 5, chipParamOffset(InstrumentType::Wave, 1), 1))); // TRIANGLE
    const auto before = r.doc.song().waves;
    r.act(ActionType::ValueChange, Direction::Up);
    CHECK(r.shell.waveScreen().message() == "NO FREE DRAWN WAVE: CLEAR ONE");
    CHECK(readChipParams(r.doc.song().instruments[5]).shape == 1);
    CHECK(r.doc.song().waves == before);
}

TEST_CASE("wave screen opens on the drawn wave the instrument plays")
{
    ScreenRig r;
    Instrument inst = makeChipInstrument(InstrumentType::Wave, "W");
    inst.params[instrument_param::kWave + 1] = static_cast<std::uint8_t>(kWaveDrawnFirst + 0xA);
    for (const EditOp& op : setInstrument(r.doc.song(), 6, inst)) {
        REQUIRE(r.doc.edit(op));
    }
    r.shell.setScreen(ui::AppShell::Instrument);
    r.act(ui::ActionType::NextItem, ui::Direction::Up, 6);
    r.act(ui::ActionType::NavScreen, ui::Direction::Down);
    REQUIRE(r.shell.screen() == ui::AppShell::WaveEdit);
    r.act(ui::ActionType::ValueChange, ui::Direction::Up); // point 0 +16: on drawn wave A
    CHECK(r.doc.song().waves[0xA].frames[0][0] == 16);
}

TEST_CASE("sample screen: below a sample instrument; points step by the zoom; toggles, slices and resets")
{
    using ui::ActionType;
    using ui::Direction;
    using S = ui::SampleScreen;
    ScreenRig r;
    r.shell.setScreen(ui::AppShell::Instrument); // instrument 00: KICK
    r.act(ActionType::NavScreen, Direction::Down);
    REQUIRE(r.shell.screen() == ui::AppShell::SampleEdit);
    S& s = r.shell.sampleScreen();
    const auto params = [&] { return readSampleParams(r.doc.song().instruments[0]); };

    CHECK(S::pointStep(0) == 0x10000 / 232);
    CHECK(S::pointStep(S::kMaxZoom) == 1);
    r.act(ActionType::ValueChange, Direction::Right); // START one pixel at 1X
    CHECK(params().start == S::pointStep(0));

    r.act(ActionType::Move, Direction::Right); // REVERSE
    r.act(ActionType::Move, Direction::Down, 3); // ZOOM
    REQUIRE(s.field() == S::Zoom);
    r.act(ActionType::ValueChange, Direction::Up); // +4 levels: 16X
    CHECK(s.zoom() == 4);
    r.act(ActionType::Move, Direction::Left); // LOOP ST
    r.act(ActionType::PageJump, Direction::Up); // START
    REQUIRE(s.field() == S::Start);
    r.act(ActionType::ValueChange, Direction::Right);
    CHECK(params().start == S::pointStep(0) + S::pointStep(4));
    r.act(ActionType::Cut);
    CHECK(params().start == 0);

    r.act(ActionType::Move, Direction::Right); // REVERSE
    r.act(ActionType::ValueChange, Direction::Right);
    CHECK(params().reverse);
    r.act(ActionType::Move, Direction::Down); // NORMALISE
    r.act(ActionType::ValueChange, Direction::Left);
    CHECK(params().normalise);
    r.act(ActionType::Move, Direction::Down); // SLICES: 0 -> 2 -> 3, back over 1 to 0
    r.act(ActionType::ValueChange, Direction::Right);
    CHECK(params().slices == 2);
    r.act(ActionType::ValueChange, Direction::Up);
    CHECK(params().slices == 18);
    r.act(ActionType::ValueChange, Direction::Up, 4);
    CHECK(params().slices == sample_param::kMaxSlices);
    r.act(ActionType::Cut);
    CHECK(params().slices == 0);
    r.act(ActionType::ValueChange, Direction::Right);
    r.act(ActionType::ValueChange, Direction::Left);
    CHECK(params().slices == 0);

    r.act(ActionType::PlayStop);
    CHECK(r.transport.lastNote == params().rootNote);
    r.act(ActionType::NextItem); // instrument 01 is a sample too; the Instrument screen follows on the way back
    r.act(ActionType::NavScreen, Direction::Up);
    CHECK(r.shell.screen() == ui::AppShell::Instrument);
    CHECK(r.shell.instrumentScreen().instrument() == 1);
}

TEST_CASE("sample screen: SLICE and SL ST move one slice's start, never past its neighbours (decision 0056)")
{
    using ui::ActionType;
    using ui::Direction;
    using S = ui::SampleScreen;
    ScreenRig r;
    r.shell.setScreen(ui::AppShell::Instrument); // instrument 00: KICK
    r.act(ActionType::NavScreen, Direction::Down);
    REQUIRE(r.shell.screen() == ui::AppShell::SampleEdit);
    S& s = r.shell.sampleScreen();
    const auto start1 = [&] { return r.doc.song().slices[0].at(1); };

    // With SLICES off there is no SLICE row: Down stops at LOOP ST.
    r.act(ActionType::Move, Direction::Down, 5);
    CHECK(s.field() == S::LoopStart);

    // SLICES 4, then down the left column to SLICE and SL ST.
    r.act(ActionType::Move, Direction::Right); // the right column, row of LOOP ST: ZOOM
    r.act(ActionType::Move, Direction::Up);    // SLICES
    REQUIRE(s.field() == S::Slices);
    r.act(ActionType::ValueChange, Direction::Right, 3); // OFF -> 2 -> 3 -> 4
    REQUIRE(readSampleParams(r.doc.song().instruments[0]).slices == 4);
    r.act(ActionType::Move, Direction::Left);    // SLICES' row on the left: LOOP
    r.act(ActionType::Move, Direction::Down, 2); // LOOP ST, then SLICE
    REQUIRE(s.field() == S::Slice);
    CHECK(s.slice() == 1);
    r.act(ActionType::Move, Direction::Down);
    REQUIRE(s.field() == S::SliceStart);

    // From where equal slices put it (0x3FFF of 0xFFFF), one pixel at 1x.
    const int step = S::pointStep(0);
    r.act(ActionType::ValueChange, Direction::Right);
    CHECK(start1() == 0x3FFF + step);
    // Never past slice 2's start (even: 0x7FFF), however far it is pushed.
    r.act(ActionType::ValueChange, Direction::Up, 20);
    CHECK(start1() == 0x7FFF);
    // Nor before START; 0000 means "even", so the very beginning is stored as 0001.
    r.act(ActionType::ValueChange, Direction::Down, 40);
    CHECK(start1() == 1);
    // B+A: back to even.
    r.act(ActionType::Cut);
    CHECK(start1() == 0);

    // SLICE chooses which: 1 to SLICES - 1.
    r.act(ActionType::Move, Direction::Up);
    r.act(ActionType::ValueChange, Direction::Right, 5);
    CHECK(s.slice() == 3);
    r.act(ActionType::Move, Direction::Down);
    r.act(ActionType::ValueChange, Direction::Left);
    CHECK(r.doc.song().slices[0].at(3) == 0xBFFE - step + 1); // even 0xBFFE (3/4 of FFFF), one pixel earlier
    r.act(ActionType::Undo);
    CHECK(r.doc.song().slices[0].at(3) == 0);

    // B+Down jumps to the bottom of the left column: SL ST while sliced (it used to jump up
    // to LOOP ST); B+Up back to START.
    r.act(ActionType::PageJump, Direction::Up);
    REQUIRE(s.field() == S::Start);
    r.act(ActionType::PageJump, Direction::Down);
    CHECK(s.field() == S::SliceStart);
    r.act(ActionType::PageJump, Direction::Down);
    CHECK(s.field() == S::SliceStart);

    // START on SLICE or SL ST auditions the slice being edited (3): the root note plus 3.
    const int root = readSampleParams(r.doc.song().instruments[0]).rootNote;
    r.act(ActionType::PlayStop);
    CHECK(r.transport.lastNote == root + 3);
    r.act(ActionType::PageJump, Direction::Up); // START: the root note, slice 0
    r.act(ActionType::PlayStop);
    CHECK(r.transport.lastNote == root);
    r.act(ActionType::PageJump, Direction::Down);
    REQUIRE(s.field() == S::SliceStart);

    // Turning SLICES off (as an undo can) takes the rows away and the cursor with them. Drawn
    // before the next press, the lit label is the one the cursor shows (SLICES), as after it.
    REQUIRE(r.doc.edit(setInstrumentParam(r.doc.song(), 0, sample_param::kSlices, 0)));
    // The centre panel only: the side panel's LAST shows the press.
    const auto centre = [&] {
        std::vector<std::uint8_t> px;
        for (int y = ui::layout::kCentre.y; y < ui::layout::kCentre.bottom(); ++y) {
            const auto row = r.fb.pixels().begin() + y * ui::layout::kScreenW;
            px.insert(px.end(), row + ui::layout::kCentre.x, row + ui::layout::kCentre.x + ui::layout::kCentre.w);
        }
        return px;
    };
    r.shell.draw(r.fb, r.ctx);
    const std::vector<std::uint8_t> stale = centre();
    r.act(ActionType::Move, Direction::Right); // nothing to the right of SLICES: only settles the cursor
    REQUIRE(s.field() == S::Slices);
    CHECK((stale == centre())); // in brackets: two screens of pixels, not printed when it passes
    CHECK(s.field() != S::Slice);
    CHECK(s.field() != S::SliceStart);
    // And B+Down in the left column stops at LOOP ST again (the cursor went to SLICES, on the right).
    r.act(ActionType::Move, Direction::Left);
    r.act(ActionType::PageJump, Direction::Up);
    r.act(ActionType::PageJump, Direction::Down);
    CHECK(s.field() == S::LoopStart);
}
