#pragma once

// PNG encoding of the framebuffer, in memory. The ui layer does no file I/O;
// callers (app, tests) write the bytes wherever they need.

#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/palette.hpp"

#include <cstdint>
#include <vector>

namespace tracker::ui {

// Encodes the framebuffer as an RGB PNG, each pixel enlarged to a
// `scale` x `scale` block (nearest neighbour). Returns empty on failure.
// Output is deterministic: the same pixels always give the same bytes.
std::vector<std::uint8_t> encodePng(const Framebuffer& fb, const Palette& palette, int scale = 1);

// The same picture as a 24-bit BMP file (bottom-up rows, each padded to 4 bytes): what the
// clipboard takes, since every Windows program pastes a DIB (decision 0058).
std::vector<std::uint8_t> encodeBmp(const Framebuffer& fb, const Palette& palette, int scale = 1);

} // namespace tracker::ui
