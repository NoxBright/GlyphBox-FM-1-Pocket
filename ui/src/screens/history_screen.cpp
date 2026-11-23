#include "tracker/ui/screens/history_screen.hpp"

#include "tracker/ui/layout.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <cstdio>

namespace tracker::ui {

namespace {

using namespace layout;

constexpr int kDecodeRow = kRows - 1;
constexpr int kFirstRow = 2;
constexpr int kLastRow = kDecodeRow - 2;
constexpr int kMaxRedoShown = 5;

std::string stepLine(const engine::Document::StepInfo& s)
{
    char text[40];
    const std::string what = editTargetText(s.target);
    std::snprintf(text, sizeof(text), "%-7s %zu CHANGE%s", what.empty() ? "?" : what.c_str(), s.ops, s.ops == 1 ? "" : "S");
    return text;
}

} // namespace

std::string editTargetText(const engine::model::EditTarget& t)
{
    using P = engine::model::Pool;
    const char* name = nullptr;
    int index = t.index;
    bool oneDigit = false;
    switch (t.pool) {
    case P::Project: name = "PROJ"; index = -1; break;
    case P::Rows: name = "ROW"; break;
    case P::Chains: name = "CHN"; break;
    case P::Phrases: name = "PHR"; break;
    case P::Instruments: name = "INS"; break;
    case P::Tables: name = "TBL"; break;
    case P::Grooves: name = "GRV"; break;
    case P::Racks: name = "RACK"; index = t.index + 1; oneDigit = true; break; // tracks 1-8
    case P::Samples: name = "SMP"; break;
    case P::Mixer: name = "MIXER"; index = -1; break;
    case P::Waves: name = "WAVE"; oneDigit = true; break;
    default: return {};
    }
    char text[12];
    if (index < 0) {
        std::snprintf(text, sizeof(text), "%s", name);
    } else if (oneDigit) {
        std::snprintf(text, sizeof(text), "%s %X", name, static_cast<unsigned>(index));
    } else {
        std::snprintf(text, sizeof(text), "%s %02X", name, static_cast<unsigned>(index));
    }
    return text;
}

void HistoryScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const engine::Document& doc = ctx.doc;
    drawTextAt(fb, 0, 0, "HISTORY", Colour::Title);
    char text[40];
    std::snprintf(text, sizeof(text), "%zu UNDO, %zu REDO", doc.undoSteps(), doc.redoSteps());
    drawTextAt(fb, 9, 0, text, Colour::Label);

    // Redo steps: the next one just above the NOW line, older ones higher up.
    const int redoShown = static_cast<int>(std::min<std::size_t>(doc.redoSteps(), kMaxRedoShown));
    int row = kFirstRow;
    if (doc.redoSteps() > static_cast<std::size_t>(redoShown)) {
        std::snprintf(text, sizeof(text), "+%zu MORE TO REDO", doc.redoSteps() - static_cast<std::size_t>(redoShown));
        drawTextAt(fb, 2, row++, text, Colour::Empty);
    }
    for (int i = redoShown - 1; i >= 0; --i) {
        drawTextAt(fb, 0, row, "R", Colour::Empty);
        drawTextAt(fb, 2, row++, stepLine(doc.redoStep(static_cast<std::size_t>(i))), Colour::Label);
    }
    drawTextAt(fb, 0, row, "-- NOW --", Colour::Play);
    ++row;

    // Undo steps, the next one first.
    std::size_t i = 0;
    for (; i < doc.undoSteps() && row <= kLastRow; ++i, ++row) {
        drawTextAt(fb, 0, row, i == 0 ? "U" : " ", Colour::Text);
        drawTextAt(fb, 2, row, stepLine(doc.undoStep(i)), i == 0 ? Colour::Value : Colour::Text);
    }
    if (i < doc.undoSteps()) {
        std::snprintf(text, sizeof(text), "+%zu OLDER", doc.undoSteps() - i);
        drawTextAt(fb, 2, kLastRow + 1, text, Colour::Empty);
    } else if (doc.undoSteps() == 0) {
        drawTextAt(fb, 2, row, "NOTHING TO UNDO", Colour::Empty);
    }

    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    drawTextAt(fb, 0, kDecodeRow, "B+L UNDOES THE U LINE, B+R REDOES", Colour::Label);
}

} // namespace tracker::ui
