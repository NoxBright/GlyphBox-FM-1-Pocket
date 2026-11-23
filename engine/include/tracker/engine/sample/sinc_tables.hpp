#pragma once

// Windowed-sinc interpolation kernels for the sample instrument's SINC
// resampler (M3.6, decision 0031). The approach follows OpenMPT's windowed-FIR
// resampler (precomputed kernel tables, the cutoff lowered when a sample is
// played faster than its own rate); the code is our own.
//
// - 32 taps, Kaiser window (beta 6.5): about -60 dB stop band.
// - 256 phases per table plus a closing row, so a fractional position reads two
//   neighbouring rows and blends them linearly.
// - 21 tables, one per quarter octave of speed-up. Table k cuts off at
//   2^(-k/4) of the source's Nyquist frequency: table 0 (speed <= 1) keeps the
//   whole band, table 4 (speed 2x) half of it, table 20 (32x) 1/32. A speed
//   between two tables blends them (decision 0039), so the cutoff moves smoothly.
// - Every row sums to 1 (DC passes unchanged). Row 0 of table 0 is a
//   pure impulse, so at the root note and equal rates the source frames come
//   out unchanged, as with the cubic resampler.
//
// Built once per process, on the first call (the Engine constructor), never on
// the audio thread.

#include <vector>

namespace tracker::engine {

class SincTables {
public:
    static constexpr int kTaps = 32;
    static constexpr int kHalf = kTaps / 2;   // taps cover source frames i0-15 .. i0+16
    static constexpr int kPhases = 256;
    static constexpr int kLevels = 21;
    static constexpr double kBeta = 6.5;

    static const SincTables& instance();

    // The tables to use when playing `increment` source frames per output frame
    // (decision 0039): `level` blended towards `level + 1` by `next` (0 .. <1), so
    // the cutoff moves smoothly with the speed instead of in quarter-octave steps.
    // At speed <= 1, and exactly on a quarter octave, `next` is 0: one table.
    struct Blend {
        int level = 0;
        float next = 0.0f;
    };
    static Blend blendFor(double increment) noexcept;
    // Cutoff of table `level`, as a fraction of the source Nyquist frequency.
    static double cutoff(int level) noexcept;

    // Row `phase` (0..kPhases) of table `level`: kTaps coefficients for source
    // frames i0 - (kHalf - 1) .. i0 + kHalf, where the position is i0 + phase / kPhases.
    const float* row(int level, int phase) const noexcept
    {
        return data_.data() + (static_cast<std::size_t>(level) * (kPhases + 1) + static_cast<std::size_t>(phase)) * kTaps;
    }

private:
    SincTables();
    std::vector<float> data_; // [level][phase 0..kPhases][tap]
};

} // namespace tracker::engine
