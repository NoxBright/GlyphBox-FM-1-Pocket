#pragma once

// SHARK, the supersaw instrument (decision 0073): its settings live in Song::sharks
// (model::SharkParams); VOLUME, VOICES, DETUNE, MIX, SPREAD and FINE are its own, CRUSH,
// the envelope and the table are the instrument block's shared bytes, as for CHIP and CEPH.

#include "tracker/engine/model/song.hpp"

#include <cstdint>

namespace tracker::engine {

inline constexpr int kSharkMaxVoices = 9;

// A new SHARK's settings: seven saws, a moderate spread, the side saws a little below the
// centre one, wide stereo.
constexpr model::SharkParams sharkDefaults() noexcept
{
    model::SharkParams p;
    p.volume = 0xC0;
    p.voices = 7;
    p.detune = 0x70;
    p.mix = 0xB0;
    p.spread = 0xC0;
    return p;
}

// The saws sounding: odd, 1 to 9 (a damaged or never-set byte gives the default's 7).
constexpr int sharkVoices(const model::SharkParams& p) noexcept
{
    const int v = p.voices;
    if (v < 1 || v > kSharkMaxVoices) {
        return 7;
    }
    return v % 2 == 1 ? v : v - 1;
}

// How far the outermost saws are from the note, in semitones each way: (v/FF)^2, up to one.
constexpr double sharkDetuneSemitones(double detune01) noexcept { return detune01 * detune01; }

// Decision 0073: a CEPH instrument set to the old SUPER model (byte 3) becomes a SHARK with the
// nearest settings (five saws, TIMBRE's spread, COLOR's side level, CEPH's stereo); its CEPH
// model falls back to CHORD. MOD has no counterpart and is dropped. False if nothing changed.
bool convertCephSuper(model::Song& song, int instrument) noexcept;

} // namespace tracker::engine
