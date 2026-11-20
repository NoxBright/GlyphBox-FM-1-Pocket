#pragma once

// Drive (M3.2, the rack framework's first effect): gain into a tanh soft
// clipper, a one-pole tone low-pass, a dry/wet mix and an output level.
//   0 GAIN 0..36 dB   1 TONE 500 Hz..20 kHz   2 MIX 0..100 %   3 OUTPUT -24..0 dB
// Every parameter glides over 5 ms.

#include "tracker/engine/rack/effect.hpp"

#include <array>

namespace tracker::engine {

class Drive final : public Effect {
public:
    model::EffectType type() const noexcept override { return model::EffectType::Drive; }
    void reset(int rate, const std::uint8_t* params) noexcept override;
    void setParam(int index, std::uint8_t value, bool snap) noexcept override;
    void process(float* stereo, int frames) noexcept override;

private:
    int rate_ = 48000;
    Smoothed gain_;   // linear
    Smoothed toneHz_;
    Smoothed mix_;    // 0..1
    Smoothed output_; // linear
    std::array<float, 2> lowpass_{};
};

} // namespace tracker::engine
