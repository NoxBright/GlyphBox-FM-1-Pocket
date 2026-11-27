// M1.6c: Instrument and Project screens, instrument previews.

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/realtime.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/engine/synth/shark_params.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/engine/synth/midi_params.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/shell/app_shell.hpp"
#include "tracker/ui/text.hpp"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <tuple>
#include <vector>

using namespace tracker;
using namespace tracker::ui;
using namespace tracker::engine::model;
using engine::LoopMode;
using engine::readSampleParams;

namespace {

struct Recorder : Transport {
    std::vector<int> songs;
    std::vector<std::tuple<int, int, int>> previews; // track, instrument, note
    int stops = 0;
    void playSong(int row) override { songs.push_back(row); }
    void playPhrase(int, int) override {}
    void stop() override { ++stops; }
    void previewNote(int track, int instrument, int note) override { previews.emplace_back(track, instrument, note); }
};

struct Rig {
    engine::Document doc;
    engine::SampleLibrary library;
    Recorder transport;
    Telemetry telemetry;
    ScreenContext ctx{doc, transport, telemetry, &library};
    AppShell shell;

    explicit Rig(int screen)
    {
        const auto kit = engine::makeStarterKit();
        for (std::size_t i = 0; i < kit.size(); ++i) {
            library.assign(static_cast<int>(i), kit[i]);
        }
        for (const EditOp& op : engine::starterProjectEdits(doc.song())) {
            REQUIRE(doc.edit(op));
        }
        shell.setScreen(screen);
    }

    void act(ActionType type, Direction dir = Direction::Up, int times = 1)
    {
        for (int i = 0; i < times; ++i) {
            ActionList l;
            l.push({type, dir});
            shell.update(l, 0, ctx);
        }
    }
    void move(Direction d, int times = 1) { act(ActionType::Move, d, times); }
    void value(Direction d, int times = 1) { act(ActionType::ValueChange, d, times); }
    // Puts the Instrument screen's cursor on setting `f` (from TYPE, down).
    void field(int f)
    {
        act(ActionType::PageJump, Direction::Up);
        for (int i = 0; i < InstrumentScreen::FieldCount && shell.instrumentScreen().field() != f; ++i) {
            move(Direction::Down);
        }
    }

    engine::SampleParams params(int inst) const { return readSampleParams(doc.song().instruments[static_cast<std::size_t>(inst)]); }
};

} // namespace

// --- Instrument ----------------------------------------------------------------------

TEST_CASE("instrument: volume, root, fine and slot change with the usual steps")
{
    Rig r(AppShell::Instrument);
    InstrumentScreen& s = r.shell.instrumentScreen();
    CHECK(s.instrument() == 0);

    r.field(InstrumentScreen::Volume);
    r.value(Direction::Up); // C0 + 10
    CHECK(r.params(0).volume == 0xD0);
    r.act(ActionType::Cut); // back to the default
    CHECK(r.params(0).volume == 0xC0);

    r.field(InstrumentScreen::Root);
    r.value(Direction::Down); // an octave down
    CHECK(r.params(0).rootNote == 36);
    r.value(Direction::Right);
    CHECK(r.params(0).rootNote == 37);

    r.field(InstrumentScreen::Fine);
    r.value(Direction::Left, 3);
    CHECK(r.params(0).fineTune == -3);

    r.field(InstrumentScreen::Sample);
    r.value(Direction::Right, 2);
    CHECK(r.params(0).sampleSlot == 2);
    r.value(Direction::Up, 20);
    CHECK(r.params(0).sampleSlot == 0x7F);
}

TEST_CASE("instrument: start, end and loop start move in 1/256 and 1/16 steps")
{
    Rig r(AppShell::Instrument);
    r.field(InstrumentScreen::Start);
    r.value(Direction::Right);
    CHECK(r.params(0).start == 0x0100);
    r.value(Direction::Up);
    CHECK(r.params(0).start == 0x1100);
    r.field(InstrumentScreen::End);
    r.value(Direction::Down, 2);
    CHECK(r.params(0).end == 0xFFFF - 0x2000);
    r.value(Direction::Up, 10);
    CHECK(r.params(0).end == 0xFFFF); // clamped
    r.field(InstrumentScreen::Loop);
    r.value(Direction::Right);
    CHECK(r.params(0).loop == LoopMode::Forward);
    r.value(Direction::Left);
    CHECK(r.params(0).loop == LoopMode::Off);
}

TEST_CASE("instrument: INTERP switches the resampler between CUBIC and SINC; B+A resets it")
{
    Rig r(AppShell::Instrument);
    CHECK(r.params(0).resampler == tracker::engine::Resampler::Cubic);
    r.field(InstrumentScreen::LoopStart);
    r.move(Direction::Down); // INTERP sits under LOOP ST
    REQUIRE(r.shell.instrumentScreen().field() == InstrumentScreen::Interp);
    r.value(Direction::Right);
    CHECK(r.params(0).resampler == tracker::engine::Resampler::Sinc);
    r.act(ActionType::Cut);
    CHECK(r.params(0).resampler == tracker::engine::Resampler::Cubic);
}

TEST_CASE("instrument: NONE becomes SAMPLE with A, and switching back keeps the settings")
{
    Rig r(AppShell::Instrument);
    r.act(ActionType::NextItem, Direction::Up, 5); // instrument 05: NONE in a new project
    CHECK(r.shell.instrumentScreen().instrument() == 5);
    CHECK(r.doc.song().instruments[5].type == InstrumentType::None);
    r.move(Direction::Down, 3); // only TYPE and NAME exist for NONE
    CHECK(r.shell.instrumentScreen().field() == InstrumentScreen::Name);
    r.act(ActionType::PageJump, Direction::Up);
    CHECK(r.shell.instrumentScreen().field() == InstrumentScreen::Type);
    r.act(ActionType::Confirm);
    CHECK(r.doc.song().instruments[5].type == InstrumentType::Sample);
    CHECK(r.params(5).volume == 0xC0);

    r.field(InstrumentScreen::Volume);
    r.value(Direction::Down);
    r.field(InstrumentScreen::Type);
    r.value(Direction::Left); // back to NONE
    CHECK(r.doc.song().instruments[5].type == InstrumentType::None);
    r.value(Direction::Right); // and SAMPLE again: the volume edit survived
    CHECK(r.params(5).volume == 0xB0);

    // TYPE runs MIDI, NONE, SAMPLE, WAVE, CEPH, SHARK, PULSE, NOISE.
    r.value(Direction::Right); // WAVE
    CHECK(r.doc.song().instruments[5].type == InstrumentType::Wave);
    r.value(Direction::Right); // CEPH: its defaults
    CHECK(r.doc.song().instruments[5].type == InstrumentType::Ceph);
    r.value(Direction::Right); // SHARK (decision 0073): its defaults, in its own pool
    CHECK(r.doc.song().instruments[5].type == InstrumentType::Shark);
    CHECK(r.doc.song().sharks[5] == engine::sharkDefaults());
    // On to PULSE (M3.1): its own defaults; its settings and the sample's survive switching.
    r.value(Direction::Right);
    CHECK(r.doc.song().instruments[5].type == InstrumentType::Pulse);
    CHECK(engine::readChipParams(r.doc.song().instruments[5]).shape == 0x80);
    r.field(InstrumentScreen::Shape); // DUTY
    CHECK(r.shell.instrumentScreen().field() == InstrumentScreen::Shape);
    r.value(Direction::Down); // duty 80 -> 70
    r.field(InstrumentScreen::Type);
    r.value(Direction::Right); // NOISE
    CHECK(r.doc.song().instruments[5].type == InstrumentType::Noise);
    r.value(Direction::Right); // stays NOISE (last)
    CHECK(r.doc.song().instruments[5].type == InstrumentType::Noise);
    r.value(Direction::Left); // PULSE
    CHECK(engine::readChipParams(r.doc.song().instruments[5]).shape == 0x70);
    r.value(Direction::Left); // SHARK
    r.value(Direction::Left); // CEPH
    r.value(Direction::Left); // WAVE
    r.value(Direction::Left); // SAMPLE
    CHECK(r.doc.song().instruments[5].type == InstrumentType::Sample);
    CHECK(r.params(5).volume == 0xB0);
    r.value(Direction::Left); // NONE
    r.value(Direction::Left); // MIDI (M4.3): its defaults
    CHECK(r.doc.song().instruments[5].type == InstrumentType::MidiOut);
    CHECK(engine::readMidiParams(r.doc.song().instruments[5]) == engine::MidiParams{});
    r.value(Direction::Left); // stays MIDI (first)
    CHECK(r.doc.song().instruments[5].type == InstrumentType::MidiOut);
    r.value(Direction::Right, 2); // SAMPLE again, its settings kept
    CHECK(r.params(5).volume == 0xB0);

    // The envelope column: Right from VOLUME reaches it; values step; B+A resets.
    r.field(InstrumentScreen::Volume);
    r.move(Direction::Right);
    CHECK(r.shell.instrumentScreen().field() == InstrumentScreen::Decay); // VOLUME row 6 = DEC row
    r.value(Direction::Up);
    CHECK(engine::readEnvelope(r.doc.song().instruments[5]).decay == 0x10);
    r.move(Direction::Down); // SUS
    r.value(Direction::Down);
    CHECK(engine::readEnvelope(r.doc.song().instruments[5]).sustain == 0xEF);
    r.act(ActionType::Cut);
    CHECK(engine::readEnvelope(r.doc.song().instruments[5]).sustain == 0xFF);
    r.move(Direction::Left);
    CHECK(r.shell.instrumentScreen().field() == InstrumentScreen::Root);
}

TEST_CASE("instrument: after an undo changes the type, the cursor never edits a setting the type lacks")
{
    Rig r(AppShell::Instrument);
    r.act(ActionType::NextItem, Direction::Up, 5); // instrument 05: NONE
    r.value(Direction::Left);                      // MIDI (first, before NONE)
    REQUIRE(r.doc.song().instruments[5].type == InstrumentType::MidiOut);
    r.field(InstrumentScreen::Velocity); // its default is not 0, so writing it would show
    REQUIRE(r.shell.instrumentScreen().field() == InstrumentScreen::Velocity);

    r.act(ActionType::Undo); // back to NONE, with the cursor still on a MIDI setting
    REQUIRE(r.doc.song().instruments[5].type == InstrumentType::None);
    const Instrument before = r.doc.song().instruments[5];
    r.act(ActionType::Cut); // B+A: must not write a MIDI byte into the empty instrument
    CHECK(r.doc.song().instruments[5].params == before.params);
    CHECK(r.shell.instrumentScreen().field() == InstrumentScreen::Type);

    // Another instrument of another type, opened with the cursor on a sample setting.
    r.act(ActionType::PrevItem, Direction::Up, 5); // instrument 00: SAMPLE
    r.field(InstrumentScreen::Start);
    r.shell.instrumentScreen().open(5, 0);
    CHECK(InstrumentScreen::fieldOn(r.shell.instrumentScreen().field(), InstrumentType::None) == InstrumentScreen::Type);
    r.act(ActionType::Cut);
    CHECK(r.doc.song().instruments[5].params == before.params);
}

TEST_CASE("instrument: START auditions at the root note; START again stops a ringing preview")
{
    Rig r(AppShell::Instrument);
    r.act(ActionType::NextItem, Direction::Up, 3); // BASS, root C-3
    r.act(ActionType::PlayStop);
    REQUIRE(r.transport.previews.size() == 1);
    CHECK(r.transport.previews[0] == std::tuple<int, int, int>{0, 3, 36});

    r.telemetry.tracks[0].note = 36; // the looping bass is still sounding
    r.act(ActionType::PlayStop);
    CHECK(r.transport.stops == 1);
    CHECK(r.transport.previews.size() == 1);
}

TEST_CASE("moving right from a phrase opens the instrument of the cursor's step, on its track")
{
    Rig r(AppShell::Song);
    r.move(Direction::Right, 2); // track 3
    r.act(ActionType::Confirm);
    r.act(ActionType::NavScreen, Direction::Right); // chain 00 on track 3
    r.act(ActionType::Confirm);
    r.act(ActionType::NavScreen, Direction::Right); // phrase 00
    r.act(ActionType::Confirm);                     // C-4 with instrument 00
    r.move(Direction::Right);
    r.value(Direction::Right, 4); // instrument 04
    r.act(ActionType::NavScreen, Direction::Right);
    CHECK(r.shell.screen() == AppShell::Instrument);
    CHECK(r.shell.instrumentScreen().instrument() == 4);
    CHECK(r.shell.instrumentScreen().currentTrack() == 2);
}

TEST_CASE("the instrument screen draws the waveform and its markers")
{
    Rig r(AppShell::Instrument);
    r.act(ActionType::NextItem, Direction::Up, 3); // BASS loops: all three markers
    Framebuffer fb;
    r.shell.draw(fb, r.ctx);
    auto count = [&](Colour c) {
        const auto px = fb.pixels();
        return std::count(px.begin(), px.end(), index(c));
    };
    CHECK(count(Colour::Play) > 0);    // start marker
    CHECK(count(Colour::Warn) > 0);    // end marker
    CHECK(count(Colour::Accent2) > 0); // loop start marker
    CHECK(std::all_of(fb.pixels().begin(), fb.pixels().end(), [](std::uint8_t i) { return i < kColourRoleCount; }));
}

// --- Project ----------------------------------------------------------------------------

TEST_CASE("project: SELECT+Up from Song, tempo and transpose, SELECT+Down back (decision 0059)")
{
    Rig r(AppShell::Chain);
    r.act(ActionType::NavScreen, Direction::Up); // nothing above Chain any more
    CHECK(r.shell.screen() == AppShell::Chain);
    r.shell.setScreen(AppShell::Song);
    r.act(ActionType::NavScreen, Direction::Up);
    CHECK(r.shell.screen() == AppShell::Project);
    r.act(ActionType::NavScreen, Direction::Left); // the top row starts here: stays
    CHECK(r.shell.screen() == AppShell::Project);

    r.value(Direction::Up);
    CHECK(r.doc.song().project.tempo == 138);
    r.value(Direction::Left, 3);
    CHECK(r.doc.song().project.tempo == 135);
    r.value(Direction::Down, 20);
    CHECK(r.doc.song().project.tempo == kMinTempo);
    r.act(ActionType::Cut);
    CHECK(r.doc.song().project.tempo == kDefaultTempo);

    r.move(Direction::Down);
    r.value(Direction::Down);
    CHECK(r.doc.song().project.transpose == -12);

    r.act(ActionType::NavScreen, Direction::Down);
    CHECK(r.shell.screen() == AppShell::Song);
}

TEST_CASE("the mini-map lights the Project letter above the main row")
{
    Rig r(AppShell::Chain);
    Framebuffer onChain;
    r.shell.draw(onChain, r.ctx);
    r.act(ActionType::NavScreen, Direction::Up);
    Framebuffer onProject;
    r.shell.draw(onProject, r.ctx);
    // Something in the left panel's mini-map changed colour.
    CHECK_FALSE(std::equal(onChain.pixels().begin(), onChain.pixels().end(), onProject.pixels().begin()));
}

// --- Engine: note preview --------------------------------------------------------------

TEST_CASE("engine: a preview note sounds the instrument until Stop releases it")
{
    auto e = std::make_unique<engine::Engine>(48000);
    engine::Document doc(e.get());
    engine::SampleLibrary lib(e.get());
    const auto kit = engine::makeStarterKit();
    for (std::size_t i = 0; i < kit.size(); ++i) {
        lib.assign(static_cast<int>(i), kit[i]);
    }
    for (const EditOp& op : engine::starterProjectEdits(doc.song())) {
        doc.edit(op);
    }
    std::vector<float> out(512 * 2);
    e->process(out.data(), 512); // apply edits and samples

    engine::Command c{engine::Command::Type::PreviewNote, 36.0f};
    c.track = 1;
    c.instrument = 3; // looping bass
    REQUIRE(e->post(c));
    const auto before = engine::rt::allocationsInRealtime();
    float peak = 0.0f;
    {
        engine::rt::ScopedRealtime realtime;
        for (int i = 0; i < 40; ++i) { // ~0.4 s: well past the sample's length, it loops
            e->process(out.data(), 512);
            for (float x : out) {
                peak = std::max(peak, std::fabs(x));
            }
        }
    }
    CHECK(engine::rt::allocationsInRealtime() == before);
    CHECK(peak > 0.05f);
    CHECK(e->soundingNote(1) == 36);
    CHECK_FALSE(e->playPosition(1).playing); // a preview is not sequencer playback

    REQUIRE(e->post({engine::Command::Type::Stop}));
    e->process(out.data(), 512);
    e->process(out.data(), 512);
    CHECK(e->soundingNote(1) == kEmpty);
    CHECK(std::all_of(out.begin(), out.end(), [](float x) { return x == 0.0f; }));
}

TEST_CASE("a sample slot past 7F (a damaged file) draws on every screen without reading past the slots")
{
    Rig r(AppShell::Instrument);
    REQUIRE(r.doc.edit(setInstrumentParam(r.doc.song(), 0, engine::sample_param::kSlot, 0xC0)));
    REQUIRE(r.params(0).sampleSlot == 0xC0);
    Framebuffer fb;
    for (int screen : {static_cast<int>(AppShell::Instrument), static_cast<int>(AppShell::Phrase), static_cast<int>(AppShell::SampleEdit)}) {
        r.shell.setScreen(screen);
        r.shell.draw(fb, r.ctx); // before the fix: std::array read past its end (a Debug build aborts)
    }
    CHECK(true);
}

TEST_CASE("table screen: a 12-letter instrument name does not run into the root note")
{
    Rig r(AppShell::Table);
    auto drawWith = [&](std::string_view name) {
        for (const EditOp& op : setInstrumentName(r.doc.song(), 0, name)) {
            REQUIRE(r.doc.edit(op));
        }
        Framebuffer fb;
        r.shell.draw(fb, r.ctx);
        return fb;
    };
    const Framebuffer eleven = drawWith("ABCDEFGHIJK");
    const Framebuffer twelve = drawWith("ABCDEFGHIJKX"); // X: no part of it hides under the root's C
    // The two differ by the 12th letter alone, drawn whole: nothing else shares its cell.
    using namespace layout;
    Framebuffer letter;
    letter.clear(Colour::Panel);
    drawTextAt(letter, 0, 0, "X", Colour::Name);
    long letterPixels = 0;
    for (std::uint8_t px : letter.pixels()) {
        letterPixels += px == static_cast<std::uint8_t>(Colour::Name) ? 1 : 0;
    }
    long differ = 0;
    long beyond = 0;
    for (int y = 0; y < kScreenH; ++y) {
        for (int x = 0; x < kScreenW; ++x) {
            const auto at = static_cast<std::size_t>(y * kScreenW + x);
            if (eleven.pixels()[at] != twelve.pixels()[at]) {
                ++differ;
                beyond += x >= cellX(31) ? 1 : 0;
            }
        }
    }
    CHECK(differ == letterPixels);
    CHECK(beyond == 0);
}

TEST_CASE("text stops at the centre panel's edge")
{
    using namespace layout;
    Framebuffer fb;
    fb.clear(Colour::Void);
    drawTextAt(fb, kCols - 3, 2, "A MESSAGE FAR TOO LONG FOR THE LINE", Colour::Warn);
    int outside = 0;
    int inside = 0;
    for (int y = 0; y < kScreenH; ++y) {
        for (int x = 0; x < kScreenW; ++x) {
            if (fb.pixels()[static_cast<std::size_t>(y * kScreenW + x)] == static_cast<std::uint8_t>(Colour::Warn)) {
                (x >= kCentre.right() ? outside : inside) += 1;
            }
        }
    }
    CHECK(inside > 0);
    CHECK(outside == 0);
}

