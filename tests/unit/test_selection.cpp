// M2.4: selection, copy, cut, paste and clone on the grid screens.

#include "tracker/engine/document.hpp"
#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/queries.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/ui/command_text.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/shell/app_shell.hpp"

#include <doctest.h>

#include <algorithm>
#include <memory>
#include <string_view>
#include <vector>

using namespace tracker;
using namespace tracker::ui;
using namespace tracker::engine::model;

namespace {

struct NullTransport : Transport {
    void playSong(int) override {}
    void playPhrase(int, int) override {}
    void stop() override {}
};

struct Rig {
    engine::Document doc;
    NullTransport transport;
    Telemetry telemetry;
    ScreenContext ctx{doc, transport, telemetry};
    AppShell shell;
    Framebuffer fb;

    explicit Rig(int screen)
    {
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
            shell.draw(fb, ctx); // every state must draw
        }
    }
    void move(Direction d, int times = 1) { act(ActionType::Move, d, times); }
    const PhraseStep& step(int phrase, int row) const
    {
        return doc.song().phrases[static_cast<std::size_t>(phrase)].steps[static_cast<std::size_t>(row)];
    }
    void put(int phrase, int row, int note, int cmd = kCmdNone, int value = 0)
    {
        PhraseStep s;
        s.note = static_cast<std::uint8_t>(note);
        s.instrument = 0x01;
        s.cmd = static_cast<std::uint8_t>(cmd);
        s.cmdValue = static_cast<std::uint8_t>(value);
        REQUIRE(doc.edit(setPhraseStep(doc.song(), phrase, row, s)));
    }
};

} // namespace

TEST_CASE("free chains and phrases are unreferenced and empty")
{
    auto s = std::make_unique<Song>();
    CHECK(firstFreeChain(*s) == 0);
    s->rows[3].chain[2] = 0x00; // referenced, though empty
    CHECK(chainUsed(*s, 0));
    CHECK(firstFreeChain(*s) == 1);
    s->chains[1].steps[0].phrase = 0x00; // holds something, and references phrase 00
    CHECK(firstFreeChain(*s) == 2);
    CHECK(phraseUsed(*s, 0));
    CHECK(firstFreePhrase(*s) == 1);
    const int taken[] = {1, 2};
    CHECK(firstFreePhrase(*s, taken) == 3);
}

TEST_CASE("phrase: copy a column block and paste it lower; other columns stay")
{
    Rig r(AppShell::Phrase);
    for (int i = 0; i < 4; ++i) {
        r.put(0, i, 48 + i, kCmdArpeggio, 0x37);
    }
    r.put(0, 9, 60); // keeps its instrument, gets a new note
    r.act(ActionType::SelectionStart);
    CHECK(r.shell.phraseScreen().selection().active);
    r.move(Direction::Down, 3);
    r.act(ActionType::Back); // copy: rows 0-3, note column only
    CHECK_FALSE(r.shell.phraseScreen().selection().active);
    CHECK(r.shell.phraseScreen().selection().status == "COPIED 4 ROWS");

    r.move(Direction::Down, 5); // row 8
    r.act(ActionType::Paste);
    CHECK(r.step(0, 8).note == 48);
    CHECK(r.step(0, 11).note == 51);
    CHECK(r.step(0, 8).instrument == kEmpty); // only the note column was copied
    CHECK(r.step(0, 8).cmd == kCmdNone);
    CHECK(r.step(0, 9).instrument == 0x01);
    CHECK(r.shell.phraseScreen().selection().status == "PASTED 4 ROWS");

    r.move(Direction::Down, 6); // row 14: only 2 rows fit
    r.act(ActionType::Paste);
    CHECK(r.step(0, 15).note == 49);
    CHECK(r.shell.phraseScreen().selection().status == "PASTED 2 ROWS");
}

TEST_CASE("phrase: cut clears the block; SELECT+B twice takes everything; leaving ends a selection")
{
    Rig r(AppShell::Phrase);
    r.put(0, 0, 48, kCmdArpeggio, 0x37);
    r.put(0, 1, 50, kCmdArpeggio, 0x47);
    r.act(ActionType::PageJump, Direction::Right); // CMD value
    r.act(ActionType::SelectionStart);
    r.move(Direction::Left); // the CMD code: same group
    r.move(Direction::Down);
    r.act(ActionType::Cut);
    CHECK(r.step(0, 0).cmd == kCmdNone);
    CHECK(r.step(0, 1).cmd == kCmdNone);
    CHECK(r.step(0, 0).note == 48);

    r.act(ActionType::SelectionStart);
    r.act(ActionType::SelectionStart); // everything
    r.act(ActionType::Back);
    r.act(ActionType::NextItem); // phrase 01
    r.act(ActionType::PageJump, Direction::Up); // row 0: a paste starts at the cursor row
    r.act(ActionType::Paste);
    CHECK(r.doc.song().phrases[1] == r.doc.song().phrases[0]);

    r.act(ActionType::SelectionStart);
    r.act(ActionType::NavScreen, Direction::Left);
    r.act(ActionType::NavScreen, Direction::Right);
    CHECK_FALSE(r.shell.phraseScreen().selection().active);

    r.act(ActionType::SelectionStart);
    const auto before = r.doc.editsMade();
    r.act(ActionType::Confirm); // ends the selection, edits nothing
    CHECK_FALSE(r.shell.phraseScreen().selection().active);
    CHECK(r.doc.editsMade() == before);
}

TEST_CASE("chain: clone gives the step its own copy of the phrase")
{
    Rig r(AppShell::Chain);
    r.put(0, 0, 48);
    REQUIRE(r.doc.edit(setChainStep(r.doc.song(), 0, 0, ChainStep{0x00, 3})));
    REQUIRE(r.doc.edit(setChainStep(r.doc.song(), 0, 1, ChainStep{0x00, 0})));
    r.act(ActionType::Clone, Direction::Right);
    const Chain& c = r.doc.song().chains[0];
    CHECK(c.steps[0].phrase == 0x01);
    CHECK(c.steps[0].transpose == 3);
    CHECK(c.steps[1].phrase == 0x00);
    CHECK(r.doc.song().phrases[1] == r.doc.song().phrases[0]);
    CHECK(r.shell.chainScreen().selection().status == "PHRASE 00 CLONED TO 01");

    // Copy both steps' transposes and paste them on rows 4-5.
    r.move(Direction::Right);
    r.act(ActionType::SelectionStart);
    r.move(Direction::Down);
    r.act(ActionType::Back);
    r.move(Direction::Down, 3);
    r.act(ActionType::Paste);
    CHECK(c.steps[4].transpose == 3);
    CHECK(c.steps[4].phrase == kEmpty);
}

TEST_CASE("song: blocks paste from the cursor track; deep and shallow clones")
{
    Rig r(AppShell::Song);
    REQUIRE(r.doc.edit(setSongCell(r.doc.song(), 0, 0, 0x00)));
    REQUIRE(r.doc.edit(setSongCell(r.doc.song(), 0, 1, 0x01)));
    REQUIRE(r.doc.edit(setSongCell(r.doc.song(), 1, 0, 0x02)));
    r.act(ActionType::SelectionStart);
    r.move(Direction::Right);
    r.move(Direction::Down);
    r.act(ActionType::Back);     // rows 0-1, tracks 1-2
    r.move(Direction::Right, 3); // track 5
    r.move(Direction::Down, 3);  // row 4
    r.act(ActionType::Paste);
    auto cell = [&](int row, int t) {
        return r.doc.song().rows[static_cast<std::size_t>(row)].chain[static_cast<std::size_t>(t)];
    };
    CHECK(cell(4, 4) == 0x00);
    CHECK(cell(4, 5) == 0x01);
    CHECK(cell(5, 4) == 0x02);
    CHECK(cell(5, 5) == kEmpty);

    // Chain 00 plays phrase 00 twice and phrase 01 once.
    r.put(0, 0, 48);
    r.put(1, 0, 50);
    REQUIRE(r.doc.edit(setChainStep(r.doc.song(), 0, 0, ChainStep{0x00, 0})));
    REQUIRE(r.doc.edit(setChainStep(r.doc.song(), 0, 1, ChainStep{0x01, 0})));
    REQUIRE(r.doc.edit(setChainStep(r.doc.song(), 0, 2, ChainStep{0x00, 5})));

    Rig d(AppShell::Song);
    d.doc.replaceSong(r.doc.song());
    d.act(ActionType::Clone, Direction::Right); // deep, on row 0 track 1 (chain 00)
    const std::uint8_t nc = d.doc.song().rows[0].chain[0];
    CHECK(nc == 0x03); // 00-02 are in use
    const Chain& c = d.doc.song().chains[nc];
    CHECK(c.steps[0].phrase == c.steps[2].phrase); // one source phrase, one copy
    CHECK(c.steps[0].phrase != 0x00);
    CHECK(c.steps[1].phrase != 0x01);
    CHECK(c.steps[2].transpose == 5);
    CHECK(d.doc.song().phrases[c.steps[0].phrase] == d.doc.song().phrases[0]);
    CHECK(d.doc.song().phrases[c.steps[1].phrase] == d.doc.song().phrases[1]);

    Rig s(AppShell::Song);
    s.doc.replaceSong(r.doc.song());
    s.act(ActionType::Clone, Direction::Left); // shallow
    CHECK(s.doc.song().rows[0].chain[0] == 0x03);
    CHECK(s.doc.song().chains[3] == s.doc.song().chains[0]);
}

TEST_CASE("table: copy every row and paste into another table")
{
    Rig r(AppShell::Table);
    REQUIRE(r.doc.edit(setTableStep(r.doc.song(), 0, 0, TableStep{0x80, kStepHasVolume, 7, kEmpty, 0, kCmdNone, 0, 0})));
    r.act(ActionType::SelectionStart);
    r.act(ActionType::SelectionStart);
    r.act(ActionType::Back);
    r.act(ActionType::NextItem);
    r.act(ActionType::Paste);
    CHECK(r.doc.song().tables[1] == r.doc.song().tables[0]);
}

// --- M2.7: File screen --------------------------------------------------------------

namespace {

struct FolderStore : ProjectStore {
    std::vector<std::string> imports; // "folder|file|slot"
    StoreResult save(int) override { return {}; }
    StoreResult load(int) override { return {}; }
    StoreResult newProject() override { return {}; }
    bool exists(int) const override { return false; }
    bool modified() const override { return false; }
    int currentSlot() const override { return -1; }
    std::string samplesFolder() const override { return "/lib"; }
    bool listFolder(const std::string& folder, std::vector<FileEntry>& out) const override
    {
        out.clear();
        if (folder == "/lib") {
            out = {{"drums", true, 0}, {"bass.wav", false, 2048}};
        } else {
            out = {{"kick.wav", false, 100}};
        }
        return true;
    }
    StoreResult importSample(const std::string& folder, const std::string& file, int slot) override
    {
        imports.push_back(folder + "|" + file + "|" + std::to_string(slot));
        return {true, "IMPORTED"};
    }
};

} // namespace

TEST_CASE("file: SELECT+Up from a Sample instrument; open folders, go back, import into it (decision 0054)")
{
    Rig r(AppShell::Phrase);
    FolderStore store;
    r.ctx.store = &store;
    r.put(0, 0, 48); // instrument 01 (SNARE, slot 01)
    r.act(ActionType::NavScreen, Direction::Up);
    CHECK(r.shell.screen() == AppShell::PhraseFx); // above Phrase: its functions, not files (decision 0060)
    r.act(ActionType::NavScreen, Direction::Down);
    REQUIRE(r.shell.screen() == AppShell::Phrase);
    r.act(ActionType::NavScreen, Direction::Right); // the cursor's instrument: 01, a Sample
    REQUIRE(r.shell.screen() == AppShell::Instrument);
    r.act(ActionType::NavScreen, Direction::Up);
    REQUIRE(r.shell.screen() == AppShell::File);
    FileScreen& f = r.shell.fileScreen();
    CHECK(f.folder() == "/lib");
    CHECK(f.instrument() == 0x01);
    CHECK(f.targetSlot(r.doc.song()) == 0x01);

    r.move(Direction::Down); // ".." is row 0, drums/ row 1
    r.act(ActionType::Confirm);
    CHECK(f.folder() != "/lib"); // inside drums
    r.act(ActionType::Back);
    CHECK(f.folder() == "/lib");

    r.move(Direction::Down, 2); // bass.wav
    r.act(ActionType::Confirm);
    REQUIRE(store.imports.size() == 1);
    CHECK(store.imports[0] == "/lib|bass.wav|1");

    // An empty instrument imports into its own slot number and becomes a Sample instrument.
    r.act(ActionType::NextItem, Direction::Up, 8); // instrument 09
    CHECK(f.targetSlot(r.doc.song()) == 0x09);
    r.act(ActionType::Confirm);
    CHECK(store.imports.back() == "/lib|bass.wav|9");
    const Instrument& inst = r.doc.song().instruments[9];
    CHECK(inst.type == InstrumentType::Sample);
    CHECK(std::string(inst.name.data(), 4) == "BASS");

    r.act(ActionType::NavScreen, Direction::Down); // back to the instrument L/R chose
    CHECK(r.shell.screen() == AppShell::Instrument);
    CHECK(r.shell.instrumentScreen().instrument() == 9);

    // A chip instrument has no File screen above it, but its VOICE screen (decision 0072).
    REQUIRE(r.doc.edit(setInstrumentType(r.doc.song(), 9, InstrumentType::Pulse)));
    r.act(ActionType::NavScreen, Direction::Up);
    CHECK(r.shell.screen() == AppShell::Voice);
}

TEST_CASE("file: importing into a chip instrument keeps its settings and name, like a type change")
{
    Rig r(AppShell::Phrase);
    FolderStore store;
    r.ctx.store = &store;
    Instrument lead{};
    lead.type = InstrumentType::Pulse;
    engine::ChipParams cp;
    cp.shape = 0x40;
    cp.volume = 0x90;
    engine::writeChipParams(lead, cp);
    const std::string_view name = "LEAD";
    std::copy(name.begin(), name.end(), lead.name.begin());
    REQUIRE(r.doc.edit(setInstrument(r.doc.song(), 9, lead)));
    r.put(0, 0, 48); // instrument 01, a Sample: its File screen, then R to instrument 09
    r.act(ActionType::NavScreen, Direction::Right);
    r.act(ActionType::NavScreen, Direction::Up);
    REQUIRE(r.shell.screen() == AppShell::File);
    r.act(ActionType::NextItem, Direction::Up, 8);
    REQUIRE(r.shell.fileScreen().instrument() == 9);
    r.move(Direction::Down, 2); // bass.wav
    r.act(ActionType::Confirm);
    REQUIRE(store.imports.size() == 1);
    const Instrument& now = r.doc.song().instruments[9];
    CHECK(now.type == InstrumentType::Sample);
    CHECK(engine::readSampleParams(now).sampleSlot == 9);
    CHECK(std::string(now.name.data(), 4) == "LEAD"); // its own name kept
    Instrument back = now; // switched back to PULSE, as TYPE would: the settings waited in their bytes
    back.type = InstrumentType::Pulse;
    CHECK(engine::readChipParams(back).shape == 0x40);
    CHECK(engine::readChipParams(back).volume == 0x90);
}

TEST_CASE("the command chooser stays inside the centre panel")
{
    using namespace layout;
    Framebuffer fb;
    fb.clear(Colour::Void);
    drawCommandChooser(fb, 0x01, kRows - 1);
    int outside = 0;
    for (int y = 0; y < kScreenH; ++y) {
        for (int x = kCentre.right(); x < kScreenW; ++x) {
            outside += fb.pixels()[static_cast<std::size_t>(y * kScreenW + x)] != static_cast<std::uint8_t>(Colour::Void) ? 1 : 0;
        }
    }
    CHECK(outside == 0);
}

TEST_CASE("screenshot: the chord asks once, drops the selection it began, and the menu takes every action (decision 0058)")
{
    Rig r(AppShell::Phrase);
    r.put(0, 0, 0x30);
    const Song before = r.doc.song();

    // SELECT+B began a selection on the way to the chord; the shot drops it.
    r.act(ActionType::SelectionStart);
    REQUIRE(r.shell.phraseScreen().selection().active);
    r.act(ActionType::Screenshot);
    CHECK_FALSE(r.shell.phraseScreen().selection().active);
    CHECK(r.shell.takeShotRequest());
    CHECK_FALSE(r.shell.takeShotRequest()); // once
    CHECK_FALSE(r.shell.shotMenuOpen());    // the app opens it, after capturing the frame

    // The menu: Down to COPY, Up back to SAVE; nothing reaches the screen underneath.
    r.shell.openShotMenu();
    REQUIRE(r.shell.shotMenuOpen());
    CHECK(r.shell.shotCursor() == 0);
    const int row = r.shell.phraseScreen().row();
    r.move(Direction::Down);
    CHECK(r.shell.shotCursor() == 1);
    CHECK(r.shell.phraseScreen().row() == row);
    r.act(ActionType::Cut); // B+A under the menu: no edit
    r.act(ActionType::PlayStop);
    r.move(Direction::Up);
    CHECK(r.shell.shotCursor() == 0);
    CHECK(r.shell.takeShotChoice() == AppShell::ShotChoice::None);
    r.move(Direction::Down);
    r.act(ActionType::Confirm); // A: COPY, and the menu closes
    CHECK_FALSE(r.shell.shotMenuOpen());
    CHECK(r.shell.takeShotChoice() == AppShell::ShotChoice::Copy);
    CHECK(r.shell.takeShotChoice() == AppShell::ShotChoice::None);
    r.shell.shotDone("COPIED");

    // B cancels: no choice.
    r.shell.openShotMenu();
    r.act(ActionType::Back);
    CHECK_FALSE(r.shell.shotMenuOpen());
    CHECK(r.shell.takeShotChoice() == AppShell::ShotChoice::None);
    // A on SAVE.
    r.shell.openShotMenu();
    r.act(ActionType::Confirm);
    CHECK(r.shell.takeShotChoice() == AppShell::ShotChoice::Save);

    CHECK(r.doc.song() == before); // a screenshot never edits the song
    r.move(Direction::Down);       // and with the menu closed the screen moves again
    CHECK(r.shell.phraseScreen().row() == row + 1);
}

TEST_CASE("mini-map: off the main row it lights where you came from and dims what is out of reach (decisions 0059, 0061)")
{
    Rig r(AppShell::Song);
    auto at = [&](int row, int col) { return r.shell.miniMap(r.ctx).cells[static_cast<std::size_t>(row)][static_cast<std::size_t>(col)]; };

    // On Song: the main row reachable, Song lit, PROJECT above and MIXER below it.
    CHECK(at(1, 0).glyph == 'S');
    CHECK(at(1, 0).colour == Colour::Title);
    CHECK(at(1, 3).colour == Colour::Label);
    CHECK(at(0, 0).glyph == 'P');
    CHECK(at(2, 0).glyph == 'M');
    CHECK(at(0, 1).glyph == 0);
    CHECK(at(2, 1).glyph == 0);

    // On History: S where the path began (grey), HISTORY here (white), the rest of the top
    // row reachable; the rest of the main row out of reach.
    r.act(ActionType::NavScreen, Direction::Up);
    r.act(ActionType::NavScreen, Direction::Right);
    r.act(ActionType::NavScreen, Direction::Right);
    REQUIRE(r.shell.screen() == AppShell::History);
    CHECK(at(1, 0).colour == Colour::Text);
    for (int c = 1; c < 5; ++c) {
        CHECK(at(1, c).colour == Colour::Empty);
    }
    CHECK(at(0, 0).colour == Colour::Label);
    CHECK(at(0, 1).colour == Colour::Label);
    CHECK(at(0, 2).glyph == 'H');
    CHECK(at(0, 2).colour == Colour::Value);
    CHECK(at(2, 0).glyph == 0); // the bottom row is not on the way

    // Back on Song, the map shows where SELECT+Up returns: HISTORY, in its own cell.
    r.act(ActionType::NavScreen, Direction::Down);
    REQUIRE(r.shell.screen() == AppShell::Song);
    CHECK(at(0, 2).glyph == 'H');
    CHECK(at(0, 2).colour == Colour::Label);
    CHECK(at(0, 0).glyph == 0);

    // Below: Song -> Mixer lights S (grey) and M (white), the Rack beside it reachable.
    r.act(ActionType::NavScreen, Direction::Down);
    REQUIRE(r.shell.screen() == AppShell::Mixer);
    CHECK(at(1, 0).colour == Colour::Text);
    CHECK(at(1, 2).colour == Colour::Empty);
    CHECK(at(2, 0).glyph == 'M');
    CHECK(at(2, 0).colour == Colour::Value);
    CHECK(at(2, 1).glyph == 'R');
    CHECK(at(2, 1).colour == Colour::Label);
    CHECK(at(0, 0).glyph == 0);
    // Mixer -> Rack: R here, under Chain where Groove sits on Chain's own path.
    r.act(ActionType::NavScreen, Direction::Right);
    REQUIRE(r.shell.screen() == AppShell::Rack);
    CHECK(at(1, 0).colour == Colour::Text);
    CHECK(at(2, 0).colour == Colour::Label);
    CHECK(at(2, 1).glyph == 'R');
    CHECK(at(2, 1).colour == Colour::Value);
    // Song remembers the Rack for SELECT+Down.
    r.act(ActionType::NavScreen, Direction::Up);
    REQUIRE(r.shell.screen() == AppShell::Song);
    CHECK(at(2, 1).glyph == 'R');
    CHECK(at(2, 0).glyph == 0);
}

TEST_CASE("the top and bottom rows: out of the row goes straight to Song, and Song returns to where you were (decision 0061)")
{
    Rig r(AppShell::Song);
    auto nav = [&](Direction d) { r.act(ActionType::NavScreen, d); };

    // Top row: SELECT+Down from any of its screens goes to Song, never to the screen below.
    nav(Direction::Up);
    REQUIRE(r.shell.screen() == AppShell::Project);
    nav(Direction::Right);
    REQUIRE(r.shell.screen() == AppShell::Settings);
    nav(Direction::Down);
    CHECK(r.shell.screen() == AppShell::Song);
    nav(Direction::Up); // back to Settings, the last one
    CHECK(r.shell.screen() == AppShell::Settings);
    nav(Direction::Right);
    REQUIRE(r.shell.screen() == AppShell::History);
    nav(Direction::Down);
    CHECK(r.shell.screen() == AppShell::Song);
    nav(Direction::Up);
    CHECK(r.shell.screen() == AppShell::History);
    nav(Direction::Left);
    nav(Direction::Left);
    REQUIRE(r.shell.screen() == AppShell::Project);
    nav(Direction::Down);
    nav(Direction::Up);
    CHECK(r.shell.screen() == AppShell::Project);
    nav(Direction::Down);

    // Bottom row: Mixer, then Right to the Rack of the track under the cursor.
    nav(Direction::Down);
    REQUIRE(r.shell.screen() == AppShell::Mixer);
    r.move(Direction::Right, 4); // track 5's VOLUME
    REQUIRE(r.shell.mixerScreen().cell().track == 4);
    nav(Direction::Right);
    REQUIRE(r.shell.screen() == AppShell::Rack);
    CHECK(r.shell.rackScreen().track() == 4);
    nav(Direction::Left);
    CHECK(r.shell.screen() == AppShell::Mixer);
    nav(Direction::Right);
    nav(Direction::Up); // straight to Song, not through the Mixer
    CHECK(r.shell.screen() == AppShell::Song);
    nav(Direction::Down); // back to the Rack, same track
    CHECK(r.shell.screen() == AppShell::Rack);
    CHECK(r.shell.rackScreen().track() == 4);
    nav(Direction::Left);
    nav(Direction::Up);
    nav(Direction::Down);
    CHECK(r.shell.screen() == AppShell::Mixer);

    // Below Phrase is the Groove now, not the Rack (decision 0062).
    r.shell.setScreen(AppShell::Phrase);
    nav(Direction::Down);
    CHECK(r.shell.screen() == AppShell::Groove);
}

TEST_CASE("phrase functions: above Phrase; length, beats, the phrase's CMD and transpose, each undoable (decision 0060)")
{
    Rig r(AppShell::Phrase);
    r.put(0, 0, 48);
    r.put(0, 4, 55);
    r.act(ActionType::NavScreen, Direction::Up);
    REQUIRE(r.shell.screen() == AppShell::PhraseFx);
    PhraseFunctionsScreen& f = r.shell.phraseFunctionsScreen();
    CHECK(f.phrase() == 0);
    auto settings = [&] { return r.doc.song().phraseSettings[0]; };

    // LENGTH: A+Left 1, A+Down 4; B+A back to 16.
    r.act(ActionType::ValueChange, Direction::Left);
    CHECK(settings().steps() == 15);
    r.act(ActionType::ValueChange, Direction::Down);
    CHECK(settings().steps() == 11);
    r.act(ActionType::Cut);
    CHECK(settings().steps() == 16);
    r.act(ActionType::ValueChange, Direction::Down, 3);
    CHECK(settings().steps() == 4);

    // BEATS.
    r.move(Direction::Down);
    CHECK(f.field() == PhraseFunctionsScreen::Beat);
    r.act(ActionType::ValueChange, Direction::Left);
    CHECK(settings().beatRows() == 3);

    // CMD: A inserts one, A+Right picks the next, Right to its value, A+Up +16; B+A on the code clears.
    r.move(Direction::Down);
    CHECK(f.field() == PhraseFunctionsScreen::CmdId);
    r.act(ActionType::Confirm);
    CHECK(settings().cmd == kCommands[0].id);
    r.act(ActionType::ValueChange, Direction::Right);
    CHECK(settings().cmd == kCommands[1].id);
    r.move(Direction::Right);
    r.act(ActionType::ValueChange, Direction::Up);
    CHECK(settings().cmdValue == 0x10);
    r.move(Direction::Left);
    r.act(ActionType::Cut);
    CHECK(settings().cmd == kCmdNone);

    // TRANSPOSE: every note, one undo step per press; refused past B-9.
    r.move(Direction::Down);
    CHECK(f.field() == PhraseFunctionsScreen::Transpose);
    r.act(ActionType::ValueChange, Direction::Right);
    CHECK(r.step(0, 0).note == 49);
    CHECK(r.step(0, 4).note == 56);
    CHECK(r.step(0, 1).note == kNoteEmpty); // empty steps stay empty
    r.act(ActionType::ValueChange, Direction::Up);
    CHECK(r.step(0, 0).note == 61);
    r.act(ActionType::Undo);
    CHECK(r.step(0, 0).note == 49);
    CHECK(r.step(0, 4).note == 56);
    for (int i = 0; i < 10; ++i) {
        r.act(ActionType::ValueChange, Direction::Up);
    }
    CHECK(r.step(0, 4).note == 56 + 12 * 5); // G-9 + 12 would leave the range: stopped there
    CHECK_FALSE(f.message().empty());

    // L/R: another phrase; SELECT+Down opens it on the Phrase screen.
    r.act(ActionType::NextItem);
    CHECK(f.phrase() == 1);
    r.act(ActionType::NavScreen, Direction::Down);
    CHECK(r.shell.screen() == AppShell::Phrase);
    CHECK(r.shell.phraseScreen().phrase() == 1);

    // The mini-map: X above P from the Phrase screen; on it, P grey and X white.
    CHECK(r.shell.miniMap(r.ctx).cells[0][2].glyph == 'X');
    r.act(ActionType::NavScreen, Direction::Up);
    CHECK(r.shell.miniMap(r.ctx).cells[0][2].colour == Colour::Value);
    CHECK(r.shell.miniMap(r.ctx).cells[1][2].colour == Colour::Text);
}

TEST_CASE("review fixes: a phrase with settings of its own is not free; Undo clears a PASTED line")
{
    auto s = std::make_unique<Song>();
    s->phraseSettings[0].length = 8; // empty steps, but LENGTH 8
    CHECK(firstFreePhrase(*s) == 1);
    s->phraseSettings[0].length = 16; // 16 is what 0 means: plain again
    CHECK(s->phraseSettings[0].plain());
    CHECK(firstFreePhrase(*s) == 0);

    Rig r(AppShell::Song);
    REQUIRE(r.doc.edit(setSongCell(r.doc.song(), 0, 0, 0x00)));
    r.act(ActionType::SelectionStart);
    r.act(ActionType::Back); // copy row 0
    r.move(Direction::Down, 2);
    r.act(ActionType::Paste);
    REQUIRE_FALSE(r.shell.songScreen().status().empty());
    r.act(ActionType::Undo);
    CHECK(r.shell.songScreen().status().empty());
}

TEST_CASE("file: Undo clears the IMPORTED line; a chip instrument made with an empty name has none")
{
    Rig r(AppShell::Phrase);
    FolderStore store;
    r.ctx.store = &store;
    r.put(0, 0, 48); // instrument 01, a Sample
    r.act(ActionType::NavScreen, Direction::Right);
    r.act(ActionType::NavScreen, Direction::Up);
    REQUIRE(r.shell.screen() == AppShell::File);
    FileScreen& f = r.shell.fileScreen();
    r.move(Direction::Down, 2); // bass.wav
    r.act(ActionType::Confirm);
    REQUIRE(store.imports.size() == 1);
    REQUIRE_FALSE(f.message().empty());
    r.act(ActionType::Undo);
    CHECK(f.message().empty());

    CHECK(engine::makeChipInstrument(InstrumentType::Pulse, std::string_view{}).name[0] == '\0');
}
