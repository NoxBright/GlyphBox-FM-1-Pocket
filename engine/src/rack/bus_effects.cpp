#include "tracker/engine/rack/bus_effects.hpp"

#include "tracker/engine/rack/effect_info.hpp"

#include <algorithm>
#include <cmath>

namespace tracker::engine {

namespace {

constexpr float kTwoPi = 6.2831853f;
constexpr int kMaxRate = 192000;

float mixerValue(int slot, int index, std::uint8_t v) noexcept
{
    return paramValue(mixerInfo(slot).params[static_cast<std::size_t>(index)], v);
}

void apply(Smoothed& s, float v, bool snap) noexcept { snap ? s.snap(v) : s.set(v); }

float onePole(float hz, int rate) noexcept
{
    return 1.0f - std::exp(-kTwoPi * std::min(hz, 0.45f * static_cast<float>(rate)) / static_cast<float>(rate));
}

} // namespace

// --- Send A: delay ------------------------------------------------------------------------

BusDelay::BusDelay() : line_(static_cast<std::size_t>(kMaxRate + 8)) {}

void BusDelay::reset(int rate, const std::uint8_t* params) noexcept
{
    rate_ = std::max(1, rate);
    for (Smoothed* s : {&timeMs_, &feedback_, &toneHz_}) {
        s->setRate(rate_);
    }
    lowpass_ = {};
    line_.setLength(static_cast<std::size_t>(rate_ + 8));
    for (int i = 0; i < 3; ++i) {
        setParam(i, params[i], true);
    }
}

void BusDelay::setParam(int index, std::uint8_t v, bool snap) noexcept
{
    const float x = mixerValue(model::kBusA, index, v);
    switch (index) {
    case 0: apply(timeMs_, x, snap); break;
    case 1: apply(feedback_, x / 100.0f, snap); break;
    case 2: apply(toneHz_, x, snap); break;
    default: break; // RETURN is applied by the engine
    }
}

void BusDelay::process(float* stereo, int frames) noexcept
{
    const float msToFrames = static_cast<float>(rate_) / 1000.0f;
    float coef = onePole(toneHz_.value(), rate_);
    for (int i = 0; i < frames; ++i) {
        const float d = timeMs_.next() * msToFrames;
        const float fb = feedback_.next();
        toneHz_.next();
        if ((i & 31) == 0) {
            coef = onePole(toneHz_.value(), rate_);
        }
        float wet[2];
        for (int c = 0; c < 2; ++c) {
            wet[c] = line_.read(c, d);
            lowpass_[static_cast<std::size_t>(c)] += coef * (wet[c] - lowpass_[static_cast<std::size_t>(c)]);
        }
        line_.write(stereo[2 * i] + fb * lowpass_[0], stereo[2 * i + 1] + fb * lowpass_[1]);
        stereo[2 * i] = wet[0];
        stereo[2 * i + 1] = wet[1];
    }
}

// --- Send B: reverb -----------------------------------------------------------------------

namespace {

constexpr int kDampRate = 48000; // the rate DAMP's coefficient is tuned at

// Freeverb's tunings, in samples at 44.1 kHz.
constexpr int kCombTuning[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
constexpr int kAllpassTuning[4] = {556, 441, 341, 225};
constexpr int kStereoSpread = 23;

std::size_t scaled(int samples, int rate) noexcept
{
    return static_cast<std::size_t>(std::max<long long>(1, static_cast<long long>(samples) * rate / 44100));
}

} // namespace

Reverb::Reverb() : predelay_(static_cast<std::size_t>(kMaxRate / 10 + 8))
{
    for (int c = 0; c < 2; ++c) {
        const int spread = c == 0 ? 0 : kStereoSpread;
        for (int i = 0; i < kCombs; ++i) {
            combs_[static_cast<std::size_t>(c)][static_cast<std::size_t>(i)].data.assign(scaled(kCombTuning[i] + spread, kMaxRate), 0.0f);
        }
        for (int i = 0; i < kAllpasses; ++i) {
            allpasses_[static_cast<std::size_t>(c)][static_cast<std::size_t>(i)].data.assign(scaled(kAllpassTuning[i] + spread, kMaxRate), 0.0f);
        }
    }
}

void Reverb::reset(int rate, const std::uint8_t* params) noexcept
{
    rate_ = std::max(1, rate);
    for (Smoothed* s : {&size_, &damp_, &predelayMs_}) {
        s->setRate(rate_);
    }
    for (int c = 0; c < 2; ++c) {
        const int spread = c == 0 ? 0 : kStereoSpread;
        for (int i = 0; i < kCombs; ++i) {
            Line& l = combs_[static_cast<std::size_t>(c)][static_cast<std::size_t>(i)];
            std::fill(l.data.begin(), l.data.end(), 0.0f);
            l.size = std::min(l.data.size(), scaled(kCombTuning[i] + spread, rate_));
            l.pos = 0;
            l.store = 0.0f;
        }
        for (int i = 0; i < kAllpasses; ++i) {
            Line& l = allpasses_[static_cast<std::size_t>(c)][static_cast<std::size_t>(i)];
            std::fill(l.data.begin(), l.data.end(), 0.0f);
            l.size = std::min(l.data.size(), scaled(kAllpassTuning[i] + spread, rate_));
            l.pos = 0;
        }
    }
    predelay_.clear();
    for (int i = 0; i < 3; ++i) {
        setParam(i, params[i], true);
    }
}

void Reverb::setParam(int index, std::uint8_t v, bool snap) noexcept
{
    const float x = mixerValue(model::kBusB, index, v);
    switch (index) {
    case 0: apply(size_, x / 100.0f, snap); break;
    case 1: apply(damp_, x / 100.0f, snap); break;
    case 2: apply(predelayMs_, x, snap); break;
    default: break; // RETURN is applied by the engine
    }
}

void Reverb::process(float* stereo, int frames) noexcept
{
    constexpr float kInputGain = 0.015f;
    const float msToFrames = static_cast<float>(rate_) / 1000.0f;
    // DAMP is a one-pole lowpass in each comb, tuned at 48 kHz. Its coefficient is per
    // sample, so at another rate it is raised to 48000 / rate: the same cutoff in Hz, so
    // the tail is as dark at 96 or 192 kHz. At 48 kHz nothing changes.
    const bool rescale = rate_ != kDampRate;
    const double exponent = static_cast<double>(kDampRate) / rate_;
    float rescaled = 0.0f;
    for (int i = 0; i < frames; ++i) {
        const float feedback = 0.7f + 0.28f * size_.next(); // Freeverb's room size scale
        float damp = 0.4f * damp_.next();
        if (rescale) {
            if ((i & 31) == 0) {
                rescaled = damp > 0.0f ? static_cast<float>(std::pow(static_cast<double>(damp), exponent)) : 0.0f;
            }
            damp = rescaled;
        }
        const float pre = predelayMs_.next() * msToFrames;
        // Under one frame the line cannot read: blend the input with the one-frame read, so a
        // glide through 1 frame is smooth instead of a step.
        float inL = stereo[2 * i];
        float inR = stereo[2 * i + 1];
        if (pre >= 1.0f) {
            inL = predelay_.read(0, pre);
            inR = predelay_.read(1, pre);
        } else if (pre > 0.0f) {
            inL += (predelay_.read(0, 1.0f) - inL) * pre;
            inR += (predelay_.read(1, 1.0f) - inR) * pre;
        }
        predelay_.write(stereo[2 * i], stereo[2 * i + 1]);
        const float input = (inL + inR) * kInputGain;
        for (int c = 0; c < 2; ++c) {
            float out = 0.0f;
            for (Line& comb : combs_[static_cast<std::size_t>(c)]) {
                const float y = comb.data[comb.pos];
                comb.store = y * (1.0f - damp) + comb.store * damp;
                if (std::fabs(comb.store) < 1e-20f) {
                    comb.store = 0.0f; // no denormals in a decaying tail
                }
                comb.data[comb.pos] = input + comb.store * feedback;
                comb.pos = comb.pos + 1 == comb.size ? 0 : comb.pos + 1;
                out += y;
            }
            for (Line& ap : allpasses_[static_cast<std::size_t>(c)]) {
                const float buffered = ap.data[ap.pos];
                const float next = out + buffered * 0.5f;
                ap.data[ap.pos] = std::fabs(next) < 1e-20f ? 0.0f : next;
                ap.pos = ap.pos + 1 == ap.size ? 0 : ap.pos + 1;
                out = buffered - out;
            }
            stereo[2 * i + c] = out;
        }
    }
}

// --- Master limiter -----------------------------------------------------------------------

void Limiter::reset(int rate) noexcept
{
    rate_ = std::max(1, rate);
    drive_.setRate(rate_);
    ceiling_.setRate(rate_);
    drive_.snap(1.0f);
    ceiling_.snap(1.0f);
    gain_ = 1.0f;
}

void Limiter::set(float driveDb, float ceilingDb, float releaseMs, bool snap) noexcept
{
    const float drive = driveDb == 0.0f ? 1.0f : decibelsToGain(driveDb);
    const float ceiling = ceilingDb == 0.0f ? 1.0f : decibelsToGain(ceilingDb);
    if (snap) {
        drive_.snap(drive);
        ceiling_.snap(ceiling);
    } else {
        drive_.set(drive);
        ceiling_.set(ceiling);
    }
    release_ = std::exp(-1.0f / std::max(1.0f, releaseMs * 0.001f * static_cast<float>(rate_)));
}

void Limiter::process(float* stereo, int frames) noexcept
{
    for (int i = 0; i < frames; ++i) {
        float l = stereo[2 * i];
        float r = stereo[2 * i + 1];
        const float drive = drive_.next();
        const float ceiling = ceiling_.next();
        if (drive != 1.0f) {
            l *= drive;
            r *= drive;
        }
        // The last stage before the speakers and the WAV: a NaN or infinity from anywhere (the
        // drive included) becomes silence here, not a NaN gain that would stick.
        if (!std::isfinite(l)) {
            l = 0.0f;
        }
        if (!std::isfinite(r)) {
            r = 0.0f;
        }
        const float peak = std::max(std::fabs(l), std::fabs(r));
        const float target = peak > ceiling ? ceiling / peak : 1.0f;
        if (target < gain_) {
            gain_ = target; // instant: the ceiling holds
        } else if (gain_ < 1.0f) {
            gain_ = std::min(1.0f, target - (target - gain_) * release_);
        }
        if (gain_ != 1.0f) {
            l *= gain_;
            r *= gain_;
        }
        stereo[2 * i] = l;
        stereo[2 * i + 1] = r;
    }
}

float Limiter::gainReductionDb() const noexcept { return gain_ >= 1.0f ? 0.0f : -20.0f * std::log10(gain_); }

} // namespace tracker::engine
