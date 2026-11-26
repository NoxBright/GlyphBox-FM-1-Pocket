#pragma once

// The v1 rack effects besides Drive (M3.3, decision 0028). Parameters and
// ranges: effect_info.cpp. Every parameter glides over 5 ms (frequencies in
// octaves, so sweeps move evenly to the ear). Buffers are allocated in the
// constructor (UI thread) for rates up to 192 kHz; reset() only clears them.

#include "tracker/engine/rack/effect.hpp"

#include <array>
#include <limits>
#include <vector>

namespace tracker::engine {

// 0 MODE low/high/band  1 CUTOFF 20 Hz-20 kHz  2 RESONANCE 0-100 %
// Topology-preserving state-variable filter (Zavalishin): stable and
// click-free while its cutoff moves.
class Filter final : public Effect {
public:
    model::EffectType type() const noexcept override { return model::EffectType::Filter; }
    void reset(int rate, const std::uint8_t* params) noexcept override;
    void setParam(int index, std::uint8_t value, bool snap) noexcept override;
    void process(float* stereo, int frames) noexcept override;

private:
    int rate_ = 48000;
    int mode_ = 0;
    int fromMode_ = 0; // the mode being faded out after a change
    int fadeLeft_ = 0; // samples of that fade still to go (0: none)
    int fadeLength_ = 1;
    Smoothed octaves_; // log2(cutoff Hz)
    Smoothed resonance_;
    std::array<float, 2> ic1_{};
    std::array<float, 2> ic2_{};
    // Coefficients for the last cutoff and resonance (M5.2); NaN forces the first computation.
    float cachedOctaves_ = std::numeric_limits<float>::quiet_NaN();
    float cachedResonance_ = std::numeric_limits<float>::quiet_NaN();
    float k_ = 2.0f, a1_ = 1.0f, a2_ = 0.0f, a3_ = 0.0f;
};

// 0 BITS 1-16  1 RATE 300 Hz-48 kHz (sample and hold)  2 MIX
class BitCrush final : public Effect {
public:
    model::EffectType type() const noexcept override { return model::EffectType::BitCrush; }
    void reset(int rate, const std::uint8_t* params) noexcept override;
    void setParam(int index, std::uint8_t value, bool snap) noexcept override;
    void process(float* stereo, int frames) noexcept override;

private:
    int rate_ = 48000;
    int bits_ = 16;
    Smoothed holdHz_;
    Smoothed mix_;
    double phase_ = 1.0;
    std::array<float, 2> held_{};
};

// 0 LOW +-15 dB (shelf at 200 Hz)  1 MID +-15 dB  2 MID FREQ 200 Hz-5 kHz  3 HIGH +-15 dB (shelf at 5 kHz)
class Eq final : public Effect {
public:
    model::EffectType type() const noexcept override { return model::EffectType::Eq; }
    void reset(int rate, const std::uint8_t* params) noexcept override;
    void setParam(int index, std::uint8_t value, bool snap) noexcept override;
    void process(float* stereo, int frames) noexcept override;

private:
    struct Biquad {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        std::array<float, 2> z1{}, z2{};
        float run(float x, int c) noexcept;
    };
    void design() noexcept;
    int rate_ = 48000;
    Smoothed low_, mid_, midOctaves_, high_; // dB, dB, log2 Hz, dB
    std::array<Biquad, 3> bands_{};
};

// 0 THRESHOLD -48-0 dB  1 RATIO 1-20  2 ATTACK 0.1-100 ms  3 RELEASE 10-1000 ms  4 MAKEUP 0-24 dB
// Stereo-linked peak compressor with a 6 dB soft knee.
class Compressor final : public Effect {
public:
    model::EffectType type() const noexcept override { return model::EffectType::Compressor; }
    void reset(int rate, const std::uint8_t* params) noexcept override;
    void setParam(int index, std::uint8_t value, bool snap) noexcept override;
    void process(float* stereo, int frames) noexcept override;

    float gainReductionDb() const noexcept { return reduction_; }

private:
    int rate_ = 48000;
    Smoothed threshold_, ratio_, makeup_;
    float attackCoef_ = 0.0f;
    float releaseCoef_ = 0.0f;
    float envelopeDb_ = -120.0f;
    float reduction_ = 0.0f;
};

// 0 SOURCE track 1-8  1 AMOUNT 0-100 %  2 THRESHOLD -48-0 dB  3 ATTACK 0.1-50 ms  4 RELEASE 10-1000 ms
// Ducking, or sidechain (decision 0064): turns this track down while the SOURCE track sounds.
// Its key is the source's voices before that track's own rack and strip, for the same samples
// (the engine renders every track's voices before any rack), so the order of the tracks never
// matters. The key's level, followed with ATTACK and RELEASE, turns this track down in
// proportion up to THRESHOLD, and by AMOUNT from there on: 100 % is silence.
class Duck final : public Effect {
public:
    model::EffectType type() const noexcept override { return model::EffectType::Duck; }
    void reset(int rate, const std::uint8_t* params) noexcept override;
    void setParam(int index, std::uint8_t value, bool snap) noexcept override;
    void process(float* stereo, int frames) noexcept override;

    // The track whose sound ducks this one (0-7).
    int source() const noexcept { return source_; }
    // The source's level for the frames the next process() covers (null: silence). Set by the
    // engine just before each process(); the pointer is used only during that call.
    void listen(const float* key) noexcept { key_ = key; }
    // How far down it is now, 0 (not at all) to 1 (silent), for the screen.
    float reduction() const noexcept { return reduction_; }

private:
    int rate_ = 48000;
    int source_ = 0;
    Smoothed amount_, threshold_; // 0-1, linear gain
    float attackCoef_ = 0.0f;
    float releaseCoef_ = 0.0f;
    float envelope_ = 0.0f;
    float reduction_ = 0.0f;
    const float* key_ = nullptr;
};

// Delay line shared by Chorus, Delay, the resonator and the flanger: interpolated reads, fixed capacity.
class DelayLine {
public:
    explicit DelayLine(std::size_t frames);
    // Uses (and clears) only the first `frames` of the capacity: what the
    // current sample rate needs, so a reset on play stays cheap.
    void setLength(std::size_t frames) noexcept;
    void clear() noexcept;
    void write(float l, float r) noexcept;
    // Linear interpolation `delay` frames back (1 .. capacity - 2).
    float read(int channel, float delay) const noexcept;
    std::size_t capacity() const noexcept { return size_; }

private:
    std::vector<float> data_; // interleaved
    std::size_t size_;      // frames in use
    std::size_t pos_ = 0;
};


// --- Decision 0067 ---------------------------------------------------------------------------

// 0 MODE level/pan  1 RATE a note value (kTremoloBeats)  2 DEPTH 0-100 %  3 SHAPE sine/tri/square/saw
// Tremolo or autopan in time with the music: one cycle per RATE at the playing tempo (the engine
// says how long a beat is before each process()), from the start of play. The square and saw
// are softened over 2 ms so they never click.
class Tremolo final : public Effect {
public:
    model::EffectType type() const noexcept override { return model::EffectType::Tremolo; }
    void reset(int rate, const std::uint8_t* params) noexcept override;
    void setParam(int index, std::uint8_t value, bool snap) noexcept override;
    void process(float* stereo, int frames) noexcept override;
    void setBeatFrames(double frames) noexcept { beatFrames_ = frames > 1.0 ? frames : 1.0; }

private:
    int rate_ = 48000;
    int mode_ = 0;
    int pendingMode_ = 0; // a MODE change waits for the effect to fade out (no click)
    float modeFade_ = 1.0f, modeStep_ = 0.0f;
    int shape_ = 0;
    float beats_ = 1.0f;
    Smoothed depth_;
    double beatFrames_ = 24000.0; // 120 BPM at 48 kHz until the engine says otherwise
    double phase_ = 0.0;
    float soft_ = 0.0f;   // the shape after the 2 ms smoothing
    float softCoef_ = 0.0f;
};

// 0 THRESHOLD -72-0 dB (00: no gate)  1 ATTACK +-12 dB  2 SUSTAIN +-12 dB  3 RELEASE 5-500 ms
// A gate and a transient shaper: ATTACK lifts or softens the start of each sound, SUSTAIN its
// body; below THRESHOLD the gate closes over RELEASE. At its defaults it is exactly a wire.
class Gate final : public Effect {
public:
    model::EffectType type() const noexcept override { return model::EffectType::Gate; }
    void reset(int rate, const std::uint8_t* params) noexcept override;
    void setParam(int index, std::uint8_t value, bool snap) noexcept override;
    void process(float* stereo, int frames) noexcept override;

private:
    int rate_ = 48000;
    bool gateOn_ = false;
    Smoothed threshold_, attackDb_, sustainDb_; // linear gain; dB; dB
    float releaseCoef_ = 0.0f;
    float fastCoefUp_ = 0.0f, fastCoefDown_ = 0.0f, slowCoefUp_ = 0.0f, slowCoefDown_ = 0.0f, openCoef_ = 0.0f;
    float fast_ = 0.0f, slow_ = 0.0f, gate_ = 1.0f;
};

// 0 NOTE C-0..B-9  1 FOLLOW off/on (the track's note instead)  2 DECAY 10 ms-5 s  3 TONE 500 Hz-20 kHz  4 MIX
// A feedback comb tuned to a note: drums and noise ring at that pitch. Its loop's low-pass
// darkens each pass (TONE) and its delay is shortened by that filter's own, so it rings in tune.
class Resonator final : public Effect {
public:
    Resonator();
    model::EffectType type() const noexcept override { return model::EffectType::Resonator; }
    void reset(int rate, const std::uint8_t* params) noexcept override;
    void setParam(int index, std::uint8_t value, bool snap) noexcept override;
    void process(float* stereo, int frames) noexcept override;
    bool follows() const noexcept { return follow_; }
    // The track's sounding note (FOLLOW), before each process(); < 0: none, keep the last.
    void setTrackNote(int note) noexcept;

private:
    void tune() noexcept;
    int rate_ = 48000;
    int note_ = 48;
    int trackNote_ = 48;
    bool follow_ = false;
    float decayMs_ = 500.0f;
    float toneHz_ = 10000.0f;
    Smoothed mix_;
    float feedback_ = 0.0f, damp_ = 1.0f, delay_ = 100.0f; // now, gliding to the targets
    float feedbackTarget_ = 0.0f, delayTarget_ = 100.0f, glide_ = 1.0f;
    std::array<float, 2> lp_{};
    DelayLine line_;
};

// 0 MODE phaser/flanger  1 RATE 0.05-10 Hz  2 DEPTH  3 FEEDBACK 0-90 %  4 MIX
// PHASER: six all-pass stages swept 200 Hz-4 kHz, left and right a quarter cycle apart.
// FLANGER: a 0.5-8 ms delay swept the same way, with feedback.
class Phaser final : public Effect {
public:
    Phaser();
    model::EffectType type() const noexcept override { return model::EffectType::Phaser; }
    void reset(int rate, const std::uint8_t* params) noexcept override;
    void setParam(int index, std::uint8_t value, bool snap) noexcept override;
    void process(float* stereo, int frames) noexcept override;

private:
    int rate_ = 48000;
    int mode_ = 0;
    int pendingMode_ = 0; // a MODE change fades the wet sound out, clears, fades back in
    float modeFade_ = 1.0f, modeStep_ = 0.0f;
    Smoothed rateHz_, depth_, feedback_, mix_;
    double lfo_ = 0.0;
    std::array<std::array<float, 6>, 2> ap_{}; // all-pass states
    std::array<float, 2> last_{};              // the stages' output, fed back
    DelayLine line_;
};

// 0 RATE 0.05-5 Hz  1 DEPTH  2 MIX  3 FEEDBACK 0-90 %
// A 15 ms delay swept by +-7 ms (scaled by DEPTH); left and right LFOs 90 degrees apart.
class Chorus final : public Effect {
public:
    Chorus();
    model::EffectType type() const noexcept override { return model::EffectType::Chorus; }
    void reset(int rate, const std::uint8_t* params) noexcept override;
    void setParam(int index, std::uint8_t value, bool snap) noexcept override;
    void process(float* stereo, int frames) noexcept override;

private:
    int rate_ = 48000;
    Smoothed rateHz_, depth_, mix_, feedback_;
    double lfo_ = 0.0;
    DelayLine line_;
};

// 0 TIME 10-500 ms  1 FEEDBACK 0-95 %  2 MIX  3 TONE 500 Hz-20 kHz (low-pass in the loop)
class Delay final : public Effect {
public:
    Delay();
    model::EffectType type() const noexcept override { return model::EffectType::Delay; }
    void reset(int rate, const std::uint8_t* params) noexcept override;
    void setParam(int index, std::uint8_t value, bool snap) noexcept override;
    void process(float* stereo, int frames) noexcept override;

private:
    int rate_ = 48000;
    Smoothed timeMs_, feedback_, mix_, toneHz_;
    std::array<float, 2> lowpass_{};
    DelayLine line_;
};

} // namespace tracker::engine
