#include "app_settings.hpp"

#include "tracker/platform/files.hpp"
#include "tracker/ui/font.hpp"
#include "tracker/platform/midi.hpp"

#include <algorithm>
#include <cstdio>
#include <span>

namespace tracker::app {

namespace fs = std::filesystem;

namespace {

// Key names separated by commas: "Z, Return". The Comma key's own name is ",", so a
// comma where a name should start, with nothing but spaces before the next comma or
// the end, is the key itself: "," and "Z, ," both bind Comma.
std::vector<std::string> splitKeys(const std::string& list)
{
    std::vector<std::string> out;
    std::string name;
    auto finish = [&] {
        name.erase(0, name.find_first_not_of(' '));
        name.erase(name.find_last_not_of(' ') + 1);
        if (!name.empty()) {
            out.push_back(name);
        }
        name.clear();
    };
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i] != ',') {
            name += list[i];
            continue;
        }
        const bool nameStarted = name.find_first_not_of(' ') != std::string::npos;
        const std::size_t next = list.find_first_not_of(' ', i + 1);
        if (!nameStarted && (next == std::string::npos || list[next] == ',')) {
            name = ","; // the Comma key
            if (next != std::string::npos) {
                i = next; // its separator
            }
        }
        finish();
    }
    finish();
    return out;
}

// A port by its exact name, else by the same rule as --midi-out (number or part of a name).
int portFor(const std::vector<std::string>& names, const std::string& wanted)
{
    const auto it = std::find(names.begin(), names.end(), wanted);
    return it != names.end() ? static_cast<int>(it - names.begin()) : platform::findMidiPort(names, wanted);
}

std::string upper(std::string s)
{
    for (char& c : s) {
        c = (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
    }
    return s.substr(0, 39);
}

} // namespace

ui::Settings loadSettingsFile(const fs::path& file, std::vector<std::string>& warnings)
{
    std::error_code ec;
    if (file.empty() || !fs::exists(file, ec)) {
        return {};
    }
    std::vector<std::uint8_t> bytes;
    std::string error;
    if (!platform::readFile(file, bytes, error)) {
        warnings.push_back(error);
        return {};
    }
    return ui::parseSettings(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), warnings);
}

bool saveSettingsFile(const fs::path& file, const ui::Settings& s, std::string& error)
{
    const std::string text = ui::formatSettings(s);
    return platform::writeFileAtomic(file, std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()),
                                     error);
}

platform::InputConfig inputConfigFor(const ui::Settings& s)
{
    platform::InputConfig c = platform::defaultInputConfig();
    for (int b = 0; b < kPadButtonCount; ++b) {
        const std::string& list = s.keys[static_cast<std::size_t>(b)];
        if (list.empty()) {
            continue;
        }
        const auto button = static_cast<PadButton>(b);
        std::erase_if(c.keys, [&](const platform::KeyBinding& k) { return k.button == button; });
        for (const std::string& name : splitKeys(list)) {
            c.keys.push_back({name, button});
        }
    }
    c.faceLayout = s.face == ui::FaceSetting::Xbox       ? platform::FaceLayout::Xbox
                   : s.face == ui::FaceSetting::Nintendo ? platform::FaceLayout::Nintendo
                                                         : platform::FaceLayout::ByLabel;
    c.leftStickAsDpad = s.leftStick;
    return c;
}

AppSettings::AppSettings(fs::path path, ui::Settings file, ui::Settings session, Hooks hooks)
    : path_(std::move(path)), file_(std::move(file)), session_(std::move(session)), hooks_(std::move(hooks))
{
}

void AppSettings::refreshDevices()
{
    lists_.audio = hooks_.reopenAudio ? platform::audioOutputNames() : std::vector<std::string>{};
    lists_.midiOut = platform::midiOutputNames();
    lists_.midiIn = platform::midiInputNames();
    lists_.known = true;
}

const AppSettings::DeviceLists& AppSettings::lists() const
{
    if (!lists_.known) {
        const_cast<AppSettings*>(this)->refreshDevices();
    }
    return lists_;
}

std::int64_t outputLatencyNs(const ui::AudioInUse& use, int engineRate, int offsetMs) noexcept
{
    const int rate = use.sampleRate > 0 ? use.sampleRate : engineRate;
    const double buffer = use.open && rate > 0 ? static_cast<double>(use.bufferFrames) * 1.0e9 / rate : 0.0;
    return static_cast<std::int64_t>(buffer + offsetMs * 1.0e6);
}

void AppSettings::updateLatency()
{
    if (hooks_.midi == nullptr) {
        return;
    }
    hooks_.midi->setLatencyNs(outputLatencyNs(audioInUse(), hooks_.sampleRate, session_.midiOffsetMs));
}

bool AppSettings::openMidiOut(const ui::Settings& s, std::string& message)
{
    if (hooks_.midi == nullptr) {
        return false;
    }
    if (s.midiOut.empty()) {
        hooks_.midi->stopMidiOut();
        message = "MIDI OUT CLOSED";
        return true;
    }
    const auto names = platform::midiOutputNames();
    const int port = portFor(names, s.midiOut);
    std::string why = port < 0 ? "no MIDI output matches \"" + s.midiOut + "\"" : std::string();
    if (port < 0 || !hooks_.midi->startMidiOut(port, s.clockOut, why)) {
        hooks_.midi->stopMidiOut();
        std::fprintf(stderr, "midi out: %s\n", why.c_str());
        message = "CANNOT OPEN MIDI OUT";
        return false;
    }
    message = upper("MIDI OUT: " + names[static_cast<std::size_t>(port)]);
    return true;
}

bool AppSettings::openMidiIn(const ui::Settings& s, std::string& message)
{
    if (hooks_.midi == nullptr) {
        return false;
    }
    if (s.midiIn.empty()) {
        hooks_.midi->stopClockIn();
        message = "MIDI IN CLOSED";
        return true;
    }
    const auto names = platform::midiInputNames();
    const int port = portFor(names, s.midiIn);
    std::string why = port < 0 ? "no MIDI input matches \"" + s.midiIn + "\"" : std::string();
    if (port < 0 || !hooks_.midi->startClockIn(port, why)) {
        hooks_.midi->stopClockIn();
        std::fprintf(stderr, "midi in: %s\n", why.c_str());
        message = "CANNOT OPEN MIDI IN";
        return false;
    }
    message = upper("MIDI IN: " + names[static_cast<std::size_t>(port)]);
    return true;
}

fs::path exportRootFor(const ui::Settings& s, const fs::path& appExports,
                       const std::function<fs::path(platform::UserFolder)>& user)
{
    auto inUserFolder = [&](platform::UserFolder f) {
        const fs::path base = user ? user(f) : fs::path();
        return base.empty() ? appExports : base / "GlyphBox";
    };
    switch (s.exportLocation) {
    case ui::ExportLocation::Music: return inUserFolder(platform::UserFolder::Music);
    case ui::ExportLocation::Documents: return inUserFolder(platform::UserFolder::Documents);
    case ui::ExportLocation::Desktop: return inUserFolder(platform::UserFolder::Desktop);
    case ui::ExportLocation::Custom:
        return s.exportFolder.empty() ? appExports
                                      : fs::path(std::u8string(s.exportFolder.begin(), s.exportFolder.end()));
    default: return appExports;
    }
}

std::string AppSettings::exportRootFor(const ui::Settings& s) const
{
    if (!hooks_.exportRoot) {
        return {};
    }
    const std::u8string u = hooks_.exportRoot(s).u8string();
    return std::string(u.begin(), u.end());
}

void AppSettings::start(std::vector<std::string>& log)
{
    std::string message;
    if (!session_.midiOut.empty()) {
        openMidiOut(session_, message);
        log.push_back(message);
    }
    if (!session_.midiIn.empty()) {
        openMidiIn(session_, message);
        log.push_back(message);
    }
    updateLatency();
    if (hooks_.session != nullptr) {
        hooks_.session->setAutosaveInterval(session_.autosaveSeconds);
        hooks_.session->setExportFormat(session_.exportBits, session_.exportStems);
        if (hooks_.exportRoot) {
            hooks_.session->setExportRoot(hooks_.exportRoot(session_));
        }
    }
    if (hooks_.palette != nullptr) {
        *hooks_.palette = ui::builtInPalette(session_.palette);
    }
    ui::setFontFace(static_cast<ui::FontFace>(session_.font)); // decision 0068: Torrent if this build lacks it
    // Device lists wait until the Settings screen asks for them.
}

ui::StoreResult AppSettings::apply(const ui::Settings& next)
{
    const ui::Settings old = session_;
    session_ = next;
    bool ok = true;
    std::string message = "SETTINGS SAVED";

    if (next.audioDevice != old.audioDevice || next.bufferFrames != old.bufferFrames) {
        if (hooks_.reopenAudio) {
            platform::AudioConfig cfg;
            cfg.sampleRate = hooks_.sampleRate;
            cfg.bufferFrames = next.bufferFrames;
            cfg.deviceName = next.audioDevice;
            std::string error;
            if (hooks_.reopenAudio(cfg, error)) {
                const ui::AudioInUse use = audioInUse();
                message = "AUDIO RESTARTED: " + std::to_string(use.bufferFrames) + " FRAMES";
            } else {
                std::fprintf(stderr, "audio: %s\n", error.c_str());
                message = "AUDIO DID NOT OPEN: PLAYING SILENTLY";
                ok = false;
            }
        } else {
            message = "NO AUDIO IN THIS RUN (--NO-AUDIO)";
        }
        updateLatency();
    }
    if (next.midiOut != old.midiOut) {
        ok = openMidiOut(next, message) && ok;
    } else if (next.clockOut != old.clockOut && hooks_.midi != nullptr) {
        hooks_.midi->setClockOut(next.clockOut);
        message = next.clockOut ? "CLOCK OUT ON" : "CLOCK OUT OFF";
    }
    if (next.midiIn != old.midiIn) {
        ok = openMidiIn(next, message) && ok;
    }
    if (next.midiOffsetMs != old.midiOffsetMs) {
        updateLatency();
    }
    if (next.face != old.face || next.leftStick != old.leftStick || next.keys != old.keys) {
        if (hooks_.reopenInput) {
            std::string error;
            if (!hooks_.reopenInput(inputConfigFor(next), error)) {
                std::fprintf(stderr, "input: %s\n", error.c_str());
                message = "CONTROLS DID NOT RESTART";
                ok = false;
            }
        }
    }
    if (hooks_.window != nullptr) {
        if (next.scale != old.scale) {
            hooks_.window->setScale(next.scale);
        }
        if (next.fullscreen != old.fullscreen || (next.scale != old.scale && next.fullscreen)) {
            hooks_.window->setFullscreen(next.fullscreen);
        }
    }
    if (next.palette != old.palette && hooks_.palette != nullptr) {
        *hooks_.palette = ui::builtInPalette(next.palette);
    }
    if (next.font != old.font) {
        ui::setFontFace(static_cast<ui::FontFace>(next.font));
    }
    if (next.autosaveSeconds != old.autosaveSeconds && hooks_.session != nullptr) {
        hooks_.session->setAutosaveInterval(next.autosaveSeconds);
    }
    if (hooks_.session != nullptr) {
        hooks_.session->setExportFormat(next.exportBits, next.exportStems);
        if (hooks_.exportRoot) {
            hooks_.session->setExportRoot(hooks_.exportRoot(next));
        }
    }

    // The file gets exactly the settings the user changed (not this run's command-line options).
#define TRACKER_TAKE(field)            \
    if (!(next.field == old.field)) {  \
        file_.field = next.field;      \
    }
    TRACKER_TAKE(audioDevice)
    TRACKER_TAKE(bufferFrames)
    TRACKER_TAKE(midiOut)
    TRACKER_TAKE(clockOut)
    TRACKER_TAKE(midiIn)
    TRACKER_TAKE(midiOffsetMs)
    TRACKER_TAKE(face)
    TRACKER_TAKE(leftStick)
    TRACKER_TAKE(keys)
    TRACKER_TAKE(scale)
    TRACKER_TAKE(fullscreen)
    TRACKER_TAKE(palette)
    TRACKER_TAKE(font)
    TRACKER_TAKE(autosaveSeconds)
    TRACKER_TAKE(exportBits)
    TRACKER_TAKE(exportStems)
    TRACKER_TAKE(exportLocation)
    TRACKER_TAKE(exportFolder)
#undef TRACKER_TAKE
    if (!path_.empty()) {
        std::string error;
        if (!saveSettingsFile(path_, file_, error)) {
            std::fprintf(stderr, "settings %s: %s\n", platform::pathText(path_).c_str(), error.c_str());
            return {false, "SETTINGS NOT SAVED: " + upper(error).substr(0, 19)};
        }
    }
    return {ok, message};
}

} // namespace tracker::app
