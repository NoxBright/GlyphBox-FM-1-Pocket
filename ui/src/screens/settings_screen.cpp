#include "tracker/ui/screens/settings_screen.hpp"

#include "tracker/ui/layout.hpp"
#include "tracker/ui/font.hpp"
#include "tracker/ui/palette.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <vector>

namespace tracker::ui {

namespace {

using namespace layout;
using F = SettingsScreen::Field;

constexpr int kDecodeRow = kRows - 1;
constexpr int kGroupCol = 0;
constexpr int kLabelCol = 7;
constexpr int kValueCol = 16;
constexpr int kValueWidth = kCols - kValueCol;
constexpr int kInUseRow = 3;

constexpr int kFieldRow[SettingsScreen::FieldCount] = {1, 2, 5, 6, 7, 8, 10, 11, 12, 14, 15, 16, 17, 18, 20, 21, 22};
constexpr const char* kFieldLabel[SettingsScreen::FieldCount] = {"OUTPUT", "BUFFER",  "OUT",  "CLOCK",    "IN",
                                                                 "OFFSET", "FACE",    "STICK", "KEYS",    "SCALE",
                                                                 "SCREEN", "COLOURS", "FONT", "AUTOSAVE", "FORMAT",
                                                                 "STEMS",  "WHERE"};
struct Group {
    int row;
    const char* name;
};
constexpr Group kGroups[] = {{1, "AUDIO"}, {5, "MIDI"}, {10, "PAD"}, {14, "VIEW"}, {18, "SAVE"}, {20, "EXPORT"}};

bool isDeviceField(int f) noexcept { return f == F::Output || f == F::Buffer || f == F::MidiOut || f == F::MidiIn; }

// Settings that wait for A before they apply: devices (reopening on every step
// would stutter) and FACE (swapping A and B while A is held turns the held
// button into B, so the next step needs the other button).
bool waitsForA(int f) noexcept { return isDeviceField(f) || f == F::Face; }

// System device names, shown in the font's upper case; anything outside ASCII as '?'.
std::string screenName(const std::string& name, int width = kValueWidth)
{
    std::string out;
    for (unsigned char c : name) {
        out += c >= 0x20 && c < 0x7F ? static_cast<char>(std::toupper(c)) : '?';
    }
    return out.substr(0, static_cast<std::size_t>(width));
}

// Steps through a list of names with "" (none / default) first.
std::string stepName(const std::vector<std::string>& names, const std::string& now, int direction, bool toEnd)
{
    std::vector<std::string> choices{""};
    choices.insert(choices.end(), names.begin(), names.end());
    if (toEnd) {
        return direction > 0 ? choices.back() : choices.front();
    }
    const auto it = std::find(choices.begin(), choices.end(), now);
    const int at = it == choices.end() ? 0 : static_cast<int>(it - choices.begin());
    return choices[static_cast<std::size_t>(std::clamp(at + direction, 0, static_cast<int>(choices.size()) - 1))];
}

template <std::size_t N>
int stepChoice(const std::array<int, N>& choices, int now, int direction, bool toEnd)
{
    if (toEnd) {
        return direction > 0 ? choices.back() : choices.front();
    }
    int at = 0;
    for (std::size_t i = 0; i < N; ++i) {
        if (choices[i] <= now) {
            at = static_cast<int>(i);
        }
    }
    return choices[static_cast<std::size_t>(std::clamp(at + direction, 0, static_cast<int>(N) - 1))];
}

std::string deviceText(const std::string& name, const std::vector<std::string>& known, const char* empty)
{
    if (name.empty()) {
        return empty;
    }
    const bool present = std::find(known.begin(), known.end(), name) != known.end();
    return present ? screenName(name) : screenName(name + " (MISSING)");
}

} // namespace

void SettingsScreen::apply(ScreenContext& ctx, const Settings& next)
{
    const StoreResult r = ctx.settings->apply(next);
    message_ = r.message;
    messageOk_ = r.ok;
}

void SettingsScreen::change(ScreenContext& ctx, int direction, bool toEnd)
{
    SettingsHost& host = *ctx.settings;
    Settings next = drafting_ == field_ ? draft_ : host.settings();
    switch (field_) {
    case Output: next.audioDevice = stepName(host.audioOutputs(), next.audioDevice, direction, toEnd); break;
    case Buffer: next.bufferFrames = stepChoice(kBufferChoices, next.bufferFrames, direction, toEnd); break;
    case MidiOut: next.midiOut = stepName(host.midiOutputs(), next.midiOut, direction, toEnd); break;
    case MidiIn: next.midiIn = stepName(host.midiInputs(), next.midiIn, direction, toEnd); break;
    case Clock: next.clockOut = direction > 0; break;
    case Offset:
        next.midiOffsetMs = toEnd ? direction * kMaxMidiOffsetMs
                                  : std::clamp(next.midiOffsetMs + direction, -kMaxMidiOffsetMs, kMaxMidiOffsetMs);
        break;
    case Face: {
        const int count = static_cast<int>(FaceSetting::Count);
        const int v = toEnd ? (direction > 0 ? count - 1 : 0) : std::clamp(static_cast<int>(next.face) + direction, 0, count - 1);
        next.face = static_cast<FaceSetting>(v);
        break;
    }
    case Stick: next.leftStick = direction > 0; break;
    case Keys: return; // edited in the settings file
    case Scale:
        next.scale = toEnd ? (direction > 0 ? host.maxScale() : 0) : std::clamp(next.scale + direction, 0, host.maxScale());
        break;
    case Display: next.fullscreen = direction > 0; break;
    case Colours:
        next.palette = toEnd ? (direction > 0 ? kPaletteCount - 1 : 0) : std::clamp(next.palette + direction, 0, kPaletteCount - 1);
        break;
    case Font: {
        // The faces this build has, in order (the second only where it was built in).
        const int last = fontFaceAvailable(FontFace::Local) ? 1 : 0;
        next.font = toEnd ? (direction > 0 ? last : 0) : std::clamp(next.font + direction, 0, last);
        break;
    }
    case Autosave: next.autosaveSeconds = stepChoice(kAutosaveChoices, next.autosaveSeconds, direction, toEnd); break;
    case ExportBits: {
        // 32 float, 24, 16: Right goes towards fewer bits.
        const auto it = std::find(kExportBitChoices.begin(), kExportBitChoices.end(), next.exportBits);
        const int at = it == kExportBitChoices.end() ? 0 : static_cast<int>(it - kExportBitChoices.begin());
        const int last = static_cast<int>(kExportBitChoices.size()) - 1;
        next.exportBits = kExportBitChoices[static_cast<std::size_t>(toEnd ? (direction > 0 ? last : 0) : std::clamp(at + direction, 0, last))];
        break;
    }
    case ExportStems: next.exportStems = direction > 0; break;
    case ExportWhere: {
        const int last = static_cast<int>(lastExportLocation(next));
        const int at = std::min(static_cast<int>(next.exportLocation), last);
        next.exportLocation = static_cast<ExportLocation>(toEnd ? (direction > 0 ? last : 0) : std::clamp(at + direction, 0, last));
        break;
    }
    default: return;
    }
    if (waitsForA(field_)) {
        draft_ = next;
        drafting_ = next == host.settings() ? -1 : field_;
        message_.clear();
        return;
    }
    if (!(next == host.settings())) {
        apply(ctx, next);
    }
}

void SettingsScreen::reset(ScreenContext& ctx)
{
    const Settings defaults;
    Settings next = ctx.settings->settings();
    switch (field_) {
    case Output: next.audioDevice = defaults.audioDevice; break;
    case Buffer: next.bufferFrames = defaults.bufferFrames; break;
    case MidiOut: next.midiOut = defaults.midiOut; break;
    case Clock: next.clockOut = defaults.clockOut; break;
    case MidiIn: next.midiIn = defaults.midiIn; break;
    case Offset: next.midiOffsetMs = defaults.midiOffsetMs; break;
    case Face: next.face = defaults.face; break;
    case Stick: next.leftStick = defaults.leftStick; break;
    case Keys: next.keys = defaults.keys; break;
    case Scale: next.scale = defaults.scale; break;
    case Display: next.fullscreen = defaults.fullscreen; break;
    case Colours: next.palette = defaults.palette; break;
    case Font: next.font = defaults.font; break;
    case Autosave: next.autosaveSeconds = defaults.autosaveSeconds; break;
    case ExportBits: next.exportBits = defaults.exportBits; break;
    case ExportStems: next.exportStems = defaults.exportStems; break;
    case ExportWhere: next.exportLocation = defaults.exportLocation; break;
    default: break;
    }
    drafting_ = -1;
    if (!(next == ctx.settings->settings())) {
        apply(ctx, next);
    }
}

void SettingsScreen::tick(ScreenContext& ctx)
{
    // Arriving on the screen with the cursor already on a device setting (OUTPUT, where
    // it starts): list the devices now, as moving onto one does, so a newly plugged
    // one shows.
    if (arrived_ && ctx.settings != nullptr) {
        arrived_ = false;
        if (isDeviceField(field_)) {
            ctx.settings->refreshDevices();
        }
    }
    if (capturing_ < 0 || ctx.settings == nullptr) {
        return;
    }
    const std::string key = ctx.settings->takeKeyPress();
    if (key.empty()) {
        return;
    }
    if (key == "Escape" || key == kGamepadPressName) { // any pad button cancels: no one is stuck without a keyboard
        capturing_ = -1;
        message_ = "KEYS UNCHANGED";
        messageOk_ = true;
        return;
    }
    for (int b = 0; b < capturing_; ++b) {
        if (captured_[static_cast<std::size_t>(b)] == key) {
            message_ = "ALREADY USED: PRESS ANOTHER KEY";
            messageOk_ = false;
            return;
        }
    }
    captured_[static_cast<std::size_t>(capturing_)] = key;
    message_.clear();
    if (++capturing_ < kPadButtonCount) {
        return;
    }
    capturing_ = -1;
    Settings next = ctx.settings->settings();
    next.keys = captured_;
    apply(ctx, next);
    if (message_.empty()) {
        message_ = "KEYS SAVED";
        messageOk_ = true;
    }
}

void SettingsScreen::handle(const Action& a, ScreenContext& ctx)
{
    if (ctx.settings == nullptr) {
        return;
    }
    switch (a.type) {
    case ActionType::Move:
    case ActionType::PageJump: {
        const int before = field_;
        if (a.dir == Direction::Up) {
            field_ = a.type == ActionType::PageJump ? 0 : std::max(0, field_ - 1);
        } else if (a.dir == Direction::Down) {
            field_ = a.type == ActionType::PageJump ? FieldCount - 1 : std::min(FieldCount - 1, field_ + 1);
        }
        if (field_ != before) {
            drafting_ = -1; // moving away forgets a change that waited for A
            message_.clear();
            if (isDeviceField(field_)) {
                ctx.settings->refreshDevices();
            }
        }
        break;
    }
    case ActionType::ValueChange: {
        const bool big = a.dir == Direction::Up || a.dir == Direction::Down;
        const int sign = (a.dir == Direction::Right || a.dir == Direction::Up) ? 1 : -1;
        if (field_ == Offset && big) {
            change(ctx, sign * 10, false); // 10 ms steps
        } else {
            change(ctx, sign, big);
        }
        break;
    }
    case ActionType::Confirm:
        if (field_ == Keys) {
            // Rebinding (M5.D3): ask for each pad button's key in turn.
            ctx.settings->takeKeyPress(); // forget the key that pressed A
            captured_ = {};
            capturing_ = 0;
            message_.clear();
            break;
        }
        if (drafting_ == field_) {
            drafting_ = -1;
            apply(ctx, draft_);
        }
        break;
    case ActionType::Cut: reset(ctx); break;
    default: break;
    }
}

void SettingsScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    drawTextAt(fb, 0, 0, "SETTINGS", Colour::Title);
    const SettingsHost* host = ctx.settings;
    if (host == nullptr) {
        drawTextAt(fb, 0, 2, "NO SETTINGS IN THIS BUILD", Colour::Warn);
        return;
    }
    const Settings& now = host->settings();
    const Settings& shown = drafting_ >= 0 ? draft_ : now;

    for (const Group& g : kGroups) {
        drawTextAt(fb, kGroupCol, g.row, g.name, Colour::Title);
    }
    char text[64];
    std::string cursorText;
    for (int f = 0; f < FieldCount; ++f) {
        drawTextAt(fb, kLabelCol, kFieldRow[f], kFieldLabel[f], f == field_ ? Colour::Text : Colour::Label);
        std::string value;
        Colour colour = Colour::Value;
        switch (f) {
        case Output:
            value = deviceText(shown.audioDevice, host->audioOutputs(), "SYSTEM DEFAULT");
            colour = shown.audioDevice.empty() ? Colour::Name : Colour::Value;
            break;
        case Buffer:
            std::snprintf(text, sizeof(text), "%d (%.1f MS)", shown.bufferFrames, shown.bufferFrames * 1000.0 / 48000.0);
            value = text;
            break;
        case MidiOut:
            value = deviceText(shown.midiOut, host->midiOutputs(), "NONE");
            colour = shown.midiOut.empty() ? Colour::Empty : Colour::Value;
            break;
        case Clock:
            value = shown.clockOut ? "ON" : "OFF";
            colour = shown.clockOut ? Colour::Name : Colour::Empty;
            break;
        case MidiIn:
            value = deviceText(shown.midiIn, host->midiInputs(), "NONE");
            colour = shown.midiIn.empty() ? Colour::Empty : Colour::Value;
            break;
        case Offset:
            std::snprintf(text, sizeof(text), "%+d MS", shown.midiOffsetMs);
            value = text;
            colour = shown.midiOffsetMs == 0 ? Colour::Empty : Colour::Value;
            break;
        case Face: value = std::string(faceName(shown.face)); colour = Colour::Name; break;
        case Stick:
            value = shown.leftStick ? "ON" : "OFF";
            colour = shown.leftStick ? Colour::Name : Colour::Empty;
            break;
        case Keys: {
            bool custom = false;
            for (const std::string& k : shown.keys) {
                custom = custom || !k.empty();
            }
            value = custom ? "CUSTOM" : "DEFAULT";
            colour = Colour::Name;
            break;
        }
        case Scale:
            if (shown.scale == 0) {
                std::snprintf(text, sizeof(text), "AUTO (%dX)", host->currentScale());
            } else {
                std::snprintf(text, sizeof(text), "%dX", shown.scale);
            }
            value = text;
            break;
        case Display: value = shown.fullscreen ? "FULL" : "WINDOW"; colour = Colour::Name; break;
        case Colours: value = paletteName(shown.palette); colour = Colour::Name; break;
        case Font:
            value = std::string(fontFaceName(fontFaceAvailable(static_cast<FontFace>(shown.font)) ? static_cast<FontFace>(shown.font)
                                                                                                  : FontFace::Torrent));
            colour = Colour::Name;
            break;
        case Autosave:
            if (shown.autosaveSeconds == 0) {
                value = "OFF";
                colour = Colour::Warn;
            } else {
                std::snprintf(text, sizeof(text), "EVERY %d S", shown.autosaveSeconds);
                value = text;
            }
            break;
        case ExportBits:
            value = shown.exportBits == 32 ? "32-BIT FLOAT" : shown.exportBits == 24 ? "24-BIT" : "16-BIT";
            colour = Colour::Name;
            break;
        case ExportStems:
            value = shown.exportStems ? "ON" : "OFF: MIX ONLY";
            colour = shown.exportStems ? Colour::Name : Colour::Empty;
            break;
        case ExportWhere: value = std::string(exportLocationName(shown.exportLocation)); colour = Colour::Name; break;
        default: break;
        }
        if (f == drafting_) {
            colour = Colour::Accent2; // waiting for A
        }
        drawTextAt(fb, kValueCol, kFieldRow[f], value, colour);
        if (f == field_) {
            cursorText = value;
        }
    }

    // What the audio device really uses.
    const AudioInUse use = host->audioInUse();
    if (use.open) {
        std::snprintf(text, sizeof(text), "IN USE %d FRAMES, %d HZ", use.bufferFrames, use.sampleRate);
        drawTextAt(fb, kLabelCol, kInUseRow, text, Colour::Label);
    } else {
        drawTextAt(fb, kLabelCol, kInUseRow, "NO AUDIO: PLAYING SILENTLY", Colour::Warn);
    }

    drawCursor(fb, kValueCol, kFieldRow[field_], cursorText);

    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    std::string decode;
    Colour decodeColour = Colour::Text;
    if (capturing_ >= 0) {
        std::string button(padButtonKey(static_cast<PadButton>(capturing_)));
        for (char& c : button) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        decode = message_.empty() ? "KEY FOR " + button + "? ESC OR PAD: CANCEL" : message_;
        decodeColour = message_.empty() ? Colour::Accent2 : Colour::Warn;
    } else if (drafting_ == field_) {
        decode = field_ == Output || field_ == Buffer ? "A: RESTART AUDIO WITH THIS"
                 : field_ == Face                    ? "A: USE THESE BUTTONS"
                                                     : "A: OPEN THIS PORT";
        decodeColour = Colour::Accent2;
    } else if (!message_.empty()) {
        decode = message_;
        decodeColour = messageOk_ ? Colour::Text : Colour::Warn;
    } else {
        switch (field_) {
        case Output: decode = use.open ? screenName("PLAYING ON " + use.device, kCols) : "NO AUDIO DEVICE OPEN"; break;
        case Buffer: decode = "SMALLER: SNAPPIER. LARGER: SAFER"; break;
        case MidiOut:
            decode = now.midiOut.empty() ? "MIDI NOTES AND CLOCK GO NOWHERE"
                     : host->midiOutOpen() ? "SENDING MIDI TO THIS PORT"
                                           : "THIS PORT DID NOT OPEN";
            break;
        case Clock: decode = now.clockOut ? "SENDS CLOCK WHILE THE SONG PLAYS" : "SENDS NOTES ONLY"; break;
        case MidiIn:
            decode = now.midiIn.empty() ? "PLAYS AT THE SONG'S OWN TEMPO"
                     : host->midiInOpen() ? "FOLLOWS THIS PORT'S CLOCK"
                                          : "THIS PORT DID NOT OPEN";
            break;
        case Offset: decode = "+: MIDI LATER. -: MIDI EARLIER"; break;
        case Face: decode = "XBOX: A AT THE BOTTOM. NINTENDO: RIGHT"; break;
        case Stick: decode = "THE LEFT STICK MOVES LIKE THE D-PAD"; break;
        case Keys: decode = "A: CHOOSE EACH KEY. B+A: DEFAULT"; break;
        case Scale: decode = "AUTO: THE LARGEST THAT FITS"; break;
        case Display: decode = "F11 OR ALT+ENTER SWITCH IT TOO"; break;
        case Colours: decode = "PAPER IS LIGHT, FOR DAYLIGHT"; break;
        case Font: decode = fontFaceAvailable(FontFace::Local) ? "THE LETTERS ON SCREEN" : "ONE FONT IN THIS BUILD"; break;
        case Autosave: decode = now.autosaveSeconds == 0 ? "A CRASH LOSES EVERYTHING UNSAVED" : "AT MOST THIS MUCH WORK IS AT RISK"; break;
        case ExportBits:
            decode = now.exportBits == 32 ? "EXACT; FOR A DAW OR MORE MIXING"
                     : now.exportBits == 24 ? "STUDIO PCM, DITHERED"
                                            : "CD QUALITY, DITHERED; PLAYS ANYWHERE";
            break;
        case ExportStems: decode = now.exportStems ? "MIX + A FILE PER TRACK AND SEND" : "ONLY MIX.WAV"; break;
        case ExportWhere: {
            // The full folder, as much of its end as fits.
            std::string path;
            for (unsigned char ch : host->exportRootFor(now)) {
                path += ch == '\\' ? '/' : ch >= 0x20 && ch < 0x7F ? static_cast<char>(std::toupper(ch)) : '?';
            }
            const auto width = static_cast<std::size_t>(kCols);
            decode = path.empty() ? std::string("WHERE EXPORTS GO")
                     : path.size() <= width ? path : "..." + path.substr(path.size() - (width - 3));
            break;
        }
        default: break;
        }
    }
    drawTextAt(fb, 0, kDecodeRow, std::string_view(decode).substr(0, static_cast<std::size_t>(kCols)), decodeColour);
}

} // namespace tracker::ui
