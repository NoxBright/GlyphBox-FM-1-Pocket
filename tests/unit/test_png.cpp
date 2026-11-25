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
    drawLayoutTestScreen(fb);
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
    drawLayoutTestScreen(fb);
    const auto png = encodePng(fb, defaultPalette(), 4);
    REQUIRE(png.size() > 33);
    CHECK(be32(png, 16) == 1280u);
    CHECK(be32(png, 20) == 720u);
}

TEST_CASE("PNG output is deterministic and changes with the pixels")
{
    Framebuffer fb;
    drawLayoutTestScreen(fb);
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

TEST_CASE("BMP for the clipboard: a 24-bit bottom-up picture of the framebuffer (decision 0058)")
{
    Framebuffer fb;
    drawLayoutTestScreen(fb);
    const Palette pal = defaultPalette();
    const auto bmp = encodeBmp(fb, pal, 2);
    auto le32 = [&](std::size_t at) {
        return std::uint32_t{bmp[at]} | (std::uint32_t{bmp[at + 1]} << 8) | (std::uint32_t{bmp[at + 2]} << 16) |
               (std::uint32_t{bmp[at + 3]} << 24);
    };
    REQUIRE(bmp.size() == 54u + 640u * 3u * 360u); // 640 * 3 is already a multiple of 4
    CHECK(bmp[0] == 'B');
    CHECK(bmp[1] == 'M');
    CHECK(le32(2) == bmp.size());
    CHECK(le32(10) == 54u);
    CHECK(le32(14) == 40u);
    CHECK(le32(18) == 640u);
    CHECK(le32(22) == 360u);
    CHECK((bmp[28] | (bmp[29] << 8)) == 24);
    // Every pixel, bottom row first, blue-green-red.
    for (int y : {0, 1, 100, 359}) {
        for (int x : {0, 1, 300, 639}) {
            const std::uint32_t argb = pal.argb[fb.pixels()[static_cast<std::size_t>((y / 2) * Framebuffer::kWidth + x / 2)]];
            const std::size_t at = 54u + static_cast<std::size_t>(359 - y) * 640u * 3u + static_cast<std::size_t>(x) * 3u;
            CHECK(bmp[at] == static_cast<std::uint8_t>(argb));
            CHECK(bmp[at + 1] == static_cast<std::uint8_t>(argb >> 8));
            CHECK(bmp[at + 2] == static_cast<std::uint8_t>(argb >> 16));
        }
    }
    CHECK(encodeBmp(fb, pal, 0).empty());
    CHECK(encodeBmp(fb, pal, 1).size() == 54u + 960u * 180u);
}
