#include "tracker/ui/input/pad_grammar.hpp"

#include <cstddef>

namespace tracker::ui {

namespace {

constexpr std::size_t idx(PadButton b) noexcept { return static_cast<std::size_t>(b); }

struct DirButton {
    PadButton button;
    Direction dir;
};

constexpr DirButton kDirs[] = {
    {PadButton::Up, Direction::Up},
    {PadButton::Down, Direction::Down},
    {PadButton::Left, Direction::Left},
    {PadButton::Right, Direction::Right},
};

} // namespace

void PadGrammar::reset() noexcept
{
    prev_ = 0;
    heldFrames_.fill(0);
    bChorded_ = false;
}

bool PadGrammar::repeatTick(PadButton b) const noexcept
{
    const int f = heldFrames_[idx(b)];
    if (f == 1) {
        return true; // the press itself
    }
    const int sinceDelay = f - 1 - timing_.delayFrames;
    return sinceDelay >= 0 && timing_.intervalFrames > 0 && sinceDelay % timing_.intervalFrames == 0;
}

ActionList PadGrammar::update(PadBits held) noexcept
{
    held &= kAllPadBits;
    const PadBits pressed = static_cast<PadBits>(held & ~prev_);
    const PadBits released = static_cast<PadBits>(~held & prev_);

    for (int i = 0; i < kPadButtonCount; ++i) {
        const auto b = static_cast<PadButton>(i);
        heldFrames_[static_cast<std::size_t>(i)] = isHeld(held, b) ? heldFrames_[static_cast<std::size_t>(i)] + 1 : 0;
    }

    const bool sel = isHeld(held, PadButton::Select);
    const bool a = isHeld(held, PadButton::A);
    const bool b = isHeld(held, PadButton::B);
    const bool aPressed = isHeld(pressed, PadButton::A);
    const bool bPressed = isHeld(pressed, PadButton::B);

    if (bPressed) {
        bChorded_ = false;
    }

    ActionList out;

    // Face-button chords and presses.
    if ((aPressed && b) || (bPressed && a)) {
        out.push({sel ? ActionType::Screenshot : ActionType::Cut}); // with SELECT held: the screenshot chord
        bChorded_ = true;
    } else if (bPressed && sel) {
        out.push({ActionType::SelectionStart});
        bChorded_ = true;
    } else if (aPressed && sel) {
        out.push({ActionType::Paste});
    } else if (aPressed) {
        out.push({ActionType::Confirm});
    }

    if (isHeld(pressed, PadButton::Start)) {
        if (sel) {
            out.push({ActionType::PlaySong});
        } else if (b) {
            out.push({ActionType::PlayRow});
            bChorded_ = true;
        } else {
            out.push({ActionType::PlayStop});
        }
    }

    // D-pad, interpreted by whichever modifier is held (SELECT > A > B).
    for (const DirButton& d : kDirs) {
        if (!isHeld(held, d.button)) {
            continue;
        }
        if (sel) {
            if (heldFrames_[idx(d.button)] == 1) {
                out.push({ActionType::NavScreen, d.dir});
            }
        } else if (repeatTick(d.button)) {
            if (a) {
                out.push({ActionType::ValueChange, d.dir});
            } else if (b) {
                out.push({ActionType::PageJump, d.dir});
                bChorded_ = true;
            } else {
                out.push({ActionType::Move, d.dir});
            }
        }
    }

    // Shoulders: previous / next item; with SELECT a clone (once per press);
    // with B undo / redo.
    if (sel) {
        if (isHeld(pressed, PadButton::L)) {
            out.push({ActionType::Clone, Direction::Left});
        }
        if (isHeld(pressed, PadButton::R)) {
            out.push({ActionType::Clone, Direction::Right});
        }
    } else if (b) {
        if (isHeld(held, PadButton::L) && repeatTick(PadButton::L)) {
            out.push({ActionType::Undo});
            bChorded_ = true;
        }
        if (isHeld(held, PadButton::R) && repeatTick(PadButton::R)) {
            out.push({ActionType::Redo});
            bChorded_ = true;
        }
    } else {
        if (isHeld(held, PadButton::L) && repeatTick(PadButton::L)) {
            out.push({ActionType::PrevItem});
        }
        if (isHeld(held, PadButton::R) && repeatTick(PadButton::R)) {
            out.push({ActionType::NextItem});
        }
    }

    // B held together with a direction or a shoulder is a chord, even between repeat
    // ticks when no page jump or undo fired yet (decision 0040): it never goes Back.
    if (b && (held & (padBit(PadButton::Up) | padBit(PadButton::Down) | padBit(PadButton::Left) |
                      padBit(PadButton::Right) | padBit(PadButton::L) | padBit(PadButton::R))) != 0) {
        bChorded_ = true;
    }

    // B tap: Back on release, unless B took part in a chord.
    if (isHeld(released, PadButton::B) && !bChorded_) {
        out.push({ActionType::Back});
    }

    prev_ = held;
    return out;
}

std::string_view actionShortName(ActionType type) noexcept
{
    switch (type) {
    case ActionType::Move: return "MOVE";
    case ActionType::ValueChange: return "VALUE";
    case ActionType::PageJump: return "PAGE";
    case ActionType::NavScreen: return "NAV";
    case ActionType::Confirm: return "OK";
    case ActionType::Back: return "BACK";
    case ActionType::Cut: return "CUT";
    case ActionType::SelectionStart: return "SEL";
    case ActionType::PlayStop: return "PLAY";
    case ActionType::PrevItem: return "PREV";
    case ActionType::NextItem: return "NEXT";
    case ActionType::Paste: return "PASTE";
    case ActionType::Clone: return "CLONE";
    case ActionType::Undo: return "UNDO";
    case ActionType::Redo: return "REDO";
    case ActionType::PlaySong: return "SONG";
    case ActionType::PlayRow: return "ROW";
    case ActionType::Screenshot: return "SHOT";
    }
    return "?";
}

} // namespace tracker::ui
