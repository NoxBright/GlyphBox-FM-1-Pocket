#pragma once

// Text and cursor drawing on the 6x7 character grid (DESIGN.md §2.2).
// Strings are bytes: ASCII plus the extra glyphs in tracker/ui/font.hpp.
// Lowercase letters are drawn as capitals (the UI is all caps).

#include "tracker/ui/font.hpp"
#include "tracker/ui/framebuffer.hpp"

#include <cstdint>
#include <string_view>

namespace tracker::ui {

// Draws one glyph with its top-left at pixel (x, y). Only "on" pixels are
// written, so whatever is underneath shows through.
void drawGlyph(Framebuffer& fb, int x, int y, std::uint8_t code, Colour fg) noexcept;

// Draws a string at pixel (x, y), one 6-px cell per byte. Returns the x just
// past the last glyph.
int drawText(Framebuffer& fb, int x, int y, std::string_view text, Colour fg) noexcept;

// Draws a string at a centre-panel cell (col, row).
void drawTextAt(Framebuffer& fb, int col, int row, std::string_view text, Colour fg) noexcept;

// The cursor: a solid box behind `text`, starting 1 px left of the cell so the
// inverted glyphs get a 1-px margin on every side. Width is 6 * len + 1 px.
void drawCursor(Framebuffer& fb, int col, int row, std::string_view text) noexcept;

// Two-digit uppercase hex for a byte, e.g. 0x5E -> "5E". Returned by value.
struct Hex2 {
    char chars[3];
    std::string_view view() const noexcept { return {chars, 2}; }
};
Hex2 hex2(std::uint8_t value) noexcept;

} // namespace tracker::ui
