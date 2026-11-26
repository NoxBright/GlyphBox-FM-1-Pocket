#pragma once

// The Settings screen (M4.6, decision 0038), in the top row (decision 0059): from
// Project SELECT+Right, SELECT+Left back. App settings, not the project's: they are kept
// in the settings file and apply at once.
//   AUDIO  OUTPUT   the output device (SYSTEM DEFAULT or one by name)
//          BUFFER   64-2048 frames; the line below says what the device uses
//   MIDI   OUT      the MIDI out port for notes (and clock): NONE or a port
//          CLOCK    ON/OFF: send clock as well as notes
//          IN       follow MIDI clock from this port: NONE or a port
//          OFFSET   send MIDI earlier or later than the audio, -100..+100 ms
//   PAD    FACE     which face button is A: BY LABEL, XBOX, NINTENDO
//          STICK    the left stick as the D-pad: ON/OFF
//          KEYS     keyboard bindings: A asks for the key of each pad button in turn
//                   (Escape cancels; M5.D3); the settings file can also list several
//   VIEW   SCALE    window scale: AUTO or 1X up to what fits
//          SCREEN   WINDOW or FULL
//          COLOURS  the palette
//          FONT     TORRENT, or the second font in builds that have it (decision 0068)
//   SAVE   AUTOSAVE OFF or every 5-120 s
//   EXPORT FORMAT   32-BIT FLOAT, 24-BIT or 16-BIT (dithered) WAVs (M5.D5)
//          STEMS    ON: the mix and a file per track and send; OFF: the mix alone
//          WHERE    APP FOLDER (exports/ beside the app), MUSIC, DOCUMENTS, DESKTOP
//                   (a Glyph-Box folder in each), or CUSTOM once the settings file
//                   names export.folder; the line below shows the full path (0049)
// Controls:
//   Up/Down          choose a setting
//   A + Left/Right   change it (A + Up/Down: the first/last choice). OUTPUT,
//                    BUFFER and the MIDI ports only take effect on A, since
//                    they reopen a device; moving away forgets the change
//   B + A            back to the default (KEYS: every key binding)

#include "tracker/ui/shell/screen.hpp"
#include "tracker/ui/shell/settings.hpp"

#include <array>
#include <string>

namespace tracker::ui {

class SettingsScreen : public Screen {
public:
    enum Field : int {
        Output = 0, Buffer, MidiOut, Clock, MidiIn, Offset, Face, Stick, Keys, Scale, Display, Colours, Font, Autosave,
        ExportBits, ExportStems, ExportWhere, FieldCount
    };

    void handle(const Action& action, ScreenContext& ctx) override;
    void draw(Framebuffer& fb, const ScreenContext& ctx) const override;
    void play(ScreenContext& ctx) override { ctx.transport.playSong(0); }
    void leave() override
    {
        drafting_ = -1;
        capturing_ = -1;
        arrived_ = true; // the next tick is a new arrival
    }
    void tick(ScreenContext& ctx) override;
    bool capturingKeys() const override { return capturing_ >= 0; }

    int field() const noexcept { return field_; }
    // While rebinding keys (M5.D3): the pad button whose key is asked for next, or -1.
    int capturing() const noexcept { return capturing_; }
    // The setting waiting for A (OUTPUT, BUFFER, MIDI OUT, MIDI IN), or -1.
    int drafting() const noexcept { return drafting_; }
    const Settings& draft() const noexcept { return draft_; }
    const std::string& message() const noexcept { return message_; }

private:
    void change(ScreenContext& ctx, int direction, bool toEnd);
    void reset(ScreenContext& ctx);
    void apply(ScreenContext& ctx, const Settings& next);

    int field_ = Output;
    bool arrived_ = true; // the first tick after arriving refreshes the device lists
    int drafting_ = -1;
    Settings draft_;
    std::string message_;
    bool messageOk_ = true;
    int capturing_ = -1;
    std::array<std::string, kPadButtonCount> captured_{};
};

} // namespace tracker::ui
