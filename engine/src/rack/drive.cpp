#include "tracker/engine/rack/drive.hpp"

#include "tracker/engine/rack/effect_info.hpp"

#include <algorithm>
#include <cmath>

namespace tracker::engine {

namespace {

constexpr float kTwoPi = 6.2831853f;

float target(int index, std::uint8_t v) noexcept
{
    const ParamInfo& p = effectInfo(model::EffectType::Drive).params[static_cast<std::size_t>(index)];
    const float x = paramValue(p, v);
    switch (index) {
    case 0:
    case 3: return decibelsToGain(x);
    case 2: return x / 100.0f;
    default: return x; // tone, in Hz
    }
}

} // namespace

void Drive::reset(int rate, const std::uint8_t* params) noexcept
{
    rate_ = std::max(1, rate);
    for (Smoothed* s : {&gain_, &toneHz_, &mix_, &output_}) {
        s->setRate(rate_);
    }
    lowpass_ = {};
    for (int i = 0; i < 4; ++i) {
        setParam(i, params[i], true);
    }
}

void Drive::setParam(int index, std::uint8_t value, bool snap) noexcept
{
    Smoothed* s = index == 0 ? &gain_ : index == 1 ? &toneHz_ : index == 2 ? &mix_ : index == 3 ? &output_ : nullptr;
    if (s == nullptr) {
        return;
    }
    const float v = target(index, value);
    snap ? s->snap(v) : s->set(v);
}

void Drive::process(float* stereo, int frames) noexcept
{
    float coef = 1.0f - std::exp(-kTwoPi * toneHz_.value() / static_cast<float>(rate_));
    for (int i = 0; i < frames; ++i) {
        const float gain = gain_.next();
        const float mix = mix_.next();
        const float out = output_.next();
        toneHz_.next();
        if ((i & 31) == 0) { // the tone's coefficient follows its glide every 32 frames
            coef = 1.0f - std::exp(-kTwoPi * std::min(toneHz_.value(), 0.45f * static_cast<float>(rate_)) /
                                   static_cast<float>(rate_));
        }
        for (int c = 0; c < 2; ++c) {
            const float dry = stereo[2 * i + c];
            const float shaped = std::tanh(dry * gain);
            lowpass_[static_cast<std::size_t>(c)] += coef * (shaped - lowpass_[static_cast<std::size_t>(c)]);
            stereo[2 * i + c] = (dry * (1.0f - mix) + lowpass_[static_cast<std::size_t>(c)] * mix) * out;
        }
    }
}

} // namespace tracker::engine
