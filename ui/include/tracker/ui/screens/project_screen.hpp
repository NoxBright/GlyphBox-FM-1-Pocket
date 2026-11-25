#pragma once

// The Project screen (DESIGN.md §3.3), above the Song screen, the top row's first
// (decision 0059): SELECT+Up from Song, SELECT+Down back.
//   TEMPO      20-999 BPM   A + Left/Right: 1, A + Up/Down: 10
//   TRANSPOSE  semitones, every track   A + Left/Right: 1, A + Up/Down: an octave
//   NAME       the project's name: A opens the letter grid (decision 0050), B + A clears it
//   SLOT       project slot 00-99 for SAVE and LOAD, with the name saved in it
//   SAVE / LOAD / NEW   press A. An action that would lose work asks for a
//              second press of A: SAVE over another project's slot, LOAD or NEW
//              with unsaved changes. Any other action cancels the question.
//   DEMO       a demo song shipped with the app (M5.3): A + Left/Right chooses,
//              A opens it as a new unsaved project (asking again if there are changes)
//   EXPORT     A: the song once, as a mix and stems, in the background (M4.1);
//              A again while it runs stops it.
//   RECOVER    only when an earlier run left unsaved work (M4.5): A opens it
//              (asking again if the open project has unsaved changes); B + A
//              twice throws it away. The app starts here when there is some.

#include "tracker/ui/name_editor.hpp"
#include "tracker/ui/shell/screen.hpp"

#include <string>

namespace tracker::ui {

class ProjectScreen : public Screen {
public:
    enum Field : int { Tempo = 0, Transpose, Name, Slot, Save, Load, New, Export, Demo, Recover, FieldCount };
    static constexpr int kDiscard = 100; // pending_: B + A on RECOVER waits for a second B + A

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override { ctx.transport.playSong(0); }
    // Leaving cancels a name being typed, and forgets a question waiting for A again:
    // a press much later must ask again, not act.
    void leave() override
    {
        names_.close();
        pending_ = -1;
    }

    int field() const noexcept { return field_; }
    int slot() const noexcept { return slot_; }
    // The action waiting for its second press, or -1.
    int pending() const noexcept { return pending_; }
    const std::string& message() const noexcept { return message_; }
    // Puts the cursor on RECOVER (the app does this at start when there is unsaved work).
    void focusRecovery() noexcept { field_ = Recover; }
    // The letter grid, open while a name is being typed.
    const NameEditor& names() const noexcept { return names_; }

private:
    void run(int action, ScreenContext& ctx);
    bool needsConfirm(int action, const ProjectStore& store) const;

    int field_ = Tempo;
    int slot_ = 0;
    int pending_ = -1;
    int demo_ = 0; // the demo song DEMO opens (M5.3)
    NameEditor names_;
    std::string message_;
    bool messageOk_ = true;
};

} // namespace tracker::ui
