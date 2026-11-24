#include "tracker/ui/name_editor.hpp"

#include "tracker/ui/layout.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <array>

namespace tracker::ui {

namespace {

using namespace layout;

constexpr std::array<std::string_view, NameEditor::kLetterRows> kLetters = {"ABCDEFGHIJ", "KLMNOPQRST", "UVWXYZ-.!?",
                                                                           "0123456789"};

// The key row: SPACE, DEL and OK, each over a span of grid columns.
struct Key {
    std::string_view label;
    int first; // first grid column it covers
    char code;
};
constexpr std::array<Key, 3> kKeys = {{{"SPACE", 0, ' '}, {"DEL", 4, '\b'}, {"OK", 7, '\n'}}};

int keyAt(int col) noexcept
{
    int k = 0;
    for (int i = 0; i < static_cast<int>(kKeys.size()); ++i) {
        if (col >= kKeys[static_cast<std::size_t>(i)].first) {
            k = i;
        }
    }
    return k;
}

int wrap(int v, int n) noexcept { return ((v % n) + n) % n; }

} // namespace

void NameEditor::open(std::string_view current, int capacity)
{
    capacity_ = std::max(1, capacity);
    text_.assign(current.substr(0, static_cast<std::size_t>(capacity_)));
    row_ = 0;
    col_ = 0;
    open_ = true;
}

char NameEditor::key() const noexcept
{
    if (row_ == kKeyRow) {
        return kKeys[static_cast<std::size_t>(keyAt(col_))].code;
    }
    return kLetters[static_cast<std::size_t>(row_)][static_cast<std::size_t>(col_)];
}

NameEditor::Result NameEditor::handle(const Action& a)
{
    if (!open_) {
        return Result::Cancelled;
    }
    switch (a.type) {
    case ActionType::Move:
        if (a.dir == Direction::Up || a.dir == Direction::Down) {
            if (row_ == kKeyRow) {
                col_ = kKeys[static_cast<std::size_t>(keyAt(col_))].first + 1; // under the key's middle
                col_ = std::min(col_, kGridCols - 1);
            }
            row_ = wrap(row_ + (a.dir == Direction::Down ? 1 : -1), kKeyRow + 1);
        } else if (row_ == kKeyRow) {
            const int k = wrap(keyAt(col_) + (a.dir == Direction::Right ? 1 : -1), static_cast<int>(kKeys.size()));
            col_ = kKeys[static_cast<std::size_t>(k)].first;
        } else {
            col_ = wrap(col_ + (a.dir == Direction::Right ? 1 : -1), kGridCols);
        }
        break;
    case ActionType::Confirm: {
        const char c = key();
        if (c == '\n') {
            while (!text_.empty() && text_.back() == ' ') {
                text_.pop_back();
            }
            open_ = false;
            return Result::Done;
        }
        if (c == '\b') {
            if (!text_.empty()) {
                text_.pop_back();
            }
        } else if (static_cast<int>(text_.size()) < capacity_) {
            text_.push_back(c);
        }
        break;
    }
    case ActionType::Back:
        if (!text_.empty()) {
            text_.pop_back();
        }
        break;
    case ActionType::Cut: open_ = false; return Result::Cancelled;
    case ActionType::NextItem:
        row_ = kKeyRow;
        col_ = kKeys.back().first;
        break;
    case ActionType::PrevItem:
        if (row_ == kKeyRow) {
            row_ = 0;
            col_ = 0;
        }
        break;
    default: break; // A + D-pad, B + D-pad and the rest do nothing here
    }
    return Result::Editing;
}

void NameEditor::draw(Framebuffer& fb, int col, int row, int width, int boxCol, int boxRow) const
{
    if (!open_) {
        return;
    }
    // The name in place, with the caret where the next letter goes.
    fb.fillRect({cellX(col) - 1, cellY(row), width * kCellW + 1, kCellH}, Colour::Panel);
    drawTextAt(fb, col, row, text_, Colour::Value);
    if (static_cast<int>(text_.size()) < capacity_) {
        const int x = cellX(col + static_cast<int>(text_.size()));
        fb.hline(x, cellY(row) + kCellH - 1, kCellW - 1, Colour::Cursor);
    }

    // The grid.
    const Rect box{cellX(boxCol) - 1, cellY(boxRow), kBoxCols * kCellW + 1, kBoxRows * kCellH};
    fb.fillRect(box, Colour::Panel);
    fb.rectOutline(box, Colour::Grid);
    const int gridCol = boxCol + 1;
    const int gridRow = boxRow + 1;
    for (int r = 0; r < kLetterRows; ++r) {
        for (int c = 0; c < kGridCols; ++c) {
            const std::string_view letter = kLetters[static_cast<std::size_t>(r)].substr(static_cast<std::size_t>(c), 1);
            if (r == row_ && c == col_) {
                drawCursor(fb, gridCol + 2 * c, gridRow + r, letter);
            } else {
                drawTextAt(fb, gridCol + 2 * c, gridRow + r, letter, Colour::Text);
            }
        }
    }
    for (int k = 0; k < static_cast<int>(kKeys.size()); ++k) {
        const Key& key = kKeys[static_cast<std::size_t>(k)];
        if (row_ == kKeyRow && keyAt(col_) == k) {
            drawCursor(fb, gridCol + 2 * key.first, gridRow + kKeyRow, key.label);
        } else {
            drawTextAt(fb, gridCol + 2 * key.first, gridRow + kKeyRow, key.label, Colour::Name);
        }
    }
}

std::string_view NameEditor::help() const noexcept
{
    if (row_ != kKeyRow && static_cast<int>(text_.size()) >= capacity_) {
        return "FULL. B: DELETE  R: OK  B+A: CANCEL";
    }
    return "A: TYPE  B: DELETE  R: OK  B+A: CANCEL";
}

} // namespace tracker::ui
