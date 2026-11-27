#include <doctest.h>

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/realtime.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/engine/synth/ceph_params.hpp"
#include "tracker/engine/synth/ceph_voice.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/engine/synth/chip_voice.hpp"
#include "tracker/engine/synth/midi_params.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/screens/instrument_screen.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

namespace {

using namespace tracker::engine;
using namespace tracker::engine::model;
using namespace tracker::ui;

float peakOf(const std::vector<float>& stereo)
{
    float p = 0.0f;
    for (float v : stereo) {
        CHECK(std::isfinite(v));
        p = std::max(p, std::fabs(v));
    }
    return p;
}

} // namespace

TEST_CASE("ceph: params round-trip and do not collide with any v1 instrument region")
{
    Instrument inst;
    CHECK(cephRegionEmpty(inst));

    // Populate every v1 type's region first.
    SampleParams sp;
    sp.sampleSlot = 7;
    sp.volume = 0xAA;
    sp.reverse = true;
    writeSampleParams(inst, sp);
    inst.type = InstrumentType::Pulse;
    ChipParams cp;
    cp.volume = 0xB0;
    cp.shape = 0x40;
    writeChipParams(inst, cp);
    writeMidiParams(inst, MidiParams{3, 99, 12, 5, 74, 7});
    CHECK(cephRegionEmpty(inst));

    CephParams c;
    c.volume = 0xD4;
    c.model = CephModel::Formant;
    c.timbre = 0x92;
    c.color = 0x55;
    c.mod = -40;
    c.modDecay = 0x70;
    c.fineTune = 19;
    c.crush = 4;
    writeCephParams(inst, c);
    CHECK_FALSE(cephRegionEmpty(inst));
    CHECK(readCephParams(inst) == c);

    // Every v1 region is untouched.
    CHECK(readSampleParams(inst).sampleSlot == 7);
    CHECK(readSampleParams(inst).reverse);
    CHECK(readChipParams(inst).shape == 0x40);
    CHECK(readMidiParams(inst).channel == 3);
    CHECK(readMidiParams(inst).volumeCc == 7);
}

TEST_CASE("ceph: all 7 models render finite, deterministic, real-time safe audio")
{
    for (int m = 0; m < kCephModelCount; ++m) {
        if (!cephModelPlays(m)) {
            continue; // 03, the old SUPER: the SHARK instrument now (decision 0073)
        }
        CephParams p;
        p.model = static_cast<CephModel>(m);
        p.timbre = 0x88;
        p.color = 0x60;
        p.mod = 48;
        p.modDecay = 0x30;

        std::vector<float> a(4096 * 2, 0.0f);
        std::vector<float> b(4096 * 2, 0.0f);
        {
            CephVoice v;
            const auto allocBefore = rt::allocationsInRealtime();
            rt::ScopedRealtime guard;
            v.start(p, EnvelopeParams{}, 48, 1.0f, 48000);
            v.render(a.data(), 4096);
            v.release();
            v.render(a.data(), 256);
            CHECK(rt::allocationsInRealtime() == allocBefore);
        }
        {
            CephVoice v;
            v.start(p, EnvelopeParams{}, 48, 1.0f, 48000);
            v.render(b.data(), 4096);
            v.release();
            v.render(b.data(), 256);
        }
        CHECK(a == b); // bit-identical determinism
        const float peak = peakOf(a);
        CHECK(peak > 0.02f);
        CHECK(peak < 2.0f);

        // Also check 96 kHz stability (especially Formant SVF and Pluck delay line).
        std::vector<float> hi(1024 * 2, 0.0f);
        CephVoice v96;
        v96.start(p, EnvelopeParams{}, 60, 1.0f, 96000);
        v96.render(hi.data(), 1024);
        CHECK(peakOf(hi) > 0.01f);
    }
}

TEST_CASE("ceph: engine plays CEPH notes and releases cleanly")
{
    auto engine = std::make_unique<Engine>(48000);
    Document doc(engine.get());

    Instrument inst;
    inst.type = InstrumentType::Ceph;
    CephParams p;
    p.model = CephModel::Fm2;
    p.timbre = 0xA0;
    p.color = 0x40;
    writeCephParams(inst, p);
    REQUIRE(doc.edit(setInstrument(doc.song(), 0, inst)));
    while (doc.pending() > 0) {
        doc.flush();
        engine->process(nullptr, 0);
    }

    engine->post({Command::Type::PreviewNote, 0.0f, 0, 0, 48});
    std::vector<float> out(512 * 2, 0.0f);
    engine->process(out.data(), 512);
    CHECK(peakOf(out) > 0.05f);

    engine->post({Command::Type::Stop, 0.0f});
    std::fill(out.begin(), out.end(), 0.0f);
    engine->process(out.data(), 512);
    // After 5 ms release (240 frames), tail finishes cleanly.
    std::fill(out.begin(), out.end(), 0.0f);
    engine->process(out.data(), 512);
    CHECK(peakOf(out) == 0.0f);
}

TEST_CASE("ceph: InstrumentScreen edits CEPH fields and draws cleanly")
{
    struct DummyTransport : Transport {
        void playSong(int) override {}
        void playPhrase(int, int) override {}
        void stop() override {}
    };
    Document doc;
    DummyTransport transport;
    Telemetry telemetry;
    ScreenContext ctx{doc, transport, telemetry};

    InstrumentScreen screen;
    screen.open(5, 0); // unused instrument 05 (NONE)
    // Cycle NONE -> SAMPLE -> WAVE -> CEPH (3 steps).
    for (int i = 0; i < 3; ++i) {
        screen.handle({ActionType::ValueChange, Direction::Right}, ctx);
    }
    REQUIRE(doc.song().instruments[5].type == InstrumentType::Ceph);
    CHECK(readCephParams(doc.song().instruments[5]).volume == 0xC0);

    // Move through NAME, VOLUME, MODEL and change MODEL to FOLD.
    screen.handle({ActionType::Move, Direction::Down}, ctx); // NAME
    screen.handle({ActionType::Move, Direction::Down}, ctx); // VOLUME
    screen.handle({ActionType::Move, Direction::Down}, ctx); // MODEL
    CHECK(screen.field() == InstrumentScreen::CephModel);
    screen.handle({ActionType::ValueChange, Direction::Right}, ctx);
    CHECK(readCephParams(doc.song().instruments[5]).model == CephModel::Fold);

    // Draw every CEPH field to ensure no crash or invalid cursor.
    Framebuffer fb;
    for (int f : InstrumentScreen::fieldsFor(InstrumentType::Ceph)) {
        (void)f;
        screen.draw(fb, ctx);
        screen.handle({ActionType::Move, Direction::Down}, ctx);
    }
}

// --- Pitch and aliasing (review, 2026-11-25) -----------------------------------------------

namespace {

std::vector<float> renderLeft(const CephParams& p, int note, int frames, int rate = 48000)
{
    CephVoice v;
    v.start(p, EnvelopeParams{}, static_cast<std::uint8_t>(note), 1.0f, rate);
    std::vector<float> s(static_cast<std::size_t>(frames) * 2, 0.0f);
    v.render(s.data(), frames);
    std::vector<float> l(static_cast<std::size_t>(frames));
    for (int i = 0; i < frames; ++i) {
        l[static_cast<std::size_t>(i)] = s[static_cast<std::size_t>(2 * i)];
    }
    return l;
}

double noteHzOf(int note) { return 440.0 * std::pow(2.0, (note - 57) / 12.0); }

// The pitch, by the strongest autocorrelation within +-30 % of the expected period.
double measuredHz(const std::vector<float>& x, int from, double expectHz, int rate)
{
    const double period = rate / expectHz;
    double best = -1e30;
    double bestLag = period;
    for (double lag = period * 0.7; lag <= period * 1.3; lag += 0.005) {
        const int whole = static_cast<int>(lag);
        const double f = lag - whole;
        double c = 0.0;
        for (int i = from; i < from + 4000; ++i) {
            const auto at = static_cast<std::size_t>(i);
            c += x[at] * (x[at + static_cast<std::size_t>(whole)] * (1.0 - f) + x[at + static_cast<std::size_t>(whole) + 1] * f);
        }
        if (c > best) {
            best = c;
            bestLag = lag;
        }
    }
    return rate / bestLag;
}

// Energy below 20 kHz that is not near a harmonic of f0, relative to all of it below 20 kHz,
// in dB: for a model whose sound is harmonic, this is its aliasing.
double inharmonicDb(const std::vector<float>& x, int from, double f0, int rate)
{
    constexpr int n = 4096;
    constexpr double kTwoPiD = 6.283185307179586;
    double all = 0.0;
    double off = 0.0;
    for (int k = 1; k < n / 2; ++k) {
        const double hz = static_cast<double>(k) * rate / n;
        if (hz > 20000.0) {
            break;
        }
        double re = 0.0;
        double im = 0.0;
        for (int i = 0; i < n; ++i) {
            const double w = 0.5 - 0.5 * std::cos(kTwoPiD * i / n);
            const double v = x[static_cast<std::size_t>(from + i)] * w;
            re += v * std::cos(kTwoPiD * k * i / n);
            im -= v * std::sin(kTwoPiD * k * i / n);
        }
        const double e = re * re + im * im;
        all += e;
        const double h = hz / f0;
        if (std::fabs(h - std::round(h)) * f0 > 4.0 * rate / n) {
            off += e;
        }
    }
    return 10.0 * std::log10(off / all + 1e-30);
}

} // namespace

TEST_CASE("ceph: PLUCK plays in tune where the string rings")
{
    // Before the fix the damping filter's delay made it flat: C-5 at TIMBRE 80 by 24 cents,
    // C-6 by 42, darker settings more. A very dark TIMBRE on C-6 and up dies within a few
    // periods (a thud with no pitch to measure), so it is left out.
    for (int note : {36, 48, 60, 72}) {
        for (int timbre : {0x40, 0x80, 0xFF}) {
            CephParams p;
            p.model = CephModel::Pluck;
            p.timbre = static_cast<std::uint8_t>(timbre);
            const auto x = renderLeft(p, note, 12000);
            const double cents = 1200.0 * std::log2(measuredHz(x, 500, noteHzOf(note), 48000) / noteHzOf(note));
            INFO("note ", note, " timbre ", timbre, ": ", cents, " cents");
            CHECK(std::fabs(cents) < 8.0);
        }
    }
}

TEST_CASE("ceph: FOLD, FM2 and SYNC stay band-limited on high notes")
{
    // Measured on C-7 (note 84) with TIMBRE high: before the fix FOLD aliased at -29 dB, FM2
    // at -2 dB and SYNC (TIMBRE 80) at -17 dB; rendered at 384 kHz all three sit near -46 dB,
    // this measure's floor. PULSE on the same note is -37 dB.
    struct Case {
        CephModel model;
        std::uint8_t timbre;
        double limitDb;
    };
    for (const Case c : {Case{CephModel::Fold, 0xFF, -40.0}, Case{CephModel::Fm2, 0xFF, -40.0}, Case{CephModel::Sync, 0x80, -21.0}}) {
        CephParams p;
        p.model = c.model;
        p.timbre = c.timbre;
        p.color = 0x80;
        const auto x = renderLeft(p, 84, 12000);
        const double db = inharmonicDb(x, 6000, noteHzOf(84), 48000);
        INFO(cephModelName(c.model), ": ", db, " dB");
        CHECK(db < c.limitDb);
    }
    // Low notes are left alone: FM2 on C-4 keeps its full index, so it sounds as before.
    CephParams fm;
    fm.model = CephModel::Fm2;
    fm.timbre = 0xFF;
    fm.color = 0x80;
    CHECK(inharmonicDb(renderLeft(fm, 48, 12000), 6000, noteHzOf(48), 48000) < -40.0);
}

TEST_CASE("ceph: every pitched model plays the note, FINE and pitch commands move it")
{
    // RING multiplies two oscillators, so it has no one pitch; CHORD is checked with OCT
    // (its lowest note an octave below the played one), the others at the played note.
    struct Case {
        CephModel model;
        std::uint8_t timbre;
        int octaveShift;
    };
    const Case cases[] = {
        {CephModel::Fold, 0x80, 0},  {CephModel::Sync, 0x80, 0},
        {CephModel::Fm2, 0x80, 0},   {CephModel::Formant, 0x80, 0}, {CephModel::Pluck, 0xC0, 0},
        {CephModel::Chord, 0xFF, -1}, // 0xFF: OCT, the last voicing
    };
    for (const Case& c : cases) {
        for (int note : {48, 60, 72}) {
            CephParams p;
            p.model = c.model;
            p.timbre = c.timbre;
            p.color = 0x40;
            const double expect = noteHzOf(note + 12 * c.octaveShift);
            const auto x = renderLeft(p, note, 12000);
            const double cents = 1200.0 * std::log2(measuredHz(x, 2000, expect, 48000) / expect);
            INFO(cephModelName(c.model), " note ", note, ": ", cents, " cents");
            CHECK(std::fabs(cents) < 8.0);
        }
    }

    // FINE 40 is half a semitone up; a pitch command (+12) is an octave.
    CephParams p;
    p.model = CephModel::Fold;
    p.fineTune = 64;
    const double up = 1200.0 * std::log2(measuredHz(renderLeft(p, 60, 12000), 2000, noteHzOf(60), 48000) / noteHzOf(60));
    CHECK(std::fabs(up - 50.0) < 6.0);
    p.fineTune = 0;
    CephVoice v;
    v.start(p, EnvelopeParams{}, 60, 1.0f, 48000);
    v.setPitch(12.0);
    std::vector<float> s(12000 * 2, 0.0f);
    v.render(s.data(), 12000);
    std::vector<float> l(12000);
    for (int i = 0; i < 12000; ++i) {
        l[static_cast<std::size_t>(i)] = s[static_cast<std::size_t>(2 * i)];
    }
    const double octave = 1200.0 * std::log2(measuredHz(l, 2000, noteHzOf(72), 48000) / noteHzOf(72));
    CHECK(std::fabs(octave) < 6.0);
}

TEST_CASE("ceph: PLUCK rings the same at 48, 96 and 192 kHz, and holds low notes at 192 kHz")
{
    // How fast the string's fundamental dies, in dB per second: a straight line fitted to its
    // level in 20 ms windows, from 20 ms until it is 50 dB down. Before the fix its damping and decay were per
    // sample, so a higher rate rang longer: C-5 at TIMBRE 30 rang 0.22 s at 48 kHz but 0.56 s
    // at 192, C-6 at TIMBRE 80 0.13 s against 0.35.
    auto decayDbPerSecond = [](int rate, int note, int timbre) {
        CephParams p;
        p.model = CephModel::Pluck;
        p.timbre = static_cast<std::uint8_t>(timbre);
        const auto x = renderLeft(p, note, rate * 2, rate);
        // The fundamental's level in each window (a Hann-windowed DFT bin at the note).
        const int window = rate / 50;
        const double f0 = noteHzOf(note);
        std::vector<double> t;
        std::vector<double> db;
        double startDb = 0.0;
        for (int w = 1; (w + 1) * window <= static_cast<int>(x.size()); ++w) {
            double re = 0.0;
            double im = 0.0;
            for (int i = 0; i < window; ++i) {
                const double h = 0.5 - 0.5 * std::cos(6.283185307179586 * i / window);
                const double v = x[static_cast<std::size_t>(w * window + i)] * h;
                re += v * std::cos(6.283185307179586 * f0 * i / rate);
                im -= v * std::sin(6.283185307179586 * f0 * i / rate);
            }
            const double level = 10.0 * std::log10(re * re + im * im + 1e-30);
            if (w == 1) {
                startDb = level;
            }
            if (level < startDb - 50.0) {
                break;
            }
            t.push_back(static_cast<double>(w * window) / rate);
            db.push_back(level);
        }
        const double n = static_cast<double>(t.size());
        double st = 0.0, sd = 0.0, stt = 0.0, std2 = 0.0;
        for (std::size_t i = 0; i < t.size(); ++i) {
            st += t[i];
            sd += db[i];
            stt += t[i] * t[i];
            std2 += t[i] * db[i];
        }
        return (n * std2 - st * sd) / (n * stt - st * st);
    };
    for (const auto [note, timbre] : {std::pair{60, 0x30}, std::pair{72, 0x80}, std::pair{48, 0x80}}) {
        const double at48 = decayDbPerSecond(48000, note, timbre);
        const double at96 = decayDbPerSecond(96000, note, timbre);
        const double at192 = decayDbPerSecond(192000, note, timbre);
        INFO("note ", note, " timbre ", timbre, ": ", at48, " / ", at96, " / ", at192, " dB/s at 48/96/192 kHz");
        CHECK(at48 < -10.0); // it does die away
        CHECK(std::fabs(at96 / at48 - 1.0) < 0.15);
        CHECK(std::fabs(at192 / at48 - 1.0) < 0.15);
    }

    // C-1 (33 Hz) needs a 5870-frame string at 192 kHz; the string held 2048 frames.
    CephParams low;
    low.model = CephModel::Pluck;
    low.timbre = 0xE0;
    const auto x = renderLeft(low, 12, 192000, 192000);
    const double cents = 1200.0 * std::log2(measuredHz(x, 20000, noteHzOf(12), 192000) / noteHzOf(12));
    INFO("C-1 at 192 kHz: ", cents, " cents");
    CHECK(std::fabs(cents) < 10.0);
}

TEST_CASE("ceph: PLUCK slid down right after the pluck sounds at once")
{
    // A slide down lengthens the string at once: it must read the pluck, not the silence
    // behind it (before the fix, C-6 slid an octave down was silent for its first 45 frames).
    CephParams p;
    p.model = CephModel::Pluck;
    p.timbre = 0xC0;
    CephVoice v;
    v.start(p, EnvelopeParams{}, 72, 1.0f, 48000);
    v.setPitch(-12.0);
    std::vector<float> s(400, 0.0f);
    v.render(s.data(), 200);
    int firstSound = -1;
    for (int i = 0; i < 200 && firstSound < 0; ++i) {
        firstSound = std::fabs(s[static_cast<std::size_t>(2 * i)]) > 1e-4f ? i : -1;
    }
    CHECK(firstSound >= 0);
    CHECK(firstSound < 4);
}

namespace {

// Level (dB) of the frequency `hz` in a stretch of `x`.
double levelAt(const std::vector<float>& x, int from, int n, double hz, int rate)
{
    double re = 0.0;
    double im = 0.0;
    for (int i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(6.283185307179586 * i / n);
        const double v = x[static_cast<std::size_t>(from + i)] * w;
        re += v * std::cos(6.283185307179586 * hz * i / rate);
        im -= v * std::sin(6.283185307179586 * hz * i / rate);
    }
    return 10.0 * std::log10(re * re + im * im + 1e-30);
}

} // namespace

TEST_CASE("ceph: the chord the decode line names is the chord that plays")
{
    // At TIMBRE 55 the decode line said MAJ while SUS4 played (two different byte-to-step
    // rules). The chord's second note shows which: a major third (+4) or a fourth (+5).
    for (int timbre : {0x15, 0x2B, 0x40, 0x55, 0x6A, 0x80, 0x95, 0xAA}) {
        const std::string_view name = CephVoice::chordName(static_cast<std::uint8_t>(timbre));
        if (name != "MAJ" && name != "SUS4") {
            continue;
        }
        CephParams p;
        p.model = CephModel::Chord;
        p.timbre = static_cast<std::uint8_t>(timbre);
        p.color = 0x00; // triangles: clean partials
        const auto x = renderLeft(p, 48, 16384);
        const double third = levelAt(x, 4096, 8192, noteHzOf(52), 48000);
        const double fourth = levelAt(x, 4096, 8192, noteHzOf(53), 48000);
        INFO("TIMBRE ", timbre, " decodes ", name, ": third ", third, " dB, fourth ", fourth, " dB");
        CHECK((name == "MAJ") == (third > fourth));
    }
}

TEST_CASE("ceph: FOLD keeps its bass at 192 kHz (its DC blocker follows the rate)")
{
    // The DC blocker's 0.998 cut at 15 Hz at 48 kHz but 61 Hz at 192 kHz, thinning low notes.
    CephParams p;
    p.model = CephModel::Fold;
    p.timbre = 0x00;
    p.color = 0x80;
    const int note = 17; // F-1, 44 Hz
    const auto a = renderLeft(p, note, 48000, 48000);
    const auto b = renderLeft(p, note, 192000, 192000);
    const double at48 = levelAt(a, 24000, 16384, noteHzOf(note), 48000);
    const double at192 = levelAt(b, 96000, 65536, noteHzOf(note), 192000) - 20.0 * std::log10(4.0); // 4x the frames
    INFO("44 Hz: ", at48, " dB at 48 kHz, ", at192, " dB at 192");
    CHECK(std::fabs(at192 - at48) < 0.5);
}

TEST_CASE("ceph: the FM ratio the decode line names is the ratio that plays")
{
    // With a small index FM2 is the carrier plus sidebands at carrier + and - the modulator, so
    // the strongest upper sideband sits at (1 + ratio) x the note. Bytes where the old decode
    // rule named the ratio below (55: 2.0X shown, 3.0X heard; AA: 6.0X shown, 7.0X heard), and
    // one in a step's middle. Whole-number ratios only: with 0.5X and 1.5X a second sideband
    // lands on the neighbour's first, so the check could not tell them apart.
    const double ratios[] = {0.5, 1.0, 1.5, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 12.0, 16.0};
    for (int color : {0x55, 0x80, 0xAA}) {
        const std::string_view name = CephVoice::fmRatioName(static_cast<std::uint8_t>(color));
        double shown = 0.0;
        for (std::size_t i = 0; i < 12; ++i) {
            if (CephVoice::fmRatioName(static_cast<std::uint8_t>(i * 255 / 11)) == name) {
                shown = ratios[i];
            }
        }
        REQUIRE(shown > 0.0);
        CephParams p;
        p.model = CephModel::Fm2;
        p.timbre = 0x50; // a small index: clean sidebands
        p.color = static_cast<std::uint8_t>(color);
        const int note = 36; // C-3, 131 Hz: every sideband well under Nyquist
        const auto x = renderLeft(p, note, 16384);
        const double f0 = noteHzOf(note);
        const double atShown = levelAt(x, 4096, 8192, f0 * (1.0 + shown), 48000);
        for (double other : ratios) {
            if (other != shown && std::fabs(other - shown) <= 1.0) { // the neighbouring steps
                const double atOther = levelAt(x, 4096, 8192, f0 * (1.0 + other), 48000);
                INFO("COLOR ", color, " decodes ", name, ": ", atShown, " dB there, ", atOther, " dB at ", other, "X");
                CHECK(atShown > atOther + 10.0);
            }
        }
    }
}

TEST_CASE("ceph: MOD moves TIMBRE at each note and lets it settle; 00 leaves it still")
{
    // FOLD's TIMBRE is how hard it folds: harmonics above the fundamental. With MOD up the note
    // starts folded harder and settles to TIMBRE; MOD down starts softer; MOD 00 stays the same.
    auto upperShare = [](const std::vector<float>& x, int from, double f0) {
        const double fundamental = std::pow(10.0, levelAt(x, from, 4096, f0, 48000) / 10.0);
        double upper = 0.0;
        for (int h = 2; h <= 12; ++h) {
            upper += std::pow(10.0, levelAt(x, from, 4096, f0 * h, 48000) / 10.0);
        }
        return 10.0 * std::log10(upper / fundamental);
    };
    const int note = 48;
    const double f0 = noteHzOf(note);
    auto earlyAndLate = [&](int mod) {
        CephParams p;
        p.model = CephModel::Fold;
        p.timbre = 0x40;
        p.color = 0x80;
        p.mod = static_cast<std::int8_t>(mod);
        p.modDecay = 0x40; // about 0.25 s
        const auto x = renderLeft(p, note, 48000);
        return std::pair{upperShare(x, 0, f0), upperShare(x, 40000, f0)};
    };
    const auto [still0, still1] = earlyAndLate(0);
    const auto [up0, up1] = earlyAndLate(100);
    const auto [down0, down1] = earlyAndLate(-60);
    INFO("harmonics over fundamental, early / late: MOD 00 ", still0, " / ", still1, ", up ", up0, " / ", up1, ", down ",
         down0, " / ", down1, " dB");
    CHECK(std::fabs(still0 - still1) < 1.0); // no MOD: the same all through
    CHECK(up0 > still0 + 6.0);               // MOD up: harder at the start ...
    CHECK(std::fabs(up1 - still1) < 1.0);    // ... settling to TIMBRE
    CHECK(down0 < still0 - 3.0);             // MOD down: softer at the start
    CHECK(std::fabs(down1 - still1) < 1.0);
}

TEST_CASE("ceph: no steady offset: FOLD from its first period, SYNC and FORMANT all through")
{
    // FOLD's DC blocker started empty, so with COLOR off the middle a note began offset by
    // 0.11 and drained over ~10 ms (a thump); SYNC's cut-short square (0.054) and FORMANT's
    // saturation (0.061, TIMBRE B1 on C-5) kept an offset for as long as they played.
    auto mean = [](const std::vector<float>& x, int from, int n) {
        double sum = 0.0;
        for (int i = from; i < from + n; ++i) {
            sum += x[static_cast<std::size_t>(i)];
        }
        return sum / n;
    };
    for (int color : {0x00, 0xFF}) {
        CephParams p;
        p.model = CephModel::Fold;
        p.color = static_cast<std::uint8_t>(color);
        const auto x = renderLeft(p, 48, 4800);
        const int period = static_cast<int>(std::lround(48000.0 / noteHzOf(48)));
        INFO("FOLD COLOR ", color, ": first period's mean ", mean(x, 0, period));
        CHECK(std::fabs(mean(x, 0, period)) < 0.02);
    }
    CephParams sync;
    sync.model = CephModel::Sync;
    sync.color = 0xFF;
    const double syncOffset = mean(renderLeft(sync, 36, 96000), 48000, 48000);
    CephParams formant;
    formant.model = CephModel::Formant;
    formant.timbre = 0xB1;
    const double formantOffset = mean(renderLeft(formant, 60, 96000), 48000, 48000);
    INFO("SYNC ", syncOffset, ", FORMANT ", formantOffset, " over the second second");
    CHECK(std::fabs(syncOffset) < 0.01);
    CHECK(std::fabs(formantOffset) < 0.01);
}

TEST_CASE("ceph: every model through every setting: finite, bounded, sounding, released, no allocation")
{
    // A lighter version of the full sweep (every value of every setting on 7 notes and three
    // rates, 86 000 cases, run once by hand): 16 values of each setting across its range.
    // CRUSH E is left out of the "sounding" check: any quantiser drops a wave smaller than half
    // its step, and E's step is a quarter of full level (FORMANT far above its vowels is that
    // quiet). CRUSH F keeps only the sign (decision 0053), so it always sounds.
    const auto allocBefore = rt::allocationsInRealtime();
    int cases = 0;
    for (int m = 0; m < kCephModelCount; ++m) {
        for (int setting = 0; setting < 6; ++setting) {
            for (int k = 0; k < 16; ++k) {
                CephParams p;
                p.model = static_cast<CephModel>(m);
                const auto v = static_cast<std::uint8_t>(setting == 5 ? k : k * 17);
                switch (setting) {
                case 0: p.timbre = v; break;
                case 1: p.color = v; break;
                case 2: p.mod = static_cast<std::int8_t>(v); p.modDecay = 0xFF; break;
                case 3: p.modDecay = v; p.mod = 127; break;
                case 4: p.fineTune = static_cast<std::int8_t>(v); break;
                default: p.crush = v; break;
                }
                for (int note : {12, 48, 84, 108}) {
                    // Held for 25 ms, then released; render() adds, so each part has its own buffer.
                    CephVoice voice;
                    std::vector<float> held(1200 * 2, 0.0f);
                    std::vector<float> after(3600 * 2, 0.0f);
                    {
                        rt::ScopedRealtime guard;
                        voice.start(p, EnvelopeParams{}, static_cast<std::uint8_t>(note), 1.0f, 48000);
                        voice.render(held.data(), 1200);
                        voice.release();
                        voice.render(after.data(), 3600);
                    }
                    float peak = 0.0f;
                    bool finite = true;
                    for (const std::vector<float>* part : {&held, &after}) {
                        for (float x : *part) {
                            finite = finite && std::isfinite(x);
                            peak = std::max(peak, std::fabs(x));
                        }
                    }
                    ++cases;
                    INFO(cephModelName(p.model), " setting ", setting, " value ", static_cast<int>(v), " note ", note);
                    CHECK(finite);
                    CHECK(peak < 1.0f);
                    CHECK_FALSE(voice.active()); // 75 ms after release: done
                    if (!(setting == 5 && v == 14)) {
                        float heldPeak = 0.0f;
                        for (float x : held) {
                            heldPeak = std::max(heldPeak, std::fabs(x));
                        }
                        CHECK(heldPeak > 1e-4f); // something sounded
                    }
                }
            }
        }
    }
    CHECK(rt::allocationsInRealtime() == allocBefore);
    CHECK(cases == 8 * 6 * 16 * 4);
}

TEST_CASE("ceph and chips: CRUSH F is two levels, the sign, however quiet the wave (decision 0053)")
{
    // It rounded to -1, 0 and +1: SYNC's default wave never reaches half level, so CRUSH F
    // made it silent, and the chip instruments' CRUSH F did the same to quiet waves.
    CephParams p;
    p.model = CephModel::Sync;
    p.crush = 15;
    const auto x = renderLeft(p, 48, 4800);
    float lo = 0.0f;
    float hi = 0.0f;
    for (float v : x) {
        lo = std::min(lo, v);
        hi = std::max(hi, v);
        CHECK((v == 0.25f || v == -0.25f)); // +-0.5 at the voice's level (0.5)
    }
    CHECK(hi > 0.0f); // both halves of the wave
    CHECK(lo < 0.0f);

    // The chip instruments crush their oscillator, which is full scale, so CRUSH F made three
    // levels there (0 near every zero crossing); now two, like CEPH's.
    ChipParams cp;
    cp.shape = 1; // triangle
    cp.crush = 15;
    ChipVoice chip;
    chip.start(InstrumentType::Wave, cp, EnvelopeParams{}, 48, 1.0f, 48000);
    std::vector<float> s(4800 * 2, 0.0f);
    chip.render(s.data(), 4800);
    for (float v : s) {
        CHECK((v == 0.25f || v == -0.25f)); // +-0.5 at the voice's level (0.5)
    }
}

TEST_CASE("ceph: PLUCK's output is pinned bit for bit (its per-sample maths is cached)")
{
    // A pluck with MOD moving TIMBRE, then slid by pitch, at 48 kHz (the reference rate) and
    // 44.1 kHz (the rate-converted damping). Caching what only changes with TIMBRE or pitch
    // must not change a single bit of what it plays.
    auto fingerprint = [](int rate) {
        CephParams p;
        p.model = CephModel::Pluck;
        p.timbre = 0xA0;
        p.color = 0x60;
        p.mod = -0x30;
        p.modDecay = 0x30;
        CephVoice v;
        v.start(p, EnvelopeParams{}, 52, 1.0f, rate);
        std::vector<float> s(2 * 2048, 0.0f);
        std::uint64_t h = 1469598103934665603ull; // FNV-1a over the float bits
        for (int block = 0; block < 24; ++block) {
            if (block == 8) {
                v.setPitch(-3.5);
            } else if (block == 16) {
                v.setPitch(2.25);
            }
            std::fill(s.begin(), s.end(), 0.0f);
            v.render(s.data(), 2048);
            for (float x : s) {
                std::uint32_t bits = 0;
                std::memcpy(&bits, &x, sizeof(bits));
                for (int b = 0; b < 4; ++b) {
                    h ^= (bits >> (8 * b)) & 0xFFu;
                    h *= 1099511628211ull;
                }
            }
        }
        return h;
    };
    const std::uint64_t at48 = fingerprint(48000);
    const std::uint64_t at44 = fingerprint(44100);
    MESSAGE("pluck fingerprints: 48k " << at48 << ", 44.1k " << at44);
#if defined(_MSC_VER)
    // Recorded before the caching (2026-11-25). Pinned for MSVC only: other compilers' maths
    // libraries round sin, atan2 and pow differently, so their bits differ from these.
    CHECK(at48 == 2753050973337761443ull);
    CHECK(at44 == 15181537127434577343ull);
#endif
}

TEST_CASE("engine: its size, which is why it lives on the heap")
{
    // 8 tracks x 2 voices, each CEPH voice carrying PLUCK's 32 KB string, plus the song mirror
    // and the queues. engine.hpp quotes the figure; this keeps it honest.
    MESSAGE("sizeof(Engine) = ", sizeof(Engine), " bytes");
    CHECK(sizeof(Engine) > 512 * 1024);
    CHECK(sizeof(Engine) < 1024 * 1024);
}
