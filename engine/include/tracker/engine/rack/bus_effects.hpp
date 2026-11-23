#pragma once

// The mixer's processors (M3.5, decision 0030): the two send busses and the
// master limiter. Parameters as in effect_info.cpp (mixerInfo). Built on the
// UI thread (the Engine constructor), never allocate afterwards.

#include "tracker/engine/rack/effect.hpp"
#include "tracker/engine/rack/effects.hpp"

#include <array>
#include <vector>

namespace tracker::engine {

// Send A: a stereo delay that outputs only its echoes.
// 0 TIME 20-1000 ms  1 FEEDBACK 0-95 %  2 TONE 500 Hz-20 kHz (in the loop)  3 RETURN (used by the engine)
class BusDelay final : public Effect {
public:
    BusDelay();
    model::EffectType type() const noexcept override { return model::EffectType::None; }
    void reset(int rate, const std::uint8_t* params) noexcept override;
    void setParam(int index, std::uint8_t value, bool snap) noexcept override;
    // Replaces the bus input with the delay's wet signal.
    void process(float* stereo, int frames) noexcept override;

private:
    int rate_ = 48000;
    Smoothed timeMs_, feedback_, toneHz_;
    std::array<float, 2> lowpass_{};
    DelayLine line_;
};

// Send B: a reverb after Jezar's public-domain Freeverb (8 parallel combs and
// 4 series all-passes per side, the right side spread by 23 samples), with a
// pre-delay. Outputs only the reverb.
// 0 SIZE  1 DAMP  2 PREDELAY 0-100 ms  3 RETURN (used by the engine)
class Reverb final : public Effect {
public:
    Reverb();
    model::EffectType type() const noexcept override { return model::EffectType::None; }
    void reset(int rate, const std::uint8_t* params) noexcept override;
    void setParam(int index, std::uint8_t value, bool snap) noexcept override;
    void process(float* stereo, int frames) noexcept override;

private:
    struct Line {
        std::vector<float> data;
        std::size_t size = 1;
        std::size_t pos = 0;
        float store = 0.0f; // comb low-pass memory
    };
    static constexpr int kCombs = 8;
    static constexpr int kAllpasses = 4;
    int rate_ = 48000;
    Smoothed size_, damp_, predelayMs_;
    std::array<std::array<Line, kCombs>, 2> combs_;
    std::array<std::array<Line, kAllpasses>, 2> allpasses_;
    DelayLine predelay_;
};

// The master limiter: DRIVE into a peak limiter that never lets the output
// pass CEILING (instant attack, RELEASE back). At DRIVE 0 dB with peaks under
// the ceiling its gain is exactly 1. DRIVE and CEILING glide over 5 ms like
// every other parameter (M5.B2), so automating them does not click; `snap`
// (play reset) jumps straight to the new values.
class Limiter {
public:
    void reset(int rate) noexcept;
    void set(float driveDb, float ceilingDb, float releaseMs, bool snap) noexcept;
    void process(float* stereo, int frames) noexcept;
    float gainReductionDb() const noexcept;

private:
    int rate_ = 48000;
    Smoothed drive_;   // linear gain
    Smoothed ceiling_; // linear level
    float release_ = 0.999f;
    float gain_ = 1.0f;
};

} // namespace tracker::engine
