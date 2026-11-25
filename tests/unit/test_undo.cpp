// M2.5: undo and redo on edit ops.

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/input/pad_grammar.hpp"
#include "tracker/ui/shell/app_shell.hpp"

#include <doctest.h>

#include <cstring>
#include <memory>
#include <vector>

using namespace tracker;
using namespace tracker::ui;
using namespace tracker::engine::model;

namespace {

bool same(const Song& a, const Song& b) { return std::memcmp(&a, &b, sizeof(Song)) == 0; }

struct Lcg {
    std::uint32_t s;
    std::uint32_t next() { return s = s * 1664525u + 1013904223u; }
    int below(int n) { return static_cast<int>((next() >> 8) % static_cast<std::uint32_t>(n)); }
};

EditOp randomEdit(const Song& s, Lcg& r)
{
    switch (r.below(4)) {
    case 0: return setSongCell(s, r.below(kSongRows), r.below(kTrackCount), static_cast<std::uint8_t>(r.below(256)));
    case 1:
        return setChainStep(s, r.below(kChainCount), r.below(kChainSteps),
                            ChainStep{static_cast<std::uint8_t>(r.below(256)), static_cast<std::int8_t>(r.below(256))});
    case 2: {
        PhraseStep p;
        p.note = static_cast<std::uint8_t>(r.below(120));
        p.cmd = static_cast<std::uint8_t>(r.below(0x13));
        p.cmdValue = static_cast<std::uint8_t>(r.below(256));
        return setPhraseStep(s, r.below(kPhraseCount), r.below(kPhraseSteps), p);
    }
    default: return setTempo(s, static_cast<std::uint16_t>(kMinTempo + r.below(900)));
    }
}

struct NullTransport : Transport {
    void playSong(int) override {}
    void playPhrase(int, int) override {}
    void stop() override {}
};

} // namespace

TEST_CASE("undo steps back through groups of edits, redo forward, and the engine mirror follows")
{
    auto engine = std::make_unique<engine::Engine>(48000);
    engine::Document doc(engine.get());
    Lcg r{11};
    std::vector<std::unique_ptr<Song>> states;
    states.push_back(std::make_unique<Song>(doc.song()));
    for (int step = 0; step < 50; ++step) {
        doc.beginGroup();
        const int n = 1 + r.below(6);
        for (int i = 0; i < n; ++i) {
            REQUIRE(doc.edit(randomEdit(doc.song(), r)));
        }
        doc.endGroup();
        states.push_back(std::make_unique<Song>(doc.song()));
    }
    CHECK(doc.undoSteps() == 50);
    for (int step = 49; step >= 0; --step) {
        REQUIRE(doc.undo());
        CHECK(same(doc.song(), *states[static_cast<std::size_t>(step)]));
    }
    CHECK_FALSE(doc.undo());
    for (int step = 1; step <= 50; ++step) {
        REQUIRE(doc.redo());
        CHECK(same(doc.song(), *states[static_cast<std::size_t>(step)]));
    }
    CHECK_FALSE(doc.redo());

    std::vector<float> buf(512);
    while (doc.pending() > 0) {
        doc.flush();
        engine->process(buf.data(), 256);
    }
    engine->process(buf.data(), 0);
    CHECK(same(engine->mirror(), doc.song()));
}

TEST_CASE("a new step clears redo; merged groups undo together; load clears the history")
{
    engine::Document doc;
    REQUIRE(doc.edit(setTempo(doc.song(), 100))); // its own step
    REQUIRE(doc.edit(setTempo(doc.song(), 110)));
    REQUIRE(doc.undo());
    CHECK(doc.canRedo());
    REQUIRE(doc.edit(setTempo(doc.song(), 120)));
    CHECK_FALSE(doc.canRedo());

    doc.beginGroup();
    REQUIRE(doc.edit(setTempo(doc.song(), 121)));
    doc.endGroup();
    doc.beginGroup(true); // joins the step above
    REQUIRE(doc.edit(setTempo(doc.song(), 122)));
    doc.endGroup();
    doc.beginGroup(); // nothing edited: no step
    doc.endGroup();
    REQUIRE(doc.undo());
    CHECK(doc.song().project.tempo == 120);

    doc.replaceSong(Song{});
    CHECK_FALSE(doc.canUndo());
    CHECK_FALSE(doc.canRedo());
}

TEST_CASE("the history drops its oldest steps beyond its size")
{
    engine::Document doc;
    const std::size_t per = engine::Document::kMaxHistoryOps / 2 + 1;
    for (int step = 0; step < 3; ++step) {
        doc.beginGroup();
        for (std::size_t i = 0; i < per; ++i) {
            REQUIRE(doc.edit(setTempo(doc.song(), doc.song().project.tempo == 100 ? 101 : 100)));
        }
        doc.endGroup();
    }
    CHECK(doc.undoSteps() == 1);
}

TEST_CASE("grammar: B + L / R are undo / redo, with repeat, and B does not go Back")
{
    PadGrammar g;
    g.update(padBit(PadButton::B));
    const auto out = g.update(static_cast<PadBits>(padBit(PadButton::B) | padBit(PadButton::L)));
    REQUIRE(out.size() == 1);
    CHECK(out[0].type == ActionType::Undo);
    CHECK(g.update(static_cast<PadBits>(padBit(PadButton::B) | padBit(PadButton::R)))[0].type == ActionType::Redo);
    g.update(padBit(PadButton::B));
    CHECK(g.update(0).empty()); // no Back after the chord
}

namespace {

struct ShellRig {
    engine::Document doc;
    NullTransport transport;
    Telemetry telemetry;
    ScreenContext ctx{doc, transport, telemetry};
    AppShell shell;
    Framebuffer fb;
    PadBits held = 0;

    ShellRig()
    {
        for (const EditOp& op : engine::starterProjectEdits(doc.song())) {
            REQUIRE(doc.edit(op));
        }
        doc.clearHistory();
    }
    void act(ActionType type, Direction dir = Direction::Up)
    {
        ActionList l;
        l.push({type, dir});
        shell.update(l, held, ctx);
    }
};

} // namespace

TEST_CASE("shell: one action is one step; a held A + D-pad run is one step; a paste is one step")
{
    ShellRig r;
    r.act(ActionType::Confirm); // C-4 on step 0
    r.held = padBit(PadButton::A);
    for (int i = 0; i < 5; ++i) {
        r.act(ActionType::ValueChange, Direction::Right);
    }
    r.held = 0;
    r.act(ActionType::Move, Direction::Down); // releases the run
    r.held = padBit(PadButton::A);
    r.act(ActionType::Confirm);
    r.act(ActionType::ValueChange, Direction::Up);
    r.held = 0;
    CHECK(r.doc.song().phrases[0].steps[0].note == 53);
    CHECK(r.doc.song().phrases[0].steps[1].note == 65); // the last note used (53), an octave up
    CHECK(r.doc.undoSteps() == 4);

    r.act(ActionType::Undo);
    CHECK(r.doc.song().phrases[0].steps[1].note == 53);
    r.act(ActionType::Undo);
    CHECK(r.doc.song().phrases[0].steps[1].note == kNoteEmpty);
    r.act(ActionType::Undo);
    CHECK(r.doc.song().phrases[0].steps[0].note == 48); // all five changes at once
    r.act(ActionType::Redo);
    CHECK(r.doc.song().phrases[0].steps[0].note == 53);

    // Copy both rows, paste them lower: one step.
    r.act(ActionType::PageJump, Direction::Up);
    r.act(ActionType::SelectionStart);
    r.act(ActionType::SelectionStart);
    r.act(ActionType::Back);
    r.act(ActionType::PageJump, Direction::Down);
    r.act(ActionType::PageJump, Direction::Down);
    const std::size_t before = r.doc.undoSteps();
    r.act(ActionType::Paste);
    CHECK(r.doc.undoSteps() == before + 1);
    r.act(ActionType::Undo);
    CHECK(r.doc.song().phrases[0].steps[8].note == kNoteEmpty);
    r.shell.draw(r.fb, r.ctx);
}

TEST_CASE("the HUD names what an undo or redo changed (M5.C3)")
{
    ShellRig r;
    r.act(ActionType::Confirm); // a note on phrase 00
    r.act(ActionType::Undo);
    CHECK(r.doc.lastStepTarget().pool == Pool::Phrases);
    CHECK(r.doc.lastStepTarget().index == 0);
    CHECK(r.shell.undoWhat() == "PHR 00");
    r.act(ActionType::Redo);
    CHECK(r.shell.undoWhat() == "PHR 00");
    r.act(ActionType::Redo); // nothing to redo: the HUD says NO REDO and names nothing
    CHECK(r.shell.undoWhat().empty());

    // A tempo change is the project.
    REQUIRE(r.doc.edit(setTempo(r.doc.song(), 140)));
    r.act(ActionType::Undo);
    CHECK(r.shell.undoWhat() == "PROJ");
    r.shell.draw(r.fb, r.ctx);
}

TEST_CASE("the History screen lists undo and redo steps, at the end of the top row (M5.D7, decision 0059)")
{
    ShellRig r;
    r.act(ActionType::Confirm); // a note on phrase 00
    REQUIRE(r.doc.edit(setTempo(r.doc.song(), 140)));
    REQUIRE(r.doc.undoSteps() == 2);
    CHECK(r.doc.undoStep(0).target.pool == Pool::Project); // the newest first
    CHECK(r.doc.undoStep(1).target.pool == Pool::Phrases);
    CHECK(r.doc.undoStep(1).ops >= 1);
    r.act(ActionType::Undo);
    REQUIRE(r.doc.redoSteps() == 1);
    CHECK(r.doc.redoStep(0).target.pool == Pool::Project);
    CHECK(editTargetText(r.doc.redoStep(0).target) == "PROJ");

    r.shell.setScreen(AppShell::Song);
    r.act(ActionType::NavScreen, Direction::Up);    // Project
    r.act(ActionType::NavScreen, Direction::Right); // Settings
    r.act(ActionType::NavScreen, Direction::Right); // History, the top row's last (decision 0059)
    CHECK(r.shell.screen() == AppShell::History);
    r.act(ActionType::NavScreen, Direction::Right); // the end of the row
    r.act(ActionType::NavScreen, Direction::Up);
    r.act(ActionType::NavScreen, Direction::Down);
    CHECK(r.shell.screen() == AppShell::History);
    r.act(ActionType::Redo); // works here as everywhere
    CHECK(r.doc.redoSteps() == 0);
    r.shell.draw(r.fb, r.ctx);
    r.act(ActionType::NavScreen, Direction::Left);
    r.act(ActionType::NavScreen, Direction::Left);
    r.act(ActionType::NavScreen, Direction::Down);
    CHECK(r.shell.screen() == AppShell::Song);
}

TEST_CASE("100 random edit and undo sequences leave the song byte-identical (M2 exit criterion)")
{
    const ActionType kinds[] = {ActionType::Move,     ActionType::Move,      ActionType::ValueChange, ActionType::ValueChange,
                                ActionType::Confirm,  ActionType::Confirm,   ActionType::Cut,         ActionType::PageJump,
                                ActionType::NavScreen, ActionType::SelectionStart, ActionType::Back,  ActionType::Paste,
                                ActionType::Clone,    ActionType::PrevItem,  ActionType::NextItem,    ActionType::Undo,
                                ActionType::Redo};
    const Direction dirs[] = {Direction::Up, Direction::Down, Direction::Left, Direction::Right};
    int changed = 0; // sequences that really changed the song before the undos
    for (std::uint32_t seed = 1; seed <= 100; ++seed) {
        CAPTURE(seed);
        ShellRig r;
        const auto start = std::make_unique<Song>(r.doc.song());
        Lcg rng{seed};
        for (int i = 0; i < 300; ++i) {
            const ActionType t = kinds[rng.below(static_cast<int>(std::size(kinds)))];
            const Direction d = dirs[rng.below(4)];
            r.held = t == ActionType::ValueChange ? padBit(PadButton::A) : 0;
            r.act(t, d);
        }
        r.held = 0;
        changed += same(r.doc.song(), *start) ? 0 : 1;
        while (r.doc.undo()) {
        }
        CHECK(same(r.doc.song(), *start));
    }
    CHECK(changed >= 90);
}
