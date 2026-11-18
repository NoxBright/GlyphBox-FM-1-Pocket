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

} // namespace tracker::ui
