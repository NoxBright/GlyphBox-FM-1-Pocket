#include "tracker/engine/model/queries.hpp"

#include <algorithm>

namespace tracker::engine::model {

namespace {

bool isTaken(std::span<const int> taken, int id) noexcept
{
    return std::find(taken.begin(), taken.end(), id) != taken.end();
}

} // namespace

bool chainUsed(const Song& s, int chain) noexcept
{
    for (const SongRow& r : s.rows) {
        for (std::uint8_t c : r.chain) {
            if (c == chain) {
                return true;
            }
        }
    }
    return false;
}

bool phraseUsed(const Song& s, int phrase) noexcept
{
    for (const Chain& c : s.chains) {
        for (const ChainStep& st : c.steps) {
            if (st.phrase == phrase) {
                return true;
            }
        }
    }
    return false;
}

int firstFreeChain(const Song& s, std::span<const int> taken) noexcept
{
    for (int c = 0; c < kChainCount; ++c) {
        if (!isTaken(taken, c) && s.chains[static_cast<std::size_t>(c)] == Chain{} && !chainUsed(s, c)) {
            return c;
        }
    }
    return -1;
}

int firstFreePhrase(const Song& s, std::span<const int> taken) noexcept
{
    for (int p = 0; p < kPhraseCount; ++p) {
        // Free: no steps, no settings of its own (LENGTH, BEATS, CMD), and nothing plays it.
        if (!isTaken(taken, p) && s.phrases[static_cast<std::size_t>(p)] == Phrase{} &&
            s.phraseSettings[static_cast<std::size_t>(p)].plain() && !phraseUsed(s, p)) {
            return p;
        }
    }
    return -1;
}

} // namespace tracker::engine::model
