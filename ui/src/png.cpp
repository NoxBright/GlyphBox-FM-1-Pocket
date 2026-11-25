#include "tracker/ui/png.hpp"

#include <cstddef>

#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace tracker::ui {

namespace {

void appendBytes(void* context, void* data, int size)
{
    auto* out = static_cast<std::vector<std::uint8_t>*>(context);
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    out->insert(out->end(), bytes, bytes + size);
}

} // namespace

std::vector<std::uint8_t> encodePng(const Framebuffer& fb, const Palette& palette, int scale)
{
    if (scale < 1 || scale > 16) {
        return {};
    }
    const int w = Framebuffer::kWidth * scale;
    const int h = Framebuffer::kHeight * scale;
    std::vector<std::uint8_t> rgb(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);

    const auto px = fb.pixels();
    std::size_t o = 0;
    for (int y = 0; y < h; ++y) {
        const std::size_t srcRow = static_cast<std::size_t>(y / scale) * Framebuffer::kWidth;
        for (int x = 0; x < w; ++x) {
            const std::uint32_t argb = palette.argb[px[srcRow + static_cast<std::size_t>(x / scale)]];
            rgb[o++] = static_cast<std::uint8_t>(argb >> 16);
            rgb[o++] = static_cast<std::uint8_t>(argb >> 8);
            rgb[o++] = static_cast<std::uint8_t>(argb);
        }
    }

    std::vector<std::uint8_t> png;
    if (!stbi_write_png_to_func(appendBytes, &png, w, h, 3, rgb.data(), w * 3)) {
        return {};
    }
    return png;
}

std::vector<std::uint8_t> encodeBmp(const Framebuffer& fb, const Palette& palette, int scale)
{
    if (scale < 1 || scale > 16) {
        return {};
    }
    const int w = Framebuffer::kWidth * scale;
    const int h = Framebuffer::kHeight * scale;
    const std::size_t rowBytes = (static_cast<std::size_t>(w) * 3 + 3) & ~static_cast<std::size_t>(3);
    const std::size_t pixelBytes = rowBytes * static_cast<std::size_t>(h);
    constexpr std::size_t kHeaders = 14 + 40; // BITMAPFILEHEADER + BITMAPINFOHEADER
    std::vector<std::uint8_t> bmp(kHeaders + pixelBytes, 0);

    auto put16 = [&](std::size_t at, std::uint32_t v) {
        bmp[at] = static_cast<std::uint8_t>(v);
        bmp[at + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    auto put32 = [&](std::size_t at, std::uint32_t v) {
        put16(at, v & 0xFFFF);
        put16(at + 2, v >> 16);
    };
    bmp[0] = 'B';
    bmp[1] = 'M';
    put32(2, static_cast<std::uint32_t>(bmp.size()));
    put32(10, static_cast<std::uint32_t>(kHeaders)); // where the pixels start
    put32(14, 40);                                   // BITMAPINFOHEADER
    put32(18, static_cast<std::uint32_t>(w));
    put32(22, static_cast<std::uint32_t>(h));        // positive: bottom-up
    put16(26, 1);                                    // planes
    put16(28, 24);                                   // bits per pixel
    put32(34, static_cast<std::uint32_t>(pixelBytes));
    put32(38, 2835);                                 // 72 dpi
    put32(42, 2835);

    const auto px = fb.pixels();
    for (int y = 0; y < h; ++y) {
        std::size_t o = kHeaders + rowBytes * static_cast<std::size_t>(h - 1 - y);
        const std::size_t srcRow = static_cast<std::size_t>(y / scale) * Framebuffer::kWidth;
        for (int x = 0; x < w; ++x) {
            const std::uint32_t argb = palette.argb[px[srcRow + static_cast<std::size_t>(x / scale)]];
            bmp[o++] = static_cast<std::uint8_t>(argb);       // blue
            bmp[o++] = static_cast<std::uint8_t>(argb >> 8);  // green
            bmp[o++] = static_cast<std::uint8_t>(argb >> 16); // red
        }
    }
    return bmp;
}

} // namespace tracker::ui
