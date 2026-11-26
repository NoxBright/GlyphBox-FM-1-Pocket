#include "tracker/ui/shell/settings.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <sstream>

namespace tracker::ui {

namespace {

constexpr std::array<std::string_view, kPadButtonCount> kPadKeys = {"up", "down", "left", "right", "a",
                                                                   "b",  "select", "start", "l", "r"};
constexpr std::array<std::string_view, static_cast<int>(FaceSetting::Count)> kFaceFile = {"by-label", "xbox", "nintendo"};
constexpr std::array<std::string_view, static_cast<int>(FaceSetting::Count)> kFaceName = {"BY LABEL", "XBOX", "NINTENDO"};
constexpr std::array<std::string_view, static_cast<int>(ExportLocation::Count)> kLocationFile = {
    "app", "music", "documents", "desktop", "custom"};
constexpr std::array<std::string_view, static_cast<int>(ExportLocation::Count)> kLocationName = {
    "APP FOLDER", "MUSIC", "DOCUMENTS", "DESKTOP", "CUSTOM"};

// A name written as it is, unless reading it back would change it: spaces at either end
// (trimmed on reading) or a quote at the start. Then it is written in quotes.
std::string quoted(const std::string& v)
{
    const bool edgeSpace = !v.empty() && (std::isspace(static_cast<unsigned char>(v.front())) != 0 ||
                                          std::isspace(static_cast<unsigned char>(v.back())) != 0);
    return edgeSpace || (!v.empty() && v.front() == '"') ? "\"" + v + "\"" : v;
}

// The other way: one pair of quotes round a value is taken off; anything else is as written.
std::string unquoted(std::string_view v)
{
    if (v.size() >= 2 && v.front() == '"' && v.back() == '"') {
        v = v.substr(1, v.size() - 2);
    }
    return std::string(v);
}

std::string_view trim(std::string_view s)
{
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return s;
}

bool parseInt(std::string_view v, int lo, int hi, int& out)
{
    int x = 0;
    const char* end = v.data() + v.size();
    const char* begin = v.data() + (!v.empty() && v.front() == '+' ? 1 : 0);
    const auto r = std::from_chars(begin, end, x);
    if (r.ec != std::errc() || r.ptr != end || x < lo || x > hi) {
        return false;
    }
    out = x;
    return true;
}

bool parseBool(std::string_view v, bool& out)
{
    if (v == "on" || v == "yes" || v == "true" || v == "1") {
        out = true;
        return true;
    }
    if (v == "off" || v == "no" || v == "false" || v == "0") {
        out = false;
        return true;
    }
    return false;
}

const char* onOff(bool b) { return b ? "on" : "off"; }

} // namespace

std::string_view faceName(FaceSetting f) noexcept
{
    const auto i = static_cast<std::size_t>(f);
    return i < kFaceName.size() ? kFaceName[i] : std::string_view("?");
}

std::string_view padButtonKey(PadButton b) noexcept
{
    const auto i = static_cast<std::size_t>(b);
    return i < kPadKeys.size() ? kPadKeys[i] : std::string_view("?");
}

std::string_view exportLocationName(ExportLocation l) noexcept
{
    const auto i = static_cast<std::size_t>(l);
    return i < kLocationName.size() ? kLocationName[i] : std::string_view("?");
}

ExportLocation lastExportLocation(const Settings& s) noexcept
{
    return s.exportFolder.empty() ? ExportLocation::Desktop : ExportLocation::Custom;
}

std::string formatSettings(const Settings& s)
{
    std::ostringstream o;
    o << "# Glyph-Box settings (M4.6). The Settings screen writes this file; you can also edit it\n"
         "# while the app is closed. Lines are \"key = value\"; an empty value means the default.\n\n";
    o << "# Audio: the output device by name (empty: the system default) and the buffer in frames\n"
         "# (64, 128, 256, 512, 1024 or 2048; smaller is snappier, larger is safer).\n";
    o << "audio.device = " << quoted(s.audioDevice) << "\n";
    o << "audio.buffer = " << s.bufferFrames << "\n\n";
    o << "# MIDI ports by name (empty: none). clock_out sends clock as well as notes;\n"
         "# offset_ms sends MIDI later (negative: earlier) than the audio it belongs to.\n";
    o << "midi.out = " << quoted(s.midiOut) << "\n";
    o << "midi.clock_out = " << onOff(s.clockOut) << "\n";
    o << "midi.in = " << quoted(s.midiIn) << "\n";
    o << "midi.offset_ms = " << s.midiOffsetMs << "\n\n";
    o << "# Controls: which face button is A (by-label, xbox: bottom, nintendo: right), and the\n"
         "# left stick as the D-pad.\n";
    o << "controls.face = " << kFaceFile[static_cast<std::size_t>(s.face)] << "\n";
    o << "controls.left_stick = " << onOff(s.leftStick) << "\n\n";
    o << "# Keyboard: SDL key names by position (so other layouts keep the same places), several\n"
         "# separated by commas. Empty: the default (arrows, X = A, Z = B, A = L, S = R,\n"
         "# Shift = SELECT, Return or Space = START).\n";
    for (int b = 0; b < kPadButtonCount; ++b) {
        o << "key." << kPadKeys[static_cast<std::size_t>(b)] << " = " << s.keys[static_cast<std::size_t>(b)] << "\n";
    }
    o << "\n# Display: the window's whole-number scale (0: the largest that fits), fullscreen, and\n"
         "# the colour palette by number (0: default, 1: high contrast, 2: amber, 3: moss, 4: paper),\n"
         "# and the font (0: Torrent, 1: the second font, in builds that have it).\n";
    o << "display.scale = " << s.scale << "\n";
    o << "display.fullscreen = " << onOff(s.fullscreen) << "\n";
    o << "display.palette = " << s.palette << "\n";
    o << "display.font = " << s.font << "\n\n";
    o << "# Autosave of unsaved work, every this many seconds (0: off).\n";
    o << "project.autosave_seconds = " << s.autosaveSeconds << "\n\n";
    o << "# Export: WAV sample format (32: float, 24, or 16 with dither) and whether stems are written.\n";
    o << "export.bits = " << s.exportBits << "\n";
    o << "export.stems = " << onOff(s.exportStems) << "\n";
    o << "# Where exports go: app (an exports folder beside the app), music, documents or desktop (a\n"
         "# Glyph-Box folder in yours), or custom: the folder given by export.folder.\n";
    o << "export.location = " << kLocationFile[static_cast<std::size_t>(s.exportLocation)] << "\n";
    o << "export.folder = " << quoted(s.exportFolder) << "\n";
    return o.str();
}

Settings parseSettings(std::string_view text, std::vector<std::string>& warnings)
{
    Settings s;
    std::size_t lineNo = 0;
    if (text.starts_with("\xEF\xBB\xBF")) {
        text.remove_prefix(3); // a UTF-8 byte order mark, as some editors save one
    }
    while (!text.empty()) {
        const std::size_t nl = text.find('\n');
        std::string_view line = text.substr(0, nl);
        text = nl == std::string_view::npos ? std::string_view() : text.substr(nl + 1);
        ++lineNo;
        line = trim(line);
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) {
            warnings.push_back("line " + std::to_string(lineNo) + ": no '='");
            continue;
        }
        const std::string_view key = trim(line.substr(0, eq));
        const std::string_view value = trim(line.substr(eq + 1));
        bool ok = true;
        if (key == "audio.device") {
            s.audioDevice = unquoted(value);
        } else if (key == "audio.buffer") {
            int v = 0;
            ok = parseInt(value, 1, 1 << 16, v) && std::find(kBufferChoices.begin(), kBufferChoices.end(), v) != kBufferChoices.end();
            if (ok) {
                s.bufferFrames = v;
            }
        } else if (key == "midi.out") {
            s.midiOut = unquoted(value);
        } else if (key == "midi.clock_out") {
            ok = parseBool(value, s.clockOut);
        } else if (key == "midi.in") {
            s.midiIn = unquoted(value);
        } else if (key == "midi.offset_ms") {
            ok = parseInt(value, -kMaxMidiOffsetMs, kMaxMidiOffsetMs, s.midiOffsetMs);
        } else if (key == "controls.face") {
            const auto it = std::find(kFaceFile.begin(), kFaceFile.end(), value);
            ok = it != kFaceFile.end();
            if (ok) {
                s.face = static_cast<FaceSetting>(it - kFaceFile.begin());
            }
        } else if (key == "controls.left_stick") {
            ok = parseBool(value, s.leftStick);
        } else if (key.starts_with("key.")) {
            const auto it = std::find(kPadKeys.begin(), kPadKeys.end(), key.substr(4));
            ok = it != kPadKeys.end();
            if (ok) {
                s.keys[static_cast<std::size_t>(it - kPadKeys.begin())] = std::string(value);
            }
        } else if (key == "display.scale") {
            ok = parseInt(value, 0, 32, s.scale);
        } else if (key == "display.fullscreen") {
            ok = parseBool(value, s.fullscreen);
        } else if (key == "display.palette") {
            ok = parseInt(value, 0, 255, s.palette);
        } else if (key == "display.font") {
            ok = parseInt(value, 0, 1, s.font);
        } else if (key == "project.autosave_seconds") {
            ok = parseInt(value, 0, 3600, s.autosaveSeconds);
        } else if (key == "export.bits") {
            int bits = 32;
            ok = parseInt(value, 16, 32, bits) && (bits == 16 || bits == 24 || bits == 32);
            if (ok) {
                s.exportBits = bits;
            }
        } else if (key == "export.stems") {
            ok = parseBool(value, s.exportStems);
        } else if (key == "export.location") {
            const auto it = std::find(kLocationFile.begin(), kLocationFile.end(), value);
            ok = it != kLocationFile.end();
            if (ok) {
                s.exportLocation = static_cast<ExportLocation>(it - kLocationFile.begin());
            }
        } else if (key == "export.folder") {
            s.exportFolder = unquoted(value);
        } else {
            warnings.push_back("line " + std::to_string(lineNo) + ": unknown setting \"" + std::string(key) + "\"");
            continue;
        }
        if (!ok) {
            warnings.push_back("line " + std::to_string(lineNo) + ": bad value for " + std::string(key) + ": \"" +
                               std::string(value) + "\"");
        }
    }
    return s;
}

} // namespace tracker::ui
