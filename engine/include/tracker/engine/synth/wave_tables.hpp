#pragma once

// Band-limited single-cycle tables for the Wave instrument (decision 0026).
// Each of the 8 shapes is a sum of harmonics; one table per octave band holds
// only the harmonics that stay below the Nyquist frequency there (1, 2, 4 ...
// 512 harmonics), so high notes never alias. Built once per process, on the
// first call (from the Engine constructor, never on the audio thread).

#include "tracker/engine/synth/chip_params.hpp"

#include <array>
#include <vector>

namespace tracker::engine {

class WaveTables {
public:
    static constexpr int kSize = 1024;   // samples per cycle (a power of two)
    static constexpr int kLevels = 10;   // level L holds harmonics 1 .. 2^L

    static const WaveTables& instance();

    // The table for `shape` to play at `cyclesPerSample` (frequency / rate):
    // the richest one whose top harmonic stays under 0.45 x the sample rate.
    const float* table(int shape, double cyclesPerSample) const noexcept;

    // Linear interpolation in a table at `phase` (0..1).
    static float read(const float* table, double phase) noexcept
    {
        const double pos = phase * kSize;
        const int i = static_cast<int>(pos) & (kSize - 1);
        const float t = static_cast<float>(pos - static_cast<double>(static_cast<int>(pos)));
        const float a = table[i];
        const float b = table[(i + 1) & (kSize - 1)];
        return a + (b - a) * t;
    }

private:
    WaveTables();
    std::vector<float> data_; // [shape][level][kSize]
};

} // namespace tracker::engine
