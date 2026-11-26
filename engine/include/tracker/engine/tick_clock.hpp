#pragma once

// Sample-exact tick clock (DESIGN.md §4 timing model, decision 0013).
//
// A tick lasts sampleRate * 60 / (bpm * 24) samples. That is rarely a whole
// number (937.5 at 48 kHz / 128 BPM), so the clock keeps the exact fraction:
// tick k starts at floor(k * num / den) samples, with no rounding drift no
// matter how long it runs. Integer arithmetic only: identical on every platform.

#include <cstdint>

namespace tracker::engine {

inline constexpr int kTicksPerBeat = 24; // = MIDI clock 24 PPQN

// The lowest sample rate the engine runs at: a tick is then always many frames long (at
// 999 BPM, 20), and every buffer sized from the rate is large enough. Lower rates (or 0) are
// raised to it; no audio device or export offers less.
inline constexpr int kMinSampleRate = 8000;
constexpr int usableSampleRate(int rate) noexcept { return rate < kMinSampleRate ? kMinSampleRate : rate; }

class TickClock {
public:
    TickClock(int sampleRate, int bpm) noexcept { reset(sampleRate, bpm); }

    // Restart at tick 0, with the next tick due immediately.
    void reset(int sampleRate, int bpm) noexcept
    {
        sampleRate_ = sampleRate > 0 ? usableSampleRate(sampleRate) : 48000;
        setTempo(bpm);
        remainder_ = 0;
        untilTick_ = 0;
    }

    // Takes effect from the next tick on. The current tick keeps its length.
    void setTempo(int bpm) noexcept
    {
        bpm_ = bpm < 1 ? 1 : bpm;
        num_ = static_cast<std::uint64_t>(sampleRate_) * 60u;
        den_ = static_cast<std::uint64_t>(bpm_) * kTicksPerBeat;
        if (remainder_ >= den_) {
            remainder_ = 0;
        }
    }

    // Clock in (M4.2): ticks of `length256` / 256 samples from the next tick on,
    // instead of the tempo's length. Fractions carry over exactly, as with tempo.
    void setLength256(std::uint64_t length256) noexcept
    {
        num_ = length256 < 256 ? 256 : length256;
        den_ = 256;
        if (remainder_ >= den_) {
            remainder_ = 0;
        }
    }

    // Before the first tick: hold it back by `samples`.
    void delay(std::uint64_t samples) noexcept { untilTick_ += samples; }

    // Samples until the next tick starts (0 = a tick starts now).
    std::uint64_t samplesUntilTick() const noexcept { return untilTick_; }

    // Advance by `samples`, which must not pass the next tick.
    void advance(std::uint64_t samples) noexcept { untilTick_ -= samples; }

    // Call when samplesUntilTick() == 0: starts the tick and schedules the next.
    void startTick() noexcept
    {
        const std::uint64_t total = remainder_ + num_;
        untilTick_ = total / den_;
        remainder_ = total % den_;
    }

    int bpm() const noexcept { return bpm_; }
    // Frames a tick lasts now (fractional), at the tempo or the followed clock.
    double tickFrames() const noexcept { return static_cast<double>(num_) / static_cast<double>(den_); }

private:
    int sampleRate_ = 48000;
    int bpm_ = 120;
    std::uint64_t num_ = 0;
    std::uint64_t den_ = 1;
    std::uint64_t remainder_ = 0;  // fractional sample carried between ticks, in 1/den units
    std::uint64_t untilTick_ = 0;
};

} // namespace tracker::engine
