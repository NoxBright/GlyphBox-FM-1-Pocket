// M1.6a: the Phrase screen, driven through the shell with controller actions.

#include "tracker/engine/document.hpp"
#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/note.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/shell/app_shell.hpp"
#include "tracker/ui/shell/panels.hpp"

#include <doctest.h>

#include <algorithm>
#include <vector>

using namespace tracker;
using namespace tracker::ui;
using namespace tracker::engine::model;

namespace {

struct Recorder : Transport {
    std::vector<int> songs;
    std::vector<std::pair<int, int>> phrases;
    int stops = 0;
    void playSong(int row) override { songs.push_back(row); }
    void playPhrase(int track, int phrase) override { phrases.emplace_back(track, phrase); }
    void stop() override { ++stops; }
};

// A shell on the Phrase screen of a new project (starter kit instruments).
struct Rig {
    engine::Document doc;
    Recorder transport;
    Telemetry telemetry;
    ScreenContext ctx{doc, transport, telemetry};
    AppShell shell;

    Rig()
    {
        for (const EditOp& op : engine::starterProjectEdits(doc.song())) {
            REQUIRE(doc.edit(op));
        }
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
    void a() { act(ActionType::Confirm); }
    void cut() { act(ActionType::Cut); }

    const PhraseStep& step(int phrase, int row) const
    {
        return doc.song().phrases[static_cast<std::size_t>(phrase)].steps[static_cast<std::size_t>(row)];
    }
    PhraseScreen& phrase() { return shell.phraseScreen(); }
};

} // namespace

TEST_CASE("holding A on a CMD code shows the command chooser; letting go hides it (M5.D2)")
{
    Rig r;
    r.move(Direction::Right, 5); // the CMD code
    REQUIRE(r.phrase().field() == PhraseScreen::CmdId);
    r.a(); // inserts the last command used
    REQUIRE(r.step(0, 0).cmd != kCmdNone);
    Framebuffer plain;
    r.shell.draw(plain, r.ctx);
    r.ctx.held = padBit(PadButton::A);
    Framebuffer chooser;
    r.shell.draw(chooser, r.ctx);
    // The list sits right of the grid (from column 24) and changes those pixels.
    int differ = 0;
    for (int y = 0; y < Framebuffer::kHeight; ++y) {
        for (int x = layout::cellX(24); x < layout::cellX(39); ++x) {
            differ += plain.at(x, y) != chooser.at(x, y) ? 1 : 0;
        }
    }
    CHECK(differ > 100);
    r.ctx.held = 0;
    Framebuffer again;
    r.shell.draw(again, r.ctx);
    int same = 0;
    for (int y = 0; y < Framebuffer::kHeight; ++y) {
        for (int x = 0; x < Framebuffer::kWidth; ++x) {
            same += plain.at(x, y) == again.at(x, y) ? 1 : 0;
        }
    }
    CHECK(same == Framebuffer::kWidth * Framebuffer::kHeight);
}

TEST_CASE("groove normalise keeps the feel and makes the cycle as long as plain 6-tick steps (M5.D6)")
{
    const auto norm = [](std::initializer_list<int> ticks) {
        Groove g;
        int i = 0;
        for (int t : ticks) {
            g.ticks[static_cast<std::size_t>(i++)] = static_cast<std::uint8_t>(t);
        }
        const auto out = normalisedGroove(g);
        return std::vector<int>(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(ticks.size()));
    };
    CHECK(norm({9, 4}) == std::vector<int>{8, 4});    // 13 ticks for 2 steps: 12, the swing kept
    CHECK(norm({12, 12}) == std::vector<int>{6, 6});  // double time: back to plain 16ths
    CHECK(norm({8, 4}) == std::vector<int>{8, 4});    // already 6 a step: unchanged
    CHECK(norm({3}) == std::vector<int>{6});
    CHECK(norm({1, 1, 30}) == std::vector<int>{1, 1, 16}); // no step below 1 tick
    CHECK(norm({}).empty());

    // On the Groove screen it is SELECT + A, and one undo step.
    Rig r;
    REQUIRE(r.doc.edit(setGrooveTicks(r.doc.song(), 0, 0, 9)));
    REQUIRE(r.doc.edit(setGrooveTicks(r.doc.song(), 0, 1, 4)));
    r.shell.setScreen(AppShell::Groove);
    const std::size_t steps = r.doc.undoSteps();
    r.act(ActionType::Paste);
    CHECK(r.doc.song().grooves[0].ticks[0] == 8);
    CHECK(r.doc.song().grooves[0].ticks[1] == 4);
    CHECK(r.doc.undoSteps() == steps + 1);
}

TEST_CASE("A on an empty note inserts C-4 with the last instrument")
{
    Rig r;
    r.a();
    CHECK(r.step(0, 0).note == 48);
    CHECK(r.step(0, 0).instrument == 0x00);
    CHECK(r.doc.editsMade() > 0);
}

TEST_CASE("A + Left/Right changes a note by a semitone, Up/Down by an octave")
{
    Rig r;
    r.a();
    r.value(Direction::Right);
    CHECK(noteText(r.step(0, 0).note).view() == "C#4");
    r.value(Direction::Up);
    CHECK(noteText(r.step(0, 0).note).view() == "C#5");
    r.value(Direction::Down, 2);
    CHECK(noteText(r.step(0, 0).note).view() == "C#3");
    r.value(Direction::Left, 2);
    CHECK(noteText(r.step(0, 0).note).view() == "B-2");
}

TEST_CASE("below C-0 is OFF, and up from OFF is C-0")
{
    Rig r;
    r.a();
    r.value(Direction::Down, 5); // C-4 down five octaves: past C-0
    CHECK(r.step(0, 0).note == kNoteOff);
    r.value(Direction::Right);
    CHECK(r.step(0, 0).note == 0);
}

TEST_CASE("the next insert remembers the last note and instrument used")
{
    Rig r;
    r.a();
    r.value(Direction::Right, 7); // G-4
    r.move(Direction::Right);     // instrument field
    r.value(Direction::Right, 3); // instrument 03
    r.move(Direction::Left);
    r.move(Direction::Down);
    r.a();
    CHECK(noteText(r.step(0, 1).note).view() == "G-4");
    CHECK(r.step(0, 1).instrument == 0x03);
}

TEST_CASE("B + A clears the note and its instrument; other fields clear alone")
{
    Rig r;
    r.a();
    r.move(Direction::Right, 2); // volume
    r.a();
    CHECK((r.step(0, 0).flags & kStepHasVolume) != 0);
    CHECK(r.step(0, 0).volume == 0xC0);
    r.cut();
    CHECK((r.step(0, 0).flags & kStepHasVolume) == 0);
    CHECK(r.step(0, 0).note == 48); // the note stays

    r.move(Direction::Left, 2);
    r.cut();
    CHECK(r.step(0, 0).note == kNoteEmpty);
    CHECK(r.step(0, 0).instrument == kEmpty);
}

TEST_CASE("FX: insert, step the slot.param address and the value")
{
    Rig r;
    r.move(Direction::Right, 3); // FX address
    r.a();
    CHECK(r.step(0, 0).fxAddress == 0x00);
    r.value(Direction::Up);      // +16: slot 1
    r.value(Direction::Right, 2); // param 2
    CHECK(r.step(0, 0).fxAddress == 0x12);
    r.value(Direction::Up, 20);  // clamped at the last valid address
    CHECK(r.step(0, 0).fxAddress == 0xBF); // the master, parameter F (M3.5)
    r.move(Direction::Right);    // FX value
    r.value(Direction::Up, 5);
    CHECK(r.step(0, 0).fxValue == 0x50);
    r.cut();
    CHECK(r.step(0, 0).fxAddress == kEmpty);
}

TEST_CASE("cursor moves clamp; B + D-pad jumps; L/R change phrase")
{
    Rig r;
    r.move(Direction::Up);
    CHECK(r.phrase().row() == 0);
    r.move(Direction::Down, 30);
    CHECK(r.phrase().row() == 15);
    r.act(ActionType::PageJump, Direction::Up);
    CHECK(r.phrase().row() == 11);
    r.act(ActionType::PageJump, Direction::Right);
    CHECK(r.phrase().field() == PhraseScreen::CmdValue);
    r.act(ActionType::NextItem);
    r.act(ActionType::NextItem);
    CHECK(r.phrase().phrase() == 2);
    r.act(ActionType::PrevItem, Direction::Up, 5);
    CHECK(r.phrase().phrase() == 0);
}

TEST_CASE("value changes on an empty field do nothing")
{
    Rig r;
    const auto before = r.doc.editsMade();
    r.value(Direction::Right);
    r.value(Direction::Up);
    CHECK(r.doc.editsMade() == before);
    CHECK(r.step(0, 0).note == kNoteEmpty);
}

TEST_CASE("START previews the phrase on track 1, and stops while playing")
{
    Rig r;
    r.act(ActionType::NextItem); // phrase 01
    r.act(ActionType::PlayStop);
    REQUIRE(r.transport.phrases.size() == 1);
    CHECK(r.transport.phrases[0] == std::pair<int, int>{0, 1});

    r.telemetry.tracks[0].playing = true;
    r.act(ActionType::PlayStop);
    CHECK(r.transport.stops == 1);
}

TEST_CASE("SELECT + Left/Right moves along the screen map")
{
    Rig r;
    CHECK(r.shell.screen() == AppShell::Phrase);
    r.act(ActionType::NavScreen, Direction::Left);
    CHECK(r.shell.screen() == AppShell::Chain);
    r.act(ActionType::NavScreen, Direction::Left, 5);
    CHECK(r.shell.screen() == AppShell::Song);
    r.act(ActionType::NavScreen, Direction::Right, 9);
    CHECK(r.shell.screen() == AppShell::Table);
}

TEST_CASE("the phrase screen draws play markers from telemetry and uses only colour roles")
{
    Rig r;
    r.a();
    Framebuffer fb;
    r.shell.draw(fb, r.ctx);
    auto count = [&](Colour c) {
        const auto px = fb.pixels();
        return std::count(px.begin(), px.end(), index(c));
    };
    CHECK(count(Colour::Play) == 0);
    CHECK(std::all_of(fb.pixels().begin(), fb.pixels().end(), [](std::uint8_t i) { return i < kColourRoleCount; }));

    r.telemetry.tracks[0].playing = true;
    r.telemetry.tracks[0].phrase = 0;
    r.telemetry.tracks[0].phraseStep = 5;
    r.telemetry.tracks[0].note = 48;
    r.shell.draw(fb, r.ctx);
    CHECK(count(Colour::Play) > 0);
}

// --- M2.1: CMD column ---------------------------------------------------------------

TEST_CASE("CMD: A inserts the last command; A + Left/Right steps through the table in code order")
{
    Rig r;
    r.act(ActionType::PageJump, Direction::Right); // CMD value
    r.move(Direction::Left);                       // CMD code
    REQUIRE(r.phrase().field() == PhraseScreen::CmdId);
    r.a();
    CHECK(r.step(0, 0).cmd == kCmdArpeggio);
    r.value(Direction::Right);
    CHECK(r.step(0, 0).cmd == kCmdBeatRepeat); // 0A -> 0B
    r.value(Direction::Up);                    // 4 entries on: 0I
    CHECK(r.step(0, 0).cmd == kCmdFadeIn);
    r.value(Direction::Up, 10);
    CHECK(r.step(0, 0).cmd == kCmdTempo); // last code, ZT
    r.value(Direction::Left, 30);
    CHECK(r.step(0, 0).cmd == kCmdArpeggio);
    r.move(Direction::Right);
    r.value(Direction::Up);
    r.value(Direction::Right, 2);
    CHECK(r.step(0, 0).cmdValue == 0x12);
    r.move(Direction::Down);
    r.a(); // the next step gets the same command and value
    CHECK(r.step(0, 1).cmd == kCmdArpeggio);
    CHECK(r.step(0, 1).cmdValue == 0x12);
}

// --- M2.2: Table screen ---------------------------------------------------------------

namespace {

struct TableRecorder : Recorder {
    std::vector<std::vector<int>> tables; // track, instrument, note, table
    void playTable(int track, int instrument, int note, int table) override
    {
        tables.push_back({track, instrument, note, table});
    }
};

} // namespace

TEST_CASE("table: a 0Z step opens its table via the Instrument screen; START auditions it")
{
    engine::Document doc;
    for (const EditOp& op : engine::starterProjectEdits(doc.song())) {
        REQUIRE(doc.edit(op));
    }
    PhraseStep p;
    p.note = 48;
    p.instrument = 0x03; // BASS, root C-3
    p.cmd = kCmdTable;
    p.cmdValue = 0x05;
    REQUIRE(doc.edit(setPhraseStep(doc.song(), 0, 0, p)));
    TableRecorder transport;
    Telemetry telemetry;
    ScreenContext ctx{doc, transport, telemetry};
    AppShell shell;
    auto act = [&](ActionType t, Direction d) {
        ActionList l;
        l.push({t, d});
        shell.update(l, 0, ctx);
    };
    act(ActionType::NavScreen, Direction::Right); // Phrase -> Instrument 03
    act(ActionType::NavScreen, Direction::Right); // -> Table 05
    REQUIRE(shell.screen() == AppShell::Table);
    CHECK(shell.tableScreen().table() == 5);
    act(ActionType::PlayStop, Direction::Up);
    REQUIRE(transport.tables.size() == 1);
    CHECK(transport.tables[0] == std::vector<int>{0, 3, 36, 5});
    act(ActionType::NextItem, Direction::Up);
    CHECK(shell.tableScreen().table() == 6);
}

TEST_CASE("table: volume inserts, transpose steps by 1 and 12, B + A resets, CMD steps codes")
{
    Rig r;
    r.shell.setScreen(AppShell::Table);
    auto row = [&](int i) -> const TableStep& { return r.doc.song().tables[0].steps[static_cast<std::size_t>(i)]; };
    r.a();
    CHECK((row(0).flags & kStepHasVolume) != 0);
    CHECK(row(0).volume == 0xC0);
    r.value(Direction::Left);
    CHECK(row(0).volume == 0xBF);
    r.move(Direction::Right);
    r.value(Direction::Right, 2);
    CHECK(row(0).transpose == 2);
    r.value(Direction::Down);
    CHECK(row(0).transpose == -10);
    r.cut();
    CHECK(row(0).transpose == 0);
    r.act(ActionType::PageJump, Direction::Right); // CMD value
    r.move(Direction::Left);
    r.a();
    CHECK(row(0).cmd == kCmdArpeggio);
    r.value(Direction::Right);
    CHECK(row(0).cmd == kCmdBeatRepeat);
    r.move(Direction::Down);
    r.a(); // remembered from the row above
    CHECK(row(1).cmd == kCmdBeatRepeat);
    r.act(ActionType::PageJump, Direction::Down, 5);
    CHECK(r.shell.tableScreen().row() == 15);
}

// --- M2.3: Groove screen --------------------------------------------------------------

TEST_CASE("groove: SELECT+Down from Phrase and back; edit lengths; 00 ends the groove")
{
    Rig r;
    r.shell.setScreen(AppShell::Chain);
    r.act(ActionType::NavScreen, Direction::Down); // nothing below Chain any more (decision 0062)
    REQUIRE(r.shell.screen() == AppShell::Chain);
    r.shell.setScreen(AppShell::Phrase);
    r.act(ActionType::NavScreen, Direction::Down);
    REQUIRE(r.shell.screen() == AppShell::Groove);
    r.act(ActionType::NavScreen, Direction::Left); // no side neighbours
    CHECK(r.shell.screen() == AppShell::Groove);

    auto ticks = [&](int g, int i) { return r.doc.song().grooves[static_cast<std::size_t>(g)].ticks[static_cast<std::size_t>(i)]; };
    CHECK(ticks(0, 0) == 6);
    r.value(Direction::Right, 2);
    CHECK(ticks(0, 0) == 8);
    r.value(Direction::Up, 10);
    CHECK(ticks(0, 0) == GrooveScreen::kMaxTicks);
    r.value(Direction::Left, 40);
    CHECK(ticks(0, 0) == 1);
    r.move(Direction::Down);
    r.value(Direction::Right); // on 00: nothing
    CHECK(ticks(0, 1) == 0);
    r.a();                     // inserts the last length used
    CHECK(ticks(0, 1) == 1);
    r.cut();
    CHECK(ticks(0, 1) == 0);
    r.act(ActionType::NextItem);
    CHECK(r.shell.grooveScreen().groove() == 1);
    r.a();
    CHECK(ticks(1, 1) == 1);

    r.act(ActionType::NavScreen, Direction::Up);
    CHECK(r.shell.screen() == AppShell::Phrase);
}

TEST_CASE("groove normalise keeps its exact length when a step would scale past 32 ticks")
{
    for (int n : {4, 8, 16}) {
        Groove g;
        g.ticks[0] = 32; // one long step, the rest 1 tick: scaling the long one passes 32
        for (int i = 1; i < n; ++i) {
            g.ticks[static_cast<std::size_t>(i)] = 1;
        }
        const auto out = normalisedGroove(g);
        int sum = 0;
        for (int i = 0; i < n; ++i) {
            const int t = out[static_cast<std::size_t>(i)];
            CHECK(t >= 1);
            CHECK(t <= GrooveScreen::kMaxTicks);
            sum += t;
        }
        INFO("steps ", n);
        CHECK(sum == n * 6); // a whole phrase still lasts as long as plain 6-tick steps
        CHECK(*std::max_element(out.begin(), out.begin() + n) == out[0]); // the long step stays the longest
    }
}

namespace {

// The side panels, drawn alone, with this telemetry.
Framebuffer sidePanels(const Telemetry& t, PanelState st = {})
{
    Framebuffer fb;
    st.telemetry = &t;
    drawFrame(fb, st);
    return fb;
}

// How many pixels of colour `c` lie in rows `row`.. of the grid (count rows) between pixel columns x0 and x1.
int countColour(const Framebuffer& fb, Colour c, int row, int rows, int x0, int x1)
{
    using namespace layout;
    int n = 0;
    for (int y = gridY(row); y < gridY(row + rows); ++y) {
        for (int x = x0; x < x1; ++x) {
            n += static_cast<Colour>(fb.pixels()[static_cast<std::size_t>(y * kScreenW + x)]) == c ? 1 : 0;
        }
    }
    return n;
}

bool samePixels(const Framebuffer& a, const Framebuffer& b)
{
    return std::equal(a.pixels().begin(), a.pixels().end(), b.pixels().begin());
}

} // namespace

TEST_CASE("side panel: a buffer over 999 frames is not shown as 999")
{
    Telemetry t;
    t.audio.live = true;
    t.audio.bufferFrames = 999;
    const Framebuffer at999 = sidePanels(t);
    t.audio.bufferFrames = 2048;
    CHECK_FALSE(samePixels(sidePanels(t), at999));
    t.audio.bufferFrames = 1024;
    CHECK_FALSE(samePixels(sidePanels(t), sidePanels([&] { Telemetry u = t; u.audio.bufferFrames = 2048; return u; }())));
}

TEST_CASE("side panel: PHRASE and the MIDI clock mark do not overlap")
{
    using namespace layout;
    Telemetry t;
    t.mode = engine::PlayMode::Phrase;
    t.sync.clockOut = true;
    const Framebuffer fb = sidePanels(t);
    // The play mode's line (the left panel's last row): only PHRASE's own colour, none of the mark's.
    CHECK(countColour(fb, Colour::Play, 24, 1, kLeftPanel.x, kLeftPanel.right()) > 0);
    CHECK(countColour(fb, Colour::Label, 24, 1, kLeftPanel.x, kLeftPanel.right()) == 0);
    // And the mark is still drawn.
    Telemetry noClock = t;
    noClock.sync.clockOut = false;
    CHECK_FALSE(samePixels(fb, sidePanels(noClock)));
}

TEST_CASE("side panels: tempo, tracks and play mode on the left, the pad, last action and map on the right (decision 0057)")
{
    using namespace layout;
    Telemetry t;
    t.audio.live = true;
    t.mode = engine::PlayMode::Song;
    PanelState st;
    for (int c = 0; c < MiniMap::kCols; ++c) {
        st.map.cells[1][static_cast<std::size_t>(c)] = {"SCPIT"[c], c == 2 ? Colour::Title : Colour::Label};
    }
    st.lastAction = "MOVE";
    const Framebuffer fb = sidePanels(t, st);
    const int L0 = kLeftPanel.x, L1 = kLeftPanel.right(), R0 = kRightPanel.x, R1 = kRightPanel.right();
    // Left: the tempo (row 6), track 1 as the current track (row 8), CPU (row 17), the play mode (row 24).
    CHECK(countColour(fb, Colour::Value, 6, 1, L0, L1) > 0);
    CHECK(countColour(fb, Colour::Title, 8, 1, L0, L1) > 0);
    CHECK(countColour(fb, Colour::Label, 17, 1, L0, L1) > 0);
    CHECK(countColour(fb, Colour::Play, 24, 1, L0, L1) > 0);
    // Right: PAD (row 0), the last action (row 6), the map's current screen (row 23).
    CHECK(countColour(fb, Colour::Label, 0, 1, R0, R1) > 0);
    CHECK(countColour(fb, Colour::Value, 6, 1, R0, R1) > 0);
    CHECK(countColour(fb, Colour::Title, 23, 1, R0, R1) > 0);
    // And none of them on the other side.
    CHECK(countColour(fb, Colour::Value, 8, 8, R0, R1) == 0); // no notes on the right
    CHECK(countColour(fb, Colour::Play, 0, 25, R0, R1) == 0);
    CHECK(countColour(fb, Colour::Title, 0, 25, L0, L1) == countColour(fb, Colour::Title, 8, 1, L0, L1));
    // The map's letters start on a grid column: the current one, C, is cell 47 + 2.
    bool lit = false;
    for (int y = gridY(23); y < gridY(24); ++y) {
        lit = lit || static_cast<Colour>(fb.pixels()[static_cast<std::size_t>(y * kScreenW + gridX(49))]) == Colour::Title;
    }
    CHECK(lit);
}
