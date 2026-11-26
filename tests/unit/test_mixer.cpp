// M3.5: send busses, master and the Mixer screen.

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/rack/bus_effects.hpp"
#include "tracker/engine/rack/effect_info.hpp"
#include "tracker/engine/rack/rack_host.hpp"
#include "tracker/engine/realtime.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/shell/app_shell.hpp"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

using namespace tracker;
using namespace tracker::engine;
using namespace tracker::engine::model;

TEST_CASE("mixer metadata matches the model's defaults; the edit builder targets the mixer pool")
{
    const Mixer m;
    for (int slot = 0; slot < kMixerSlots; ++slot) {
        const EffectInfo& info = mixerInfo(slot);
        CHECK(info.paramCount <= kRackParams);
        for (int p = 0; p < info.paramCount; ++p) {
            CAPTURE(info.params[static_cast<std::size_t>(p)].name);
            CHECK(info.params[static_cast<std::size_t>(p)].name.size() <= 9);
            CHECK(info.params[static_cast<std::size_t>(p)].defaultValue == m.slots[static_cast<std::size_t>(slot)].params[static_cast<std::size_t>(p)]);
        }
    }
    auto s = std::make_unique<Song>();
    const EditOp op = setMixerParam(*s, kMaster, 7, 0x40);
    REQUIRE(isValid(op));
    CHECK(classify(op.offset).pool == Pool::Mixer);
    CHECK(classify(op.offset).index == kMaster);
    REQUIRE(apply(*s, op));
    CHECK(s->mixer.slots[kMaster].params[7] == 0x40);
    CHECK_FALSE(isValid(setMixerParam(*s, 3, 0, 0)));
}

namespace {

// Track 0 plays one short pulse note (released at step 1), optionally through the busses.
struct MixRig {
    std::unique_ptr<Engine> engine = std::make_unique<Engine>(48000);
    Document doc{engine.get()};
    RackHost racks{engine.get()};
    std::vector<float> buf = std::vector<float>(512 * 2);

    explicit MixRig(std::uint8_t sendA = 0, std::uint8_t sendB = 0, std::uint8_t fxAddress = kEmpty, std::uint8_t fxValue = 0)
    {
        Instrument inst = makeChipInstrument(InstrumentType::Pulse, "P");
        for (const EditOp& op : setInstrument(doc.song(), 0, inst)) {
            REQUIRE(doc.edit(op));
        }
        PhraseStep on;
        on.note = 60;
        on.instrument = 0;
        on.fxAddress = fxAddress;
        on.fxValue = fxValue;
        PhraseStep off;
        off.note = kNoteOff;
        REQUIRE(doc.edit(setPhraseStep(doc.song(), 0, 0, on)));
        REQUIRE(doc.edit(setPhraseStep(doc.song(), 0, 1, off)));
        REQUIRE(doc.edit(setChainStep(doc.song(), 0, 0, ChainStep{0, 0})));
        REQUIRE(doc.edit(setSongCell(doc.song(), 0, 0, 0)));
        REQUIRE(doc.edit(setRackParam(doc.song(), 0, 0, kStripSendA, sendA)));
        REQUIRE(doc.edit(setRackParam(doc.song(), 0, 0, kStripSendB, sendB)));
        settle();
    }
    void settle()
    {
        while (doc.pending() > 0) {
            doc.flush();
            engine->process(buf.data(), 0);
        }
        racks.sync(doc.song());
        engine->process(buf.data(), 0);
    }
    // Plays from row 0; returns `blocks` x 512 frames, interleaved.
    std::vector<float> play(int blocks)
    {
        engine->post({Command::Type::Play, 0.0f});
        std::vector<float> out;
        for (int b = 0; b < blocks; ++b) {
            engine->process(buf.data(), 512);
            out.insert(out.end(), buf.begin(), buf.end());
        }
        return out;
    }
};

double energy(const std::vector<float>& x, std::size_t fromFrame, std::size_t toFrame)
{
    double e = 0.0;
    for (std::size_t i = fromFrame * 2; i < std::min(x.size(), toFrame * 2); ++i) {
        e += static_cast<double>(x[i]) * x[i];
    }
    return e;
}

float peak(const std::vector<float>& x, std::size_t fromFrame = 0)
{
    float p = 0.0f;
    for (std::size_t i = fromFrame * 2; i < x.size(); ++i) {
        p = std::max(p, std::fabs(x[i]));
    }
    return p;
}

} // namespace

TEST_CASE("the limiter's drive and ceiling glide when changed, so automating them does not click (M5.B2)")
{
    // A steady 0.5 tone level through the limiter; then DRIVE +12 dB, then CEILING -12 dB, without snapping.
    // Before the fix each change took effect on the next sample: a jump of 0.5, then of 0.75.
    Limiter limiter;
    limiter.reset(48000);
    limiter.set(0.0f, 0.0f, 50.0f, true);
    std::vector<float> x(2 * 2000, 0.5f);
    limiter.process(x.data(), 1000);
    CHECK(x[2 * 999] == 0.5f); // unity until something changes
    limiter.set(12.0f, 0.0f, 50.0f, false);
    limiter.process(x.data() + 2 * 1000, 500);
    limiter.set(12.0f, -12.0f, 50.0f, false);
    limiter.process(x.data() + 2 * 1500, 500);
    float largest = 0.0f;
    for (std::size_t i = 2; i < x.size(); i += 2) {
        largest = std::max(largest, std::fabs(x[i] - x[i - 2]));
    }
    CHECK(largest < 0.02f);
    CHECK(x[2 * 1499] == doctest::Approx(1.0f)); // drive 4x into a 0 dB ceiling
    CHECK(x.back() == doctest::Approx(decibelsToGain(-12.0f)));
}

TEST_CASE("the limiter turns NaN and infinity into silence and recovers at once")
{
    Limiter limiter;
    limiter.reset(48000);
    limiter.set(0.0f, 0.0f, 50.0f, true);
    std::vector<float> x(2 * 100, 0.5f);
    x[20] = std::numeric_limits<float>::infinity();
    x[21] = std::numeric_limits<float>::quiet_NaN();
    x[40] = -std::numeric_limits<float>::infinity();
    limiter.process(x.data(), 100);
    for (float v : x) {
        REQUIRE(std::isfinite(v));
    }
    CHECK(x[20] == 0.0f);
    CHECK(x[21] == 0.0f);
    CHECK(x[2 * 99] == 0.5f); // the gain never dropped: no NaN gain, no ducking after
    CHECK(std::isfinite(limiter.gainReductionDb()));
    CHECK(limiter.gainReductionDb() == 0.0f);
}

TEST_CASE("send A echoes and send B rings on after the note; no send, no tail")
{
    // At 128 BPM one step is ~5625 frames; the note stops there. Look well after it.
    const auto dry = MixRig().play(60);
    const auto echo = MixRig(0xFF, 0x00).play(60);
    const auto verb = MixRig(0x00, 0xFF).play(60);
    const std::size_t from = 9000;
    const std::size_t to = 30000;
    CHECK(energy(dry, from, to) < 1e-9);
    CHECK(energy(echo, from, to) > 1e-3);
    CHECK(energy(verb, from, to) > 1e-4);
    // Before the note ends the dry signal is all there is to hear in front (sends add on top).
    CHECK(energy(echo, 0, 4000) >= energy(dry, 0, 4000) * 0.99);
}

TEST_CASE("the FX column reaches the mixer: B7 00 silences the master; play resets it")
{
    MixRig r(0, 0, fxAddress(kFxSlotMaster, 7), 0x00);
    const auto out = r.play(10);
    CHECK(peak(out, 1024) < 1e-6f);
    CHECK(r.engine->liveMixerParam(kMaster, 7) == 0x00);
    // Remove the FX and play again: back to the stored full volume.
    PhraseStep on = r.doc.song().phrases[0].steps[0];
    on.fxAddress = kEmpty;
    REQUIRE(r.doc.edit(setPhraseStep(r.doc.song(), 0, 0, on)));
    r.doc.flush();
    const auto again = r.play(10);
    CHECK(peak(again, 1024) > 0.05f);
    CHECK(r.engine->liveMixerParam(kMaster, 7) == 0xFF);
}

TEST_CASE("master: the limiter holds its ceiling; drive pushes into it; EQ changes the sound")
{
    MixRig loud;
    REQUIRE(loud.doc.edit(setMixerParam(loud.doc.song(), kMaster, 4, 0xFF))); // +24 dB drive
    REQUIRE(loud.doc.edit(setMixerParam(loud.doc.song(), kMaster, 5, 0x80))); // ceiling about -6 dB
    loud.settle();
    const auto out = loud.play(10);
    const float ceiling = decibelsToGain(paramValue(mixerInfo(kMaster).params[5], 0x80));
    CHECK(peak(out, 512) <= ceiling * 1.001f);
    CHECK(peak(out, 512) > ceiling * 0.9f);
    CHECK(loud.engine->limiterReductionDb() > 10.0f);

    MixRig flat;
    MixRig bright;
    REQUIRE(bright.doc.edit(setMixerParam(bright.doc.song(), kMaster, 3, 0xFF)));
    bright.settle();
    CHECK(flat.play(10) != bright.play(10));
}

TEST_CASE("width 00 folds a track to mono; track peaks are reported")
{
    MixRig r;
    REQUIRE(r.doc.edit(setRackEffect(r.doc.song(), 0, 1, EffectType::Chorus))); // makes it stereo
    const RackSlot chorus = defaultSlot(EffectType::Chorus);
    for (int i = 0; i < 4; ++i) {
        REQUIRE(r.doc.edit(setRackParam(r.doc.song(), 0, 1, i, chorus.params[static_cast<std::size_t>(i)])));
    }
    REQUIRE(r.doc.edit(setRackParam(r.doc.song(), 0, 0, kStripWidth, 0x00)));
    r.settle();
    const auto out = r.play(10);
    for (std::size_t i = 0; i < out.size(); i += 2) {
        REQUIRE(out[i] == out[i + 1]);
    }
    CHECK(r.engine->takeTrackPeak(0) > 0.05f);
    CHECK(r.engine->takeTrackPeak(0) == 0.0f); // taken
    CHECK(r.engine->takeTrackPeak(1) == 0.0f);
}

TEST_CASE("busses and master allocate nothing on the audio thread")
{
    MixRig r(0xFF, 0xFF);
    REQUIRE(r.doc.edit(setMixerParam(r.doc.song(), kMaster, 0, 0xC0)));
    r.settle();
    const std::uint32_t before = rt::allocationsInRealtime();
    {
        rt::ScopedRealtime realtime;
        r.engine->post({Command::Type::Play, 0.0f});
        for (int b = 0; b < 100; ++b) {
            r.engine->process(r.buf.data(), 512);
        }
    }
    CHECK(rt::allocationsInRealtime() == before);
}

// --- Mixer screen ----------------------------------------------------------------------

namespace {

struct ScreenRig {
    Document doc;
    struct T : ui::Transport {
        int songs = 0;
        void playSong(int) override { ++songs; }
        void playPhrase(int, int) override {}
        void stop() override {}
    } transport;
    ui::Telemetry telemetry;
    ui::ScreenContext ctx{doc, transport, telemetry};
    ui::AppShell shell;
    ui::Framebuffer fb;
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

TEST_CASE("mixer screen: below Song; edits strips, busses and master; resets to defaults")
{
    ScreenRig r;
    r.shell.setScreen(ui::AppShell::Phrase);
    r.act(ui::ActionType::NavScreen, ui::Direction::Down); // the Rack is no longer below Phrase (decision 0061)
    REQUIRE(r.shell.screen() == ui::AppShell::Groove);     // the Groove is (decision 0062)
    r.shell.setScreen(ui::AppShell::Song);
    r.act(ui::ActionType::NavScreen, ui::Direction::Down);
    REQUIRE(r.shell.screen() == ui::AppShell::Mixer);
    ui::MixerScreen& m = r.shell.mixerScreen();
    CHECK(m.cell().track == 0);
    CHECK(m.cell().param == kStripVolume);

    r.act(ui::ActionType::Move, ui::Direction::Right, 2); // track 3
    r.act(ui::ActionType::Move, ui::Direction::Down, 2);  // DELAY (the send level)
    REQUIRE(m.cell().track == 2);
    REQUIRE(m.cell().param == kStripSendA);
    r.act(ui::ActionType::ValueChange, ui::Direction::Up);
    CHECK(r.doc.song().racks[2].strip.params[kStripSendA] == 0x10);

    r.act(ui::ActionType::Move, ui::Direction::Down, 3); // past WIDTH into the delay bus
    CHECK(m.cell().track == -1);
    CHECK(m.cell().slot == kBusA);
    r.act(ui::ActionType::Move, ui::Direction::Down, 2); // master
    REQUIRE(m.cell().slot == kMaster);
    r.act(ui::ActionType::Move, ui::Direction::Right, 10); // the last value: VOLUME
    CHECK(m.cell().param == 7);
    r.act(ui::ActionType::ValueChange, ui::Direction::Down);
    CHECK(r.doc.song().mixer.slots[kMaster].params[7] == 0xEF);
    r.act(ui::ActionType::Cut);
    CHECK(r.doc.song().mixer.slots[kMaster].params[7] == 0xFF);

    r.act(ui::ActionType::PlayStop);
    CHECK(r.transport.songs == 1);
    r.act(ui::ActionType::NavScreen, ui::Direction::Up);
    CHECK(r.shell.screen() == ui::AppShell::Song);
}
