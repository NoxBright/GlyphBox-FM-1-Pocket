#include "tracker/ui/demo_shell.hpp"

#include "tracker/ui/test_screen.hpp"

#include <algorithm>

namespace tracker::ui {

namespace {

constexpr int kPageRows = 4;

void moveCursor(int& row, int& col, int maxCol, Direction d, int rowStep) noexcept
{
    switch (d) {
    case Direction::Up: row -= rowStep; break;
    case Direction::Down: row += rowStep; break;
    case Direction::Left: --col; break;
    case Direction::Right: ++col; break;
    }
    row = std::clamp(row, 0, kMockRows - 1);
    col = std::clamp(col, 0, maxCol);
}

void jumpCursor(int& row, int& col, int maxCol, Direction d) noexcept
{
    switch (d) {
    case Direction::Up: row -= kPageRows; break;
    case Direction::Down: row += kPageRows; break;
    case Direction::Left: col = 0; break;
    case Direction::Right: col = maxCol; break;
    }
    row = std::clamp(row, 0, kMockRows - 1);
}

} // namespace

int DemoShell::cursorRow() const noexcept { return screen_ == Song ? songRow_ : phraseRow_; }

int DemoShell::cursorCol() const noexcept { return screen_ == Song ? songTrack_ : phraseCol_; }

void DemoShell::update(const ActionList& actions, PadBits held) noexcept
{
    held_ = held;
    for (const Action& a : actions) {
        apply(a);
        hasLast_ = true;
        last_ = a.type;
    }
}

void DemoShell::apply(const Action& a) noexcept
{
    switch (a.type) {
    case ActionType::NavScreen:
        if (a.dir == Direction::Left) {
            screen_ = std::max(0, screen_ - 1);
        } else if (a.dir == Direction::Right) {
            screen_ = std::min(ScreenCount - 1, screen_ + 1);
        }
        break;
    case ActionType::Move:
        if (screen_ == Song) {
            moveCursor(songRow_, songTrack_, kSongTracks - 1, a.dir, 1);
        } else if (screen_ == Phrase) {
            moveCursor(phraseRow_, phraseCol_, kPhraseColumns - 1, a.dir, 1);
        }
        break;
    case ActionType::PageJump:
        if (screen_ == Song) {
            jumpCursor(songRow_, songTrack_, kSongTracks - 1, a.dir);
        } else if (screen_ == Phrase) {
            jumpCursor(phraseRow_, phraseCol_, kPhraseColumns - 1, a.dir);
        }
        break;
    case ActionType::PlayStop:
        playing_ = !playing_;
        break;
    default:
        break; // editing actions arrive with the model in M1
    }
}

void DemoShell::draw(Framebuffer& fb) const noexcept
{
    MockView v;
    v.cursorRow = cursorRow();
    v.cursorCol = cursorCol();
    v.playing = playing_;
    v.held = held_;
    v.lastAction = hasLast_ ? actionShortName(last_) : std::string_view{};
    v.audio = &audio_;

    switch (screen_) {
    case Song: drawMockSongScreen(fb, v); break;
    case Chain: drawMockPlaceholderScreen(fb, "CHAIN", Chain, v); break;
    case Phrase: drawMockPhraseScreen(fb, v); break;
    case Instrument: drawMockPlaceholderScreen(fb, "INSTRUMENT", Instrument, v); break;
    case Table: drawMockPlaceholderScreen(fb, "TABLE", Table, v); break;
    default: break;
    }
}

} // namespace tracker::ui
