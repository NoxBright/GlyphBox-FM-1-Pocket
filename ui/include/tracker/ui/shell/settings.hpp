#pragma once

// App settings (M4.6, decision 0038): what the Settings screen edits and the
// settings file stores. Plain data and pure functions; the app applies them
// to the audio device, MIDI ports, input, window and autosave, and keeps the
// file (settings.txt in the app's data folder, decision 0049).

#include "tracker/common/pad.hpp"
#include "tracker/ui/shell/project_store.hpp"

#include <array>
#include <string>

// The first run's audio buffer, in frames: 256 on a desktop; a build for a slower handheld can
// start larger (the R36S's toolchain sets 1024, decision 0071). It must be one of kBufferChoices.
#ifndef TRACKER_DEFAULT_AUDIO_BUFFER
#define TRACKER_DEFAULT_AUDIO_BUFFER 256
#endif
#include <string_view>
#include <vector>

namespace tracker::ui {

enum class FaceSetting : int { ByLabel = 0, Xbox, Nintendo, Count };

// Where exports go (decision 0049): the app's own folder (the default), one of the
// user's folders (in a GlyphBox sub-folder), or a folder named in the settings file.
enum class ExportLocation : int { AppFolder = 0, Music, Documents, Desktop, Custom, Count };

struct Settings {
    // Audio: the output device by name ("" = the system default) and the buffer asked for.
    std::string audioDevice;
    int bufferFrames = TRACKER_DEFAULT_AUDIO_BUFFER;
    // MIDI (M4.2, M4.3): ports by name ("" = none).
    std::string midiOut;
    bool clockOut = true;   // with a MIDI out port: send clock as well as notes
    std::string midiIn;     // follow MIDI clock from this port
    int midiOffsetMs = 0;   // send MIDI this much later (negative: earlier) than the audio
    // Controls.
    FaceSetting face = FaceSetting::ByLabel;
    bool leftStick = true;  // the left stick works as the D-pad
    // Keyboard bindings per pad button: SDL scancode names, comma-separated; "" = the default.
    std::array<std::string, kPadButtonCount> keys{};
    // Display.
    int scale = 0;          // whole-number window scale; 0 = the largest that fits
    bool fullscreen = false;
    int palette = 0;        // index into builtInPalettes()
    int font = 0;           // FontFace: 0 Torrent, 1 the local font (in builds that have it; decision 0068)
    // Projects (M4.5).
    int autosaveSeconds = 10; // 0 = off
    // Export (M5.D5): WAV format, 32 (float, as before), 24 or 16 (with TPDF dither); stems or the mix alone.
    int exportBits = 32;
    bool exportStems = true;
    ExportLocation exportLocation = ExportLocation::AppFolder;
    std::string exportFolder; // for Custom: a folder, UTF-8 (set in the settings file)

    bool operator==(const Settings&) const = default;
};

inline constexpr std::array<int, 3> kExportBitChoices = {32, 24, 16};

// The choices the screen steps through.
inline constexpr std::array<int, 6> kBufferChoices = {64, 128, 256, 512, 1024, 2048};
static_assert(TRACKER_DEFAULT_AUDIO_BUFFER == 64 || TRACKER_DEFAULT_AUDIO_BUFFER == 128 || TRACKER_DEFAULT_AUDIO_BUFFER == 256 ||
                  TRACKER_DEFAULT_AUDIO_BUFFER == 512 || TRACKER_DEFAULT_AUDIO_BUFFER == 1024 || TRACKER_DEFAULT_AUDIO_BUFFER == 2048,
              "the default buffer is one of the choices");
inline constexpr std::array<int, 7> kAutosaveChoices = {0, 5, 10, 20, 30, 60, 120};
inline constexpr int kMaxMidiOffsetMs = 100;

std::string_view faceName(FaceSetting f) noexcept;    // "BY LABEL", "XBOX", "NINTENDO"
std::string_view padButtonKey(PadButton b) noexcept;  // "up", ..., "start" (file keys)
std::string_view exportLocationName(ExportLocation l) noexcept; // "APP FOLDER", "MUSIC", ...
// The last location the screen offers: Custom only once the file names a folder.
ExportLocation lastExportLocation(const Settings& s) noexcept;

// The settings file: "key = value" lines, "#" comments. Unknown keys and bad
// values are skipped with a warning each, keeping the default.
std::string formatSettings(const Settings& s);
Settings parseSettings(std::string_view text, std::vector<std::string>& warnings);

// What the audio device actually uses (the system may not grant the buffer asked for).
struct AudioInUse {
    bool open = false;
    std::string device;
    int bufferFrames = 0;
    int sampleRate = 0; // the device's own rate, which bufferFrames are counted at
};

// The app's side, as the Settings screen sees it. Tests use a fake.
class SettingsHost {
public:
    virtual ~SettingsHost() = default;
    virtual const Settings& settings() const = 0;
    // Applies what differs from settings() (reopening the audio device, MIDI
    // ports or input as needed) and saves the file. The message is for the screen.
    virtual StoreResult apply(const Settings& next) = 0;
    // Device lists, as last refreshed (asking the system is slow: the screen
    // refreshes when the cursor reaches a device setting).
    virtual void refreshDevices() {}
    virtual std::vector<std::string> audioOutputs() const { return {}; }
    virtual std::vector<std::string> midiOutputs() const { return {}; }
    virtual std::vector<std::string> midiInputs() const { return {}; }
    virtual AudioInUse audioInUse() const { return {}; }
    virtual bool midiOutOpen() const { return false; }
    virtual bool midiInOpen() const { return false; }
    virtual int maxScale() const { return 1; }
    virtual int currentScale() const { return 1; }
    virtual std::string settingsPath() const { return {}; }
    // The folder exports would go to with these settings (the full path, UTF-8), for the screen.
    virtual std::string exportRootFor(const Settings& /*s*/) const { return {}; }
    // The keyboard key pressed since the last call (SDL scancode name), or "" (M5.D3).
    virtual std::string takeKeyPress() { return {}; }
};

} // namespace tracker::ui
