#pragma once

// How rack parameters read on screen (M3.4, decision 0029), from the static
// effect metadata: "2.1KHZ", "-6.0DB", "50%", "L25", "BAND", "4.0:1".
// Shared by the Phrase and Table decode lines and the Rack screen.

#include "tracker/engine/model/song.hpp"
#include "tracker/engine/rack/effect_info.hpp"
#include "tracker/ui/framebuffer.hpp"

#include <cstdint>
#include <string>

namespace tracker::ui {

// A parameter value in its unit, upper case, at most 8 characters.
std::string paramText(const engine::ParamInfo& p, std::uint8_t value);

// The metadata of rack slot `slot` (0 = strip) on `rack`.
const engine::EffectInfo& slotInfo(const engine::model::Rack& rack, int slot) noexcept;

// The decode line for an FX cell ("S1 FILTER CUTOFF   2.1KHZ", "STRIP VOLUME -5.0DB").
void drawFxDecode(Framebuffer& fb, int row, std::uint8_t address, std::uint8_t value, const engine::model::Rack& rack);

} // namespace tracker::ui
