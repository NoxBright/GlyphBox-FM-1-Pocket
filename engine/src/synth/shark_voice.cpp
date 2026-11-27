#include "tracker/engine/synth/shark_voice.hpp"

#include <algorithm>
#include <cmath>

namespace tracker::engine {

namespace {

double noteHz(double semitones) noexcept { return 440.0 * std::pow(2.0, (semitones - 57.0) / 12.0); }

// A saw with its jump smoothed (polyBLEP): no aliasing worth hearing at any pitch.
float blepSaw(double t, double dt) noexcept
{
    float y = static_cast<float>(2.0 * t - 1.0);
    if (dt > 0.0) {
        if (t < dt) {
            const double x = t / dt;
            y -= static_cast<float>(x + x - x * x - 1.0);
        } else if (t > 1.0 - dt) {
            const double x = (t - 1.0) / dt;
            y -= static_cast<float>(x * x + x + x + 1.0);
        }
    }
    return y;
}

// Fixed, uneven starting phases, so the saws never start in step (no spike at the attack) and
// a note sounds the same every time. The first five are CEPH SUPER's own.
constexpr std::array<double, kSharkMaxVoices> kStartPhase = {0.0, 0.19, 0.43, 0.67, 0.83, 0.11, 0.31, 0.55, 0.93};

} // namespace

void SharkVoice::start(const model::SharkParams& p, std::uint8_t crush, const EnvelopeParams& env, std::uint8_t note,
                       float gain, int outputRate, const model::VoiceSettings* voice, double beatFrames) noexcept
{
    active_ = true;
    rate_ = std::max(1, outputRate);
    voices_ = sharkVoices(p);
    fine_ = static_cast<double>(p.fineTune) / 128.0;
    noteSemitones_ = static_cast<double>(note) + fine_;
    pitchOffset_ = 0.0;
    detune01_ = p.detune / 255.0;
    detuneNow_ = -1.0;
    sideGain_ = static_cast<float>(p.mix) / 255.0f;
    norm_ = 1.4f / (1.0f + 0.5f * static_cast<float>(voices_ - 1) * sideGain_);
    const float width = static_cast<float>(p.spread) / 255.0f;
    for (int i = 0; i < voices_; ++i) {
        const auto k = static_cast<std::size_t>(i);
        position_[k] = voices_ == 1 ? 0.0 : -1.0 + 2.0 * i / (voices_ - 1);
        panL_[k] = 0.5f - 0.5f * static_cast<float>(position_[k]) * width;
        phase_[k] = kStartPhase[k];
    }
    crushLevels_ = crush > 0 ? (1 << (16 - std::min<int>(crush, 15))) : 0;

    env_.start(env, rate_);
    gain_ = gain;
    gainTarget_ = gain;
    gainStep_ = 0.0f;
    fade_ = 1.0f;
    fadeStep_ = 0.0f;

    shaper_.start(voice, rate_, beatFrames, true);
    shaperPitch_ = shaper_.pitchSemitones();
    tick16_ = 0;
    updateIncrement();
    updateRatios(detune01_);
}

void SharkVoice::updateIncrement() noexcept
{
    increment_ = std::clamp(noteHz(noteSemitones_ + pitchOffset_ + shaperPitch_) / static_cast<double>(rate_), 1e-6, 0.48);
}

void SharkVoice::updateRatios(double detune01) noexcept
{
    detune01 = std::clamp(detune01, 0.0, 1.0);
    if (detune01 == detuneNow_) {
        return;
    }
    detuneNow_ = detune01;
    const double semis = sharkDetuneSemitones(detune01);
    for (int i = 0; i < voices_; ++i) {
        const auto k = static_cast<std::size_t>(i);
        ratio_[k] = std::pow(2.0, position_[k] * semis / 12.0);
    }
}

void SharkVoice::release(float seconds) noexcept
{
    if (!active_) {
        return;
    }
    if (env_.ownsRelease()) {
        env_.release();
        return;
    }
    if (fadeStep_ > 0.0f) {
        return;
    }
    env_.release(); // the envelope holds the level it reached while the fade runs
    const float frames = std::max(1.0f, seconds * static_cast<float>(rate_));
    fadeStep_ = fade_ / frames;
}

void SharkVoice::setGain(float gain) noexcept
{
    gainTarget_ = gain;
    const float frames = std::max(1.0f, kGainGlideSeconds * static_cast<float>(rate_));
    gainStep_ = std::fabs(gainTarget_ - gain_) / frames;
}

void SharkVoice::setPitch(double semitones) noexcept
{
    pitchOffset_ = semitones;
    updateIncrement();
}

void SharkVoice::setNote(std::uint8_t note) noexcept
{
    noteSemitones_ = static_cast<double>(note) + fine_;
    updateIncrement();
}

void SharkVoice::render(float* out, int frames) noexcept
{
    if (!active_ || frames <= 0) {
        return;
    }
    const float crushHalf = crushLevels_ > 0 ? static_cast<float>(crushLevels_ / 2) : 0.0f;
    for (int i = 0; i < frames; ++i) {
        if (gain_ < gainTarget_) {
            gain_ = std::min(gain_ + gainStep_, gainTarget_);
        } else if (gain_ > gainTarget_) {
            gain_ = std::max(gain_ - gainStep_, gainTarget_);
        }
        if (shaper_.active()) {
            shaper_.tick();
            if ((tick16_++ & 15u) == 0) { // every 16th frame of the note, whatever the render calls
                if (shaper_.pitchSemitones() != shaperPitch_) {
                    shaperPitch_ = shaper_.pitchSemitones();
                    updateIncrement();
                }
                updateRatios(detune01_ + shaper_.timbre()); // an LFO on TIMBRE moves DETUNE
            }
        }
        const float envLevel = env_.next();
        float l = 0.0f;
        float r = 0.0f;
        for (int v = 0; v < voices_; ++v) {
            const auto k = static_cast<std::size_t>(v);
            const double dt = std::min(increment_ * ratio_[k], 0.48);
            const float g = position_[k] == 0.0 ? 1.0f : sideGain_;
            const float s = blepSaw(phase_[k], dt) * g;
            l += s * panL_[k];
            r += s * (1.0f - panL_[k]);
            phase_[k] += dt;
            if (phase_[k] >= 1.0) {
                phase_[k] -= 1.0;
            }
        }
        l *= norm_;
        r *= norm_;
        if (crushLevels_ == 2) {
            l = l >= 0.0f ? 0.5f : -0.5f; // CRUSH F: two levels, the sign (decision 0053)
            r = r >= 0.0f ? 0.5f : -0.5f;
        } else if (crushLevels_ > 0) {
            l = std::clamp(std::round(l * crushHalf) / crushHalf, -1.0f, 1.0f);
            r = std::clamp(std::round(r * crushHalf) / crushHalf, -1.0f, 1.0f);
        }
        const float amp = kLevel * gain_ * envLevel * fade_;
        l *= amp;
        r *= amp;
        shaper_.process(l, r, envLevel);
        out[2 * i] += l;
        out[2 * i + 1] += r;
        if (env_.finished()) {
            active_ = false;
            return;
        }
        if (fadeStep_ > 0.0f) {
            fade_ -= fadeStep_;
            if (fade_ <= 0.0f) {
                active_ = false;
                return;
            }
        }
    }
}

float SharkVoice::previewSample(const model::SharkParams& p, double phase) noexcept
{
    // The saws over one cycle of the note, their detune exaggerated so the beating shows.
    const int n = sharkVoices(p);
    const double semis = sharkDetuneSemitones(p.detune / 255.0);
    const float side = static_cast<float>(p.mix) / 255.0f;
    float sum = 0.0f;
    for (int i = 0; i < n; ++i) {
        const double pos = n == 1 ? 0.0 : -1.0 + 2.0 * i / (n - 1);
        const double ratio = std::pow(2.0, pos * semis * 4.0 / 12.0);
        const double ph = std::fmod(phase * ratio + kStartPhase[static_cast<std::size_t>(i)], 1.0);
        sum += static_cast<float>(2.0 * ph - 1.0) * (pos == 0.0 ? 1.0f : side);
    }
    return std::clamp(sum / (1.0f + 0.5f * static_cast<float>(n - 1) * side), -1.0f, 1.0f);
}

} // namespace tracker::engine
