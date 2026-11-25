#include "tracker/ui/screens/wave_screen.hpp"

#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/engine/synth/wave_tables.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/screens/screen_util.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace tracker::ui {

namespace {

using namespace layout;
using namespace engine::model;
using screen_util::hexDigit;
using Points = std::array<std::int8_t, kWaveLength>;

constexpr int kDecodeRow = kRows - 1;
constexpr int kFieldRow = 2;
constexpr int kToolRow = 3;
constexpr int kGraphTopRow = 5;
constexpr int kGraphRows = 16;
constexpr int kFrameStripRow = 22;
constexpr int kPointW = 3;
constexpr int kGraphW = kWaveLength * kPointW; // 192
constexpr int kGraphX = kCentre.x + (kCentre.w - kGraphW) / 2;

// Screen cell of each field's value (WAVE holds a name up to 8 letters: "TRIANGLE", "DRAWN F").
constexpr int kValueCol[WaveScreen::FieldCount] = {5, 20, 30, 5, 18, 0};
constexpr int kValueRow[WaveScreen::FieldCount] = {kFieldRow, kFieldRow, kFieldRow, kToolRow, kToolRow, 0};

std::int8_t clampPoint(int v) noexcept { return static_cast<std::int8_t>(std::clamp(v, -127, 127)); }

const Points& framePoints(const ScreenContext& ctx, int wave, int frame) noexcept
{
    return ctx.doc.song().waves[static_cast<std::size_t>(wave)].frames[static_cast<std::size_t>(frame)];
}

int framesInUse(const ScreenContext& ctx, int wave) noexcept
{
    return ctx.doc.song().waves[static_cast<std::size_t>(wave)].framesInUse();
}

const Instrument& instrumentOf(const ScreenContext& ctx, int i) noexcept
{
    return ctx.doc.song().instruments[static_cast<std::size_t>(i)];
}

// What a WAVE instrument plays: 0-7 a basic shape, 8-23 drawn wave 0-F; -1 if not a WAVE.
int shapeOf(const Instrument& inst) noexcept
{
    return inst.type == InstrumentType::Wave ? std::min<int>(engine::readChipParams(inst).shape, engine::kWaveChoices - 1) : -1;
}

int drawnOf(int shape) noexcept { return engine::isDrawnWave(shape) ? shape - engine::kWaveDrawnFirst : -1; }

std::string shapeName(int shape)
{
    if (shape < 0) {
        return "--";
    }
    if (engine::isDrawnWave(shape)) {
        char b[12];
        std::snprintf(b, sizeof(b), "DRAWN %X", static_cast<unsigned>(shape - engine::kWaveDrawnFirst));
        return b;
    }
    return std::string(engine::kWaveShapeNames[static_cast<std::size_t>(shape)]);
}

// Other WAVE instruments that play drawn wave `drawn` (all of them with except = -1).
int othersPlaying(const Song& song, int drawn, int except) noexcept
{
    int n = 0;
    for (int i = 0; i < kInstrumentCount; ++i) {
        n += i != except && shapeOf(song.instruments[static_cast<std::size_t>(i)]) == engine::kWaveDrawnFirst + drawn ? 1 : 0;
    }
    return n;
}

// A drawn wave no instrument plays and nothing has been drawn in: safe to fill.
bool isFree(const Song& song, int drawn) noexcept
{
    const DrawnWave& w = song.waves[static_cast<std::size_t>(drawn)];
    if (w.framesInUse() != 1 || othersPlaying(song, drawn, -1) != 0) {
        return false;
    }
    for (const auto& frame : w.frames) {
        for (std::int8_t v : frame) {
            if (v != 0) {
                return false;
            }
        }
    }
    return true;
}

} // namespace

const std::array<std::string_view, WaveScreen::kToolCount> WaveScreen::kToolNames = {
    "SINE", "TRIANGLE", "SAW", "SQUARE", "PULSE 25", "PULSE 12", "ORGAN", "HOLLOW",
    "FLAT", "NOISE", "INVERT", "MIRROR", "SMOOTH", "DOUBLE", "COPY PREV"};

std::array<std::int8_t, 64> WaveScreen::applyTool(int tool, const Points& p, const Points& previous, std::uint32_t seed) noexcept
{
    Points out{};
    if (tool < engine::kWaveShapeCount) {
        // The built-in shape with harmonics 1-32 (all 64 points can hold), at full scale.
        const float* t = engine::WaveTables::instance().table(tool, 0.01);
        for (int i = 0; i < kWaveLength; ++i) {
            out[static_cast<std::size_t>(i)] = clampPoint(static_cast<int>(std::lround(t[i * (engine::WaveTables::kSize / kWaveLength)] * 127.0f)));
        }
        return out;
    }
    switch (tool) {
    case 8: break; // FLAT
    case 9: {      // NOISE
        std::uint32_t x = seed | 1u;
        for (auto& v : out) {
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            v = clampPoint(static_cast<int>(x % 255u) - 127);
        }
        break;
    }
    case 10: // INVERT
        for (int i = 0; i < kWaveLength; ++i) {
            out[static_cast<std::size_t>(i)] = clampPoint(-p[static_cast<std::size_t>(i)]);
        }
        break;
    case 11: // MIRROR: back to front
        for (int i = 0; i < kWaveLength; ++i) {
            out[static_cast<std::size_t>(i)] = p[static_cast<std::size_t>(kWaveLength - 1 - i)];
        }
        break;
    case 12: // SMOOTH: each point with its neighbours, around the cycle
        for (int i = 0; i < kWaveLength; ++i) {
            const int a = p[static_cast<std::size_t>((i + kWaveLength - 1) % kWaveLength)];
            const int b = p[static_cast<std::size_t>(i)];
            const int c = p[static_cast<std::size_t>((i + 1) % kWaveLength)];
            out[static_cast<std::size_t>(i)] = clampPoint(static_cast<int>(std::lround((a + 2 * b + c) / 4.0)));
        }
        break;
    case 13: // DOUBLE: two cycles in one, an octave up
        for (int i = 0; i < kWaveLength; ++i) {
            out[static_cast<std::size_t>(i)] = p[static_cast<std::size_t>((2 * i) % kWaveLength)];
        }
        break;
    default: out = previous; break; // COPY PREV
    }
    return out;
}

void WaveScreen::open(int instrument, int track) noexcept
{
    const int i = std::clamp(instrument, 0, kInstrumentCount - 1);
    if (i != instrument_) {
        frame_ = 0;
    }
    instrument_ = i;
    track_ = std::clamp(track, 0, kTrackCount - 1);
}

void WaveScreen::move(Direction d, int steps) noexcept
{
    if (field_ == Graph) {
        if (d == Direction::Left) {
            point_ = std::max(0, point_ - steps);
        } else if (d == Direction::Right) {
            point_ = std::min(kWaveLength - 1, point_ + steps);
        } else if (d == Direction::Up) {
            field_ = steps > 1 ? Wave : Tool;
        }
        return;
    }
    switch (d) {
    case Direction::Left:
        field_ = field_ == Frame ? Wave : field_ == Frames ? Frame : field_ == Tween ? Tool : field_;
        break;
    case Direction::Right:
        field_ = field_ == Wave ? Frame : field_ == Frame ? Frames : field_ == Tool ? Tween : field_;
        break;
    case Direction::Up:
        if (field_ == Tool || field_ == Tween) {
            field_ = field_ == Tool ? Wave : Frames;
        }
        break;
    case Direction::Down:
        if (field_ <= Frames) {
            field_ = field_ == Wave ? Tool : Tween;
        } else {
            field_ = Graph;
        }
        break;
    }
}

int WaveScreen::editableWave(ScreenContext& ctx)
{
    const int shape = shapeOf(instrumentOf(ctx, instrument_));
    if (shape < 0) {
        message_ = "NOT A WAVE INSTRUMENT";
        return -1;
    }
    if (const int drawn = drawnOf(shape); drawn >= 0) {
        return drawn;
    }
    // A basic shape: copy it into a free drawn wave, and have the instrument play that.
    for (int w = 0; w < kWaveCount; ++w) {
        if (!isFree(ctx.doc.song(), w)) {
            continue;
        }
        const Points made = applyTool(shape, Points{}, Points{}, 0);
        for (const EditOp& op : setWaveFrame(ctx.doc.song(), w, 0, made)) {
            ctx.doc.edit(op);
        }
        ctx.doc.edit(setInstrumentParam(ctx.doc.song(), instrument_, engine::chipParamOffset(InstrumentType::Wave, 1),
                                        static_cast<std::uint8_t>(engine::kWaveDrawnFirst + w)));
        frame_ = 0;
        return w;
    }
    message_ = "NO FREE DRAWN WAVE: CLEAR ONE";
    return -1;
}

void WaveScreen::apply(ScreenContext& ctx, int wave)
{
    const Points& p = framePoints(ctx, wave, frame_);
    const Points& prev = framePoints(ctx, wave, std::max(0, frame_ - 1));
    noiseSeed_ = noiseSeed_ * 1664525u + 1013904223u;
    const Points made = applyTool(tool_, p, prev, noiseSeed_);
    for (const EditOp& op : setWaveFrame(ctx.doc.song(), wave, frame_, made)) {
        ctx.doc.edit(op);
    }
}

// Frames 1 .. N-2 become steps of a straight blend from frame 0 to the last frame.
void WaveScreen::tween(ScreenContext& ctx, int wave)
{
    const int n = framesInUse(ctx, wave);
    if (n < 3) {
        return;
    }
    const Points first = framePoints(ctx, wave, 0);
    const Points last = framePoints(ctx, wave, n - 1);
    for (int f = 1; f < n - 1; ++f) {
        const double t = static_cast<double>(f) / (n - 1);
        Points made{};
        for (int i = 0; i < kWaveLength; ++i) {
            made[static_cast<std::size_t>(i)] = clampPoint(static_cast<int>(std::lround(
                first[static_cast<std::size_t>(i)] * (1.0 - t) + last[static_cast<std::size_t>(i)] * t)));
        }
        for (const EditOp& op : setWaveFrame(ctx.doc.song(), wave, f, made)) {
            ctx.doc.edit(op);
        }
    }
}

void WaveScreen::handle(const Action& a, ScreenContext& ctx)
{
    message_.clear();
    const int shape = shapeOf(instrumentOf(ctx, instrument_));
    const int drawn = drawnOf(shape);
    const int frames = drawn >= 0 ? framesInUse(ctx, drawn) : 1;
    frame_ = std::min(frame_, frames - 1);
    switch (a.type) {
    case ActionType::Move: move(a.dir, 1); break;
    case ActionType::PageJump: move(a.dir, 8); break;
    case ActionType::PrevItem: frame_ = std::max(0, frame_ - 1); break;
    case ActionType::NextItem: frame_ = std::min(frames - 1, frame_ + 1); break;
    case ActionType::Confirm:
        if (field_ == Tool) {
            if (const int w = editableWave(ctx); w >= 0) {
                apply(ctx, w);
            }
        } else if (field_ == Tween && frames >= 3) {
            tween(ctx, drawn);
        }
        break;
    case ActionType::ValueChange: {
        const int sign = (a.dir == Direction::Right || a.dir == Direction::Up) ? 1 : -1;
        const bool big = a.dir == Direction::Up || a.dir == Direction::Down;
        switch (field_) {
        case Wave:
            // What the instrument plays: a basic shape or a drawn wave, one list.
            if (shape < 0) {
                message_ = "NOT A WAVE INSTRUMENT";
            } else {
                const int next = std::clamp(shape + sign * (big ? 4 : 1), 0, engine::kWaveChoices - 1);
                ctx.doc.edit(setInstrumentParam(ctx.doc.song(), instrument_, engine::chipParamOffset(InstrumentType::Wave, 1),
                                                static_cast<std::uint8_t>(next)));
                frame_ = 0;
            }
            break;
        case Frame: frame_ = std::clamp(frame_ + sign * (big ? 4 : 1), 0, frames - 1); break;
        case Frames:
            if (const int w = editableWave(ctx); w >= 0) {
                ctx.doc.edit(setWaveFrameCount(ctx.doc.song(), w, std::clamp(framesInUse(ctx, w) + sign * (big ? 4 : 1), 1, kWaveFrames)));
            }
            break;
        case Tool: tool_ = std::clamp(tool_ + sign * (big ? 4 : 1), 0, kToolCount - 1); break;
        case Graph:
            if (const int w = editableWave(ctx); w >= 0) {
                const int now = framePoints(ctx, w, frame_)[static_cast<std::size_t>(point_)];
                ctx.doc.edit(setWavePoint(ctx.doc.song(), w, frame_, point_, clampPoint(now + sign * (big ? 16 : 1))));
            }
            break;
        default: break;
        }
        break;
    }
    case ActionType::Cut:
        if (field_ == Graph) {
            if (const int w = editableWave(ctx); w >= 0) {
                ctx.doc.edit(setWavePoint(ctx.doc.song(), w, frame_, point_, 0));
            }
        } else if (field_ == Frames && drawn >= 0) {
            ctx.doc.edit(setWaveFrameCount(ctx.doc.song(), drawn, 1));
        }
        break;
    default: break;
    }
    const int nowDrawn = drawnOf(shapeOf(instrumentOf(ctx, instrument_)));
    frame_ = std::min(frame_, (nowDrawn >= 0 ? framesInUse(ctx, nowDrawn) : 1) - 1);
}

void WaveScreen::play(ScreenContext& ctx)
{
    ctx.transport.previewNote(track_, instrument_, 48); // C-4: the instrument, as shown
}

void WaveScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const Instrument& inst = instrumentOf(ctx, instrument_);
    const int shape = shapeOf(inst);
    const int drawn = drawnOf(shape);
    const int frames = drawn >= 0 ? framesInUse(ctx, drawn) : 1;
    const int frame = std::min(frame_, frames - 1);
    const Points p = drawn >= 0 ? framePoints(ctx, drawn, frame) : shape >= 0 ? applyTool(shape, Points{}, Points{}, 0) : Points{};
    char text[48];

    // Title: the instrument this page belongs to, and how many others play the same drawn wave.
    drawTextAt(fb, 0, 0, "WAVE", Colour::Title);
    drawTextAt(fb, 5, 0, "INS", Colour::Label);
    drawTextAt(fb, 9, 0, hex2(static_cast<std::uint8_t>(instrument_)).view(), Colour::Value);
    drawTextAt(fb, 12, 0, screen_util::fixedText(inst.name), Colour::Name);
    if (drawn >= 0) {
        if (const int others = othersPlaying(ctx.doc.song(), drawn, instrument_); others > 0) {
            std::snprintf(text, sizeof(text), "+%d MORE", others);
            drawTextAt(fb, 31, 0, text, Colour::Label);
        }
    }

    const std::string name = shapeName(shape);
    auto label = [&](int col, int row, std::string_view s, int f) { drawTextAt(fb, col, row, s, f == field_ ? Colour::Text : Colour::Label); };
    label(0, kFieldRow, "WAVE", Wave);
    drawTextAt(fb, kValueCol[Wave], kFieldRow, name, drawn >= 0 ? Colour::Value : Colour::Name);
    label(14, kFieldRow, "FRAME", Frame);
    drawTextAt(fb, kValueCol[Frame], kFieldRow, hexDigit(frame), drawn >= 0 ? Colour::Value : Colour::Empty);
    label(23, kFieldRow, "FRAMES", Frames);
    std::snprintf(text, sizeof(text), "%02d", frames);
    drawTextAt(fb, kValueCol[Frames], kFieldRow, text, frames > 1 ? Colour::Value : Colour::Empty);
    label(0, kToolRow, "TOOL", Tool);
    drawTextAt(fb, kValueCol[Tool], kToolRow, kToolNames[static_cast<std::size_t>(tool_)], Colour::Name);
    drawTextAt(fb, kValueCol[Tween], kToolRow, "TWEEN", field_ == Tween ? Colour::Text : frames >= 3 ? Colour::Label : Colour::Empty);

    // The graph: zero line, then a bar from zero to each point.
    const int top = cellY(kGraphTopRow) + 1;
    const int h = kGraphRows * kCellH - 2;
    const int mid = top + h / 2;
    fb.rectOutline({kGraphX - 1, top - 1, kGraphW + 2, h + 2}, Colour::Grid);
    fb.hline(kGraphX, mid, kGraphW, Colour::Grid);
    for (int i = 0; i < kWaveLength; ++i) {
        const int v = p[static_cast<std::size_t>(i)];
        const int y = mid - v * (h / 2) / 128;
        const int x = kGraphX + i * kPointW;
        const bool cursor = field_ == Graph && i == point_;
        if (cursor) {
            fb.fillRect({x, top, kPointW, h}, Colour::Selection);
        }
        const int a = std::min(mid, y);
        const int b = std::max(mid, y);
        fb.fillRect({x, a, kPointW - 1, b - a + 1}, cursor ? Colour::Cursor : Colour::Scope);
        fb.hline(x, y, kPointW - 1, cursor ? Colour::Cursor : Colour::Text);
    }

    // Frame strip: every frame, the one being edited lit, unused ones dim.
    for (int f = 0; f < kWaveFrames; ++f) {
        drawTextAt(fb, 3 + 2 * f, kFrameStripRow, hexDigit(f),
                   f == frame ? Colour::Title : f < frames ? Colour::Text : Colour::Empty);
    }

    if (field_ != Graph) {
        char cursor[12] = {};
        std::string_view s;
        switch (field_) {
        case Wave: s = name; break;
        case Frame: s = hexDigit(frame); break;
        case Frames:
            std::snprintf(cursor, sizeof(cursor), "%02d", frames);
            s = cursor;
            break;
        case Tool: s = kToolNames[static_cast<std::size_t>(tool_)]; break;
        default: s = "TWEEN"; break;
        }
        drawCursor(fb, kValueCol[field_], kValueRow[field_], s);
    }

    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    if (!message_.empty()) {
        drawTextAt(fb, 0, kDecodeRow, message_, Colour::Warn);
        return;
    }
    switch (field_) {
    case Wave:
        if (shape < 0) {
            std::snprintf(text, sizeof(text), "NOT A WAVE INSTRUMENT");
        } else if (drawn < 0) {
            std::snprintf(text, sizeof(text), "BASIC: AN EDIT MAKES A DRAWN COPY");
        } else if (const int others = othersPlaying(ctx.doc.song(), drawn, instrument_); others > 0) {
            std::snprintf(text, sizeof(text), "EDITS ALSO CHANGE %d MORE INS", others);
        } else {
            std::snprintf(text, sizeof(text), "A+L/R: WHAT THIS INSTRUMENT PLAYS");
        }
        break;
    case Frame: std::snprintf(text, sizeof(text), "FRAME %X OF %d  L/R: OTHER FRAMES", static_cast<unsigned>(frame), frames); break;
    case Frames: std::snprintf(text, sizeof(text), frames > 1 ? "MORPH GOES FRAME 0 TO %X" : "ONE FRAME: NO MORPH", static_cast<unsigned>(frames - 1)); break;
    case Tool: std::snprintf(text, sizeof(text), "A: %.*s ON FRAME %X", static_cast<int>(kToolNames[static_cast<std::size_t>(tool_)].size()), kToolNames[static_cast<std::size_t>(tool_)].data(), static_cast<unsigned>(frame)); break;
    case Tween: std::snprintf(text, sizeof(text), frames >= 3 ? "A: BLEND FRAMES 1-%X FROM 0 TO %X" : "TWEEN NEEDS 3 FRAMES OR MORE", static_cast<unsigned>(frames - 2), static_cast<unsigned>(frames - 1)); break;
    default: {
        const int v = p[static_cast<std::size_t>(point_)];
        std::snprintf(text, sizeof(text), "POINT %02X  %02X  %+.2f", static_cast<unsigned>(point_), static_cast<unsigned>(static_cast<std::uint8_t>(v)), v / 127.0);
        break;
    }
    }
    drawTextAt(fb, 0, kDecodeRow, text, Colour::Text);
}

} // namespace tracker::ui
