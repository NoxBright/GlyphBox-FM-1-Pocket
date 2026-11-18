#include "tracker/ui/png.hpp"
#include "tracker/ui/test_screen.hpp"

#include <doctest.h>

#include <cstdint>
#include <vector>

using namespace tracker::ui;

namespace {

std::uint32_t be32(const std::vector<std::uint8_t>& b, std::size_t at)
{
    return (std::uint32_t{b[at]} << 24) | (std::uint32_t{b[at + 1]} << 16) | (std::uint32_t{b[at + 2]} << 8) |
           std::uint32_t{b[at + 3]};
}

} // namespace

TEST_CASE("PNG has the right signature and dimensions")
{
    Framebuffer fb;
    drawMockPhraseScreen(fb);
    const auto png = encodePng(fb, defaultPalette(), 1);
    REQUIRE(png.size() > 33);
    const std::uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    for (std::size_t i = 0; i < 8; ++i) {
        CHECK(png[i] == sig[i]);
    }
    // IHDR chunk: width and height, big-endian, at bytes 16 and 20.
    CHECK(be32(png, 16) == 320u);
    CHECK(be32(png, 20) == 180u);
}

TEST_CASE("PNG scale multiplies the dimensions")
{
    Framebuffer fb;
    drawMockPhraseScreen(fb);
    const auto png = encodePng(fb, defaultPalette(), 4);
    REQUIRE(png.size() > 33);
    CHECK(be32(png, 16) == 1280u);
    CHECK(be32(png, 20) == 720u);
}

TEST_CASE("PNG output is deterministic and changes with the pixels")
{
    Framebuffer fb;
    drawMockPhraseScreen(fb);
    const auto a = encodePng(fb, defaultPalette());
    const auto b = encodePng(fb, defaultPalette());
    CHECK(a == b);

    fb.set(100, 100, Colour::Warn);
    CHECK(encodePng(fb, defaultPalette()) != a);
}

TEST_CASE("PNG rejects silly scales")
{
    Framebuffer fb;
    CHECK(encodePng(fb, defaultPalette(), 0).empty());
    CHECK(encodePng(fb, defaultPalette(), 17).empty());
}
