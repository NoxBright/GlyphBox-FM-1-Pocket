#include "tracker/ui/input/pad_grammar.hpp"

#include <doctest.h>

#include <initializer_list>
#include <vector>

using namespace tracker;
using namespace tracker::ui;

namespace {

PadBits bits(std::initializer_list<PadButton> buttons)
{
    PadBits b = 0;
    for (PadButton p : buttons) {
        b |= padBit(p);
    }
    return b;
}

std::vector<Action> toVector(const ActionList& l) { return {l.begin(), l.end()}; }

// Feeds `held` for `frames` frames and returns every action produced, with the frame it came on.
struct Timed {
    int frame;
    Action action;
};

std::vector<Timed> run(PadGrammar& g, PadBits held, int frames, int& clock)
{
    std::vector<Timed> out;
    for (int i = 0; i < frames; ++i, ++clock) {
        for (const Action& a : g.update(held)) {
            out.push_back({clock, a});
        }
    }
    return out;
}

} // namespace

TEST_CASE("d-pad press moves once, then repeats after the delay")
{
    PadGrammar g({15, 3});
    int clock = 0;
    const auto out = run(g, bits({PadButton::Down}), 25, clock);
    std::vector<int> frames;
    for (const Timed& t : out) {
        CHECK(t.action == Action{ActionType::Move, Direction::Down});
        frames.push_back(t.frame);
    }
    // Press at frame 0, first repeat 15 frames later, then every 3.
    CHECK(frames == std::vector<int>{0, 15, 18, 21, 24});
}

TEST_CASE("releasing the d-pad resets the repeat timer")
{
    PadGrammar g({15, 3});
    int clock = 0;
    run(g, bits({PadButton::Right}), 10, clock);
    run(g, 0, 1, clock);
    const auto out = run(g, bits({PadButton::Right}), 14, clock);
    CHECK(out.size() == 1); // only the new press, no early repeat
}

TEST_CASE("A press confirms; A + d-pad changes values with repeat")
{
    PadGrammar g({15, 3});
    CHECK(toVector(g.update(bits({PadButton::A}))) == std::vector<Action>{{ActionType::Confirm}});
    CHECK(toVector(g.update(bits({PadButton::A, PadButton::Up}))) ==
          std::vector<Action>{{ActionType::ValueChange, Direction::Up}});
    for (int i = 0; i < 14; ++i) {
        CHECK(g.update(bits({PadButton::A, PadButton::Up})).empty());
    }
    CHECK(toVector(g.update(bits({PadButton::A, PadButton::Up}))) ==
          std::vector<Action>{{ActionType::ValueChange, Direction::Up}});
}

TEST_CASE("SELECT + d-pad navigates screens once per press, no repeat")
{
    PadGrammar g({15, 3});
    int clock = 0;
    run(g, bits({PadButton::Select}), 2, clock);
    const auto out = run(g, bits({PadButton::Select, PadButton::Right}), 40, clock);
    REQUIRE(out.size() == 1);
    CHECK(out[0].action == Action{ActionType::NavScreen, Direction::Right});
}

TEST_CASE("SELECT alone produces nothing")
{
    PadGrammar g;
    int clock = 0;
    CHECK(run(g, bits({PadButton::Select}), 5, clock).empty());
    CHECK(run(g, 0, 2, clock).empty());
}

TEST_CASE("B tap goes back on release")
{
    PadGrammar g;
    CHECK(g.update(bits({PadButton::B})).empty());
    CHECK(g.update(bits({PadButton::B})).empty());
    CHECK(toVector(g.update(0)) == std::vector<Action>{{ActionType::Back}});
}

TEST_CASE("B + A cuts and suppresses both Back and Confirm")
{
    PadGrammar g;
    g.update(bits({PadButton::B}));
    CHECK(toVector(g.update(bits({PadButton::B, PadButton::A}))) == std::vector<Action>{{ActionType::Cut}});
    g.update(bits({PadButton::B}));
    CHECK(g.update(0).empty()); // no Back: B was part of a chord
}

TEST_CASE("A then B also cuts (after the Confirm from A)")
{
    PadGrammar g;
    CHECK(toVector(g.update(bits({PadButton::A}))) == std::vector<Action>{{ActionType::Confirm}});
    CHECK(toVector(g.update(bits({PadButton::A, PadButton::B}))) == std::vector<Action>{{ActionType::Cut}});
    g.update(bits({PadButton::A}));
    CHECK(g.update(0).empty());
}

TEST_CASE("B + d-pad page-jumps and suppresses Back")
{
    PadGrammar g;
    g.update(bits({PadButton::B}));
    CHECK(toVector(g.update(bits({PadButton::B, PadButton::Down}))) ==
          std::vector<Action>{{ActionType::PageJump, Direction::Down}});
    g.update(bits({PadButton::B}));
    CHECK(g.update(0).empty());
}

TEST_CASE("B tapped while a direction is held is a chord, even between repeat ticks (decision 0040)")
{
    // Hold Down (it moves once), then tap B before the next repeat: no page jump fires, and before
    // the fix releasing B went Back. Now it does nothing; the same for B tapped while L is held.
    PadGrammar g({15, 3});
    int clock = 0;
    run(g, bits({PadButton::Down}), 5, clock);
    CHECK(run(g, bits({PadButton::Down, PadButton::B}), 2, clock).empty());
    CHECK(run(g, bits({PadButton::Down}), 1, clock).empty()); // B released: no Back
    PadGrammar s({15, 3});
    run(s, bits({PadButton::L}), 5, clock);
    run(s, bits({PadButton::L, PadButton::B}), 2, clock);
    CHECK(run(s, bits({PadButton::L}), 1, clock).empty());
}

TEST_CASE("SELECT + B starts a selection")
{
    PadGrammar g;
    g.update(bits({PadButton::Select}));
    CHECK(toVector(g.update(bits({PadButton::Select, PadButton::B}))) ==
          std::vector<Action>{{ActionType::SelectionStart}});
    g.update(bits({PadButton::Select}));
    CHECK(g.update(0).empty()); // no Back
}

TEST_CASE("START toggles play once per press")
{
    PadGrammar g;
    int clock = 0;
    const auto out = run(g, bits({PadButton::Start}), 30, clock);
    REQUIRE(out.size() == 1);
    CHECK(out[0].action.type == ActionType::PlayStop);
}

TEST_CASE("L and R step through items with repeat")
{
    PadGrammar g({15, 3});
    int clock = 0;
    const auto out = run(g, bits({PadButton::R}), 16, clock);
    REQUIRE(out.size() == 2);
    CHECK(out[0].action.type == ActionType::NextItem);
    CHECK(out[1].action.type == ActionType::NextItem);
    CHECK(toVector(g.update(bits({PadButton::L}))) == std::vector<Action>{{ActionType::PrevItem}});
}

TEST_CASE("the same input always gives the same actions")
{
    const PadBits script[] = {0, padBit(PadButton::Down), padBit(PadButton::Down), 0, padBit(PadButton::A),
                              bits({PadButton::A, PadButton::Right}), padBit(PadButton::B), 0};
    auto record = [&] {
        PadGrammar g;
        std::vector<Action> all;
        for (int rep = 0; rep < 20; ++rep) {
            for (PadBits b : script) {
                for (const Action& a : g.update(b)) {
                    all.push_back(a);
                }
            }
        }
        return all;
    };
    CHECK(record() == record());
}

TEST_CASE("SELECT + A pastes; SELECT + L/R clone once per press (M2.4)")
{
    PadGrammar g;
    g.update(bits({PadButton::Select}));
    CHECK(toVector(g.update(bits({PadButton::Select, PadButton::A}))) == std::vector<Action>{{ActionType::Paste}});
    g.update(bits({PadButton::Select}));
    CHECK(toVector(g.update(bits({PadButton::Select, PadButton::R}))) ==
          std::vector<Action>{{ActionType::Clone, Direction::Right}});
    for (int i = 0; i < 30; ++i) {
        CHECK(g.update(bits({PadButton::Select, PadButton::R})).empty()); // no repeat
    }
    g.update(bits({PadButton::Select}));
    CHECK(toVector(g.update(bits({PadButton::Select, PadButton::L}))) ==
          std::vector<Action>{{ActionType::Clone, Direction::Left}});
    g.update(0);
    CHECK(toVector(g.update(bits({PadButton::A}))) == std::vector<Action>{{ActionType::Confirm}});
}

TEST_CASE("SELECT + START plays the song (M2.6)")
{
    PadGrammar g;
    g.update(bits({PadButton::Select}));
    CHECK(toVector(g.update(bits({PadButton::Select, PadButton::Start}))) ==
          std::vector<Action>{{ActionType::PlaySong}});
    g.update(0);
    CHECK(toVector(g.update(bits({PadButton::Start}))) == std::vector<Action>{{ActionType::PlayStop}});
}

TEST_CASE("SELECT + B + A is the screenshot chord, never a cut (decision 0058)")
{
    // SELECT held, then B (a selection starts), then A: the shot, not a cut.
    PadGrammar g;
    g.update(bits({PadButton::Select}));
    CHECK(toVector(g.update(bits({PadButton::Select, PadButton::B}))) == std::vector<Action>{{ActionType::SelectionStart}});
    CHECK(toVector(g.update(bits({PadButton::Select, PadButton::B, PadButton::A}))) ==
          std::vector<Action>{{ActionType::Screenshot}});
    g.update(bits({PadButton::Select}));
    CHECK(g.update(0).empty()); // no Back from letting go of B
    // B and A together while SELECT is held: the shot as well.
    PadGrammar h;
    h.update(bits({PadButton::Select}));
    CHECK(toVector(h.update(bits({PadButton::Select, PadButton::B, PadButton::A}))) ==
          std::vector<Action>{{ActionType::Screenshot}});
    // Without SELECT, B + A still cuts.
    PadGrammar k;
    k.update(bits({PadButton::B}));
    CHECK(toVector(k.update(bits({PadButton::B, PadButton::A}))) == std::vector<Action>{{ActionType::Cut}});
    CHECK(actionShortName(ActionType::Screenshot) == "SHOT");
}
