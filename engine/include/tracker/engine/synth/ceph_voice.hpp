#pragma once

// Plays one note of the CEPH multi-engine macro synth:
//   00 CHORD    4-oscillator band-limited chord stack (12 voicings)
//   01 FOLD     West-Coast wavefolder with symmetry bias
//   02 SYNC     Hard-synced dual PolyBLEP oscillator
//   03 SUPER    5-oscillator detuned PolyBLEP supersaw
//   04 FM2      2-operator phase modulation with harmonic ratios
//   05 PLUCK    Karplus-Strong physical-modeling waveguide
//   06 FORMANT  3-band parallel SVF vocal vowel resonator
//   07 RING     Ring-modulated dual oscillator
//
// Features an internal exponential modulation envelope (MOD / MOD DEC) targeting
// TIMBRE, plus the shared ADSR + Repeat envelope, bit-crush, 5 ms gain glide,
// and 5 ms de-click release. Plain copyable value type, zero allocations,
// deterministic, real-time safe.

#include "tracker/engine/synth/ceph_params.hpp"
#include "tracker/engine/synth/envelope.hpp"
#include "tracker/engine/synth/voice_shaper.hpp"

#include <array>
#include <cstdint>

namespace tracker::engine {

class CephVoice {
public:
    static constexpr float kReleaseSeconds = 0.005f;
    static constexpr float kGainGlideSeconds = 0.005f;
    static constexpr float kLevel = 0.5f; // oscillator peak, matching ChipVoice
    static constexpr int kPluckMaxDelay = 12000; // C-0 at 192 kHz needs 11743 frames
    static constexpr int kPluckRefRate = 48000; // PLUCK's damping, decay and brightness are tuned here

    // `voice`: the instrument's VOICE settings (decision 0072), or none; `beatFrames` for a synced LFO.
    void start(const CephParams& p, const EnvelopeParams& env, std::uint8_t note, float gain, int outputRate,
               const model::VoiceSettings* voice = nullptr, double beatFrames = 24000.0) noexcept;
    void release(float seconds = kReleaseSeconds) noexcept;
    void setGain(float gain) noexcept;
    void setPitch(double semitones) noexcept;
    void setNote(std::uint8_t note) noexcept;
    bool releasing() const noexcept { return fadeStep_ > 0.0f || env_.releasing(); }
    void stop() noexcept { active_ = false; }
    bool active() const noexcept { return active_; }

    // Adds `frames` frames of stereo output to `out` (interleaved L R).
    void render(float* out, int frames) noexcept;

    // One-cycle preview sample in [-1, 1] at `phase` in [0, 1) for the Instrument screen.
    static float previewSample(const CephParams& p, double phase) noexcept;

    // Human-readable name of the active chord voicing or FM ratio for UI decode lines.
    static std::string_view chordName(std::uint8_t timbre) noexcept;
    static std::string_view fmRatioName(std::uint8_t color) noexcept;

private:
    struct FormantSvf {
        float ic1 = 0.0f;
        float ic2 = 0.0f;
        float processBandpass(float x, float g, float k) noexcept;
    };

    void updateIncrement() noexcept;
    void initPluck() noexcept;
    void stepSample(float& outL, float& outR) noexcept;
    float foldRaw(double phase, float t) const noexcept; // FOLD's folded wave, before its DC blocker
    float blockDc(float x) noexcept;                     // FOLD, SYNC, FORMANT: removes a steady offset

    bool active_ = false;
    int rate_ = 48000;
    CephModel model_ = CephModel::Chord;

    double noteSemitones_ = 48.0;
    double fine_ = 0.0;
    double pitchOffset_ = 0.0;
    double increment_ = 0.0; // cycles per sample

    float baseTimbre_ = 0.5f;
    float color_ = 0.25f;
    float modDepth_ = 0.0f;
    float modEnv_ = 1.0f;
    float modDecayMul_ = 0.999f;
    int crushLevels_ = 0;

    // Multi-oscillator phases (used by Chord, Super, Sync, FM2, Formant, Ring, Fold).
    std::array<double, 5> phases_{};
    float fmPrev_ = 0.0f;
    float syncBlepNext_ = 0.0f; // SYNC: the second half of a reset's polyBLEP, for the next sample
    float dcPole_ = 0.998f; // FOLD's DC blocker, for this rate
    double superSemi_ = -1.0;            // SUPER: the spread its ratios were worked out for
    std::array<double, 5> superMult_{};  // SUPER: each saw's pitch ratio
    float formantT_ = -1.0f;             // FORMANT: the TIMBRE its bands were worked out for
    std::array<float, 3> formantG_{};    // FORMANT: each band's filter coefficient
    float dcX_ = 0.0f;
    float dcY_ = 0.0f;

    // Formant 3-band parallel SVF state.
    std::array<FormantSvf, 3> formants_{};

    // Pluck Karplus-Strong delay line.
    std::array<float, kPluckMaxDelay> pluckBuf_{};
    int pluckWrite_ = 0;
    float pluckLp_ = 0.0f;
    // PLUCK's per-sample constants, worked out again only when TIMBRE (or MOD) or the pitch moves.
    float pluckT_ = -1.0f;      // the TIMBRE they were worked out for (-1: none yet)
    double pluckInc_ = -1.0;    // and the increment
    float pluckDamp_ = 0.0f;    // the string's damping filter coefficient
    int pluckD0_ = 1;           // the delay line's length, whole frames
    float pluckFrac_ = 0.0f;    // and its fraction
    float pluckDecay_ = 1.0f;   // feedback per trip round the string

    VoiceShaper shaper_;       // decision 0072
    double shaperPitch_ = 0.0; // the pitch the increment was worked out with

    Envelope env_;
    float gain_ = 1.0f;
    float gainTarget_ = 1.0f;
    float gainStep_ = 0.0f;
    float fade_ = 1.0f;
    float fadeStep_ = 0.0f;
};

} // namespace tracker::engine
