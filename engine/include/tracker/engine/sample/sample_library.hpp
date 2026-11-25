#pragma once

// The UI thread's owner of sample audio (DESIGN.md §5.3, decision 0014).
//
// Ownership protocol, so the audio thread never frees memory and a sample can
// never disappear while a voice is playing it:
//   1. assign(slot, data): the library keeps a shared_ptr and sends the engine
//      a plain pointer for that slot.
//   2. The engine swaps the slot at its next block and sends the *previous*
//      pointer back.
//   3. collect() (once per UI frame) drops the library's reference to every
//      sample the engine has handed back. Only then can it be freed, on the UI
//      thread.
// UI thread only. Not real-time code.

#include "tracker/engine/model/constants.hpp"
#include "tracker/engine/sample/sample_data.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <vector>

namespace tracker::engine {

class Engine;

class SampleLibrary {
public:
    // At most this many replaced samples may wait to be handed back; it keeps
    // the engine's return queue from ever filling up.
    static constexpr std::size_t kMaxInFlight = 128;

    explicit SampleLibrary(Engine* engine = nullptr);

    // Puts `data` (or nothing, if null) in `slot` 00-7F. Returns false, changing
    // nothing, if the slot is out of range or too many replacements are still
    // in flight (call collect() and try again next frame).
    bool assign(int slot, std::shared_ptr<const SampleData> data);

    // The sample the UI currently has in `slot` (the engine follows within one block).
    const SampleData* get(int slot) const noexcept;
    // The same, shared: for work that outlives this frame (an export on another thread).
    std::shared_ptr<const SampleData> share(int slot) const;

    // Releases samples the engine has handed back. Call once per UI frame.
    void collect();

    // Replaced samples the engine has not handed back yet.
    std::size_t inFlight() const noexcept { return retiring_.size(); }

private:
    Engine* engine_;
    std::array<std::shared_ptr<const SampleData>, kSampleBankSlots> current_{}; // the song's slots and the audition slot
    std::vector<std::shared_ptr<const SampleData>> retiring_;
};

} // namespace tracker::engine
