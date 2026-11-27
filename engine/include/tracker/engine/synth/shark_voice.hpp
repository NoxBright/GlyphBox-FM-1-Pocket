#pragma once

// A SHARK note (decision 0073): 1 to 9 band-limited saws, the centre one on the note and the
// others spread evenly up to DETUNE each way, the side ones at MIX's level, panned out by
// SPREAD. Its envelope, gain glide, release, CRUSH and VOICE settings work as CEPH's do. An LFO
// on TIMBRE moves DETUNE. Real-time safe, never copied (a track swaps its voices).

#include "tracker/engine/model/song.hpp"
#include "tracker/engine/synth/envelope.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/engine/synth/shark_params.hpp"
#include "tracker/engine/synth/voice_shaper.hpp"

#include <array>
#include <cstdint>

namespace tracker::engine {

class SharkVoice {
public:
    static constexpr float kReleaseSeconds = 0.005f;
    static constexpr float kGainGlideSeconds = 0.005f;
    static constexpr float kLevel = 0.5f; // oscillator peak, as the other synths

    // `crush`: the instrument's shared CRUSH byte (0-F).
    void start(const model::SharkParams& p, std::uint8_t crush, const EnvelopeParams& env, std::uint8_t note, float gain,
               int outputRate, const model::VoiceSettings* voice = nullptr, double beatFrames = 24000.0) noexcept;
    void release(float seconds = kReleaseSeconds) noexcept;
    void setGain(float gain) noexcept;
    void setPitch(double semitones) noexcept;
    void setNote(std::uint8_t note) noexcept;
    bool releasing() const noexcept { return fadeStep_ > 0.0f || env_.releasing(); }
    void stop() noexcept { active_ = false; }
    bool active() const noexcept { return active_; }

    // Adds `frames` frames of stereo output to `out` (interleaved L R).
    void render(float* out, int frames) noexcept;

    // One cycle's preview in [-1, 1] at `phase` in [0, 1), for the Instrument screen.
    static float previewSample(const model::SharkParams& p, double phase) noexcept;

    // Each saw's pitch ratio, for tests.
    double ratio(int saw) const noexcept { return ratio_[static_cast<std::size_t>(saw)]; }
    int voices() const noexcept { return voices_; }

private:
    void updateIncrement() noexcept;
    void updateRatios(double detune01) noexcept;

    bool active_ = false;
    int rate_ = 48000;
    int voices_ = 7;
    double noteSemitones_ = 48.0;
    double fine_ = 0.0;
    double pitchOffset_ = 0.0;
    double increment_ = 0.0;
    double detune01_ = 0.0;      // DETUNE as set, 0..1
    double detuneNow_ = -1.0;    // the spread the ratios were worked out for
    float sideGain_ = 1.0f;
    float norm_ = 1.0f;
    std::array<double, kSharkMaxVoices> position_{}; // -1 (lowest, leftmost) .. +1
    std::array<double, kSharkMaxVoices> ratio_{};
    std::array<double, kSharkMaxVoices> phase_{};
    std::array<float, kSharkMaxVoices> panL_{};
    int crushLevels_ = 0;

    VoiceShaper shaper_;
    double shaperPitch_ = 0.0;
    std::uint32_t tick16_ = 0; // frames of the note with a VOICE shaper: pitch and DETUNE refreshed every 16th

    Envelope env_;
    float gain_ = 1.0f;
    float gainTarget_ = 1.0f;
    float gainStep_ = 0.0f;
    float fade_ = 1.0f;
    float fadeStep_ = 0.0f;
};

} // namespace tracker::engine
