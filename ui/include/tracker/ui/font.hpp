#pragma once

// Glyph lookup for the Torrent font (DESIGN.md §2.2).
//
// Codes 0x20-0x7E come from the generated table (assets/fonts/torrent_6x7.h).
// Codes 0x90-0xD9 are the designer's glyph set, "Torrent Glyphs.ttf" (M5.1),
// in the order of assets/fonts/torrent_glyphs.txt: code 0x90 + i is its glyph i
// (generated into assets/fonts/torrent_glyphs.h by tools/glyphs_to_header.py).
// Codes 0x80-0x88 are the tracker's first extras: the play marker, arrows and
// pause now draw the glyph set's PLAYHEAD, ARROW_* and PAUSE; Block, FullCell
// and Dot stay hand-drawn (ui/src/font.cpp). Any other code shows a hollow box.

#include <array>
#include <string_view>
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

// From the glyph set (M5.1): code = 0x90 + its place in torrent_glyphs.txt (checked in font.cpp).
inline constexpr char Dither0 = '\x90';     // densest; Dither0 + n for n = 0-12, sparser as n grows
inline constexpr char PlayIcon = '\x9E';    // a transport play button (Play above is the position marker)
inline constexpr char Stop = '\x9F';
inline constexpr char Record = '\xA0';
inline constexpr char Folder = '\xB1';
inline constexpr char Save = '\xB2';
inline constexpr char Menu = '\xB3';     // three bars: the Settings screen on the mini-map
inline constexpr char Star = '\xB8';
inline constexpr char Hourglass = '\xBA';
inline constexpr char File = '\xBC';
inline constexpr char Clock = '\xBD';
inline constexpr char Metronome = '\xBE';
inline constexpr char Theme = '\xC0';
inline constexpr char BypassOn = '\xC4';
inline constexpr char BypassOff = '\xC5';
inline constexpr char Loading1 = '\xC6';    // Loading1 + n for the 8 frames, n = 0-7
inline constexpr char SineWave = '\xD8';
inline constexpr char Midi = '\xD9';
inline constexpr int kLoadingFrames = 8;
inline constexpr int kDitherSteps = 13;
} // namespace glyph

inline constexpr int kFirstExtraGlyph = 0x80;
inline constexpr int kExtraGlyphCount = 9;
inline constexpr int kFirstSetGlyph = 0x90; // the glyph set
inline constexpr int kSetGlyphCount = 74;

const GlyphRows& glyphRows(std::uint8_t code) noexcept;

// The FONT setting (decision 0068): which table letters, digits and punctuation (0x20-0x7E) come
// from. Torrent always; a second, local font only in builds that have it (it may not be
// redistributed). The UI's own glyphs (arrows, icons, the glyph set) are Torrent's either way.
// UI thread only, like drawing.
enum class FontFace : int { Torrent = 0, Local, Count };
void setFontFace(FontFace face) noexcept;     // an unavailable face falls back to Torrent
FontFace fontFace() noexcept;
bool fontFaceAvailable(FontFace face) noexcept;
std::string_view fontFaceName(FontFace face) noexcept; // "TORRENT", or the local font's name

// True if `code` has a real glyph (not the missing box).
bool hasGlyph(std::uint8_t code) noexcept;

} // namespace tracker::ui
