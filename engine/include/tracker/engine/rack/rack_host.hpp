#pragma once

// The UI thread's owner of rack effects (DESIGN.md §5.4, decision 0027), the
// same protocol as SampleLibrary:
//   1. sync(song) builds an effect for every slot whose type changed (it may
//      allocate: delay lines, tables) and sends the engine a plain pointer.
//   2. The engine swaps it in at its next block, resets it to the slot's live
//      values, and sends the previous effect back.
//   3. collect() frees what came back, on the UI thread.
// The audio thread never allocates or frees an effect. UI thread only.

#include "tracker/engine/model/song.hpp"
#include "tracker/engine/rack/effect.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <vector>

namespace tracker::engine {

class Engine;

class RackHost {
public:
    static constexpr std::size_t kMaxInFlight = 64;

    explicit RackHost(Engine* engine = nullptr);

    // Gives every rack slot an effect of the type `song` asks for. Call once per
    // UI frame after edits (and before an offline render starts). A slot that
    // cannot be swapped now (queue full) catches up on a later call.
    void sync(const model::Song& song);

    // Frees effects the engine has handed back. Call once per UI frame.
    void collect();

    // The effect the UI built for a slot (1-8), or null.
    const Effect* get(int track, int slot) const noexcept;

    std::size_t inFlight() const noexcept { return retiring_.size(); }

private:
    Engine* engine_;
    std::array<std::array<std::unique_ptr<Effect>, model::kRackSlots>, model::kTrackCount> current_{};
    std::array<std::array<model::EffectType, model::kRackSlots>, model::kTrackCount> types_{};
    std::vector<std::unique_ptr<Effect>> retiring_;
};

} // namespace tracker::engine
