// Decision 0073: SHARK, the supersaw spun out of CEPH; CEPH's old SUPER loads as a SHARK.

#include "tracker/engine/document.hpp"
#include "tracker/engine/io/project_format.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/render/offline.hpp"
#include "tracker/engine/synth/ceph_params.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/engine/synth/shark_params.hpp"
#include "tracker/engine/synth/shark_voice.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/screens/instrument_screen.hpp"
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

std::vector<float> shark(const SharkParams& p, int frames, int note = 48, const VoiceSettings* voice = nullptr)
{
    SharkVoice v;
    v.start(p, 0, EnvelopeParams{}, static_cast<std::uint8_t>(note), 1.0f, kRate, voice);
    std::vector<float> out(static_cast<std::size_t>(frames) * 2, 0.0f);
    v.render(out.data(), frames);
    return out;
}

} // namespace

TEST_CASE("shark: the saws spread evenly up to DETUNE each way, the centre on the note")
{
    SharkParams p = sharkDefaults();
    p.voices = 5;
    p.detune = 0xFF; // a semitone each way
    SharkVoice v;
    v.start(p, 0, EnvelopeParams{}, 48, 1.0f, kRate);
    CHECK(v.voices() == 5);
    CHECK(v.ratio(2) == doctest::Approx(1.0));
    CHECK(v.ratio(0) == doctest::Approx(std::pow(2.0, -1.0 / 12.0)));
    CHECK(v.ratio(4) == doctest::Approx(std::pow(2.0, 1.0 / 12.0)));
    CHECK(v.ratio(1) == doctest::Approx(std::pow(2.0, -0.5 / 12.0)));
    // VOICES is odd: an even byte plays one fewer; 00 or out of range plays the default 7.
    p.voices = 4;
    CHECK(sharkVoices(p) == 3);
    p.voices = 0;
    CHECK(sharkVoices(p) == 7);
    p.voices = 12;
    CHECK(sharkVoices(p) == 7);
}

TEST_CASE("shark: MIX 00 is the centre saw alone; SPREAD 00 is mono, FF wide")
{
    SharkParams p = sharkDefaults();
    p.mix = 0;
    p.spread = 0;
    p.detune = 0x10;
    const auto alone = shark(p, 4800);
    p.detune = 0xF0;
    CHECK(shark(p, 4800) == alone); // the side saws are silent: their detune changes nothing
    for (std::size_t i = 0; i < alone.size(); i += 2) {
        REQUIRE(alone[i] == alone[i + 1]);
    }
    SharkParams wide = sharkDefaults();
    wide.spread = 0xFF;
    const auto w = shark(wide, 4800);
    bool differ = false;
    for (std::size_t i = 0; i < w.size(); i += 2) {
        differ = differ || w[i] != w[i + 1];
        REQUIRE(std::isfinite(w[i]));
    }
    CHECK(differ);
}

TEST_CASE("shark: more DETUNE beats faster; an LFO on TIMBRE moves DETUNE")
{
    SharkParams tight = sharkDefaults();
    tight.detune = 0x10;
    SharkParams wide = sharkDefaults();
    wide.detune = 0xE0;
    CHECK(shark(tight, 9600) != shark(wide, 9600));

    VoiceSettings lfo;
    lfo.lfoTarget = static_cast<std::uint8_t>(LfoTarget::Timbre);
    lfo.lfoDepth = 0xFF;
    lfo.lfoRate = 0xFF; // 30 Hz
    SharkVoice v;
    v.start(sharkDefaults(), 0, EnvelopeParams{}, 48, 1.0f, kRate, &lfo);
    std::vector<float> out(2 * 400, 0.0f);
    v.render(out.data(), 400); // a quarter of a 30 Hz cycle and a bit: DETUNE has moved
    CHECK(v.ratio(6) != doctest::Approx(std::pow(2.0, sharkDetuneSemitones(sharkDefaults().detune / 255.0) / 12.0)));
}

TEST_CASE("shark: a song plays it, its settings saved and loaded")
{
    auto s = std::make_unique<Song>();
    auto put = [&](const EditOp& op) { REQUIRE(apply(*s, op)); };
    Instrument inst;
    inst.type = InstrumentType::Shark;
    writeEnvelope(inst, EnvelopeParams{});
    for (const EditOp& op : setInstrument(*s, 0, inst)) {
        put(op);
    }
    const SharkParams d = sharkDefaults();
    put(setSharkByte(*s, 0, offsetof(SharkParams, volume), d.volume));
    put(setSharkByte(*s, 0, offsetof(SharkParams, voices), d.voices));
    put(setSharkByte(*s, 0, offsetof(SharkParams, detune), d.detune));
    put(setSharkByte(*s, 0, offsetof(SharkParams, mix), d.mix));
    put(setSharkByte(*s, 0, offsetof(SharkParams, spread), d.spread));
    CHECK(classify(setSharkByte(*s, 9, offsetof(SharkParams, mix), 1).offset).pool == Pool::Instruments);
    CHECK(setSharkByte(*s, 0, offsetof(SharkParams, reserved), 1).length == 0);
    PhraseStep step;
    step.note = 48;
    step.instrument = 0;
    put(setPhraseStep(*s, 0, 0, step));
    put(setChainStep(*s, 0, 0, ChainStep{0, 0}));
    put(setSongCell(*s, 0, 0, 0));
    const RenderResult r = renderSong(*s, SampleBank{}, kRate, 9600);
    CHECK(r.peak > 0.05f);

    const io::DecodeResult loaded = io::decodeProject(io::encodeProject(*s));
    REQUIRE(loaded.song);
    CHECK(loaded.song->instruments[0].type == InstrumentType::Shark);
    CHECK(loaded.song->sharks[0] == d);
}

TEST_CASE("CEPH's old SUPER loads as a SHARK with the nearest settings; CEPH steps over it")
{
    auto s = std::make_unique<Song>();
    Instrument inst;
    inst.type = InstrumentType::Ceph;
    CephParams c;
    c.volume = 0x90;
    c.timbre = 0xA0;
    c.color = 0xB0;
    c.fineTune = 5;
    writeCephParams(inst, c);
    inst.params[ceph_param::kModel] = kCephRetiredSuper; // as a file from before decision 0073 holds it
    for (const EditOp& op : setInstrument(*s, 3, inst)) {
        REQUIRE(apply(*s, op));
    }
    const io::DecodeResult r = io::decodeProject(io::encodeProject(*s));
    REQUIRE(r.song);
    CHECK(r.warnings.empty());
    const Instrument& got = r.song->instruments[3];
    CHECK(got.type == InstrumentType::Shark);
    CHECK(got.params[ceph_param::kModel] == 0); // CHORD, should it become a CEPH again
    const SharkParams& sp = r.song->sharks[3];
    CHECK(sp.volume == 0x90);
    CHECK(sp.voices == 5);
    CHECK(sp.fineTune == 5);
    // The same spread as SUPER's: 0.65 t^2 semitones.
    const double t = 0xA0 / 255.0;
    CHECK(sharkDetuneSemitones(sp.detune / 255.0) == doctest::Approx(0.65 * t * t).epsilon(0.02));
    CHECK(sp.mix == static_cast<std::uint8_t>(std::lround(255.0 * (0.15 + 0.85 * 0xB0 / 255.0))));

    // CEPH itself: 03 reads as CHORD, and the model list steps over it.
    CHECK(readCephParams(inst).model == CephModel::Chord);
    CHECK(cephNextModel(static_cast<int>(CephModel::Sync), 1) == static_cast<int>(CephModel::Fm2));
    CHECK(cephNextModel(static_cast<int>(CephModel::Fm2), -1) == static_cast<int>(CephModel::Sync));
    CHECK_FALSE(cephModelPlays(kCephRetiredSuper));
}

TEST_CASE("SHARK on the Instrument screen: after CEPH in TYPE, VOICES in odd steps, its VOICE screen above")
{
    engine::Document doc;
    struct T : ui::Transport {
        void playSong(int) override {}
        void playPhrase(int, int) override {}
        void stop() override {}
    } transport;
    ui::Telemetry telemetry;
    ui::ScreenContext ctx{doc, transport, telemetry};
    Instrument ceph;
    ceph.type = InstrumentType::Ceph;
    writeCephParams(ceph, CephParams{});
    for (const EditOp& op : setInstrument(doc.song(), 2, ceph)) {
        REQUIRE(doc.edit(op));
    }
    ui::AppShell shell;
    shell.instrumentScreen().open(2, 0);
    shell.setScreen(ui::AppShell::Instrument);
    auto act = [&](ui::ActionType t, ui::Direction d = ui::Direction::Up) {
        ui::ActionList l;
        l.push({t, d});
        shell.update(l, 0, ctx);
        ui::Framebuffer fb;
        shell.draw(fb, ctx);
    };
    act(ui::ActionType::ValueChange, ui::Direction::Right); // TYPE: CEPH -> SHARK
    REQUIRE(doc.song().instruments[2].type == InstrumentType::Shark);
    CHECK(doc.song().sharks[2] == sharkDefaults());
    ui::InstrumentScreen& screen = shell.instrumentScreen();
    while (screen.field() != ui::InstrumentScreen::SharkVoices) {
        act(ui::ActionType::Move, ui::Direction::Down);
    }
    act(ui::ActionType::ValueChange, ui::Direction::Right);
    CHECK(doc.song().sharks[2].voices == 9);
    act(ui::ActionType::ValueChange, ui::Direction::Right); // 9 is the most
    CHECK(doc.song().sharks[2].voices == 9);
    act(ui::ActionType::ValueChange, ui::Direction::Left);
    act(ui::ActionType::ValueChange, ui::Direction::Left);
    CHECK(doc.song().sharks[2].voices == 5);
    act(ui::ActionType::Cut); // back to the default 7
    CHECK(doc.song().sharks[2].voices == 7);
    act(ui::ActionType::Move, ui::Direction::Down); // DETUNE
    act(ui::ActionType::ValueChange, ui::Direction::Up);
    CHECK(doc.song().sharks[2].detune == sharkDefaults().detune + 16);

    act(ui::ActionType::NavScreen, ui::Direction::Up);
    CHECK(shell.screen() == ui::AppShell::Voice);
}

