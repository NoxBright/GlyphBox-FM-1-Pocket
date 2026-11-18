#include "tracker/ui/test_screen.hpp"

namespace tracker::ui {

namespace {

void checkerboard(Framebuffer& fb, const Rect& r, Colour a, Colour b) noexcept
{
    for (int y = r.y; y < r.bottom(); ++y) {
        for (int x = r.x; x < r.right(); ++x) {
            fb.set(x, y, ((x + y) & 1) ? a : b);
        }
    }
}

} // namespace

void drawLayoutTestScreen(Framebuffer& fb) noexcept
{
    using namespace layout;

    fb.clear(Colour::Void);
    fb.fillRect(kTopBezel, Colour::Bezel);
    fb.fillRect(kBottomBezel, Colour::Bezel);
    fb.fillRect(kLeftPanel, Colour::SidePanel);
    fb.fillRect(kRightPanel, Colour::SidePanel);
    fb.fillRect(kCentre, Colour::Panel);

    // Header row (0) and decode line (24) as solid cell bands.
    fb.fillRect({cellX(0), cellY(0), kCentre.w, kCellH}, Colour::Grid);
    fb.fillRect({cellX(0), cellY(kRows - 1), kCentre.w, kCellH}, Colour::Grid);

    // Cell grid: a dot at the top-left corner of every other centre-panel cell.
    for (int row = 1; row < kRows - 1; ++row) {
        for (int col = 0; col < kCols; ++col) {
            fb.set(cellX(col), cellY(row), Colour::Grid);
        }
    }

    // 5x5 glyph-body placeholders: the 16 step rows of a phrase, 22 columns wide.
    for (int row = 2; row < 18; ++row) {
        for (int col = 0; col < 22; ++col) {
            const bool gap = col == 2 || col == 6 || col == 9 || col == 12 || col == 17;
            if (!gap) {
                fb.fillRect({cellX(col), cellY(row) + 1, 5, 5}, col < 2 ? Colour::TextDim : Colour::Text);
            }
        }
    }

    // Cursor box (7x7, starting 1 px left of its cell) on step row 5, column 3.
    fb.fillRect({cellX(3) - 1, cellY(5), 7, 7}, Colour::Cursor);
    fb.fillRect({cellX(3), cellY(5) + 1, 5, 5}, Colour::CursorText);

    // Palette swatches: every colour role in the left panel.
    for (int i = 0; i < kColourRoleCount; ++i) {
        const auto c = static_cast<Colour>(i);
        fb.rectOutline({kLeftPanel.x + 3, kLeftPanel.y + 3 + i * 10, 14, 9}, Colour::TextDim);
        fb.fillRect({kLeftPanel.x + 4, kLeftPanel.y + 4 + i * 10, 12, 7}, c);
    }

    // Pixel-perfect checks: 1-px checkerboards in the right panel and a bezel corner.
    checkerboard(fb, {kRightPanel.x + 4, kRightPanel.y + 4, kRightPanel.w - 8, 32},
                 Colour::TextBright, Colour::Void);
    checkerboard(fb, {0, kBottomBezel.y, 16, kBottomBezel.h}, Colour::TextBright, Colour::Void);

    // Outline each region so every edge is visible.
    fb.rectOutline(kCentre, Colour::Accent);
    fb.rectOutline(kLeftPanel, Colour::TextDim);
    fb.rectOutline(kRightPanel, Colour::TextDim);

    // Screen corners: one bright pixel each, to confirm nothing is cropped.
    fb.set(0, 0, Colour::Warn);
    fb.set(kScreenW - 1, 0, Colour::Warn);
    fb.set(0, kScreenH - 1, Colour::Warn);
    fb.set(kScreenW - 1, kScreenH - 1, Colour::Warn);
}

} // namespace tracker::ui
