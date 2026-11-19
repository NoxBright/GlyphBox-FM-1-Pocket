#include "tracker/ui/screens/project_screen.hpp"

#include "tracker/engine/model/edit.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/screens/screen_util.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <cstdio>

namespace tracker::ui {

namespace {

using namespace layout;
using namespace engine::model;

constexpr int kDecodeRow = kRows - 1;
constexpr int kValueCol = 11;
constexpr int kFieldRow[ProjectScreen::FieldCount] = {2, 3};

} // namespace

void ProjectScreen::handle(const Action& a, ScreenContext& ctx)
{
    const ProjectSettings& p = ctx.doc.song().project;
    switch (a.type) {
    case ActionType::Move:
    case ActionType::PageJump:
        if (a.dir == Direction::Up) {
            field_ = std::max(0, field_ - 1);
        } else if (a.dir == Direction::Down) {
            field_ = std::min(FieldCount - 1, field_ + 1);
        }
        break;
    case ActionType::ValueChange: {
        const bool big = a.dir == Direction::Up || a.dir == Direction::Down;
        const int sign = (a.dir == Direction::Right || a.dir == Direction::Up) ? 1 : -1;
        if (field_ == Tempo) {
            const int bpm = std::clamp(p.tempo + sign * (big ? 10 : 1), static_cast<int>(kMinTempo), static_cast<int>(kMaxTempo));
            ctx.doc.edit(setTempo(ctx.doc.song(), static_cast<std::uint16_t>(bpm)));
        } else {
            const int t = std::clamp(p.transpose + sign * (big ? 12 : 1), -128, 127);
            ctx.doc.edit(setProjectTranspose(ctx.doc.song(), static_cast<std::int8_t>(t)));
        }
        break;
    }
    case ActionType::Cut: // reset to the default
        if (field_ == Tempo) {
            ctx.doc.edit(setTempo(ctx.doc.song(), kDefaultTempo));
        } else {
            ctx.doc.edit(setProjectTranspose(ctx.doc.song(), 0));
        }
        break;
    default: break;
    }
}

void ProjectScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const ProjectSettings& p = ctx.doc.song().project;
    drawTextAt(fb, 0, 0, "PROJECT", Colour::Title);

    char tempo[8];
    std::snprintf(tempo, sizeof(tempo), "%u", static_cast<unsigned>(p.tempo));
    char transpose[8];
    std::snprintf(transpose, sizeof(transpose), "%+d", static_cast<int>(p.transpose));

    drawTextAt(fb, 0, kFieldRow[Tempo], "TEMPO", field_ == Tempo ? Colour::Text : Colour::Label);
    drawTextAt(fb, kValueCol, kFieldRow[Tempo], tempo, Colour::Value);
    drawTextAt(fb, kValueCol + 4, kFieldRow[Tempo], "BPM", Colour::Label);
    drawTextAt(fb, 0, kFieldRow[Transpose], "TRANSPOSE", field_ == Transpose ? Colour::Text : Colour::Label);
    drawTextAt(fb, kValueCol, kFieldRow[Transpose], transpose, p.transpose == 0 ? Colour::Empty : Colour::Value);

    drawTextAt(fb, 0, 5, "NAME", Colour::Label);
    const std::string_view name = screen_util::fixedText(p.name);
    drawTextAt(fb, kValueCol, 5, name.empty() ? std::string_view("--") : name, name.empty() ? Colour::Empty : Colour::Value);
    drawTextAt(fb, 0, 7, "SAVE  LOAD  NEW", Colour::Empty);
    drawTextAt(fb, 16, 7, "ARRIVE IN M1.7", Colour::Empty);

    drawCursor(fb, kValueCol, kFieldRow[field_], field_ == Tempo ? std::string_view(tempo) : std::string_view(transpose));

    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    char text[40];
    if (field_ == Tempo) {
        // One step = 6 ticks of 60 / (BPM x 24) s = 15000 / BPM ms (groove 00 at its default).
        std::snprintf(text, sizeof(text), "1 STEP = %u MS AT 6 TICKS", static_cast<unsigned>(15000 / std::max<unsigned>(1, p.tempo)));
        drawTextAt(fb, 0, kDecodeRow, text, Colour::Text);
    } else {
        std::snprintf(text, sizeof(text), "%+d SEMITONES ON EVERY TRACK", static_cast<int>(p.transpose));
        drawTextAt(fb, 0, kDecodeRow, text, Colour::Text);
    }
}

} // namespace tracker::ui
