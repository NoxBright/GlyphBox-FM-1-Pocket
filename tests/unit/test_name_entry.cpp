// Decision 0050: typing names with the pad, on the Project and Instrument screens.

#include "tracker/engine/document.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/name_editor.hpp"
#include "tracker/ui/screens/screen_util.hpp"
#include "tracker/ui/shell/app_shell.hpp"

#include <doctest.h>

#include <algorithm>
#include <string>

using namespace tracker;
using namespace tracker::ui;
using namespace tracker::engine::model;
using R = NameEditor::Result;

namespace {

R press(NameEditor& e, ActionType t, Direction d = Direction::Up) { return e.handle({t, d}); }

constexpr std::string_view kGrid[NameEditor::kLetterRows] = {"ABCDEFGHIJ", "KLMNOPQRST", "UVWXYZ-.!?", "0123456789"};

// Presses (through `step`) the moves that put the grid cursor on `c`, then A.
// A space is SPACE on the key row, reached from OK.
template <typename Step>
void typeKey(const NameEditor& e, char c, Step step)
{
    if (c == ' ') {
        step(ActionType::NextItem, Direction::Up); // OK
        step(ActionType::Move, Direction::Right);  // round to SPACE
    } else {
        if (e.row() == NameEditor::kKeyRow) {
            step(ActionType::PrevItem, Direction::Up); // back to A
        }
        int row = 0;
        int col = 0;
        for (int r = 0; r < NameEditor::kLetterRows; ++r) {
            if (const auto at = kGrid[r].find(c); at != std::string_view::npos) {
                row = r;
                col = static_cast<int>(at);
            }
        }
        while (e.row() > row) {
            step(ActionType::Move, Direction::Up);
        }
        while (e.row() < row) {
            step(ActionType::Move, Direction::Down);
        }
        while (e.col() != col) {
            step(ActionType::Move, Direction::Right);
        }
    }
    REQUIRE(e.key() == c);
    step(ActionType::Confirm, Direction::Up);
}

void typeAll(NameEditor& e, std::string_view s)
{
    for (char c : s) {
        typeKey(e, c, [&](ActionType t, Direction d) { press(e, t, d); });
    }
}
void type(NameEditor& e, char c) { typeAll(e, std::string_view(&c, 1)); }

struct NoTransport : Transport {
    void playSong(int) override {}
    void playPhrase(int, int) override {}
    void stop() override {}
};

struct Rig {
    engine::Document doc;
    engine::SampleLibrary library;
    NoTransport transport;
    Telemetry telemetry;
    ScreenContext ctx{doc, transport, telemetry, &library};
    AppShell shell;

    explicit Rig(int screen)
    {
        for (const EditOp& op : engine::starterProjectEdits(doc.song())) {
            REQUIRE(doc.edit(op));
        }
        shell.setScreen(screen);
    }
    void act(ActionType type, Direction dir = Direction::Up)
    {
        ActionList l;
        l.push({type, dir});
        shell.update(l, 0, ctx);
    }
    // Types `s` into the open grid through the shell, then OK.
    void typeName(std::string_view s, const NameEditor& e)
    {
        for (char c : s) {
            typeKey(e, c, [&](ActionType t, Direction d) { act(t, d); });
        }
        act(ActionType::NextItem); // R: to OK
        act(ActionType::Confirm);
    }
};

std::string projectName(const Rig& r) { return std::string(screen_util::fixedText(r.doc.song().project.name)); }
std::string instrumentName(const Rig& r, int i)
{
    return std::string(screen_util::fixedText(r.doc.song().instruments[static_cast<std::size_t>(i)].name));
}

} // namespace

TEST_CASE("name grid: the D-pad wraps, and the key row has SPACE, DEL and OK")
{
    NameEditor e;
    e.open("", 16);
    CHECK(e.isOpen());
    CHECK(e.key() == 'A');
    press(e, ActionType::Move, Direction::Left);
    CHECK(e.key() == 'J'); // wraps round the row
    press(e, ActionType::Move, Direction::Up);
    CHECK(e.row() == NameEditor::kKeyRow); // wraps from the top to the key row
    CHECK(e.key() == '\n');                // under J: OK
    press(e, ActionType::Move, Direction::Right);
    CHECK(e.key() == ' '); // OK -> SPACE, round the row
    press(e, ActionType::Move, Direction::Right);
    CHECK(e.key() == '\b'); // DEL
    press(e, ActionType::Move, Direction::Down);
    CHECK(e.row() == 0); // key row -> top letters
    press(e, ActionType::NextItem);
    CHECK(e.key() == '\n'); // R: straight to OK
    press(e, ActionType::PrevItem);
    CHECK(e.key() == 'A'); // L: back to the letters
}

TEST_CASE("name grid: A types, B deletes, it stops at the length, OK trims, B+A cancels")
{
    NameEditor e;
    e.open("", 4);
    type(e, 'H');
    type(e, 'I');
    CHECK(e.text() == "HI");
    CHECK(press(e, ActionType::Back) == R::Editing);
    CHECK(e.text() == "H");
    type(e, '0');
    type(e, '!');
    type(e, '?');
    type(e, 'Z'); // full: not typed
    CHECK(e.text() == "H0!?");
    CHECK(e.help().substr(0, 4) == "FULL");

    e.open("AB", 8);
    typeAll(e, "C ");
    CHECK(e.text() == "ABC ");
    press(e, ActionType::NextItem);
    CHECK(press(e, ActionType::Confirm) == R::Done);
    CHECK(e.text() == "ABC"); // trailing space dropped
    CHECK_FALSE(e.isOpen());

    e.open("KEEP", 8);
    type(e, 'X');
    CHECK(press(e, ActionType::Cut) == R::Cancelled);
    CHECK_FALSE(e.isOpen());

    e.open("A LONGER NAME THAN FITS", 6);
    CHECK(e.text() == "A LONG");
}

TEST_CASE("project screen: A on NAME types the name, as one undo step; B+A clears it")
{
    Rig r(AppShell::Project);
    const ProjectScreen& p = r.shell.projectScreen();
    r.act(ActionType::Move, Direction::Down);
    r.act(ActionType::Move, Direction::Down);
    REQUIRE(p.field() == ProjectScreen::Name);
    CHECK(projectName(r).empty());

    r.act(ActionType::Confirm);
    REQUIRE(p.names().isOpen());
    r.typeName("SONG2", p.names());
    CHECK_FALSE(p.names().isOpen());
    CHECK(projectName(r) == "SONG2");
    CHECK(p.field() == ProjectScreen::Name);

    r.act(ActionType::Undo);
    CHECK(projectName(r).empty()); // the whole name was one step
    r.act(ActionType::Redo);
    CHECK(projectName(r) == "SONG2");

    r.act(ActionType::Cut);
    CHECK(projectName(r).empty());
}

TEST_CASE("project screen: while the grid is open the D-pad moves in it, and leaving cancels")
{
    Rig r(AppShell::Project);
    const ProjectScreen& p = r.shell.projectScreen();
    r.act(ActionType::Move, Direction::Down);
    r.act(ActionType::Move, Direction::Down);
    r.act(ActionType::Confirm);
    r.act(ActionType::Confirm); // types A
    r.act(ActionType::Move, Direction::Down);
    r.act(ActionType::ValueChange, Direction::Up); // A + D-pad: not the tempo while typing
    CHECK(r.doc.song().project.tempo == kDefaultTempo);
    CHECK(p.field() == ProjectScreen::Name);
    CHECK(p.names().text() == "A");

    r.act(ActionType::NavScreen, Direction::Down); // to Chain: the name is not kept
    CHECK(r.shell.screen() == AppShell::Chain);
    r.act(ActionType::NavScreen, Direction::Up);
    CHECK_FALSE(p.names().isOpen());
    CHECK(projectName(r).empty());

    // The grid draws over the fields below NAME, and the picture differs from the closed screen.
    Framebuffer closed;
    r.shell.draw(closed, r.ctx);
    r.act(ActionType::Confirm);
    Framebuffer open;
    r.shell.draw(open, r.ctx);
    CHECK_FALSE(std::equal(closed.pixels().begin(), closed.pixels().end(), open.pixels().begin()));
}

TEST_CASE("instrument screen: NAME is under TYPE for every type; L/R do not change instrument while typing")
{
    Rig r(AppShell::Instrument);
    const InstrumentScreen& s = r.shell.instrumentScreen();
    CHECK(instrumentName(r, 0) == "KICK");
    r.act(ActionType::Move, Direction::Down);
    REQUIRE(s.field() == InstrumentScreen::Name);
    r.act(ActionType::Confirm);
    REQUIRE(s.names().isOpen());
    CHECK(s.names().text() == "KICK");
    r.act(ActionType::Back);
    r.act(ActionType::PrevItem);
    r.act(ActionType::PrevItem);
    CHECK(s.instrument() == 0);
    r.typeName("2", s.names());
    CHECK(instrumentName(r, 0) == "KIC2");
    CHECK(s.instrument() == 0);

    r.act(ActionType::Cut); // B + A on NAME: no name
    CHECK(instrumentName(r, 0).empty());

    for (InstrumentType t : {InstrumentType::None, InstrumentType::Sample, InstrumentType::Pulse, InstrumentType::Wave,
                             InstrumentType::Noise, InstrumentType::MidiOut}) {
        const auto fields = InstrumentScreen::fieldsFor(t);
        REQUIRE(fields.size() >= 2);
        CHECK(fields[0] == InstrumentScreen::Type);
        CHECK(fields[1] == InstrumentScreen::Name);
    }

    // A name is at most 12 characters.
    r.act(ActionType::Confirm);
    r.typeName("ABCDEFGHIJKLMN", s.names());
    CHECK(instrumentName(r, 0) == "ABCDEFGHIJKL");
}
