#pragma once

// A synth voice's own filter, LFO, pitch envelope and pan (decision 0072): the VOICE screen's
// settings, carried by PULSE, WAVE, NOISE and CEPH voices. Real-time safe: no allocation, and
// nothing at all happens for settings that are all zero.
//
// Per sample, a voice calls tick() before its oscillator (for pitchSemitones() and timbre())
// and process() on what the oscillator made, with the volume envelope's level for the
// filter's envelope amount.

#include "tracker/engine/model/song.hpp"

#include <array>
#include <cstdint>

namespace tracker::engine {

class VoiceShaper {
public:
    // At a note's start. `settings` null or all zero: active() is false and nothing changes.
    // `beatFrames`: a beat at the tempo, for an LFO synced to it. `timbreTarget`: CEPH (an LFO
    // on TIMBRE moves something only there).
    void start(const model::VoiceSettings* settings, int rate, double beatFrames, bool timbreTarget) noexcept;
    bool active() const noexcept { return on_; }

    // Advances the LFO and the pitch envelope one sample.
    void tick() noexcept;
    // Semitones to add to the note now (pitch envelope plus an LFO on pitch).
    double pitchSemitones() const noexcept { return pitchNow_; }
    // TIMBRE to add now (-0.5..+0.5 at full depth): an LFO on TIMBRE.
    float timbre() const noexcept { return timbreNow_; }
    // The filter, an LFO on level, and the pan, on one stereo sample.
    void process(float& l, float& r, float envLevel) noexcept;

private:
    void updateFilter(float envLevel) noexcept;
    float lfoValue() noexcept; // -1..1 at the LFO's phase

    bool on_ = false;
    int rate_ = 48000;
    model::VoiceSettings s_{};

    // Filter: a state-variable filter per channel.
    bool filterOn_ = false;
    float baseOctaves_ = 10.0f; // log2(cutoff / 20 Hz)
    float k_ = 2.0f;            // damping (2 - resonance)
    float a1_ = 1.0f, a2_ = 0.0f, a3_ = 0.0f;
    std::array<float, 2> ic1_{}, ic2_{};
    int coefCountdown_ = 0;

    // LFO.
    model::LfoTarget target_ = model::LfoTarget::Off;
    double lfoPhase_ = 0.0;
    double lfoStep_ = 0.0; // cycles per sample
    float depth_ = 0.0f;
    float lfoNow_ = 0.0f;
    float held_ = 0.0f;    // RANDOM: the value held this cycle
    std::uint32_t rng_ = 0x2545F491u;

    // Pitch envelope.
    double pitchEnv_ = 0.0;     // semitones now
    double pitchMul_ = 1.0;     // per sample

    // Outputs of tick().
    double pitchNow_ = 0.0;
    float timbreNow_ = 0.0f;
};

} // namespace tracker::engine
