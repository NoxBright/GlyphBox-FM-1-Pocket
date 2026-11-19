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
constexpr int kFieldRow[ProjectScreen::FieldCount] = {2, 3, 7, 9, 10, 11};
constexpr const char* kActionName[ProjectScreen::FieldCount] = {"", "", "", "SAVE", "LOAD", "NEW"};

bool isAction(int f) noexcept { return f >= ProjectScreen::Save; }

} // namespace

bool ProjectScreen::needsConfirm(int action, const ProjectStore& store) const
{
    if (action == Save) {
        return store.exists(slot_) && store.currentSlot() != slot_;
    }
    return store.modified(); // Load, New
}

void ProjectScreen::run(int action, ScreenContext& ctx)
{
    ProjectStore& store = *ctx.store;
    if (pending_ != action && needsConfirm(action, store)) {
        pending_ = action;
        message_.clear();
        return;
    }
    pending_ = -1;
    if (action != Save) {
        ctx.transport.stop(); // the song under the player is about to change
    }
    const StoreResult r = action == Save ? store.save(slot_) : action == Load ? store.load(slot_) : store.newProject();
    message_ = r.message;
    messageOk_ = r.ok;
}

void ProjectScreen::handle(const Action& a, ScreenContext& ctx)
{
    const bool confirming = a.type == ActionType::Confirm && isAction(field_) && pending_ == field_;
    if (!confirming) {
        pending_ = -1; // anything else cancels the question
    }

    const ProjectSettings& p = ctx.doc.song().project;
    switch (a.type) {
    case ActionType::Move:
    case ActionType::PageJump:
        if (a.dir == Direction::Up) {
            field_ = std::max(0, field_ - 1);
        } else if (a.dir == Direction::Down) {
            field_ = std::min(FieldCount - 1, field_ + 1);
        }
        message_.clear();
        break;
    case ActionType::ValueChange: {
        const bool big = a.dir == Direction::Up || a.dir == Direction::Down;
        const int sign = (a.dir == Direction::Right || a.dir == Direction::Up) ? 1 : -1;
        if (field_ == Tempo) {
            const int bpm = std::clamp(p.tempo + sign * (big ? 10 : 1), static_cast<int>(kMinTempo), static_cast<int>(kMaxTempo));
            ctx.doc.edit(setTempo(ctx.doc.song(), static_cast<std::uint16_t>(bpm)));
        } else if (field_ == Transpose) {
            const int t = std::clamp(p.transpose + sign * (big ? 12 : 1), -128, 127);
            ctx.doc.edit(setProjectTranspose(ctx.doc.song(), static_cast<std::int8_t>(t)));
        } else if (field_ == Slot) {
            slot_ = std::clamp(slot_ + sign * (big ? 10 : 1), 0, ProjectStore::kSlotCount - 1);
            message_.clear();
        }
        break;
    }
    case ActionType::Cut: // reset to the default
        if (field_ == Tempo) {
            ctx.doc.edit(setTempo(ctx.doc.song(), kDefaultTempo));
        } else if (field_ == Transpose) {
            ctx.doc.edit(setProjectTranspose(ctx.doc.song(), 0));
        }
        break;
    case ActionType::Confirm:
        if (isAction(field_) && ctx.store != nullptr) {
            run(field_, ctx);
        }
        break;
    default: break;
    }
}

void ProjectScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const ProjectSettings& p = ctx.doc.song().project;
    const ProjectStore* store = ctx.store;
    drawTextAt(fb, 0, 0, "PROJECT", Colour::Title);
    if (store != nullptr && store->modified()) {
        drawTextAt(fb, kCols - 7, 0, "UNSAVED", Colour::Accent);
    }

    char tempo[8];
    std::snprintf(tempo, sizeof(tempo), "%u", static_cast<unsigned>(p.tempo));
    char transpose[8];
    std::snprintf(transpose, sizeof(transpose), "%+d", static_cast<int>(p.transpose));
    char slot[4];
    std::snprintf(slot, sizeof(slot), "%02d", slot_);

    auto label = [&](int f, const char* text) {
        drawTextAt(fb, 0, kFieldRow[f], text, field_ == f ? Colour::Text : Colour::Label);
    };
    label(Tempo, "TEMPO");
    drawTextAt(fb, kValueCol, kFieldRow[Tempo], tempo, Colour::Value);
    drawTextAt(fb, kValueCol + 4, kFieldRow[Tempo], "BPM", Colour::Label);
    label(Transpose, "TRANSPOSE");
    drawTextAt(fb, kValueCol, kFieldRow[Transpose], transpose, p.transpose == 0 ? Colour::Empty : Colour::Value);

    drawTextAt(fb, 0, 5, "NAME", Colour::Label);
    const std::string_view name = screen_util::fixedText(p.name);
    drawTextAt(fb, kValueCol, 5, name.empty() ? std::string_view("--") : name, name.empty() ? Colour::Empty : Colour::Value);

    label(Slot, "SLOT");
    drawTextAt(fb, kValueCol, kFieldRow[Slot], slot, Colour::Value);
    if (store != nullptr) {
        const char* state = store->currentSlot() == slot_ ? "OPEN" : store->exists(slot_) ? "SAVED" : "EMPTY";
        drawTextAt(fb, kValueCol + 4, kFieldRow[Slot], state, store->exists(slot_) ? Colour::Name : Colour::Empty);
    } else {
        drawTextAt(fb, kValueCol + 4, kFieldRow[Slot], "NO STORAGE", Colour::Warn);
    }
    for (int f = Save; f < FieldCount; ++f) {
        drawTextAt(fb, kValueCol, kFieldRow[f], kActionName[f], store != nullptr ? Colour::Name : Colour::Empty);
    }
    label(Save, "FILE");

    if (field_ == Tempo) {
        drawCursor(fb, kValueCol, kFieldRow[field_], tempo);
    } else if (field_ == Transpose) {
        drawCursor(fb, kValueCol, kFieldRow[field_], transpose);
    } else if (field_ == Slot) {
        drawCursor(fb, kValueCol, kFieldRow[field_], slot);
    } else {
        drawCursor(fb, kValueCol, kFieldRow[field_], kActionName[field_]);
    }

    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    char text[48];
    if (pending_ == Save) {
        std::snprintf(text, sizeof(text), "A AGAIN: SAVE OVER SLOT %02d", slot_);
        drawTextAt(fb, 0, kDecodeRow, text, Colour::Warn);
    } else if (pending_ == Load || pending_ == New) {
        drawTextAt(fb, 0, kDecodeRow, pending_ == Load ? "A AGAIN: LOAD, LOSING CHANGES" : "A AGAIN: NEW, LOSING CHANGES",
                   Colour::Warn);
    } else if (!message_.empty()) {
        drawTextAt(fb, 0, kDecodeRow, message_, messageOk_ ? Colour::Text : Colour::Warn);
    } else if (field_ == Tempo) {
        // One step = 6 ticks of 60 / (BPM x 24) s = 15000 / BPM ms (groove 00 at its default).
        std::snprintf(text, sizeof(text), "1 STEP = %u MS AT 6 TICKS", static_cast<unsigned>(15000 / std::max<unsigned>(1, p.tempo)));
        drawTextAt(fb, 0, kDecodeRow, text, Colour::Text);
    } else if (field_ == Transpose) {
        std::snprintf(text, sizeof(text), "%+d SEMITONES ON EVERY TRACK", static_cast<int>(p.transpose));
        drawTextAt(fb, 0, kDecodeRow, text, Colour::Text);
    } else if (field_ == Slot) {
        drawTextAt(fb, 0, kDecodeRow, "SLOT FOR SAVE AND LOAD", Colour::Text);
    } else if (field_ == Save) {
        std::snprintf(text, sizeof(text), "A: SAVE TO SLOT %02d", slot_);
        drawTextAt(fb, 0, kDecodeRow, text, Colour::Text);
    } else if (field_ == Load) {
        std::snprintf(text, sizeof(text), "A: LOAD SLOT %02d", slot_);
        drawTextAt(fb, 0, kDecodeRow, text, Colour::Text);
    } else {
        drawTextAt(fb, 0, kDecodeRow, "A: NEW PROJECT WITH THE STARTER KIT", Colour::Text);
    }
}

} // namespace tracker::ui
