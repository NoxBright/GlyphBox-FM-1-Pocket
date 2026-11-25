#pragma once

// The controller grammar (DESIGN.md §3.2): turns the held virtual-pad buttons,
// sampled once per 60 Hz frame, into actions for the views. Views never see
// raw buttons. Timing is counted in frames, so a recorded input log replays
// to exactly the same actions.
//
//   D-pad alone        Move            (repeats while held)
//   A + D-pad          ValueChange     (repeats)  Left/Right = small, Up/Down = big
//   B + D-pad          PageJump        (repeats)
//   SELECT + D-pad     NavScreen       (once per press)
//   A press            Confirm         (not while B or SELECT is held)
//   B + A, A + B       Cut             (either order)
//   SELECT + B + A     Screenshot      (SELECT held, B and A together; decision 0058)
//   SELECT + B         SelectionStart
//   SELECT + A         Paste
//   SELECT + L / R     Clone (dir Left = shallow, Right = deep), once per press
//   B + L / R          Undo / Redo (repeat)
//   B tap              Back            (on release, only if B was not part of a chord)
//   START press        PlayStop
//   SELECT + START     PlaySong (the whole song, from any screen)
//   B + START          PlayRow  (live mode: queue the cursor's song row)
//   L / R              PrevItem / NextItem (repeat)

#include "tracker/common/pad.hpp"

#include <array>
#include <cstdint>
#include <string_view>

namespace tracker::ui {

enum class Direction : std::uint8_t { Up, Down, Left, Right };

enum class ActionType : std::uint8_t {
    Move,
    ValueChange,
    PageJump,
    NavScreen,
    Confirm,
    Back,
    Cut,
    SelectionStart,
    PlayStop,
    PrevItem,
    NextItem,
    Paste,
    Clone,
    Undo,
    Redo,
    PlaySong,
    PlayRow, // B + START: live mode, queue the cursor's song row on every track (M4.4)
    Screenshot, // SELECT + B + A: capture the screen, then SAVE or COPY (decision 0058)
};

struct Action {
    ActionType type = ActionType::Move;
    Direction dir = Direction::Up; // meaningful for Move, ValueChange, PageJump, NavScreen, Clone
    constexpr bool operator==(const Action&) const = default;
};

// Fixed-capacity list of the actions produced in one frame (no allocation).
class ActionList {
public:
    static constexpr int kCapacity = 16;
    void push(Action a) noexcept
    {
        if (count_ < kCapacity) {
            items_[static_cast<std::size_t>(count_++)] = a;
        }
    }
    int size() const noexcept { return count_; }
    bool empty() const noexcept { return count_ == 0; }
    const Action& operator[](int i) const noexcept { return items_[static_cast<std::size_t>(i)]; }
    const Action* begin() const noexcept { return items_.data(); }
    const Action* end() const noexcept { return items_.data() + count_; }

private:
    std::array<Action, kCapacity> items_{};
    int count_ = 0;
};

struct RepeatTiming {
    int delayFrames = 15;   // first repeat after 250 ms at 60 Hz
    int intervalFrames = 3; // then every 50 ms
};

class PadGrammar {
public:
    explicit PadGrammar(RepeatTiming timing = {}) noexcept : timing_(timing) {}

    // Call exactly once per UI frame with the buttons held this frame.
    ActionList update(PadBits held) noexcept;

    void reset() noexcept;

private:
    bool repeatTick(PadButton b) const noexcept;

    RepeatTiming timing_;
    PadBits prev_ = 0;
    std::array<int, kPadButtonCount> heldFrames_{}; // 1 on the press frame, 0 when up
    bool bChorded_ = false;                         // B was used in a chord since it was pressed
};

// Short display name, at most 5 characters (for the diagnostic panel).
std::string_view actionShortName(ActionType type) noexcept;

} // namespace tracker::ui
