#include "tracker/engine/sample/sample_library.hpp"

#include "tracker/engine/engine.hpp"

#include <algorithm>

namespace tracker::engine {

static_assert(kAuditionSlot == model::kSampleSlots, "the audition slot follows the song's slots");

SampleLibrary::SampleLibrary(Engine* engine) : engine_(engine) {}

bool SampleLibrary::assign(int slot, std::shared_ptr<const SampleData> data)
{
    if (slot < 0 || slot >= kSampleBankSlots) {
        return false;
    }
    auto& cur = current_[static_cast<std::size_t>(slot)];
    if (cur == data) {
        return true; // nothing to do
    }
    if (engine_ == nullptr) {
        cur = std::move(data); // no audio thread: the old sample can go at once
        return true;
    }
    if (cur && retiring_.size() >= kMaxInFlight) {
        return false;
    }
    if (!engine_->postSample(static_cast<std::uint8_t>(slot), data.get())) {
        return false; // queue full: try again next frame
    }
    if (cur) {
        retiring_.push_back(std::move(cur)); // the engine may still be playing it
    }
    cur = std::move(data);
    return true;
}

const SampleData* SampleLibrary::get(int slot) const noexcept
{
    if (slot < 0 || slot >= kSampleBankSlots) {
        return nullptr;
    }
    return current_[static_cast<std::size_t>(slot)].get();
}

std::shared_ptr<const SampleData> SampleLibrary::share(int slot) const
{
    if (slot < 0 || slot >= kSampleBankSlots) {
        return nullptr;
    }
    return current_[static_cast<std::size_t>(slot)];
}

void SampleLibrary::collect()
{
    if (engine_ == nullptr) {
        retiring_.clear();
        return;
    }
    const SampleData* returned = nullptr;
    while (engine_->popRetiredSample(returned)) {
        // Drop one reference per hand-back (the same sample may sit in several slots).
        auto it = std::find_if(retiring_.begin(), retiring_.end(),
                               [&](const std::shared_ptr<const SampleData>& p) { return p.get() == returned; });
        if (it != retiring_.end()) {
            retiring_.erase(it);
        }
    }
}

} // namespace tracker::engine
