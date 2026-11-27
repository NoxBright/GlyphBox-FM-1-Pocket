#include "tracker/engine/synth/voice_shaper.hpp"

#include "tracker/engine/rack/effect_info.hpp"

#include <algorithm>
#include <cmath>

namespace tracker::engine {

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;
constexpr int kCoefEvery = 16;          // frames between filter coefficient updates
constexpr float kEnvOctaves = 6.0f;      // ENV at +-127: the cutoff moves +-6 octaves at full level
constexpr float kLfoCutoffOctaves = 4.0f;
constexpr float kLfoPitchSemitones = 12.0f;

} // namespace

void VoiceShaper::start(const model::VoiceSettings* settings, int rate, double beatFrames, bool timbreTarget) noexcept
{
    on_ = false;
    pitchNow_ = 0.0;
    timbreNow_ = 0.0f;
    if (settings == nullptr || settings->plain()) {
        return;
    }
    s_ = *settings;
    rate_ = std::max(1, rate);

    filterOn_ = s_.filter > 0 && s_.filter < static_cast<std::uint8_t>(model::VoiceFilter::Count);
    baseOctaves_ = static_cast<float>(s_.cutoff()) / 255.0f * std::log2(1000.0f); // 20 Hz .. 20 kHz
    k_ = 2.0f - 1.9f * static_cast<float>(s_.resonance) / 255.0f;
    ic1_ = {};
    ic2_ = {};
    coefCountdown_ = 0;

    target_ = s_.lfoTarget < static_cast<std::uint8_t>(model::LfoTarget::Count) ? static_cast<model::LfoTarget>(s_.lfoTarget)
                                                                                  : model::LfoTarget::Off;
    if (target_ == model::LfoTarget::Timbre && !timbreTarget) {
        target_ = model::LfoTarget::Off;
    }
    depth_ = static_cast<float>(s_.lfoDepth) / 255.0f;
    if (depth_ <= 0.0f) {
        target_ = model::LfoTarget::Off;
    }
    double hz = 0.05 * std::pow(600.0, static_cast<double>(s_.lfoRate) / 255.0); // 0.05 .. 30 Hz
    if (s_.lfoSync != 0) {
        const int i = std::clamp(static_cast<int>(std::lround(s_.lfoRate * (kTremoloRates - 1) / 255.0)), 0, kTremoloRates - 1);
        hz = static_cast<double>(rate_) / (static_cast<double>(kTremoloBeats[static_cast<std::size_t>(i)]) * std::max(1.0, beatFrames));
    }
    lfoStep_ = hz / rate_;
    lfoPhase_ = 0.0;
    held_ = 0.0f;
    lfoNow_ = 0.0f;

    pitchEnv_ = std::clamp(static_cast<double>(s_.pitchAmount), -48.0, 48.0);
    const double x = static_cast<double>(s_.pitchTime) / 255.0;
    const double tau = 0.005 + x * x * 2.0; // 5 ms .. 2 s
    pitchMul_ = std::exp(-1.0 / (tau * rate_));

    on_ = filterOn_ || target_ != model::LfoTarget::Off || pitchEnv_ != 0.0 || s_.pan != 0;
    pitchNow_ = pitchEnv_; // the first sample's pitch, for the increment set at the start
}

float VoiceShaper::lfoValue() noexcept
{
    const float p = static_cast<float>(lfoPhase_);
    switch (static_cast<model::LfoShape>(s_.lfoShape)) {
    case model::LfoShape::Triangle: return p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
    case model::LfoShape::Square: return p < 0.5f ? 1.0f : -1.0f;
    case model::LfoShape::Saw: return 1.0f - 2.0f * p; // falling, from the top
    case model::LfoShape::Random: return held_;
    default: return std::sin(kTwoPi * p);
    }
}

void VoiceShaper::tick() noexcept
{
    double pitch = 0.0;
    if (pitchEnv_ != 0.0) {
        pitch = pitchEnv_;
        pitchEnv_ *= pitchMul_;
        if (std::fabs(pitchEnv_) < 1.0e-4) {
            pitchEnv_ = 0.0;
        }
    }
    timbreNow_ = 0.0f;
    if (target_ != model::LfoTarget::Off) {
        lfoNow_ = lfoValue();
        lfoPhase_ += lfoStep_;
        if (lfoPhase_ >= 1.0) {
            lfoPhase_ -= std::floor(lfoPhase_);
            rng_ ^= rng_ << 13;
            rng_ ^= rng_ >> 17;
            rng_ ^= rng_ << 5;
            held_ = static_cast<float>(rng_ >> 8) / 8388608.0f - 1.0f; // RANDOM: a new value each cycle
        }
        if (target_ == model::LfoTarget::Pitch) {
            pitch += static_cast<double>(lfoNow_ * kLfoPitchSemitones * depth_ * depth_); // fine at small depths
        } else if (target_ == model::LfoTarget::Timbre) {
            timbreNow_ = 0.5f * depth_ * lfoNow_;
        }
    }
    pitchNow_ = pitch;
}

void VoiceShaper::updateFilter(float envLevel) noexcept
{
    float octaves = baseOctaves_ + static_cast<float>(s_.filterEnv) / 127.0f * kEnvOctaves * envLevel;
    if (target_ == model::LfoTarget::Cutoff) {
        octaves += lfoNow_ * kLfoCutoffOctaves * depth_;
    }
    const float hz = std::min(20.0f * std::exp2(std::max(0.0f, octaves)), 0.45f * static_cast<float>(rate_));
    const float g = std::tan(kPi * hz / static_cast<float>(rate_));
    a1_ = 1.0f / (1.0f + g * (g + k_));
    a2_ = g * a1_;
    a3_ = g * a2_;
}

void VoiceShaper::process(float& l, float& r, float envLevel) noexcept
{
    if (!on_) {
        return;
    }
    if (filterOn_) {
        if (--coefCountdown_ <= 0) {
            updateFilter(envLevel);
            coefCountdown_ = kCoefEvery;
        }
        float* io[2] = {&l, &r};
        for (std::size_t c = 0; c < 2; ++c) {
            const float x = *io[c];
            const float v3 = x - ic2_[c];
            const float v1 = a1_ * ic1_[c] + a2_ * v3;
            const float v2 = ic2_[c] + a2_ * ic1_[c] + a3_ * v3;
            ic1_[c] = 2.0f * v1 - ic1_[c];
            ic2_[c] = 2.0f * v2 - ic2_[c];
            switch (static_cast<model::VoiceFilter>(s_.filter)) {
            case model::VoiceFilter::High: *io[c] = x - k_ * v1 - v2; break;
            case model::VoiceFilter::Band: *io[c] = v1; break;
            default: *io[c] = v2; break; // LOW
            }
        }
    }
    if (target_ == model::LfoTarget::Level) {
        const float g = 1.0f - depth_ * (0.5f - 0.5f * lfoNow_); // full at the LFO's top
        l *= g;
        r *= g;
    }
    float pan = static_cast<float>(s_.pan) / 127.0f;
    if (target_ == model::LfoTarget::Pan) {
        pan += lfoNow_ * depth_;
    }
    if (pan != 0.0f) {
        pan = std::clamp(pan, -1.0f, 1.0f);
        if (pan > 0.0f) {
            l *= 1.0f - pan;
        } else {
            r *= 1.0f + pan;
        }
    }
}

} // namespace tracker::engine
