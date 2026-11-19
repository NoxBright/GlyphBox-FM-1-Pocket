#include "tracker/ui/screens/instrument_screen.hpp"

#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/note.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/screens/screen_util.hpp"
#include "tracker/ui/text.hpp"
#include "tracker/ui/widgets.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tracker::ui {

namespace {

using namespace layout;
using namespace engine::model;
using namespace screen_util;
using engine::LoopMode;
using engine::SampleParams;

constexpr int kDecodeRow = kRows - 1;
constexpr int kLabelCol = 0;
constexpr int kValueCol = 8;
constexpr int kBarCells = 12;
constexpr int kWaveTopRow = 15;
constexpr int kWaveRows = 8;

// Screen row of each field.
constexpr int kFieldRow[InstrumentScreen::FieldCount] = {2, 5, 6, 7, 8, 10, 11, 12, 13};
constexpr std::string_view kFieldLabel[InstrumentScreen::FieldCount] = {"TYPE",  "SAMPLE", "VOLUME", "ROOT",   "FINE",
                                                                       "START", "END",    "LOOP",   "LOOP ST"};

const Instrument& current(const ScreenContext& ctx, int id) noexcept
{
    return ctx.doc.song().instruments[static_cast<std::size_t>(id)];
}

bool isSample(const Instrument& inst) noexcept { return inst.type == InstrumentType::Sample; }

void write16(ScreenContext& ctx, int instrument, int param, std::uint16_t v)
{
    const std::uint8_t bytes[2] = {static_cast<std::uint8_t>(v & 0xFF), static_cast<std::uint8_t>(v >> 8)};
    ctx.doc.edit(setInstrumentParams(ctx.doc.song(), instrument, param, bytes));
}

void write8(ScreenContext& ctx, int instrument, int param, std::uint8_t v)
{
    ctx.doc.edit(setInstrumentParam(ctx.doc.song(), instrument, param, v));
}

std::string_view hex4(std::uint16_t v, char (&buf)[5]) noexcept
{
    std::snprintf(buf, sizeof(buf), "%04X", static_cast<unsigned>(v));
    return {buf, 4};
}

} // namespace

void InstrumentScreen::open(int instrument, int track) noexcept
{
    instrument_ = std::clamp(instrument, 0, kInstrumentCount - 1);
    track_ = std::clamp(track, 0, kTrackCount - 1);
}

void InstrumentScreen::change(ScreenContext& ctx, int small, int big, bool isBig)
{
    const Instrument& inst = current(ctx, instrument_);
    const int step = isBig ? big : small;
    using namespace engine::sample_param;

    if (field_ == Type) {
        // NONE <-> SAMPLE for now; the other types arrive with their instruments (M3, M4).
        if (inst.type == InstrumentType::None) {
            Instrument made = engine::makeSampleInstrument(0x00, "");
            made.name = inst.name;
            if (inst.params != Instrument{}.params) {
                made.params = inst.params; // switching back: keep the old settings
            }
            ctx.doc.edit(setInstrument(ctx.doc.song(), instrument_, made));
        } else {
            ctx.doc.edit(setInstrumentType(ctx.doc.song(), instrument_, InstrumentType::None));
        }
        return;
    }
    if (!isSample(inst)) {
        return;
    }
    const SampleParams p = engine::readSampleParams(inst);
    switch (field_) {
    case Sample: write8(ctx, instrument_, kSlot, static_cast<std::uint8_t>(std::clamp(p.sampleSlot + step, 0, kSampleSlots - 1))); break;
    case Volume: write8(ctx, instrument_, kVolume, static_cast<std::uint8_t>(std::clamp(p.volume + step, 0, 0xFF))); break;
    case Root: write8(ctx, instrument_, kRootNote, static_cast<std::uint8_t>(std::clamp(p.rootNote + step, 0, kNoteCount - 1))); break;
    case Fine:
        write8(ctx, instrument_, kFineTune,
               static_cast<std::uint8_t>(static_cast<std::int8_t>(std::clamp(p.fineTune + step, -128, 127))));
        break;
    case Start: write16(ctx, instrument_, kStart, static_cast<std::uint16_t>(std::clamp(p.start + step, 0, 0xFFFF))); break;
    case End: write16(ctx, instrument_, kEnd, static_cast<std::uint16_t>(std::clamp(p.end + step, 0, 0xFFFF))); break;
    case Loop:
        write8(ctx, instrument_, kLoopMode, static_cast<std::uint8_t>(p.loop == LoopMode::Off ? LoopMode::Forward : LoopMode::Off));
        break;
    case LoopStart:
        write16(ctx, instrument_, kLoopStart, static_cast<std::uint16_t>(std::clamp(p.loopStart + step, 0, 0xFFFF)));
        break;
    default: break;
    }
}

void InstrumentScreen::reset(ScreenContext& ctx)
{
    const Instrument& inst = current(ctx, instrument_);
    if (!isSample(inst)) {
        return;
    }
    using namespace engine::sample_param;
    const SampleParams d; // defaults
    switch (field_) {
    case Volume: write8(ctx, instrument_, kVolume, d.volume); break;
    case Root: write8(ctx, instrument_, kRootNote, d.rootNote); break;
    case Fine: write8(ctx, instrument_, kFineTune, 0); break;
    case Start: write16(ctx, instrument_, kStart, d.start); break;
    case End: write16(ctx, instrument_, kEnd, d.end); break;
    case Loop: write8(ctx, instrument_, kLoopMode, 0); break;
    case LoopStart: write16(ctx, instrument_, kLoopStart, d.loopStart); break;
    default: break;
    }
}

void InstrumentScreen::handle(const Action& a, ScreenContext& ctx)
{
    const bool sample = isSample(current(ctx, instrument_));
    switch (a.type) {
    case ActionType::Move:
        if (a.dir == Direction::Up) {
            field_ = std::max(0, field_ - 1);
        } else if (a.dir == Direction::Down) {
            field_ = sample ? std::min(FieldCount - 1, field_ + 1) : Type;
        }
        break;
    case ActionType::PageJump:
        if (a.dir == Direction::Up) {
            field_ = Type;
        } else if (a.dir == Direction::Down) {
            field_ = sample ? FieldCount - 1 : Type;
        }
        break;
    case ActionType::PrevItem:
        instrument_ = std::max(0, instrument_ - 1);
        break;
    case ActionType::NextItem:
        instrument_ = std::min(kInstrumentCount - 1, instrument_ + 1);
        break;
    case ActionType::Confirm:
        if (field_ == Type && !sample) {
            change(ctx, 1, 1, false); // A on TYPE NONE: make it a Sample instrument
        }
        break;
    case ActionType::ValueChange: {
        const bool isBig = a.dir == Direction::Up || a.dir == Direction::Down;
        const int sign = (a.dir == Direction::Right || a.dir == Direction::Up) ? 1 : -1;
        const bool point = field_ == Start || field_ == End || field_ == LoopStart;
        const int small = point ? 0x0100 : 1;
        const int big = point ? 0x1000 : (field_ == Root ? 12 : 16);
        change(ctx, sign * small, sign * big, isBig);
        break;
    }
    case ActionType::Cut: reset(ctx); break;
    default: break;
    }
    if (!isSample(current(ctx, instrument_))) {
        field_ = Type; // the other settings exist only for Sample instruments
    }
}

void InstrumentScreen::play(ScreenContext& ctx)
{
    const Instrument& inst = current(ctx, instrument_);
    const int note = isSample(inst) ? engine::readSampleParams(inst).rootNote : 48;
    ctx.transport.previewNote(track_, instrument_, note);
}

// --- Drawing ------------------------------------------------------------------------

namespace {

void drawWaveform(Framebuffer& fb, const engine::SampleData* data, const SampleParams& p)
{
    const int x0 = kCentre.x + 1;
    const int w = kCentre.w - 2;
    const int top = cellY(kWaveTopRow);
    const int h = kWaveRows * kCellH - 2;
    const int mid = top + h / 2;
    fb.rectOutline({x0 - 1, top - 1, w + 2, h + 2}, Colour::Grid);
    if (data == nullptr || data->frames == 0) {
        return;
    }
    for (int x = 0; x < w; ++x) {
        const auto from = static_cast<std::uint32_t>(static_cast<std::uint64_t>(x) * data->frames / static_cast<std::uint64_t>(w));
        const auto to = std::max(from + 1, static_cast<std::uint32_t>(static_cast<std::uint64_t>(x + 1) * data->frames / static_cast<std::uint64_t>(w)));
        float lo = 0.0f;
        float hi = 0.0f;
        for (std::uint32_t f = from; f < to && f < data->frames; ++f) {
            const float v = data->at(f, 0);
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
        const int yTop = mid - static_cast<int>(std::clamp(hi, -1.0f, 1.0f) * static_cast<float>(h / 2));
        const int yBot = mid - static_cast<int>(std::clamp(lo, -1.0f, 1.0f) * static_cast<float>(h / 2));
        fb.vline(x0 + x, yTop, std::max(1, yBot - yTop + 1), Colour::Text);
    }
    auto markerX = [&](std::uint16_t point) {
        const auto frame = engine::pointToFrame(point, data->frames);
        return x0 + static_cast<int>(static_cast<std::uint64_t>(frame) * static_cast<std::uint64_t>(w - 1) /
                                     std::max<std::uint64_t>(1, data->frames));
    };
    fb.vline(markerX(p.start), top, h, Colour::Play);
    fb.vline(markerX(p.end), top, h, Colour::Warn);
    if (p.loop == LoopMode::Forward) {
        // Dotted and drawn last, so it stays visible where it meets the start (a loop from the top).
        const int x = markerX(p.loopStart);
        for (int y = top; y < top + h; y += 2) {
            fb.set(x, y, Colour::Accent2);
        }
    }
}

void drawDecode(Framebuffer& fb, int field, const Instrument& inst, const engine::SampleData* data)
{
    const int r = kDecodeRow;
    char text[40];
    if (field == InstrumentScreen::Type) {
        drawTextAt(fb, 0, r, isSample(inst) ? "SAMPLE: PLAYS A SAMPLE SLOT" : "NONE: SILENT. A MAKES IT A SAMPLE",
                   Colour::Label);
        return;
    }
    const SampleParams p = engine::readSampleParams(inst);
    const std::uint32_t frames = data ? data->frames : 0;
    switch (field) {
    case InstrumentScreen::Sample:
        if (data) {
            std::snprintf(text, sizeof(text), "%u FRAMES  %d HZ", static_cast<unsigned>(frames), data->sampleRate);
            drawTextAt(fb, 0, r, text, Colour::Text);
        } else {
            drawTextAt(fb, 0, r, "EMPTY SLOT: NOTHING WILL SOUND", Colour::Warn);
        }
        break;
    case InstrumentScreen::Volume: {
        const float g = engine::volumeGain(p.volume);
        if (g <= 0.0f) {
            drawTextAt(fb, 0, r, "SILENT", Colour::Label);
        } else {
            std::snprintf(text, sizeof(text), "%+.1f DB", 20.0 * std::log10(static_cast<double>(g)));
            drawTextAt(fb, 0, r, text, Colour::Text);
        }
        break;
    }
    case InstrumentScreen::Root:
        drawTextAt(fb, 0, r, noteText(p.rootNote).view(), Colour::Value);
        drawTextAt(fb, 4, r, "PLAYS THE SAMPLE AT ITS OWN SPEED", Colour::Label);
        break;
    case InstrumentScreen::Fine:
        std::snprintf(text, sizeof(text), "%+d CENTS", p.fineTune * 100 / 128);
        drawTextAt(fb, 0, r, text, Colour::Text);
        break;
    case InstrumentScreen::Start:
    case InstrumentScreen::End:
    case InstrumentScreen::LoopStart: {
        const std::uint16_t point = field == InstrumentScreen::Start ? p.start : field == InstrumentScreen::End ? p.end : p.loopStart;
        std::snprintf(text, sizeof(text), "FRAME %u OF %u", static_cast<unsigned>(engine::pointToFrame(point, frames)),
                      static_cast<unsigned>(frames));
        drawTextAt(fb, 0, r, text, Colour::Text);
        if (field == InstrumentScreen::LoopStart && p.loop == LoopMode::Off) {
            drawTextAt(fb, 27, r, "LOOP OFF", Colour::Empty);
        }
        break;
    }
    case InstrumentScreen::Loop:
        drawTextAt(fb, 0, r, p.loop == LoopMode::Forward ? "REPEATS LOOP ST..END UNTIL RELEASED" : "PLAYS ONCE, START TO END",
                   Colour::Label);
        break;
    default: break;
    }
}

} // namespace

void InstrumentScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const Song& song = ctx.doc.song();
    const Instrument& inst = current(ctx, instrument_);
    drawTextAt(fb, 0, 0, "INSTRUMENT", Colour::Title);
    drawTextAt(fb, 11, 0, hex2(static_cast<std::uint8_t>(instrument_)).view(), Colour::Value);

    auto label = [&](int f) {
        drawTextAt(fb, kLabelCol, kFieldRow[f], kFieldLabel[f], f == field_ ? Colour::Text : Colour::Label);
    };
    label(Type);
    const std::string_view typeName = isSample(inst) ? "SAMPLE" : "NONE";
    drawTextAt(fb, kValueCol, kFieldRow[Type], typeName, Colour::Name);
    drawTextAt(fb, 0, 3, "NAME", Colour::Label);
    drawTextAt(fb, kValueCol, 3, fixedText(inst.name), Colour::Value);

    const engine::SampleData* data = nullptr;
    SampleParams p;
    if (isSample(inst)) {
        p = engine::readSampleParams(inst);
        data = ctx.samples ? ctx.samples->get(p.sampleSlot) : nullptr;
        char buf[5];
        for (int f = Sample; f < FieldCount; ++f) {
            label(f);
        }
        drawTextAt(fb, kValueCol, kFieldRow[Sample], hex2(p.sampleSlot).view(), Colour::Value);
        drawTextAt(fb, kValueCol + 3, kFieldRow[Sample], fixedText(song.samples[p.sampleSlot].file).substr(0, 24),
                   data ? Colour::Text : Colour::Warn);
        drawParam(fb, kValueCol, kFieldRow[Volume], "", 0, p.volume, kBarCells);
        drawTextAt(fb, kValueCol, kFieldRow[Root], noteText(p.rootNote).view(), Colour::Value);
        drawTextAt(fb, kValueCol, kFieldRow[Fine], hex2(static_cast<std::uint8_t>(p.fineTune)).view(),
                   p.fineTune == 0 ? Colour::Empty : Colour::Value);
        auto point = [&](int f, std::uint16_t v) {
            drawTextAt(fb, kValueCol, kFieldRow[f], hex4(v, buf), Colour::Value);
            drawValueBar(fb, cellX(kValueCol + 5), cellY(kFieldRow[f]), static_cast<std::uint8_t>(v >> 8),
                         kBarCells * kCellW, Colour::Scope);
        };
        point(Start, p.start);
        point(End, p.end);
        drawTextAt(fb, kValueCol, kFieldRow[Loop], p.loop == LoopMode::Forward ? "FORWARD" : "OFF", Colour::Name);
        point(LoopStart, p.loopStart);
        if (p.loop == LoopMode::Off) {
            drawTextAt(fb, kValueCol, kFieldRow[LoopStart], hex4(p.loopStart, buf), Colour::Empty);
        }
        drawWaveform(fb, data, p);
    }

    // Cursor on the value of the current field. hex2()/noteText() return by
    // value, so each text is copied into `stable` within the same statement.
    char stable[12] = {};
    std::string_view cursorText;
    auto put = [&](std::string_view s) {
        const std::size_t n = std::min(s.size(), sizeof(stable));
        std::copy_n(s.data(), n, stable);
        cursorText = std::string_view(stable, n);
    };
    char buf[5];
    switch (field_) {
    case Type: put(typeName); break;
    case Sample: put(hex2(p.sampleSlot).view()); break;
    case Volume: put(hex2(p.volume).view()); break;
    case Root: put(noteText(p.rootNote).view()); break;
    case Fine: put(hex2(static_cast<std::uint8_t>(p.fineTune)).view()); break;
    case Start: put(hex4(p.start, buf)); break;
    case End: put(hex4(p.end, buf)); break;
    case Loop: put(p.loop == LoopMode::Forward ? "FORWARD" : "OFF"); break;
    case LoopStart: put(hex4(p.loopStart, buf)); break;
    default: break;
    }
    drawCursor(fb, kValueCol, kFieldRow[field_], cursorText);

    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    drawDecode(fb, field_, inst, data);
}

} // namespace tracker::ui
