#pragma once

// The Project screen (DESIGN.md §3.3), above the Chain screen: SELECT+Up from
// Chain, SELECT+Down back.
//   TEMPO      20-999 BPM   A + Left/Right: 1, A + Up/Down: 10
//   TRANSPOSE  semitones, every track   A + Left/Right: 1, A + Up/Down: an octave
// Save and load arrive here in M1.7.

#include "tracker/ui/shell/screen.hpp"

namespace tracker::ui {

class ProjectScreen : public Screen {
public:
    enum Field : int { Tempo = 0, Transpose, FieldCount };

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override { ctx.transport.playSong(0); }

    int field() const noexcept { return field_; }

private:
    int field_ = Tempo;
};

} // namespace tracker::ui
