#include "tracker/ui/font.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/text.hpp"

#include <doctest.h>

#include <algorithm>
#include <array>
#include <string_view>

using namespace tracker::ui;

namespace {

long countColour(const Framebuffer& fb, Colour c)
{
    const auto px = fb.pixels();
    return static_cast<long>(std::count(px.begin(), px.end(), index(c)));
}

int litPixels(const GlyphRows& g)
{
    int n = 0;
    for (std::uint8_t row : g) {
        for (int c = 0; c < 8; ++c) {
            n += (row >> c) & 1;
        }
    }
    return n;
}

} // namespace

TEST_CASE("every printable ASCII code and every extra glyph exists")
{
    for (int c = 0x20; c <= 0x7E; ++c) {
        CHECK_MESSAGE(hasGlyph(static_cast<std::uint8_t>(c)), "code ", c);
    }
    for (int c = kFirstExtraGlyph; c < kFirstExtraGlyph + kExtraGlyphCount; ++c) {
        CHECK_MESSAGE(hasGlyph(static_cast<std::uint8_t>(c)), "code ", c);
        CHECK(litPixels(glyphRows(static_cast<std::uint8_t>(c))) > 0);
    }
    CHECK_FALSE(hasGlyph(0x00));
    CHECK_FALSE(hasGlyph(0x7F));
    CHECK_FALSE(hasGlyph(static_cast<std::uint8_t>(kFirstExtraGlyph + kExtraGlyphCount)));
}

TEST_CASE("unknown codes draw the missing box, not nothing")
{
    CHECK(litPixels(glyphRows(0x01)) > 0);
    CHECK(glyphRows(0x01) == glyphRows(0xFF));
}

TEST_CASE("glyphs keep column 5 clear for letter spacing")
{
    for (int c = 0x20; c <= 0x7E; ++c) {
        for (std::uint8_t row : glyphRows(static_cast<std::uint8_t>(c))) {
            CHECK_MESSAGE((row & 0x07) == 0, "ASCII ", c, " uses column 5 or beyond");
        }
    }
    for (int c = kFirstExtraGlyph; c < kFirstExtraGlyph + kExtraGlyphCount; ++c) {
        if (c == static_cast<std::uint8_t>(glyph::FullCell)) {
            continue; // deliberately fills the whole cell
        }
        for (std::uint8_t row : glyphRows(static_cast<std::uint8_t>(c))) {
            CHECK_MESSAGE((row & 0x07) == 0, "extra glyph ", c, " uses column 5 or beyond");
        }
    }
}

TEST_CASE("hex digits are distinct from look-alike letters")
{
    CHECK(glyphRows('0') != glyphRows('O'));
    CHECK(glyphRows('8') != glyphRows('B'));
    CHECK(glyphRows('0') != glyphRows('D'));
    CHECK(glyphRows('1') != glyphRows('I'));
    CHECK(glyphRows('5') != glyphRows('S'));
}

TEST_CASE("lowercase text is drawn as capitals")
{
    Framebuffer a;
    Framebuffer b;
    a.clear(Colour::Void);
    b.clear(Colour::Void);
    drawText(a, 10, 10, "phrase q", Colour::Text);
    drawText(b, 10, 10, "PHRASE Q", Colour::Text);
    CHECK(std::equal(a.pixels().begin(), a.pixels().end(), b.pixels().begin()));
}

TEST_CASE("drawText advances 6 px per byte and only writes lit pixels")
{
    Framebuffer fb;
    fb.clear(Colour::Panel);
    CHECK(drawText(fb, 4, 4, "ABC", Colour::Text) == 4 + 3 * 6);
    const long lit = countColour(fb, Colour::Text);
    CHECK(lit == litPixels(glyphRows('A')) + litPixels(glyphRows('B')) + litPixels(glyphRows('C')));
    CHECK(countColour(fb, Colour::Panel) == static_cast<long>(Framebuffer::kPixelCount) - lit);
}

TEST_CASE("cursor box is 6n+1 by 7, starting 1 px left of the cell")
{
    Framebuffer fb;
    fb.clear(Colour::Panel);
    drawCursor(fb, 5, 3, "1240");
    const int x0 = layout::cellX(5) - 1;
    const int y0 = layout::cellY(3);
    const long box = 6 * 4 + 1;
    CHECK(countColour(fb, Colour::Cursor) + countColour(fb, Colour::CursorText) == box * 7);
    CHECK(fb.at(x0, y0) == Colour::Cursor);
    CHECK(fb.at(x0 + static_cast<int>(box) - 1, y0 + 6) == Colour::Cursor);
    CHECK(fb.at(x0 - 1, y0) == Colour::Panel);
    CHECK(fb.at(x0 + static_cast<int>(box), y0) == Colour::Panel);
    CHECK(countColour(fb, Colour::CursorText) > 0);
}

TEST_CASE("hex2 formats bytes as two uppercase digits")
{
    CHECK(hex2(0x00).view() == "00");
    CHECK(hex2(0x5E).view() == "5E");
    CHECK(hex2(0xFF).view() == "FF");
    CHECK(hex2(0x0A).view() == "0A");
}

TEST_CASE("FONT (decision 0068): Torrent always; the second font only where it was built in, and back again")
{
    REQUIRE(fontFace() == FontFace::Torrent);
    CHECK(fontFaceAvailable(FontFace::Torrent));
    CHECK(fontFaceName(FontFace::Torrent) == "TORRENT");
    const GlyphRows torrentA = glyphRows('A');
    std::array<GlyphRows, 95> torrent{};
    for (int c = 0x20; c <= 0x7E; ++c) {
        torrent[static_cast<std::size_t>(c - 0x20)] = glyphRows(static_cast<std::uint8_t>(c));
    }
    const GlyphRows torrentCaret = glyphRows('^');
    const GlyphRows torrentGrave = glyphRows('`');
    const GlyphRows torrentArrow = glyphRows(static_cast<std::uint8_t>(kFirstExtraGlyph + 1));

    setFontFace(FontFace::Local);
    if (fontFaceAvailable(FontFace::Local)) {
        CHECK(fontFace() == FontFace::Local);
        CHECK(fontFaceName(FontFace::Local) != "TORRENT");
        int differ = 0; // its own letters and digits (some, like A, happen to match Torrent's)...
        for (int c = 0x20; c <= 0x7E; ++c) {
            differ += glyphRows(static_cast<std::uint8_t>(c)) != torrent[static_cast<std::size_t>(c - 0x20)] ? 1 : 0;
        }
        CHECK(differ > 20);
        CHECK(glyphRows('^') == torrentCaret);      // ...but Torrent's ^ and ` (the font has an arrow and a pound there)
        CHECK(glyphRows('`') == torrentGrave);
        CHECK(glyphRows(static_cast<std::uint8_t>(kFirstExtraGlyph + 1)) == torrentArrow); // the UI's glyphs stay
        for (int c = 0x20; c <= 0x7E; ++c) {
            CAPTURE(c);
            for (std::uint8_t row : glyphRows(static_cast<std::uint8_t>(c))) {
                CHECK((row & 0x03) == 0); // six columns wide, like the grid
            }
        }
    } else {
        CHECK(fontFace() == FontFace::Torrent); // not in this build: Torrent stays
    }
    setFontFace(FontFace::Torrent);
    CHECK(glyphRows('A') == torrentA);
    CHECK(glyphRows('3') == torrent[static_cast<std::size_t>('3' - 0x20)]);
}
