#pragma once

// Temporary M0 shell: routes pad actions to the mock screens so the controller
// grammar can be tried on a real pad before any model exists. Replaced by the
// real screen/view system in M1.

#include "tracker/common/pad.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/input/pad_grammar.hpp"
#include "tracker/ui/test_screen.hpp"

namespace tracker::ui {

class DemoShell {
public:
    // Screens on the main row of the screen map (DESIGN.md §3.3).
    enum Screen : int { Song = 0, Chain, Phrase, Instrument, Table, ScreenCount };

    void setScreen(int screen) noexcept { screen_ = screen < 0 ? 0 : (screen >= ScreenCount ? ScreenCount - 1 : screen); }
    void update(const ActionList& actions, PadBits held) noexcept;
    void setAudio(const AudioView& audio) noexcept { audio_ = audio; }
    void setPlaying(bool playing) noexcept { playing_ = playing; }
    void draw(Framebuffer& fb) const noexcept;

    int screen() const noexcept { return screen_; }
    int cursorRow() const noexcept;
    int cursorCol() const noexcept;
    bool playing() const noexcept { return playing_; }

private:
    void apply(const Action& a) noexcept;

    int screen_ = Phrase;
    int phraseRow_ = 4, phraseCol_ = 3;
    int songRow_ = 5, songTrack_ = 2;
    bool playing_ = false;
    AudioView audio_;
    PadBits held_ = 0;
    bool hasLast_ = false;
    ActionType last_ = ActionType::Move;
};

} // namespace tracker::ui
