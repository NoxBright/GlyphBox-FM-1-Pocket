#pragma once

// A screen of the tracker (DESIGN.md §3.3). The shell owns the screens, routes
// actions to the current one and draws the frame around it.

#include "tracker/engine/document.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/input/pad_grammar.hpp"
#include "tracker/ui/shell/project_store.hpp"
#include "tracker/ui/shell/settings.hpp"
#include "tracker/ui/shell/telemetry.hpp"

#include <string_view>

namespace tracker::ui {

// Everything a screen may use. Edits go through the document only.
struct ScreenContext {
    engine::Document& doc;
    Transport& transport;
    const Telemetry& telemetry;
    const engine::SampleLibrary* samples = nullptr; // read-only: names, lengths, waveforms
    ProjectStore* store = nullptr;                  // save/load/new; null = no storage
    SettingsHost* settings = nullptr;               // app settings (M4.6); null = none
    PadBits held = 0;                               // buttons held this frame (set by the shell; M5.D2)
};

class Screen {
public:
    virtual ~Screen() = default;

    // Navigation and PlayStop are handled by the shell; screens get the rest.
    virtual void handle(const Action& action, ScreenContext& ctx) = 0;

    // Draws the centre panel (the shell draws bezels and side panels).
    virtual void draw(Framebuffer& fb, const ScreenContext& ctx) const = 0;

    // START while stopped: what this screen plays.
    virtual void play(ScreenContext& ctx) = 0;

    // The shell moves to another screen: drop transient state (a selection).
    virtual void leave() {}

    // Called once per frame before the frame's actions (M5.D3: key capture).
    virtual void tick(ScreenContext& /*ctx*/) {}
    // True while the screen takes raw keys (rebinding): the shell then routes no actions at all.
    virtual bool capturingKeys() const { return false; }

    // The track the cursor is on (highlighted in the track monitor).
    virtual int currentTrack() const { return 0; }
};

} // namespace tracker::ui
