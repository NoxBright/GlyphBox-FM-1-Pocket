#include "tracker/ui/screens/sample_screen.hpp"

#include "tracker/engine/clamp.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/note.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/screens/screen_util.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tracker::ui {

namespace {

using namespace layout;
using namespace engine::model;
using engine::LoopMode;
using engine::SampleParams;
using screen_util::fixedText;
namespace sp = engine::sample_param;
using F = SampleScreen::Field;

constexpr int kDecodeRow = kRows - 1;
constexpr int kWaveTopRow = 3;
constexpr int kWaveRows = 11;
constexpr int kWaveX = kCentre.x + 1;
constexpr int kWaveW = kCentre.w - 2; // 232
constexpr int kLeftLabel = 0;
constexpr int kLeftValue = 8;
constexpr int kRightLabel = 20;
constexpr int kRightValue = 30;
constexpr int kFirstRow = 16;
constexpr std::int64_t kFull = 0x10000; // point units across the whole sample

constexpr int kSliceRow = 21; // SLICE and SL ST, under the left column while SLICES is on

bool rightColumn(int f) noexcept { return f >= F::Reverse && f <= F::Zoom; }
int rowOf(int f) noexcept
{
    return f >= F::Slice ? kSliceRow + (f - F::Slice) : kFirstRow + (rightColumn(f) ? f - F::Reverse : f);
}
int valueCol(int f) noexcept { return rightColumn(f) ? kRightValue : kLeftValue; }

constexpr std::string_view kLabels[F::FieldCount] = {"START", "END", "LOOP", "LOOP ST", "REVERSE", "NORMALISE", "SLICES", "ZOOM",
                                                     "SLICE", "SL ST"};

bool sliced(const SampleParams& p) noexcept { return p.slices >= 2; }

// The slice SLICE and SL ST can show: 1 to SLICES - 1 (1 while SLICES is off). Plain values, no
// std::clamp/std::max of temporaries: MSVC 19.52's optimiser built a wild pointer from those here
// when SLICES had just gone to 0 (Windows CI, Release only).
// The note that plays slice `slice`: that many semitones above the root, or past B-9 the
// same slice SLICES notes lower (the voice takes (note - root) mod SLICES).
int sliceNote(int slice, const SampleParams& p) noexcept
{
    const int note = p.rootNote + slice;
    return note >= engine::model::kNoteCount && p.slices > 0 ? note - p.slices : note;
}

int validSlice(int slice, const SampleParams& p) noexcept
{
    const int last = sliced(p) ? p.slices - 1 : 1;
    return slice < 1 ? 1 : slice > last ? last : slice;
}

// Where slice k starts, in points (k = 0: START, k = n: END): set, or where equal slices would
// put it, never before the slice before it. The voice works the same in frames (decision 0056).
std::uint16_t slicePoint(const SampleParams& p, const SliceStarts& starts, int k) noexcept
{
    const int n = p.slices;
    if (k <= 0 || n < 2) {
        return p.start;
    }
    if (k >= n) {
        return p.end;
    }
    const int length = std::max(0, static_cast<int>(p.end) - static_cast<int>(p.start));
    int previous = p.start;
    for (int i = 1; i <= k; ++i) {
        const int even = p.start + length * i / n;
        const int set = starts.at(i);
        previous = engine::clampTo(set != 0 ? set : even, previous, static_cast<int>(p.end));
    }
    return static_cast<std::uint16_t>(previous);
}

const Instrument& current(const ScreenContext& ctx, int id) noexcept
{
    return ctx.doc.song().instruments[static_cast<std::size_t>(id)];
}

void write8(ScreenContext& ctx, int instrument, int param, std::uint8_t v)
{
    ctx.doc.edit(setInstrumentParam(ctx.doc.song(), instrument, param, v));
}

void write16(ScreenContext& ctx, int instrument, int param, std::uint16_t v)
{
    const std::uint8_t bytes[2] = {static_cast<std::uint8_t>(v & 0xFF), static_cast<std::uint8_t>(v >> 8)};
    ctx.doc.edit(setInstrumentParams(ctx.doc.song(), instrument, param, bytes));
}

// The point a field edits (the zoom centres on it), else the start.
std::uint16_t focusPoint(int field, const SampleParams& p, const SliceStarts& starts, int slice) noexcept
{
    if (field == F::Slice || field == F::SliceStart) {
        return slicePoint(p, starts, slice);
    }
    return field == F::End ? p.end : field == F::LoopStart ? p.loopStart : p.start;
}

const SliceStarts& slicesOf(const ScreenContext& ctx, int id) noexcept
{
    return ctx.doc.song().slices[static_cast<std::size_t>(id)];
}

} // namespace

int SampleScreen::pointStep(int zoom) noexcept
{
    return std::max<int>(1, static_cast<int>(kFull / (static_cast<std::int64_t>(kWaveW) << std::clamp(zoom, 0, kMaxZoom))));
}

void SampleScreen::open(int instrument, int track) noexcept
{
    instrument_ = std::clamp(instrument, 0, kInstrumentCount - 1);
    track_ = std::clamp(track, 0, kTrackCount - 1);
}

void SampleScreen::change(ScreenContext& ctx, int sign, bool big)
{
    if (field_ == F::Zoom) {
        zoom_ = std::clamp(zoom_ + sign * (big ? 4 : 1), 0, kMaxZoom);
        return;
    }
    const SampleParams p = engine::readSampleParams(current(ctx, instrument_));
    const int step = pointStep(zoom_) * (big ? 16 : 1);
    auto point = [&](int param, std::uint16_t now) {
        write16(ctx, instrument_, param, static_cast<std::uint16_t>(std::clamp(now + sign * step, 0, 0xFFFF)));
    };
    switch (field_) {
    case F::Start: point(sp::kStart, p.start); break;
    case F::End: point(sp::kEnd, p.end); break;
    case F::LoopStart: point(sp::kLoopStart, p.loopStart); break;
    case F::Loop: write8(ctx, instrument_, sp::kLoopMode, p.loop == LoopMode::Off ? 1 : 0); break;
    case F::Reverse: write8(ctx, instrument_, sp::kReverse, p.reverse ? 0 : 1); break;
    case F::Normalise: write8(ctx, instrument_, sp::kNormalise, p.normalise ? 0 : 1); break;
    case F::Slices: {
        int n = p.slices < 2 ? 0 : p.slices;
        n += sign * (big ? 16 : 1);
        if (n == 1) {
            n = sign > 0 ? 2 : 0; // one slice is no slicing: step over it
        }
        write8(ctx, instrument_, sp::kSlices, static_cast<std::uint8_t>(std::clamp(n, 0, sp::kMaxSlices)));
        break;
    }
    case F::Slice:
        if (sliced(p)) {
            slice_ = validSlice(slice_ + sign * (big ? 8 : 1), p);
        }
        break;
    case F::SliceStart:
        if (sliced(p)) {
            // Between the starts of its neighbours, so slices never cross; 0000 means "even", so a
            // start at the very beginning of the sample is stored as 0001.
            const SliceStarts& starts = slicesOf(ctx, instrument_);
            const int low = slicePoint(p, starts, slice_ - 1);
            const int high = slicePoint(p, starts, slice_ + 1);
            const int now = slicePoint(p, starts, slice_);
            const int next = engine::clampTo(now + sign * step, low, high);
            ctx.doc.edit(setSliceStart(ctx.doc.song(), instrument_, slice_, static_cast<std::uint16_t>(std::max(1, next))));
        }
        break;
    default: break;
    }
}

void SampleScreen::reset(ScreenContext& ctx)
{
    const SampleParams d;
    switch (field_) {
    case F::Start: write16(ctx, instrument_, sp::kStart, d.start); break;
    case F::End: write16(ctx, instrument_, sp::kEnd, d.end); break;
    case F::LoopStart: write16(ctx, instrument_, sp::kLoopStart, d.loopStart); break;
    case F::Loop: write8(ctx, instrument_, sp::kLoopMode, 0); break;
    case F::Reverse: write8(ctx, instrument_, sp::kReverse, 0); break;
    case F::Normalise: write8(ctx, instrument_, sp::kNormalise, 0); break;
    case F::Slices: write8(ctx, instrument_, sp::kSlices, 0); break;
    case F::Zoom: zoom_ = 0; break;
    case F::Slice: slice_ = 1; break;
    case F::SliceStart: ctx.doc.edit(setSliceStart(ctx.doc.song(), instrument_, slice_, 0)); break; // back to even
    default: break;
    }
}

void SampleScreen::handle(const Action& a, ScreenContext& ctx)
{
    const bool isSample = current(ctx, instrument_).type == InstrumentType::Sample;
    const SampleParams now = engine::readSampleParams(current(ctx, instrument_));
    // SLICE and SL ST exist only while SLICES is on (an undo or another instrument can turn it off).
    if (field_ >= F::Slice && !sliced(now)) {
        field_ = F::Slices;
    }
    slice_ = validSlice(slice_, now);
    switch (a.type) {
    case ActionType::Move:
        if (field_ >= F::Slice) {
            if (a.dir == Direction::Up) {
                field_ = field_ == F::SliceStart ? F::Slice : F::LoopStart;
            } else if (a.dir == Direction::Down && field_ == F::Slice) {
                field_ = F::SliceStart;
            } else if (a.dir == Direction::Right) {
                field_ = F::Slices;
            }
        } else if (a.dir == Direction::Up && field_ != F::Start && field_ != F::Reverse) {
            --field_;
        } else if (a.dir == Direction::Down && field_ == F::LoopStart && sliced(now)) {
            field_ = F::Slice;
        } else if (a.dir == Direction::Down && field_ != F::LoopStart && field_ != F::Zoom) {
            ++field_;
        } else if (a.dir == Direction::Right && !rightColumn(field_)) {
            field_ += F::Reverse;
        } else if (a.dir == Direction::Left && rightColumn(field_)) {
            field_ -= F::Reverse;
        }
        break;
    case ActionType::PageJump:
        if (a.dir == Direction::Up) {
            field_ = rightColumn(field_) ? F::Reverse : F::Start;
        } else if (a.dir == Direction::Down) {
            // The bottom of the column: in the left one SL ST while SLICES is on (it sits under LOOP ST).
            field_ = rightColumn(field_) ? F::Zoom : sliced(now) ? F::SliceStart : F::LoopStart;
        }
        break;
    case ActionType::PrevItem: instrument_ = std::max(0, instrument_ - 1); break;
    case ActionType::NextItem: instrument_ = std::min(kInstrumentCount - 1, instrument_ + 1); break;
    case ActionType::ValueChange:
        if (isSample || field_ == F::Zoom) {
            change(ctx, (a.dir == Direction::Right || a.dir == Direction::Up) ? 1 : -1, a.dir == Direction::Up || a.dir == Direction::Down);
        }
        break;
    case ActionType::Cut:
        if (isSample || field_ == F::Zoom) {
            reset(ctx);
        }
        break;
    default: break;
    }
}

void SampleScreen::play(ScreenContext& ctx)
{
    const Instrument& inst = current(ctx, instrument_);
    if (inst.type != InstrumentType::Sample) {
        ctx.transport.previewNote(track_, instrument_, 48);
        return;
    }
    const SampleParams p = engine::readSampleParams(inst);
    int note = p.rootNote;
    if (field_ >= F::Slice && sliced(p)) {
        // On SLICE or SL ST: the slice being edited, which plays that many semitones above the
        // root; past B-9 the same slice an octave of slices lower (slices wrap every SLICES notes).
        note = sliceNote(validSlice(slice_, p), p);
    }
    ctx.transport.previewNote(track_, instrument_, note);
}

void SampleScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const Instrument& inst = current(ctx, instrument_);
    char text[48];
    drawTextAt(fb, 0, 0, "SAMPLE", Colour::Title);
    drawTextAt(fb, 7, 0, hex2(static_cast<std::uint8_t>(instrument_)).view(), Colour::Value);
    drawTextAt(fb, 10, 0, fixedText(inst.name), Colour::Name);
    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    if (inst.type != InstrumentType::Sample) {
        drawTextAt(fb, 0, 8, "NOT A SAMPLE INSTRUMENT", Colour::Warn);
        drawTextAt(fb, 0, kDecodeRow, "L/R: ANOTHER INSTRUMENT", Colour::Label);
        return;
    }
    const SampleParams p = engine::readSampleParams(inst);
    const engine::SampleData* data = ctx.samples ? ctx.samples->get(p.sampleSlot) : nullptr;
    const std::uint32_t frames = data ? data->frames : 0;

    std::snprintf(text, sizeof(text), "SLOT %02X", static_cast<unsigned>(p.sampleSlot));
    drawTextAt(fb, 0, 1, text, Colour::Label);
    // A damaged file can name a slot past 7F: show none rather than read past the slots.
    const std::string_view file = p.sampleSlot < engine::model::kSampleSlots ? fixedText(ctx.doc.song().samples[p.sampleSlot].file)
                                                                             : std::string_view("--");
    drawTextAt(fb, 8, 1, file.substr(0, 18), data ? Colour::Text : Colour::Warn);
    if (data) {
        std::snprintf(text, sizeof(text), "%dHZ", data->sampleRate);
        drawTextAt(fb, 31, 1, text, Colour::Empty);
    }

    // The waveform, zoomed around the focus point.
    const int top = cellY(kWaveTopRow);
    const int h = kWaveRows * kCellH;
    const int mid = top + h / 2;
    fb.rectOutline({kWaveX - 1, top - 1, kWaveW + 2, h + 2}, Colour::Grid);
    fb.hline(kWaveX, mid, kWaveW, Colour::Grid);
    const std::int64_t visible = kFull >> zoom_;
    const SliceStarts& starts = slicesOf(ctx, instrument_);
    const bool slicing = sliced(p);
    const int field = field_ >= F::Slice && !slicing ? static_cast<int>(F::Slices) : field_;
    const int slice = validSlice(slice_, p);
    const std::int64_t focus = focusPoint(field, p, starts, slice);
    const std::int64_t viewStart = std::clamp<std::int64_t>(focus - visible / 2, 0, kFull - visible);
    auto xOf = [&](std::int64_t point) { return static_cast<int>((point - viewStart) * kWaveW / visible); };
    auto visibleX = [&](std::int64_t point) { const int x = xOf(point); return x >= 0 && x < kWaveW; };
    const std::uint32_t regionFrom = engine::pointToFrame(p.start, frames);
    const std::uint32_t regionTo = engine::pointToFrame(p.end, frames);
    if (frames > 0) {
        for (int x = 0; x < kWaveW; ++x) {
            const std::int64_t u0 = viewStart + x * visible / kWaveW;
            const std::int64_t u1 = viewStart + (x + 1) * visible / kWaveW;
            const auto f0 = static_cast<std::uint32_t>(u0 * frames / kFull);
            const auto f1 = std::max(f0 + 1, static_cast<std::uint32_t>(u1 * frames / kFull));
            float lo = 0.0f;
            float hi = 0.0f;
            for (std::uint32_t f = f0; f < f1 && f < frames; ++f) {
                const float v = data->at(f, 0);
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            }
            const float scale = p.normalise && data->peak > 0.0f ? 1.0f / data->peak : 1.0f;
            const int yTop = mid - static_cast<int>(std::clamp(hi * scale, -1.0f, 1.0f) * static_cast<float>(h / 2 - 1));
            const int yBot = mid - static_cast<int>(std::clamp(lo * scale, -1.0f, 1.0f) * static_cast<float>(h / 2 - 1));
            const bool inside = f0 >= regionFrom && f0 < regionTo;
            fb.vline(kWaveX + x, yTop, std::max(1, yBot - yTop + 1), inside ? Colour::Text : Colour::Empty);
        }
        // Slice lines inside the region, where the voice cuts them; the one SL ST moves is solid.
        if (slicing && regionTo > regionFrom) {
            for (int k = 1; k < p.slices; ++k) {
                const std::uint64_t f = engine::sliceStartFrame(regionFrom, regionTo, p.slices, k, &starts, frames);
                const std::int64_t u = static_cast<std::int64_t>(f * kFull / frames);
                if (!visibleX(u)) {
                    continue;
                }
                if (k == slice && field >= F::Slice) {
                    fb.vline(kWaveX + xOf(u), top, h, Colour::Title);
                } else {
                    for (int y = top; y < top + h; y += 3) {
                        fb.set(kWaveX + xOf(u), y, Colour::Accent);
                    }
                }
            }
        }
        if (visibleX(p.start)) {
            fb.vline(kWaveX + xOf(p.start), top, h, Colour::Play);
        }
        if (visibleX(p.end)) {
            fb.vline(kWaveX + std::min(kWaveW - 1, xOf(p.end)), top, h, Colour::Warn);
        }
        if (p.loop == LoopMode::Forward && visibleX(p.loopStart)) {
            for (int y = top; y < top + h; y += 2) {
                fb.set(kWaveX + xOf(p.loopStart), y, Colour::Accent2);
            }
        }
    }
    // Where the view sits in the whole sample.
    const int barY = top + h + 2;
    fb.hline(kWaveX, barY, kWaveW, Colour::Grid);
    fb.hline(kWaveX + static_cast<int>(viewStart * kWaveW / kFull), barY,
             std::max(1, static_cast<int>(visible * kWaveW / kFull)), Colour::Accent);

    // Settings.
    char values[F::FieldCount][12] = {};
    std::snprintf(values[F::Start], 12, "%04X", static_cast<unsigned>(p.start));
    std::snprintf(values[F::End], 12, "%04X", static_cast<unsigned>(p.end));
    std::snprintf(values[F::Loop], 12, "%s", p.loop == LoopMode::Forward ? "FORWARD" : "OFF");
    std::snprintf(values[F::LoopStart], 12, "%04X", static_cast<unsigned>(p.loopStart));
    std::snprintf(values[F::Reverse], 12, "%s", p.reverse ? "ON" : "OFF");
    std::snprintf(values[F::Normalise], 12, "%s", p.normalise ? "ON" : "OFF");
    if (p.slices >= 2) {
        std::snprintf(values[F::Slices], 12, "%02X", static_cast<unsigned>(p.slices));
    } else {
        std::snprintf(values[F::Slices], 12, "OFF");
    }
    std::snprintf(values[F::Zoom], 12, "%dX", 1 << zoom_);
    std::snprintf(values[F::Slice], 12, "%02X OF %02X", static_cast<unsigned>(slice), static_cast<unsigned>(std::max(0, p.slices - 1)));
    std::snprintf(values[F::SliceStart], 12, "%04X", static_cast<unsigned>(slicePoint(p, starts, slice)));
    for (int f = 0; f < F::FieldCount; ++f) {
        if (f >= F::Slice && !slicing) {
            continue; // only while SLICES is on
        }
        // `field`, not field_: after an undo turns SLICES off the cursor is on SLICES, and so is the lit label.
        drawTextAt(fb, rightColumn(f) ? kRightLabel : kLeftLabel, rowOf(f), kLabels[f], f == field ? Colour::Text : Colour::Label);
        const bool off = (f == F::LoopStart && p.loop == LoopMode::Off) ||
                         ((f == F::Reverse || f == F::Normalise || f == F::Slices || f == F::Loop) && values[f][1] == 'F');
        const bool evenStart = f == F::SliceStart && starts.at(slice) == 0;
        drawTextAt(fb, valueCol(f), rowOf(f), values[f], off || evenStart ? Colour::Empty : f == F::Loop ? Colour::Name : Colour::Value);
        if (f == F::SliceStart) {
            drawTextAt(fb, valueCol(f) + 5, rowOf(f), evenStart ? "EVEN" : "MOVED", evenStart ? Colour::Empty : Colour::Label);
        }
    }
    drawCursor(fb, valueCol(field), rowOf(field), field == F::Slice ? std::string_view(values[field], 2) : std::string_view(values[field]));

    // Decode line.
    switch (field) {
    case F::Slice: {
        const auto note = noteText(static_cast<std::uint8_t>(sliceNote(slice, p)));
        std::snprintf(text, sizeof(text), "SLICE %02X PLAYS ON %.*s  A+L/R: ANOTHER", static_cast<unsigned>(slice),
                      static_cast<int>(note.view().size()), note.view().data());
        break;
    }
    case F::SliceStart: {
        const std::uint32_t frame = engine::sliceStartFrame(regionFrom, regionTo, p.slices, slice, &starts, frames);
        std::snprintf(text, sizeof(text), "%s FRAME %u  %.3f S", starts.at(slice) == 0 ? "EVEN," : "B+A EVEN,", static_cast<unsigned>(frame),
                      data ? static_cast<double>(frame) / data->sampleRate : 0.0);
        break;
    }
    case F::Start:
    case F::End:
    case F::LoopStart: {
        const std::uint16_t point = focusPoint(field, p, starts, slice);
        const std::uint32_t frame = engine::pointToFrame(point, frames);
        std::snprintf(text, sizeof(text), "FRAME %u OF %u  %.3f S", static_cast<unsigned>(frame), static_cast<unsigned>(frames),
                      data ? static_cast<double>(frame) / data->sampleRate : 0.0);
        break;
    }
    case F::Loop: std::snprintf(text, sizeof(text), "%s", p.loop == LoopMode::Forward ? "REPEATS LOOP ST..END UNTIL RELEASED" : "PLAYS ONCE, START TO END"); break;
    case F::Reverse: std::snprintf(text, sizeof(text), "%s", p.reverse ? "PLAYS THE REGION BACKWARDS" : "PLAYS FORWARDS"); break;
    case F::Normalise:
        if (data == nullptr || data->peak <= 0.0f) {
            std::snprintf(text, sizeof(text), "SILENT SAMPLE: NOTHING TO SCALE");
        } else if (p.normalise) {
            std::snprintf(text, sizeof(text), "%+.1f DB: PEAK AT FULL SCALE", -20.0 * std::log10(static_cast<double>(data->peak)));
        } else {
            std::snprintf(text, sizeof(text), "OFF: PEAK AT %.1f DB", 20.0 * std::log10(static_cast<double>(data->peak)));
        }
        break;
    case F::Slices:
        if (p.slices >= 2) {
            const auto root = noteText(p.rootNote);
            std::snprintf(text, sizeof(text), "%d SLICES: %.*s = 1ST, EACH +1 THE NEXT", p.slices,
                          static_cast<int>(root.view().size()), root.view().data());
        } else {
            std::snprintf(text, sizeof(text), "OFF: EVERY NOTE PLAYS THE REGION");
        }
        break;
    default: std::snprintf(text, sizeof(text), "ZOOM %dX  A+L/R STEPS %d", 1 << zoom_, pointStep(zoom_)); break;
    }
    drawTextAt(fb, 0, kDecodeRow, text, data || field == F::Zoom ? Colour::Text : Colour::Warn);
}

} // namespace tracker::ui
