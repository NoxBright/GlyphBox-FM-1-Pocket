#pragma once

// The UI thread's side of model mirroring (DESIGN.md §5.3).
//
// A Document owns the authoritative Song. Every change goes through edit():
// the op is applied here immediately (so the UI sees it at once) and queued
// for the engine, which applies the identical op to its mirror at the start
// of its next audio block. If the engine's queue is full, ops wait in an
// overflow buffer and are sent, in order, by the next flush(): nothing is ever
// dropped, so the mirror cannot drift.
//
// Undo (M2.5, decision 0023): every accepted op is recorded. Ops made between
// beginGroup() and endGroup() form one undo step (the shell groups each user
// action); an op outside a group is a step of its own. undo() applies the
// inverse ops of the last step, newest first, through the same path as any
// edit, so the engine's mirror follows; redo() applies them again. A new step
// clears the redo history. The history keeps at most kMaxHistoryOps ops,
// dropping the oldest steps.
//
// UI thread only. Not real-time code: it may allocate.

#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/song.hpp"

#include <cstddef>
#include <deque>
#include <memory>
#include <span>
#include <vector>

namespace tracker::engine {

class Engine;

class Document {
public:
    static constexpr std::size_t kMaxHistoryOps = 200000; // about 4.8 MB

    // `engine` may be null (headless tools and tests): edits then stay local.
    explicit Document(Engine* engine = nullptr);

    const model::Song& song() const noexcept { return *song_; }

    // Applies `op` to the song and queues it for the engine. Returns false,
    // changing nothing, for an invalid op or one whose `before` bytes do not
    // match the song (it was built against an older state).
    bool edit(const model::EditOp& op);

    // Applies several ops in order; stops at the first rejected one.
    bool edit(std::span<const model::EditOp> ops);

    // Makes the song equal to `target` (loading a project, starting a new one).
    // Every differing 8-byte block becomes an edit op, so the engine's mirror
    // follows exactly as it does for any other edit. Returns the number of ops.
    // Clears the undo history: a loaded song is a fresh start.
    std::size_t replaceSong(const model::Song& target);

    // Undo grouping. Groups nest; the outermost endGroup() closes the step.
    // With `merge`, the step joins the previous one (a held A + D-pad run).
    void beginGroup(bool merge = false);
    void endGroup();

    // Returns false if there is nothing to undo / redo.
    bool undo();
    bool redo();
    bool canUndo() const noexcept { return !undo_.empty(); }
    bool canRedo() const noexcept { return !redo_.empty(); }
    std::size_t undoSteps() const noexcept { return undo_.size(); }
    std::size_t redoSteps() const noexcept { return redo_.size(); }
    // What the last successful undo() or redo() changed (its first op's pool entry), for the HUD (M5.C3).
    const model::EditTarget& lastStepTarget() const noexcept { return stepTarget_; }

    // One step of the history, for the History screen (M5.D7): what its first op changed and how many ops it holds.
    struct StepInfo {
        model::EditTarget target;
        std::size_t ops = 0;
    };
    // Step `i` back from the newest: of the undo history (0 = what undo() would undo next),
    // or of the redo history (0 = what redo() would redo next). `i` must be below undoSteps() / redoSteps().
    StepInfo undoStep(std::size_t i) const noexcept { return info(undo_[undo_.size() - 1 - i]); }
    StepInfo redoStep(std::size_t i) const noexcept { return info(redo_[redo_.size() - 1 - i]); }
    void clearHistory() noexcept;

    // Sends queued ops to the engine. Call once per UI frame.
    void flush();

    // Ops not yet handed to the engine.
    std::size_t pending() const noexcept { return overflow_.size(); }

    // Total ops accepted by edit() since construction.
    std::uint64_t editsMade() const noexcept { return editsMade_; }

private:
    using Step = std::vector<model::EditOp>;
    static StepInfo info(const Step& s) noexcept
    {
        return {s.empty() ? model::EditTarget{} : model::classify(s.front().offset), s.size()};
    }
    bool applyOp(const model::EditOp& op);
    void pushStep(Step step, bool merge);

    std::unique_ptr<model::Song> song_;
    std::deque<Step> undo_;
    std::vector<Step> redo_;
    std::size_t historyOps_ = 0;
    Step open_;            // ops of the group being recorded
    int groupDepth_ = 0;
    bool mergeOpen_ = false;
    Engine* engine_;
    std::deque<model::EditOp> overflow_;
    std::uint64_t editsMade_ = 0;
    model::EditTarget stepTarget_{};
};

} // namespace tracker::engine
