#pragma once

// The built-in starter kit (M1.6a): five sounds generated in code, so a new
// project makes music before any file can be imported (file import is M2.7).
//
//   slot / instrument  00 KICK   01 SNARE   02 HAT   03 BASS (loops, root C-3)   04 LEAD (loops, root C-4)
//
// The bass and lead are whole numbers of waveform cycles long, so their loops
// are seamless. Sample slots are named "KIT:<NAME>", which save/load (M1.7)
// recognises and regenerates instead of looking for a file.

#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/song.hpp"
#include "tracker/engine/sample/sample_data.hpp"

#include <array>
#include <memory>
#include <string_view>
#include <vector>

namespace tracker::engine {

inline constexpr int kStarterKitSize = 5;
inline constexpr std::array<std::string_view, kStarterKitSize> kStarterKitNames = {"KICK", "SNARE", "HAT", "BASS",
                                                                                  "LEAD"};
inline constexpr std::string_view kKitPrefix = "KIT:";

// The five samples, in slot order. Deterministic for a given sample rate.
std::vector<std::shared_ptr<const SampleData>> makeStarterKit(int sampleRate = 48000);

// The sample for a "KIT:<NAME>" slot name, or null if the name is not a kit sound.
std::shared_ptr<const SampleData> makeKitSound(std::string_view slotName, int sampleRate = 48000);

// Edits that turn a song into a new project: sample slots 00-04 named after
// the kit, instruments 00-04 playing them with sensible root notes and loops.
std::vector<model::EditOp> starterProjectEdits(const model::Song& song);

} // namespace tracker::engine
