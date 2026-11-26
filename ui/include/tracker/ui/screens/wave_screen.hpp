#pragma once

// The Wave screen (DESIGN.md §3.3, decisions 0032 and 0055): the WAVE instrument's own page,
// below it on the Instrument screen (SELECT+Down from a WAVE instrument, SELECT+Up back).
//   title:  the instrument, and how many other WAVE instruments play the same drawn wave
//   row 2:  WAVE: what the instrument plays, one list: the 8 basic shapes, then DRAWN 0-F.
//           A+Left/Right changes the instrument. FRAME being edited, FRAMES in use (1-16).
//   row 3:  TOOL (A applies it to this frame: a basic shape, FLAT, NOISE, INVERT,
//           MIRROR, SMOOTH, DOUBLE, COPY PREV) and TWEEN (A blends the frames between
//           the first and the last)
//   graph:  the frame's 64 points. Left/Right moves along them; A+Left/Right
//           +-1, A+Up/Down +-16; B+A sets 0. B+Left/Right jumps 8 points.
// A basic shape is shown but not stored: the first edit copies it into a free drawn wave
// (blank and played by no instrument) and switches the instrument to it, in one undo step.
// Drawn waves stay shared: every WAVE instrument on the same DRAWN number plays the edit.
// L/R: previous/next frame. START plays the instrument, so what you hear is what is shown.

#include "tracker/ui/shell/screen.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace tracker::ui {

class WaveScreen : public Screen {
public:
    enum Field : int { Wave = 0, Frame, Frames, Tool, Tween, Graph, FieldCount };
    static constexpr int kToolCount = 15;
    static const std::array<std::string_view, kToolCount> kToolNames;

    // The instrument whose page this is, and the track previews play on.
    void open(int instrument, int track) noexcept;
    void leave() override { message_.clear(); } // also on Undo

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override;
    int currentTrack() const override { return track_; }

    int instrument() const noexcept { return instrument_; }
    int frame() const noexcept { return frame_; }
    int field() const noexcept { return field_; }
    int point() const noexcept { return point_; }
    int tool() const noexcept { return tool_; }
    const std::string& message() const noexcept { return message_; }

    // The points `tool` makes from `frame` (`previous` is the frame before it, for COPY PREV).
    static std::array<std::int8_t, 64> applyTool(int tool, const std::array<std::int8_t, 64>& frame,
                                                 const std::array<std::int8_t, 64>& previous, std::uint32_t seed) noexcept;

private:
    void move(Direction d, int frames) noexcept;
    // The drawn wave the instrument plays, copying its basic shape into a free one first if
    // it plays a basic shape; -1 (and a message) if it is not a WAVE instrument or none is free.
    int editableWave(ScreenContext& ctx);
    void apply(ScreenContext& ctx, int wave);
    void tween(ScreenContext& ctx, int wave);

    int frame_ = 0;
    int field_ = Graph;
    int point_ = 0;
    int tool_ = 0;
    int instrument_ = 0;
    int track_ = 0;
    std::uint32_t noiseSeed_ = 0x2545F491u;
    std::string message_;
};

} // namespace tracker::ui
