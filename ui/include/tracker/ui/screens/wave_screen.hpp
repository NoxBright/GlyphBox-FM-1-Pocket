#pragma once

// The Wave screen (DESIGN.md §3.3, decision 0032), below the Instrument screen
// when the instrument is not a Sample: SELECT+Down from Instrument, SELECT+Up back.
// Draws the 16 drawn waves a Wave instrument can play (DRAWN 0-F).
//   row 2:  WAVE 0-F, FRAME being edited, FRAMES in use (1-16, to morph through)
//   row 3:  TOOL (A applies it to this frame: a built-in shape, FLAT, NOISE,
//           INVERT, MIRROR, SMOOTH, DOUBLE, COPY PREV) and TWEEN (A blends the
//           frames between the first and the last)
//   graph:  the frame's 64 points. Left/Right moves along them; A+Left/Right
//           +-1, A+Up/Down +-16; B+A sets 0. B+Left/Right jumps 8 points.
// L/R: previous/next frame. START previews the instrument it came from.

#include "tracker/ui/shell/screen.hpp"

#include <array>
#include <cstdint>
#include <string_view>

namespace tracker::ui {

class WaveScreen : public Screen {
public:
    enum Field : int { Wave = 0, Frame, Frames, Tool, Tween, Graph, FieldCount };
    static constexpr int kToolCount = 15;
    static const std::array<std::string_view, kToolCount> kToolNames;

    void open(int wave, int instrument, int track) noexcept;

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override;
    int currentTrack() const override { return track_; }

    int wave() const noexcept { return wave_; }
    int frame() const noexcept { return frame_; }
    int field() const noexcept { return field_; }
    int point() const noexcept { return point_; }
    int tool() const noexcept { return tool_; }

    // The points `tool` makes from `frame` (`previous` is the frame before it, for COPY PREV).
    static std::array<std::int8_t, 64> applyTool(int tool, const std::array<std::int8_t, 64>& frame,
                                                 const std::array<std::int8_t, 64>& previous, std::uint32_t seed) noexcept;

private:
    void move(Direction d, int frames) noexcept;
    void apply(ScreenContext& ctx);
    void tween(ScreenContext& ctx);

    int wave_ = 0;
    int frame_ = 0;
    int field_ = Graph;
    int point_ = 0;
    int tool_ = 0;
    int instrument_ = 0;
    int track_ = 0;
    std::uint32_t noiseSeed_ = 0x2545F491u;
};

} // namespace tracker::ui
