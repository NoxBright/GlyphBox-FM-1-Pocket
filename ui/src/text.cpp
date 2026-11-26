#include "tracker/ui/text.hpp"

#include "tracker/ui/layout.hpp"

#include <algorithm>
#include <cstddef>

namespace tracker::ui {

namespace {

constexpr std::uint8_t toDisplayCode(char c) noexcept
{
    auto code = static_cast<std::uint8_t>(c);
    if (code >= 'a' && code <= 'z') {
        code = static_cast<std::uint8_t>(code - ('a' - 'A'));
    }
    return code;
}

} // namespace

void drawGlyph(Framebuffer& fb, int x, int y, std::uint8_t code, Colour fg) noexcept
{
    const GlyphRows& rows = glyphRows(code);
    for (int r = 0; r < kGlyphH; ++r) {
        const std::uint8_t bits = rows[static_cast<std::size_t>(r)];
        if (bits == 0) {
            continue;
        }
        for (int c = 0; c < kGlyphW; ++c) {
            if (bits & (0x80u >> c)) {
                fb.set(x + c, y + r, fg);
            }
        }
    }
}

int drawText(Framebuffer& fb, int x, int y, std::string_view text, Colour fg) noexcept
{
    for (char ch : text) {
        drawGlyph(fb, x, y, toDisplayCode(ch), fg);
        x += kGlyphW;
    }
    return x;
}

void drawTextAt(Framebuffer& fb, int col, int row, std::string_view text, Colour fg) noexcept
{
    // Cells end at the centre panel's edge: a long name or message never draws into the side panel.
    if (col >= layout::kCols) {
        return;
    }
    drawText(fb, layout::cellX(col), layout::cellY(row), text.substr(0, static_cast<std::size_t>(layout::kCols - std::max(0, col))), fg);
}

void drawCursor(Framebuffer& fb, int col, int row, std::string_view text) noexcept
{
    // The bar ends where drawTextAt stops drawing: at the centre panel's edge.
    const int len = std::min(static_cast<int>(text.size()), layout::kCols - std::max(0, col));
    if (len <= 0) {
        return;
    }
    fb.fillRect({layout::cellX(col) - 1, layout::cellY(row), len * kGlyphW + 1, kGlyphH}, Colour::Cursor);
    drawTextAt(fb, col, row, text, Colour::CursorText);
}

Hex2 hex2(std::uint8_t value) noexcept
{
    constexpr char digits[] = "0123456789ABCDEF";
    return Hex2{{digits[value >> 4], digits[value & 0x0F], '\0'}};
}

} // namespace tracker::ui
