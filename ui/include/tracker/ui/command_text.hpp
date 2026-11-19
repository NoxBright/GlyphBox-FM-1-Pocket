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

} // namespace tracker::ui
