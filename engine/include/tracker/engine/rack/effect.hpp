#pragma once

// A rack effect (DESIGN.md §5.4, decision 0027). Built on the UI thread
// (it may allocate there: delay lines, tables), handed to the audio thread,
// and handed back to be freed. On the audio thread only reset(), setParam()
// and process() are called, and none of them may allocate, lock or wait.

#include "tracker/engine/model/song.hpp"

#include <algorithm>
#include <cstdint>

namespace tracker::engine {

// A parameter that glides to its target over ~5 ms, so FX changes never
// zipper or click (pillar 1). Linear ramp, recomputed when the target moves.
class Smoothed {
public:
    static constexpr float kSeconds = 0.005f;

    void setRate(int rate) noexcept { frames_ = std::max(1.0f, kSeconds * static_cast<float>(rate)); }
    void snap(float v) noexcept
    {
        value_ = target_ = v;
        step_ = 0.0f;
    }
    void set(float v) noexcept
    {
        target_ = v;
        step_ = (target_ - value_) / frames_;
    }
    float next() noexcept
    {
        if (step_ != 0.0f) {
            value_ += step_;
            if ((step_ > 0.0f && value_ >= target_) || (step_ < 0.0f && value_ <= target_)) {
                value_ = target_;
                step_ = 0.0f;
            }
        }
        return value_;
    }
    float value() const noexcept { return value_; }
    float target() const noexcept { return target_; }

private:
    float value_ = 0.0f;
    float target_ = 0.0f;
    float step_ = 0.0f;
    float frames_ = 240.0f;
};

class Effect {
public:
    virtual ~Effect() = default;
    virtual model::EffectType type() const noexcept = 0;

    // Clears all state (delay lines, filter memories) for `rate`, then snaps
    // every parameter to `params`. Audio thread: no allocation.
    virtual void reset(int rate, const std::uint8_t* params) noexcept = 0;

    // A new value for parameter 0-F (FX column, Rack edit, play reset).
    // `snap` jumps instead of gliding (used by play reset).
    virtual void setParam(int index, std::uint8_t value, bool snap) noexcept = 0;

    // Processes `frames` frames of interleaved stereo in place.
    virtual void process(float* stereo, int frames) noexcept = 0;
};

} // namespace tracker::engine
