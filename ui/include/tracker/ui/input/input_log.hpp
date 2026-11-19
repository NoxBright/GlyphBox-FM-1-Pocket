#pragma once

// A recording of the virtual pad, frame by frame (DESIGN.md §3.2). Because the
// grammar counts frames, replaying a log reproduces the exact same actions and
// screens; golden-screen tests are built on this.
//
// Text format (only frames where the held buttons change are stored):
//
//   # tracker input log v1
//   0 0000
//   12 0002          <- frame 12: Down held (hex PadBits)
//   30 0000
//   end 90           <- total length in frames
//
// The ui layer only converts to and from text; callers do the file I/O.

#include "tracker/common/pad.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tracker::ui {

class InputLog {
public:
    struct Change {
        std::uint32_t frame;
        PadBits bits;
        bool operator==(const Change&) const = default;
    };

    // Recording: call once per frame, in order, starting at frame 0.
    void record(PadBits bits);

    // Buttons held at `frame` (0 after the end).
    PadBits at(std::uint32_t frame) const noexcept;

    std::uint32_t length() const noexcept { return length_; }
    const std::vector<Change>& changes() const noexcept { return changes_; }

    std::string serialize() const;

    // Returns false and sets `error` (with a line number) on malformed input.
    static bool parse(std::string_view text, InputLog& out, std::string& error);

private:
    std::vector<Change> changes_;
    std::uint32_t length_ = 0;
};

} // namespace tracker::ui
