#pragma once

// Glyph lookup for the Torrent font (DESIGN.md §2.2).
//
// Codes 0x20-0x7E come from the generated table (assets/fonts/torrent_6x7.h).
// Codes 0x80 and up are extra tracker glyphs drawn by hand in the same 5x5
// style (ui/src/font.cpp). Any other code shows a hollow "missing" box.

#include <array>
#include <cstdint>

namespace tracker::ui {

inline constexpr int kGlyphW = 6;
inline constexpr int kGlyphH = 7;

// One glyph: 7 rows, bit 7 (0x80) = leftmost pixel.
using GlyphRows = std::array<std::uint8_t, kGlyphH>;

// Extra glyphs. Use them inside strings, e.g. "\x80" or a char constant below.
namespace glyph {
inline constexpr char Play = '\x80';       // play / position marker
inline constexpr char ArrowRight = '\x81';
inline constexpr char ArrowLeft = '\x82';
inline constexpr char ArrowUp = '\x83';
inline constexpr char ArrowDown = '\x84';
inline constexpr char Block = '\x85';      // solid 5x5 body (stop, filled meter step)
inline constexpr char FullCell = '\x86';   // solid 6x7 cell (continuous bars)
inline constexpr char Dot = '\x87';        // centred dot
inline constexpr char Pause = '\x88';
} // namespace glyph

inline constexpr int kFirstExtraGlyph = 0x80;
inline constexpr int kExtraGlyphCount = 9;

const GlyphRows& glyphRows(std::uint8_t code) noexcept;

// True if `code` has a real glyph (not the missing box).
bool hasGlyph(std::uint8_t code) noexcept;

} // namespace tracker::ui
