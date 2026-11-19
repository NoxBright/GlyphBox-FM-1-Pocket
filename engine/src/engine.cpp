#include "tracker/engine/engine.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace tracker::engine {

namespace {

constexpr double kTwoPi = 6.283185307179586;

} // namespace

Engine::Engine(int sampleRate)
    : sampleRate_(sampleRate > 0 ? sampleRate : 48000), mirror_(std::make_unique<model::Song>())
{
    gainStep_ = kToneAmplitude / (kFadeSeconds * static_cast<float>(sampleRate_));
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
        }
    }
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
    if (frames <= 0 || out == nullptr) {
        return;
    }
    applyCommands();

    const double increment = frequency_ / static_cast<double>(sampleRate_);
    float peak = 0.0f;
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
    raisePeak(peakLeftBits_, peak);
    raisePeak(peakRightBits_, peak);
}

} // namespace tracker::engine
