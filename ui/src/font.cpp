#include "tracker/ui/font.hpp"

#include "tracker/ui/layout.hpp"
#include "torrent_6x7.h"

#include <cstddef>

namespace tracker::ui {

static_assert(kTorrentCellW == kGlyphW && kTorrentCellH == kGlyphH, "font table must match the glyph size");
static_assert(kGlyphW == layout::kCellW && kGlyphH == layout::kCellH, "font cell must match the layout grid");

namespace {

// Hand-drawn extra glyphs, 5x5 body in rows 1-5 like the font itself.
// Bit 7 (0x80) is the leftmost pixel; column 5 (0x04) stays clear for spacing,
// except FullCell which deliberately fills the whole cell.
constexpr GlyphRows kExtra[kExtraGlyphCount] = {
    // 0x80 Play
    {0x00, 0x80, 0xC0, 0xE0, 0xC0, 0x80, 0x00},
    // 0x81 ArrowRight
    {0x00, 0x20, 0x10, 0xF8, 0x10, 0x20, 0x00},
    // 0x82 ArrowLeft
    {0x00, 0x20, 0x40, 0xF8, 0x40, 0x20, 0x00},
    // 0x83 ArrowUp
    {0x00, 0x20, 0x70, 0xA8, 0x20, 0x20, 0x00},
    // 0x84 ArrowDown
    {0x00, 0x20, 0x20, 0xA8, 0x70, 0x20, 0x00},
    // 0x85 Block
    {0x00, 0xF8, 0xF8, 0xF8, 0xF8, 0xF8, 0x00},
    // 0x86 FullCell
    {0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC},
    // 0x87 Dot
    {0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00},
    // 0x88 Pause
    {0x00, 0xD8, 0xD8, 0xD8, 0xD8, 0xD8, 0x00},
};

constexpr GlyphRows kMissing = {0x00, 0xF8, 0x88, 0x88, 0x88, 0xF8, 0x00};

constexpr int kAsciiFirst = 0x20;
constexpr int kAsciiLast = 0x7E;

} // namespace

bool hasGlyph(std::uint8_t code) noexcept
{
    return (code >= kAsciiFirst && code <= kAsciiLast) ||
           (code >= kFirstExtraGlyph && code < kFirstExtraGlyph + kExtraGlyphCount);
}

const GlyphRows& glyphRows(std::uint8_t code) noexcept
{
    // Copy the generated C array into GlyphRows once (no type punning).
    static const auto ascii = [] {
        std::array<GlyphRows, kAsciiLast - kAsciiFirst + 1> t{};
        for (std::size_t g = 0; g < t.size(); ++g) {
            for (std::size_t r = 0; r < static_cast<std::size_t>(kGlyphH); ++r) {
                t[g][r] = kTorrentGlyphs[g][r];
            }
        }
        return t;
    }();
    if (code >= kAsciiFirst && code <= kAsciiLast) {
        return ascii[static_cast<std::size_t>(code - kAsciiFirst)];
    }
    if (code >= kFirstExtraGlyph && code < kFirstExtraGlyph + kExtraGlyphCount) {
        return kExtra[code - kFirstExtraGlyph];
    }
    return kMissing;
}

} // namespace tracker::ui
