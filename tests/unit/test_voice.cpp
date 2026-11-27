// Decision 0072: the VOICE screen's filter, LFO, pitch envelope and pan; the new NOISE types.

#include "tracker/engine/document.hpp"
#include "tracker/engine/io/project_format.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/synth/ceph_params.hpp"
#include "tracker/engine/synth/ceph_voice.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/engine/synth/chip_voice.hpp"
#include "tracker/ui/screens/voice_screen.hpp"
#include "tracker/ui/shell/app_shell.hpp"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <vector>

using namespace tracker;
using namespace tracker::engine;
using namespace tracker::engine::model;

namespace {

constexpr int kRate = 48000;

std::vector<float> chip(InstrumentType type, std::uint8_t shape, int frames, const VoiceSettings* voice,
                        double beatFrames = 24000.0, int note = 48)
{
    ChipParams p;
    p.shape = shape;
    ChipVoice v;
    v.start(type, p, EnvelopeParams{}, static_cast<std::uint8_t>(note), 1.0f, kRate, nullptr, voice, beatFrames);
    std::vector<float> out(static_cast<std::size_t>(frames) * 2, 0.0f);
    v.render(out.data(), frames);
    return out;
}

// The energy of the left channel's sample-to-sample change: the high frequencies.
double brightness(const std::vector<float>& x, int from = 0)
{
    double sum = 0.0;
    for (std::size_t i = static_cast<std::size_t>(from) * 2 + 2; i < x.size(); i += 2) {
        const double d = x[i] - x[i - 2];
        sum += d * d;
    }
    return sum;
}

double energy(const std::vector<float>& x, int channel, int from, int to);

// Brightness for the level: how much of the movement is fast, whatever the volume.
double relBright(const std::vector<float>& x, int from, int to)
{
    const std::vector<float> part(x.begin() + 2 * from, x.begin() + 2 * to);
    return brightness(part) / (energy(part, 0, 0, to - from) + 1e-12);
}

double energy(const std::vector<float>& x, int channel, int from, int to)
{
    double sum = 0.0;
    for (int i = from; i < to; ++i) {
        const float v = x[static_cast<std::size_t>(2 * i + channel)];
        sum += static_cast<double>(v) * v;
    }
    return sum;
}

// Upward zero crossings of the left channel in frames [from, to): a pitch measure.
int crossings(const std::vector<float>& x, int from, int to)
{
    int n = 0;
    for (int i = from + 1; i < to; ++i) {
        if (x[static_cast<std::size_t>(2 * (i - 1))] < 0.0f && x[static_cast<std::size_t>(2 * i)] >= 0.0f) {
            ++n;
        }
    }
    return n;
}

} // namespace

TEST_CASE("voice: all zero settings, or none, leave the sound bit for bit as it was")
{
    const VoiceSettings plain{};
    CHECK(plain.plain());
    CHECK(plain.cutoff() == 0xFF);
    for (InstrumentType t : {InstrumentType::Pulse, InstrumentType::Wave, InstrumentType::Noise}) {
        CHECK(chip(t, 0, 4800, nullptr) == chip(t, 0, 4800, &plain));
    }
    auto a = std::make_unique<CephVoice>();
    auto b = std::make_unique<CephVoice>();
    a->start(CephParams{}, EnvelopeParams{}, 48, 1.0f, kRate);
    b->start(CephParams{}, EnvelopeParams{}, 48, 1.0f, kRate, &plain);
    std::vector<float> x(2 * 4800, 0.0f), y(2 * 4800, 0.0f);
    a->render(x.data(), 4800);
    b->render(y.data(), 4800);
    CHECK(x == y);
}

TEST_CASE("voice: a low-pass filter dulls a pulse; ENV opens it with the volume envelope; HIGH and BAND differ")
{
    const auto open = chip(InstrumentType::Pulse, 0x80, 9600, nullptr);
    VoiceSettings low;
    low.filter = static_cast<std::uint8_t>(VoiceFilter::Low);
    low.cutoffDrop = 0xA0; // about 230 Hz
    const auto dull = chip(InstrumentType::Pulse, 0x80, 9600, &low);
    CHECK(relBright(dull, 0, 9600) < relBright(open, 0, 9600) * 0.3);
    VoiceSettings env = low;
    env.filterEnv = 127; // at full level: 6 octaves higher
    CHECK(relBright(chip(InstrumentType::Pulse, 0x80, 9600, &env), 0, 9600) > relBright(dull, 0, 9600) * 2.0);
    VoiceSettings high = low;
    high.filter = static_cast<std::uint8_t>(VoiceFilter::High);
    VoiceSettings band = low;
    band.filter = static_cast<std::uint8_t>(VoiceFilter::Band);
    const auto h = chip(InstrumentType::Pulse, 0x80, 9600, &high);
    const auto bd = chip(InstrumentType::Pulse, 0x80, 9600, &band);
    CHECK(h != dull);
    CHECK(bd != dull);
    CHECK(bd != h);
    for (float v : bd) {
        REQUIRE(std::isfinite(v));
    }
}

TEST_CASE("voice: PITCH starts the note higher and falls back over TIME")
{
    VoiceSettings drop;
    drop.pitchAmount = 12;  // an octave up at the start
    drop.pitchTime = 0x40;  // about 130 ms
    const auto x = chip(InstrumentType::Wave, 0, 48000, &drop); // a sine, C-4: about 262 Hz
    const int early = crossings(x, 0, 960);        // the first 20 ms: near 523 Hz, about 10
    const int late = crossings(x, 38400, 48000);   // after 0.8 s: back at 262 Hz, about 50 in 0.2 s
    CHECK(early >= 9);
    CHECK(late == doctest::Approx(52.0).epsilon(0.05));
    VoiceSettings down = drop;
    down.pitchAmount = -12;
    CHECK(crossings(chip(InstrumentType::Wave, 0, 48000, &down), 0, 960) <= 4);
}

TEST_CASE("voice: the LFO moves pitch, level, cutoff and pan; synced, its rate follows the tempo")
{
    // LEVEL, 2 Hz, full depth: the sound comes and goes twice a second. The LFO's sine starts
    // from its centre: its top a quarter-cycle in (6000 frames), its bottom at 18000.
    VoiceSettings level;
    level.lfoTarget = static_cast<std::uint8_t>(LfoTarget::Level);
    level.lfoDepth = 0xFF;
    level.lfoRate = static_cast<std::uint8_t>(std::lround(255.0 * std::log(2.0 / 0.05) / std::log(600.0)));
    const auto x = chip(InstrumentType::Wave, 0, 48000, &level);
    CHECK(energy(x, 0, 5400, 6600) > 20.0 * energy(x, 0, 17400, 18600)); // the top, then the bottom

    // PAN: the sides take turns.
    VoiceSettings pan = level;
    pan.lfoTarget = static_cast<std::uint8_t>(LfoTarget::Pan);
    const auto p = chip(InstrumentType::Wave, 0, 48000, &pan);
    CHECK(energy(p, 0, 5400, 6600) < 0.1 * energy(p, 1, 5400, 6600));       // the top: all right
    CHECK(energy(p, 1, 17400, 18600) < 0.1 * energy(p, 0, 17400, 18600)); // the bottom: all left

    // PITCH: some stretches higher than others.
    VoiceSettings vib = level;
    vib.lfoTarget = static_cast<std::uint8_t>(LfoTarget::Pitch);
    vib.lfoDepth = 0x80;
    const auto v = chip(InstrumentType::Wave, 0, 48000, &vib);
    CHECK(crossings(v, 0, 6000) != crossings(v, 12000, 18000));

    // CUTOFF: a filter that opens and closes.
    VoiceSettings sweep = level;
    sweep.lfoTarget = static_cast<std::uint8_t>(LfoTarget::Cutoff);
    sweep.filter = static_cast<std::uint8_t>(VoiceFilter::Low);
    sweep.cutoffDrop = 0x80;
    const auto c = chip(InstrumentType::Pulse, 0x80, 48000, &sweep);
    CHECK(relBright(c, 5400, 6600) > 2.0 * relBright(c, 17400, 18600)); // open at the top, closed at the bottom

    // SYNC: the same RATE is a note value, so a faster tempo cycles faster.
    VoiceSettings synced = level;
    synced.lfoSync = 1;
    synced.lfoRate = static_cast<std::uint8_t>(std::lround(3 * 255.0 / 11)); // 1/4: a cycle a beat
    const auto slow = chip(InstrumentType::Wave, 0, 48000, &synced, 48000.0); // 60 BPM: 1 Hz
    const auto fast = chip(InstrumentType::Wave, 0, 48000, &synced, 12000.0); // 240 BPM: 4 Hz
    CHECK(energy(slow, 0, 11000, 13000) > 20.0 * energy(slow, 0, 35000, 37000)); // 1 Hz: top at 0.25 s, bottom at 0.75 s
    CHECK(energy(fast, 0, 26000, 28000) > 20.0 * energy(fast, 0, 32000, 34000)); // 4 Hz: top at 0.5625 s, bottom 1/8 s on
    CHECK(energy(slow, 0, 20500, 21500) > 20.0 * energy(fast, 0, 20500, 21500)); // 0.44 s: 4 Hz at its bottom, 1 Hz near its top
}

TEST_CASE("voice: an LFO on TIMBRE moves CEPH's sound; on the other synths it does nothing")
{
    VoiceSettings t;
    t.lfoTarget = static_cast<std::uint8_t>(LfoTarget::Timbre);
    t.lfoDepth = 0xFF;
    t.lfoRate = 0xC0;
    auto plain = std::make_unique<CephVoice>();
    auto moved = std::make_unique<CephVoice>();
    CephParams p;
    p.model = CephModel::Fold;
    plain->start(p, EnvelopeParams{}, 48, 1.0f, kRate);
    moved->start(p, EnvelopeParams{}, 48, 1.0f, kRate, &t);
    std::vector<float> a(2 * 9600, 0.0f), b(2 * 9600, 0.0f);
    plain->render(a.data(), 9600);
    moved->render(b.data(), 9600);
    CHECK(a != b);
    CHECK(chip(InstrumentType::Pulse, 0x80, 4800, &t) == chip(InstrumentType::Pulse, 0x80, 4800, nullptr));
}

TEST_CASE("voice: PAN places the instrument")
{
    VoiceSettings right;
    right.pan = 127;
    const auto x = chip(InstrumentType::Wave, 0, 4800, &right);
    CHECK(energy(x, 0, 0, 4800) < 1e-6);
    CHECK(energy(x, 1, 0, 4800) > 1.0);
}

TEST_CASE("noise: PINK, BROWN, METAL and CRACKLE, each its own sound")
{
    const auto mode = [](NoiseMode m) { return static_cast<std::uint8_t>(m); };
    CHECK(kNoiseModeNames.size() == static_cast<std::size_t>(NoiseMode::Count));
    CHECK(kNoiseModeNames[mode(NoiseMode::Crackle)] == "CRACKLE");
    // At a high note the pitch filter is wide open: the colours of noise show.
    const int note = 108;
    const auto white = chip(InstrumentType::Noise, mode(NoiseMode::White), 9600, nullptr, 24000.0, note);
    const auto pink = chip(InstrumentType::Noise, mode(NoiseMode::Pink), 9600, nullptr, 24000.0, note);
    const auto brown = chip(InstrumentType::Noise, mode(NoiseMode::Brown), 9600, nullptr, 24000.0, note);
    const auto metal = chip(InstrumentType::Noise, mode(NoiseMode::Metal), 9600, nullptr, 24000.0, 48);
    const auto crackle = chip(InstrumentType::Noise, mode(NoiseMode::Crackle), 48000, nullptr, 24000.0, 48);
    const auto relBrightness = [](const std::vector<float>& x) { return relBright(x, 0, 9600); };
    CHECK(relBrightness(pink) < relBrightness(white));
    CHECK(relBrightness(brown) < relBrightness(pink));
    for (const auto* x : {&pink, &brown, &metal, &crackle}) {
        CHECK(energy(*x, 0, 0, 9600) > 0.0);
        for (float v : *x) {
            REQUIRE(std::isfinite(v));
        }
    }
    CHECK(metal != white);
    // CRACKLE: mostly near silence between clicks.
    int quiet = 0;
    for (int i = 0; i < 48000; ++i) {
        quiet += std::fabs(crackle[static_cast<std::size_t>(2 * i)]) < 1e-3f ? 1 : 0;
    }
    CHECK(quiet > 24000);
    // A NOISE instrument offers all seven.
    Instrument n = makeChipInstrument(InstrumentType::Noise, "N");
    ChipParams cp = readChipParams(n);
    cp.shape = mode(NoiseMode::Crackle);
    writeChipParams(n, cp);
    CHECK(readChipParams(n).shape == mode(NoiseMode::Crackle));
}

TEST_CASE("voice settings: saved and loaded; a file without them loads them as zero; each edit is the instrument's")
{
    auto s = std::make_unique<Song>();
    REQUIRE(apply(*s, setVoiceByte(*s, 5, offsetof(VoiceSettings, filter), 1)));
    REQUIRE(apply(*s, setVoiceByte(*s, 5, offsetof(VoiceSettings, pan), static_cast<std::uint8_t>(-40))));
    const EditOp op = setVoiceByte(*s, 7, offsetof(VoiceSettings, lfoDepth), 0x80);
    CHECK(classify(op.offset).pool == Pool::Instruments);
    CHECK(classify(op.offset).index == 7);
    CHECK(setVoiceByte(*s, 5, offsetof(VoiceSettings, reserved), 1).length == 0); // reserved stays 0

    const auto bytes = io::encodeProject(*s);
    const io::DecodeResult r = io::decodeProject(bytes);
    REQUIRE(r.song);
    CHECK(r.song->voices[5].filter == 1);
    CHECK(r.song->voices[5].pan == -40);
    CHECK(r.warnings.empty());

    // The same file without its VOIC chunk (as every file before decision 0072): zeros.
    std::vector<std::uint8_t> old;
    std::size_t pos = 8;
    old.insert(old.end(), bytes.begin(), bytes.begin() + 8);
    while (pos + 8 <= bytes.size()) {
        const std::uint32_t len = bytes[pos + 4] | (bytes[pos + 5] << 8) | (bytes[pos + 6] << 16) |
                                  (static_cast<std::uint32_t>(bytes[pos + 7]) << 24);
        const bool voic = bytes[pos] == 'V' && bytes[pos + 1] == 'O' && bytes[pos + 2] == 'I' && bytes[pos + 3] == 'C';
        const bool crc = bytes[pos] == 'C' && bytes[pos + 1] == 'R' && bytes[pos + 2] == 'C'; // it no longer matches
        if (!voic && !crc) {
            old.insert(old.end(), bytes.begin() + static_cast<std::ptrdiff_t>(pos),
                       bytes.begin() + static_cast<std::ptrdiff_t>(pos + 8 + len));
        }
        pos += 8 + len;
    }
    const io::DecodeResult o = io::decodeProject(old);
    REQUIRE(o.song);
    CHECK(o.song->voices[5].plain());
}

TEST_CASE("VOICE screen: SELECT+Up from a synth; A changes, B+A resets; TIMBRE only on CEPH")
{
    engine::Document doc;
    struct T : ui::Transport {
        int previews = 0;
        void playSong(int) override {}
        void playPhrase(int, int) override {}
        void stop() override {}
        void previewNote(int, int, int) override { ++previews; }
    } transport;
    ui::Telemetry telemetry;
    ui::ScreenContext ctx{doc, transport, telemetry};
    for (const EditOp& op : setInstrument(doc.song(), 0, makeChipInstrument(InstrumentType::Pulse, "P"))) {
        REQUIRE(doc.edit(op));
    }
    ui::AppShell shell;
    shell.setScreen(ui::AppShell::Instrument);
    auto act = [&](ui::ActionType t, ui::Direction d = ui::Direction::Up) {
        ui::ActionList l;
        l.push({t, d});
        shell.update(l, 0, ctx);
        ui::Framebuffer fb;
        shell.draw(fb, ctx); // every state must draw
    };
    act(ui::ActionType::NavScreen, ui::Direction::Up);
    REQUIRE(shell.screen() == ui::AppShell::Voice);
    ui::VoiceScreen& v = shell.voiceScreen();
    CHECK(v.instrument() == 0);
    const VoiceSettings& set = doc.song().voices[0];

    act(ui::ActionType::ValueChange, ui::Direction::Right); // FILTER: LOW
    CHECK(set.filter == static_cast<std::uint8_t>(VoiceFilter::Low));
    CHECK(ui::VoiceScreen::valueText(ui::VoiceScreen::Filter, set) == "LOW");
    act(ui::ActionType::Move, ui::Direction::Down); // CUTOFF
    act(ui::ActionType::ValueChange, ui::Direction::Down); // 16 lower
    CHECK(set.cutoff() == 0xEF);
    act(ui::ActionType::Cut); // back to wide open
    CHECK(set.cutoff() == 0xFF);

    // LFO TO on a PULSE stops at PAN; TIMBRE is CEPH's.
    while (v.field() != ui::VoiceScreen::LfoTo) {
        act(ui::ActionType::Move, ui::Direction::Down);
    }
    for (int i = 0; i < 8; ++i) {
        act(ui::ActionType::ValueChange, ui::Direction::Right);
    }
    CHECK(set.lfoTarget == static_cast<std::uint8_t>(LfoTarget::Pan));
    REQUIRE(doc.edit(setInstrumentType(doc.song(), 0, InstrumentType::Ceph)));
    act(ui::ActionType::ValueChange, ui::Direction::Right);
    CHECK(set.lfoTarget == static_cast<std::uint8_t>(LfoTarget::Timbre));

    // PITCH: A+Up/Down an octave; START plays; SELECT+Down back to the instrument.
    while (v.field() != ui::VoiceScreen::PitchAmount) {
        act(ui::ActionType::Move, ui::Direction::Down);
    }
    act(ui::ActionType::ValueChange, ui::Direction::Up);
    CHECK(set.pitchAmount == 12);
    CHECK(ui::VoiceScreen::valueText(ui::VoiceScreen::PitchAmount, set) == "+12 ST");
    act(ui::ActionType::PlayStop);
    CHECK(transport.previews == 1);
    act(ui::ActionType::NavScreen, ui::Direction::Down);
    CHECK(shell.screen() == ui::AppShell::Instrument);

    // A Sample instrument still has its files above it.
    REQUIRE(doc.edit(setInstrumentType(doc.song(), 0, InstrumentType::Sample)));
    act(ui::ActionType::NavScreen, ui::Direction::Up);
    CHECK(shell.screen() == ui::AppShell::File);
}

TEST_CASE("voice: a note sounds the same rendered in any block size (pitch envelope, LFO on pitch, SWEEP)")
{
    VoiceSettings v;
    v.pitchAmount = 24;
    v.pitchTime = 0x30;
    v.lfoTarget = static_cast<std::uint8_t>(LfoTarget::Pitch);
    v.lfoDepth = 0x60;
    v.lfoRate = 0xA0;
    ChipParams p;
    p.shape = 0x80;
    p.sweep = 40;
    auto render = [&](int block) {
        ChipVoice c;
        c.start(InstrumentType::Pulse, p, EnvelopeParams{}, 48, 1.0f, kRate, nullptr, &v);
        std::vector<float> out(2 * 4800, 0.0f);
        for (int at = 0; at < 4800; at += block) {
            c.render(out.data() + 2 * at, std::min(block, 4800 - at));
        }
        return out;
    };
    const auto whole = render(4800);
    CHECK(render(37) == whole);
    CHECK(render(256) == whole);
    auto cephRender = [&](int block) {
        auto c = std::make_unique<CephVoice>();
        c->start(CephParams{}, EnvelopeParams{}, 48, 1.0f, kRate, &v);
        std::vector<float> out(2 * 4800, 0.0f);
        for (int at = 0; at < 4800; at += block) {
            c->render(out.data() + 2 * at, std::min(block, 4800 - at));
        }
        return out;
    };
    CHECK(cephRender(37) == cephRender(4800));
}
