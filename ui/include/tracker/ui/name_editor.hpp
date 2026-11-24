#pragma once

// Typing a name with the pad (decision 0050): a letter grid opens over the
// screen, and the name being typed shows in place with a caret.
//
//   A B C D E F G H I J      D-pad      move over the grid (wraps)
//   K L M N O P Q R S T      A          type the letter, or press SPACE, DEL, OK
//   U V W X Y Z - . ! ?      B          delete the last letter
//   0 1 2 3 4 5 6 7 8 9      B + A      cancel: the name stays as it was
//   SPACE   DEL   OK         R / L      jump to OK / back to the letters
//
// OK keeps the name (trailing spaces dropped). Leaving the screen, or an undo,
// cancels. The screen that owns it turns the result into one edit.

#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/input/pad_grammar.hpp"

#include <string>
#include <string_view>

namespace tracker::ui {

class NameEditor {
public:
    enum class Result { Editing, Done, Cancelled };

    static constexpr int kGridCols = 10;
    static constexpr int kLetterRows = 4;
    static constexpr int kKeyRow = kLetterRows; // SPACE, DEL, OK
    // The box the grid draws in, in cells: a border round the grid.
    static constexpr int kBoxCols = 2 * kGridCols + 1;
    static constexpr int kBoxRows = kLetterRows + 3;

    // Opens with `current` (cut to `capacity`), the cursor on A.
    void open(std::string_view current, int capacity);
    void close() noexcept { open_ = false; }
    bool isOpen() const noexcept { return open_; }

    Result handle(const Action& a);

    // The name typed so far; after Done, the name to keep.
    const std::string& text() const noexcept { return text_; }
    int row() const noexcept { return row_; }
    int col() const noexcept { return col_; }
    // What A types here: a letter, ' ' (SPACE), '\b' (DEL) or '\n' (OK).
    char key() const noexcept;

    // The name with its caret at (col, row), `width` cells cleared behind it,
    // and the grid in a box with its top-left cell at (boxCol, boxRow).
    void draw(Framebuffer& fb, int col, int row, int width, int boxCol, int boxRow) const;
    // The decode line's help.
    std::string_view help() const noexcept;

private:
    bool open_ = false;
    std::string text_;
    int capacity_ = 0;
    int row_ = 0;
    int col_ = 0;
};

} // namespace tracker::ui
