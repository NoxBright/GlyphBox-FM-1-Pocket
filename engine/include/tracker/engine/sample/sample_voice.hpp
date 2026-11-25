#pragma once

// Plays one note of a sample (DESIGN.md §6, decision 0014).
//
// - Pitch: the instrument's root note plays the sample at its own speed; each
//   semitone is a factor of 2^(1/12); fine tune adds 1/128 semitone per step;
//   the sample's rate is converted to the output rate.
// - Interpolation: 4-point cubic (Catmull-Rom) between source frames, so pitch
//   shifts sound smooth; or, with the SINC resampler (decision 0031), a 32-tap
//   windowed sinc whose cutoff drops as the sample plays faster, so high notes
//   do not alias. Either way, at the root note and equal rates the source frames
//   come out unchanged.
// - Region: plays from the start point to the end point. With a forward loop
//   it then repeats loop start .. end until released; without, it stops.
// - Slices (decision 0032): the region in N equal parts; the root note plays
//   slice 0, each semitone up the next one (wrapping), always at the root's
//   pitch. A looping slice repeats the whole slice.
// - Reverse plays the region (or slice) backwards; NORMALISE scales the sample
//   so its peak reaches full scale.
// - release(seconds) fades out linearly (default 5 ms: just enough to avoid a
//   click). Instrument envelopes with longer releases arrive in M3.1.
// - setGain() glides to a new level over 5 ms, so volume changes never zipper.
// - setPitch() offsets the note in semitones (commands: slides, vibrato,
//   arpeggio); setNote() retunes to another note without restarting (glide).
//   An offset of 0 gives exactly the same increment as no offset.
//
// Real-time safe: start(), release() and render() never allocate or lock.

#include "tracker/engine/sample/sample_data.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/engine/synth/envelope.hpp"

#include <cstdint>

namespace tracker::engine {

class SampleVoice {
public:
    static constexpr float kReleaseSeconds = 0.005f;
    static constexpr float kGainGlideSeconds = 0.005f;
    static constexpr double kMaxIncrement = 32.0; // source frames per output frame

    // Starts `note` (0-119). `gain` is the linear amplitude (see volumeGain()).
    // A null or empty sample, or an empty region, leaves the voice silent.
    // `offset` 0-255 starts that many 256ths into the region (command 0S).
    // `env` is the instrument's envelope (the default changes nothing).
    // `slices`: the instrument's slice starts (decision 0056); null plays equal slices.
    void start(const SampleData* data, const SampleParams& params, std::uint8_t note, float gain,
               int outputRate, std::uint8_t offset = 0, const EnvelopeParams& env = {},
               const model::SliceStarts* slices = nullptr) noexcept;

    void setPitch(double semitones) noexcept;
    void setNote(std::uint8_t note) noexcept;

    void release(float seconds = kReleaseSeconds) noexcept;
    void setGain(float gain) noexcept;
    bool releasing() const noexcept { return fadeStep_ > 0.0f || env_.releasing(); }
    void stop() noexcept { active_ = false; }
    // The engine replaced this sample in its slot: a voice still playing it stops (the UI may free it).
    void dropSample(const SampleData* old) noexcept
    {
        if (data_ == old) {
            active_ = false;
        }
    }
    bool active() const noexcept { return active_; }

    // Adds `frames` frames of stereo output to `out` (interleaved L R).
    void render(float* out, int frames) noexcept;

    // Source frames advanced per output frame (for tests).
    double increment() const noexcept { return increment_; }

private:
    float frame(std::int64_t index, int channel) const noexcept;
    void updateIncrement() noexcept;
    void interpolateSinc(std::int64_t i0, double t, float (&lr)[2]) const noexcept;

    const SampleData* data_ = nullptr;
    bool active_ = false;
    bool looping_ = false;
    bool reverse_ = false;
    bool sliced_ = false;
    float normGain_ = 1.0f;
    bool sinc_ = false;
    int sincLevel_ = 0;
    float sincNext_ = 0.0f; // weight of table sincLevel_ + 1 (decision 0039)
    double position_ = 0.0;   // in source frames
    double increment_ = 1.0;
    std::uint32_t start_ = 0; // region, in source frames: [start_, end_)
    std::uint32_t end_ = 0;
    std::uint32_t loopStart_ = 0;
    bool wrapped_ = false;    // the loop has come round at least once: frames before loopStart_ are the loop's end
    float gain_ = 1.0f;
    float gainTarget_ = 1.0f;
    float gainStep_ = 0.0f;   // per frame while gliding
    float fade_ = 1.0f;       // 1 while held, ramps to 0 after release()
    float fadeStep_ = 0.0f;
    int outputRate_ = 48000;
    double noteSemitones_ = 0.0; // note - root + fine
    double rootSemitones_ = 0.0; // root - fine, to retune with setNote()
    double pitchOffset_ = 0.0;
    Envelope env_;
};

} // namespace tracker::engine
