#include "tracker/ui/screens/voice_screen.hpp"

#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/rack/effect_info.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string_view>

namespace tracker::ui {

namespace {

using namespace layout;
using namespace engine::model;
using F = VoiceScreen;

constexpr int kLabelCol = 0;
constexpr int kValueCol = 9;
constexpr int kTextCol = 13;
constexpr int kDecodeRow = kRows - 1;
constexpr int kRowOf[F::FieldCount] = {2, 3, 4, 5, 7, 8, 9, 10, 11, 13, 14, 16};
constexpr std::string_view kLabel[F::FieldCount] = {"FILTER", "CUTOFF", "RESO",  "ENV",    "LFO TO", "RATE",
                                                    "SYNC",   "DEPTH",  "SHAPE", "PITCH", "TIME",   "PAN"};
constexpr std::size_t kByte[F::FieldCount] = {
    offsetof(VoiceSettings, filter),     offsetof(VoiceSettings, cutoffDrop), offsetof(VoiceSettings, resonance),
    offsetof(VoiceSettings, filterEnv),  offsetof(VoiceSettings, lfoTarget),  offsetof(VoiceSettings, lfoRate),
    offsetof(VoiceSettings, lfoSync),    offsetof(VoiceSettings, lfoDepth),   offsetof(VoiceSettings, lfoShape),
    offsetof(VoiceSettings, pitchAmount), offsetof(VoiceSettings, pitchTime), offsetof(VoiceSettings, pan)};

constexpr std::array<std::string_view, 4> kFilterNames = {"OFF", "LOW", "HIGH", "BAND"};
constexpr std::array<std::string_view, 6> kTargetNames = {"OFF", "PITCH", "LEVEL", "CUTOFF", "PAN", "TIMBRE"};
constexpr std::array<std::string_view, 5> kShapeNames = {"SINE", "TRI", "SQUARE", "SAW", "RANDOM"};
constexpr std::array<std::string_view, 2> kSyncNames = {"FREE", "TEMPO"};

bool isChoice(int f) noexcept { return f == F::Filter || f == F::LfoTo || f == F::LfoSync || f == F::LfoShape; }
bool isSigned(int f) noexcept { return f == F::FilterEnv || f == F::PitchAmount || f == F::Pan; }

bool synth(InstrumentType t) noexcept
{
    return t == InstrumentType::Pulse || t == InstrumentType::Wave || t == InstrumentType::Noise || t == InstrumentType::Ceph ||
           t == InstrumentType::Shark;
}

int byteOf(const VoiceSettings& v, int f) noexcept
{
    const auto* raw = reinterpret_cast<const std::uint8_t*>(&v);
    const std::uint8_t b = raw[kByte[f]];
    return isSigned(f) ? static_cast<int>(static_cast<std::int8_t>(b)) : static_cast<int>(b);
}

// The synced RATE's note value (0-11), from its byte.
int noteValueOf(std::uint8_t rate) noexcept
{
    return std::clamp(static_cast<int>(std::lround(rate * (engine::kTremoloRates - 1) / 255.0)), 0, engine::kTremoloRates - 1);
}

std::string hertz(double hz)
{
    char b[16];
    if (hz >= 1000.0) {
        std::snprintf(b, sizeof(b), "%.1fKHZ", hz / 1000.0);
    } else if (hz >= 10.0) {
        std::snprintf(b, sizeof(b), "%.0fHZ", hz);
    } else {
        std::snprintf(b, sizeof(b), "%.2fHZ", hz);
    }
    return b;
}

std::string_view help(int f) noexcept
{
    switch (f) {
    case F::Filter: return "A FILTER FOR EVERY NOTE OF THIS ONE";
    case F::Cutoff: return "WHERE THE FILTER CUTS";
    case F::Resonance: return "A PEAK AT THE CUTOFF";
    case F::FilterEnv: return "THE VOLUME ENVELOPE MOVES THE CUTOFF";
    case F::LfoTo: return "WHAT THE LFO MOVES";
    case F::LfoRate: return "HOW FAST: HZ, OR A NOTE VALUE";
    case F::LfoSync: return "TEMPO: RATE IS A NOTE VALUE";
    case F::LfoDepth: return "HOW FAR THE LFO MOVES IT";
    case F::LfoShape: return "THE LFO'S SHAPE";
    case F::PitchAmount: return "SEMITONES AT THE START OF EACH NOTE";
    case F::PitchTime: return "HOW FAST THE PITCH FALLS BACK";
    case F::Pan: return "WHERE THIS INSTRUMENT SITS, L TO R";
    default: return {};
    }
}

} // namespace

std::string VoiceScreen::valueText(int f, const VoiceSettings& v)
{
    char b[24];
    const int x = byteOf(v, f);
    switch (f) {
    case Filter: return std::string(kFilterNames[static_cast<std::size_t>(std::min(x, 3))]);
    case LfoTo: return std::string(kTargetNames[static_cast<std::size_t>(std::min(x, 5))]);
    case LfoSync: return std::string(kSyncNames[static_cast<std::size_t>(std::min(x, 1))]);
    case LfoShape: return std::string(kShapeNames[static_cast<std::size_t>(std::min(x, 4))]);
    case Cutoff: return hertz(20.0 * std::pow(1000.0, v.cutoff() / 255.0));
    case Resonance:
    case LfoDepth:
        std::snprintf(b, sizeof(b), "%d%%", static_cast<int>(std::lround(x * 100.0 / 255.0)));
        return b;
    case FilterEnv:
        if (x == 0) {
            return "OFF";
        }
        std::snprintf(b, sizeof(b), "%+.1f OCT", x / 127.0 * 6.0);
        return b;
    case LfoRate: {
        if (v.lfoSync != 0) {
            const auto& steps = engine::effectInfo(EffectType::Tremolo).params[1].steps;
            return std::string(steps[static_cast<std::size_t>(noteValueOf(v.lfoRate))]);
        }
        return hertz(0.05 * std::pow(600.0, x / 255.0));
    }
    case PitchAmount:
        if (x == 0) {
            return "OFF";
        }
        std::snprintf(b, sizeof(b), "%+d ST", x);
        return b;
    case PitchTime: {
        const double t = 0.005 + (x / 255.0) * (x / 255.0) * 2.0;
        std::snprintf(b, sizeof(b), t < 1.0 ? "%.0f MS" : "%.2f S", t < 1.0 ? t * 1000.0 : t);
        return b;
    }
    case Pan:
        if (x == 0) {
            return "CENTRE";
        }
        std::snprintf(b, sizeof(b), "%c%d", x < 0 ? 'L' : 'R', static_cast<int>(std::lround(std::abs(x) * 100.0 / 127.0)));
        return b;
    default: return {};
    }
}

void VoiceScreen::open(int instrument, int track) noexcept
{
    instrument_ = std::clamp(instrument, 0, kInstrumentCount - 1);
    track_ = track;
}

void VoiceScreen::play(ScreenContext& ctx) { ctx.transport.previewNote(track_, instrument_, 48); }

void VoiceScreen::change(ScreenContext& ctx, Direction d)
{
    const Song& song = ctx.doc.song();
    const VoiceSettings& v = song.voices[static_cast<std::size_t>(instrument_)];
    const bool big = d == Direction::Up || d == Direction::Down;
    const int sign = d == Direction::Right || d == Direction::Up ? 1 : -1;
    const int x = byteOf(v, field_);
    int next = x;
    switch (field_) {
    case Filter: next = std::clamp(x + sign, 0, static_cast<int>(VoiceFilter::Count) - 1); break;
    case LfoTo: {
        // TIMBRE is CEPH's (and SHARK's, where it moves DETUNE): the other synths stop at PAN.
        const InstrumentType t = song.instruments[static_cast<std::size_t>(instrument_)].type;
        const bool timbre = t == InstrumentType::Ceph || t == InstrumentType::Shark;
        next = std::clamp(x + sign, 0, timbre ? static_cast<int>(LfoTarget::Timbre) : static_cast<int>(LfoTarget::Pan));
        break;
    }
    case LfoSync: next = std::clamp(x + sign, 0, 1); break;
    case LfoShape: next = std::clamp(x + sign, 0, static_cast<int>(LfoShape::Count) - 1); break;
    case Cutoff: next = std::clamp(x - sign * (big ? 16 : 1), 0, 0xFF); break; // stored as FF - CUTOFF: up is down
    case LfoRate:
        if (v.lfoSync != 0) { // a note value at a time, slowest (1/1) to fastest (1/64)
            const int k = std::clamp(noteValueOf(v.lfoRate) + sign, 0, engine::kTremoloRates - 1);
            next = static_cast<int>(std::lround(k * 255.0 / (engine::kTremoloRates - 1)));
        } else {
            next = std::clamp(x + sign * (big ? 16 : 1), 0, 0xFF);
        }
        break;
    case FilterEnv:
    case Pan: next = std::clamp(x + sign * (big ? 16 : 1), -127, 127); break;
    case PitchAmount: next = std::clamp(x + sign * (big ? 12 : 1), -48, 48); break; // A+Up/Down: an octave
    default: next = std::clamp(x + sign * (big ? 16 : 1), 0, 0xFF); break;
    }
    if (next != x) {
        ctx.doc.edit(setVoiceByte(song, instrument_, kByte[field_], static_cast<std::uint8_t>(next & 0xFF)));
    }
}

void VoiceScreen::handle(const Action& a, ScreenContext& ctx)
{
    switch (a.type) {
    case ActionType::Move:
        if (a.dir == Direction::Up || a.dir == Direction::Down) {
            field_ = std::clamp(field_ + (a.dir == Direction::Down ? 1 : -1), 0, FieldCount - 1);
        }
        break;
    case ActionType::PageJump:
        // B+Up/Down: the first setting of the group above or below.
        if (a.dir == Direction::Down) {
            field_ = field_ < LfoTo ? LfoTo : field_ < PitchAmount ? PitchAmount : Pan;
        } else if (a.dir == Direction::Up) {
            field_ = field_ > PitchTime ? PitchAmount : field_ > LfoShape ? LfoTo : Filter;
        }
        break;
    case ActionType::PrevItem: instrument_ = std::max(0, instrument_ - 1); break;
    case ActionType::NextItem: instrument_ = std::min(kInstrumentCount - 1, instrument_ + 1); break;
    case ActionType::ValueChange: change(ctx, a.dir); break;
    case ActionType::Cut: // B+A: back to 00, which is "nothing"
        if (byteOf(ctx.doc.song().voices[static_cast<std::size_t>(instrument_)], field_) != 0) {
            ctx.doc.edit(setVoiceByte(ctx.doc.song(), instrument_, kByte[field_], 0));
        }
        break;
    default: break;
    }
}

void VoiceScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const Song& song = ctx.doc.song();
    const Instrument& inst = song.instruments[static_cast<std::size_t>(instrument_)];
    const VoiceSettings& v = song.voices[static_cast<std::size_t>(instrument_)];

    drawTextAt(fb, 0, 0, "VOICE", Colour::Title);
    drawTextAt(fb, 6, 0, hex2(static_cast<std::uint8_t>(instrument_)).view(), Colour::Value);
    const std::string_view name(inst.name.data(), static_cast<std::size_t>(std::find(inst.name.begin(), inst.name.end(), '\0') - inst.name.begin()));
    drawTextAt(fb, 9, 0, name.empty() ? std::string_view("(NO NAME)") : name, name.empty() ? Colour::Empty : Colour::Name);

    const bool used = synth(inst.type);
    for (int f = 0; f < FieldCount; ++f) {
        const int row = kRowOf[f];
        drawTextAt(fb, kLabelCol, row, kLabel[f], f == field_ ? Colour::Text : Colour::Label);
        const int x = byteOf(v, f);
        const Colour value = !used ? Colour::Empty : x == 0 ? Colour::Text : Colour::Value;
        if (f == LfoTo && v.lfoTarget == static_cast<std::uint8_t>(LfoTarget::Timbre) && inst.type == InstrumentType::Shark) {
            drawTextAt(fb, kValueCol, row, "DETUNE", value); // on SHARK, TIMBRE is DETUNE
        } else if (isChoice(f)) {
            drawTextAt(fb, kValueCol, row, valueText(f, v), value);
        } else {
            const std::uint8_t raw = f == Cutoff ? v.cutoff() : static_cast<std::uint8_t>(x & 0xFF);
            drawTextAt(fb, kValueCol, row, hex2(raw).view(), value);
            drawTextAt(fb, kTextCol, row, valueText(f, v), used ? Colour::Name : Colour::Empty);
        }
    }
    // Group lines, and the cursor.
    for (int row : {6, 12, 15}) {
        fb.hline(kCentre.x, cellY(row) + kCellH / 2, kCentre.w, Colour::Grid);
    }
    const int x = byteOf(v, field_);
    const std::string cursor = isChoice(field_) ? valueText(field_, v)
                                                : std::string(hex2(field_ == Cutoff ? v.cutoff() : static_cast<std::uint8_t>(x & 0xFF)).view());
    const bool detune = field_ == LfoTo && v.lfoTarget == static_cast<std::uint8_t>(LfoTarget::Timbre) && inst.type == InstrumentType::Shark;
    drawCursor(fb, kValueCol, kRowOf[field_], detune ? std::string("DETUNE") : cursor);

    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    if (!used) {
        drawTextAt(fb, 0, kDecodeRow, "ONLY THE SYNTH INSTRUMENTS USE THIS", Colour::Warn);
    } else {
        drawTextAt(fb, 0, kDecodeRow, help(field_), Colour::Label);
    }
}

} // namespace tracker::ui
