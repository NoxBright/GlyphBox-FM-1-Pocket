#include "tracker/engine/rack/rack_host.hpp"

#include "tracker/engine/engine.hpp"
#include "tracker/engine/rack/effect_info.hpp"

#include <algorithm>

namespace tracker::engine {

RackHost::RackHost(Engine* engine) : engine_(engine) {}

void RackHost::sync(const model::Song& song)
{
    for (int t = 0; t < model::kTrackCount; ++t) {
        for (int s = 0; s < model::kRackSlots; ++s) {
            const model::EffectType want = song.racks[static_cast<std::size_t>(t)].slots[static_cast<std::size_t>(s)].type;
            model::EffectType& have = types_[static_cast<std::size_t>(t)][static_cast<std::size_t>(s)];
            if (want == have) {
                continue;
            }
            if (retiring_.size() >= kMaxInFlight) {
                collect();
                if (retiring_.size() >= kMaxInFlight) {
                    return; // the engine has not caught up: try again next frame
                }
            }
            std::unique_ptr<Effect> made = createEffect(want);
            std::unique_ptr<Effect>& slot = current_[static_cast<std::size_t>(t)][static_cast<std::size_t>(s)];
            if (engine_ != nullptr) {
                if (!engine_->postEffect({static_cast<std::uint8_t>(t), static_cast<std::uint8_t>(s), made.get()})) {
                    return; // queue full: try again next frame
                }
                if (slot) {
                    retiring_.push_back(std::move(slot)); // freed once the engine hands it back
                }
            }
            slot = std::move(made);
            have = want;
        }
    }
}

void RackHost::collect()
{
    if (engine_ == nullptr) {
        return;
    }
    Effect* back = nullptr;
    while (engine_->popRetiredEffect(back)) {
        const auto it = std::find_if(retiring_.begin(), retiring_.end(), [&](const auto& e) { return e.get() == back; });
        if (it != retiring_.end()) {
            retiring_.erase(it);
        }
    }
}

const Effect* RackHost::get(int track, int slot) const noexcept
{
    if (track < 0 || track >= model::kTrackCount || slot < 1 || slot > model::kRackSlots) {
        return nullptr;
    }
    return current_[static_cast<std::size_t>(track)][static_cast<std::size_t>(slot - 1)].get();
}

} // namespace tracker::engine
