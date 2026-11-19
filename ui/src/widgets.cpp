#include "tracker/ui/widgets.hpp"

#include "tracker/ui/font.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace tracker::ui {

int valueBarLength(std::uint8_t value, int maxWidth) noexcept
{
    if (maxWidth <= 0) {
        return 0;
    }
    return (value * maxWidth + 127) / 255;
}

void drawValueBar(Framebuffer& fb, int x, int cellTop, std::uint8_t value, int maxWidth, Colour fill) noexcept
{
    const int len = valueBarLength(value, maxWidth);
    if (len > 0) {
        fb.fillRect({x, cellTop + kValueBarTop, len, kValueBarHeight}, fill);
    } else if (maxWidth > 0) {
        fb.fillRect({x, cellTop + kValueBarTop, 1, 2}, fill); // tick for tiny values
    }
}

void drawParam(Framebuffer& fb, int col, int row, std::string_view label, int labelCells, std::uint8_t value,
               int barCells) noexcept
{
    drawTextAt(fb, col, row, label, Colour::Label);
    drawTextAt(fb, col + labelCells, row, hex2(value).view(), Colour::Value);
    drawValueBar(fb, layout::cellX(col + labelCells + 2), layout::cellY(row), value, barCells * layout::kCellW,
                 Colour::Scope);
}

void drawHMeter(Framebuffer& fb, int x, int y, int width, int height, int level) noexcept
{
    fb.fillRect({x, y, width, height}, Colour::Panel);
    const int lit = std::clamp(level, 0, width);
    const int midStart = width * 6 / 10;
    const int peakStart = width * 85 / 100;
    for (int i = 0; i < lit; ++i) {
        const Colour c = i >= peakStart ? Colour::MeterPeak : (i >= midStart ? Colour::MeterMid : Colour::Meter);
        fb.vline(x + i, y, height, c);
    }
}

int meterPixels(float peak, int width) noexcept
{
    constexpr float kRangeDb = 48.0f;
    if (!(peak > 0.0f) || width <= 0) {
        return 0;
    }
    const float db = 20.0f * std::log10(peak);
    const float t = std::clamp((db + kRangeDb) / kRangeDb, 0.0f, 1.0f);
    return static_cast<int>(t * static_cast<float>(width) + 0.5f);
}

void drawScope(Framebuffer& fb, int x, int midY, int width, int halfHeight, std::span<const std::int8_t> samples,
               Colour c) noexcept
{
    if (samples.empty() || width <= 0) {
        return;
    }
    auto yFor = [&](int i) {
        const std::size_t idx = static_cast<std::size_t>(i) * samples.size() / static_cast<std::size_t>(width);
        return midY - samples[idx] * halfHeight / 128;
    };
    int prev = yFor(0);
    for (int i = 0; i < width; ++i) {
        const int y = yFor(i);
        const int top = std::min(prev, y);
        const int bottom = std::max(prev, y);
        fb.vline(x + i, top, bottom - top + 1, c);
        prev = y;
    }
}

void drawMiniMap(Framebuffer& fb, int x, int y, const MiniMap& map) noexcept
{
    const int colX = x + map.current * kGlyphW;
    if (map.above) {
        drawGlyph(fb, colX, y, static_cast<std::uint8_t>(map.above), map.level < 0 ? Colour::Title : Colour::Label);
    }
    for (int i = 0; i < static_cast<int>(map.mainRow.size()); ++i) {
        const auto code = static_cast<std::uint8_t>(map.mainRow[static_cast<std::size_t>(i)]);
        const bool here = i == map.current && map.level == 0;
        drawGlyph(fb, x + i * kGlyphW, y + kGlyphH, code, here ? Colour::Title : Colour::Label);
    }
    if (map.below) {
        drawGlyph(fb, colX, y + 2 * kGlyphH, static_cast<std::uint8_t>(map.below),
                  map.level > 0 ? Colour::Title : Colour::Label);
    }
}

} // namespace tracker::ui
