#pragma once

// The Project screen (DESIGN.md §3.3), above the Chain screen: SELECT+Up from
// Chain, SELECT+Down back.
//   TEMPO      20-999 BPM   A + Left/Right: 1, A + Up/Down: 10
//   TRANSPOSE  semitones, every track   A + Left/Right: 1, A + Up/Down: an octave
//   SLOT       project slot 00-99 for SAVE and LOAD (until the file browser, M2.7)
//   SAVE / LOAD / NEW   press A. An action that would lose work asks for a
//              second press of A: SAVE over another project's slot, LOAD or NEW
//              with unsaved changes. Any other action cancels the question.
//   EXPORT     A: the song once, as a mix and stems, in the background (M4.1);
//              A again while it runs stops it.

#include "tracker/ui/shell/screen.hpp"

#include <string>

namespace tracker::ui {

class ProjectScreen : public Screen {
public:
    enum Field : int { Tempo = 0, Transpose, Slot, Save, Load, New, Export, FieldCount };

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override { ctx.transport.playSong(0); }

    int field() const noexcept { return field_; }
    int slot() const noexcept { return slot_; }
    // The action waiting for its second press, or -1.
    int pending() const noexcept { return pending_; }
    const std::string& message() const noexcept { return message_; }

private:
    void run(int action, ScreenContext& ctx);
    bool needsConfirm(int action, const ProjectStore& store) const;

    int field_ = Tempo;
    int slot_ = 0;
    int pending_ = -1;
    std::string message_;
    bool messageOk_ = true;
};

} // namespace tracker::ui
