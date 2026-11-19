#pragma once

// Block selection, copy and paste for the grid screens (DESIGN.md §3.2,
// decision 0022). A screen is rows x column groups (Phrase: note, instrument,
// volume, FX, CMD). The selection runs from an anchor to the cursor:
//   SELECT + B     start a selection at the cursor (again: select everything)
//   D-pad, B+D-pad stretch it
//   B              copy, and end the selection
//   B + A          cut (copy, then clear), and end the selection
//   anything else  end the selection
//   SELECT + A     paste the copied block at the cursor row
// Copies keep their columns (a copied CMD block pastes into the CMD column);
// on the Song screen, whose columns are all tracks, a paste starts at the
// cursor's track. Rows past the end are dropped.

#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/input/pad_grammar.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace tracker::ui {

struct Selection {
    bool active = false;
    bool all = false; // SELECT + B twice: every row and group
    int anchorRow = 0;
    int anchorGroup = 0;
    int lastRow = 0;   // the grid's size, for `all`
    int lastGroup = 0;
    std::string status; // one line for the decode row, until the next action

    void start(int row, int group) noexcept
    {
        active = true;
        all = false;
        anchorRow = row;
        anchorGroup = group;
    }
    void selectAll(int rows, int groups) noexcept
    {
        all = true;
        lastRow = rows - 1;
        lastGroup = groups - 1;
    }
    void end() noexcept { active = all = false; }
    int top(int row) const noexcept { return all ? 0 : std::min(anchorRow, row); }
    int bottom(int row) const noexcept { return all ? lastRow : std::max(anchorRow, row); }
    int left(int group) const noexcept { return all ? 0 : std::min(anchorGroup, group); }
    int right(int group) const noexcept { return all ? lastGroup : std::max(anchorGroup, group); }
};

// What was copied: whole rows, and which groups of them count.
template <typename Row>
struct Clipboard {
    std::vector<Row> rows;
    int firstGroup = 0;
    int lastGroup = 0;
    bool empty() const noexcept { return rows.empty(); }
};

// Fills the selection's cells (columns colFrom..colTo inclusive, screen rows
// rowFrom..rowTo) behind the text.
inline void drawSelectionBlock(Framebuffer& fb, int colFrom, int colTo, int rowFrom, int rowTo) noexcept
{
    using namespace layout;
    const Rect r{cellX(colFrom) - 1, cellY(rowFrom) - 1, (colTo - colFrom + 1) * kCellW + 1, (rowTo - rowFrom + 1) * kCellH};
    fb.fillRect(r, Colour::Selection);
}

inline std::string rowsText(const char* verb, int n)
{
    return std::string(verb) + " " + std::to_string(n) + (n == 1 ? " ROW" : " ROWS");
}

// The selection flow for a grid of N rows of `Row` (Phrase, Chain, Table).
// Returns true if the action was used up. Move and PageJump are left to the
// screen while selecting: moving the cursor stretches the block.
//   copyGroups(from, to, g0, g1)  copies groups g0..g1 of a row
//   clearGroups(row, g0, g1)      empties them
//   commit(index, row)            writes a row through the document
template <typename Row, std::size_t N, typename CopyGroups, typename ClearGroups, typename Commit>
bool blockAction(const Action& a, Selection& sel, Clipboard<Row>& clip, int row, int group, int groupCount,
                 const std::array<Row, N>& rows, CopyGroups copyGroups, ClearGroups clearGroups, Commit commit)
{
    sel.status.clear();
    if (sel.active) {
        const int top = sel.top(row);
        const int bottom = sel.bottom(row);
        const int g0 = sel.left(group);
        const int g1 = sel.right(group);
        switch (a.type) {
        case ActionType::Move:
        case ActionType::PageJump: return false;
        case ActionType::SelectionStart: sel.selectAll(static_cast<int>(N), groupCount); return true;
        case ActionType::Back:
        case ActionType::Cut:
            clip.rows.assign(rows.begin() + top, rows.begin() + bottom + 1);
            clip.firstGroup = g0;
            clip.lastGroup = g1;
            if (a.type == ActionType::Cut) {
                for (int r = top; r <= bottom; ++r) {
                    Row x = rows[static_cast<std::size_t>(r)];
                    clearGroups(x, g0, g1);
                    commit(r, x);
                }
            }
            sel.end();
            sel.status = rowsText(a.type == ActionType::Cut ? "CUT" : "COPIED", bottom - top + 1);
            return true;
        default: sel.end(); return true; // anything else just ends the selection
        }
    }
    if (a.type == ActionType::SelectionStart) {
        sel.start(row, group);
        return true;
    }
    if (a.type == ActionType::Paste) {
        if (clip.empty()) {
            sel.status = "NOTHING COPIED YET";
            return true;
        }
        int n = 0;
        for (std::size_t i = 0; i < clip.rows.size() && row + static_cast<int>(i) < static_cast<int>(N); ++i) {
            const int target = row + static_cast<int>(i);
            Row x = rows[static_cast<std::size_t>(target)];
            copyGroups(clip.rows[i], x, clip.firstGroup, clip.lastGroup);
            commit(target, x);
            ++n;
        }
        sel.status = rowsText("PASTED", n);
        return true;
    }
    return false;
}

// Replaces the decode line while selecting or just after a block action.
// Returns false if there is nothing to show (draw the normal decode line).
inline bool drawSelectionStatus(Framebuffer& fb, const Selection& sel, int rows)
{
    using namespace layout;
    const int r = kRows - 1;
    if (sel.active) {
        drawTextAt(fb, 0, r, rowsText("SELECT", rows), Colour::Title);
        drawTextAt(fb, 15, r, "B COPY B+A CUT SEL+B ALL", Colour::Label);
        return true;
    }
    if (!sel.status.empty()) {
        drawTextAt(fb, 0, r, sel.status, Colour::Text);
        return true;
    }
    return false;
}

} // namespace tracker::ui
