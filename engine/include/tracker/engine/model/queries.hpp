#pragma once

// Questions about a song that editing needs (clone, M2.4).

#include "tracker/engine/model/song.hpp"

#include <span>

namespace tracker::engine::model {

// Referenced by any song cell / chain step.
bool chainUsed(const Song& s, int chain) noexcept;
bool phraseUsed(const Song& s, int phrase) noexcept;

// The first chain / phrase that nothing references and that holds nothing,
// skipping those in `taken`; -1 if there is none.
int firstFreeChain(const Song& s, std::span<const int> taken = {}) noexcept;
int firstFreePhrase(const Song& s, std::span<const int> taken = {}) noexcept;

} // namespace tracker::engine::model
