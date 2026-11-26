#include "tracker/ui/font.hpp"

#include "tracker/ui/layout.hpp"
#include "torrent_6x7.h"
#include "torrent_glyphs.h"
#if TRACKER_LOCAL_FONT
#include "local_font_6x7.h" // generated into the build tree, never committed (decision 0068)
#endif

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

// The glyph set's codes in font.hpp must match the generated table's order.
static_assert(kGlyphFontCount == kSetGlyphCount, "regenerate: the glyph set changed size");
constexpr std::uint16_t setCodepoint(char c) noexcept
{
    return kGlyphFont[static_cast<std::uint8_t>(c) - kFirstSetGlyph].codepoint;
}
static_assert(setCodepoint(glyph::Dither0) == 0xE000 && setCodepoint(glyph::PlayIcon) == 0xE011 &&
                  setCodepoint(glyph::Stop) == 0xE012 && setCodepoint(glyph::Record) == 0xE013 &&
                  setCodepoint(glyph::Folder) == 0xE030 && setCodepoint(glyph::Save) == 0xE031 && setCodepoint(glyph::Menu) == 0xE032 &&
                  setCodepoint(glyph::Star) == 0xE037 && setCodepoint(glyph::Hourglass) == 0xE039 &&
                  setCodepoint(glyph::File) == 0xE03B && setCodepoint(glyph::Clock) == 0xE03C &&
                  setCodepoint(glyph::Metronome) == 0xE03D && setCodepoint(glyph::Theme) == 0xE03F &&
                  setCodepoint(glyph::BypassOn) == 0xE043 && setCodepoint(glyph::BypassOff) == 0xE044 &&
                  setCodepoint(glyph::Loading1) == 0xE050 && setCodepoint(glyph::SineWave) == 0xE090 &&
                  setCodepoint(glyph::Midi) == 0xE091,
              "font.hpp's glyph codes no longer match torrent_glyphs.txt");

// The first extras now drawn from the glyph set: the set glyph for 0x80 + i, or 0 = hand-drawn.
constexpr std::uint16_t kExtraFromSet[kExtraGlyphCount] = {0xE010, 0xE01B, 0xE01A, 0xE018, 0xE019, 0, 0, 0, 0xE016};

static int setIndexOf(std::uint16_t codepoint) noexcept
{
    for (int i = 0; i < kGlyphFontCount; ++i) {
        if (kGlyphFont[i].codepoint == codepoint) {
            return i;
        }
    }
    return -1;
}

bool hasGlyph(std::uint8_t code) noexcept
{
    return (code >= kAsciiFirst && code <= kAsciiLast) ||
           (code >= kFirstExtraGlyph && code < kFirstExtraGlyph + kExtraGlyphCount) ||
           (code >= kFirstSetGlyph && code < kFirstSetGlyph + kSetGlyphCount);
}

namespace {

using AsciiTable = std::array<GlyphRows, kAsciiLast - kAsciiFirst + 1>;

// Copy a generated C array into GlyphRows once (no type punning).
template <class Source>
AsciiTable asciiFrom(const Source& source) noexcept
{
    AsciiTable t{};
    for (std::size_t g = 0; g < t.size(); ++g) {
        for (std::size_t r = 0; r < static_cast<std::size_t>(kGlyphH); ++r) {
            t[g][r] = source[g][r];
        }
    }
    return t;
}

FontFace gFace = FontFace::Torrent;

const AsciiTable& asciiTable() noexcept
{
    static const AsciiTable torrent = asciiFrom(kTorrentGlyphs);
#if TRACKER_LOCAL_FONT
    static const AsciiTable local = asciiFrom(kLocalFontGlyphs);
    if (gFace == FontFace::Local) {
        return local;
    }
#endif
    return torrent;
}

} // namespace

bool fontFaceAvailable(FontFace face) noexcept
{
#if TRACKER_LOCAL_FONT
    return face == FontFace::Torrent || face == FontFace::Local;
#else
    return face == FontFace::Torrent;
#endif
}

void setFontFace(FontFace face) noexcept { gFace = fontFaceAvailable(face) ? face : FontFace::Torrent; }

FontFace fontFace() noexcept { return gFace; }

std::string_view fontFaceName(FontFace face) noexcept
{
#if TRACKER_LOCAL_FONT
    if (face == FontFace::Local) {
        return kLocalFontName;
    }
#endif
    return face == FontFace::Torrent ? std::string_view("TORRENT") : std::string_view("NOT IN THIS BUILD");
}

const GlyphRows& glyphRows(std::uint8_t code) noexcept
{
    const AsciiTable& ascii = asciiTable();
    static const auto set = [] {
        std::array<GlyphRows, kSetGlyphCount> t{};
        for (std::size_t g = 0; g < t.size(); ++g) {
            for (std::size_t r = 0; r < static_cast<std::size_t>(kGlyphH); ++r) {
                t[g][r] = kGlyphFont[g].rows[r];
            }
        }
        return t;
    }();
    if (code >= kAsciiFirst && code <= kAsciiLast) {
        return ascii[static_cast<std::size_t>(code - kAsciiFirst)];
    }
    if (code >= kFirstExtraGlyph && code < kFirstExtraGlyph + kExtraGlyphCount) {
        const std::uint16_t from = kExtraFromSet[code - kFirstExtraGlyph];
        const int i = from != 0 ? setIndexOf(from) : -1;
        return i >= 0 ? set[static_cast<std::size_t>(i)] : kExtra[code - kFirstExtraGlyph];
    }
    if (code >= kFirstSetGlyph && code < kFirstSetGlyph + kSetGlyphCount) {
        return set[static_cast<std::size_t>(code - kFirstSetGlyph)];
    }
    return kMissing;
}

} // namespace tracker::ui
