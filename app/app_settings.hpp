#pragma once

// The app's settings (M4.6, decision 0038): the settings file, and applying
// changes from the Settings screen to the running app.
//
// The file (settings.txt in the app's data folder, decision 0049) holds what the user chose.
// Command-line options override it for one run only: they are never written
// back. A change on the screen updates both the running app and the file,
// one field at a time, so an option given on the command line stays out of
// the file unless the user changes that same setting.

#include "midi_sync.hpp"
#include "session.hpp"

#include "tracker/platform/audio.hpp"
#include "tracker/platform/files.hpp"
#include "tracker/platform/input.hpp"
#include "tracker/platform/platform.hpp"
#include "tracker/platform/window.hpp"
#include "tracker/ui/palette.hpp"
#include "tracker/ui/shell/settings.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace tracker::app {

// Reads a settings file; a missing file gives the defaults (no warning).
ui::Settings loadSettingsFile(const std::filesystem::path& file, std::vector<std::string>& warnings);
bool saveSettingsFile(const std::filesystem::path& file, const ui::Settings& s, std::string& error);

// The keyboard bindings, face layout and stick option as the input layer takes them.
platform::InputConfig inputConfigFor(const ui::Settings& s);

// From an audio callback to its first frame being heard: the device's buffer, at the
// device's own rate (`use.sampleRate`; the engine's `engineRate` if unknown), plus the
// MIDI offset. MIDI out is sent this much later, so it lines up with the sound.
std::int64_t outputLatencyNs(const ui::AudioInUse& use, int engineRate, int offsetMs) noexcept;

// Where exports go for these settings (decision 0049). `appExports` is the APP FOLDER
// choice (exports/ in the app's data folder) and the fallback when a user folder is
// unknown or CUSTOM names none; `user` finds the user's folders (platform::userFolder).
std::filesystem::path exportRootFor(const ui::Settings& s, const std::filesystem::path& appExports,
                                    const std::function<std::filesystem::path(platform::UserFolder)>& user);

class AppSettings : public ui::SettingsHost {
public:
    // What the app lends the settings to apply them. Any may be empty (tests, --no-audio, replays).
    struct Hooks {
        std::function<bool(const platform::AudioConfig&, std::string&)> reopenAudio; // closes and reopens the device
        std::function<ui::AudioInUse()> audioInUse;
        std::function<bool(const platform::InputConfig&, std::string&)> reopenInput;
        std::function<std::string()> takeKeyPress; // the last key pressed (rebinding, M5.D3)
        std::function<std::filesystem::path(const ui::Settings&)> exportRoot; // decision 0049
        platform::Window* window = nullptr;
        ui::Palette* palette = nullptr;
        ProjectSession* session = nullptr;
        MidiSync* midi = nullptr;
        int sampleRate = 48000;
    };

    // `file`: what the file holds; `session`: that with this run's command-line overrides.
    AppSettings(std::filesystem::path path, ui::Settings file, ui::Settings session, Hooks hooks);

    // Opens the MIDI ports and sets autosave, latency and palette for the session settings
    // (audio, input and window are opened by the app before this). Messages go to the log.
    void start(std::vector<std::string>& log);

    const ui::Settings& settings() const override { return session_; }
    const ui::Settings& fileSettings() const noexcept { return file_; }
    ui::StoreResult apply(const ui::Settings& next) override;
    // F11 or Alt+Enter toggled the window: DISPLAY shows what the window is, for this
    // run (the file keeps what was chosen on the Settings screen).
    void followWindow(bool fullscreen) noexcept { session_.fullscreen = fullscreen; }

    void refreshDevices() override;
    // Asked for only when the Settings screen shows them: listing MIDI ports starts the system's
    // MIDI service, which a run that never uses MIDI should not need (or fail on).
    std::vector<std::string> audioOutputs() const override { return lists().audio; }
    std::vector<std::string> midiOutputs() const override { return lists().midiOut; }
    std::vector<std::string> midiInputs() const override { return lists().midiIn; }
    ui::AudioInUse audioInUse() const override { return hooks_.audioInUse ? hooks_.audioInUse() : ui::AudioInUse{}; }
    bool midiOutOpen() const override { return hooks_.midi != nullptr && hooks_.midi->midiOutOpen(); }
    bool midiInOpen() const override { return hooks_.midi != nullptr && hooks_.midi->clockInOpen(); }
    int maxScale() const override { return hooks_.window ? hooks_.window->maxScale() : 1; }
    int currentScale() const override { return hooks_.window ? hooks_.window->pixelScale() : 1; }
    std::string settingsPath() const override { return platform::pathText(path_); }
    std::string takeKeyPress() override { return hooks_.takeKeyPress ? hooks_.takeKeyPress() : std::string(); }
    std::string exportRootFor(const ui::Settings& s) const override;

private:
    bool openMidiOut(const ui::Settings& s, std::string& message);
    bool openMidiIn(const ui::Settings& s, std::string& message);
    void updateLatency();

    std::filesystem::path path_;
    ui::Settings file_;
    ui::Settings session_;
    Hooks hooks_;
    struct DeviceLists {
        bool known = false;
        std::vector<std::string> audio;
        std::vector<std::string> midiOut;
        std::vector<std::string> midiIn;
    };
    const DeviceLists& lists() const; // fetched on first use
    mutable DeviceLists lists_;
};

} // namespace tracker::app
