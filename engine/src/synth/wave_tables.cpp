#include "tracker/engine/synth/wave_tables.hpp"

#include <algorithm>
#include <cmath>

namespace tracker::engine {

namespace {

constexpr double kPi = 3.14159265358979323846;

// Amplitude of harmonic h as a sine term (s) and a cosine term (c).
void harmonic(int shape, int h, double& s, double& c) noexcept
{
    s = 0.0;
    c = 0.0;
    const double hd = static_cast<double>(h);
    switch (shape) {
    case 0: s = h == 1 ? 1.0 : 0.0; break;                                                     // sine
    case 1: s = (h % 2 == 1) ? ((h / 2) % 2 == 0 ? 1.0 : -1.0) / (hd * hd) : 0.0; break;       // triangle
    case 2: s = 1.0 / hd; break;                                                               // saw
    case 3: s = (h % 2 == 1) ? 1.0 / hd : 0.0; break;                                          // square
    case 4: c = std::sin(kPi * hd * 0.25) / hd; break;                                         // pulse 25 %
    case 5: c = std::sin(kPi * hd * 0.125) / hd; break;                                        // pulse 12.5 %
    case 6: s = h == 1 ? 1.0 : h == 2 ? 0.5 : h == 4 ? 0.3 : h == 8 ? 0.2 : 0.0; break;        // organ
    default: s = h == 1 ? 1.0 : h == 2 ? 0.2 : h == 3 ? 0.5 : h == 5 ? 0.35 : 0.0; break;      // hollow
    }
}

} // namespace

const WaveTables& WaveTables::instance()
{
    static const WaveTables tables;
    return tables;
}

WaveTables::WaveTables() : data_(static_cast<std::size_t>(kWaveShapeCount * kLevels * kSize), 0.0f)
{
    // sin(2 pi k / N) for every k: harmonic h at sample n is entry (h * n) mod N.
    std::vector<double> sine(kSize);
    for (int k = 0; k < kSize; ++k) {
        sine[static_cast<std::size_t>(k)] = std::sin(2.0 * kPi * static_cast<double>(k) / kSize);
    }
    std::vector<double> sum(kSize);
    for (int shape = 0; shape < kWaveShapeCount; ++shape) {
        std::fill(sum.begin(), sum.end(), 0.0);
        std::vector<std::vector<double>> levels(kLevels);
        int done = 0; // harmonics summed so far
        for (int level = 0; level < kLevels; ++level) {
            const int top = 1 << level;
            for (int h = done + 1; h <= top; ++h) {
                double s = 0.0;
                double c = 0.0;
                harmonic(shape, h, s, c);
                if (s == 0.0 && c == 0.0) {
                    continue;
                }
                for (int n = 0; n < kSize; ++n) {
                    const int k = (h * n) & (kSize - 1);
                    sum[static_cast<std::size_t>(n)] += s * sine[static_cast<std::size_t>(k)] +
                                                        c * sine[static_cast<std::size_t>((k + kSize / 4) & (kSize - 1))];
                }
            }
            done = top;
            levels[static_cast<std::size_t>(level)] = sum;
        }
        // One scale for every level of a shape (from the richest), so loudness
        // does not jump between octaves; centred on zero.
        const auto& full = levels.back();
        double mean = 0.0;
        for (double v : full) {
            mean += v;
        }
        mean /= kSize;
        double peak = 1e-9;
        for (double v : full) {
            peak = std::max(peak, std::fabs(v - mean));
        }
        for (int level = 0; level < kLevels; ++level) {
            float* out = &data_[static_cast<std::size_t>((shape * kLevels + level) * kSize)];
            for (int n = 0; n < kSize; ++n) {
                out[n] = static_cast<float>((levels[static_cast<std::size_t>(level)][static_cast<std::size_t>(n)] - mean) / peak);
            }
        }
    }
}

const float* WaveTables::table(int shape, double cyclesPerSample) const noexcept
{
    shape = std::clamp(shape, 0, kWaveShapeCount - 1);
    int level = kLevels - 1;
    // Top harmonic 2^level must stay below 0.45 cycles per sample.
    while (level > 0 && static_cast<double>(1 << level) * cyclesPerSample >= 0.45) {
        --level;
    }
    return &data_[static_cast<std::size_t>((shape * kLevels + level) * kSize)];
}

} // namespace tracker::engine
