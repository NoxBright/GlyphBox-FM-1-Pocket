#include "tracker/engine/rack/effects.hpp"

#include "tracker/engine/rack/effect_info.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace tracker::engine {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kTwoPi = 6.2831853f;
constexpr int kMaxRate = 192000;

float value(model::EffectType t, int index, std::uint8_t v) noexcept
{
    return paramValue(effectInfo(t).params[static_cast<std::size_t>(index)], v);
}

void apply(Smoothed& s, float v, bool snap) noexcept { snap ? s.snap(v) : s.set(v); }

float onePole(float hz, int rate) noexcept
{
    return 1.0f - std::exp(-kTwoPi * std::min(hz, 0.45f * static_cast<float>(rate)) / static_cast<float>(rate));
}

} // namespace

// --- Filter --------------------------------------------------------------------------

void Filter::reset(int rate, const std::uint8_t* params) noexcept
{
    rate_ = std::max(1, rate);
    octaves_.setRate(rate_);
    resonance_.setRate(rate_);
    ic1_ = {};
    ic2_ = {};
    cachedOctaves_ = std::numeric_limits<float>::quiet_NaN(); // the rate may have changed
    cachedResonance_ = std::numeric_limits<float>::quiet_NaN();
    for (int i = 0; i < 3; ++i) {
        setParam(i, params[i], true);
    }
}

void Filter::setParam(int index, std::uint8_t v, bool snap) noexcept
{
    const float x = value(model::EffectType::Filter, index, v);
    switch (index) {
    case 0: {
        // A new mode fades in over 5 ms from the old one (an FX command while it plays would
        // otherwise jump between two different outputs in one sample: a click).
        const int next = static_cast<int>(x);
        if (snap) {
            fadeLeft_ = 0;
        } else if (next != mode_) {
            fromMode_ = mode_;
            fadeLength_ = std::max(1, rate_ / 200);
            fadeLeft_ = fadeLength_;
        }
        mode_ = next;
        break;
    }
    case 1: apply(octaves_, std::log2(x), snap); break;
    case 2: apply(resonance_, x / 100.0f, snap); break;
    default: break;
    }
}

void Filter::process(float* stereo, int frames) noexcept
{
    const float nyquistSafe = 0.45f * static_cast<float>(rate_);
    for (int i = 0; i < frames; ++i) {
        const float octaves = octaves_.next();
        const float resonance = resonance_.next();
        // The coefficients follow every sample of a glide, and are reused while nothing moves (M5.2):
        // exp2 and tan were most of the filter's cost.
        if (octaves != cachedOctaves_ || resonance != cachedResonance_) {
            cachedOctaves_ = octaves;
            cachedResonance_ = resonance;
            const float hz = std::min(std::exp2(octaves), nyquistSafe);
            k_ = 2.0f - 1.9f * resonance; // damping: 2 (none) .. 0.1 (+20 dB peak)
            const float g = std::tan(kPi * hz / static_cast<float>(rate_));
            a1_ = 1.0f / (1.0f + g * (g + k_));
            a2_ = g * a1_;
            a3_ = g * a2_;
        }
        const float k = k_;
        const float a1 = a1_;
        const float a2 = a2_;
        const float a3 = a3_;
        const float old = fadeLeft_ > 0 ? static_cast<float>(fadeLeft_) / static_cast<float>(fadeLength_) : 0.0f;
        if (fadeLeft_ > 0) {
            --fadeLeft_;
        }
        for (int c = 0; c < 2; ++c) {
            const float x = stereo[2 * i + c];
            float& s1 = ic1_[static_cast<std::size_t>(c)];
            float& s2 = ic2_[static_cast<std::size_t>(c)];
            const float v3 = x - s2;
            const float v1 = a1 * s1 + a2 * v3;
            const float v2 = s2 + a2 * s1 + a3 * v3;
            s1 = 2.0f * v1 - s1;
            s2 = 2.0f * v2 - s2;
            const auto output = [&](int mode) { return mode == 0 ? v2 : mode == 1 ? x - k * v1 - v2 : k * v1; }; // low, high, band
            const float now = output(mode_);
            stereo[2 * i + c] = old > 0.0f ? now + (output(fromMode_) - now) * old : now;
        }
    }
}

// --- Bit crush ---------------------------------------------------------------------------

namespace {
// The top of BitCrush RATE, a hair under 48 kHz for rounding in the curve.
constexpr float kTopHoldHz = 47999.0f;
} // namespace

void BitCrush::reset(int rate, const std::uint8_t* params) noexcept
{
    rate_ = std::max(1, rate);
    holdHz_.setRate(rate_);
    mix_.setRate(rate_);
    phase_ = 1.0;
    held_ = {};
    for (int i = 0; i < 3; ++i) {
        setParam(i, params[i], true);
    }
}

void BitCrush::setParam(int index, std::uint8_t v, bool snap) noexcept
{
    const float x = value(model::EffectType::BitCrush, index, v);
    switch (index) {
    case 0: bits_ = std::clamp(static_cast<int>(x), 1, 16); break; // steps on purpose: no glide
    case 1: apply(holdHz_, x, snap); break;
    case 2: apply(mix_, x / 100.0f, snap); break;
    default: break;
    }
}

void BitCrush::process(float* stereo, int frames) noexcept
{
    const float half = static_cast<float>(1 << (bits_ - 1));
    for (int i = 0; i < frames; ++i) {
        const float mix = mix_.next();
        // RATE's top (48 kHz, the default) means no rate reduction: every sample, also
        // when the engine runs faster than 48 kHz.
        const float hz = holdHz_.next();
        phase_ += hz >= kTopHoldHz ? 1.0 : static_cast<double>(hz) / rate_;
        const bool take = phase_ >= 1.0;
        if (take) {
            phase_ -= std::floor(phase_);
        }
        for (int c = 0; c < 2; ++c) {
            const float dry = stereo[2 * i + c];
            if (take) {
                held_[static_cast<std::size_t>(c)] = dry;
            }
            // 1 bit is two levels, the sign (decision 0051): rounding would give -1, 0 and +1
            // and silence everything under half scale. Deeper settings round as before.
            // Silence (under -100 dB) stays silence: the sign of nothing would be a constant
            // +0.5, a DC offset in the mix, the sends and exports while the track is quiet.
            const float h = held_[static_cast<std::size_t>(c)];
            const float wet = bits_ == 1 ? (std::fabs(h) < 1e-5f ? 0.0f : h > 0.0f ? 0.5f : -0.5f) : std::round(h * half) / half;
            stereo[2 * i + c] = dry * (1.0f - mix) + wet * mix; // exact at 0 % and 100 %
        }
    }
}

// --- EQ -----------------------------------------------------------------------------------

float Eq::Biquad::run(float x, int c) noexcept
{
    const auto ch = static_cast<std::size_t>(c);
    const float y = b0 * x + z1[ch];
    z1[ch] = b1 * x - a1 * y + z2[ch];
    z2[ch] = b2 * x - a2 * y;
    return y;
}

void Eq::design() noexcept
{
    // Robert Bristow-Johnson's cookbook: low shelf 200 Hz, peak (Q 0.9), high shelf 5 kHz.
    const float r = static_cast<float>(rate_);
    auto shelf = [&](Biquad& q, float hz, float db, bool high) {
        const float A = std::pow(10.0f, db / 40.0f);
        const float w = kTwoPi * std::min(hz, 0.45f * r) / r;
        const float cw = std::cos(w);
        const float alpha = std::sin(w) / 2.0f * std::sqrt(2.0f); // S = 1
        const float sa = 2.0f * std::sqrt(A) * alpha;
        const float s = high ? -1.0f : 1.0f;
        const float b0 = A * ((A + 1) - s * (A - 1) * cw + sa);
        const float b1 = s * 2 * A * ((A - 1) - s * (A + 1) * cw);
        const float b2 = A * ((A + 1) - s * (A - 1) * cw - sa);
        const float a0 = (A + 1) + s * (A - 1) * cw + sa;
        const float a1 = -s * 2 * ((A - 1) + s * (A + 1) * cw);
        const float a2 = (A + 1) + s * (A - 1) * cw - sa;
        q.b0 = b0 / a0;
        q.b1 = b1 / a0;
        q.b2 = b2 / a0;
        q.a1 = a1 / a0;
        q.a2 = a2 / a0;
    };
    shelf(bands_[0], 200.0f, low_.value(), false);
    {
        Biquad& q = bands_[1];
        const float A = std::pow(10.0f, mid_.value() / 40.0f);
        const float w = kTwoPi * std::min(std::exp2(midOctaves_.value()), 0.45f * r) / r;
        const float alpha = std::sin(w) / (2.0f * 0.9f);
        const float a0 = 1 + alpha / A;
        q.b0 = (1 + alpha * A) / a0;
        q.b1 = -2 * std::cos(w) / a0;
        q.b2 = (1 - alpha * A) / a0;
        q.a1 = q.b1;
        q.a2 = (1 - alpha / A) / a0;
    }
    shelf(bands_[2], 5000.0f, high_.value(), true);
}

void Eq::reset(int rate, const std::uint8_t* params) noexcept
{
    rate_ = std::max(1, rate);
    for (Smoothed* s : {&low_, &mid_, &midOctaves_, &high_}) {
        s->setRate(rate_);
    }
    for (Biquad& b : bands_) {
        b.z1 = {};
        b.z2 = {};
    }
    for (int i = 0; i < 4; ++i) {
        setParam(i, params[i], true);
    }
    design();
}

void Eq::setParam(int index, std::uint8_t v, bool snap) noexcept
{
    const float x = value(model::EffectType::Eq, index, v);
    switch (index) {
    case 0: apply(low_, x, snap); break;
    case 1: apply(mid_, x, snap); break;
    case 2: apply(midOctaves_, std::log2(x), snap); break;
    case 3: apply(high_, x, snap); break;
    default: break;
    }
    if (snap) {
        design();
    }
}

void Eq::process(float* stereo, int frames) noexcept
{
    for (int i = 0; i < frames; ++i) {
        bool moving = false;
        bool arrived = true;
        for (Smoothed* s : {&low_, &mid_, &midOctaves_, &high_}) {
            moving = (s->value() != s->target()) || moving;
            s->next();
            arrived = arrived && s->value() == s->target();
        }
        if (moving && ((i & 7) == 0 || arrived)) {
            design(); // follow the glides every 8 frames, and land exactly on their end (M5.B3)
        }
        for (int c = 0; c < 2; ++c) {
            float x = stereo[2 * i + c];
            for (Biquad& b : bands_) {
                x = b.run(x, c);
            }
            stereo[2 * i + c] = x;
        }
    }
}

// --- Compressor -------------------------------------------------------------------------

void Compressor::reset(int rate, const std::uint8_t* params) noexcept
{
    rate_ = std::max(1, rate);
    threshold_.setRate(rate_);
    ratio_.setRate(rate_);
    makeup_.setRate(rate_);
    envelopeDb_ = -120.0f;
    reduction_ = 0.0f;
    for (int i = 0; i < 5; ++i) {
        setParam(i, params[i], true);
    }
}

void Compressor::setParam(int index, std::uint8_t v, bool snap) noexcept
{
    const float x = value(model::EffectType::Compressor, index, v);
    const auto coef = [&](float ms) { return std::exp(-1.0f / std::max(1.0f, ms * 0.001f * static_cast<float>(rate_))); };
    switch (index) {
    case 0: apply(threshold_, x, snap); break;
    case 1: apply(ratio_, x, snap); break;
    case 2: attackCoef_ = coef(x); break;
    case 3: releaseCoef_ = coef(x); break;
    case 4: apply(makeup_, x, snap); break;
    default: break;
    }
}

void Compressor::process(float* stereo, int frames) noexcept
{
    constexpr float kKnee = 6.0f;
    for (int i = 0; i < frames; ++i) {
        const float threshold = threshold_.next();
        const float ratio = ratio_.next();
        const float makeup = makeup_.next();
        const float peak = std::max(std::fabs(stereo[2 * i]), std::fabs(stereo[2 * i + 1]));
        const float level = 20.0f * std::log10(std::max(peak, 1e-6f));
        const float c = level > envelopeDb_ ? attackCoef_ : releaseCoef_;
        envelopeDb_ = c * envelopeDb_ + (1.0f - c) * level;
        const float over = envelopeDb_ - threshold;
        const float slope = 1.0f / ratio - 1.0f;
        float gr = 0.0f;
        if (2.0f * over > kKnee) {
            gr = slope * over;
        } else if (2.0f * over > -kKnee) {
            const float t = over + kKnee / 2.0f;
            gr = slope * t * t / (2.0f * kKnee);
        }
        reduction_ = -gr;
        const float g = std::pow(10.0f, (gr + makeup) / 20.0f);
        stereo[2 * i] *= g;
        stereo[2 * i + 1] *= g;
    }
}

// --- Duck (decision 0064) ------------------------------------------------------------------

void Duck::reset(int rate, const std::uint8_t* params) noexcept
{
    rate_ = std::max(1, rate);
    amount_.setRate(rate_);
    threshold_.setRate(rate_);
    envelope_ = 0.0f;
    reduction_ = 0.0f;
    key_ = nullptr;
    for (int i = 0; i < 5; ++i) {
        setParam(i, params[i], true);
    }
}

void Duck::setParam(int index, std::uint8_t v, bool snap) noexcept
{
    const float x = value(model::EffectType::Duck, index, v);
    const auto coef = [&](float ms) { return std::exp(-1.0f / std::max(1.0f, ms * 0.001f * static_cast<float>(rate_))); };
    switch (index) {
    case 0: source_ = std::clamp(static_cast<int>(x) - 1, 0, model::kTrackCount - 1); break;
    case 1: apply(amount_, x / 100.0f, snap); break;
    case 2: apply(threshold_, decibelsToGain(x), snap); break;
    case 3: attackCoef_ = coef(x); break;
    case 4: releaseCoef_ = coef(x); break;
    default: break;
    }
}

void Duck::process(float* stereo, int frames) noexcept
{
    for (int i = 0; i < frames; ++i) {
        const float amount = amount_.next();
        const float threshold = threshold_.next();
        const float level = key_ != nullptr ? key_[i] : 0.0f;
        const float c = level > envelope_ ? attackCoef_ : releaseCoef_;
        envelope_ = c * envelope_ + (1.0f - c) * level;
        reduction_ = amount * std::min(1.0f, envelope_ / std::max(threshold, 1e-6f));
        const float g = 1.0f - reduction_;
        stereo[2 * i] *= g;
        stereo[2 * i + 1] *= g;
    }
    key_ = nullptr;
}

// --- Tremolo (decision 0067) --------------------------------------------------------------

namespace {

// The LFO's shape at `p` (0-1), from 0 to 1.
float tremoloShape(int shape, double p) noexcept
{
    switch (shape) {
    case 1: return static_cast<float>(p < 0.5 ? 2.0 * p : 2.0 - 2.0 * p); // triangle
    case 2: return p < 0.5 ? 1.0f : 0.0f;                                   // square
    case 3: return static_cast<float>(1.0 - p);                             // saw, falling
    default: return 0.5f + 0.5f * std::cos(kTwoPi * static_cast<float>(p)); // sine, from the top
    }
}

} // namespace

void Tremolo::reset(int rate, const std::uint8_t* params) noexcept
{
    rate_ = std::max(1, rate);
    depth_.setRate(rate_);
    phase_ = 0.0;
    softCoef_ = std::exp(-1.0f / (0.002f * static_cast<float>(rate_)));
    modeStep_ = 1.0f / (0.005f * static_cast<float>(rate_)); // 5 ms out, 5 ms in
    for (int i = 0; i < 4; ++i) {
        setParam(i, params[i], true);
    }
    soft_ = tremoloShape(shape_, 0.0);
}

void Tremolo::setParam(int index, std::uint8_t v, bool snap) noexcept
{
    const float x = value(model::EffectType::Tremolo, index, v);
    switch (index) {
    case 0:
        pendingMode_ = static_cast<int>(x);
        if (snap) {
            mode_ = pendingMode_;
            modeFade_ = 1.0f;
        }
        break;
    case 1: beats_ = kTremoloBeats[static_cast<std::size_t>(std::clamp(static_cast<int>(x), 0, kTremoloRates - 1))]; break;
    case 2: apply(depth_, x / 100.0f, snap); break;
    case 3: shape_ = static_cast<int>(x); break;
    default: break;
    }
}

void Tremolo::process(float* stereo, int frames) noexcept
{
    const double step = 1.0 / (static_cast<double>(beats_) * beatFrames_);
    for (int i = 0; i < frames; ++i) {
        // A MODE change: the effect fades to nothing, switches, and fades back.
        if (pendingMode_ != mode_) {
            modeFade_ -= modeStep_;
            if (modeFade_ <= 0.0f) {
                modeFade_ = 0.0f;
                mode_ = pendingMode_;
            }
        } else if (modeFade_ < 1.0f) {
            modeFade_ = std::min(1.0f, modeFade_ + modeStep_);
        }
        const float depth = depth_.next() * modeFade_;
        soft_ = softCoef_ * soft_ + (1.0f - softCoef_) * tremoloShape(shape_, phase_);
        phase_ += step;
        phase_ -= std::floor(phase_);
        if (mode_ == 0) {
            const float g = 1.0f - depth * (1.0f - soft_);
            stereo[2 * i] *= g;
            stereo[2 * i + 1] *= g;
        } else {
            const float pan = depth * (2.0f * soft_ - 1.0f); // -1 left .. +1 right
            stereo[2 * i] *= pan > 0.0f ? 1.0f - pan : 1.0f;
            stereo[2 * i + 1] *= pan < 0.0f ? 1.0f + pan : 1.0f;
        }
    }
}

// --- Gate (decision 0067) -----------------------------------------------------------------

void Gate::reset(int rate, const std::uint8_t* params) noexcept
{
    rate_ = std::max(1, rate);
    threshold_.setRate(rate_);
    attackDb_.setRate(rate_);
    sustainDb_.setRate(rate_);
    const auto coef = [&](float ms) { return std::exp(-1.0f / std::max(1.0f, ms * 0.001f * static_cast<float>(rate_))); };
    fastCoefUp_ = coef(0.3f);  // the fast follower catches a sound's start...
    slowCoefUp_ = coef(15.0f); // ...the slow one lags it: the gap between them is the transient
    // The fast follower also falls faster: as a sound decays it drops below the slow one,
    // and the gap is 0 (SUSTAIN) for the body. With one fall time for both, their ratio
    // stayed where the onset left it, and ATTACK shaped the whole decay.
    fastCoefDown_ = coef(25.0f);
    slowCoefDown_ = coef(250.0f);
    openCoef_ = coef(0.5f);
    fast_ = slow_ = 0.0f;
    for (int i = 0; i < 4; ++i) {
        setParam(i, params[i], true);
    }
    gate_ = gateOn_ ? 0.0f : 1.0f; // a gate starts closed: nothing under THRESHOLD gets through
}

void Gate::setParam(int index, std::uint8_t v, bool snap) noexcept
{
    const float x = value(model::EffectType::Gate, index, v);
    switch (index) {
    case 0:
        gateOn_ = v != 0; // 00: the gate stays open
        apply(threshold_, decibelsToGain(x), snap);
        break;
    case 1: apply(attackDb_, x, snap); break;
    case 2: apply(sustainDb_, x, snap); break;
    case 3: releaseCoef_ = std::exp(-1.0f / std::max(1.0f, x * 0.001f * static_cast<float>(rate_))); break;
    default: break;
    }
}

void Gate::process(float* stereo, int frames) noexcept
{
    for (int i = 0; i < frames; ++i) {
        const float threshold = threshold_.next();
        const float attackDb = attackDb_.next();
        const float sustainDb = sustainDb_.next();
        const float a = std::max(std::fabs(stereo[2 * i]), std::fabs(stereo[2 * i + 1]));
        fast_ = a > fast_ ? fastCoefUp_ * fast_ + (1.0f - fastCoefUp_) * a : fastCoefDown_ * fast_ + (1.0f - fastCoefDown_) * a;
        slow_ = a > slow_ ? slowCoefUp_ * slow_ + (1.0f - slowCoefUp_) * a : slowCoefDown_ * slow_ + (1.0f - slowCoefDown_) * a;
        float g = 1.0f;
        if (attackDb != 0.0f || sustainDb != 0.0f) {
            const float t = fast_ > 1e-9f ? std::clamp((fast_ - slow_) / fast_, 0.0f, 1.0f) : 0.0f; // 1 at an onset
            g = std::pow(10.0f, (attackDb * t + sustainDb * (1.0f - t)) / 20.0f);
        }
        // THRESHOLD 00 opens the gate the way a sound does, and the gate keeps following, so
        // turning it off or on never jumps.
        if (!gateOn_ || fast_ >= threshold) {
            gate_ += (1.0f - gate_) * (1.0f - openCoef_); // exactly 1 once open
        } else {
            gate_ *= releaseCoef_;
        }
        g *= gate_;
        stereo[2 * i] *= g;
        stereo[2 * i + 1] *= g;
    }
}

// --- Resonator (decision 0067) ------------------------------------------------------------

Resonator::Resonator() : line_(static_cast<std::size_t>(kMaxRate / 16 + 16)) {} // C-0 is 16.35 Hz

void Resonator::reset(int rate, const std::uint8_t* params) noexcept
{
    rate_ = std::max(1, rate);
    line_.setLength(static_cast<std::size_t>(rate_ / 16 + 16));
    mix_.setRate(rate_);
    lp_ = {};
    trackNote_ = 48; // as a new one: the same start live and in an export
    glide_ = 1.0f - std::exp(-1.0f / (0.005f * static_cast<float>(rate_))); // 5 ms
    for (int i = 0; i < 5; ++i) {
        setParam(i, params[i], true);
    }
    tune();
    delay_ = delayTarget_;
    feedback_ = feedbackTarget_;
}

void Resonator::setParam(int index, std::uint8_t v, bool snap) noexcept
{
    const float x = value(model::EffectType::Resonator, index, v);
    switch (index) {
    case 0: note_ = std::clamp(static_cast<int>(x), 0, model::kNoteCount - 1); break;
    case 1: follow_ = x >= 0.5f; break;
    case 2: decayMs_ = x; break;
    case 3: toneHz_ = x; break;
    case 4: apply(mix_, x / 100.0f, snap); return;
    default: return;
    }
    tune();
}

void Resonator::setTrackNote(int note) noexcept
{
    if (note >= 0 && note < model::kNoteCount && note != trackNote_) {
        trackNote_ = note;
        if (follow_) {
            tune();
        }
    }
}

void Resonator::tune() noexcept
{
    const int n = follow_ ? trackNote_ : note_;
    const double hz = 440.0 * std::pow(2.0, (n - 57) / 12.0);
    damp_ = onePole(toneHz_, rate_);
    // The loop's low-pass delays the note's frequency too: shorten the line by that much.
    const double w = 6.283185307179586 * hz / rate_;
    const double pole = 1.0 - static_cast<double>(damp_);
    const double filterDelay = std::atan2(pole * std::sin(w), 1.0 - pole * std::cos(w)) / w;
    delayTarget_ = static_cast<float>(std::clamp(rate_ / hz - filterDelay, 2.0, static_cast<double>(line_.capacity() - 3)));
    // DECAY is the time the ring takes to fall 60 dB.
    feedbackTarget_ = std::min(0.999f, static_cast<float>(std::pow(10.0, -3.0 / (hz * static_cast<double>(decayMs_) * 0.001))));
}

void Resonator::process(float* stereo, int frames) noexcept
{
    for (int i = 0; i < frames; ++i) {
        const float mix = mix_.next();
        // A new note or DECAY glides in over 5 ms, so the loop never jumps.
        delay_ += glide_ * (delayTarget_ - delay_);
        feedback_ += glide_ * (feedbackTarget_ - feedback_);
        // Scaled on the way in (unity at the resonance, so a long DECAY is no louder): what the
        // loop already holds stays at the level it rang at when the feedback changes.
        const float norm = 1.0f - feedback_;
        float wet[2];
        for (int c = 0; c < 2; ++c) {
            lp_[static_cast<std::size_t>(c)] += damp_ * (line_.read(c, delay_) - lp_[static_cast<std::size_t>(c)]);
            wet[c] = lp_[static_cast<std::size_t>(c)];
        }
        line_.write(stereo[2 * i] * norm + feedback_ * wet[0], stereo[2 * i + 1] * norm + feedback_ * wet[1]);
        for (int c = 0; c < 2; ++c) {
            const float dry = stereo[2 * i + c];
            stereo[2 * i + c] = dry * (1.0f - mix) + std::tanh(wet[c] * 2.0f) * mix;
        }
    }
}

// --- Phaser / flanger (decision 0067) -----------------------------------------------------

Phaser::Phaser() : line_(static_cast<std::size_t>(kMaxRate / 100 + 16)) {} // 10 ms

void Phaser::reset(int rate, const std::uint8_t* params) noexcept
{
    rate_ = std::max(1, rate);
    line_.setLength(static_cast<std::size_t>(rate_ / 100 + 16));
    for (Smoothed* s : {&rateHz_, &depth_, &feedback_, &mix_}) {
        s->setRate(rate_);
    }
    lfo_ = 0.0;
    ap_ = {};
    last_ = {};
    modeStep_ = 1.0f / (0.005f * static_cast<float>(rate_)); // 5 ms out, 5 ms in
    for (int i = 0; i < 5; ++i) {
        setParam(i, params[i], true);
    }
}

void Phaser::setParam(int index, std::uint8_t v, bool snap) noexcept
{
    const float x = value(model::EffectType::Phaser, index, v);
    switch (index) {
    case 0:
        pendingMode_ = static_cast<int>(x);
        if (snap) {
            mode_ = pendingMode_;
            modeFade_ = 1.0f;
        }
        break;
    case 1: apply(rateHz_, x, snap); break;
    case 2: apply(depth_, x / 100.0f, snap); break;
    case 3: apply(feedback_, x / 100.0f, snap); break;
    case 4: apply(mix_, x / 100.0f, snap); break;
    default: break;
    }
}

void Phaser::process(float* stereo, int frames) noexcept
{
    const float msToFrames = static_cast<float>(rate_) / 1000.0f;
    for (int i = 0; i < frames; ++i) {
        // A MODE change: the wet sound fades out, the other mode starts from silence (none of
        // the old one's state is heard again), and the wet sound fades back in.
        if (pendingMode_ != mode_) {
            modeFade_ -= modeStep_;
            if (modeFade_ <= 0.0f) {
                modeFade_ = 0.0f;
                mode_ = pendingMode_;
                ap_ = {};
                last_ = {};
                line_.clear();
            }
        } else if (modeFade_ < 1.0f) {
            modeFade_ = std::min(1.0f, modeFade_ + modeStep_);
        }
        const float depth = depth_.next();
        const float fb = feedback_.next();
        const float mix = mix_.next() * modeFade_;
        lfo_ += static_cast<double>(rateHz_.next()) / rate_;
        lfo_ -= std::floor(lfo_);
        float wet[2];
        for (int c = 0; c < 2; ++c) {
            const float s = 0.5f + 0.5f * std::sin(kTwoPi * static_cast<float>(lfo_ + 0.25 * c));
            if (mode_ == 0) {
                const float hz = 200.0f * std::pow(20.0f, depth * s); // 200 Hz .. 4 kHz
                const float t = std::tan(kPi * std::min(hz, 0.45f * static_cast<float>(rate_)) / static_cast<float>(rate_));
                const float a = (t - 1.0f) / (t + 1.0f);
                float x = stereo[2 * i + c] + fb * last_[static_cast<std::size_t>(c)];
                for (float& z : ap_[static_cast<std::size_t>(c)]) {
                    const float y = a * x + z;
                    z = x - a * y;
                    x = y;
                }
                last_[static_cast<std::size_t>(c)] = x;
                wet[c] = x;
            } else {
                wet[c] = line_.read(c, (0.5f + 7.5f * depth * s) * msToFrames);
            }
        }
        if (mode_ != 0) {
            line_.write(stereo[2 * i] + fb * wet[0], stereo[2 * i + 1] + fb * wet[1]);
        }
        for (int c = 0; c < 2; ++c) {
            const float dry = stereo[2 * i + c];
            stereo[2 * i + c] = dry * (1.0f - mix) + wet[c] * mix;
        }
    }
}

// --- Delay line ---------------------------------------------------------------------------

DelayLine::DelayLine(std::size_t frames) : data_(frames * 2, 0.0f), size_(frames) {}

void DelayLine::setLength(std::size_t frames) noexcept
{
    size_ = std::clamp<std::size_t>(frames, 4, data_.size() / 2);
    clear();
}

void DelayLine::clear() noexcept
{
    std::fill_n(data_.begin(), size_ * 2, 0.0f);
    pos_ = 0;
}

void DelayLine::write(float l, float r) noexcept
{
    data_[pos_ * 2] = l;
    data_[pos_ * 2 + 1] = r;
    pos_ = (pos_ + 1) % size_;
}

float DelayLine::read(int channel, float delay) const noexcept
{
    delay = std::clamp(delay, 1.0f, static_cast<float>(size_ - 2));
    const auto k = static_cast<std::size_t>(delay);
    const float f = delay - static_cast<float>(k);
    // k frames ago (k = 1: the last frame written) and the one before it.
    const std::size_t i0 = (pos_ + size_ - k) % size_;
    const std::size_t i1 = (pos_ + size_ - k - 1) % size_;
    const float a = data_[i0 * 2 + static_cast<std::size_t>(channel)];
    const float b = data_[i1 * 2 + static_cast<std::size_t>(channel)];
    return a + (b - a) * f;
}

// --- Chorus -------------------------------------------------------------------------------

Chorus::Chorus() : line_(static_cast<std::size_t>(kMaxRate / 20 + 8)) {}

void Chorus::reset(int rate, const std::uint8_t* params) noexcept
{
    rate_ = std::max(1, rate);
    for (Smoothed* s : {&rateHz_, &depth_, &mix_, &feedback_}) {
        s->setRate(rate_);
    }
    lfo_ = 0.0;
    line_.setLength(static_cast<std::size_t>(rate_ / 20 + 8));
    for (int i = 0; i < 4; ++i) {
        setParam(i, params[i], true);
    }
}

void Chorus::setParam(int index, std::uint8_t v, bool snap) noexcept
{
    const float x = value(model::EffectType::Chorus, index, v);
    switch (index) {
    case 0: apply(rateHz_, x, snap); break;
    case 1: apply(depth_, x / 100.0f, snap); break;
    case 2: apply(mix_, x / 100.0f, snap); break;
    case 3: apply(feedback_, x / 100.0f, snap); break;
    default: break;
    }
}

void Chorus::process(float* stereo, int frames) noexcept
{
    const float msToFrames = static_cast<float>(rate_) / 1000.0f;
    for (int i = 0; i < frames; ++i) {
        const float depth = depth_.next();
        const float mix = mix_.next();
        const float fb = feedback_.next();
        lfo_ += static_cast<double>(rateHz_.next()) / rate_;
        lfo_ -= std::floor(lfo_);
        const float sweep[2] = {std::sin(kTwoPi * static_cast<float>(lfo_)),
                                std::sin(kTwoPi * static_cast<float>(lfo_ + 0.25))};
        float wet[2];
        for (int c = 0; c < 2; ++c) {
            wet[c] = line_.read(c, (15.0f + 7.0f * depth * sweep[c]) * msToFrames);
        }
        line_.write(stereo[2 * i] + fb * wet[0], stereo[2 * i + 1] + fb * wet[1]);
        for (int c = 0; c < 2; ++c) {
            const float dry = stereo[2 * i + c];
            stereo[2 * i + c] = dry * (1.0f - mix) + wet[c] * mix;
        }
    }
}

// --- Delay --------------------------------------------------------------------------------

Delay::Delay() : line_(static_cast<std::size_t>(kMaxRate / 2 + 8)) {}

void Delay::reset(int rate, const std::uint8_t* params) noexcept
{
    rate_ = std::max(1, rate);
    for (Smoothed* s : {&timeMs_, &feedback_, &mix_, &toneHz_}) {
        s->setRate(rate_);
    }
    lowpass_ = {};
    line_.setLength(static_cast<std::size_t>(rate_ / 2 + 8));
    for (int i = 0; i < 4; ++i) {
        setParam(i, params[i], true);
    }
}

void Delay::setParam(int index, std::uint8_t v, bool snap) noexcept
{
    const float x = value(model::EffectType::Delay, index, v);
    switch (index) {
    case 0: apply(timeMs_, x, snap); break;
    case 1: apply(feedback_, x / 100.0f, snap); break;
    case 2: apply(mix_, x / 100.0f, snap); break;
    case 3: apply(toneHz_, x, snap); break;
    default: break;
    }
}

void Delay::process(float* stereo, int frames) noexcept
{
    const float msToFrames = static_cast<float>(rate_) / 1000.0f;
    float coef = onePole(toneHz_.value(), rate_);
    for (int i = 0; i < frames; ++i) {
        const float d = timeMs_.next() * msToFrames;
        const float fb = feedback_.next();
        const float mix = mix_.next();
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
        stereo[2 * i] += wet[0] * mix;
        stereo[2 * i + 1] += wet[1] * mix;
    }
}

} // namespace tracker::engine
