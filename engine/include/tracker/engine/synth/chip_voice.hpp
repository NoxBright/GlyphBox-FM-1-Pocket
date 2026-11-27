#pragma once

// Plays one note of a chip instrument: Pulse, Wave or Noise (decision 0026).
//
// - Pitch: A-4 (note 57) is 440 Hz; fine tune adds 1/128 semitone per step;
//   setPitch() adds the commands' offset; Pulse sweep glides the pitch by
//   sweep/4 semitones per second from the start of the note.
// - Pulse: band-limited with PolyBLEP at both edges, duty 1/256 .. 255/256,
//   DC removed so every duty centres on zero.
// - Wave: a band-limited table per octave (WaveTables), linearly interpolated;
//   or a drawn wave (DrawnWaveTables, decision 0032), crossfading through its
//   frames when MORPH is set.
// - Noise: a 15-bit (long) or 7-bit (short, tonal) LFSR clocked at 8 x the
//   note frequency, its steps band-limited with PolyBLEP; or white noise
//   through a one-pole low-pass at 8 x the note frequency.
// - Crush 1-F quantises the oscillator to fewer levels (lo-fi on purpose).
// - Envelope and gain as for samples: setGain() glides over 5 ms; release()
//   uses the envelope's release, or a 5 ms fade when it has none.
//
// Real-time safe: start(), release() and render() never allocate or lock.

#include "tracker/engine/model/song.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/engine/synth/drawn_waves.hpp"
#include "tracker/engine/synth/envelope.hpp"
#include "tracker/engine/synth/voice_shaper.hpp"

#include <array>

#include <cstdint>

namespace tracker::engine {

class ChipVoice {
public:
    static constexpr float kReleaseSeconds = 0.005f;
    static constexpr float kGainGlideSeconds = 0.005f;
    static constexpr float kLevel = 0.5f; // oscillator peak, before gain

    // `voice`: the instrument's VOICE settings (decision 0072), or none; `beatFrames` for a synced LFO.
    void start(model::InstrumentType type, const ChipParams& p, const EnvelopeParams& env, std::uint8_t note,
               float gain, int outputRate, const DrawnWaveTables* drawn = nullptr,
               const model::VoiceSettings* voice = nullptr, double beatFrames = 24000.0) noexcept;

    // The engine swapped in new tables for a drawn wave: follow them if they replace ours.
    void replaceWave(const DrawnWaveTables* old, const DrawnWaveTables* now) noexcept;

    void release(float seconds = kReleaseSeconds) noexcept;
    void setGain(float gain) noexcept;
    void setPitch(double semitones) noexcept;
    void setNote(std::uint8_t note) noexcept;
    bool releasing() const noexcept { return fadeStep_ > 0.0f || env_.releasing(); }
    void stop() noexcept { active_ = false; }
    bool active() const noexcept { return active_; }

    // Adds `frames` frames of stereo output to `out` (interleaved L R).
    void render(float* out, int frames) noexcept;

    // Cycles per output sample (for tests).
    double increment() const noexcept { return increment_; }

private:
    void updateIncrement() noexcept;
    float oscillator() noexcept;
    void stepLfsr() noexcept;

    model::InstrumentType type_ = model::InstrumentType::Pulse;
    bool active_ = false;
    int rate_ = 48000;
    double noteSemitones_ = 48.0; // note + fine
    double fine_ = 0.0;           // semitones
    double pitchOffset_ = 0.0;
    double sweepOffset_ = 0.0;
    double sweepPerSample_ = 0.0;
    double increment_ = 0.0;      // cycles per sample
    double phase_ = 0.0;
    float duty_ = 0.5f;
    const float* table_ = nullptr; // Wave
    const DrawnWaveTables* drawn_ = nullptr;
    int drawnLevel_ = 0;
    double morph_ = 0.0;        // frame position, 0 .. frames-1
    double morphStep_ = 0.0;    // frames per sample (0: stay)
    int shape_ = 0;
    int crushLevels_ = 0;          // 0 = off

    // Noise.
    NoiseMode noise_ = NoiseMode::Long;
    std::uint16_t lfsr_ = 0x7FFF;
    float noiseCur_ = 1.0f;
    float noiseNext_ = 1.0f;
    float noisePrev_ = 1.0f;
    double noisePhase_ = 0.0;
    double noiseIncrement_ = 0.0;
    std::uint32_t white_ = 0x12345678u;
    float lowpass_ = 0.0f;
    float lowpassCoef_ = 1.0f;
    std::array<float, 3> pink_{};       // PINK: three filtered copies of white noise
    float brown_ = 0.0f;                // BROWN: white noise, integrated with a leak
    std::array<double, 6> metal_{};     // METAL: six square waves at inharmonic ratios
    float crackle_ = 0.0f;              // CRACKLE: the last click, dying away
    float crackleDecay_ = 0.9f;

    VoiceShaper shaper_;                // decision 0072
    double shaperPitch_ = 0.0;          // the pitch the increment was worked out with
    std::uint32_t tick16_ = 0;          // frames since the note started: pitch is refreshed every 16th

    Envelope env_;
    float gain_ = 1.0f;
    float gainTarget_ = 1.0f;
    float gainStep_ = 0.0f;
    float fade_ = 1.0f;
    float fadeStep_ = 0.0f;
};

} // namespace tracker::engine
