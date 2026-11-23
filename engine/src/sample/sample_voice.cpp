#include "tracker/engine/sample/sample_voice.hpp"

#include "tracker/engine/sample/sinc_tables.hpp"

#include <algorithm>
#include <cmath>

namespace tracker::engine {

void SampleVoice::start(const SampleData* data, const SampleParams& p, std::uint8_t note, float gain,
                        int outputRate, std::uint8_t offset, const EnvelopeParams& env) noexcept
{
    active_ = false;
    data_ = data;
    if (data == nullptr || data->frames == 0 || outputRate <= 0) {
        return;
    }
    start_ = pointToFrame(p.start, data->frames);
    end_ = std::min(pointToFrame(p.end, data->frames), data->frames);
    if (start_ >= end_) {
        return; // empty region
    }
    loopStart_ = std::clamp(pointToFrame(p.loopStart, data->frames), start_, end_ - 1);
    looping_ = p.loop == LoopMode::Forward;
    wrapped_ = false;
    reverse_ = p.reverse;
    normGain_ = p.normalise && data->peak > 0.0f ? 1.0f / data->peak : 1.0f;
    sliced_ = p.slices >= 2;
    if (sliced_) {
        const int n = p.slices;
        const int index = ((static_cast<int>(note) - static_cast<int>(p.rootNote)) % n + n) % n;
        const std::uint64_t length = end_ - start_;
        const auto from = start_ + static_cast<std::uint32_t>(length * static_cast<std::uint64_t>(index) / static_cast<std::uint64_t>(n));
        const auto to = start_ + static_cast<std::uint32_t>(length * static_cast<std::uint64_t>(index + 1) / static_cast<std::uint64_t>(n));
        if (from >= to) {
            return; // a slice shorter than one frame
        }
        start_ = from;
        end_ = to;
        loopStart_ = from;
        note = p.rootNote; // every slice plays at the root's pitch
    }
    sinc_ = p.resampler == Resampler::Sinc;

    rootSemitones_ = static_cast<double>(p.rootNote) - static_cast<double>(p.fineTune) / 128.0;
    noteSemitones_ = static_cast<double>(note) - static_cast<double>(p.rootNote) +
                     static_cast<double>(p.fineTune) / 128.0;
    pitchOffset_ = 0.0;
    outputRate_ = outputRate;
    updateIncrement();

    position_ = static_cast<double>(start_) + std::floor(static_cast<double>(end_ - start_) * offset / 256.0);
    gain_ = gain;
    gainTarget_ = gain;
    gainStep_ = 0.0f;
    fade_ = 1.0f;
    fadeStep_ = 0.0f;
    env_.start(env, outputRate);
    active_ = true;
}

void SampleVoice::updateIncrement() noexcept
{
    const double semitones = pitchOffset_ == 0.0 ? noteSemitones_ : noteSemitones_ + pitchOffset_;
    increment_ = std::exp2(semitones / 12.0) * static_cast<double>(data_->sampleRate) / static_cast<double>(outputRate_);
    increment_ = std::clamp(increment_, 1.0e-4, kMaxIncrement);
    const SincTables::Blend blend = SincTables::blendFor(increment_);
    sincLevel_ = blend.level;
    sincNext_ = blend.next;
}

void SampleVoice::setPitch(double semitones) noexcept
{
    if (active_ && semitones != pitchOffset_) {
        pitchOffset_ = semitones;
        updateIncrement();
    }
}

void SampleVoice::setNote(std::uint8_t note) noexcept
{
    if (active_ && !sliced_) {
        noteSemitones_ = static_cast<double>(note) - rootSemitones_;
        updateIncrement();
    }
}

void SampleVoice::release(float seconds) noexcept
{
    if (!active_ || releasing()) {
        return;
    }
    env_.release();
    if (!env_.ownsRelease()) {
        fadeStep_ = 1.0f / std::max(1.0f, seconds * static_cast<float>(outputRate_)); // the 5 ms de-click
    }
}

void SampleVoice::setGain(float gain) noexcept
{
    gainTarget_ = gain;
    const float frames = std::max(1.0f, kGainGlideSeconds * static_cast<float>(outputRate_));
    gainStep_ = std::fabs(gainTarget_ - gain_) / frames;
}

// Source frame `index`, mapped into the playable region: past the end it wraps
// into the loop (when looping) or holds the last frame; before the start it
// holds the first. Once the loop has come round, what lies before the loop
// start is the loop's end, so neighbours there wrap backwards too: the
// interpolation never reaches into the attack before the loop.
// Only the interpolation's neighbours ever fall outside.
float SampleVoice::frame(std::int64_t index, int channel) const noexcept
{
    const auto end = static_cast<std::int64_t>(end_);
    const auto loopStart = static_cast<std::int64_t>(loopStart_);
    if (index >= end) {
        if (looping_) {
            const auto len = end - loopStart;
            index = loopStart + (index - end) % len;
        } else {
            index = end - 1;
        }
    } else if (wrapped_ && index < loopStart) {
        const auto len = end - loopStart;
        index = end - 1 - (loopStart - 1 - index) % len;
    } else if (index < static_cast<std::int64_t>(start_)) {
        index = static_cast<std::int64_t>(start_);
    }
    if (reverse_) {
        index = static_cast<std::int64_t>(start_) + static_cast<std::int64_t>(end_) - 1 - index;
    }
    return data_->at(static_cast<std::uint32_t>(index), channel);
}

// The windowed sinc around position i0 + t: the two nearest kernel rows blended,
// and between two cutoff tables when the speed lies between them (decision 0039).
void SampleVoice::interpolateSinc(std::int64_t i0, double t, float (&lr)[2]) const noexcept
{
    using K = SincTables;
    const K& tables = K::instance();
    const double pos = t * K::kPhases;
    const int phase = std::min(static_cast<int>(pos), K::kPhases - 1);
    const float blend = static_cast<float>(pos - static_cast<double>(phase));
    const float* a = tables.row(sincLevel_, phase);
    const float* b = tables.row(sincLevel_, phase + 1);
    float coeff[K::kTaps];
    for (int j = 0; j < K::kTaps; ++j) {
        coeff[j] = a[j] + (b[j] - a[j]) * blend; // blend 0: exactly row a
    }
    if (sincNext_ > 0.0f) {
        const float* c = tables.row(sincLevel_ + 1, phase);
        const float* d = tables.row(sincLevel_ + 1, phase + 1);
        for (int j = 0; j < K::kTaps; ++j) {
            const float upper = c[j] + (d[j] - c[j]) * blend;
            coeff[j] += (upper - coeff[j]) * sincNext_;
        }
    }
    const std::int64_t first = i0 - (K::kHalf - 1);
    const int channels = data_->channels;
    // The direct path reads the sample as stored: only where every tap is a frame of the region as played
    // (after the loop has come round, frames before the loop start belong to the loop's end instead).
    const auto lowest = static_cast<std::int64_t>(wrapped_ ? loopStart_ : start_);
    const bool inside = !reverse_ && first >= lowest && first + K::kTaps <= static_cast<std::int64_t>(end_);
    for (int c = 0; c < channels; ++c) {
        float acc = 0.0f;
        if (inside) {
            const float* src = data_->pcm.data() + static_cast<std::size_t>(first) * static_cast<std::size_t>(channels) +
                               static_cast<std::size_t>(c);
            for (int j = 0; j < K::kTaps; ++j) {
                acc += coeff[j] * src[static_cast<std::size_t>(j) * static_cast<std::size_t>(channels)];
            }
        } else {
            for (int j = 0; j < K::kTaps; ++j) {
                acc += coeff[j] * frame(first + j, c);
            }
        }
        lr[c] = acc;
    }
}

void SampleVoice::render(float* out, int frames) noexcept
{
    if (!active_) {
        return;
    }
    const int channels = data_->channels;
    const double end = static_cast<double>(end_);
    const double loopLength = static_cast<double>(end_ - loopStart_);

    for (int i = 0; i < frames; ++i) {
        if (position_ >= end) {
            if (!looping_) {
                active_ = false;
                return;
            }
            position_ = static_cast<double>(loopStart_) + std::fmod(position_ - end, loopLength);
            wrapped_ = true;
        }

        const double whole = std::floor(position_);
        const auto i0 = static_cast<std::int64_t>(whole);
        const float t = static_cast<float>(position_ - whole);

        float lr[2] = {0.0f, 0.0f};
        if (sinc_) {
            interpolateSinc(i0, position_ - whole, lr);
        }
        for (int c = 0; c < channels && !sinc_; ++c) {
            // Catmull-Rom through the four frames around the position.
            const float xm1 = frame(i0 - 1, c);
            const float x0 = frame(i0, c);
            const float x1 = frame(i0 + 1, c);
            const float x2 = frame(i0 + 2, c);
            const float c1 = 0.5f * (x1 - xm1);
            const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
            const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
            lr[c] = ((c3 * t + c2) * t + c1) * t + x0;
        }
        if (channels == 1) {
            lr[1] = lr[0];
        }

        if (gain_ != gainTarget_) {
            gain_ = gain_ < gainTarget_ ? std::min(gain_ + gainStep_, gainTarget_)
                                        : std::max(gain_ - gainStep_, gainTarget_);
        }
        const float g = gain_ * fade_ * env_.next() * normGain_; // the defaults are exactly 1
        out[2 * i] += lr[0] * g;
        out[2 * i + 1] += lr[1] * g;

        if (env_.finished()) {
            active_ = false;
            return;
        }
        position_ += increment_;
        if (!looping_ && position_ >= end) {
            active_ = false; // finished: report it now, not on the next render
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
