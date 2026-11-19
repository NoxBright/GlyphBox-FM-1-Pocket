#include "tracker/engine/engine.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace tracker::engine {

namespace {

constexpr double kTwoPi = 6.283185307179586;

} // namespace

Engine::Engine(int sampleRate)
    : sampleRate_(sampleRate > 0 ? sampleRate : 48000),
      mirror_(std::make_unique<model::Song>()),
      sequencer_(sampleRate_)
{
    gainStep_ = kToneAmplitude / (kFadeSeconds * static_cast<float>(sampleRate_));
}

void Engine::applySampleSwaps() noexcept
{
    SampleSwap swap;
    while (sampleSwaps_.tryPop(swap)) {
        if (swap.slot >= model::kSampleSlots) {
            continue;
        }
        const SampleData* old = samples_[swap.slot];
        samples_[swap.slot] = swap.data;
        if (old != nullptr) {
            retired_.tryPush(old); // cannot fail: at most SampleLibrary::kMaxInFlight are outstanding
        }
    }
}

void Engine::applyEdits() noexcept
{
    // Drain everything queued so far: edits always land at a block boundary.
    model::EditOp op;
    std::uint64_t applied = 0;
    while (edits_.tryPop(op)) {
        if (model::apply(*mirror_, op)) {
            ++applied;
        }
    }
    if (applied != 0) {
        editsApplied_.fetch_add(applied, std::memory_order_release);
    }
}

Levels Engine::takeLevels() noexcept
{
    return {std::bit_cast<float>(peakLeftBits_.exchange(0, std::memory_order_relaxed)),
            std::bit_cast<float>(peakRightBits_.exchange(0, std::memory_order_relaxed))};
}

void Engine::raisePeak(std::atomic<std::uint32_t>& slot, float value) noexcept
{
    // Non-negative floats order the same as their bit patterns.
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
    std::uint32_t current = slot.load(std::memory_order_relaxed);
    while (bits > current && !slot.compare_exchange_weak(current, bits, std::memory_order_relaxed)) {
    }
}

void Engine::applyCommands() noexcept
{
    Command c;
    while (commands_.tryPop(c)) {
        switch (c.type) {
        case Command::Type::ToneOn: gainTarget_ = kToneAmplitude; break;
        case Command::Type::ToneOff: gainTarget_ = 0.0f; break;
        case Command::Type::SetToneFrequency:
            frequency_ = std::clamp(static_cast<double>(c.value), 20.0, sampleRate_ * 0.45);
            break;
        case Command::Type::Play: sequencer_.play(*mirror_, static_cast<int>(c.value)); break;
        case Command::Type::Stop: sequencer_.stop(); break;
        }
    }
}

void Engine::publishPositions() noexcept
{
    for (int i = 0; i < model::kTrackCount; ++i) {
        const TrackPosition p = sequencer_.position(i);
        const std::uint32_t packed = (p.playing ? 0x01000000u : 0u) | (std::uint32_t{p.songRow} << 16) |
                                     (std::uint32_t{p.chainStep} << 8) | std::uint32_t{p.phraseStep};
        positions_[static_cast<std::size_t>(i)].store(packed, std::memory_order_relaxed);
    }
}

TrackPosition Engine::playPosition(int track) const noexcept
{
    TrackPosition p;
    if (track < 0 || track >= model::kTrackCount) {
        return p;
    }
    const std::uint32_t v = positions_[static_cast<std::size_t>(track)].load(std::memory_order_relaxed);
    p.playing = (v & 0x01000000u) != 0;
    p.songRow = static_cast<std::uint8_t>(v >> 16);
    p.chainStep = static_cast<std::uint8_t>(v >> 8);
    p.phraseStep = static_cast<std::uint8_t>(v);
    return p;
}

void Engine::captureScope(float mono) noexcept
{
    if (scopeArmed_) {
        // Wait for a rising zero crossing so the trace stands still; give up
        // after one capture span so silence still produces frames.
        const bool rising = scopePrev_ < 0.0f && mono >= 0.0f;
        scopePrev_ = mono;
        if (!rising && ++scopeWait_ < 64 * kScopeDecimation) {
            return;
        }
        scopeArmed_ = false;
        scopeWait_ = 0;
        scopeDecim_ = 0;
        scopeFill_ = 0;
    }
    if (scopeDecim_++ % kScopeDecimation != 0) {
        return;
    }
    const float scaled = std::clamp(mono * 127.0f, -127.0f, 127.0f);
    scopeFrame_.samples[static_cast<std::size_t>(scopeFill_++)] = static_cast<std::int8_t>(scaled);
    if (scopeFill_ == static_cast<int>(scopeFrame_.samples.size())) {
        scope_.tryPush(scopeFrame_); // if the UI is behind, drop the frame
        scopeArmed_ = true;
        scopePrev_ = mono;
    }
}

void Engine::process(float* out, int frames) noexcept
{
    applyEdits(); // even for an empty block, so edits never wait for audio
    applySampleSwaps();
    if (frames <= 0 || out == nullptr) {
        return;
    }
    applyCommands();

    // Fixed sub-blocks: the sequencer's event buffer can never overflow, and
    // the result does not depend on the device's buffer size.
    float peak = 0.0f;
    for (int done = 0; done < frames;) {
        const int n = std::min(kSubBlock, frames - done);
        lastEventCount_ = sequencer_.advance(*mirror_, n, events_);
        eventsTotal_.fetch_add(static_cast<std::uint64_t>(lastEventCount_), std::memory_order_relaxed);
        renderTone(out + static_cast<std::ptrdiff_t>(done) * 2, n, peak);
        done += n;
    }
    publishPositions();
    raisePeak(peakLeftBits_, peak);
    raisePeak(peakRightBits_, peak);
}

void Engine::renderTone(float* out, int frames, float& peak) noexcept
{
    const double increment = frequency_ / static_cast<double>(sampleRate_);
    for (int i = 0; i < frames; ++i) {
        if (gain_ < gainTarget_) {
            gain_ = std::min(gain_ + gainStep_, gainTarget_);
        } else if (gain_ > gainTarget_) {
            gain_ = std::max(gain_ - gainStep_, gainTarget_);
        }

        float s = 0.0f;
        if (gain_ > 0.0f) {
            s = gain_ * static_cast<float>(std::sin(kTwoPi * phase_));
            phase_ += increment;
            phase_ -= std::floor(phase_);
        } else {
            phase_ = 0.0; // restart at zero: the next fade-in starts cleanly
        }

        out[2 * i] = s;
        out[2 * i + 1] = s;
        peak = std::max(peak, std::fabs(s));
        captureScope(s / kToneAmplitude * 0.9f);
    }
}

} // namespace tracker::engine
