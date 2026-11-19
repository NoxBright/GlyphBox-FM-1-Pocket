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
// UI thread only. Not real-time code: it may allocate.

#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/song.hpp"

#include <cstddef>
#include <deque>
#include <memory>
#include <span>

namespace tracker::engine {

class Engine;

class Document {
public:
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
    std::size_t replaceSong(const model::Song& target);

    // Sends queued ops to the engine. Call once per UI frame.
    void flush();

    // Ops not yet handed to the engine.
    std::size_t pending() const noexcept { return overflow_.size(); }

    // Total ops accepted by edit() since construction.
    std::uint64_t editsMade() const noexcept { return editsMade_; }

private:
    std::unique_ptr<model::Song> song_;
    Engine* engine_;
    std::deque<model::EditOp> overflow_;
    std::uint64_t editsMade_ = 0;
};

} // namespace tracker::engine
