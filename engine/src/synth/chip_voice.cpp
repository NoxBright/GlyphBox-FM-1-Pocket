#include "tracker/engine/synth/chip_voice.hpp"

#include "tracker/engine/synth/wave_tables.hpp"

#include <algorithm>
#include <cmath>

namespace tracker::engine {

namespace {

constexpr double kTwoPi = 6.283185307179586;

// PolyBLEP residual for a rising step of height 2 at phase 0, sampled at
// phase t with phase increment dt (Välimäki & Huovilainen).
double polyBlep(double t, double dt) noexcept
{
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0;
    }
    if (t > 1.0 - dt) {
        t = (t - 1.0) / dt;
        return t * t + t + t + 1.0;
    }
    return 0.0;
}

} // namespace

void ChipVoice::start(model::InstrumentType type, const ChipParams& p, const EnvelopeParams& env, std::uint8_t note,
                      float gain, int outputRate, const DrawnWaveTables* drawn, const model::VoiceSettings* voice,
                      double beatFrames) noexcept
{
    type_ = type;
    rate_ = std::max(1, outputRate);
    fine_ = static_cast<double>(p.fineTune) / 128.0;
    noteSemitones_ = static_cast<double>(note) + fine_;
    pitchOffset_ = 0.0;
    sweepOffset_ = 0.0;
    sweepPerSample_ = type == model::InstrumentType::Pulse ? static_cast<double>(p.sweep) / 4.0 / rate_ : 0.0;
    phase_ = 0.0;
    duty_ = static_cast<float>(std::clamp<int>(p.shape, 1, 255)) / 256.0f;
    shape_ = p.shape;
    drawn_ = type == model::InstrumentType::Wave && isDrawnWave(p.shape) ? drawn : nullptr;
    morph_ = 0.0;
    morphStep_ = 0.0;
    if (drawn_ != nullptr && p.morph != 0 && drawn_->frames > 1) {
        morphStep_ = static_cast<double>(drawn_->frames - 1) / std::max(1.0, envelopeSeconds(p.morph) * rate_);
    }
    crushLevels_ = p.crush == 0 ? 0 : 1 << std::max(1, 16 - std::min<int>(p.crush, 15));

    noise_ = static_cast<NoiseMode>(std::min<int>(p.shape, static_cast<int>(NoiseMode::Count) - 1));
    lfsr_ = 0x7FFF;
    noisePhase_ = 0.0;
    white_ = 0x12345678u;
    lowpass_ = 0.0f;
    pink_ = {};
    brown_ = 0.0f;
    metal_ = {};
    crackle_ = 0.0f;
    crackleDecay_ = std::exp(-1.0f / (0.0005f * static_cast<float>(rate_))); // a click lasts about half a millisecond
    noisePrev_ = noiseCur_ = 1.0f;
    stepLfsr();
    noiseCur_ = noiseNext_;
    noisePrev_ = noiseCur_;
    stepLfsr();

    shaper_.start(voice, rate_, beatFrames, false);
    shaperPitch_ = shaper_.pitchSemitones();
    tick16_ = 0;
    updateIncrement();
    env_.start(env, rate_);
    gain_ = gain;
    gainTarget_ = gain;
    gainStep_ = 0.0f;
    fade_ = 1.0f;
    fadeStep_ = 0.0f;
    active_ = true;
}

void ChipVoice::updateIncrement() noexcept
{
    const double semis = noteSemitones_ + pitchOffset_ + sweepOffset_ + shaperPitch_;
    increment_ = std::clamp(440.0 * std::exp2((semis - 57.0) / 12.0) / rate_, 1.0e-6, 0.49);
    if (type_ == model::InstrumentType::Wave) {
        if (isDrawnWave(shape_)) {
            drawnLevel_ = DrawnWaveTables::levelFor(increment_);
        } else {
            table_ = WaveTables::instance().table(shape_, increment_);
        }
    } else if (type_ == model::InstrumentType::Noise) {
        noiseIncrement_ = std::min(0.5, increment_ * 8.0);
        lowpassCoef_ = static_cast<float>(1.0 - std::exp(-kTwoPi * std::min(0.45, increment_ * 8.0)));
    }
}

void ChipVoice::replaceWave(const DrawnWaveTables* old, const DrawnWaveTables* now) noexcept
{
    if (drawn_ != old || old == nullptr) {
        return;
    }
    drawn_ = now;
    if (now != nullptr) {
        morph_ = std::min(morph_, static_cast<double>(now->frames - 1));
        if (now->frames <= 1) {
            morphStep_ = 0.0;
        }
    }
}

void ChipVoice::setPitch(double semitones) noexcept
{
    if (active_ && semitones != pitchOffset_) {
        pitchOffset_ = semitones;
        updateIncrement();
    }
}

void ChipVoice::setNote(std::uint8_t note) noexcept
{
    if (active_) {
        noteSemitones_ = static_cast<double>(note) + fine_;
        updateIncrement();
    }
}

void ChipVoice::release(float seconds) noexcept
{
    if (!active_ || releasing()) {
        return;
    }
    if (env_.ownsRelease()) {
        env_.release();
    } else {
        env_.release();
        fadeStep_ = 1.0f / std::max(1.0f, seconds * static_cast<float>(rate_));
    }
}

void ChipVoice::setGain(float gain) noexcept
{
    gainTarget_ = gain;
    const float frames = std::max(1.0f, kGainGlideSeconds * static_cast<float>(rate_));
    gainStep_ = std::fabs(gainTarget_ - gain_) / frames;
}

void ChipVoice::stepLfsr() noexcept
{
    const auto bit = static_cast<std::uint16_t>((lfsr_ ^ (lfsr_ >> 1)) & 1u);
    lfsr_ = static_cast<std::uint16_t>((lfsr_ >> 1) | (bit << 14));
    if (noise_ == NoiseMode::Short) {
        lfsr_ = static_cast<std::uint16_t>((lfsr_ & ~(1u << 6)) | (bit << 6));
    }
    noiseNext_ = (lfsr_ & 1u) != 0 ? -1.0f : 1.0f;
}

float ChipVoice::oscillator() noexcept
{
    double y = 0.0;
    switch (type_) {
    case model::InstrumentType::Pulse: {
        const double d = duty_;
        y = phase_ < d ? 1.0 : -1.0;
        y += polyBlep(phase_, increment_);
        double fall = phase_ - d;
        if (fall < 0.0) {
            fall += 1.0;
        }
        y -= polyBlep(fall, increment_);
        y -= 2.0 * d - 1.0; // centre every duty on zero
        break;
    }
    case model::InstrumentType::Wave:
        if (isDrawnWave(shape_)) {
            if (drawn_ != nullptr) {
                const int a = static_cast<int>(morph_);
                const int b = std::min(a + 1, drawn_->frames - 1);
                const float m = static_cast<float>(morph_ - a);
                const float ya = DrawnWaveTables::read(drawn_->table(a, drawnLevel_), phase_);
                y = m == 0.0f ? ya : ya + (DrawnWaveTables::read(drawn_->table(b, drawnLevel_), phase_) - ya) * m;
                if (morphStep_ > 0.0) {
                    morph_ = std::min(morph_ + morphStep_, static_cast<double>(drawn_->frames - 1));
                }
            }
        } else {
            y = WaveTables::read(table_, phase_);
        }
        break;
    case model::InstrumentType::Noise:
        if (noise_ == NoiseMode::Metal) {
            // Six square waves at the inharmonic ratios of a cymbal circuit, above the note.
            constexpr double kRatios[6] = {1.0, 1.4827, 1.8003, 2.5460, 2.6303, 3.8968};
            double sum = 0.0;
            for (std::size_t k = 0; k < metal_.size(); ++k) {
                metal_[k] += increment_ * 4.0 * kRatios[k];
                metal_[k] -= std::floor(metal_[k]);
                sum += metal_[k] < 0.5 ? 1.0 : -1.0;
            }
            y = sum / 6.0;
        } else if (noise_ == NoiseMode::Crackle) {
            // Sparse clicks of random size, more of them the higher the note.
            white_ ^= white_ << 13;
            white_ ^= white_ >> 17;
            white_ ^= white_ << 5;
            const double chance = std::min(0.2, increment_ * 0.25);
            if (static_cast<double>(white_ >> 8) / 16777216.0 < chance) {
                white_ ^= white_ << 13;
                white_ ^= white_ >> 17;
                white_ ^= white_ << 5;
                crackle_ = static_cast<float>(white_) / 2147483648.0f - 1.0f;
            }
            y = crackle_;
            crackle_ *= crackleDecay_;
        } else if (noise_ == NoiseMode::White || noise_ == NoiseMode::Pink || noise_ == NoiseMode::Brown) {
            white_ ^= white_ << 13;
            white_ ^= white_ >> 17;
            white_ ^= white_ << 5;
            float x = static_cast<float>(white_) / 2147483648.0f - 1.0f;
            if (noise_ == NoiseMode::Pink) { // -3 dB an octave: three filtered copies (a well-known economy filter)
                pink_[0] = 0.99765f * pink_[0] + x * 0.0990460f;
                pink_[1] = 0.96300f * pink_[1] + x * 0.2965164f;
                pink_[2] = 0.57000f * pink_[2] + x * 1.0526913f;
                x = (pink_[0] + pink_[1] + pink_[2] + x * 0.1848f) * 0.25f;
            } else if (noise_ == NoiseMode::Brown) { // -6 dB an octave: integrated, with a leak
                brown_ = (brown_ + 0.02f * x) / 1.02f;
                x = brown_ * 3.5f;
            }
            lowpass_ += lowpassCoef_ * (x - lowpass_);
            y = lowpass_;
        } else {
            y = noiseCur_;
            const double dt = noiseIncrement_;
            if (noisePhase_ < dt) {
                y += 0.5 * static_cast<double>(noiseCur_ - noisePrev_) * polyBlep(noisePhase_, dt);
            } else if (noisePhase_ > 1.0 - dt) {
                y += 0.5 * static_cast<double>(noiseNext_ - noiseCur_) * polyBlep(noisePhase_, dt);
            }
            noisePhase_ += dt;
            if (noisePhase_ >= 1.0) {
                noisePhase_ -= 1.0;
                noisePrev_ = noiseCur_;
                noiseCur_ = noiseNext_;
                stepLfsr();
            }
        }
        break;
    default: break;
    }
    phase_ += increment_;
    if (phase_ >= 1.0) {
        phase_ -= 1.0;
    }
    return static_cast<float>(y);
}

void ChipVoice::render(float* out, int frames) noexcept
{
    if (!active_) {
        return;
    }
    for (int i = 0; i < frames; ++i) {
        // Every 16th frame of the note, however the frames are split into render calls: a song
        // sounds the same rendered in any block size (export = live).
        const bool every16 = (tick16_++ & 15u) == 0;
        bool repitch = false;
        if (sweepPerSample_ != 0.0) {
            sweepOffset_ += sweepPerSample_;
            repitch = every16;
        }
        if (shaper_.active()) {
            shaper_.tick();
            if (every16 && shaper_.pitchSemitones() != shaperPitch_) {
                shaperPitch_ = shaper_.pitchSemitones();
                repitch = true;
            }
        }
        if (repitch) {
            updateIncrement();
        }
        float y = oscillator();
        if (crushLevels_ == 2) {
            y = y >= 0.0f ? 0.5f : -0.5f; // CRUSH F: two levels, the sign (decision 0053)
        } else if (crushLevels_ > 0) {
            const float half = static_cast<float>(crushLevels_) * 0.5f;
            y = std::round(y * half) / half;
        }
        if (gain_ != gainTarget_) {
            gain_ = gain_ < gainTarget_ ? std::min(gain_ + gainStep_, gainTarget_) : std::max(gain_ - gainStep_, gainTarget_);
        }
        const float envLevel = env_.next();
        const float g = gain_ * fade_ * envLevel * kLevel;
        float l = y * g;
        float r = l;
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
                fade_ = 0.0f;
                active_ = false;
                return;
            }
        }
    }
}

} // namespace tracker::engine
