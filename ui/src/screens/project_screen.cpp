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
constexpr int kFieldRow[ProjectScreen::FieldCount] = {2, 3, 5, 7, 9, 10, 11, 13, 14, 18};
constexpr const char* kActionName[ProjectScreen::FieldCount] = {"", "", "", "", "SAVE", "LOAD", "NEW", "WAV FILES", "DEMO", "RECOVER"};

bool recoverable(const ProjectStore* store) { return store != nullptr && store->recovery().available; }

bool isAction(int f) noexcept { return f >= ProjectScreen::Save; }

} // namespace

bool ProjectScreen::needsConfirm(int action, const ProjectStore& store) const
{
    if (action == Save) {
        return store.exists(slot_) && store.currentSlot() != slot_;
    }
    return store.modified(); // Load, New, Demo, Recover
}

void ProjectScreen::run(int action, ScreenContext& ctx)
{
    ProjectStore& store = *ctx.store;
    if (action == Demo && store.demoCount() <= 0) { // nothing to open: no question, and the song plays on
        pending_ = -1;
        message_ = "NO DEMO SONGS FOUND";
        messageOk_ = false;
        return;
    }
    if (action == Export) {
        pending_ = -1;
        if (store.exportStatus().running) {
            store.cancelExport();
            message_.clear();
            return;
        }
        const StoreResult r = store.startExport();
        message_ = r.ok ? std::string() : r.message; // while it runs, the status line says how far it is
        messageOk_ = r.ok;
        return;
    }
    if (pending_ != action && needsConfirm(action, store)) {
        pending_ = action;
        message_.clear();
        return;
    }
    pending_ = -1;
    if (action != Save) {
        ctx.transport.stop(); // the song under the player is about to change
    }
    const StoreResult r = action == Save     ? store.save(slot_)
                          : action == Load     ? store.load(slot_)
                          : action == Recover  ? store.recover()
                          : action == Demo     ? store.loadDemo(demo_)
                                               : store.newProject();
    message_ = r.message;
    messageOk_ = r.ok;
}

void ProjectScreen::handle(const Action& a, ScreenContext& ctx)
{
    if (names_.isOpen()) {
        if (names_.handle(a) == NameEditor::Result::Done) {
            ctx.doc.edit(setProjectName(ctx.doc.song(), names_.text()));
        }
        return;
    }
    const bool confirming = (a.type == ActionType::Confirm && isAction(field_) && pending_ == field_) ||
                            (a.type == ActionType::Cut && field_ == Recover && pending_ == kDiscard);
    if (!confirming) {
        pending_ = -1; // anything else cancels the question
    }
    if (field_ == Recover && !recoverable(ctx.store)) {
        field_ = Export; // recovered or discarded meanwhile
    }

    const ProjectSettings& p = ctx.doc.song().project;
    switch (a.type) {
    case ActionType::Move:
    case ActionType::PageJump:
        if (a.dir == Direction::Up) {
            field_ = std::max(0, field_ - 1);
        } else if (a.dir == Direction::Down) {
            field_ = std::min<int>(recoverable(ctx.store) ? Recover : Demo, field_ + 1);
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
        } else if (field_ == Demo && ctx.store != nullptr && ctx.store->demoCount() > 0) {
            demo_ = std::clamp(demo_ + sign, 0, ctx.store->demoCount() - 1); // M5.3
            message_.clear();
        }
        break;
    }
    case ActionType::Cut: // reset to the default
        if (field_ == Recover) {
            if (pending_ == kDiscard) {
                pending_ = -1;
                const StoreResult r = ctx.store->discardRecovery();
                message_ = r.message;
                messageOk_ = r.ok;
                if (!recoverable(ctx.store)) {
                    field_ = Export;
                }
            } else {
                pending_ = kDiscard;
                message_.clear();
            }
        } else if (field_ == Tempo) {
            ctx.doc.edit(setTempo(ctx.doc.song(), kDefaultTempo));
        } else if (field_ == Transpose) {
            ctx.doc.edit(setProjectTranspose(ctx.doc.song(), 0));
        } else if (field_ == Name) {
            ctx.doc.edit(setProjectName(ctx.doc.song(), {}));
        }
        break;
    case ActionType::Confirm:
        if (field_ == Name) {
            names_.open(screen_util::fixedText(p.name), static_cast<int>(kProjectNameLength));
            message_.clear();
        } else if (isAction(field_) && ctx.store != nullptr) {
            run(field_, ctx);
        }
        break;
    default: break;
    }
    if (field_ == Recover && !recoverable(ctx.store)) {
        field_ = Export; // RECOVER opened or threw the work away: its line is gone
    }
}

void ProjectScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const ProjectSettings& p = ctx.doc.song().project;
    const ProjectStore* store = ctx.store;
    // RECOVER is shown only while there is something to recover.
    const int field = field_ == Recover && !recoverable(store) ? static_cast<int>(Export) : field_;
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
        drawTextAt(fb, 0, kFieldRow[f], text, field == f ? Colour::Text : Colour::Label);
    };
    label(Tempo, "TEMPO");
    drawTextAt(fb, kValueCol, kFieldRow[Tempo], tempo, Colour::Value);
    drawTextAt(fb, kValueCol + 4, kFieldRow[Tempo], "BPM", Colour::Label);
    label(Transpose, "TRANSPOSE");
    drawTextAt(fb, kValueCol, kFieldRow[Transpose], transpose, p.transpose == 0 ? Colour::Empty : Colour::Value);

    label(Name, "NAME");
    const std::string_view name = screen_util::fixedText(p.name);
    const std::string_view nameText = name.empty() ? std::string_view("--") : name;
    drawTextAt(fb, kValueCol, kFieldRow[Name], nameText, name.empty() ? Colour::Empty : Colour::Value);

    label(Slot, "SLOT");
    drawTextAt(fb, kValueCol, kFieldRow[Slot], slot, Colour::Value);
    if (store != nullptr) {
        const char* state = store->currentSlot() == slot_ ? "OPEN" : store->exists(slot_) ? "SAVED" : "EMPTY";
        drawTextAt(fb, kValueCol + 4, kFieldRow[Slot], state, store->exists(slot_) ? Colour::Name : Colour::Empty);
        const std::string saved = store->exists(slot_) ? store->savedName(slot_) : std::string();
        drawTextAt(fb, kValueCol + 10, kFieldRow[Slot], std::string_view(saved).substr(0, kProjectNameLength), Colour::Value);
    } else {
        drawTextAt(fb, kValueCol + 4, kFieldRow[Slot], "NO STORAGE", Colour::Warn);
    }
    for (int f = Save; f < Export; ++f) {
        drawTextAt(fb, kValueCol, kFieldRow[f], kActionName[f], store != nullptr ? Colour::Name : Colour::Empty);
    }
    // Demo songs (M5.3): the one A opens.
    const int demos = store != nullptr ? store->demoCount() : 0;
    const std::string demoName = demos > 0 ? store->demoName(std::min(demo_, demos - 1)) : std::string("--");
    label(Demo, "DEMO");
    drawTextAt(fb, kValueCol, kFieldRow[Demo], demoName, demos > 0 ? Colour::Name : Colour::Empty);
    label(Save, "FILE");
    label(Export, "EXPORT");
    const ExportStatus exporting = store != nullptr ? store->exportStatus() : ExportStatus{};
    char exportText[24];
    if (exporting.running) {
        const int s = static_cast<int>(exporting.seconds);
        std::snprintf(exportText, sizeof(exportText), "EXPORTING %d:%02d", s / 60, s % 60);
    } else {
        std::snprintf(exportText, sizeof(exportText), "%s", kActionName[Export]);
    }
    drawTextAt(fb, kValueCol, kFieldRow[Export], exportText,
               store == nullptr ? Colour::Empty : exporting.running ? Colour::Play : Colour::Name);

    // Unsaved work from an earlier run (M4.5).
    const Recovery recovery = store != nullptr ? store->recovery() : Recovery{};
    if (recovery.available) {
        drawTextAt(fb, 0, 17, "UNSAVED WORK FROM", Colour::Warn);
        drawTextAt(fb, 18, 17, recovery.when, Colour::Value);
        label(Recover, "LAST RUN");
        drawTextAt(fb, kValueCol, kFieldRow[Recover], kActionName[Recover], Colour::Name);
        if (recovery.slot >= 0) {
            char from[16];
            std::snprintf(from, sizeof(from), "SLOT %02d", recovery.slot);
            drawTextAt(fb, kValueCol + 8, kFieldRow[Recover], from, Colour::Label);
        } else {
            drawTextAt(fb, kValueCol + 8, kFieldRow[Recover], "NEVER SAVED", Colour::Label);
        }
    }

    if (names_.isOpen()) {
        // The grid covers the fields below NAME; the cursor is in the grid.
        names_.draw(fb, kValueCol, kFieldRow[Name], static_cast<int>(kProjectNameLength) + 1, kValueCol - 1, kFieldRow[Slot]);
    } else if (field == Tempo) {
        drawCursor(fb, kValueCol, kFieldRow[field], tempo);
    } else if (field == Transpose) {
        drawCursor(fb, kValueCol, kFieldRow[field], transpose);
    } else if (field == Name) {
        drawCursor(fb, kValueCol, kFieldRow[field], nameText);
    } else if (field == Slot) {
        drawCursor(fb, kValueCol, kFieldRow[field], slot);
    } else if (field == Export) {
        drawCursor(fb, kValueCol, kFieldRow[field], exportText);
    } else if (field == Demo) {
        drawCursor(fb, kValueCol, kFieldRow[field], demoName);
    } else {
        drawCursor(fb, kValueCol, kFieldRow[field], kActionName[field]);
    }

    // MIDI clock (M4.2): chosen at start-up for now (--midi-out, --midi-in); Settings arrive in M4.6.
    drawTextAt(fb, 0, 15, "SYNC", Colour::Label);
    const SyncView& sync = ctx.telemetry.sync;
    char syncText[40];
    if (sync.clockIn) {
        if (sync.externalBpm > 0.0f) {
            std::snprintf(syncText, sizeof(syncText), "CLOCK IN  %.1f BPM", static_cast<double>(sync.externalBpm));
        } else {
            std::snprintf(syncText, sizeof(syncText), "CLOCK IN  WAITING");
        }
    } else {
        std::snprintf(syncText, sizeof(syncText), "%s", sync.clockOut ? "CLOCK OUT" : "INTERNAL");
    }
    drawTextAt(fb, kValueCol, 15, syncText, sync.clockIn || sync.clockOut ? Colour::Name : Colour::Empty);
    if (sync.clockIn && sync.clockOut) {
        drawTextAt(fb, kValueCol, 16, "+ CLOCK OUT", Colour::Name);
    }

    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    char text[48];
    if (names_.isOpen()) {
        drawTextAt(fb, 0, kDecodeRow, names_.help(), Colour::Text);
    } else if (pending_ == Save) {
        std::snprintf(text, sizeof(text), "A AGAIN: SAVE OVER SLOT %02d", slot_);
        drawTextAt(fb, 0, kDecodeRow, text, Colour::Warn);
    } else if (pending_ == Load || pending_ == New || pending_ == Demo) {
        drawTextAt(fb, 0, kDecodeRow,
                   pending_ == Load ? "A AGAIN: LOAD, LOSING CHANGES" : pending_ == New ? "A AGAIN: NEW, LOSING CHANGES" : "A AGAIN: DEMO, LOSING CHANGES",
                   Colour::Warn);
    } else if (pending_ == Recover) {
        drawTextAt(fb, 0, kDecodeRow, "A AGAIN: RECOVER, LOSING CHANGES", Colour::Warn);
    } else if (pending_ == kDiscard) {
        drawTextAt(fb, 0, kDecodeRow, "B+A AGAIN: THROW THE WORK AWAY", Colour::Warn);
    } else if (!message_.empty()) {
        drawTextAt(fb, 0, kDecodeRow, message_, messageOk_ ? Colour::Text : Colour::Warn);
    } else if (field == Export && exporting.running) {
        drawTextAt(fb, 0, kDecodeRow, "A: STOP THE EXPORT", Colour::Text);
    } else if (field == Export && !exporting.message.empty()) {
        drawTextAt(fb, 0, kDecodeRow, std::string_view(exporting.message).substr(0, static_cast<std::size_t>(kCols)), exporting.ok ? Colour::Text : Colour::Warn);
    } else if (field == Export) {
        const std::string folder = store != nullptr ? store->exportFolder() : std::string();
        std::snprintf(text, sizeof(text), "A: SONG ONCE TO %s", folder.empty() ? "FILES" : folder.c_str());
        drawTextAt(fb, 0, kDecodeRow, std::string_view(text).substr(0, static_cast<std::size_t>(kCols)), Colour::Text);
    } else if (field == Tempo) {
        // One step = 6 ticks of 60 / (BPM x 24) s = 15000 / BPM ms (groove 00 at its default).
        std::snprintf(text, sizeof(text), "1 STEP = %u MS AT 6 TICKS", static_cast<unsigned>(15000 / std::max<unsigned>(1, p.tempo)));
        drawTextAt(fb, 0, kDecodeRow, text, Colour::Text);
    } else if (field == Transpose) {
        std::snprintf(text, sizeof(text), "%+d SEMITONES ON EVERY TRACK", static_cast<int>(p.transpose));
        drawTextAt(fb, 0, kDecodeRow, text, Colour::Text);
    } else if (field == Name) {
        drawTextAt(fb, 0, kDecodeRow, "A: TYPE A NAME  B+A: CLEAR IT", Colour::Text);
    } else if (field == Slot) {
        drawTextAt(fb, 0, kDecodeRow, "SLOT FOR SAVE AND LOAD", Colour::Text);
    } else if (field == Save) {
        std::snprintf(text, sizeof(text), "A: SAVE TO SLOT %02d", slot_);
        drawTextAt(fb, 0, kDecodeRow, text, Colour::Text);
    } else if (field == Load) {
        std::snprintf(text, sizeof(text), "A: LOAD SLOT %02d", slot_);
        drawTextAt(fb, 0, kDecodeRow, text, Colour::Text);
    } else if (field == Recover) {
        drawTextAt(fb, 0, kDecodeRow, "A: OPEN IT  B+A: THROW IT AWAY", Colour::Text);
    } else if (field == Demo) {
        drawTextAt(fb, 0, kDecodeRow, demos > 0 ? "A: OPEN THIS DEMO  A+L/R: ANOTHER" : "NO DEMO SONGS FOUND", demos > 0 ? Colour::Text : Colour::Empty);
    } else {
        drawTextAt(fb, 0, kDecodeRow, "A: NEW PROJECT WITH THE STARTER KIT", Colour::Text);
    }
}

} // namespace tracker::ui
