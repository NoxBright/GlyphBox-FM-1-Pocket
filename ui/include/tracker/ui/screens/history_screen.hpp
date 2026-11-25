#pragma once

// The History screen (M5.D7), the end of the top row (decision 0059): from Song
// SELECT+Up, then SELECT+Right twice; SELECT+Left back. Read-only: the undo history as a list, newest first.
//   above the NOW line   steps B+R would redo, the next one nearest the line
//   below it             steps B+L would undo, the next one at the top
// Each line names what the step changed ("PHR 05", "RACK 3", "MIXER") and how
// many changes it holds. B+L / B+R work here as everywhere, and the list follows.

#include "tracker/ui/shell/screen.hpp"

#include <string>

namespace tracker::ui {

// What an edit changed, short enough for the side panel: "PHR 05", "RACK 3", "MIXER", "PROJ"
// (the HUD under UNDO / REDO, M5.C3, and this screen). Empty for nothing.
std::string editTargetText(const engine::model::EditTarget& t);

class HistoryScreen : public Screen {
public:
    void handle(const Action& /*action*/, ScreenContext& /*ctx*/) override {}
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override { ctx.transport.playSong(0); }
};

} // namespace tracker::ui
