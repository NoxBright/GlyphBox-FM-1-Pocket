#pragma once

// What every rack effect's parameters are, as static data (DESIGN.md §5.4,
// decision 0027): name, unit, range, curve and default for each of up to 16
// parameters. The UI labels and decodes FX cells from this table without
// asking the engine; the effects map 00-FF onto their ranges with the same
// functions, so what the screen says is what plays.

#include "tracker/engine/model/song.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <string_view>

namespace tracker::engine {

class Effect;

enum class Curve : std::uint8_t {
    Linear,      // min + (max - min) x v/FF
    Exponential, // min x (max/min)^(v/FF): frequencies, times, ratios
    Stepped,     // Linear, rounded to whole numbers (modes, bits)
    Decibels,    // Linear in dB (shown in dB, used as a gain)
    Centered,    // 00 = -max, 80 = exactly 0, FF = almost +max (EQ gains, pan)
    Volume,      // the (v/FF)^2 volume curve, shown in dB
    Note,        // Stepped over note numbers (0 = C-0), shown as a note
};

struct ParamInfo {
    std::string_view name; // at most 9 characters
    std::string_view unit; // "HZ", "MS", "DB", "%", "" ...
    float min = 0.0f;
    float max = 1.0f;
    Curve curve = Curve::Linear;
    std::uint8_t defaultValue = 0;
    std::array<std::string_view, 12> steps{}; // names for a Stepped parameter's values, if any
    std::string_view zeroText{};              // what 00 reads as when it turns the effect off ("OFF")
};

struct EffectInfo {
    model::EffectType type = model::EffectType::None;
    std::string_view name; // at most 6 characters ("FILTER")
    int paramCount = 0;
    std::array<ParamInfo, model::kRackParams> params{};
};

// The table for an effect type (None: no parameters).
const EffectInfo& effectInfo(model::EffectType type) noexcept;

// The channel strip (rack slot 0): VOLUME, PAN, DELAY and REVERB (the send levels), WIDTH.
const EffectInfo& stripInfo() noexcept;

// The mixer's parameters (decision 0030): kBusA (delay), kBusB (reverb), kMaster.
const EffectInfo& mixerInfo(int slot) noexcept;

// Every effect type in order (None first), for the Rack screen.
inline constexpr std::array<model::EffectType, 13> kEffectTypes = {
    model::EffectType::None,    model::EffectType::Filter,    model::EffectType::Drive,   model::EffectType::BitCrush,
    model::EffectType::Eq,      model::EffectType::Compressor, model::EffectType::Chorus, model::EffectType::Delay,
    model::EffectType::Duck,    model::EffectType::Tremolo,   model::EffectType::Gate,    model::EffectType::Resonator,
    model::EffectType::Phaser};

// TREMOLO's RATE (decision 0067): the note value of one cycle, and its length in beats.
inline constexpr int kTremoloRates = 12;
// Slowest to fastest, so A+Right always speeds it up.
inline constexpr std::array<float, kTremoloRates> kTremoloBeats = {4.0f,  2.0f,  1.5f, 1.0f, 0.75f, 2.0f / 3.0f,
                                                                    0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 0.125f, 0.0625f};

// A parameter's value for byte `v`, in its unit (dB for Decibels).
float paramValue(const ParamInfo& p, std::uint8_t v) noexcept;

// dB to a linear gain.
float decibelsToGain(float db) noexcept;

// A slot set to `type` with every parameter at its default.
model::RackSlot defaultSlot(model::EffectType type) noexcept;

// A new effect of `type` (UI thread: may allocate), or null for None and for
// types not built yet (the slot then passes sound through unchanged).
std::unique_ptr<Effect> createEffect(model::EffectType type);

} // namespace tracker::engine
