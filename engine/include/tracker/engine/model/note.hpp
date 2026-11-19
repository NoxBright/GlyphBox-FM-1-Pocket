#pragma once

// Note bytes <-> the 3-character text shown in the Note column.
//   0   -> "C-0"   1 -> "C#0" ... 119 -> "B-9"
//   kNoteOff -> "OFF"   kNoteEmpty -> "---"   anything else -> "???"

#include "tracker/engine/model/constants.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace tracker::engine::model {

struct NoteText {
    std::array<char, 3> chars{};
    constexpr std::string_view view() const noexcept { return {chars.data(), chars.size()}; }
};

constexpr NoteText noteText(std::uint8_t note) noexcept
{
    constexpr char kNames[12][2] = {{'C', '-'}, {'C', '#'}, {'D', '-'}, {'D', '#'}, {'E', '-'}, {'F', '-'},
                                    {'F', '#'}, {'G', '-'}, {'G', '#'}, {'A', '-'}, {'A', '#'}, {'B', '-'}};
    if (note == kNoteEmpty) {
        return {{'-', '-', '-'}};
    }
    if (note == kNoteOff) {
        return {{'O', 'F', 'F'}};
    }
    if (note >= kNoteCount) {
        return {{'?', '?', '?'}};
    }
    const auto& n = kNames[note % 12];
    return {{n[0], n[1], static_cast<char>('0' + note / 12)}};
}

// Parses "C-4", "C#4", "OFF", "---". Returns nullopt for anything else.
constexpr std::optional<std::uint8_t> parseNote(std::string_view s) noexcept
{
    if (s == "---") {
        return kNoteEmpty;
    }
    if (s == "OFF") {
        return kNoteOff;
    }
    if (s.size() != 3 || s[2] < '0' || s[2] > '9' || (s[1] != '-' && s[1] != '#')) {
        return std::nullopt;
    }
    constexpr std::string_view kLetters = "C D EF G A B";
    const std::size_t base = kLetters.find(s[0]);
    if (base == std::string_view::npos || s[0] == ' ') {
        return std::nullopt;
    }
    const int semitone = static_cast<int>(base) + (s[1] == '#' ? 1 : 0);
    if (s[1] == '#' && (s[0] == 'E' || s[0] == 'B')) {
        return std::nullopt; // no E# or B#
    }
    return static_cast<std::uint8_t>((s[2] - '0') * 12 + semitone);
}

} // namespace tracker::engine::model
