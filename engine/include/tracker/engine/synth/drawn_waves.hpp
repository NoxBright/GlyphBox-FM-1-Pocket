#pragma once

// Drawn waves for the Wave instrument (M3.7, decision 0032).
//
// DrawnWaveTables: band-limited tables built from one model::DrawnWave. Each
// frame's 64 points are split into harmonics 1-32 (a discrete Fourier
// transform, DC removed); one table per octave band holds harmonics 1, 2, 4 ...
// 32, so high notes never alias. At full band the table passes exactly through
// the drawn points (trigonometric interpolation). Immutable once built.
//
// WaveHost: the UI thread's owner of those tables, the same protocol as
// SampleLibrary and RackHost:
//   1. sync(song) rebuilds the tables of every wave whose bytes changed (it
//      allocates) and sends the engine a plain pointer.
//   2. The engine swaps it in at its next block, moves every voice playing the
//      old tables onto the new ones (live edits are heard at once), and sends
//      the old pointer back.
//   3. collect() frees what came back, on the UI thread.

#include "tracker/engine/model/song.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <vector>

namespace tracker::engine {

class Engine;

struct DrawnWaveTables {
    static constexpr int kSize = 512;  // samples per cycle (a power of two)
    static constexpr int kLevels = 6;  // level L holds harmonics 1 .. 2^L (32 at most)

    int frames = 1;
    std::vector<float> data; // [frame][level][kSize]

    static std::unique_ptr<DrawnWaveTables> build(const model::DrawnWave& wave);

    // The level to play at `cyclesPerSample`: the richest whose top harmonic stays under 0.45 x the rate.
    static int levelFor(double cyclesPerSample) noexcept;
    const float* table(int frame, int level) const noexcept
    {
        return data.data() + (static_cast<std::size_t>(frame) * kLevels + static_cast<std::size_t>(level)) * kSize;
    }
    // Linear interpolation in a table at `phase` (0..1).
    static float read(const float* table, double phase) noexcept
    {
        const double pos = phase * kSize;
        const int i = static_cast<int>(pos);
        const float t = static_cast<float>(pos - static_cast<double>(i));
        const float a = table[i & (kSize - 1)];
        const float b = table[(i + 1) & (kSize - 1)];
        return a + (b - a) * t;
    }
};

class WaveHost {
public:
    static constexpr std::size_t kMaxInFlight = 64;

    explicit WaveHost(Engine* engine = nullptr);

    // Rebuilds the tables of every wave that changed since the last call. Call
    // once per UI frame after edits (and before an offline render starts).
    void sync(const model::Song& song);
    // Frees tables the engine has handed back. Call once per UI frame.
    void collect();

    const DrawnWaveTables* get(int wave) const noexcept;
    std::size_t inFlight() const noexcept { return retiring_.size(); }

private:
    Engine* engine_;
    std::array<std::unique_ptr<DrawnWaveTables>, model::kWaveCount> current_{};
    std::array<model::DrawnWave, model::kWaveCount> built_{}; // what current_ was built from
    std::array<bool, model::kWaveCount> valid_{};
    std::vector<std::unique_ptr<DrawnWaveTables>> retiring_;
};

} // namespace tracker::engine
