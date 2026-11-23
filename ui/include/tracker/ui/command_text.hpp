#pragma once

// How CMD cells read on screen (DESIGN.md §4.3, decision 0019): the 2-character
// code in the column, and a plain description on the decode line.

#include <cstdint>
#include <string>
#include <string_view>

namespace tracker::ui {

// "0A", or "??" for an id that is not in the command table.
std::string_view commandCode(std::uint8_t id) noexcept;

// What the command does with this value, e.g. "+3 +7", "2 TICKS LATE",
// "128 BPM". Upper case, at most 17 characters.
std::string commandDetail(std::uint8_t id, std::uint8_t value);

// One line on what the command does, at most 36 characters (M5.D2).
std::string_view commandHelp(std::uint8_t id) noexcept;

class Framebuffer;

// The command chooser (M5.D2): while A is held on a CMD code, a list of the
// commands beside the grid with the current one in the cursor, and its
// description on the decode line. A + Left/Right / Up/Down pick as before.
void drawCommandChooser(Framebuffer& fb, std::uint8_t current, int decodeRow);

} // namespace tracker::ui
